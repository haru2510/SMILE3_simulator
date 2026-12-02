// Geant4自身のオーバーラップ検査を行い、結果を(件数つきで見やすく)
// ファイルに書き出す最小プログラム。
// pyg4ometryのcheckOverlaps()(CGALの厳密演算)とは別アルゴリズム
// (配置済みソリッド表面上に点をサンプリングして内外判定する統計的手法)なので、
// 「pyg4ometry側はoverlap 0件でも、Geant4のナビゲータ視点では別」というケースを
// 確認するために用意した。
//
// /geometry/test/run UIコマンドは件数を返してくれない(テキストログに
// "OK!"を吐くだけ)ので、代わりに G4VPhysicalVolume::CheckOverlaps() を
// 全物理ボリュームに対して直接呼び、真偽値を集計して件数を出す。
// これは実際に checkOverlaps=true でPVを置くときに使われるのと同じ判定ロジック。
//
// ついでにGDML読み込み(ソリッド構築)時に出る縮退ファセット警告
// (GeomSolids1001/1002)もG4VExceptionHandlerで横取りして件数を数える。
#include "G4GDMLParser.hh"
#include "G4VUserDetectorConstruction.hh"
#include "G4VPhysicalVolume.hh"
#include "G4PhysicalVolumeStore.hh"
#include "FTFP_BERT.hh"
#include "G4RunManagerFactory.hh"
#include "G4VExceptionHandler.hh"
#include "G4ExceptionHandler.hh"
#include "G4StateManager.hh"
#include <string>
#include <vector>
#include <map>
#include <fstream>
#include <iomanip>
#include <cstdlib>
#include <regex>

class GeomTestDetectorConstruction : public G4VUserDetectorConstruction {
public:
    explicit GeomTestDetectorConstruction(std::string gdmlFile) : fGdmlFile(std::move(gdmlFile)) {}
    G4VPhysicalVolume* Construct() override {
        G4GDMLParser parser;
        parser.Read(fGdmlFile, false); // スキーマ検証は無効化
        return parser.GetWorldVolume();
    }
private:
    std::string fGdmlFile;
};

// --- ソリッド構築時に出るG4Exception(縮退ファセット等)の集計 ---
struct ExceptionStats {
    long total = 0;
    std::map<std::string, long> byCode; // 例: "GeomSolids1001"
};
ExceptionStats g_excStats;

// GeomVol1002(オーバーラップ)の重なり量を単位別に集計(2026-08-27追加)。
// descriptionの "... by <数値> <単位> ..." パターンから単位を抜き出し、
// fm/nm/Ang/um/mm等ごとの件数をresult.txtにも出力できるようにする
// (以前このスクリプト実行の都度、標準出力をgrepして手作業で集計していたのを
// 結果ファイル自体に含めるようにした)。
std::map<std::string, long> g_overlapUnitCounts;

class TallyingExceptionHandler : public G4VExceptionHandler {
public:
    G4bool Notify(const char* originOfException, const char* exceptionCode,
                  G4ExceptionSeverity severity, const char* description) override {
        g_excStats.total++;
        g_excStats.byCode[exceptionCode]++;
        // オーバーラップ(GeomVol1002)は重なり量が分かる詳細メッセージなので
        // 素通りさせず表示する(それ以外の大量の縮退ファセット等はうるさいので出さない)
        std::string code(exceptionCode);
        if (code == "GeomVol1002") {
            G4cout << "\n[overlap detail] " << description << G4endl;
            static const std::regex byRe(R"(by\s+[0-9.eE+-]+\s+(\w+))");
            std::cmatch m;
            if (std::regex_search(description, m, byRe)) {
                g_overlapUnitCounts[m[1].str()]++;
            } else {
                g_overlapUnitCounts["(不明)"]++;
            }
        }
        // 実際にabortするかどうかの判断は自作せず、Geant4本来の
        // デフォルトハンドラに委譲する(2026-08-27、geom_navtest.ccで
        // 「自作ハンドラがG4自身のイベント自動中断を握りつぶす」不具合が
        // 見つかったため、同じ構造のこちらも念のため揃えた)。
        return fDefault.Notify(originOfException, exceptionCode, severity, description);
    }
private:
    G4ExceptionHandler fDefault;
};

int main(int argc, char** argv) {
    // 引数: <GDMLファイル> <出力ファイル> <サンプリング点数/ボリューム>
    // 【2026-08-26】デフォルトを1000→5000に引き上げ。SMILE3_for_G4の
    // 与圧容器(bottom_1atm⟷bottom_3atm)の実在する重なりが、300点は
    // もちろん1000点でも見逃されていた実例が見つかったため
    // (3000点で初めて検出、10000点でも同じ1件のみで頭打ち=3000あれば
    // 十分だが安全マージンを見て5000をデフォルトにした)。CheckOverlaps()は
    // ボリューム表面にランダムに点を撒いて判定する方式なので、大きい曲面
    // ソリッドで重なりが局所的・狭い場合は点数が少ないと本当に見逃しうる。
    std::string gdmlFile = argc > 1 ? argv[1] : "SMILE3_for_G4_v4import_test8.gdml";
    std::string outFile = argc > 2 ? argv[2] : "SMILE3_for_G4_v4import_test8_result.txt";
    int resolution = argc > 3 ? std::atoi(argv[3]) : 5000;

    G4StateManager::GetStateManager()->SetExceptionHandler(new TallyingExceptionHandler());

    auto runManager = G4RunManagerFactory::CreateRunManager(G4RunManagerType::Serial);
    runManager->SetUserInitialization(new GeomTestDetectorConstruction(gdmlFile));
    runManager->SetUserInitialization(new FTFP_BERT());
    runManager->Initialize();

    // --- オーバーラップ検査: 全物理ボリュームを走査し、実際に件数を数える ---
    auto pvStore = G4PhysicalVolumeStore::GetInstance();
    int nChecked = 0, nOverlap = 0;
    std::vector<std::string> overlappingVolumes;
    for (auto pv : *pvStore) {
        nChecked++;
        // resolution点/ボリューム、tolerance=0、verboseで詳細もG4coutに出す、
        // 1ボリュームあたり最大1件エラー報告(件数だけ知りたいので十分)
        G4bool hasOverlap = pv->CheckOverlaps(resolution, 0.0, true, 1);
        if (hasOverlap) {
            nOverlap++;
            overlappingVolumes.push_back(pv->GetName());
        }
    }

    // --- 結果をファイルに書き出す ---
    std::ofstream ofs(outFile);
    ofs << "==================== geom_test result ====================\n";
    ofs << "GDML file          : " << gdmlFile << "\n";
    ofs << "resolution          : " << resolution << " points/volume\n";
    ofs << "\n";
    ofs << "[overlaps]\n";
    ofs << "  volumes checked   : " << nChecked << "\n";
    ofs << "  volumes w/overlap : " << nOverlap << " / " << nChecked
        << "  (" << std::fixed << std::setprecision(3)
        << (nChecked ? 100.0 * nOverlap / nChecked : 0.0) << "%)\n";
    if (!overlappingVolumes.empty()) {
        ofs << "  -- overlapping volumes --\n";
        for (auto& n : overlappingVolumes) ofs << "    " << n << "\n";
    }
    ofs << "\n";
    ofs << "  -- overlap magnitude breakdown (by unit) --\n";
    for (auto& kv : g_overlapUnitCounts) {
        ofs << "    " << std::left << std::setw(10) << kv.first << kv.second << "\n";
    }
    ofs << "\n";
    ofs << "[degenerate facet warnings during solid construction]\n";
    ofs << "  total warnings    : " << g_excStats.total << "\n";
    for (auto& kv : g_excStats.byCode) {
        ofs << "    " << std::left << std::setw(20) << kv.first << kv.second << "\n";
    }
    ofs << "============================================================\n";
    ofs.close();

    G4cout << "\nResult written to: " << outFile << G4endl;
    G4cout << "Overlaps: " << nOverlap << " / " << nChecked << " volumes, "
           << "degenerate facet warnings: " << g_excStats.total << G4endl;

    delete runManager;
    return 0;
}
