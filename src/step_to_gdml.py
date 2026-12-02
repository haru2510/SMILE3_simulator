import re
import sys
import pyg4ometry
import pyg4ometry.pyoce as pyoce
import pyg4ometry.geant4 as g4
import pyg4ometry.gdml as gdml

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
for dv in av.daughterVolumes:
    world.add(dv)

# --- TPC有感領域(ガスボリューム) ------------------------------------
# ドリフトケージは構造材(枠・抵抗・配線・GEM面)だけで、中身の
# ガス空間が無いと粒子飛跡・電離のシミュレーションができない。
# 寸法はユーザー指定: x,y ∈ [-164, 164] mm, z ∈ [10, 308] mm だったが、
# geom_test.ccのオーバーラップ検査で、側面パネル内側の配線部品(_2枝番、Cu)が
# z≈10.2〜10.25mmまで下がってきていて下端(z=10mm)と0.2〜0.25mm重なることが
# 判明したため、zMinを10.5mmに引き上げて回避している。
# 材質はsrc/build_etcc.py / gdml_test.ccと同じ組成 (Ar:CF4:iC4H10 = 95:3:2 体積比)。
# 命名もそれらと揃える (TPC_gas / TPC_solid / TPC_LV / TPC)。
Arel = g4.ElementSimple("Ar_custom", "Ar", 18, 39.948, reg)
Fel = g4.ElementSimple("F_custom", "F", 9, 18.998, reg)
tpcGasMat = g4.MaterialCompound("TPC_gas", 1.86e-3, 4, registry=reg, state="gas")
tpcGasMat.add_element_massfraction(Arel, 0.9089)
tpcGasMat.add_element_massfraction(Cel, 0.0316)
tpcGasMat.add_element_massfraction(Fel, 0.0546)
tpcGasMat.add_element_massfraction(Hel, 0.0048)

tpcXHalf, tpcYHalf = 164.0, 164.0  # mm (x,y ∈ [-164, 164])
tpcZMin, tpcZMax = 10.5, 308.0  # mm (zMinは10→10.5に引き上げ済み、オーバーラップ回避)
tpcZCentre = (tpcZMin + tpcZMax) / 2.0
tpcZFull = tpcZMax - tpcZMin

tpcSolid = g4.solid.Box("TPC_solid", tpcXHalf * 2, tpcYHalf * 2, tpcZFull, reg, "mm")
tpcLV = g4.LogicalVolume(tpcSolid, tpcGasMat, "TPC_LV", reg)

# TPCの座標(0,0,tpcZCentre)は"drift_cage_flexのローカル座標系"での値。
# drift_cage_flex単体のSTEP(v2〜v5)ではworldName自体が"drift_cage_flex"で、
# そのままworldに平置きしているのでworld=drift_cage_flexのローカル座標系。
# 一方SMILE3_for_G4.stepのような統合アセンブリでは、drift_cage_flexは
# 与圧容器等と同列の1コンポーネントとして「回転+並進」付きでworld直下に
# 配置される(実際に回転90°・並進y=150mm程度で置かれているのを確認済み)。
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
