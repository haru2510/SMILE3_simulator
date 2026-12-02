// 指定した(x,y,z)がどのボリュームに属しているかを、G4Navigatorで直接調べる。
#include "G4GDMLParser.hh"
#include "G4VUserDetectorConstruction.hh"
#include "G4VPhysicalVolume.hh"
#include "G4RunManagerFactory.hh"
#include "FTFP_BERT.hh"
#include "G4Navigator.hh"
#include "G4TransportationManager.hh"
#include <iostream>
#include <cstdlib>

class PointLocateDetectorConstruction : public G4VUserDetectorConstruction {
public:
    explicit PointLocateDetectorConstruction(std::string f) : fFile(std::move(f)) {}
    G4VPhysicalVolume* Construct() override {
        G4GDMLParser parser;
        parser.Read(fFile, false);
        return parser.GetWorldVolume();
    }
private:
    std::string fFile;
};

int main(int argc, char** argv) {
    std::string gdmlFile = argc > 1 ? argv[1] : "etcc_multi.gdml";
    double x = argc > 2 ? std::atof(argv[2]) : 0.0;
    double y = argc > 3 ? std::atof(argv[3]) : 0.0;
    double z = argc > 4 ? std::atof(argv[4]) : 150.0;

    auto runManager = G4RunManagerFactory::CreateRunManager(G4RunManagerType::Serial);
    runManager->SetUserInitialization(new PointLocateDetectorConstruction(gdmlFile));
    runManager->SetUserInitialization(new FTFP_BERT());
    runManager->Initialize();

    auto nav = G4TransportationManager::GetTransportationManager()->GetNavigatorForTracking();
    G4ThreeVector p(x * CLHEP::mm, y * CLHEP::mm, z * CLHEP::mm);
    auto vol = nav->LocateGlobalPointAndSetup(p);
    std::cout << "point (" << x << "," << y << "," << z << ") mm -> ";
    if (vol) {
        std::cout << "volume: " << vol->GetName()
                   << "  logical: " << vol->GetLogicalVolume()->GetName()
                   << "  material: " << vol->GetLogicalVolume()->GetMaterial()->GetName()
                   << std::endl;
    } else {
        std::cout << "OUTSIDE WORLD" << std::endl;
    }

    delete runManager;
    return 0;
}
