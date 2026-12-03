# SMILE3 simulator (D_ETCC)

SMILE-3 の ETCC（電子飛跡検出型コンプトンカメラ）を Geant4 でシミュレーションするコード。
今は **TPC 部分だけ**が実装されている。実機の CAD（STEP）から作ったジオメトリを読み、TPC の電離 → 拡散 → ガス増幅 → パルス整形 → ストリップ閾値・トリガーまでを、実機の DAQ ソフト（SMILE_tool_box の `TPC_emulator.cxx` など）に合わせて再現している。

- 作業ログ（詳細・試行錯誤込み）: Notion「SMILE３　ソフト開発 / SMILE3 simulator 製作ログ」
- 今後の設計（EricaNext への統合）: [docs/design/EricaNext_Simulator_設計書.md](docs/design/EricaNext_Simulator_設計書.md)
- 旧環境での作業ログ: [docs/build_log.html](docs/build_log.html)（2026-08-24 以前。[docs/handoff_prompt.md](docs/handoff_prompt.md) も同時期の内容で、旧ジオメトリ前提なので古い）

> 状況は 2026-08-27 時点の検証結果と、2026-09-25 の設計書をもとに書いている。

| 与圧容器込みの全体 | 容器の殻を外した中身 | ドリフトケージ単体 |
| --- | --- | --- |
| ![与圧容器の全体](docs/images/vessel_overview.png) | ![容器内の全体組立](docs/images/full_assembly.png) | ![ドリフトケージ](plots/step_drift_cage_flex.png) |
| test8、正面から | test8、斜め上から。`upper_3atm` / `bottom_3atm` / `bottom_1atm` を除いた | 4 面のサイドパネル + 抵抗分割のフレキ基板。`drift_cage_flex_v2`（2026-08-25） |

実機の CAD（STEP）を pyg4ometry で変換して表示した画像。左と中央は、今シミュレーションで使っている `SMILE3_for_G4_v4import_test8.step` から撮ったもの（左は `src/view_step.py --screenshot`、中央は殻を除いて視点を変えた `docs/images/render_interior.py`）。右はドリフトケージを最初に取り込んだときの版。

---

## 1. 現状のまとめ

| 項目 | 状態 |
| --- | --- |
| ジオメトリ（CAD → GDML） | ✅ 実機 STEP（`SMILE3_for_G4_v4import_test8`）を GDML 化して使用中。ただし 538 部品中 230 部品が材質未割り当て（真空） |
| TPC の物理・検出器応答 | ✅ 電離、拡散、ゲイン、パルス整形、32 本グループのノイズ、2 段階閾値、トリガーまで実装 |
| TPC のトリガー率の妥当性 | ✅ +Y 方向 5000 発では理論値と統計誤差内で一致。⚠️ 6 方向 × 10 万発では ±Y 方向だけ理論値より高く、原因は未調査 |
| ジオメトリのナビゲーション健全性 | ✅ geantino スキャンで深刻なエラー 0.01% 以下 |
| シンチレータ（HA） | ❌ 未実装 |
| 実機と同じ raw 形式での出力 / EricaNext 連携 | ❌ 未実装（設計書のフェーズ P1 以降） |
| 実データとの比較 | ❌ 未実施 |

---

## 2. 再現できていること（`src/gdml_test.cc`）

### 処理の流れ

```mermaid
flowchart LR
  subgraph G4[Geant4]
    GUN["ガン<br/>1 MeV γ"] --> TRK["粒子輸送<br/>TPC 内は 40 µm ステップ"]
  end
  subgraph DIG[検出器応答]
    ION["電離<br/>W値 + Fano"] --> DIF["拡散<br/>電子ごと"]
    DIF --> GAIN["ガス増幅<br/>平均 2×10⁴"]
    GAIN --> PULSE["パルス整形<br/>IwakiTemp.root"]
    PULSE --> THR["32 本グループ<br/>+ 2 段階閾値"]
  end
  TRK -- "TPC_LV 内の dE" --> ION
  THR -- "トリガーしたイベント" --> OUT[("tpc_results.root")]
```

### 各段の中身

| 段階 | 内容 | 値の出典 |
| --- | --- | --- |
| ジオメトリ | `SMILE3_for_G4_v4import_test8_gas3.gdml` を読み込み（test8 の STEP から作り直し）。3 気圧容器の中は全部ガス（`VesselGas_LV`）。そのうちドリフト領域が有感の `TPC_LV` で、EricaNext の座標で Z = 5.0〜316.5 mm（±164 mm の箱 + GEM の枠の開口 ±155 mm の箱）。GEM は 1 枚で Z = 5 mm（下記） | 実機 CAD |
| ガス | Ar:CF4:iC4H10 = 95:3:2、2 atm・20 °C（密度 3.471×10⁻³ g/cm³、理想気体） | 実機 |
| ステップ制限 | TPC 内で 40 µm ごとに区切る | SMILE_tool_box `SimpleETCC_Geo.cxx` |
| 電離 | W 値（加重平均 ≈ 27.22 eV）+ Fano 因子 0.20 | `TPC_emulator.cxx` |
| 拡散 | 電子 1 個ずつ独立にガウス拡散。横 0.2577 / 縦 0.2912 mm/√cm | Magboltz（`tools/gascalc`、145 V/cm） |
| ドリフト | 速度 39 µm/ns（**暫定値**）、10 ns/bin × 1024 bin | Magboltz の 145 V/cm での計算値 34.60 µm/ns は電場の出典が不明なため、SMILE-2+ 実測（約 38.3 µm/ns）に近い値を仮に使用 |
| ガス増幅 | 平均 2×10⁴、指数分布でゆらぎ（本来は Polya、簡略化） | 実機の必要値 |
| パルス整形 | 実測波形テンプレート `IwakiTemp.root`（2000 波形）から電子ごとにランダムに選んで畳み込み | SMILE_tool_box 実測 |
| 読み出し | μ-PIC 4 枚 × アノード・カソード各 384 本、ピッチ 0.4 mm。ストリップ番号は EricaNext と同じ通し番号（0〜1535）。ドリフト時間は GEM（Z = 5 mm）から測る | EricaNext `TOT_Skewness::Get_TPC_XYZ`、`z_gem_mm` |
| 閾値・トリガー | 32 本グループ合計 + ノイズ（σ=21.481）→ 1 本 + ノイズ/32 の 2 段階判定。閾値 6.1035 mV 相当 | 実機回路図（AD5640 / LM7321）、較正値 |
| 出力 | トリガーしたイベントだけ `tpc` ツリーに記録（真のステップ、拡散後の電子、アノード・カソードのストリップ×時間画像）。位置はすべて EricaNext の座標 [mm] | — |

ガンは「TPC の中央付近から半径 600 mm の球面上の 1 点から中心に向けて 1 MeV ガンマ線」。方向は引数で、EricaNext の座標で指定する。

### 座標系とストリップ番号

出力の位置（`hitX/Y/Z`、`elecX/Y/Z`）は、EricaNext（`feature-restructure` の `calib/detector_coordinates/README.md`）と同じ座標系で書いている。

| 軸 | 定義 |
| --- | --- |
| 原点 | μ-PIC の中央（基板の下の面）。CAD（`SM3_Inner_3atm.step`）の z = 427.04 mm |
| X | 西 → 東（= CAD の y） |
| Y | 北 → 南（= CAD の x） |
| Z | 下向き = ドリフト方向（= 427.04 − CAD の z）。GEM は Z = 5 mm、ドリフトケージ天板の内側は Z = 317 mm |

```mermaid
flowchart LR
  W["GDML のワールド座標<br/>(Y が上)"] -- "x = X, y = −Z, z = Y − 50" --> C["CAD 座標<br/>SM3_Inner_3atm.step<br/>(z が上)"]
  C -- "X = y, Y = x, Z = 427.04 − z" --> E["EricaNext の座標<br/>(Z が下)"]
```

- ワールド → CAD の対応は、EricaNext の STEP と test8 の STEP の部品の外形を突き合わせて決めた（HA など 432 部品が 0.05 mm 以内で一致。ドリフトケージの天板・GEM_0 も 0.2 mm 以内）。
- ストリップは μ-PIC 4 枚（パネル 0〜3）を象限に割り当てる。番号の付け方は EricaNext の `TOT_Skewness::Get_TPC_XYZ` の逆で、出力のアノード `imgXStrip`・カソード `imgZStrip`（名前は `plots/*.C` との互換のため据え置き）を EricaNext の式で位置に戻すと元の電子の位置と一致する（2 万発で 147,599 ヒットすべて）。

| パネル | 象限 | アノードが測る軸 | カソードが測る軸 |
| --- | --- | --- | --- |
| 0 | X ≥ 0, Y < 0 | X | Y |
| 1 | X ≥ 0, Y ≥ 0 | Y | X |
| 2 | X < 0, Y ≥ 0 | X | Y |
| 3 | X < 0, Y < 0 | Y | X |

### 出力の例（Event 984）

![X 面・Y 面のヒットマップ](plots/hitmap_event984.png)
トリガー後のヒットマップ。横軸がストリップ番号（768 本）、縦軸がドリフト時間（10 ns/bin）。X 面・Y 面の両方に、曲がりやデルタ線の枝分かれを含む飛跡が出ている。

![3D の真の飛跡](plots/track3d_event984.png)
同じイベントの拡散前の真のステップ位置（緑の星が一次電子の生成点）。

> この 2 枚は、ドリフトケージ単体のジオメトリ（2026-08-26、ドリフト軸がワールド Z、ストリップは 768 本の 1 面）で撮ったもの。今の座標系・ストリップ番号ではまだ撮り直していない。

---

## 3. テストの状況

### 3.1 ジオメトリの検証（test8.gdml）

CAD を更新するたびに、次の流れで検証している。

```mermaid
flowchart LR
  CAD["CAD (STEP)<br/>Fusion 360"] --> CONV["step_to_gdml.py<br/>メッシュ化・材質割り当て<br/>TPC ガス追加"]
  CONV --> GDML[("GDML")]
  GDML --> OV["geom_test<br/>オーバーラップ<br/>縮退ファセット"]
  GDML --> NAV["geom_navtest / sphere_navtest<br/>geantino を撃って<br/>ナビゲーション確認"]
  GDML --> PHYS["gdml_test + xsec_check<br/>トリガー率を理論値と比較"]
  OV -- "問題あり" --> CAD
  NAV -- "問題あり" --> CAD

| テスト | ツール | 結果 | 判定 |
| --- | --- | --- | --- |
| オーバーラップ | `geom_test`（resolution 5000） | 2352 / 9510 ボリュームで検出。ただし内訳は fm 級 2343・Å 級 8・nm 級 1 で、**mm/µm 級は 0 件** | ⚠️ 実害なしと判断。設計書では「採用前に重なり 0」を条件にしているので要整理 |
| 与圧容器（1 atm / 3 atm チャンバー）の重なり | `geom_navtest`, `track_probe` | v3 で CAD 修正済み、v4 以降も解消のまま | ✅ |
| TPC_encoder 24 台の傾き | `view_step.py`, `geom_test` | pyg4ometry のジンバルロックが原因と特定。test4 で CAD 側の配置角を変えて解消（重なり 0/122） | ✅ |
| 3 軸グリッドスキャン（検出器全体、2 mm ピッチ） | `geom_navtest` | X 811,801 発 / Y 361,201 発 / Z 811,801 発で、`EventMustBeAborted` は 0.006% / 0.010% / 0.004% | ✅（基準 1% 以下） |
| 球面ランダム方向スキャン（半径 900 mm、内向きランダム） | `sphere_navtest` | 500 万発で `EventMustBeAborted` 0 件、ナビゲーション系の例外 0 件 | ✅ |
| 縮退ファセット（面積ゼロの三角形） | `geom_test` | 読み込み時の警告 1091 件（GeomSolids1001: 574、1002: 517） | ⚠️ 既知。下の「未解決」参照 |

![オーバーラップの大きさ別内訳](docs/images/overlap_size_breakdown.png)

検出された 2352 件はほぼすべてフェムトメートル級で、µm 級・mm 級の重なりは 0 件。数値誤差レベルの接触で、実害はないと判断している（出典: `data/SMILE3_for_G4_v4import_test8_result.txt` と Notion の 2026-08-27 のログ）。

### 3.2 物理の検証

| テスト | 結果 | 判定 |
| --- | --- | --- |
| 1 MeV ガンマの TPC 内相互作用確率（理論） | `xsec_check` で 0.325%（ほぼコンプトン） | — |
| test8.gdml、+Y 方向から 5000 発 | TPC で dE>0 が 20 件（0.40%）、トリガー 18 件（0.36%）。期待値 16.3 ± 4.0 件 | ✅ 1σ 以内で一致 |
| 0.1 / 1 / 10 MeV 各 5000 発 | Stuck Track 0 件 | ✅ |
| 6 方向（±X, ±Y, ±Z）から各約 10 万発（2026-08-27 夜、`data/tpc_results_{p,m}{x,y,z}.root`） | 下のグラフ。X・Z 方向は理論値と 2σ 以内、**±Y 方向は理論値より高い**（+Y で約 5σ、−Y で約 3σ） | ⚠️ 未評価 |
| EricaNext 座標・TPC ガス拡張後（`_gas2.gdml`）、上（μ-PIC 側）から 2 万発 | トリガー 72 件（0.36%）。通過長 306.5 mm からの理論値 0.334%（期待値 67 ± 8 件）。ヒットの Z は 10.04〜316.54 mm、ナビゲーション系の例外 0 件 | ✅ |
| ストリップ番号の往復（同じ 2 万発） | EricaNext の `Get_TPC_XYZ` の式でアノード・カソードの番号を位置に戻すと、147,599 ヒットすべてが同じパネルの電子の位置（±0.2 mm）と一致 | ✅ |
| TPC ガス（`_gas2.gdml`）のオーバーラップ | TPC の物理ボリュームだけを 10 万点で検査して 0 件 | ✅ |
| 容器の中をガスにした後（`_gas3.gdml`）の配置 | 全 9,489 ボリュームのワールド座標の範囲を `_gas2` と比べ、外した GEM_0 の箔（25 個）と新しい 4 個（VesselGas、GEM の 3 層）以外はすべて 1 µm 以内で一致 | ✅ |
| `_gas3.gdml` のオーバーラップ | VesselGas・TPC・GEM の 3 層を 10 万点で検査して 0 件。VesselGas の娘 9,482 個（各 2000 点）で母からのはみ出し 0 件（部品同士の重なり約 2,350 件は `_gas2` から元々あるもの） | ✅ |
| `_gas3.gdml`（2 atm・20 °C）、上（μ-PIC 側）から 2 万発 | トリガー 152 件（0.76%）、TPC で dE>0 は 153 件。ヒットの Z は 4.999〜316.54 mm、ナビゲーション系の例外 0 件。ストリップ番号の往復は 823,444 ヒットすべて一致 | ⚠️ 下記 |
| 飛跡画像 | X・Y 両面で曲がりやデルタ線の枝分かれを含む飛跡が出る（`plots/hitmap_event984.png` など。旧 etcc_multi.gdml 時点） | ✅ 目視 |
| 実データとの比較（FADC 波高、TOT、飛跡長など） | 未実施 | ❌ |

![方向別のトリガー率](docs/images/trigger_rate_by_direction.png)

- 理論値は `xsec_check` の平均自由行程 91,591 mm と、TPC ガス中の通過長（Y 方向はドリフト長 297.5 mm、X・Z 方向は幅 328 mm）から計算した `1 − exp(−L/λ)`。このグラフのために README 作成時に計算したもので、Notion には記録がない。
- 発射数はファイルに残っていないため、eventID の最大値 + 1（約 99,200〜99,970）を使った。
- ±Y 方向（ドリフト方向）だけ高い理由は未調査。GEM やドリフトケージ上面などの構造材で散乱した粒子が TPC に入っている可能性がある。
- このグラフの方向はワールド座標（Y が上）で、ガスを広げる前の `test8.gdml` での結果。ワールドの +X・+Y・+Z 方向は、EricaNext の座標では +Y・−Z・−X 方向に当たる（例: ワールドの +Y 側から = 上から = EricaNext の −Z 側から）。

- 同じ条件の 4 万発で、TPC にエネルギーを落とした粒子がどこで生まれたかを数えると、TPC のガス 250、容器の中のガス 52、GEM の箔 28、ドリフトケージの天板（PEEK）12 件だった。TPC のガスの分（0.625%）は、`xsec_check` の理論値 0.633%（平均自由行程 49,081 mm、通過長 311.5 mm、期待値 253 ± 16 件）と一致する。残りは TPC の外で生まれた電子が入ってきたもの。容器の中のガスの分は、μ-PIC（`TPC_Top`）が真空のままなので、μ-PIC の上のガス（約 13 cm）で生まれた電子が素通りしている。μ-PIC に材質を入れれば大きく減るはず。

> 注意: 物理の検証は「TPC ガスの物理計算が正しい」ことの確認にとどまる。与圧容器の壁などによる減衰は、材質が入っていない部品が多いためまだ反映されていない。

---

## 4. 未解決・未実装

### ジオメトリ
- **材質の未割り当て**: test8.gdml の 538 部品中 230 部品（与圧容器の殻、治具、TPC_Top、Amp など）が `G4_Galactic`（真空）。容器の中をガスにしたので、特に μ-PIC（`TPC_Top`）が真空だと、その上のガスで生まれた電子が TPC に入ってしまう（3.2 節）。
- **縮退メッシュ（CAD 側で直すのが望ましい）**: `Drift_GEM_0`（z≈307.5 mm）、`SM3_3atm_igeta`（`l_0_1_1_2_1` / `_8`）、`BJ_beam_c`。特定の座標を狙って撃つとハングするが、通常の物理ランでは踏んでいない。
- **容器の中のガスの形**: 3 気圧容器の内壁から 0.3 mm 内側のポリコーン（23 平面、`tools/vessel_profile/vessel_profile.py` で作成）で、壁との隙間は最大約 2 mm。CAD では底の首（バルブの所）の先が開いているので、首の内径部の下端（ワールドの Y = −282 mm）から下はガスにしていない。`bottom_1atm` の中は真空のまま。
- pyg4ometry のジンバルロック問題は、45°/90° 刻みでない回転を使う他の部品でも起こり得る。
- **EricaNext の CAD（`SM3_Inner_3atm.step`、2026-11-06）との違い**: ドリフトケージの天板・GEM_0・HA は一致するが、test8 は GEM_1・offset_jig・μ-PIC・TPC_encoder が約 1.35〜1.45 mm 上にあり、GEM_0 と GEM_1 の間に test8 にしか無い薄い部品がある。TCU（底の電子回路）とサイドパネルのフレキの形も違う。新しい CAD に与圧容器を足した STEP で作り直すのが本来の形。
- **GEM**: CAD は 2 枚 GEM の構成（GEM_0 の箔が Z ≈ 9.7〜9.9 mm、GEM_1 は枠だけ）。実機は 1 枚で Z = 5 mm なので、`step_to_gdml.py` で GEM_0 の箔（`GEM_Drift_Cu`、`GEM_0_connection_Cu`）を外し、GEM_1 の枠の開口（±165 mm）に箔を置いた。箔は上の面が Z = 5.0 mm で、ポリイミド 50 µm + 両面 Cu 5 µm の一様な板（穴なし）。厚さと材質は標準的な GEM を仮定したもので、実機の箔（LCP など）に合わせて確かめる必要がある。GEM_0・GEM_1 の枠（PEEK）は CAD のまま残している。
- **ガスの密度**: 2026-12-03 に、1 atm・0 °C 相当だった 1.86×10⁻³ g/cm³ を実機の 2 atm・20 °C（3.471×10⁻³ g/cm³）に直した。3.2 節の `_gas3` より前の結果（理論値 0.325% / 0.334% との比較、方向別のグラフ）は古い密度のもの。

### シミュレーター本体
- Track ID / Parent ID を記録していない（δ線と主粒子を区別できない）。
- ガス増幅のゆらぎが指数分布で近似したまま（本来は Polya）。
- ドリフト速度が暫定値（39 µm/ns）。拡散係数は 145 V/cm の Magboltz 計算値のままで、速度と条件がそろっていない。SMILE-3 の実際のドリフト電場・圧力・温度で計算し直す必要がある（`tools/gascalc/gascalc.C` も、旧ログに載っている計算時の条件 2 atm / 293.15 K と、今のソースの 1963 hPa / 303.15 K が食い違っている）。
- 検出器の数値がコードに直書き。ワールド → EricaNext の変換（`WorldToEricaNext`、定数 50 mm と 427.04 mm）は test8 系統の GDML 用で、別の CAD から GDML を作り直したら確かめ直す必要がある。
- `MyDetectorConstruction` に `SetSmartless(0.5)` が残っているが、TPC 素通り問題の本当の原因は「ワールドの外から撃っていたこと」だった。不要かもしれない。
- シンチレータ（HA）の応答、TPC と シンチのコインシデンス、実機 raw 形式での出力は未実装。

### 今後の予定
[設計書](docs/design/EricaNext_Simulator_設計書.md) §9 のフェーズに沿って EricaNext に統合する。

```mermaid
flowchart LR
  NOW["現在<br/>gdml_test.cc<br/>TPC のみ"] --> P0["P0<br/>設計レビュー<br/>git 管理"]
  P0 --> P1["P1<br/>RawWriter<br/>往復テスト"]
  P1 --> P2["P2<br/>Geant4 と<br/>TPC_Digitizer に分割"]
  P2 --> P3["P3<br/>シンチ (HA)"]
  P3 --> P4["P4<br/>コインシデンス<br/>真値ファイル"]
  P4 --> P5["P5<br/>実データと比較"]
  style NOW fill:#d4e6fa,stroke:#2a78d6
  style P0 fill:#fdf3d6,stroke:#eda100
```

（青: 完了、黄: 一部完了、白: 未着手）

| フェーズ | 内容 | 状態 |
| --- | --- | --- |
| P0 | 設計書と raw 形式のレビュー、要決定事項（Q1〜Q9）、D_ETCC の git 管理 | git 管理は完了。レビュー・決定は未 |
| P1 | `RawFormat.h` と `RawWriter`、往復テスト | 未着手 |
| P2 | `gdml_test.cc` を Geant4（ヒット出力）と `TPC_Digitizer` に分割 | 未着手 |
| P3 | シンチ部分の命名 → `Scinti_Digitizer` → HA 出力 | 未着手 |
| P4 | `SimTrigger`、真値ファイル | 未着手 |
| P5 | 実データとの比較・チューニング | 未着手 |

---

## 5. ビルドと実行

### 環境（tomy 機）
- Geant4 11.2.1（`/usr/local/geant4`、**GDML 有効**でビルドし直したもの。`geant4-config --help | grep gdml` で `gdml[yes]` を確認）
- ROOT 6.36.04（システムパッケージ）
- Python: `pyg4ometry` 1.4.5（`pip3 install --user pyg4ometry`、STEP 読み込み用の `pyoce` 込み）

### ビルド
```bash
cd /home/onoda/D_ETCC
mkdir -p build && cd build
cmake -DGeant4_DIR=/usr/local/geant4/lib64/cmake/Geant4 ..
make -j$(nproc)
```

### 本体シミュレーション
GDML と `IwakiTemp.root` を相対パスで探すので、実行ファイルを `data/` にコピーしてそこで実行する。
```bash
cp build/gdml_test data/ && cd data
./gdml_test <dirX> <dirY> <dirZ> [nEvents] [outFile]
# 例: 上（μ-PIC 側）から 5000 発  → ./gdml_test 0 0 -1 5000 tpc_results.root
```
`<dir>` は TPC の中央から見た発射点の方向で、EricaNext の座標（Z が下向き）。省略時は `0 0 -1`（上から）、5000 発、`tpc_results.root`。2026-12-02 より前はワールド座標で指定していた（前の既定 `0 1 0` が今の `0 0 -1` に当たる）。

使う GDML は `data/SMILE3_for_G4_v4import_test8_gas3.gdml`（git 管理外）。無ければ `src/step_to_gdml.py ../SMILE3_for_G4_v4import_test8.step ../data/SMILE3_for_G4_v4import_test8_gas3.gdml` で作る（約 30 秒）。

### STEP → GDML
```bash
cd src
python3 step_to_gdml.py <入力.step> <出力.gdml>
```
部品名に含まれる `_Cu` `_ceramic` `_peek` `_polyimide` `_paper` `bondlayer` から材質を自動で割り当てる。TPC ガス領域もここで追加される。

---

## 6. ファイル構成

```
src/
  gdml_test.cc          本体シミュレーション
  gdml_test_view.cc     ジオメトリを Geant4 の対話ビューアで見る
  step_to_gdml.py       STEP → GDML 変換（材質割り当て、容器の中のガス・TPC・GEM の追加）
  view_step.py          STEP の可視化（--screenshot でオフスクリーン出力）
  view_gdml.py          GDML の可視化
  geom_test.cc          オーバーラップ・縮退ファセット検査（件数をファイル出力）
  geom_navtest.cc       geantino の 3 軸グリッドスキャン
  sphere_navtest.cc     geantino の球面ランダム方向スキャン
  track_probe.cc        指定位置・方向から 1 発撃って通過ボリュームを列挙
  point_locate.cc       指定座標がどのボリュームに属するか
  find_pos.cc           ボリューム名からワールド座標を取得
  xsec_check.cc         Geant4 の物理テーブルから相互作用確率を計算
  list_nist_materials.cc  NIST 材質の検索
  build_etcc.py, convert_stl.py  旧 STL ベースのジオメトリ生成（現在は未使用）
plots/                  ROOT マクロ（draw_hitmap.C など）と画像
tools/gascalc/          Garfield++/Magboltz によるガス輸送係数の計算
tools/vessel_profile/   3 気圧容器の内壁からガスのポリコーンの断面を求める
docs/                   設計書、旧作業ログ
data/                   ジオメトリ・テンプレート・結果（大きいファイルは git 管理外）
```

`plots/*.C` は絶対パスと表示するイベント番号が直書きされているので、使うときに書き換える。

### git に入っていないもの
サイズが大きいため `.gitignore` で除外している。`/home/onoda/D_ETCC` のローカルにだけある。
- `*.gdml`（最大約 76 MB）。今使っている `_gas3.gdml` は、git に入れてある STEP から作り直せる（下記）
- 今使っているもの以外の `*.step`（古い版の CAD）
- `IwakiTemp.root` 以外の `*.root`（シミュレーションの結果）、`*.log`
- `build/` と、`data/` に置いたビルド済み実行ファイル

git に入れてある大きいファイルは、`SMILE3_for_G4_v4import_test8.step`（CAD、17 MB）と `data/IwakiTemp.root`（波形テンプレート、17 MB、**実行に必須**）の 2 つ。clone した後は GDML を作ってから実行する。

```bash
cd src && python3 step_to_gdml.py ../SMILE3_for_G4_v4import_test8.step ../data/SMILE3_for_G4_v4import_test8_gas3.gdml
```
