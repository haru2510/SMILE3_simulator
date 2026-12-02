// geantino(無相互作用の"透過テスト用"粒子)をグリッド状に大量発射し、
// ナビゲータが退化ファセット等でスタック(行き詰まる)しないかを確認する。
// geantinoはどの物理リストでも一切のプロセスが付与されない
// (輸送=G4Transportationのみが働く)ので、詰まりが起きればそれは
// 純粋にジオメトリ/ナビゲーションの問題だと切り分けられる。
//
// G4VExceptionHandlerを差し込んで、発生したG4Exceptionを
// 種類(exceptionCode)・重大度(severity)・関連ボリューム名ごとに集計し、
// 最後に全イベント数に対する割合(%)で表示する。
#include "G4GDMLParser.hh"
#include "G4VUserDetectorConstruction.hh"
#include "G4VPhysicalVolume.hh"
#include "G4VUserPrimaryGeneratorAction.hh"
#include "G4ParticleGun.hh"
#include "G4ParticleTable.hh"
#include "G4Event.hh"
#include "FTFP_BERT.hh"
#include "G4RunManagerFactory.hh"
#include "G4UImanager.hh"
#include "G4SystemOfUnits.hh"
#include "G4VExceptionHandler.hh"
#include "G4ExceptionHandler.hh"
#include "G4StateManager.hh"
#include "G4UserEventAction.hh"
#include <cstdlib>
#include <iostream>
#include <map>
#include <string>
#include <regex>
#include <iomanip>
#include <string>
#include <chrono>
#include <vector>

// Nイベントごとに経過時間・進捗率を表示する(2026-08-27追加、長時間実行の
// 進捗確認用)。
class ProgressEventAction : public G4UserEventAction {
public:
    ProgressEventAction(int total, int interval)
        : fTotal(total), fInterval(interval), fStart(std::chrono::steady_clock::now()) {}
    void BeginOfEventAction(const G4Event*) override {
        fEventStart = std::chrono::steady_clock::now();
    }
    void EndOfEventAction(const G4Event* ev) override {
        int id = ev->GetEventID();
        double eventMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - fEventStart).count();
        // 1発ごとに時間がかかったものだけ表示する(閾値100ms)。定期的な
        // 進捗表示も兼ねる(interval毎)。
        if (id % fInterval == 0 || eventMs > 100.0) {
            double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - fStart).count();
            G4cout << "PROGRESS " << id << "/" << fTotal << " ("
                   << std::fixed << std::setprecision(1) << (100.0 * id / fTotal)
                   << "%) elapsed=" << elapsed << "s  thisEvent=" << eventMs << "ms" << G4endl;
        }
    }
private:
    int fTotal, fInterval;
    std::chrono::steady_clock::time_point fStart;
    std::chrono::steady_clock::time_point fEventStart;
};

class NavTestDetectorConstruction : public G4VUserDetectorConstruction {
public:
    explicit NavTestDetectorConstruction(std::string gdmlFile) : fGdmlFile(std::move(gdmlFile)) {}
    G4VPhysicalVolume* Construct() override {
        G4GDMLParser parser;
        parser.Read(fGdmlFile, false); // スキーマ検証は無効化
        return parser.GetWorldVolume();
    }
private:
    std::string fGdmlFile;
};

// axis=0:X方向, 1:Y方向, 2:Z方向 にビームを飛ばし、
// 残り2軸をpitch間隔でhalfRangeの範囲グリッドスキャンする
class GridGeantinoGeneratorAction : public G4VUserPrimaryGeneratorAction {
public:
    GridGeantinoGeneratorAction(int axis, double pitch, double halfRange, double launchEdge,
                                 double centreU = 0.0, double centreV = 0.0)
        : fAxis(axis), fPitch(pitch), fHalfRange(halfRange), fLaunchEdge(launchEdge),
          fCentreU(centreU), fCentreV(centreV) {
        fGun = new G4ParticleGun(1);
        auto particle = G4ParticleTable::GetParticleTable()->FindParticle("geantino");
        fGun->SetParticleDefinition(particle);
        fGun->SetParticleEnergy(1.0 * GeV);
        fN = static_cast<int>(2 * halfRange / pitch) + 1;
    }
    ~GridGeantinoGeneratorAction() override { delete fGun; }

    void GeneratePrimaries(G4Event* anEvent) override {
        int id = anEvent->GetEventID();
        int i = id / fN;
        int j = id % fN;
        // centreU/centreVは既知の問題箇所(peekパーツ等)の周辺だけを狭く
        // 高精度スキャンするためのオフセット(2026-08-27追加)。省略時0でこれまで通り原点中心。
        double u = fCentreU - fHalfRange + i * fPitch;
        double v = fCentreV - fHalfRange + j * fPitch;
        G4ThreeVector pos, dir;
        // 【2026-08-26】発射点はhalfRangeから独立させ、必ずワールド内側になる
        // 値を明示的に渡すこと。以前はedge=halfRange+50mmとしていたが、
        // SMILE3_for_G4.gdml(ワールド半径1000mm)でhalfRange=1000mmを指定した
        // ところedge=1050mmとなりワールド外から発射する形になってしまい、
        // 「ワールド外から発射するとナビゲータが極端に遅くなる/詰まる」という
        // gdml_test.cc側で以前発見したのと同じ問題を踏んで、100発ですら
        // 完走に数分〜timeoutという速度になった。ワールド内側(例:
        // worldHalfSize-50mm)から発射すれば100発で6.7秒に短縮された。
        double edge = fLaunchEdge;
        if (fAxis == 0) {
            pos = G4ThreeVector(-edge, u, v);
            dir = G4ThreeVector(1, 0, 0);
        } else if (fAxis == 1) {
            pos = G4ThreeVector(u, -edge, v);
            dir = G4ThreeVector(0, 1, 0);
        } else {
            pos = G4ThreeVector(u, v, -edge);
            dir = G4ThreeVector(0, 0, 1);
        }
        fGun->SetParticlePosition(pos);
        fGun->SetParticleMomentumDirection(dir);
        fGun->GeneratePrimaryVertex(anEvent);
    }

    int GetN() const { return fN; }

private:
    G4ParticleGun* fGun;
    int fAxis;
    double fPitch, fHalfRange, fLaunchEdge, fCentreU, fCentreV;
    int fN;
};

// --- G4Exceptionの集計ハンドラ ---------------------------------------
struct ExceptionStats {
    long total = 0;
    std::map<std::string, long> byCode;      // 例: "GeomNav1002"
    std::map<std::string, long> bySeverity;  // 例: "JustWarning"
    std::map<std::string, long> byVolume;    // "Current phys volume" から抽出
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

        // "Current  phys volume: 'xxx'" をdescriptionから抜き出す
        static const std::regex volRe(R"(Current\s+phys volume:\s*'([^']+)')");
        std::cmatch m;
        if (std::regex_search(description, m, volRe)) {
            g_stats.byVolume[m[1].str()]++;
        } else {
            g_stats.byVolume["(不明/該当なし)"]++;
        }

        // 実際にabortするかどうかの判断は自作せず、Geant4本来の
        // デフォルトハンドラに委譲する(2026-08-27、自作ハンドラが
        // 「常にfalse」を返すことでG4自身のEventMustBeAborted時の
        // 自動イベント中断そのものを握りつぶしていたと判明したため。
        // 集計はここでの副作用として行うのみで、中断可否の判断自体は
        // 一切再実装しない)。
        return fDefault.Notify(originOfException, exceptionCode, severity, description);
    }
private:
    G4ExceptionHandler fDefault;
};

int main(int argc, char** argv) {
    // 引数: <GDMLファイル> <axis:0=X,1=Y,2=Z> <pitch mm> <halfRange mm> <launchEdge mm>
    // launchEdge/halfRangeは省略可(下記デフォルト参照)だが、
    // 【必ずワールドの内側になる値を明示的に渡すこと】。ワールド外から
    // 発射すると、以前gdml_test.cc側で見つかった「ナビゲータが極端に
    // 遅くなる/詰まる」問題を踏む(SMILE3_for_G4.gdmlのワールド半径
    // 1000mmに対しhalfRange=1000mm→デフォルトedge=1050mmが外側に出て
    // 100発ですら完走しなかった実例あり)。
    // <centreU> <centreV>を追加指定すると、原点ではなくその点を中心に
    // 狭い範囲(halfRangeを小さく)を高精度スキャンできる(既知の問題箇所
    // 周辺だけを0.1mm等で調べたい場合用、2026-08-27追加)。
    std::string gdmlFile = argc > 1 ? argv[1] : "SMILE3_for_G4_v4import_test8.gdml";
    int axis = argc > 2 ? std::atoi(argv[2]) : 2;              // 0=X,1=Y,2=Z
    double pitch = argc > 3 ? std::atof(argv[3]) : 2.0;        // mm
    // デフォルトのhalfRange/launchEdgeは検出器全体を確実にカバーできるよう
    // 軸ごとに変える(2026-08-27追加)。test8.gdmlの実測外形(pyg4ometryで
    // ワールド箱自体を除いた全ボリュームのバウンディングボックスを計測):
    // X=[-600.0,599.9]mm, Y=[-860.8,630.0]mm, Z=[-599.9,599.9]mm。
    // 走査面(残り2軸)がこの範囲を覆うように、X軸・Z軸走査時はhalfRange=900mm
    // (Yの-861mmまで余裕を持ってカバー)、Y軸走査時はhalfRange=600mm
    // (X/Zの±600mmとほぼ一致、余裕は小さい)とした。launchEdgeは3軸とも
    // 900mm(ワールド半径1000mmの内側、検出器本体[最大861mm]の外側)。
    double defaultHalfRange = (axis == 1) ? 600.0 : 900.0;     // mm
    double defaultLaunchEdge = 900.0;                          // mm
    double halfRange = argc > 4 ? std::atof(argv[4]) : defaultHalfRange;  // mm
    double launchEdge = argc > 5 ? std::atof(argv[5]) : defaultLaunchEdge;  // mm
    double centreU = argc > 6 ? std::atof(argv[6]) : 0.0;      // mm
    double centreV = argc > 7 ? std::atof(argv[7]) : 0.0;      // mm
    // <maxEvents> を追加指定すると、途中の特定イベント番号までで
    // BeamOnを打ち切れる(2026-08-27追加、特定の詰まりイベントを
    // 部分スキャンで狙い撃ちする用)。
    int maxEvents = argc > 8 ? std::atoi(argv[8]) : -1;

    G4StateManager::GetStateManager()->SetExceptionHandler(new TallyingExceptionHandler());

    auto runManager = G4RunManagerFactory::CreateRunManager(G4RunManagerType::Serial);
    runManager->SetUserInitialization(new NavTestDetectorConstruction(gdmlFile));
    runManager->SetUserInitialization(new FTFP_BERT());
    auto gen = new GridGeantinoGeneratorAction(axis, pitch, halfRange, launchEdge, centreU, centreV);
    runManager->SetUserAction(gen);
    runManager->Initialize();

    int nEvents = gen->GetN() * gen->GetN();
    if (maxEvents > 0 && maxEvents < nEvents) nEvents = maxEvents;
    G4cout << "GDML file: " << gdmlFile << G4endl;
    G4cout << "Firing " << nEvents << " geantinos along axis " << axis
           << " (pitch=" << pitch << "mm, halfRange=" << halfRange << "mm)" << G4endl;
    runManager->SetUserAction(new ProgressEventAction(nEvents, std::max(1, nEvents / 100)));
    runManager->BeamOn(nEvents);

    // --- 集計結果をパーセント表示 ---
    G4cout << "\n================ Exception summary ================" << G4endl;
    G4cout << "total events        : " << nEvents << G4endl;
    G4cout << "total exceptions     : " << g_stats.total
           << " (" << std::fixed << std::setprecision(3)
           << (100.0 * g_stats.total / nEvents) << "% of events)" << G4endl;

    G4cout << "\n--- by severity ---" << G4endl;
    for (auto& kv : g_stats.bySeverity) {
        G4cout << "  " << std::left << std::setw(24) << kv.first
               << kv.second << "  (" << std::fixed << std::setprecision(3)
               << (100.0 * kv.second / nEvents) << "% of events)" << G4endl;
    }

    G4cout << "\n--- by exception code ---" << G4endl;
    for (auto& kv : g_stats.byCode) {
        G4cout << "  " << std::left << std::setw(24) << kv.first
               << kv.second << "  (" << std::fixed << std::setprecision(3)
               << (100.0 * kv.second / nEvents) << "% of events)" << G4endl;
    }

    G4cout << "\n--- by physical volume ---" << G4endl;
    for (auto& kv : g_stats.byVolume) {
        G4cout << "  " << std::left << std::setw(40) << kv.first
               << kv.second << "  (" << std::fixed << std::setprecision(3)
               << (100.0 * kv.second / nEvents) << "% of events)" << G4endl;
    }
    G4cout << "=====================================================" << G4endl;

    delete runManager;
    return 0;
}
