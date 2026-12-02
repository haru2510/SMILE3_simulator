import pyg4ometry.convert as convert
convert.stl2gdml('simple_ETCC.stl', 'simple_ETCC.gdml', worldMaterial='G4_AIR', solidMaterial='G4_Al')
print('done')
