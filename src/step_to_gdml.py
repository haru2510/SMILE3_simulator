import math
import re
import sys
import numpy as np
import pyg4ometry
import pyg4ometry.pyoce as pyoce
import pyg4ometry.geant4 as g4
import pyg4ometry.gdml as gdml
from pyg4ometry.transformation import tbxyz2matrix, matrix2tbxyz

stepFile = sys.argv[1] if len(sys.argv) > 1 else "../SMILE3_for_G4_v4import_test9.step"
gdmlFile = sys.argv[2] if len(sys.argv) > 2 else "../data/SMILE3_for_G4_v4import_test9.gdml"
# mm (立方体1辺の長さ。ジオメトリ全体を余裕を持って包める大きさにする)
# SMILE3_for_G4.step(与圧容器・シンチレータ込みの統合アセンブリ)は
# 部品の配置位置がy方向に最大481mm程度まで広がるため、drift_cage_flex単体
# だった頃のデフォルト(1000mm)では窮屈。引数で上書き可能にしつつ
# デフォルトを2000mmに引き上げた。
worldBoxSize = float(sys.argv[3]) if len(sys.argv) > 3 else 2000

# --- 物理ボリューム名の重複を自動リネームするパッチ ----------------------
# oce2Geant4()は各コンポーネントのTDataStd名(例: "jig_a:1")をそのまま
# PhysicalVolume名に使う。この番号(:1,:2,...)は「同じ親の中での通し番号」
# なので、CAD側で同じベース名("jig_a"等)が別々の親アセンブリの下で
# それぞれ1番目として使われていると、グローバルには同名になり
# Registry.addPhysicalVolume()がIdenticalNameErrorで例外を出す
# (SMILE3_for_G4.stepで実際に発生: "jig_a:1"が2箇所で衝突)。
# LogicalVolume側には既に自動インクリメント機構があるが、PhysicalVolume側には
# 無い(Registry.pyのaddPhysicalVolumeは即raiseするだけ)ため、ここで
# 同等の自動リネーム(数字インクリメント)をモンキーパッチとして追加する。
# (pyg4ometry本体は変更せず、このスクリプト内でのみ有効なパッチ)
_origAddPhysicalVolume = g4.Registry.addPhysicalVolume
_pvDupCount = {}


def _patchedAddPhysicalVolume(self, volume):
    if volume.name in self.physicalVolumeDict:
        base = volume.name
        n = _pvDupCount.get(base, 1)
        while f"{base}_dup{n}" in self.physicalVolumeDict:
            n += 1
        print(f"重複物理ボリューム名を検出、リネーム: {base} -> {base}_dup{n}")
        volume.name = f"{base}_dup{n}"
        _pvDupCount[base] = n + 1
    return _origAddPhysicalVolume(self, volume)


g4.Registry.addPhysicalVolume = _patchedAddPhysicalVolume

r = pyoce.Reader(stepFile)
freeShapes = r.freeShapes()
print(f"free shapes in {stepFile}: {freeShapes.Size()}")
for i in range(1, freeShapes.Size() + 1):
    name = pyoce.pythonHelpers.get_TDataStd_Name_From_Label(freeShapes.Value(i))
    print(f"  [{i}] {name}")

worldName = pyoce.pythonHelpers.get_TDataStd_Name_From_Label(freeShapes.Value(1))
print(f"converting: {worldName}")

materialMap, labelToSkipList = {}, []
reg = pyg4ometry.convert.oce2Geant4(r.shapeTool, worldName, materialMap, labelToSkipList)
av = reg.logicalVolumeDict[worldName]

# --- 材質の割り当て ------------------------------------------------------
# Fusion 360側でコンポーネント名に材質のヒントを埋め込んでもらっている
# (例: "Drift_Side0_elec_Cu", "register_ceramic", "flexible_base_polyimide")。
# NISTの既製材質で足りるものはそのまま使い、無いもの(PEEK, エポキシ系接着剤)は
# 組成・密度を指定してカスタム材質として定義する。
Cel = g4.ElementSimple("C_custom", "C", 6, 12.011, reg)
Hel = g4.ElementSimple("H_custom", "H", 1, 1.008, reg)
Oel = g4.ElementSimple("O_custom", "O", 8, 15.999, reg)

# PEEK樹脂 (C19H12O3)n, 密度1.30 g/cm^3
peekMat = g4.MaterialCompound("PEEK", 1.30, 3, registry=reg, state="solid")
peekMat.add_element_massfraction(Cel, 0.7916)
peekMat.add_element_massfraction(Hel, 0.0420)
peekMat.add_element_massfraction(Oel, 0.1665)

# エポキシ系接着剤 (ビスフェノールA型, C21H24O4), 密度1.20 g/cm^3
epoxyMat = g4.MaterialCompound("Epoxy", 1.20, 3, registry=reg, state="solid")
epoxyMat.add_element_massfraction(Cel, 0.7410)
epoxyMat.add_element_massfraction(Hel, 0.0711)
epoxyMat.add_element_massfraction(Oel, 0.1880)

# NIST既製材質は文字列のままだとGDML書き出し時にlv.material.nameへの
# アクセスで落ちる(LogicalVolumeのコンストラクタ内でしか文字列→
# MaterialPredefinedの変換が起きないため)。ここでは lv.material への
# 直接代入なので、あらかじめ実体化しておく。
aluminaMat = g4.MaterialPredefined(name="G4_ALUMINUM_OXIDE", registry=reg)
kaptonMat = g4.MaterialPredefined(name="G4_KAPTON", registry=reg)
cellophaneMat = g4.MaterialPredefined(name="G4_CELLULOSE_CELLOPHANE", registry=reg)
copperMat = g4.MaterialPredefined(name="G4_Cu", registry=reg)

# GSO(Gd2SiO5)シンチレータ結晶。NISTに無いのでGd2SiO5の組成・密度6.71g/cm^3で
# カスタム定義(SMILE3_for_G4.stepの"GSO_13mm"パーツ向け、2026-08-26追加)。
Gdel = g4.ElementSimple("Gd_custom", "Gd", 64, 157.25, reg)
Siel = g4.ElementSimple("Si_custom", "Si", 14, 28.085, reg)
gsoMat = g4.MaterialCompound("GSO", 6.71, 3, registry=reg, state="solid")
gsoMat.add_element_massfraction(Gdel, 0.7443)
gsoMat.add_element_massfraction(Siel, 0.0665)
gsoMat.add_element_massfraction(Oel, 0.1893)

# 名前(トークン化して単語単位で判定)から材質を引く。
# "register_ceramic" のように複合語でも "ceramic" というトークンさえ
# 含まれていれば拾える。優先順位は特に無い(名前の付け方が排他的な想定)。
def materialForName(name):
    tokens = set(t for t in re.split(r"[\s_()0-9]+", name.lower()) if t)
    if "gso" in tokens:
        return gsoMat
    if "ceramic" in tokens:
        return aluminaMat
    if "peek" in tokens:
        return peekMat
    if "polyimide" in tokens:
        return kaptonMat
    if "paper" in tokens:
        return cellophaneMat
    if "bondlayer" in tokens:
        return epoxyMat
    if "cu" in tokens:
        return copperMat
    return None

# Drift_GEM_0 だけ命名時に "_peek" が付け忘れられている(ユーザー確認済み: PEEKでよい)。
NAME_OVERRIDES = {
    "Drift_GEM_0": peekMat,
}

unmatched = []

def assignMaterials(lv, inherited):
    mat = NAME_OVERRIDES.get(lv.name) or materialForName(lv.name) or inherited
    if isinstance(lv, g4.AssemblyVolume):
        for dv in lv.daughterVolumes:
            assignMaterials(dv.logicalVolume, mat)
    else:
        if mat is None:
            unmatched.append(lv.name)
        else:
            lv.material = mat

assignMaterials(av, None)
if unmatched:
    print(f"警告: 材質が決まらなかったパーツが{len(unmatched)}件あります:")
    for n in unmatched:
        print(f"  {n}")
else:
    print("全パーツに材質を割り当てました。")

# drift_cage_flex はGEM面・4枚のサイド・フレキ基板などの部品を束ねたアセンブリ
# (単一ソリッドの LogicalVolume ではなく AssemblyVolume)。
#
# 素直に av.makeWorldVolume() を呼ぶと2つの問題に当たる:
#  1. AssemblyVolume.extent() がこのファイルでは壊れた値 [-1e99, 1e99] を返す
#     (ネストしたアセンブリ・多ソリッドのflexible_board部品が絡むと起きる模様)。
#  2. oce2Geant4() が変換の最後に内部で同じ "worldSolid" という名前のソリッドを
#     既にレジストリへ登録してしまっており、makeWorldVolume()を呼ぶと名前衝突で
#     IdenticalNameError になる。
# そこで、素性の分かっている程度の大きさの箱を自分で作り、アセンブリの
# 娘ボリュームをそのまま追加する。
#
# 【診断で判明した問題、未解決】ワールド直下に546個のドリフトケージ部品と
# TPCを平置きすると、G4Navigatorの境界検出(ComputeStep、実際のトラッキング
# で使われる)がTPCの境界を(x,yの位置に関わらず)見逃す。point_locate
# (LocateGlobalPointAndSetup、静的な点の所属判定)では正しく判定できるため、
# ジオメトリ定義自体は正しい。track_probe.ccで兄弟の数を1個ずつ増やして
# 二分探索したところ、**46個までは正常・47個で壊れる**という極めて明確な
# 閾値を発見(特定の壊れたパーツが原因ではなく、兄弟数そのものが原因)。
#
# 対策として「546パーツを40個ずつのグループに分けて専用コンテナに収める」
# 方式を試したが、コンテナの箱同士・コンテナとTPCのバウンディングボックスが
# 互いに重なり合うため、ジオメトリを閉じる(CloseGeometry、ボクセル構築)
# 処理そのものがセグメンテーションフォルトでクラッシュした(1個の巨大
# コンテナでも、40個ずつ14個の小さいコンテナでも、両方クラッシュを確認)。
# クラッシュする方が「TPCが素通りされる」よりもさらに悪い状態のため、
# この対策は撤回し、平置きの状態に戻してある。
# 【2026-08-26 追記】この問題は後日 src/gdml_test.cc 側で解決した。原因は
# 兄弟の数ではなく「ワールド境界の外側から粒子を発射していたこと」で、
# ワールド内側から発射すればこの平置き構成のままでも正常に動作する
# (詳細はNotion「SMILE3 simulator 製作ログ」2026-08-26参照)。
worldSolid = g4.solid.Box("manualWorldSolid", worldBoxSize, worldBoxSize, worldBoxSize, reg, "mm")
world = g4.LogicalVolume(worldSolid, "G4_Galactic", "manualWorld", reg)

# --- ガスの材質 -----------------------------------------------------------
# 材質はsrc/build_etcc.py / gdml_test.ccと同じ組成 (Ar:CF4:iC4H10 = 95:3:2 体積比)。
# 命名もそれらと揃える (TPC_gas / TPC_solid / TPC_LV / TPC)。
# 密度は実機の 2 atm・20 °C の理想気体の値 (平均モル質量 41.753 g/mol → 3.471e-3 g/cm^3)。
# 以前の 1.86e-3 は 1 atm・0 °C 相当で、ガス中の相互作用を約半分に見積もっていた。
Arel = g4.ElementSimple("Ar_custom", "Ar", 18, 39.948, reg)
Fel = g4.ElementSimple("F_custom", "F", 9, 18.998, reg)
tpcGasMat = g4.MaterialCompound("TPC_gas", 3.471e-3, 4, registry=reg, state="gas")
tpcGasMat.add_element_massfraction(Arel, 0.9089)
tpcGasMat.add_element_massfraction(Cel, 0.0316)
tpcGasMat.add_element_massfraction(Fel, 0.0546)
tpcGasMat.add_element_massfraction(Hel, 0.0048)

# --- 3気圧容器の中のガス ------------------------------------------------
# 実機では3気圧容器(upper_3atm + bottom_3atm)の中が全部ガス。容器の内側の空間を
# ポリコーン(VesselGas)で表し、容器の壁とbottom_1atm以外の部品をすべてその娘にする。
# 断面は容器の内壁(テッセレーション)を0.25mmごとの高さで切って求めた最小半径から
# 0.3mm内側(tools/vessel_profile/vessel_profile.py)。値はワールド座標の(Y, r) [mm]。
#  - 下端 Y=-282: 底の首の内径部(r=110.76)の下端。CADでは首の先は開いている
#    (実機ではフタかバルブがあるはず)ので、そこから下はガスにしていない。
#  - Y=110〜125: bottom_3atmの内側のつば(r=449.75)。SM3_3atm_igetaの脚はY=125の面に乗る。
#  - 上端 Y=620.5: 上ドームの頂点付近(r<50)は省いた。
VESSEL_WALLS = {"upper_3atm", "bottom_3atm", "bottom_1atm"}
VESSEL_GAS_PROFILE = [
    (-282.0, 110.46), (-212.75, 110.46), (-212.75, 195.72), (-212.5, 195.72),
    (-184.0, 291.51), (-146.75, 368.67), (-104.75, 424.66), (-62.0, 459.38),
    (-18.25, 476.92), (97.5, 479.36), (110.0, 479.45), (110.0, 449.45),
    (125.0, 449.45), (125.0, 499.45), (394.25, 497.29), (439.0, 480.96),
    (484.5, 445.6), (528.75, 388.33), (568.25, 308.31), (598.75, 208.0),
    (617.0, 94.32), (620.25, 51.42), (620.5, 51.42),
]
topNames = {dv.logicalVolume.name for dv in av.daughterVolumes}
if VESSEL_WALLS <= topNames:
    vesselGasSolid = g4.solid.Polycone(
        "VesselGas_solid", 0, 2 * math.pi,
        [y for y, _ in VESSEL_GAS_PROFILE], [0.0] * len(VESSEL_GAS_PROFILE),
        [r for _, r in VESSEL_GAS_PROFILE], reg, "mm", "rad")
    vesselGasLV = g4.LogicalVolume(vesselGasSolid, tpcGasMat, "VesselGas_LV", reg)
    # ポリコーンの軸(ローカルz)をワールドの+Yに向ける。GDMLの回転(x=+90°)は
    # 能動回転Rx(-90°)で、z→+Yになる。
    gasRot = [math.pi / 2, 0, 0]
    g4.PhysicalVolume(gasRot, [0, 0, 0], vesselGasLV, "VesselGas", world, reg)
    # GDMLの回転角aの能動回転行列は tbxyz2matrix(a).T (G4GDMLは回転の逆行列で置く)。
    # ワールドでの配置(Md, td)をVesselGasの中の配置(Mg^T Md, Mg^T td)に直す。
    Mg = tbxyz2matrix(gasRot).T
    for dv in av.daughterVolumes:
        if dv.logicalVolume.name in VESSEL_WALLS:
            world.add(dv)
            continue
        Md = tbxyz2matrix(dv.rotation.eval()).T
        td = np.array(dv.position.eval())
        Ml, tl = Mg.T @ Md, Mg.T @ td
        dv.rotation = gdml.Defines.Rotation(dv.name + "_rot", *matrix2tbxyz(Ml.T), "rad", reg, False)
        dv.position = gdml.Defines.Position(dv.name + "_pos", *tl, "mm", reg, False)
        dv.motherVolume = vesselGasLV
        vesselGasLV.add(dv)
else:
    # 与圧容器の無いSTEP(drift_cage_flex単体など)は従来通りワールドに平置き
    for dv in av.daughterVolumes:
        world.add(dv)

# --- GEM: 実機は1枚、Z = 5 mm ---------------------------------------------
# CADは2枚GEMの構成で、GEM_0の箔(GEM_Drift_Cu: paper + 電極のCu、
# GEM_0_connection_Cu)がEricaNextの Z ≈ 9.7〜9.9 mm にあり、GEM_1の箔は無い。
# 実機は1枚GEMで Z = 5 mm (EricaNextの Z_GEM)。CADのGEM_0の箔を外し、
# GEM_1の枠(Drift_GEM_1_peek)の開口(Z = 4.65〜8.65で±165mm、その下は±156mmの段)に
# 箔を置く。箔の上の面(ドリフト側)を Z = 5.0 にそろえる。
# 箔は標準的なGEM(ポリイミド50µm + 両面Cu 5µm)の一様な板で近似し、穴は入れていない。
GEM_FOIL_PARTS = {"GEM_Drift_Cu", "GEM_0_connection_Cu"}
gemZ = 5.0  # mm (EricaNextのZ、箔の上の面)
gemFoilHalf = 164.9  # mm (GEM_1の枠の開口±165の内側)
gemCuThick, gemPiThick = 0.005, 0.050  # mm
if worldName != "drift_cage_flex" and "drift_cage_flex" in reg.logicalVolumeDict:
    dcf = reg.logicalVolumeDict["drift_cage_flex"]
    removed = [dv for dv in dcf.daughterVolumes if dv.logicalVolume.name in GEM_FOIL_PARTS]
    if {dv.logicalVolume.name for dv in removed} != GEM_FOIL_PARTS:
        raise RuntimeError(f"GEM_0の箔の部品が見つからない: {[dv.name for dv in removed]}")
    for dv in removed:
        dcf.daughterVolumes.remove(dv)
        dcf._daughterVolumesDict.pop(dv.name, None)
    print(f"GEM_0の箔を外しました: {[dv.name for dv in removed]}")
    # drift_cage_flexのローカル z = 327.04 - Z (z_CAD = z_local + 100, Z = 427.04 - z_CAD)
    zTop = 327.04 - gemZ
    layers = [("GEM_top_Cu", copperMat, gemCuThick), ("GEM_base_polyimide", kaptonMat, gemPiThick),
              ("GEM_bottom_Cu", copperMat, gemCuThick)]
    z = zTop
    for name, mat, t in layers:
        sol = g4.solid.Box(name + "_solid", gemFoilHalf * 2, gemFoilHalf * 2, t, reg, "mm")
        lv = g4.LogicalVolume(sol, mat, name, reg)
        g4.PhysicalVolume([0, 0, 0], [0, 0, z + t / 2.0], lv, name, dcf, reg)
        z += t

# --- TPC有感領域(ドリフト領域) ------------------------------------------
# 容器の中のガスのうち、ドリフト領域だけをTPC_LV(有感)として別に置く。
# 形は2つの箱の和(G4UnionSolid)。zはdrift_cage_flexのローカル座標
# (z=0がドリフトケージ天板の外側の面、+zがGEM・μ-PICの向き)。
#  1. 本体: x,y ∈ [-164, 164], z ∈ [10.5, 310.0]
#     下端(天板側)は側面パネル内側の配線部品(Cu、z≈10.2〜10.25)を避けて10.5。
#     上端はGEM_0の枠(PEEK、z=310.11〜317.11)の下面の手前。
#  2. GEMの枠の開口: x,y ∈ [-155, 155], z ∈ [310.0, 322.04]
#     GEM_0の枠の開口の端は±155.5〜156mm(geantinoで確認、μ-PICの読み出し範囲
#     ±153.6mmを含む)。上端はGEMの箔の上の面(Z = 5.0)。
# EricaNextの座標(Z = 327.04 - z_local)では、TPCは Z = 5.0〜316.54 mm。
# 天板の内側の面はZ = 317.0 mm。
tpcXHalf, tpcYHalf = 164.0, 164.0  # mm (x,y ∈ [-164, 164])
tpcZMin, tpcZMax = 10.5, 310.0  # mm
tpcZCentre = (tpcZMin + tpcZMax) / 2.0
tpcZFull = tpcZMax - tpcZMin
gemGapHalf = 155.0  # mm (GEM_0の枠の開口の内側)
gemGapZMax = 327.04 - gemZ  # mm (GEMの箔の上の面)
gemGapZFull = gemGapZMax - tpcZMax

tpcMainSolid = g4.solid.Box("TPC_main_solid", tpcXHalf * 2, tpcYHalf * 2, tpcZFull, reg, "mm")
tpcGemGapSolid = g4.solid.Box("TPC_gemgap_solid", gemGapHalf * 2, gemGapHalf * 2, gemGapZFull, reg, "mm")
# 2つ目の箱の中心を、1つ目の箱の中心(ローカル原点)からの位置で渡す
gemGapOffset = (tpcZMax + gemGapZFull / 2.0) - tpcZCentre
tpcSolid = g4.solid.Union("TPC_solid", tpcMainSolid, tpcGemGapSolid,
                          [[0, 0, 0], [0, 0, gemGapOffset]], reg)
tpcLV = g4.LogicalVolume(tpcSolid, tpcGasMat, "TPC_LV", reg)

# TPCの座標(0,0,tpcZCentre)は"drift_cage_flexのローカル座標系"での値。
# drift_cage_flex単体のSTEP(v2〜v5)ではworldName自体が"drift_cage_flex"で、
# そのままworldに平置きしているのでworld=drift_cage_flexのローカル座標系。
# 一方SMILE3_for_G4.stepのような統合アセンブリでは、drift_cage_flexは
# 与圧容器等と同列の1コンポーネントとして「回転+並進」付きで置かれる
# (実際に回転90°・並進y=150mm程度で置かれているのを確認済み)。
# ここで座標変換を手計算するのではなく、TPCを「drift_cage_flexのローカル
# 座標系の中(=そのLogicalVolume/AssemblyVolumeの娘)」に置くことで、
# drift_cage_flex自身が持つ配置変換をそのまま継承させ、回転・並進の計算
# 間違いを避ける。worldName=="drift_cage_flex"の場合はworld自体がその
# ローカル座標系そのものなので従来通りworldに直接置く。
driftCageLV = world if worldName == "drift_cage_flex" else reg.logicalVolumeDict.get("drift_cage_flex", world)
g4.PhysicalVolume([0, 0, 0], [0, 0, tpcZCentre], tpcLV, "TPC", driftCageLV, reg)

reg.setWorld(world.name)

w = gdml.Writer()
w.addDetector(reg)
w.write(gdmlFile)
print(f"GDML written: {gdmlFile}")
