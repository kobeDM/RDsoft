# 2026-08-12 波形形状カット 実データ検証ログ

対象仕様: `docs/updates/2026-08-12_waveform-rise-fall-time.md`
対象実装: `docs/implementations/2026-08-12_waveform-rise-fall-time.md`
画像: `docs/implementations/assets/2026-08-12_waveform-rise-fall-time/` (コミット対象外。ローカル参照用)

## 検証データ

- ラン: `/home/msgc/RD5/data/20260731` (RD5, `RD_0.dat`, 227イベント)
- 検証用に `/tmp/.../scratchpad/waveform-tune/` へコピーし、下記手順で処理(本番データ・本番ana領域には触れていない)。

```
Dat2Root -i data/20260731/RD_0.dat -o root/RD_0.root -c RD-anaconfig.json -v
CalcRnRate -i root/RD_0.root -o ana/20260731 -c RD-anaconfig.json -d RD5 -m mon/2026 -v
```

- 適用した形状カット閾値 (`config/RD-anaconfig.json` の初期値):
  `rise_time_min_us=0.5`, `rise_time_max_us=60.0`, `fall_time_min_us=0.5`, `fall_time_max_us=50.0`

## カット段階ごとのイベント数

| 段階 | イベント数 | 備考 |
|---|---:|---|
| 全トリガイベント | 227 | `area_threshold`, `pulse_height_threshold` は本検証では既定値0(実質無効) |
| negative veto 通過後 | 130 | 既存カット。97件がここで棄却 |
| + 波形形状カット (rise/fall) 通過後 | 108 | 新規カット。negative veto 通過分から追加で22件棄却 |

### 波形形状カットによる追加棄却の内訳 (negative veto 通過済み130件中)

| 棄却理由 | 件数 |
|---|---:|
| `fall_time_ch1` が無効値(-1): 記録波形(102.4us)内で90%→10%まで減衰しきらない | 21 |
| `rise_time_ch1` が `[0.5, 60.0]us` の範囲外 | 2 |
| `fall_time_ch1` が `[0.5, 50.0]us` の範囲外(有効値のみ) | 0 |
| `rise_time_ch1` が無効値(-1) | 0 |
| (重複を除いた実質棄却数) | 22 |

→ 現状のデータでは、形状カットの効果は主に「記録ウィンドウ内で波形が減衰しきらない(パイルアップ・飽和疑い)イベントの除去」であり、`min/max` レンジによる棄却は少数(2件)にとどまる。

## プロット

### 1. 立ち上がり時間 (rise time): カット前後比較

青: 全トリガイベント (N=227) / 赤: 全カット(面積・波高・negative veto・形状)通過後 (N=108)。
点線は `rise_time_min_us`(0.5us、原点に近く図上ではほぼ0軸に重なる)と `rise_time_max_us`(60us)。

![rise time before/after](assets/2026-08-12_waveform-rise-fall-time/rise_time_before_after.png)

左端(1〜2us付近)に約74イベントの明瞭なピークがあり、これは検出器のプリアンプ整形時間に対応する「素直な単一アルファ線パルス」の集団と考えられる。それより裾を引く成分(5〜70us超)がノイズ・パイルアップ等の非物理的な波形に対応し、`rise_time_max_us=60us` 付近でその裾の大部分がカットされている。

### 2. 立ち下がり時間 (fall time): カット前後比較

同上、fall time について。

![fall time before/after](assets/2026-08-12_waveform-rise-fall-time/fall_time_before_after.png)

8〜25us付近に主要な分布があり、大部分のイベントは `fall_time_min/max_us=[0.5,50]us` の範囲内に収まっている(青と赤がほぼ重なる)。上記の通り、実際の棄却の主因は本ヒストグラムに現れない「無効値(-1、範囲外ではなく未測定)」の21件である。

### 3. Rise vs Fall 2次元散布図(全トリガイベント)

赤枠が採用領域 (`[rise_time_min,max] x [fall_time_min,max]`)。

![rise vs fall 2D](assets/2026-08-12_waveform-rise-fall-time/rise_vs_fall_2d.png)

低rise・低fall(左下)に主要な集団があり、採用領域内に収まっている。rise/fallともに大きい方向へ広がる裾は個別に棄却対象となる。

## 所見・注意点

- 形状カットは実データに対して意図通り機能し、negative veto 単独では除去できない「記録ウィンドウ内で減衰しきらない」イベントを追加で棄却できることを確認した。
- 本検証は単一の短時間ラン(227イベント)によるものであり、初期閾値(0.5–60us / 0.5–50us)は暫定値である。統計を増やしたうえでの再チューニングを推奨する(`docs/implementations/2026-08-12_waveform-rise-fall-time.md` に既述)。
- 本番の `data/` `ana/` ディレクトリには一切変更を加えていない。検証はスクラッチ領域内で完結している。

---

## 追加検証: タイトカット案 (rise_time≤5us, fall_time≤25us)

上記の初期値(rise: 0.5-60us, fall: 0.5-50us)による検証プロットを確認したうえで、より物理的な単発アルファ線パルス集団(rise time 1-2us付近のピーク、fall time 8-25us付近の主分布)に絞り込む、タイトな上限値の案 (`rise_time_max_us=5.0`, `fall_time_max_us=25.0`, `min`は0.5usのまま) で同一データを再解析した。**この値は `config/RD-anaconfig.json` の既定値には反映しておらず、比較検討用の追加解析。**

```
CalcRnRate -i root/RD_0.root -o ana_tight/20260731 -c RD-anaconfig_tight.json -d RD5 -m mon/2026 -v
```

### カット段階ごとのイベント数(タイトカット案)

| 段階 | イベント数 |
|---|---:|
| 全トリガイベント | 227 |
| negative veto 通過後 | 130 |
| + 波形形状カット (rise≤5us, fall≤25us) 通過後 | 73 |

初期値案(0.5-60us/0.5-50us)では130→108だったのに対し、タイトカット案では130→73と、約56%まで絞り込まれる。

### 棄却内訳 (negative veto 通過済み130件中、各条件は独立集計・重複あり)

| 棄却理由 | 件数 |
|---|---:|
| `fall_time_ch1` が無効値(-1) | 21 |
| `rise_time_ch1` が `[0.5, 5.0]us` の範囲外 | 52 |
| `fall_time_ch1` が `[0.5, 25.0]us` の範囲外(有効値のみ) | 8 |
| `rise_time_ch1` が無効値(-1) | 0 |

### プロット(タイトカット案)

#### 立ち上がり時間

![rise time tight](assets/2026-08-12_waveform-rise-fall-time/rise_time_before_after_tight.png)

1-2us付近の物理的なピーク集団のみが赤(カット後)に残り、それより裾を引く成分がほぼ全て棄却されている。

#### 立ち下がり時間

![fall time tight](assets/2026-08-12_waveform-rise-fall-time/fall_time_before_after_tight.png)

主分布(8-25us)の右裾(20-25us付近)が一部カットされ、分布形状がより対称・単峰に近づいている。

#### Rise vs Fall 2次元散布図

![rise vs fall 2D tight](assets/2026-08-12_waveform-rise-fall-time/rise_vs_fall_2d_tight.png)

左下の主集団に加え、rise/fallが相関して大きくなる斜めの副集団(パイルアップ等の疑い)が別途存在することが確認できる。タイトカット案ではこの副集団もあわせて除外される。

### 波形イベント重ね書き比較(カット前後)

`h_waveform_all`(カット前・全トリガイベント)と `h_waveform`(カット後・全カット通過イベント)を同一クロック範囲・同一ADC範囲で並べたもの(クロック450-900 = ピーク前後の区間)。

![waveform overlay before/after](assets/2026-08-12_waveform-rise-fall-time/waveform_overlay_before_after.png)

- 左(カット前、N=227): 立ち上がり後になだらかな山や長い肩を持つ波形、ベースラインが揺れたままの波形など、形の揃わない波形が多数混在している。
- 右(カット後、N=73): 鋭い立ち上がりと単調な指数減衰的な立ち下がりを持つ、形の揃った波形群に絞られている。目視でも波形形状カットが意図通り「素直な単発パルス」を選別していることが確認できる。

### 所見(タイトカット案)

- タイトカット案は初期値案よりも明確に「単発の綺麗なパルス」を選別できるが、その分イベント数は130→73(初期値案は130→108)と統計を約44%失う。
- 検出効率(真のアルファ崩壊由来イベントの選別純度 vs 統計量)のトレードオフになるため、どちらを採用するかは解析の目的(バックグラウンド純度を優先するか、統計を優先するか)次第。本ドキュメントの結果を踏まえてユーザー側で最終値を判断されたい。
- 本番の `config/RD-anaconfig.json` は前回検証時の値(rise: 0.5-60us, fall: 0.5-50us)のままとしている。タイトカット案を採用する場合は別途反映が必要。

---

## 追加検証: 4-10 MeV エネルギースペクトルのカット段階別比較

`CalcRnRate.cc` の `h_spectrum` と同じ設計(ビン数・範囲は `view.show_sp_bin_MeV`/`show_sp_min_MeV`/`show_sp_max_MeV` = 100bin, 4-10 MeV。エネルギー較正は `ene = cal_a * ph + cal_b`, `ph = (p_max_ch1 - pedestal_ch1) * 0.001`)で、以下3段階のスペクトルを重ね描きした。正規化は `Counts / day / MeV`、livetimeは `CalcRnRate` と同じ実効値 11.9524日。

**較正係数**: 当初リポジトリ既定値の `cal_factor_a_RD5=7.2` で計算していたが、本ラン(RD5, 20260731)の実際の解析config `/home/msgc/RD5/ana/20260731/RD-anaconfig.json` では `cal_factor_a_RD5=24.0`(`cal_factor_b_RD5=0` は同じ)であることが判明したため、こちらに合わせて再計算した(このセクションは再検証版で上書き済み)。

1. 全トリガイベント (N=227)
2. + area/pulse height/negative veto 通過後 (N=130、area/ph閾値は本検証では0のため実質negative vetoのみ)
3. + rise/fall time veto 通過後 (N=108、閾値は `config/RD-anaconfig.json` の初期値 0.5-60us/0.5-50us)

背景の帯は `CalcRnRate.cc` と同じ定義のPo-218/Po-214/Po-212 ROI(`ene_reso=2.5%`, `ene_win_lower=3σ`, `ene_win_upper=0σ`)。

![energy spectrum by cut stage](assets/2026-08-12_waveform-rise-fall-time/energy_spectrum_by_cut_stage.png)

参考: 較正後の全イベントのエネルギー分布を4-10MeVに限定せず0-40MeVで見たもの(赤破線が4MeV, 10MeVの範囲)。

![energy spectrum wide range](assets/2026-08-12_waveform-rise-fall-time/energy_spectrum_wide_range.png)

全227イベント中、4-10MeVに入るのは95件(4MeV未満102件、10MeV超30件)。`cal_factor_a_RD5=7.2` で計算していた際(4-10MeV内わずか10点未満)と比べ、統計が大幅に増え、より妥当な結果になった。

### 所見

- 正しい較正係数(24.0)を用いると、4-10MeV領域に十分な統計(95イベント)が入り、低エネルギー側から緩やかに立ち下がる連続的な分布が確認できる。個々のPo ROI内に明確なピーク(単色線)は今のところ視認できないが、これは227イベント・12日という統計の少なさによるものと考えられる。
- negative veto および rise/fall time veto を適用しても、4-10MeV領域の分布形状が大きく崩れたり、特定のエネルギー帯だけが不自然に消えたりする様子はない。少なくとも「本来アルファ線由来と思われる高エネルギーイベントを形状カットが誤って大量に落とす」ような副作用は見られない。
- 統計を増やした長時間ランでの再検証により、Po-218/214/212のピーク構造とカットの効果をより定量的に評価できると考えられる。
