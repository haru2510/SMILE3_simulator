#include "G4GDMLParser.hh"
#include "G4VUserDetectorConstruction.hh"
#include "G4VPhysicalVolume.hh"
#include "G4LogicalVolume.hh"
#include "G4LogicalVolumeStore.hh"
#include "G4UserLimits.hh"
#include "G4SystemOfUnits.hh"
#include "TFile.h"
#include "TTree.h"
#include "TRandom3.h"
#include "TH2F.h"
#include <vector>
#include <cmath>
#include <map>
#include <unordered_map>
#include <cstdlib>
#include <string>
#include <algorithm>

// 座標系: 出力(hit*, elec*)はすべてEricaNextの検出器座標 [mm]
// (EricaNext calib/detector_coordinates/README.md):
//   原点 = μ-PICの中央(基板の下の面)、X: 西→東、Y: 北→南、Z: 下向き(ドリフト方向)。
//   CAD(SM3_Inner_3atm.step、z上向き)との関係: X = y_CAD, Y = x_CAD, Z = 427.04 - z_CAD。
// このGDML(SMILE3_for_G4_v4import_test8の系統)のワールド座標(Y上向き)とCADの関係は
//   x_CAD = X_world, y_CAD = -Z_world, z_CAD = Y_world - 50
// (EricaNextのSTEPとtest8のSTEPで部品の外形を突き合わせ、HAなど432部品が0.05mm以内で一致。
//  ドリフトケージの天板・GEM_0も0.2mm以内で一致。μ-PICはtest8が1.45mm上にずれている)。
// よって EricaNext = (-Z_world, X_world, 477.04 - Y_world)。
static const double kZUpicCad = 427.04;      // mm, μ-PIC基板の下の面のz_CAD (EricaNextの定義)
static const double kWorldYOfCadZ0 = 50.0;   // mm, z_CAD=0 のワールドY
static G4ThreeVector WorldToEricaNext(const G4ThreeVector& w) {
    return G4ThreeVector(-w.z(), w.x(), kZUpicCad + kWorldYOfCadZ0 - w.y());
}

// GEMの位置 (EricaNext TOT_Skewness.z_gem_mm と同じ)。今の構成(GEM 1枚)は5mm。
// GDMLもこれに合わせ、CADのGEM_0の箔(Z≈10mm)を外してZ=5mmに箔を置いてある(step_to_gdml.py)。
// ドリフト距離・時間はこの面から測る(EricaNextは Z = pitch_z × (clock - offset) + Z_GEM で戻す)。
static const double kZGem = 5.0; // mm

// TPCのドリフト拡散パラメータ
// Magboltz計算値 (2atm, 145V/cm, ArCF4isoC4H10 95:3:2)
static const double kDiffTrans = 0.257671; // mm / sqrt(cm)  横方向(X,Y)
static const double kDiffLongi = 0.291246; // mm / sqrt(cm)  ドリフト方向(Z)

// 電離電子統計 (SMILE_tool_box TPC_emulator.cxx の値、ガス組成のみに依存)
// W値: Ar:CF4:iC4H10 = 95:3:2 の重み付き平均
static const double kWValueEV = 26.4 * 0.95 + 54.0 * 0.03 + 26.0 * 0.02; // eV/電子対
static const double kFanoFactor = 0.20;

// 読み出し: μ-PIC 4枚(パネル0〜3)、各パネルにアノード・カソード384本ずつ、ピッチ0.4mm。
// ストリップ番号はEricaNextと同じ通し番号(パネル×384 + パネル内の番号、0〜1535)。
// パネルと軸の対応は EricaNext TOT_Skewness::Get_TPC_XYZ の逆:
//   パネル0: X≥0, Y<0  アノード→X、カソード→Y
//   パネル1: X≥0, Y≥0  アノード→Y、カソード→X
//   パネル2: X<0,  Y≥0  アノード→X、カソード→Y
//   パネル3: X<0,  Y<0  アノード→Y、カソード→X
static const double kStripPitch = 0.4; // mm (400um)
static const int kStripsPerPanel = 384;
static const int kNumStrips = 4 * kStripsPerPanel; // アノード・カソードそれぞれ1536本
static const double kUpicHalfSize = kStripsPerPanel * kStripPitch; // mm (153.6mm)

// (X, Y) [mm] からアノード・カソードの通し番号を返す。μ-PICの外ならfalse。
static bool StripsAt(double x, double y, int& anode, int& cathode) {
    if (std::abs(x) >= kUpicHalfSize || std::abs(y) >= kUpicHalfSize) return false;
    auto idx = [](double v) { return static_cast<int>(std::floor(v / kStripPitch)); };
    int panel, a, c;
    if (x >= 0 && y < 0)       { panel = 0; a = idx(x);  c = idx(y + kUpicHalfSize); }
    else if (x >= 0)           { panel = 1; a = idx(y);  c = idx(kUpicHalfSize - x); }
    else if (y >= 0)           { panel = 2; a = idx(-x); c = idx(kUpicHalfSize - y); }
    else                       { panel = 3; a = idx(-y); c = idx(x + kUpicHalfSize); }
    a = std::min(std::max(a, 0), kStripsPerPanel - 1);
    c = std::min(std::max(c, 0), kStripsPerPanel - 1);
    anode = panel * kStripsPerPanel + a;
    cathode = panel * kStripsPerPanel + c;
    return true;
}

// ガス増幅ゲイン (GEM+uPIC合計、T2Kガスでの実機必要値)
// 1電子ごとのゆらぎは本来Polya分布(theta=0.5〜0.65)だが、簡略化のため
// theta=0近似の指数分布(平均1)でスケールする
static const double kGasGain = 2.0e4;

// パルス整形テンプレート (SMILE_tool_box実測データ IwakiTemp.root を流用)
// X軸=波形サンプルの乱数インデックス(0-1999), Y軸=パルス内の時間[ns](0-2499)
TH2F* g_iwakiTemplate = nullptr;

// ストリップ閾値 (SMILE_tool_box本家のDAC経路、実機回路図・較正値に基づく):
//   Vth用DAC(AD5640CRMZ-1)はDAC_Surveyを基準点(コード8192=2^13)としてVth_Anodeとの
//   差分を取り、後段2段のopamp(2枚目がopamp自身の電源±2.5Vで駆動)でレベル変換される。
//   コード8192を基準にした差分なので2^13、電圧側はAD5640CRMZ-1のネイティブフルスケール
//   2.5Vを使う。実機較正値 Vth_Anode=6000, DAC_Survey=9000 を使用:
//   vth_a = (DAC_Survey - Vth_Anode) / 2^13 * 2.5 = (9000-6000)/8192*2.5 ≈ 0.9155 V (電圧)
//   → XAOUT地点に換算した電圧相当値 = vth_a[mV] / 150(無次元のゲイン比) ≈ 6.1035 mV相当
//     (150はFE2009balの設計値: コンパレータ入力 = XAOUT信号の150倍)
// ゲイン・パルス整形を実装したことで、シミュレーション側の信号(gain×w_tmpの積算)も
// SMILEのSeedMap_XZと同じ「mV相当」の量になるので、この値をそのまま比較に使う
static const double kStripThresholdMv = 6.1035;

// 電子回路ノイズ + 32ストリップグループ化 (SMILE_tool_box TPC_emulator.cxxと同じ2段階構造):
//   ステージ1: 32本合計 + ノイズ(σ=baseline_fluc) > 閾値 → 通れば以下へ
//   ステージ2: 1本 + ノイズ/32 > 閾値 → 実際のヒット判定
// baseline_flucはSMILEの実測デフォルト値をそのまま使用
static const int kStripGroupSize = 32;
static const double kBaselineFluc = 21.481;

// ドリフト軸(Z)のタイムビン化パラメータ
// ドリフト速度は暫定値。Magboltz計算値 (2atm, 145V/cm, ArCF4isoC4H10 95:3:2) は
// 34.6017 um/ns だったが、145V/cmの出典が不明で、SMILE-2+実測(約0.383 mm/clock
// = 38.3 um/ns)より1割ほど遅いため、SMILE-3の実際のドリフト電場が分かるまで
// 39 um/ns にしておく。拡散係数(kDiffTrans/kDiffLongi)は145V/cmの計算値のまま。
static const double kDriftVelocity = 39.0e-3; // mm/ns (=39 um/ns)
static const double kTimeBinWidth = 10.0;        // ns/bin
static const int kNumTimeBins = 1024;

TFile* g_rootFile = nullptr;
TTree* g_tree = nullptr;
TRandom3* g_rndm = nullptr;
int g_eventID = 0;
bool g_triggered = false;
std::vector<double> g_hitX, g_hitY, g_hitZ, g_hitE; // G4ステップの真の値

// 電離電子1個ごとの拡散後の位置とエネルギー分配 (電子統計分解後)
std::vector<double> g_elecX, g_elecY, g_elecZ, g_elecE;

// 飛跡画像 (ストリップ番号, タイムビン, エネルギー) のスパース表現。
// imgX* = アノード、imgZ* = カソード (ブランチ名はplots/*.Cとの互換のため据え置き)。
// ストリップ番号は0〜1535の通し番号(StripsAt参照)。
std::vector<int> g_imgXStrip, g_imgXTime;
std::vector<double> g_imgXE;
std::vector<int> g_imgZStrip, g_imgZTime;
std::vector<double> g_imgZE;

class MyDetectorConstruction : public G4VUserDetectorConstruction {
public:
    G4VPhysicalVolume* Construct() override {
        G4GDMLParser parser;
        // test8のSTEPから src/step_to_gdml.py で作ったもの。3気圧容器の中は全部ガス
        // (VesselGas_LV)で、そのうちドリフト領域(TPC_LV、EricaNextの Z = 5.0〜316.5 mm)が有感。
        parser.Read("SMILE3_for_G4_v4import_test8_gas3.gdml", false); // スキーマ検証は無効化 (xerces-cがcern.chのリダイレクトを辿れず失敗するため)

        // TPC内の電離損失ステップを40umごとに強制的に区切る
        // (SMILE_tool_box SimpleETCC_Geo.cxx / SMILE_PhysicsList.cxx と同じ設定)
        G4LogicalVolume* tpcLV = G4LogicalVolumeStore::GetInstance()->GetVolume("TPC_LV");
        if (tpcLV) tpcLV->SetUserLimits(new G4UserLimits(40 * CLHEP::um));

        // ドリフトケージ導入(546個の兄弟ボリューム)後に発覚した問題への対処:
        // ワールド直下にTPCと546個の構造材パーツが平置きされていると、
        // G4Navigatorのボクセル最適化がTPCの境界を見逃し、粒子がTPCガスを
        //素通りしてしまう(トラッキング検証で確認済み: point_locate単体では
        // 正しくTPCと判定されるのに、実トラッキングだと境界チェックがスキップされる)。
        // SetSmartless()でボクセル分割を細かくして回避する(デフォルト2.0)。
        G4LogicalVolume* worldLV = parser.GetWorldVolume()->GetLogicalVolume();
        worldLV->SetSmartless(0.5);

        return parser.GetWorldVolume();
    }
};

#include "G4VUserPrimaryGeneratorAction.hh"
#include "G4ParticleGun.hh"
#include "G4ParticleTable.hh"
#include "G4SystemOfUnits.hh"
#include "G4ThreeVector.hh"
#include "G4Event.hh"

// EricaNextの座標の方向ベクトルをワールドの方向に直す (WorldToEricaNextの逆、平行移動なし)
static G4ThreeVector EricaNextDirToWorld(const G4ThreeVector& d) {
    return G4ThreeVector(d.y(), -d.z(), -d.x());
}

// 少数の代表方向×大量発射方式。TPCの中央付近を囲む球面上の1点(コマンドライン
// 引数で指定した方向)から、中央へ向けて撃つ。
// 中心はEricaNextの (0, 0, 167.79) mm (= ワールド (0, 309.25, 0))。
// 半径600mmは与圧容器の実測範囲(ワールドで X:±550, Y:125〜630, Z:±550)を
// 確実に超える(=常に容器の外から発射する)値として選定。
class MyPrimaryGeneratorAction : public G4VUserPrimaryGeneratorAction {
public:
    MyPrimaryGeneratorAction(const G4ThreeVector& outwardDirEricaNext) {
        fGun = new G4ParticleGun(1);  // 1イベントにつき1粒子

        G4ParticleDefinition* particle =
            G4ParticleTable::GetParticleTable()->FindParticle("gamma");
        fGun->SetParticleDefinition(particle);
        fGun->SetParticleEnergy(1.0 * MeV);

        G4ThreeVector unitDir = EricaNextDirToWorld(outwardDirEricaNext).unit();
        G4ThreeVector centre(0, 309.25 * mm, 0);
        double radius = 600.0 * mm;
        fGun->SetParticlePosition(centre + radius * unitDir);
        fGun->SetParticleMomentumDirection(-unitDir);  // 中心向き
    }
    ~MyPrimaryGeneratorAction() override { delete fGun; }

    void GeneratePrimaries(G4Event* anEvent) override {
        fGun->GeneratePrimaryVertex(anEvent);
    }

private:
    G4ParticleGun* fGun;
};

#include "G4UserSteppingAction.hh"
#include "G4UserEventAction.hh"
#include "G4Step.hh"
#include "G4Event.hh"

bool g_tpcHit = false;  // このイベントでTPCにヒットがあったかのフラグ
long g_diagTpcHitSteps = 0;   // 【診断用、2026-08-27】TPC内でdE>0だった全ステップ数
long g_diagTpcHitEvents = 0;  // 【診断用】g_tpcHitが立ったイベント数(重複防止用フラグと別カウント)
bool g_diagCountedThisEvent = false;

class MySteppingAction : public G4UserSteppingAction {
public:
    void UserSteppingAction(const G4Step* step) override {
        G4double edep = step->GetTotalEnergyDeposit();
        // 【2026-08-27 バグ修正】物理ボリューム名"TPC"ではなく論理ボリューム名"TPC_LV"で判定する。
        // TPCはAssemblyVolumeであるdrift_cage_flexの中に置かれているため、実行時に
        // G4AssemblyVolumeのインプリント処理で物理ボリューム名が"av_<N>_impr_<M>_TPC_LV_pv_<K>"
        // のように動的に書き換えられ、"TPC"と一致しなくなる(5000発全てdE検出0件という
        // 形で発覚。論理ボリューム名"TPC_LV"はGDML上に1つしか無くインプリントの影響も
        // 受けないため、安定して判定に使える)。
        G4String lvName = step->GetTrack()->GetVolume()->GetLogicalVolume()->GetName();

        if (lvName == "TPC_LV" && edep > 0) {
            g_diagTpcHitSteps++;
            if (!g_diagCountedThisEvent) { g_diagCountedThisEvent = true; g_diagTpcHitEvents++; }
            g_tpcHit = true;
            G4ThreeVector pos = WorldToEricaNext(step->GetTrack()->GetPosition() / CLHEP::mm);
            double edepKeV = edep / CLHEP::keV;
            g_hitX.push_back(pos.x());
            g_hitY.push_back(pos.y());
            g_hitZ.push_back(pos.z());
            g_hitE.push_back(edepKeV);

            // 電離電子数を統計的に決定 (W値 + Fano因子, SMILE_tool_box TPC_emulator.cxxと同じ手法)
            double edepEV = edep / CLHEP::eV;
            double meanN = edepEV / kWValueEV / kFanoFactor;
            int nPoisson = g_rndm->Poisson(meanN);
            int nElectrons = static_cast<int>(std::floor(nPoisson * kFanoFactor));
            if (nElectrons < 1) return; // このステップでは電離電子が生成されなかった

            double eachE = edepKeV / nElectrons;

            // ドリフト拡散スミアリング: sigma = coeff * sqrt(drift_length[cm])
            // ドリフト距離 = GEM(Z = kZGem)までの距離 [mm → cm]
            double driftCm = (pos.z() - kZGem) / 10.0;
            if (driftCm < 0) driftCm = 0;
            double sigmaT = kDiffTrans * std::sqrt(driftCm); // mm
            double sigmaL = kDiffLongi * std::sqrt(driftCm); // mm

            // 電子1個ずつ独立に拡散させる (X,Yが横方向、Zがドリフト方向)
            for (int e = 0; e < nElectrons; e++) {
                g_elecX.push_back(pos.x() + g_rndm->Gaus(0, sigmaT));
                g_elecY.push_back(pos.y() + g_rndm->Gaus(0, sigmaT));
                g_elecZ.push_back(pos.z() + g_rndm->Gaus(0, sigmaL));
                g_elecE.push_back(eachE);
            }
        }
    }
};

class MyEventAction : public G4UserEventAction {
public:
    void BeginOfEventAction(const G4Event*) override {
        g_tpcHit = false;
        g_diagCountedThisEvent = false;
        g_hitX.clear();
        g_hitY.clear();
        g_hitZ.clear();
        g_hitE.clear();
        g_elecX.clear();
        g_elecY.clear();
        g_elecZ.clear();
        g_elecE.clear();
        g_imgXStrip.clear();
        g_imgXTime.clear();
        g_imgXE.clear();
        g_imgZStrip.clear();
        g_imgZTime.clear();
        g_imgZE.clear();
    }
    void EndOfEventAction(const G4Event* event) override {
        g_eventID = event->GetEventID();
        g_triggered = BuildImageAndCheckTrigger();
        if (g_triggered) g_tree->Fill(); // 実機のDAQと同じく、トリガーを通ったイベントだけ記録する
    }

private:
    // 読み出し面をX方向・Z方向それぞれ独立のストリップ列とみなし、
    // 電子ごとにガス増幅ゲイン(ゆらぎ込み)とパルス波形テンプレートを適用して
    // 複数タイムビンに信号を分配する (SMILE_tool_box TPC_emulator.cxxと同じ手法)。
    // 1セルでも閾値(mV相当)を超えたらトリガー。
    bool BuildImageAndCheckTrigger() {
        std::unordered_map<int64_t, double> xCellSig, zCellSig;
        double delay = g_rndm->Uniform(10); // イベント全体で共通のタイミングジッタ

        for (size_t i = 0; i < g_elecX.size(); i++) {
            // ドリフト時間: GEM(Z = kZGem)までの距離から計算
            double driftTimeNs = (g_elecZ[i] - kZGem) / kDriftVelocity;
            if (driftTimeNs < 0) continue;
            int tOffset = static_cast<int>(std::floor(driftTimeNs));
            int timeBinBase = tOffset / 10;
            if (timeBinBase >= kNumTimeBins) continue;

            // xStrip = アノード、zStrip = カソードの通し番号
            int xStrip, zStrip;
            if (!StripsAt(g_elecX[i], g_elecY[i], xStrip, zStrip)) continue;

            // ガス増幅ゲイン (theta=0近似の指数分布でゆらぎを持たせる)
            double gain = g_rndm->Exp(1.0) * kGasGain;
            // 実測波形サンプル(2000通り)からランダムに1つ選ぶ
            int wIndex = static_cast<int>(g_rndm->Uniform(2000));

            for (int tIndex = 0; tIndex < 250; tIndex++) {
                double wtTime = delay + (driftTimeNs - tOffset) + tIndex * 10;
                int timeBin = timeBinBase + tIndex;
                if (wtTime >= 2500 || timeBin >= kNumTimeBins) break;

                double wTmp = g_iwakiTemplate->GetBinContent(wIndex + 1, static_cast<int>(wtTime) + 1);
                double signal = gain * wTmp;

                int64_t xKey = static_cast<int64_t>(xStrip) * 100000 + timeBin;
                int64_t zKey = static_cast<int64_t>(zStrip) * 100000 + timeBin;
                xCellSig[xKey] += signal;
                zCellSig[zKey] += signal;
            }
        }

        bool triggered = false;
        ApplyGroupNoiseAndFindHits(xCellSig, g_imgXStrip, g_imgXTime, g_imgXE, triggered);
        ApplyGroupNoiseAndFindHits(zCellSig, g_imgZStrip, g_imgZTime, g_imgZE, triggered);
        return triggered;
    }

    // 32本グループ化 + 2段階ノイズ判定 (SMILE_tool_box TPC_emulator.cxxと同じ構造):
    //   ステージ1: 32本合計 + ノイズ(σ=kBaselineFluc) > 閾値 → 通過したグループだけ以下へ
    //   ステージ2: 1本 + ノイズ/32 > 閾値 → 実際にヒットとして記録
    void ApplyGroupNoiseAndFindHits(std::unordered_map<int64_t, double>& cellSig,
                                     std::vector<int>& outStrip, std::vector<int>& outTime,
                                     std::vector<double>& outE, bool& triggered) {
        std::unordered_map<int64_t, double> groupSum;
        for (auto& kv : cellSig) {
            int strip = static_cast<int>(kv.first / 100000);
            int timeBin = static_cast<int>(kv.first % 100000);
            int group = strip / kStripGroupSize;
            int64_t gkey = static_cast<int64_t>(group) * 100000 + timeBin;
            groupSum[gkey] += kv.second;
        }

        for (auto& gkv : groupSum) {
            int group = static_cast<int>(gkv.first / 100000);
            int timeBin = static_cast<int>(gkv.first % 100000);
            double noise = g_rndm->Gaus(0, kBaselineFluc);
            if (gkv.second + noise <= kStripThresholdMv) continue; // ステージ1不通過

            for (int s = 0; s < kStripGroupSize; s++) {
                int strip = group * kStripGroupSize + s;
                int64_t skey = static_cast<int64_t>(strip) * 100000 + timeBin;
                auto it = cellSig.find(skey);
                double stripSig = (it != cellSig.end()) ? it->second : 0.0;
                double val = stripSig + noise / kStripGroupSize;
                if (val > kStripThresholdMv) {
                    outStrip.push_back(strip);
                    outTime.push_back(timeBin);
                    outE.push_back(val);
                    triggered = true;
                }
            }
        }
    }
};

#include "FTFP_BERT.hh"
#include "G4StepLimiterPhysics.hh"
#include "G4RunManagerFactory.hh"
#include "G4UImanager.hh"

int main(int argc, char** argv) {
    // 引数: <dirX> <dirY> <dirZ> [nEvents] [outFile]
    // <dirX,Y,Z>はTPC中心から見た「外向き」方向で、EricaNextの座標
    // (発射点=中心+600mm*この単位ベクトル、発射方向はその逆=中心向き)。
    // 省略時は(0,0,-1)=上(μ-PIC側)から、nEvents省略時5000、outFile省略時tpc_results.root。
    // 複数方向を別プロセスで並行実行し、方向ごとに別のROOTファイルへ出力できる。
    double dx = argc > 1 ? std::atof(argv[1]) : 0.0;
    double dy = argc > 2 ? std::atof(argv[2]) : 0.0;
    double dz = argc > 3 ? std::atof(argv[3]) : -1.0;
    int nEvents = argc > 4 ? std::atoi(argv[4]) : 5000;
    std::string outFile = argc > 5 ? argv[5] : "tpc_results.root";
    G4ThreeVector outwardDir(dx, dy, dz);

    // パルス整形テンプレートを読み込み、ファイルからヒストグラムを切り離す
    TFile* iwakiFile = TFile::Open("IwakiTemp.root");
    g_iwakiTemplate = (TH2F*)iwakiFile->Get("iwaki_template");
    g_iwakiTemplate->SetDirectory(0);
    iwakiFile->Close();

    g_rootFile = new TFile(outFile.c_str(), "RECREATE");
    g_rndm = new TRandom3(0);
    g_tree = new TTree("tpc", "TPC hit tree");
    g_tree->Branch("eventID", &g_eventID);
    g_tree->Branch("triggered", &g_triggered);
    g_tree->Branch("hitX", &g_hitX);
    g_tree->Branch("hitY", &g_hitY);
    g_tree->Branch("hitZ", &g_hitZ);
    g_tree->Branch("hitE", &g_hitE);
    g_tree->Branch("elecX", &g_elecX);
    g_tree->Branch("elecY", &g_elecY);
    g_tree->Branch("elecZ", &g_elecZ);
    g_tree->Branch("elecE", &g_elecE);
    g_tree->Branch("imgXStrip", &g_imgXStrip);
    g_tree->Branch("imgXTime", &g_imgXTime);
    g_tree->Branch("imgXE", &g_imgXE);
    g_tree->Branch("imgZStrip", &g_imgZStrip);
    g_tree->Branch("imgZTime", &g_imgZTime);
    g_tree->Branch("imgZE", &g_imgZE);

    auto runManager = G4RunManagerFactory::CreateRunManager(G4RunManagerType::Serial);

    auto physicsList = new FTFP_BERT();
    physicsList->RegisterPhysics(new G4StepLimiterPhysics());

    runManager->SetUserInitialization(new MyDetectorConstruction());
    runManager->SetUserInitialization(physicsList);
    runManager->SetUserAction(new MyPrimaryGeneratorAction(outwardDir));
    runManager->SetUserAction(new MySteppingAction());
    runManager->SetUserAction(new MyEventAction());

    runManager->Initialize();

    G4UImanager* UI = G4UImanager::GetUIpointer();
    UI->ApplyCommand("/tracking/verbose 0"); // 2026-08-27: 5000発の本番統計取得用に無効化(単発デバッグ時は1に戻す)

    G4cout << "Direction (outward from centre, EricaNext coordinates): (" << dx << "," << dy << "," << dz
           << ")  nEvents=" << nEvents << "  outFile=" << outFile << G4endl;

    runManager->BeamOn(nEvents);

    G4cout << "\n[DIAG] TPC内でdE>0だったステップ数: " << g_diagTpcHitSteps
           << " / TPCヒットがあったイベント数: " << g_diagTpcHitEvents << " / " << nEvents << G4endl;

    g_rootFile->cd();
    g_tree->Write();
    g_rootFile->Close();

    delete runManager;
    return 0;
}
