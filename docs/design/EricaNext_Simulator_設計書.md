# EricaNext シミュレーター統合 設計書（ドラフト v0.1）

> **ステータス:** ドラフト。「提案」と書いた項目はレビューで確定させる。「要決定」は §10 に一覧化。
> **対象読者:** EricaNext / SMILE-3 のソフトを触る共同エンジニア
> **作成:** 2026-09-25

---

## 1. 目的とゴール

SMILE-3 の Geant4 フルシミュレーター（現在は TPC のみ）にシンチレータ側を加え、**実機 DAQ と同じ raw ファイル形式**で出力する。出力は EricaNext の解析チェーンに**実データと同じように**入れる。

これで次のことができるようになる。

- シミュレーションと実データを**同じ解析コード**で処理し、直接比較できる
- 真値（truth）が分かっているデータで、再構成アルゴリズムを評価・デバッグできる

あわせて、これまで無かった EricaNext 本体の仕様（データ形式、モジュールの約束事、命名規則）もこの文書で初めて文書化する。

---

## 2. EricaNext の仕組み（現状）

### 2.1 フレームワーク: ANLNext

EricaNext は [ANLNext](https://github.com/odakahirokazu/ANLNext)（小高氏）の上に作られている。

| 概念 | 内容 |
| --- | --- |
| **モジュール** | `anlnext::BasicModule` を継承した C++ クラス。1モジュール＝1処理 |
| **チェーン** | Python スクリプトで `chain()` を呼んだ順に、各モジュールが1イベントずつ実行される |
| **ライフサイクル** | `mod_define`（パラメータ宣言）→ `mod_initialize` → `mod_begin_run` → イベントごとの `mod_analyze` → `mod_finalize` |
| **パラメータ** | `define_parameter("name", &member)` で宣言し、Python の `with_parameters({...})` で値を渡す |
| **モジュール間のデータ受け渡し** | 後段が `get_module("ReadData", &ptr)` で前段のポインタを取り、`const` getter で読む。共有バッファ（bank）は使わない |
| **イベントフラグ (evs)** | `define_evs` / `set_evs` / `evs("...")` で、イベント単位の真偽フラグをモジュール間で共有する |
| **出力** | `SaveFile` モジュールが TFile を持ち、各モジュールは自分の名前の TDirectory にヒストグラムを作る |
| **Python バインディング** | SWIG（`pyext/EricaPy.i`）。モジュールを追加したら、ここにも1行足す必要がある |

> ⚠️ 旧 SMILE_tool_box の Erica は**旧 ANL**（`SModule`、`bnk->SetBank` による共有バンク、`evs->Set`）で書かれていて、世代が違う。旧コードを移植するときは、bank 経由のやり取りを getter に書き換える必要がある。

### 2.2 現在のモジュール構成

```mermaid
flowchart LR
  SF[SaveFile] --> RD[ReadData]
  RD --> CF[CalcFADC] --> TC[TPC_Calibration] --> TOT[TOT_Skewness]
  RD --> HCG[HA_CenterGravity] --> HAC[HA_Calc]
  HAC --> RC[Reconstruct]
  TC --> RC
```

| モジュール | 役割 | 入力 | 主な出力（getter / evs） |
| --- | --- | --- | --- |
| SaveFile | 出力 ROOT ファイルの管理 | – | `GetDirectory()` |
| ReadData | raw ファイルの読み込みとイベント ID の同期 | raw ファイル群 | `Get_Anode_Hits()`, `Get_TPC_FADC()`, `Get_ADC_HA2p()` / `Anode_Data`, `Cathode_Data`, `ClearPulse80256` |
| CalcFADC | FADC のベースライン計算と電荷積分 | ReadData | `FADC_NoHit` |
| TPC_Calibration | TPC のエネルギー較正 | CalcFADC | – |
| TOT_Skewness | 飛跡の TOT とスキューネス解析 | ReadData ほか | `TOT_*` |
| HA_CenterGravity | シンチの重心演算 | ReadData | `HA2p_SingleHit` ほか |
| HA_Calc | シンチの位置とエネルギー（MDF） | HA_CenterGravity | `DetEng()`, `Det_X/Y/Z()` |
| Reconstruct | コンプトン再構成 | HA_Calc, TPC_Calibration | `NotConformEnergy` |

### 2.3 raw データ形式（★シミュレーターとの契約）

**これまで仕様書が無かったので、EricaNext の `ReadData` のソースから逆算して書いた。** 実機 DAQ 担当者の確認待ち（要決定 Q1）。

#### ディレクトリとファイル名

```
<data_dir>/                       # 実機では run_YYYYMMDDTHHMMSSZ/
  tpc_enc_a{ID:02d}_{N:05d}.raw   # アノード側エンコーダ ID=00..31
  tpc_enc_c{ID:02d}_{N:05d}.raw   # カソード側
  HA{ID:02d}_{N:05d}.raw          # シンチ(ClearPulse 80256) ID=01..36
```

- `N` はファイル分割の連番（00000 から）。ReadData はファイルの終わりに来ると、自動で次の番号のファイルを開く
- ReadData は `*_00000.raw` があるかどうかでボードの有無を判定する

> ⚠️ **旧 SMILE_tool_box の EmuWrite2p は `uTPC_anode1_00000.raw` という旧形式の名前で書き出す**ので、EricaNext では読めない。新しい Writer では上の命名を使う。

#### TPC エンコーダ（Iwaki board）: ビッグエンディアン、32bit ワード単位

| 順 | 内容 | 備考 |
| --- | --- | --- |
| 1 | `0xEB901964` | イベントヘッダ |
| 2 | `N_trg` | トリガーカウンタ。`event_id=True` のときのイベント ID |
| 3 | `N_time` | 時刻カウンタ |
| 4 | `N_gso` | 下位29bitが `event_id=False` のときのイベント ID |
| 5 | FADC 512 clock × 2 word | word0 = ch0<<16 \| ch1、word1 = ch2<<16 \| ch3（各10bit、`&0x3ff`） |
| 6 | 1 word | バージョン（読み飛ばされる。旧 Writer は `0x16031400`） |
| 7 | {clock word + ヒット 4 word} × 最大1024回 | ヒット 4 word = 4チップ × 32ストリップのビット列（1エンコーダ＝128ストリップ）。非 reverse 時は最初の word がチップ3 |
| 8 | `0x75504943` | フッタ（ASCII で "uPIC"） |

- ヘッダ直後の4 word の次がいきなりフッタなら、ヒット無しの空イベントとして扱われる
- `reverse_TPC=True` のときは、チャンネル順とビット順が入れ替わる（`TPC_Encoder.cxx` を参照）

#### シンチ HA（ClearPulse 80256）: 56 byte / イベント

| byte | 内容 |
| --- | --- |
| 0–1 | `0xEB9x`（上位12bit でヘッダを判定） |
| 2–3 | パケット ID |
| 4–7 | イベント ID（下位29bit） |
| 8–55 | 24ch × 16bit：bit13 = NG フラグ、下位12bit = ADC 値 |

- ch から物理位置への対応は `RD_CP80256.cxx` の `offset[24]` 配列にある（6 PMT × 4ch）

#### イベントの同期（重要）

ReadData は全ボードの「次のイベント ID」を読み、**全ボードの ID が揃うまで遅れているボードを読み進める**。そのため次の2点を守る必要がある。

- **シミュレーターは、トリガーしたイベントごとに、存在する全ボードへ1イベントずつ書く**（ヒットが無ければ空イベントを書く）
- 旧 EmuWrite2p は `N_trg` を常に `1` 固定で書いているので、`event_id=True` で読むと ID が揃わない。新しい Writer では `N_trg` と `N_gso` の両方に通し番号を入れる

### 2.4 現状の課題

- 仕様書が無い（本書で補う）
- 検出器の数値がコードに直書きされている（`512`, `1024`, `128*12`, `4*12` など）。枚数を変えるたびにコードを直している（直近のコミット「枚数変更に対応」がその例）
- 設定が Python スクリプトの中にあり、過去の `data_dir` がコメントアウトで大量に残っている
- 命名規則がバラバラ（`m_FileName` / `Pitch_X` / `N_anode` / `anode_hits_` が混在）
- シミュレーター側（D_ETCC）は git 管理されておらず、変更履歴がコメント（「2026-08-27 変更」など）として残っている

---

## 3. 既存資産

| 資産 | 内容 | 本設計での扱い |
| --- | --- | --- |
| D_ETCC `gdml_test.cc` | GDML を読む Geant4。TPC の電離、拡散、ゲイン、パルス整形、32本グループのノイズ、閾値まで入っている | 物理の中身は流用し、構造は §4 に沿って作り直す |
| SMILE_tool_box `SimpleETCC` | 旧 ANL 上の Geant4 モジュール | 構造の参考 |
| SMILE_tool_box `TPC_emulator` / `Emu_HA` | TPC 応答と HA 応答のエミュレータ（FADC 生成を含む） | FADC と HA の応答の参考として移植 |
| SMILE_tool_box `EmuWrite2p` | raw の書き出し（TPC_FileManager / HA_FileManager） | バイト列の組み立て部分を流用。ファイル名と `N_trg` は修正する |
| `IwakiTemp.root` | 実測のパルス波形テンプレート | そのまま使う（データファイルとして管理する） |

---

## 4. 全体アーキテクチャ（提案）

### 4.1 設計原則

1. **raw ファイルを唯一の契約にする。** ReadData から見て、シミュレーションと実データを区別できないようにする。解析チェーンにはシミュレーション用の分岐を入れない。
2. **物理（Geant4）と検出器応答（digitize）を分ける。** Geant4 は重いが、閾値やゲインは何度も調整したい。間にファイルを挟み、digitize だけをやり直せるようにする。
3. **数値はコードに書かず、設定ファイルに書く**（§5）。
4. **真値は raw とは別ファイルに出し、イベント ID で紐づける。**

### 4.2 3段構成

```mermaid
flowchart LR
  subgraph S1[Stage 1: 物理シミュレーション]
    G4[Geant4 実行ファイル<br/>ジオメトリ=GDML]
  end
  subgraph S2[Stage 2: 検出器応答 = EricaNext モジュール]
    RSH[ReadSimHits] --> TD[TPC_Digitizer]
    RSH --> SD[Scinti_Digitizer]
    TD --> TRG[SimTrigger]
    SD --> TRG
    TRG --> RW[RawWriter]
  end
  subgraph S3[Stage 3: 既存の解析チェーン（変更なし）]
    RD[ReadData] --> ANA[CalcFADC → ... → Reconstruct]
  end
  G4 -- sim_hits.root --> RSH
  RW -- "*.raw (実機と同じ形式)" --> RD
  TRG -- sim_truth.root --> EV[評価用 ReadSimTruth]
  RD -.イベントID.- EV
```

| Stage | 中身 | 出力 | 検出器の読み出し仕様に依存するか |
| --- | --- | --- | --- |
| 1. Geant4 | 粒子輸送。有感ボリューム内のステップ（位置、dE、時刻、粒子、親の情報）を検出器のローカル座標で記録 | `sim_hits.root` | **しない**（ストリップ数やゲインを知らない） |
| 2. Digitize | TPC：電離 → 拡散 → ゲイン → 波形 → 閾値 → ストリップ/FADC。シンチ：発光 → PMT/HA → ADC。トリガーとコインシデンス | raw 一式、`sim_truth.root` | する |
| 3. 解析 | 既存の EricaNext チェーン | 解析結果 | – |

**Stage 1 の実装方法（要決定 Q5）:**

- **案A（推奨、フェーズ1）:** EricaNext リポジトリ内の独立した Geant4 実行ファイル（`source/sim/`）にする。今の `gdml_test.cc` からの移行が一番小さく、EricaNext 本体のビルドに Geant4 依存を持ち込まずに済む。
- **案B（将来）:** ComptonSoft の `anlgeant4` を使い、Geant4 自体を ANLNext モジュールにする。1本の Python スクリプトで全部回せるが、依存が重い。

どちらを選んでも Stage 2 以降は同じなので、後から乗り換えられる。

### 4.3 リポジトリ構成（提案）

```
EricaNext/
├── source/
│   ├── modules/               # 既存の解析モジュール
│   │   └── Sim/               # 新規: ReadSimHits, TPC_Digitizer, Scinti_Digitizer,
│   │                          #       SimTrigger, RawWriter, ReadSimTruth
│   ├── common/                # 新規: RawFormat.h（ファームで決まっている定数）, DetectorConfig（設定読み込み）
│   └── sim/                   # 新規: Geant4 実行ファイル（Stage 1）
├── config/                    # 新規: 設定ファイル（§5）
│   ├── detector/SMILE3.json
│   ├── gas/ArCF4iC4H10_95-3-2_2atm.json
│   └── electronics/SMILE3_FE2009bal.json
├── geometry/                  # 新規: GDML と STEP→GDML 変換スクリプト（§6）
├── data/templates/            # IwakiTemp.root など
├── run_script/
└── docs/                      # 本設計書、raw 形式仕様
```

---

## 5. 設定ファイル（パラメータ）の管理

### 5.1 数値の3分類

| 分類 | 例 | 置き場所 |
| --- | --- | --- |
| **ファームウェアや形式で決まる定数** | FADC 512 clock、最大1024 clock、1チップ32ストリップ、ヘッダ値 | `source/common/RawFormat.h`（`constexpr`） |
| **検出器や物理の値**（実機によって変わる、測定値で更新される） | ストリップピッチ、エンコーダ数、ガス組成、W値、ドリフト速度、拡散係数、ゲイン、閾値 DAC | `config/*.json` |
| **実行ごとの値** | 入力ファイル、イベント数、乱数シード、線源 | Python の run スクリプト |

**規則:** 2番目の分類の数値を `.cxx` / `.cc` に書かない。モジュールは設定ファイルのパスをパラメータとして受け取る。

### 5.2 形式: JSON（提案）

- Python は標準ライブラリで読める。C++ は既に依存に入っている Boost の `property_tree` で読めるので、新しい依存が増えない
- **キー名に単位を付ける**（既存の `pitch_x_mm_per_strip` を踏襲）
- **各値に出典を書く**（Magboltz の条件、較正の日付、回路図など）

```json
{
  "name": "ArCF4iC4H10_95-3-2_2atm_145Vcm",
  "composition": {"Ar": 0.95, "CF4": 0.03, "iC4H10": 0.02},
  "pressure_atm": 2.0,
  "drift_field_V_per_cm": 145.0,
  "w_value_eV": 26.4,
  "fano_factor": 0.20,
  "drift_velocity_mm_per_ns": 0.0346017,
  "diffusion_trans_mm_per_sqrt_cm": 0.257671,
  "diffusion_longi_mm_per_sqrt_cm": 0.291246,
  "source": "Magboltz (tools/gascalc/gascalc.C), 2026-08"
}
```

### 5.3 再現性

シミュレーションの出力ディレクトリ（`sim_YYYYMMDDTHHMMSSZ_<tag>/`）ごとに `run_info.json` を置き、次の情報を残す。

- 使った設定ファイル一式のコピー
- GDML ファイル名とそのハッシュ
- git commit、Geant4/ROOT のバージョン
- 乱数シード、線源、イベント数

---

## 6. ジオメトリ入力の規約

### 6.1 流れ

`CAD (STEP)` → `geometry/tools/step_to_gdml.py` → `GDML` → 検証（重なりチェック、geantino スキャン）→ 採用

- **GDML を唯一の正とする。** Geant4 の C++ でジオメトリを組まない
- ファイル名は `geometry/SMILE3/SMILE3_v<major>.<minor>.gdml` とする（`import_test8` のような名前は付けない）。変更点は git の履歴に残す
- **採用前に重なりチェックを通すこと。** 現在使っている `SMILE3_for_G4_v4import_test8.gdml` は **9510 ボリュームのうち 2352（24.7%）で重なり**が出ている（`data/SMILE3_for_G4_v4import_test8_result.txt`）

### 6.2 ボリュームの命名（必須）

今の GDML のボリューム名は CAD が自動で付けたもの（`l_0_1_1_88_9`、`コンポーネント2` など）で、コードから有感部を特定できない。**有感ボリュームと主要な構造体には、意味のある論理ボリューム名を付ける。**

| 対象 | 論理ボリューム名 | copy number |
| --- | --- | --- |
| TPC ガス（有感部） | `TPC_Gas_LV` | 0 |
| シンチの結晶ピクセル | `Scinti_Pixel_LV` | `HA_ID*1000 + PMT*100 + pixel`（案、要決定 Q3） |
| 与圧容器、ドリフトケージなど | `Vessel_*`, `DriftCage_*` | – |

- 有感部は**論理ボリューム名で判定する**。物理ボリューム名は AssemblyVolume の展開時に `av_N_impr_M_...` に書き換えられるので使えない（実際にこれでハマった）
- 物質名は NIST 名、またはガス設定の名前と一致させる

### 6.3 座標系

- **検出器ローカル座標を定義し、Stage 1 の出力はすべてその座標系で出す。** 変換は Geant4 の touchable（`GetHistory()->GetTopTransform()`）で、TPC ガスボリュームのローカル座標に直す
- ワールド座標の定数（`kTpcAnodeZ = 458.001` など）や、`pos.y()` と `pos.z()` の手動入れ替えはしない。今のコードでは GDML を差し替えるたびに軸の割り当てを2回手で直していて、バグの原因になっている
- TPC ローカル座標の定義（案、要決定 Q4）：原点は読み出し面の中心、+Z はドリフト方向（アノード → カソード）、X はアノードストリップが測る軸、Y はカソードストリップが測る軸

---

## 7. コーディング規約（提案）

### 7.1 命名

ANLNext と ComptonSoft の書き方に合わせる。

| 対象 | 規則 | 例 |
| --- | --- | --- |
| クラス、モジュール | PascalCase。サブシステム接頭辞の `_` は可（既存に合わせる） | `TPC_Digitizer`, `RawWriter` |
| メンバ変数 | `m_` + PascalCase | `m_StripPitch`, `m_Hits` |
| ローカル変数、関数引数 | lowerCamelCase | `driftTime`, `nElectrons` |
| メソッド | PascalCase | `GetAnodeHits()` |
| 定数（`constexpr`） | `k` + PascalCase | `kFadcClocks`, `kStripsPerChip` |
| モジュールパラメータ（Python 側のキー） | snake_case + 単位 | `strip_pitch_mm`, `config_file` |
| JSON のキー | snake_case + 単位 | `drift_velocity_mm_per_ns` |
| evs フラグ | `<サブシステム>_<条件>` PascalCase | `TPC_NoHit`, `Sim_Triggered` |
| ヒストグラム | モジュール名の TDirectory の下に置く | `TPC_Digitizer/StripSignal` |

既存モジュールの名前は、この規約だけを理由に変えない（Python スクリプトとの互換性を壊すため）。触るときに少しずつ合わせる。

### 7.2 単位

- EricaNext 内部では **mm、ns、keV** に統一する
- Geant4 側では CLHEP の単位を使い、`sim_hits.root` に書く境界で `/CLHEP::mm` のように割って上記の単位に揃える

### 7.3 実装

- C++17 で書く。`new[]` の配列ではなく `std::vector` を使う（既存コードの `TPC_Encoder **Anode` のような書き方は新規コードでは避ける）
- getter は `const` 参照を返す
- グローバル変数は使わない（今の `gdml_test.cc` の `g_*` は、クラスのメンバに移す）
- 乱数は `TRandom3` を1つ使い、シードをパラメータで受け取る

### 7.4 コメントと履歴

- コメントには**なぜそうしたか**と**値の出典**を書く
- 「2026-08-27 変更」のような**変更履歴は git のコミットメッセージに書く**。コードには残さない

### 7.5 モジュールごとのドキュメント

新しいモジュールを作ったら、ヘッダ先頭（または Notion の子ページ）に次の表を書く。

| 項目 | 内容 |
| --- | --- |
| 役割 | 1行 |
| 前提モジュール | `get_module` するもの |
| パラメータ | 名前、型、単位、デフォルト値 |
| 提供する getter | 返り値の意味と単位 |
| 定義する evs | 立つ条件 |

---

## 8. 検証方針

| テスト | 内容 | 合格条件 |
| --- | --- | --- |
| **往復テスト** | 既知のヒットを RawWriter で書き、ReadData で読み戻す | ストリップ、クロック、FADC、ADC、イベント ID がビット単位で一致 |
| ジオメトリ | 重なりチェック、geantino スキャン | 重なり 0、有感ボリュームを通過すること |
| 物理の妥当性 | 線源シミュレーションと実データの比較（FADC 波高、TOT、飛跡長、HA スペクトル） | 分布が再現していること（基準はレビューで決める） |
| 再現性 | 同じシード、同じ設定で2回実行 | 出力が一致 |

---

## 9. 開発フェーズ

| フェーズ | 内容 | 完了条件 |
| --- | --- | --- |
| **P0** | 本設計書と raw 形式仕様のレビュー、§10 の決定、D_ETCC を git 管理下に置く | 仕様が確定 |
| **P1** | `RawFormat.h` と `RawWriter` を作り、往復テストを通す（入力は手で作ったヒット） | ReadData が読める |
| **P2** | `gdml_test.cc` を Stage 1（hits 出力、ローカル座標）と `TPC_Digitizer`（config 駆動、FADC 生成付き）に分ける | TPC のみのシミュレーションで EricaNext が完走する |
| **P3** | GDML のシンチ部分に名前を付ける → `Scinti_Digitizer` → HA 出力 | HA_Calc までが完走する |
| **P4** | `SimTrigger`（TPC とシンチのコインシデンス）、`sim_truth.root`、`ReadSimTruth` | Reconstruct の結果を真値と比べられる |
| **P5** | 実データとの比較とチューニング | §8 の物理妥当性を満たす |

---

## 10. 要決定事項

| # | 論点 | 選択肢 / 現状 | 決める人 |
| --- | --- | --- | --- |
| Q1 | raw 形式（§2.3）が実機と一致しているか | ReadData のソースから逆算した。DAQ 側の仕様と照合が必要 | DAQ 担当 |
| Q2 | TPC のエンコーダ構成 | シミュレーターは 128×6=768 本と仮定しているが、EricaNext は `128*12` 本と `4*12` ch（4パネル × 3エンコーダ）を前提にしている。SMILE-3 でのアノード/カソードのエンコーダ ID と枚数を決める | TPC 担当 |
| Q3 | シンチの構成 | HA の数と ID、PMT とピクセルの配置、copy number の付け方 | シンチ担当 |
| Q4 | 検出器ローカル座標の定義 | §6.3 の案でよいか | 全員 |
| Q5 | Stage 1 の実装方法 | 案A 独立実行ファイル（推奨） / 案B anlgeant4 | 全員 |
| Q6 | 設定ファイルの形式 | JSON（推奨） / YAML / ROOT の TEnv | 全員 |
| Q7 | イベント ID の方式 | `event_id=True`（N_trg）と `False`（N_gso）のどちらを標準にするか。シミュレーターは両方に同じ値を入れる | DAQ 担当 |
| Q8 | `reverse_TPC` | シミュレーション出力は非 reverse を標準にしてよいか | TPC 担当 |
| Q9 | 命名規約（§7.1） | 案でよいか。既存モジュールをリネームするか | 全員 |
