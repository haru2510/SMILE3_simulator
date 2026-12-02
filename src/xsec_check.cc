// 1MeVガンマ線がTPCガス中で相互作用(コンプトン散乱等)する確率を、
// Geant4自身の物理テーブル(G4EmCalculator)から直接計算する。
// トリガー率(観測値)が物理的に妥当かどうかの目安にするための検証ツール。
#include "G4GDMLParser.hh"
#include "G4VUserDetectorConstruction.hh"
#include "G4VPhysicalVolume.hh"
#include "G4LogicalVolumeStore.hh"
#include "FTFP_BERT.hh"
#include "G4RunManagerFactory.hh"
#include "G4EmCalculator.hh"
#include "G4Gamma.hh"
#include "G4SystemOfUnits.hh"
#include <iostream>
#include <cmath>
#include <string>

class XDetectorConstruction : public G4VUserDetectorConstruction {
public:
    explicit XDetectorConstruction(std::string f) : fFile(std::move(f)) {}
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
    double energyMeV = argc > 2 ? std::atof(argv[2]) : 1.0;
    double pathLengthMm = argc > 3 ? std::atof(argv[3]) : 298.0;

    auto runManager = G4RunManagerFactory::CreateRunManager(G4RunManagerType::Serial);
    runManager->SetUserInitialization(new XDetectorConstruction(gdmlFile));
    runManager->SetUserInitialization(new FTFP_BERT());
    runManager->Initialize();
    runManager->BeamOn(0); // MaterialCutsCoupleを確定させるためのダミーラン

    auto tpcLV = G4LogicalVolumeStore::GetInstance()->GetVolume("TPC_LV");
    if (!tpcLV) {
        std::cout << "TPC_LV not found!" << std::endl;
        return 1;
    }
    auto material = tpcLV->GetMaterial();
    std::cout << "material: " << material->GetName()
              << "  density: " << material->GetDensity() / (g / cm3) << " g/cm3" << std::endl;

    G4EmCalculator calc;
    double energy = energyMeV * MeV;

    // 各プロセスごとの平均自由行程(mm)を取得
    double totalMFP_inv = 0;
    for (const char* proc : {"compt", "phot", "Rayl", "conv"}) {
        double mfp = calc.GetMeanFreePath(energy, G4Gamma::Definition(), proc, material);
        std::cout << "  " << proc << " mean free path: " << mfp / mm << " mm";
        if (mfp > 0 && mfp < 1e30) {
            totalMFP_inv += 1.0 / mfp;
            std::cout << "  (P(interact in " << pathLengthMm << "mm) = "
                      << (1.0 - std::exp(-pathLengthMm * mm / mfp)) * 100.0 << "%)";
        }
        std::cout << std::endl;
    }

    double totalMFP = totalMFP_inv > 0 ? 1.0 / totalMFP_inv : 1e30;
    double pInteract = 1.0 - std::exp(-pathLengthMm * mm / totalMFP);
    std::cout << "\n=== combined ===" << std::endl;
    std::cout << "total mean free path: " << totalMFP / mm << " mm" << std::endl;
    std::cout << "P(at least one interaction in " << pathLengthMm << "mm gas path) = "
              << pInteract * 100.0 << "%" << std::endl;

    delete runManager;
    return 0;
}
