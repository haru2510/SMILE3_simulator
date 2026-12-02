# D_ETCC 引き継ぎプロンプト

以下は `/home/haruki/Geant4Tutorial/D_ETCC` で進めている Geant4 + ROOT + Garfield++ プロジェクトの引き継ぎ用プロンプトです。次の担当AIはこの内容をそのまま読んで作業を継続してください。

---

## プロジェクト概要

ETCC（Electron-Tracking Compton Camera）の TPC 部分を Geant4 でシミュレーションしている。単なる「GDMLを読んで走らせるだけ」のチュートリアルから出発し、実機DAQ（SMILE_tool_box、特に `TPC_emulator.cxx` / `SimpleETCC_Geo.cxx` / `SMILE_PhysicsList.cxx`）のトリガー・パイプラインを可能な限り忠実に再現するところまで発展させてきた。バージョン管理はしていない（gitリポジトリではない）ので、変更履歴は `docs/build_log.html`（今回の作業ログ、HTML）と `data/run*.log`（過去の実行ログ、日付順）に頼ること。

ゴールは「実測に近いTPCトラック画像・トリガー判定を作れるシミュレータ」であり、比較対象は常に実機ソフト SMILE_tool_box の実装。数値を決める際は「それらしい値」ではなく、実際の回路図・実測ファイル・Magboltz計算などソースに遡れる値を使う、という方針でここまで進めてきた。

## ディレクトリ構成

```
D_ETCC/
├── CMakeLists.txt          # Geant4 + ROOT(RIO,Tree,Hist) のビルド設定
├── src/
│   ├── build_etcc.py       # pyg4ometry: STLパーツ→etcc_multi.gdml を生成
│   ├── convert_stl.py      # 単一STL→GDMLの初期プロトタイプ（今は使っていない）
│   ├── gdml_test.cc        # 本体シミュレーション（下記参照）
│   ├── gdml_test_view.cc   # 同じジオメトリをGeant4の対話ビューアで見るだけの版
│   └── view_gdml.py        # pyg4ometry/VTKでGDMLを見るビューア
├── data/                   # ジオメトリ・ガス設定・実行結果
│   ├── TPC.stl, side_scinti.stl, bottom_scinti.stl
│   ├── etcc_multi.gdml     # ビルド済みジオメトリ（TPC + side×4 + bottom scintillator）
│   ├── IwakiTemp.root      # SMILE_tool_box由来の実測パルス波形テンプレート(2000×2500 TH2F)
│   ├── vis.mac             # gdml_test_view用のGeant4マクロ
│   ├── gdml_test           # ビルド済みバイナリのコピー（相対パスで.gdml/.rootを探すため、実行はこのdata/ディレクトリで行う）
│   ├── tpc_results.root    # 出力ツリー（トリガーが通ったイベントのみ記録）
│   └── run*.log            # 過去の実行ログ（tracking/verbose出力、日付順で最新はrun13.log）
├── tools/gascalc/          # Garfield++/Magboltzによるガス輸送係数計算
│   ├── gascalc.C, CMakeLists.txt, README.txt
├── plots/                  # ROOTマクロ + 描画済み画像
│   ├── draw_hitmap.C       # トリガー確定後のヒットマップ（軸固定: strip 0-250, timebin 0-1024）
│   ├── draw_rawtrack.C     # 閾値なしの生信号（パルステールのパイルアップ確認用）
│   ├── draw_3d.C           # 拡散前の真のステップ位置を3Dで2視点表示
│   └── draw_image.C, *.png
├── build/                  # cmakeビルドディレクトリ
└── docs/build_log.html     # ★このプロジェクトの詳細な作業ログ（自己完結型HTML、必読）
```

## ビルド・実行環境（重要）

- Geant4: `/home/haruki/geant4-install`（`Geant4_DIR` としてcmake cacheに設定済み）
- ROOT: 自前ビルドの `/home/haruki/root-6.36.00-rc1/build`（`thisroot.sh` を通すと `root-config` が見つからない旨の警告が出るが、無視してよい。CMakeは `ROOT_DIR` を直接指定しているのでビルドには影響しない）
- Garfield++（`tools/gascalc` 専用）: `/home/haruki/garfieldpp/install`。使う際は
  ```
  source /home/haruki/garfieldpp/install/share/Garfield/setupGarfield.sh
  export LD_LIBRARY_PATH=/home/haruki/garfieldpp/install/lib64:/home/haruki/root-6.36.00-rc1/build/lib:$LD_LIBRARY_PATH
  ```
- ビルド: `cd D_ETCC/build && cmake .. && make`
- 本体シミュレーション実行: ビルドした `gdml_test` バイナリを **`data/` ディレクトリにコピーしてから、そのディレクトリ内で実行する**（`etcc_multi.gdml` と `IwakiTemp.root` を相対パスで探すため）。500イベント/回、トリガーが通ったイベントだけが `tpc_results.root` の `tpc` ツリーに記録される。
- ジオメトリ再生成が必要なときは `src/build_etcc.py` を `src/` ディレクトリから実行し直す（相対パス `../data/*.stl` → `../data/etcc_multi.gdml`）。

## シミュレーションのパイプライン（`src/gdml_test.cc`）

1. **ジオメトリ**: GDMLをそのまま読み込み。TPCは X,Z ∈ [-50,50]mm, Y ∈ [0,100]mm。Y=0がアノード読み出し面、Y=100mmがカソード側（GDML上に明示はされておらず、幾何形状から推定して決めた）。
2. **ステップリミッタ**: TPCガス中で全ステップを40µmに強制分割（`G4UserLimits` + `G4StepLimiterPhysics` を物理リストに登録— 片方だけでは効かないので注意）。実機解析コード `SimpleETCC_Geo.cxx` に合わせた値。
3. **電離統計**: W値（Ar:CF4:iC4H10=95:3:2の加重平均 ≈27.22eV/pair）とFano factor(0.20)からPoisson統計で電離電子数を決定。
4. **拡散**: 電子1個ずつ独立にガウス拡散（横方向・縦方向は別係数、`sqrt(ドリフト距離)`でスケール）。係数はMagboltz実計算値（`tools/gascalc`で導出、2atm/145V/cm、trans=0.2577, longi=0.2912 mm/√cm）。**重要な過去のバグ**: 最初は1ステップにつき1回しか拡散させておらず、40µmステップ限定後もトラック画像が「細いまま」だった。電子ごとに独立拡散させることで実測に近い太さ・曲率が出るようになった。
5. **ガス増幅**: `Exp(1.0) * kGasGain`（kGasGain=2.0e4）。実際はPolya分布(θ≈0.5-0.65)だが簡略化してθ=0近似の指数分布を使用。
6. **パルス整形**: `IwakiTemp.root`の実測波形テンプレート（2000通りの波形×2500時間サンプル）から電子ごとにランダムに1波形選び、ドリフト到達時刻から250タイムビンに畳み込む。
7. **32ストリップグルーピング + 2段階ノイズ閾値判定**（実機コンパレータ回路のロジックを再現）:
   - ステージ1: 32本合計 + ノイズ(σ=21.481, `kBaselineFluc`) が閾値を超えるかで粗い足切り
   - ステージ2: 1本 + ノイズ/32 が閾値を超えたら実際にヒット記録＆トリガー成立
   - 閾値 `kStripThresholdMv = 6.1035mV相当` は実際のDAC(AD5640CRMZ-1)/オペアンプ(LM7321MF)回路図・実キャリブレーション値(`Vth_Anode=6000, DAC_Survey=9000`)から導出した値（詳細な導出過程は `docs/build_log.html` §3「the threshold hunt」に詳しい。最初は3.3V/2^13で計算して4.03mVという値だったが、オペアンプの実際の電源電圧が±2.5Vであることが分かり6.1035mVに訂正した経緯がある）。

## 現状の未解決課題（`docs/build_log.html` §6 より）

1. **Track ID / Parent ID が未記録**（open）: SMILE側は`track_ID`を記録して主粒子検出やdE/dxレンジ計算に使っているが、`ParentID`は記録していない。δ線と主粒子を区別できるようにしたい（3D表示で1イベント内に「切れた」複数本のトラックが見えるのは、主粒子とδ線が別トラックとしてGeant4のスタックからpopされているためと判明済み — バグではない）。
2. **ストリップピッチ不一致**（open）: コードは0.4mm(250ストリップ)を使っているが、実機設定は`ReadOutPitch=0.8`(125ストリップ)。
3. **250が32で割り切れない**（open, minor）: 最後のグループが32本ではなく26本になる端効果。致命的ではない。

次にこのプロジェクトに着手するAIは、まずこの3点のどれかに着手するのが自然な継続。特に(1)は3D可視化・トラック分離の質を上げる上で優先度が高そうに見える。(2)は実機設定に合わせるなら簡単な定数変更で済むが、ストリップ数変更に伴う`kStripGroupSize`との割り切れ具合(125/32)も再確認すること。

## 解析・可視化

`plots/*.C` はいずれも `tpc_results.root` を直接開くROOTマクロで、シミュレーション本体とは独立。`targetEvent`をハードコードしてイベントを指定する作りなので、見るイベントを変えたい場合はファイル内の該当行を編集する。「良いイベント」（トリガーが通り、かつ画像セル数が多いイベント）を探す `find_best_event.C` という補助スクリプトが過去に使われたことがあるが、これはscratch専用で現在リポジトリには存在しない（必要なら作り直す）。

## 進め方の方針（このプロジェクトで実際に有効だった姿勢）

- 「それらしい値」を仮置きせず、SMILE_tool_boxの実装・実機回路図・実測ファイル・Magboltz計算など、遡れる根拠のある数値を使う。根拠が見つかるまでは「暫定値」であることを明示する。
- 詰まった箇所・間違えた仮説も含めて `docs/build_log.html` に記録するスタイルを踏襲すると良い（「stuck here」「dead end」「actually」のような小見出しで、試行錯誤の過程ごと残している）。今後の変更も同じログに追記していくと、次の引き継ぎがさらに楽になる。
- 数値を変えたら「トリガー数」「代表イベントの見た目」の両方で before/after を軽く確認する習慣がある（例: 閾値変更で500イベント中トリガー数が32→29に変化、等）。

## まず最初にやるべきこと

1. `docs/build_log.html` をブラウザで開いて全文読む（この引き継ぎプロンプトは要約であり、原文の方が詳細で正確）。
2. `src/gdml_test.cc` を通読し、上記パイプラインの実装箇所を確認する。
3. 環境変数を通してビルドが通ることを確認する（`cd build && cmake .. && make`）。
4. 上記「現状の未解決課題」のどれに着手するか、ユーザーに確認する。
