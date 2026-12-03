"""3気圧容器の内側の空間をポリコーンで近似する断面表を作る。

step_to_gdml.py の VESSEL_GAS_PROFILE はこのスクリプトの出力。
GDML(step_to_gdml.pyの出力)から upper_3atm / bottom_3atm の三角形をワールド座標で取り出し、
ワールドのYを dy ごとに切って、各スライスでの壁の軸(Y軸)からの最小距離を求める。
そこから margin だけ内側を、壁を越えない範囲でなるべく少ない平面数の折れ線にする。

使い方: python3 vessel_profile.py <GDML> [--dy 0.25] [--margin 0.3] [--tol 2.0]
所要時間: dy=0.25で約3分。
"""
import argparse
import xml.etree.ElementTree as ET
import numpy as np
from pyg4ometry.transformation import tbxyz2matrix

ap = argparse.ArgumentParser()
ap.add_argument("gdml")
ap.add_argument("--dy", type=float, default=0.25, help="スライスの厚さ [mm]")
ap.add_argument("--margin", type=float, default=0.3, help="壁からの距離 [mm]")
ap.add_argument("--tol", type=float, default=2.0, help="壁と折れ線の間の最大の隙間(法線方向) [mm]")
ap.add_argument("--ymin", type=float, default=-282.0, help="下端(底の首の内径部の下端) [mm]")
ap.add_argument("--rtop", type=float, default=50.0, help="上ドームの頂点付近、この半径より小さい所は省く [mm]")
args = ap.parse_args()

WALLS = ("upper_3atm:1", "bottom_3atm:1")
root = ET.parse(args.gdml).getroot()
pos = {p.get("name"): np.array([float(p.get(k)) for k in "xyz"]) for p in root.find("define") if p.tag == "position"}
sol = {s.get("name"): s for s in root.find("solids")}
st = {v.get("name"): v for v in root.find("structure")}


def triangles(s):
    out = []
    for f in s:
        v = [pos[f.get(k)] for k in ("vertex1", "vertex2", "vertex3", "vertex4") if f.get(k)]
        out.append(v[:3])
        if len(v) == 4:
            out.append([v[0], v[2], v[3]])
    return np.array(out)


def placement(pv):
    # GDMLの回転角aの能動回転行列は tbxyz2matrix(a).T
    p, r = pv.find("position"), pv.find("rotation")
    t = np.array([float(p.get(k)) for k in "xyz"]) if p is not None else np.zeros(3)
    M = tbxyz2matrix([float(r.get(k)) for k in "xyz"]).T if r is not None else np.eye(3)
    return M, t


tris = []


def walk(name, M, t):
    v = st[name]
    if v.tag == "volume":
        tris.append(triangles(sol[v.find("solidref").get("ref")]) @ M.T + t)
    for pv in v.findall("physvol"):
        M2, t2 = placement(pv)
        walk(pv.find("volumeref").get("ref"), M @ M2, M @ t2 + t)


world = root.find("setup").find("world").get("ref")
for pv in st[world].findall("physvol"):
    if pv.get("name") in WALLS:
        M, t = placement(pv)
        walk(pv.find("volumeref").get("ref"), M, t)
tris = np.concatenate(tris)


def clip(poly, ya, yb):
    for sgn, lim in ((1, ya), (-1, yb)):
        out = []
        for i in range(len(poly)):
            a, b = poly[i], poly[(i + 1) % len(poly)]
            da, db = sgn * (a[1] - lim), sgn * (b[1] - lim)
            if da >= 0:
                out.append(a)
            if (da >= 0) != (db >= 0):
                out.append(a + (b - a) * (da / (da - db)))
        poly = out
        if not poly:
            return []
    return poly


def min_dist(poly):
    # 多角形を(x,z)に投影し、原点(容器の軸)からの最小距離
    P = np.array([[p[0], p[2]] for p in poly])
    n = len(P)
    area = 0.5 * abs(sum(P[i, 0] * P[(i + 1) % n, 1] - P[(i + 1) % n, 0] * P[i, 1] for i in range(n)))
    s = [np.cross(P[(i + 1) % n] - P[i], -P[i]) for i in range(n)]
    if n >= 3 and area > 1e-9 and (all(x >= -1e-12 for x in s) or all(x <= 1e-12 for x in s)):
        return 0.0
    best = 1e9
    for i in range(n):
        a, b = P[i], P[(i + 1) % n]
        d = b - a
        L = d @ d
        u = 0 if L == 0 else np.clip(-(a @ d) / L, 0, 1)
        best = min(best, np.hypot(*(a + u * d)))
    return best


ylo, yhi = tris[:, :, 1].min(), tris[:, :, 1].max()
edges = np.arange(args.ymin, yhi + args.dy, args.dy)
rw = np.full(len(edges) - 1, np.inf)
tlo, thi = tris[:, :, 1].min(1), tris[:, :, 1].max(1)
for k, t in enumerate(tris):
    i0 = max(0, np.searchsorted(edges, tlo[k]) - 1)
    i1 = min(len(edges) - 1, np.searchsorted(edges, thi[k]))
    for i in range(i0, i1):
        # スライスの境界ちょうどにある水平な面は含めない(段差の面をその高さに合わせるため)
        p = clip(list(t), edges[i] + 1e-6, edges[i + 1] - 1e-6)
        if p:
            rw[i] = min(rw[i], min_dist(p))

yc = (edges[:-1] + edges[1:]) / 2
iTop = np.where((yc > 0.5 * yhi) & (rw < args.rtop))[0].min()
rc = rw[:iTop] - args.margin
E = edges[:iTop + 1]

# 半径が大きく跳ぶ所(段差)で区間を分け、段差は同じ高さの2平面で表す
JUMP, SLACK = 5.0, 0.05
cuts = [0] + [k for k in range(1, len(rc)) if abs(rc[k] - rc[k - 1]) > JUMP] + [len(rc)]
nodes = []
for s, e in zip(cuts[:-1], cuts[1:]):
    r, Y, n = rc[s:e], E[s:e + 1], e - s

    def lim(k):
        return r[0] if k == 0 else r[n - 1] if k == n else min(r[k - 1], r[k])

    seg, a = [(Y[0], lim(0))], 0
    while a < n:
        best = a + 1
        for b in range(a + 2, n + 1):
            ya, ra, yb, rb = Y[a], seg[-1][1], Y[b], lim(b)
            ok = True
            for k in range(a + 1, b):
                rr = ra + (rb - ra) * (Y[k] - ya) / (yb - ya)
                dn = (lim(k) - rr) * (yb - ya) / np.hypot(yb - ya, rb - ra)
                if rr > lim(k) + SLACK or dn > args.tol:
                    ok = False
                    break
            if not ok:
                break
            best = b
        seg.append((Y[best], lim(best)))
        a = best
    nodes += seg

print(f"# {len(nodes)} planes (Y, r) [mm]")
print("VESSEL_GAS_PROFILE = [")
for i in range(0, len(nodes), 4):
    print("    " + " ".join(f"({y:.2f}, {r:.2f})," for y, r in nodes[i:i + 4]))
print("]")
