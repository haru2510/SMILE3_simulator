import pyg4ometry.geant4 as g4
import pyg4ometry.stl as stl
import pyg4ometry.gdml as gdml
import math

reg = g4.Registry()

# --- 元素定義 ---
Ar = g4.ElementSimple("Ar", "Ar", 18, 39.948, reg)
C  = g4.ElementSimple("C",  "C",   6, 12.011, reg)
F  = g4.ElementSimple("F",  "F",   9, 18.998, reg)
H  = g4.ElementSimple("H",  "H",   1,  1.008, reg)
Gd = g4.ElementSimple("Gd", "Gd", 64, 157.25, reg)
Si = g4.ElementSimple("Si", "Si", 14, 28.085, reg)
O  = g4.ElementSimple("O",  "O",   8, 15.999, reg)

# --- TPCガス: Ar/CF4/iso-C4H10 = 95:3:2 (体積比→質量比変換済み) ---
tpc_gas = g4.MaterialCompound("TPC_gas", 1.86e-3, 4, registry=reg, state="gas")
tpc_gas.add_element_massfraction(Ar, 0.9089)
tpc_gas.add_element_massfraction(C,  0.0316)
tpc_gas.add_element_massfraction(F,  0.0546)
tpc_gas.add_element_massfraction(H,  0.0048)

# --- GSO: Gd2SiO5 ---
gso = g4.MaterialCompound("GSO", 6.71, 3, registry=reg)
gso.add_element_natoms(Gd, 2)
gso.add_element_natoms(Si, 1)
gso.add_element_natoms(O, 5)

# --- ワールド ---
world_s = g4.solid.Box("World_solid", 300, 300, 300, reg, lunit="mm")
world_l = g4.LogicalVolume(world_s, "G4_AIR", "World_LV", reg)
reg.setWorld(world_l)

# --- TPC ---
tpc_reader = stl.Reader("../data/TPC.stl", solidname="TPC_solid" ,registry=reg)
tpc_s = tpc_reader.getSolid()
tpc_l = g4.LogicalVolume(tpc_s, tpc_gas, "TPC_LV", reg)
g4.PhysicalVolume([0, 0, 0], [0, 0, 0], tpc_l, "TPC", world_l, reg)

# --- side scintillator ---
side_reader = stl.Reader("../data/side_scinti.stl", "side_scinti_solid",registry=reg)
side_s = side_reader.getSolid()
side_l = g4.LogicalVolume(side_s, gso, "SideScinti_LV", reg)
g4.PhysicalVolume([0, 0, 0],          [0, 0, 0], side_l, "SideScinti_E", world_l, reg)
g4.PhysicalVolume([0, math.pi, 0],    [0, 0, 0], side_l, "SideScinti_W", world_l, reg)
g4.PhysicalVolume([0, math.pi/2, 0],  [0, 0, 0], side_l, "SideScinti_S", world_l, reg)
g4.PhysicalVolume([0, -math.pi/2, 0], [0, 0, 0], side_l, "SideScinti_N", world_l, reg)


# --- bottom scintillator ---
bottom_reader = stl.Reader("../data/bottom_scinti.stl", "bottom_scinti_solid",registry=reg)
bottom_s = bottom_reader.getSolid()
bottom_l = g4.LogicalVolume(bottom_s, gso, "BottomScinti_LV", reg)
g4.PhysicalVolume([0, 0, 0], [0, 0, 0], bottom_l, "BottomScinti", world_l, reg)

# --- GDML書き出し ---
w = gdml.Writer()
w.addDetector(reg)
w.write("../data/etcc_multi.gdml")
print("done")
