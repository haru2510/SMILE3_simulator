import sys
import pyg4ometry, pyg4ometry.pyoce as pyoce, pyg4ometry.geant4 as g4
import pyg4ometry.visualisation as vis
_o=g4.Registry.addPhysicalVolume; c={}
def p(self,v):
    if v.name in self.physicalVolumeDict:
        b=v.name; n=c.get(b,1)
        while f"{b}_dup{n}" in self.physicalVolumeDict: n+=1
        v.name=f"{b}_dup{n}"; c[b]=n+1
    return _o(self,v)
g4.Registry.addPhysicalVolume=p
step, out = sys.argv[1], sys.argv[2]
r=pyoce.Reader(step); fs=r.freeShapes()
w=pyoce.pythonHelpers.get_TDataStd_Name_From_Label(fs.Value(1))
reg=pyg4ometry.convert.oce2Geant4(r.shapeTool,w,{},[],{})
VESSEL={"upper_3atm","bottom_3atm","bottom_1atm"}
ws=g4.solid.Box("manualWorldSolid",2000,2000,2000,reg,"mm")
world=g4.LogicalVolume(ws,"G4_Galactic","manualWorld",reg)
for dv in reg.logicalVolumeDict[w].daughterVolumes:
    if dv.logicalVolume.name not in VESSEL: world.add(dv)
reg.setWorld(world.name)
v=vis.VtkViewerColoured(); v.addLogicalVolumeRecursive(world); v.setRandomColours()
v.renWin.SetOffScreenRendering(1)
v.renWin.SetSize(1200,1000)
cam=v.ren.GetActiveCamera()
v.ren.ResetCamera(); cam.Elevation(28); cam.Azimuth(35); cam.OrthogonalizeViewUp(); v.ren.ResetCamera(); cam.Zoom(1.3)
v.view(interactive=False)
v.exportScreenShot(out); print("written", out)
