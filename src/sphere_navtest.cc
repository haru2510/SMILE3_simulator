// geantinoをワールド内側の球面上に均等分布(Fibonacciスフィア)させ、
// 各点から「内側(球の中に向かう)」という条件だけを満たすランダムな方向へ
// 撃ち込む網羅的なナビゲーションテスト(2026-08-27、方向を中心固定から
// 内向き半球内のランダムに変更)。
// geom_navtest.cc(3軸グリッドスキャンのみ)より方向のカバレッジが広い。
// 使い方: <GDMLファイル> <球の半径mm> <発射点数> <中心x> <中心y> <中心z>
#include "G4GDMLParser.hh"
#include "G4VUserDetectorConstruction.hh"
#include "G4VPhysicalVolume.hh"
#include "G4VUserPrimaryGeneratorAction.hh"
#include "G4ParticleGun.hh"
#include "G4ParticleTable.hh"
#include "G4Event.hh"
#include "FTFP_BERT.hh"
#include "G4RunManagerFactory.hh"
#include "G4SystemOfUnits.hh"
#include "Randomize.hh"
#include "G4RandomDirection.hh"
#include "G4VExceptionHandler.hh"
#include "G4ExceptionHandler.hh"
#include "G4StateManager.hh"
#include <cstdlib>
#include <iostream>
#include <map>
#include <string>
#include <regex>
#include <iomanip>
#include <cmath>
#include <chrono>

class NavTestDetectorConstruction : public G4VUserDetectorConstruction {
public:
    explicit NavTestDetectorConstruction(std::string gdmlFile) : fGdmlFile(std::move(gdmlFile)) {}
    G4VPhysicalVolume* Construct() override {
        G4GDMLParser parser;
        parser.Read(fGdmlFile, false);
        return parser.GetWorldVolume();
    }
private:
    std::string fGdmlFile;
};

// Fibonacciスフィア: N点を球面上にほぼ均等に配置する定番アルゴリズム。
// golden angle (~137.5度)で経度を進めながら緯度を単調変化させる。
class SphereGeantinoGeneratorAction : public G4VUserPrimaryGeneratorAction {
public:
    SphereGeantinoGeneratorAction(double radius, int nPoints, G4ThreeVector centre)
        : fRadius(radius), fN(nPoints), fCentre(centre) {
        fGun = new G4ParticleGun(1);
        auto particle = G4ParticleTable::GetParticleTable()->FindParticle("geantino");
        fGun->SetParticleDefinition(particle);
        fGun->SetParticleEnergy(1.0 * GeV);
    }
    ~SphereGeantinoGeneratorAction() override { delete fGun; }

    void GeneratePrimaries(G4Event* anEvent) override {
        int id = anEvent->GetEventID();
        static const double goldenAngle = M_PI * (3.0 - std::sqrt(5.0));
        double y = 1.0 - (2.0 * id) / (fN - 1.0);  // +1 to -1
        double radiusAtY = std::sqrt(std::max(0.0, 1.0 - y * y));
        double theta = goldenAngle * id;
        double x = std::cos(theta) * radiusAtY;
        double z = std::sin(theta) * radiusAtY;

        G4ThreeVector surfacePoint = fCentre + fRadius * G4ThreeVector(x, y, z);
        G4ThreeVector inwardNormal = (fCentre - surfacePoint).unit();

        // 「内側(球の中に向かう)」という条件だけを課し、方向自体はランダムにする。
        // 球面上に一様なランダム方向を生成し、内向き半球でなければ反転させる
        // (反転しても分布の一様性は保たれる)。Geant4の乱数エンジンは
        // このプログラムでは明示的にシードしていないため、同じ引数で
        // 実行すれば毎回同じ方向列が再現される(non-reproducibleにはならない)。
        G4ThreeVector dir = G4RandomDirection();
        if (dir.dot(inwardNormal) < 0) dir = -dir;

        fGun->SetParticlePosition(surfacePoint);
        fGun->SetParticleMomentumDirection(dir);
        fGun->GeneratePrimaryVertex(anEvent);
    }

private:
    G4ParticleGun* fGun;
    double fRadius;
    int fN;
    G4ThreeVector fCentre;
};

struct ExceptionStats {
    long total = 0;
    std::map<std::string, long> byCode;
    std::map<std::string, long> bySeverity;
    std::map<std::string, long> byVolume;
};

ExceptionStats g_stats;

const char* SeverityName(G4ExceptionSeverity sev) {
    switch (sev) {
        case FatalException: return "FatalException";
        case FatalErrorInArgument: return "FatalErrorInArgument";
        case RunMustBeAborted: return "RunMustBeAborted";
        case EventMustBeAborted: return "EventMustBeAborted";
        case JustWarning: return "JustWarning";
        default: return "IgnoreTheIssue";
    }
}

class TallyingExceptionHandler : public G4VExceptionHandler {
public:
    G4bool Notify(const char* originOfException, const char* exceptionCode,
                  G4ExceptionSeverity severity, const char* description) override {
        g_stats.total++;
        g_stats.byCode[exceptionCode]++;
        g_stats.bySeverity[SeverityName(severity)]++;

        static const std::regex volRe(R"(Current\s+phys volume:\s*'([^']+)')");
        std::cmatch m;
        if (std::regex_search(description, m, volRe)) {
            g_stats.byVolume[m[1].str()]++;
        } else {
            g_stats.byVolume["(不明/該当なし)"]++;
        }
        // 実際にabortするかどうかの判断は自作せず、Geant4本来の
        // デフォルトハンドラに委譲する(2026-08-27、geom_navtest.cc/
        // geom_test.ccで見つかった「自作ハンドラが常にfalseを返すことで
        // G4自身のEventMustBeAborted時の自動イベント中断を握りつぶす」
        // 不具合と同じ構造だったため、こちらも合わせて修正)。
        return fDefault.Notify(originOfException, exceptionCode, severity, description);
    }
private:
    G4ExceptionHandler fDefault;
};

int main(int argc, char** argv) {
    // 引数: <GDMLファイル> <半径mm> <発射点数> <中心x> <中心y> <中心z>
    std::string gdmlFile = argc > 1 ? argv[1] : "SMILE3_for_G4_v3.gdml";
    double radius = argc > 2 ? std::atof(argv[2]) : 900.0;
    int nPoints = argc > 3 ? std::atoi(argv[3]) : 2000;
    double cx = argc > 4 ? std::atof(argv[4]) : 0.0;
    double cy = argc > 5 ? std::atof(argv[5]) : 100.0;
    double cz = argc > 6 ? std::atof(argv[6]) : 0.0;

    G4StateManager::GetStateManager()->SetExceptionHandler(new TallyingExceptionHandler());

    auto runManager = G4RunManagerFactory::CreateRunManager(G4RunManagerType::Serial);
    runManager->SetUserInitialization(new NavTestDetectorConstruction(gdmlFile));
    runManager->SetUserInitialization(new FTFP_BERT());
    auto gen = new SphereGeantinoGeneratorAction(radius, nPoints, G4ThreeVector(cx, cy, cz));
    runManager->SetUserAction(gen);
    runManager->Initialize();

    G4cout << "GDML file: " << gdmlFile << G4endl;
    G4cout << "Firing " << nPoints << " geantinos inward from sphere (radius=" << radius
           << "mm, centre=(" << cx << "," << cy << "," << cz << "))" << G4endl;

    auto t0 = std::chrono::steady_clock::now();
    runManager->BeamOn(nPoints);
    auto t1 = std::chrono::steady_clock::now();
    double elapsedSec = std::chrono::duration<double>(t1 - t0).count();

    G4cout << "\n================ Exception summary ================" << G4endl;
    G4cout << "total events        : " << nPoints << G4endl;
    G4cout << "elapsed time         : " << elapsedSec << " s" << G4endl;
    G4cout << "total exceptions     : " << g_stats.total
           << " (" << std::fixed << std::setprecision(3)
           << (100.0 * g_stats.total / nPoints) << "% of events)" << G4endl;

    G4cout << "\n--- by severity ---" << G4endl;
    for (auto& kv : g_stats.bySeverity) {
        G4cout << "  " << std::left << std::setw(24) << kv.first
               << kv.second << "  (" << std::fixed << std::setprecision(3)
               << (100.0 * kv.second / nPoints) << "% of events)" << G4endl;
    }

    G4cout << "\n--- by exception code ---" << G4endl;
    for (auto& kv : g_stats.byCode) {
        G4cout << "  " << std::left << std::setw(24) << kv.first
               << kv.second << "  (" << std::fixed << std::setprecision(3)
               << (100.0 * kv.second / nPoints) << "% of events)" << G4endl;
    }

    G4cout << "\n--- by physical volume (top entries only if many) ---" << G4endl;
    for (auto& kv : g_stats.byVolume) {
        G4cout << "  " << std::left << std::setw(40) << kv.first
               << kv.second << "  (" << std::fixed << std::setprecision(3)
               << (100.0 * kv.second / nPoints) << "% of events)" << G4endl;
    }
    G4cout << "=====================================================" << G4endl;
    G4cout << "RUNTIME_SECONDS " << elapsedSec << G4endl;

    delete runManager;
    return 0;
}
