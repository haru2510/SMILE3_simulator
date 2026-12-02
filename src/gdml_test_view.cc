#include "G4GDMLParser.hh"
#include "G4VUserDetectorConstruction.hh"
#include "G4VPhysicalVolume.hh"

class MyDetectorConstruction : public G4VUserDetectorConstruction {
public:
    G4VPhysicalVolume* Construct() override {
        G4GDMLParser parser;
        parser.Read("etcc_multi.gdml", false); // スキーマ検証は無効化 (xerces-cがcern.chのリダイレクトを辿れず失敗するため)
        return parser.GetWorldVolume();
    }
};

#include "G4VUserPrimaryGeneratorAction.hh"
#include "G4ParticleGun.hh"
#include "G4ParticleTable.hh"
#include "G4SystemOfUnits.hh"
#include "G4ThreeVector.hh"
#include "G4Event.hh"

class MyPrimaryGeneratorAction : public G4VUserPrimaryGeneratorAction {
public:
    MyPrimaryGeneratorAction() {
        fGun = new G4ParticleGun(1);  // 1イベントにつき1粒子

        G4ParticleDefinition* particle =
            G4ParticleTable::GetParticleTable()->FindParticle("gamma");
        fGun->SetParticleDefinition(particle);
        fGun->SetParticleEnergy(1.0 * MeV);
        fGun->SetParticlePosition(G4ThreeVector(0, 0, -95 * mm));
        fGun->SetParticleMomentumDirection(G4ThreeVector(0, 0, 1));
    }
    ~MyPrimaryGeneratorAction() override { delete fGun; }

    void GeneratePrimaries(G4Event* anEvent) override {
        fGun->GeneratePrimaryVertex(anEvent);
    }

private:
    G4ParticleGun* fGun;
};

#include "FTFP_BERT.hh"
#include "G4RunManagerFactory.hh"
#include "G4UImanager.hh"
#include "G4VisExecutive.hh"
#include "G4UIExecutive.hh"

int main(int argc, char** argv) {
    auto runManager = G4RunManagerFactory::CreateRunManager(G4RunManagerType::Serial);

    runManager->SetUserInitialization(new MyDetectorConstruction());
    runManager->SetUserInitialization(new FTFP_BERT());
    runManager->SetUserAction(new MyPrimaryGeneratorAction());

    runManager->Initialize();

    auto visManager = new G4VisExecutive();
    visManager->Initialize();

    G4UIExecutive* ui = new G4UIExecutive(argc, argv);

    G4UImanager* UI = G4UImanager::GetUIpointer();
    UI->ApplyCommand("/control/execute vis.mac");

    ui->SessionStart();

    delete ui;
    delete visManager;
    delete runManager;
    return 0;
}

