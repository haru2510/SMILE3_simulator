#include "G4GDMLParser.hh"
#include "G4VUserDetectorConstruction.hh"
#include "G4VPhysicalVolume.hh"
#include "G4PhysicalVolumeStore.hh"
#include "FTFP_BERT.hh"
#include "G4RunManagerFactory.hh"
#include <iostream>
#include <string>

class FPDetectorConstruction : public G4VUserDetectorConstruction {
public:
    explicit FPDetectorConstruction(std::string f) : fFile(std::move(f)) {}
    G4VPhysicalVolume* Construct() override {
        G4GDMLParser parser;
        parser.Read(fFile, false);
        return parser.GetWorldVolume();
    }
private:
    std::string fFile;
};

int main(int argc, char** argv) {
    std::string gdmlFile = argv[1];
    std::string needle = argv[2];
    auto runManager = G4RunManagerFactory::CreateRunManager(G4RunManagerType::Serial);
    runManager->SetUserInitialization(new FPDetectorConstruction(gdmlFile));
    runManager->SetUserInitialization(new FTFP_BERT());
    runManager->Initialize();

    auto store = G4PhysicalVolumeStore::GetInstance();
    for (auto pv : *store) {
        std::string name = pv->GetName();
        if (name.find(needle) != std::string::npos) {
            auto t = pv->GetTranslation();
            std::cout << name << "  translation(rel. to mother)=(" << t.x() << "," << t.y() << "," << t.z()
                      << ")  mother=" << (pv->GetMotherLogical() ? pv->GetMotherLogical()->GetName() : "none")
                      << std::endl;
        }
    }
    delete runManager;
    return 0;
}
