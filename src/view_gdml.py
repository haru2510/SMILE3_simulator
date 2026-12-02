import pyg4ometry.gdml as gdml
import pyg4ometry.visualisation as vis
import logging
logging.basicConfig(level=logging.DEBUG)

reader = gdml.Reader("../data/SMILE3_for_G4_v4import_test8.gdml")
reg = reader.getRegistry()
world_l = reg.getWorldVolume()

v = vis.VtkViewerColoured()
v.addLogicalVolumeRecursive(world_l)
v.view()
