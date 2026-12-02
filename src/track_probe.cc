// 指定した(x,y)からz=600でgeantinoを-Z方向に撃ち、通過したボリュームを
// 全部リストする診断ツール。TPCの境界がすり抜けられていないか確認するため。
#include "G4GDMLParser.hh"
#include "G4VUserDetectorConstruction.hh"
#include "G4VPhysicalVolume.hh"
#include "G4VUserPrimaryGeneratorAction.hh"
#include "G4ParticleGun.hh"
#include "G4ParticleTable.hh"
#include "G4Event.hh"
#include "G4UserSteppingAction.hh"
#include "G4Step.hh"
#include "FTFP_BERT.hh"
#include "G4RunManagerFactory.hh"
#include "G4SystemOfUnits.hh"
#include <iostream>
#include <cstdlib>
#include <string>

class TPDetectorConstruction : public G4VUserDetectorConstruction {
public:
    explicit TPDetectorConstruction(std::string f) : fFile(std::move(f)) {}
    G4VPhysicalVolume* Construct() override {
        G4GDMLParser parser;
        parser.Read(fFile, false);
        return parser.GetWorldVolume();
    }
private:
    std::string fFile;
};

double g_x, g_y, g_z0, g_dx, g_dy, g_dz;
class TPGeneratorAction : public G4VUserPrimaryGeneratorAction {
public:
    TPGeneratorAction() {
        fGun = new G4ParticleGun(1);
        auto p = G4ParticleTable::GetParticleTable()->FindParticle("geantino");
        fGun->SetParticleDefinition(p);
        fGun->SetParticleEnergy(1.0 * GeV);
        fGun->SetParticlePosition(G4ThreeVector(g_x * mm, g_y * mm, g_z0 * mm));
        fGun->SetParticleMomentumDirection(G4ThreeVector(g_dx, g_dy, g_dz));
    }
    void GeneratePrimaries(G4Event* anEvent) override { fGun->GeneratePrimaryVertex(anEvent); }
private:
    G4ParticleGun* fGun;
};

class TPSteppingAction : public G4UserSteppingAction {
public:
    void UserSteppingAction(const G4Step* step) override {
        auto pos = step->GetPostStepPoint()->GetPosition();
        auto vol = step->GetPostStepPoint()->GetPhysicalVolume();
        std::cout << "  step -> z=" << pos.z() / mm << "mm  volume="
                  << (vol ? vol->GetName() : "OutOfWorld") << std::endl;
    }
};

int main(int argc, char** argv) {
    // 引数: <GDMLファイル> <x> <y> <z> <dx> <dy> <dz>
    std::string gdmlFile = argc > 1 ? argv[1] : "SMILE3_for_G4_v4import_test8.gdml";
    g_x = argc > 2 ? std::atof(argv[2]) : 0.0;
    g_y = argc > 3 ? std::atof(argv[3]) : 0.0;
    g_z0 = argc > 4 ? std::atof(argv[4]) : 600.0;
    g_dx = argc > 5 ? std::atof(argv[5]) : 0.0;
    g_dy = argc > 6 ? std::atof(argv[6]) : 0.0;
    g_dz = argc > 7 ? std::atof(argv[7]) : -1.0;

    auto runManager = G4RunManagerFactory::CreateRunManager(G4RunManagerType::Serial);
    runManager->SetUserInitialization(new TPDetectorConstruction(gdmlFile));
    runManager->SetUserInitialization(new FTFP_BERT());
    runManager->SetUserAction(new TPGeneratorAction());
    runManager->SetUserAction(new TPSteppingAction());
    runManager->Initialize();

    std::cout << "probing from (" << g_x << "," << g_y << "," << g_z0 << ") dir=("
              << g_dx << "," << g_dy << "," << g_dz << ")" << std::endl;
    runManager->BeamOn(1);

    delete runManager;
    return 0;
}
