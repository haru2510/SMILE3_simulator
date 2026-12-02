import sys
import pyg4ometry
import pyg4ometry.pyoce as pyoce
import pyg4ometry.geant4 as g4
import pyg4ometry.visualisation as vis

# SMILE3_for_G4系のSTEPは同名パーツ(jig_a等)が別アセンブリ内で重複するため
# PhysicalVolume名が衝突しIdenticalNameErrorで落ちる。step_to_gdml.pyで
# 導入したのと同じ自動リネームパッチをここにも適用する(2026-08-27追加)。
_origAddPhysicalVolume = g4.Registry.addPhysicalVolume
_pvDupCount = {}


def _patchedAddPhysicalVolume(self, volume):
    if volume.name in self.physicalVolumeDict:
        base = volume.name
        n = _pvDupCount.get(base, 1)
        while f"{base}_dup{n}" in self.physicalVolumeDict:
            n += 1
        volume.name = f"{base}_dup{n}"
        _pvDupCount[base] = n + 1
    return _origAddPhysicalVolume(self, volume)


g4.Registry.addPhysicalVolume = _patchedAddPhysicalVolume

stepFile = sys.argv[1] if len(sys.argv) > 1 else "../SMILE3_for_G4_v4import_test8.step"
screenshotPath = None
for i, a in enumerate(sys.argv):
    if a == "--screenshot" and i + 1 < len(sys.argv):
        screenshotPath = sys.argv[i + 1]

r = pyoce.Reader(stepFile)
freeShapes = r.freeShapes()

print(f"free shapes in {stepFile}: {freeShapes.Size()}")
for i in range(1, freeShapes.Size() + 1):
    name = pyoce.pythonHelpers.get_TDataStd_Name_From_Label(freeShapes.Value(i))
    print(f"  [{i}] {name}")

# 変換対象: コマンドライン第2引数で名前指定、省略時は先頭のフリーシェイプ
worldName = sys.argv[2] if len(sys.argv) > 2 and not sys.argv[2].startswith("--") else \
    pyoce.pythonHelpers.get_TDataStd_Name_From_Label(freeShapes.Value(1))
print(f"converting: {worldName}")

mats, skip, mesh = {}, [], {}
reg = pyg4ometry.convert.oce2Geant4(r.shapeTool, worldName, mats, skip, mesh)
av = reg.logicalVolumeDict[worldName]

# drift_cage_flex はGEM面・4枚のサイド・フレキ基板などの部品を束ねたアセンブリ
# (単一ソリッドの LogicalVolume ではなく AssemblyVolume)。
#
# 素直に av.makeWorldVolume() を呼ぶと2つの問題に当たる:
#  1. AssemblyVolume.extent() がこのファイルでは壊れた値 [-1e99, 1e99] を返す
#     (ネストしたアセンブリ・多ソリッドのflexible_board部品が絡むと起きる模様)。
#     結果、ワールドの箱が天文学的サイズになりカメラが合わずジオメトリが見えなくなる。
#  2. oce2Geant4() が変換の最後に内部で同じ "worldSolid" という名前のソリッドを
#     既にレジストリへ登録してしまっており、makeWorldVolume()を呼ぶと名前衝突で
#     IdenticalNameError になる。
# そこで、素性の分かっている程度の大きさの箱を自分で作り、アセンブリの
# 娘ボリュームをそのまま追加する。
worldSolid = g4.solid.Box("manualWorldSolid", 1000, 1000, 1000, reg, "mm")
world = g4.LogicalVolume(worldSolid, "G4_Galactic", "manualWorld", reg)
for dv in av.daughterVolumes:
    world.add(dv)
reg.setWorld(world.name)

# VtkViewerColouredMaterial(マテリアル別配色)は、このファイルの一部マテリアルが
# デフォルトで不可視(opacity=0扱い)になり何も映らなかった。
# マテリアルごとの表示設定をせずに済む VtkViewerColoured + setRandomColours() を使う。
v = vis.VtkViewerColoured()
v.addLogicalVolumeRecursive(world)
v.setRandomColours()

if screenshotPath:
    # ディスプレイの無い環境やスクリーンショットだけ欲しい場合。
    # SetOffScreenRendering(1) を明示しないと、ウィンドウが実際に画面へ
    # マップされないまま renWin をキャプチャして真っ白(座標軸だけ)の
    # 画像になることがある。
    v.renWin.SetOffScreenRendering(1)
    v.view(interactive=False)
    v.exportScreenShot(screenshotPath)
    print(f"screenshot written: {screenshotPath}")
else:
    v.view()
