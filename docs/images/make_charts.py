import math, matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib import font_manager as fm
for f in fm.findSystemFonts():
    if "NotoSansCJK-Regular" in f: fm.fontManager.addfont(f)
plt.rcParams.update({"font.family": "Noto Sans CJK JP", "font.size": 11,
    "axes.edgecolor": "#b9b8b2", "axes.labelcolor": "#52514e", "xtick.color": "#52514e",
    "ytick.color": "#52514e", "axes.spines.top": False, "axes.spines.right": False,
    "figure.facecolor": "#fcfcfb", "axes.facecolor": "#fcfcfb"})
INK, INK2, S1, REF = "#0b0b0b", "#52514e", "#2a78d6", "#8a8984"
out = "/home/onoda/D_ETCC/docs/images/"

# 1. trigger rate per direction
lam = 91591.0  # mm, total mean free path (xsec_check)
dirs = [("+X",372,99734,328),("−X",334,99473,328),("+Y",414,99720,297.5),
        ("−Y",381,99974,297.5),("+Z",317,99225,328),("−Z",347,99810,328)]
fig, ax = plt.subplots(figsize=(7.5,4.2), dpi=150)
for i,(lab,k,n,L) in enumerate(dirs):
    r = 100*k/n; e = 100*math.sqrt(k)/n; th = 100*(1-math.exp(-L/lam))
    ax.bar(i, r, width=0.55, color=S1, zorder=2)
    ax.errorbar(i, r, yerr=e, color=INK, capsize=4, lw=1.2, zorder=3)
    ax.plot([i-0.38,i+0.38],[th,th], color=INK, lw=2, ls=(0,(3,2)), zorder=4)
    ax.text(i, max(r+e, th)+0.008, f"{r:.3f}%", ha="center", va="bottom", fontsize=10, color=INK)
ax.set_xticks(range(len(dirs))); ax.set_xticklabels([d[0]+" 側から" for d in dirs])
ax.set_ylabel("トリガー率 [%]"); ax.set_ylim(0,0.48)
ax.yaxis.grid(True, color="#e4e3df", lw=0.8, zorder=0); ax.set_axisbelow(True)
ax.set_title("1 MeV ガンマ線のトリガー率（各方向 約10万発、test8.gdml）", loc="left", color=INK, fontsize=12)
from matplotlib.lines import Line2D
from matplotlib.patches import Patch
ax.legend([Patch(color=S1), Line2D([],[],color=INK,lw=2,ls=(0,(3,2)))],
          ["シミュレーション（誤差棒: 統計誤差 1σ）","理論値（TPCガス中の通過長と平均自由行程から）"],
          loc="lower right", frameon=True, facecolor="#fcfcfb", edgecolor="#e4e3df", fontsize=9)
fig.tight_layout(); fig.savefig(out+"trigger_rate_by_direction.png"); plt.close(fig)

# 2. overlap size breakdown
cats = [("fm 級\n($10^{-15}$ m)",2343),("Å 級\n($10^{-10}$ m)",8),("nm 級\n($10^{-9}$ m)",1),("µm 級",0),("mm 級",0)]
fig, ax = plt.subplots(figsize=(7.5,3.8), dpi=150)
xs = range(len(cats))
ax.bar(xs, [max(c,0) for _,c in cats], width=0.55, color=S1, zorder=2)
ax.set_yscale("symlog", linthresh=1); ax.set_ylim(0,6000)
for x,(_,c) in zip(xs,cats):
    ax.text(x, (c*1.15 if c>0 else 0.08), f"{c} 件", ha="center", va="bottom", fontsize=10, color=INK)
ax.set_xticks(list(xs)); ax.set_xticklabels([c[0] for c in cats]); ax.set_ylabel("ボリューム数（対数）")
ax.yaxis.grid(True, color="#e4e3df", lw=0.8, zorder=0); ax.set_axisbelow(True)
ax.set_title("test8.gdml のオーバーラップ検出 2352 件の大きさ別内訳", loc="left", color=INK, fontsize=12)
fig.tight_layout(); fig.savefig(out+"overlap_size_breakdown.png"); plt.close(fig)
