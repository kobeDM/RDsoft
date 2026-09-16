# 2026-08-19 波形形状カット 再検証ログ(統計量増加後のRD5 20260731)

対象仕様: `docs/updates/2026-08-12_waveform-rise-fall-time.md`
対象実装: `docs/implementations/2026-08-12_waveform-rise-fall-time.md`
前回検証(227イベント時点): `docs/implementations/2026-08-12_waveform-rise-fall-time_verification.md`
画像: `docs/implementations/assets/2026-08-19_waveform-rise-fall-time/` (コミット対象外。ローカル参照用)

## 背景

`/home/msgc/RD5/data/20260731/RD_0.dat` の測定が継続し、前回検証時の227イベントから **337イベント**(livetime 11.95日 → 18.94日)に増加した。あわせて `config/RD-anaconfig.json` の `rise_time_max_us` を `60.0` → **`5.0`** に変更した(`fall_time_max_us` は50.0のまま)。この現行設定での解析結果を検証する。

## 検証データ・手順

- ラン: `/home/msgc/RD5/data/20260731` (RD5, `RD_0.dat`, 337イベント, 18.9398日)
- 較正係数は本番の解析configと同じ `cal_factor_a_RD5=24.0`, `cal_factor_b_RD5=0`
- 形状カット閾値は `config/RD-anaconfig.json` の現行設定 `rise_time_min/max_us=0.5/5.0`, `fall_time_min/max_us=0.5/50.0`
- 検証はスクラッチ領域で実施し、本番の `/home/msgc/RD5/data/` `/home/msgc/RD5/ana/` は一切変更していない(較正係数の値のみ参照)。

```
Dat2Root -i data/20260731/RD_0.dat -o root_run2/RD_0.root -c RD-anaconfig_run2_tight5.json -v
CalcRnRate -i root_run2/RD_0.root -o ana_run2_tight5/20260731 -c RD-anaconfig_run2_tight5.json -d RD5 -m mon_run2/2026 -v
```

## カット段階ごとのイベント数

| 段階 | イベント数 |
|---|---:|
| 全トリガイベント | 337 |
| + area/pulse height 通過後 | 309 |
| + negative veto 通過後 | 187 |
| + 波形形状カット (rise≤5us, fall≤50us) 通過後 | **117** |

`rise_time_max_us=60.0` の場合の155件と比べ、より単発パルスらしい波形に絞り込まれる分、117件まで減少する。

## プロット

### 1. 立ち上がり時間: カット前後比較

![rise time before/after](assets/2026-08-19_waveform-rise-fall-time/rise_time_before_after.png)

1〜2us付近のピーク集団のみが残り、それより裾を引く成分がほぼ全て棄却されている。

### 2. 立ち下がり時間: カット前後比較

![fall time before/after](assets/2026-08-19_waveform-rise-fall-time/fall_time_before_after.png)

### 3. Rise vs Fall 2次元散布図

![rise vs fall 2D](assets/2026-08-19_waveform-rise-fall-time/rise_vs_fall_2d.png)

低rise・低fallの主集団に加え、rise/fallが相関して増加する副集団(パイルアップ疑い)も統計が増えたことでより明確に見えており、タイトなrise上限カットによりこの副集団もあわせて除外される。

### 4. 波形イベント重ね書き比較(カット前後)

![waveform overlay before/after](assets/2026-08-19_waveform-rise-fall-time/waveform_overlay_before_after.png)

左(カット前、N=337)は肩の長い波形やなだらかな山を持つ波形が多数混在するのに対し、右(カット後、N=117)は鋭い立ち上がりと単調な指数減衰的な立ち下がりを持つ、形の揃った波形群に絞られている。

### 5. 4-10 MeV エネルギースペクトル(全カット適用後)

`CalcRnRate.cc` 本体の `h_spectrum` パネル(c_rate 2段目)をそのまま抽出したもの。**全カット(area/pulse height/negative veto/rise・fall time veto)を適用した後のヒストグラムのみ**を表示し、Po-218/Po-214/Po-212 ROI内のイベントを色分けしている(較正 `cal_a=24.0`、正規化 Counts/day/MeV、livetime 18.94日)。

![energy spectrum final only](assets/2026-08-19_waveform-rise-fall-time/energy_spectrum_final_only.png)

N=117のうち、Po-218/Po-214/Po-212の各ROI内にそれぞれ数件ずつイベントが入っている。統計はまだ少なく明確なピークとまでは言えないが、ROIごとの色分け表示によりカット後のイベントがどのエネルギー帯に属するか一目で確認できる。

## 所見

- `rise_time_max_us` を60usから5usに絞ったことで、negative veto通過後(187件)からさらに70件(約37%)が追加棄却され、最終的に117件まで絞り込まれた(60usの場合は155件)。
- 波形の重ね書き比較から、5us上限のほうが単発パルスらしい形の揃った波形をより厳密に選別できていることが視覚的にも確認できる。
- エネルギースペクトルは今回から「全カット適用後の1本のヒストグラムのみ」を表示する方式に変更した(以前の「カット段階別3本重ね書き」から簡略化)。カット段階ごとの詳細比較が必要な場合は `docs/implementations/2026-08-12_waveform-rise-fall-time_verification.md` を参照。
