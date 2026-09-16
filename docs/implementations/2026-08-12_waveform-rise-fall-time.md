# 2026-08-12 波形立ち上がり/立ち下がり時定数の実装

仕様書: `docs/updates/2026-08-12_waveform-rise-fall-time.md`

## 対象ファイル
- `source/Dat2Root.cc`
- `source/CalcRnRate.cc`
- `config/RD-anaconfig.json`

## 変更内容

### 1. `Dat2Root.cc`
- モジュール定数 `RISE_FALL_LOW_FRACTION = 0.1`, `RISE_FALL_HIGH_FRACTION = 0.9` を追加(コード上で変更可能な変数として実装、値は10%-90%)。
- `GetRiseFallTime()` を追加。ピークサンプルを起点にペデスタル差し引き振幅を前後に走査し、90%/10%通過点を隣接サンプル間の線形補間で求め、rise_time = t90-t10 (立ち上がり側)、fall_time = t10-t90 (立ち下がり側) を算出。単位はサンプル(clock)。閾値に達しない場合はそれぞれ独立に `-1` (無効値)。
- 新規ブランチ `rise_time_ch1` (`D`), `fall_time_ch1` (`D`) を追加し、イベントごとに `tree->Fill()` 直前で計算・書き込み。ch2は未対応(要求通りスコープ外)。

### 2. `CalcRnRate.cc`
- 設定パラメータ `ana.rise_time_min_us` / `rise_time_max_us` / `fall_time_min_us` / `fall_time_max_us` を追加。
- `rise_time_ch1` / `fall_time_ch1` ブランチは `tree->GetBranch()` で存在確認してから `SetBranchAddress` する。存在しない場合(旧`.root`ファイル)は形状カットを無効化し、警告を標準出力に表示(既存データの再変換は不要という要件に対応)。
- 既存の area/pulse height/negative veto カットの直後に形状カットを追加。無効値(`-1`)は常に棄却。
- QAヒストグラム `h_rise_time_all` / `h_rise_time`, `h_fall_time_all` / `h_fall_time`, `h_rise_fall_all` (2D) を追加し、出力ROOTファイルに保存。

### 3. `config/RD-anaconfig.json`
- 上記4パラメータを `ana` セクションに追加。

## 初期閾値の決定 (実データ参照)

`/home/msgc/RD5/data/20260731`(RD5, 227イベントの短時間ラン)を `/tmp/.../scratchpad/waveform-tune/` にコピーし、`Dat2Root` → 分布確認 → `CalcRnRate` の流れで検証。

- `rise_time_ch1` (全227イベント, 有効226件): p1=13.2, p50=84.8, p95=353, p99=477.5 samples (0.1us/sample)
- `fall_time_ch1` (有効179件、残り48件は記録波形内で90%→10%まで減衰しきらず無効値): p1=38.5, p50=129.4, p95=250.6, p99=360.0 samples

これらを踏まえ、明らかに異常な波形(1サンプル未満の瞬間的なノイズ、記録ウィンドウ102.4usの大部分を占めるような減衰=パイルアップ疑い)のみを除外する、緩めの初期値を設定:

```json
"rise_time_min_us": 0.5,
"rise_time_max_us": 60.0,
"fall_time_min_us": 0.5,
"fall_time_max_us": 50.0
```

この設定で同ランに適用したところ 227イベント中 108イベントが area/pulse height/negative veto/形状カットすべてを通過(現状 area_threshold・pulse_height_threshold は 0 のため、実質 negative veto と形状カットの効果)。うち形状カット由来の棄却は主に fall_time が無効値(-1、記録ウィンドウ内で減衰しきらない)によるもので、極端な値のみを弾いていることを確認した。

**注意**: この初期値は単一の短時間テストラン(227イベント)から導出した暫定値であり、物理的に厳密なキャリブレーションではない。既存の `area_threshold` / `pulse_height_threshold` と同様、検出器・ラン毎に本番解析用configで再チューニングされることを想定している。

## 動作確認
- `make Dat2Root`, `make CalcRnRate` ともにビルド成功。
- 新規変換した `.root` ファイルに対し `CalcRnRate` が形状カット込みで正常終了することを確認(`RISE TIME WINDOW`, `FALL TIME WINDOW` のverbose出力、QAヒストグラムのエントリ数を確認)。
- `rise_time_ch1`/`fall_time_ch1` ブランチを除いた「旧形式」の `.root` ファイル(既存treeから当該ブランチのみ除いてクローンして作成)に対しても `CalcRnRate` がクラッシュせず、警告を出して形状カットを無効化した状態で正常終了することを確認(後方互換性要件を満たす)。
- カット前後のプロット付き検証ログ: `docs/implementations/2026-08-12_waveform-rise-fall-time_verification.md`
