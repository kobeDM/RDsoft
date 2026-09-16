# 仕様書: 波形立ち上がり/立ち下がり時定数のパラメータ化とカット導入

- 作成日: 2026-08-12
- 対象ブランチ: develop/waveform-shape (予定)
- ステータス: 実装済み (詳細は `docs/implementations/2026-08-12_waveform-rise-fall-time.md` 参照)

## 1. 目的・背景

現状の波形選択カット (`source/CalcRnRate.cc`) は以下の3種類のみである。

- `area_threshold` : 波形面積 (積分値) の下限
- `pulse_height_threshold` : 波高の下限
- `neg_veto_factor` : 波形の最小値 (負側振れ) に対するベト―

これらは波形の「大きさ」に関するカットのみで、「形状」に関するカットが存在しない。
ノイズ・パイルアップ・アフターパルス等、真のアルファ線パルスと異なる立ち上がり/立ち下がり特性を持つイベントを、波高・面積だけでは区別できない場合がある。

本仕様では、
1. 波形の立ち上がり時間・立ち下がり時間をイベントごとのパラメータとして算出・保存する。
2. これらの値に対する選択カットを解析に導入する。

## 2. 用語定義

- **立ち上がり時間 (rise time)**: 波高 (ペデスタル差し引き後の `p_max - pedestal`) に対して、振幅が **10% → 90%** を通過するのに要した時間。ピーク以前の区間で評価する。
- **立ち下がり時間 (fall time)**: ピーク以後の区間で、振幅が **90% → 10%** に減衰するのに要した時間。
- いずれも単純な閾値通過時刻ベースの計測とし、指数関数フィットは行わない (ユーザー確認済み: 閾値通過ベースを採用)。
- 通過時刻はサンプル間の**線形補間**で求め、サブサンプル精度を持たせる。

```
振幅
 ^
 |            /\
 |           /  \
 |     90% -/----\-
 |         /|    |\
 |     10% /-|    |-\
 |________/__|____|__\____> clock (sample index)
         t10r t90r t90f t10f
         |<-->|    |<-->|
        rise_time fall_time
```

## 3. 計算対象・処理段階

- 計算は **`source/Dat2Root.cc`** (`.dat` → `.root` 変換時) で行う (ユーザー確認済み)。
  - 既存の `p_max_ch1` / `p_min_ch1` / `t_max_ch1` / `t_min_ch1` と同じ設計思想: 生波形からイベントごとの特徴量を算出し、TTreeブランチとして保存する。
  - 単位は既存の `t_max_ch1` 等と同様に **サンプル (clock) 単位の実数** とする (物理時間への変換は `CalcRnRate.cc` 側で `DAQ.SAMPLING RATE` を使って行う。既存の `h_waveform_us` 変換と同じパターン)。
- 対象チャンネルは既存の選択カットに合わせて **ch1 のみ** とする。ch2 は将来拡張の余地として設計上排除しないが、本仕様のスコープ外とする (要確認事項として 8 節に記載)。

## 4. 新規TTreeブランチ (Dat2Root.cc)

| ブランチ名 | 型 | 内容 |
|---|---|---|
| `rise_time_ch1` | `double` | 立ち上がり時間 (サンプル単位, 10%→90%) |
| `fall_time_ch1` | `double` | 立ち下がり時間 (サンプル単位, 90%→10%) |

既存の命名規則 (`p_max_ch1` 等、`_ch1` サフィックス) に合わせる。

### 4.1 アルゴリズム

ペデスタル (`t_pedestal_ch1`, 先頭 `PEDESTAL_SAMPLES` 点の平均) を差し引いた振幅波形を用いる。

1. `amp[clock] = ch1[clock] - t_pedestal_ch1`
2. ピークサンプル `t_p_max_ch1` (既存の最大値探索結果) を基準とする。
3. **立ち上がり**: `clock` を `t_p_max_ch1` から `0` に向かって逆順に走査し、
   - 振幅が `0.9 * p_max` を最初に下回る点を `t90r`
   - さらに走査を続け `0.1 * p_max` を最初に下回る点を `t10r`
   - 隣接2サンプル間の線形補間で閾値通過時刻を求める。
   - `rise_time_ch1 = t90r - t10r`
4. **立ち下がり**: `clock` を `t_p_max_ch1` から `CLOCK_MAX-1` に向かって順走査し、
   - 振幅が `0.9 * p_max` を最初に下回る点を `t90f`
   - さらに `0.1 * p_max` を最初に下回る点を `t10f`
   - 同様に線形補間。
   - `fall_time_ch1 = t10f - t90f`
5. **異常系**: 波形終端まで閾値を下回らない (ロングテール/飽和) 、あるいは `p_max <= 0` などでピークが定義できない場合は `rise_time_ch1 = fall_time_ch1 = -1` (無効値) とし、後段のカットでは「カット対象外にしない」のではなく明示的に無効値として扱う (下記 5節)。

## 5. カット導入 (CalcRnRate.cc)

### 5.1 設定パラメータ (config/RD-anaconfig.json, `ana` セクションに追加)

既存の `area_threshold` (下限のみ) と異なり、時定数は上下限の**範囲カット**として設計する (パイルアップ等による異常に短い/長い時定数の両方を排除するため)。

```json
"rise_time_min_us": 0.0,
"rise_time_max_us": 1.0e9,
"fall_time_min_us": 0.0,
"fall_time_max_us": 1.0e9
```

- 単位は他の時間系パラメータ (`twin_avg_start_us` 等) に合わせて **マイクロ秒 (us)**。
- デフォルト値は「実質カット無し」の広い範囲とし、既存の `.root` ファイル・既存解析結果との後方互換性を保つ。
- 具体的な閾値はキャリブレーションデータでの分布確認後に決定する (8節の要確認事項)。

`verbose` 出力にも他パラメータと同様に追加する。

### 5.2 event loop への追加

`source/CalcRnRate.cc` の該当ブランチ読み込みに追加:

```cpp
double t_rise_time;
double t_fall_time;
tree->SetBranchAddress( "rise_time_ch1", &t_rise_time );
tree->SetBranchAddress( "fall_time_ch1", &t_fall_time );
```

- 既存の `.root` ファイルに新ブランチが存在しない場合に `SetBranchAddress` が失敗してクラッシュ/警告になることを避けるため、`tree->GetBranch("rise_time_ch1")` 等で存在確認したうえでアドレスを設定する。存在しない場合はカットを無効化 (常に通過) し、その旨を標準出力に警告表示する。これにより **旧ファイルの再変換を必須にしない**。

カット自体は既存の `area` / `ph` / `neg veto` カット群 (CalcRnRate.cc:353-361 相当) の直後に追加する:

```cpp
// waveform shape cut
double rise_time_us = t_rise_time / sampling_hertz * 1e6;
double fall_time_us = t_fall_time / sampling_hertz * 1e6;
if ( t_rise_time < 0 || rise_time_us < rise_time_min_us || rise_time_us > rise_time_max_us ) {
    continue;
}
if ( t_fall_time < 0 || fall_time_us < fall_time_min_us || fall_time_us > fall_time_max_us ) {
    continue;
}
```

- 無効値 (`-1`) は常にカットで棄却する。

### 5.3 QA用ヒストグラム (新規追加)

既存の `h_spectrum_ph_all` / `h_spectrum_ph` (カット前/後の対比) と同じパターンで追加し、閾値調整をプロットから行えるようにする。

- `h_rise_time_all` / `h_rise_time` (カット前後の立ち上がり時間分布)
- `h_fall_time_all` / `h_fall_time` (カット前後の立ち下がり時間分布)
- `h_rise_fall_all` (`TH2D`, rise vs fall 散布図、PSDの目視確認用)
- 出力先は既存の `output->Write()` フローに合わせて ROOT ファイルへ保存。プロット画像化は既存の `pt_rnrate` / `pt_vis` 系のcanvas出力パターンを踏襲。

## 6. Dat2Root.cc 側の変更まとめ

- ペデスタル計算・`p_max`/`t_max` 探索の後段に、上記アルゴリズムで `rise_time_ch1` / `fall_time_ch1` を計算するブロックを追加。
- `tree->Branch("rise_time_ch1", &t_rise_time_ch1, "rise_time_ch1/D")` 等を追加。
- イベントリセット部分 (`t_pedestal_ch1 = t_pedestal_ch2 = 0.0;` 等の並び) に `t_rise_time_ch1 = t_fall_time_ch1 = -1.0;` の初期化を追加。

## 7. 後方互換性・移行

- 旧`.root`ファイル (新ブランチ無し) は `CalcRnRate.cc` 側の存在チェックによりそのまま解析可能 (時定数カットは無効化される)。
- 新ブランチを使いたい場合は該当runの `.dat` を `Dat2Root` で再変換する必要がある。既存run全件の再変換は本仕様のスコープ外とし、必要に応じて別タスクとする。

## 8. 確定事項 (ユーザー回答, 2026-08-12)

1. **閾値パーセンテージ**: 10%-90% を採用。C++コード上の変数 (`Dat2Root.cc` の `RISE_FALL_LOW_FRACTION` / `RISE_FALL_HIGH_FRACTION`) として実装し、将来変更しやすくする。
2. **カット閾値の初期値**: `config/RD-anaconfig.json` にパラメータとして追加。初期値は `/home/msgc/RD5/data/20260731` の実データ (227イベント) を参照して決定 (詳細は実装ログ参照)。
3. **ch2 の扱い**: 不要。ch1 のみに実装する。
4. **既存 `.root` ファイルの再変換要否**: 不要。新規runのみ対象とし、旧ファイルはブランチ存在チェックでカットを無効化して後方互換を保つ。

## 9. 動作確認計画

- `Dat2Root` : 既知波形 (立ち上がりの速いアルファ線パルス、ノイズパルス) を含む `.dat` を変換し、`rise_time_ch1` / `fall_time_ch1` が波形から目視で妥当な値になっているか `DrawWaveform.cc` 等で確認。
- `CalcRnRate` : 新設定キーを追加した `RD-anaconfig.json` でビルド・実行し、
  - 設定なし (デフォルト範囲) では現行のイベント数・スペクトルが変化しないことを確認 (後方互換性)。
  - 閾値を絞った場合にイベント数が想定通り減ることを確認。
  - 旧`.root`ファイル (新ブランチ無し) に対してクラッシュせず、カットが無効化されることを確認。
