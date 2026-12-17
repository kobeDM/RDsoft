# RDsoft
Softwares for NEWAGE radon detectors. DAQ with ALADM 2000 and analysis with ROOT framework.
Detail info. will be found here: https://ppwww.phys.sci.kobe-u.ac.jp/~newage/wiki/?RD-DAQ

```
$ cd ~/
$ git clone https://github.com/kobeDM/RDsoft
```

## Requires boost
```
$ sudo apt install libboost-dev
```

## DAQ
### Setup
Install adalm drivers following the REAEDME in 
https://github.com/kobeDM/adalm

If you do not want to build `RD-daq` and the `libm2k` dependent parts, disable it at CMake configure time.

```
$ cd RDsoft
$ mkdir build && cd build && cmake ../source -DBUILD_RDDAQ=OFF && make && make install
```

If you want to build `RD-daq` as well, use the default configure command.
On a PC without ROOT (e.g. a DAQ-only PC), use `-DBUILD_ROOT=OFF` to skip `Dat2Root`/`CalcRnRate` (note the single `=`; `-DBUILD_ROOT==OFF` is not treated as OFF).

```
$ cd RDsoft
$ mkdir build && cd build && cmake ../source && make && make install
```

### Run
```
$ cd ~/RD?/data
$ run_rd_daq.py -v 0.2                              # trigger threshold 0.2 V (default 0.1 V)
$ nohup run_rd_daq.py -v 0.2 > nohup.out 2>&1 &     # in the background (e.g. from remote)
$ kill_rd_daq.py                                    # find and stop RD-daq / run_rd_daq.py
```
`kill_rd_daq.py` lists the DAQ processes of the current user and, after confirmation, stops them (SIGINT, then SIGTERM/SIGKILL if they do not exit). `-l` only lists, `-y` skips the confirmation, `--testpulse` also stops `RD-testpulse` / `run_rd_testpulse.py`.
`run_rd_daq.py` creates a new run directory `YYYYMMDD` (or `YYYYMMDD_N`) and streams `RD-daq`'s own live progress (subrun markers, event count) straight to the shell.
If `RD-daq` fails to start (e.g. `Unable to claim interface ... Device or resource busy` when another program still holds the ADALM), an empty run directory is left behind; remove it, otherwise it becomes the "latest run" for `run_rd_mon`.

### Test pulse (readout chain check)
`run_rd_testpulse.py` outputs a square test pulse from ADALM Analog Out W1 (0 V -> amplitude, 50% duty) into the readout chain and records Analog In exactly like `RD-daq` (same `RD.cnf` / `RD_N.dat` format), stopping after the given number of pulses (or Ctrl+C). The pulse is switched off on exit. Stop the normal DAQ first (the ADALM can only be used by one program).

```
$ mkdir -p ~/RD?/testpulse/data ~/RD?/testpulse/ana
$ cd ~/RD?/testpulse/data
$ run_rd_testpulse.py                         # 100 Hz, 1.0 V, 1000 pulses, trigger 0.1 V
$ run_rd_testpulse.py -f 50 -a 0.5 -n 2000 -v 0.05
$ cd ../ana && run_rd_ana.py YYYYMMDD         # analyze like a normal run
```
It refuses to run in a normal measurement directory (`.../RD?/data`), since `run_rd_mon` would pick a test pulse run up as the latest run (`--force` overrides). The DAC sample rate is chosen automatically; the actual frequency is printed and written to `RD.cnf`.

### Live oscilloscope (signal check before a run)
`run_rd_scope.py` connects directly to the ADALM2000 and continuously plots CH1/CH2 with matplotlib (free-running, no triggering). No data is saved; use it to check the signal/threshold before starting a real DAQ run.

```
$ cd RDsoft
$ python3 -m venv --system-site-packages venv && source venv/bin/activate && pip install matplotlib
$ run_rd_scope.py
```


## Analysis
Here quick analysis will be performed by: 
```
$ cd ~/RD?/ana
$ run_rd_ana.py                # latest run in ../data
$ run_rd_ana.py YYYYMMDD       # a specific run
```
It converts `../data/<run>/RD_*.dat` to ROOT (`Dat2Root`), chains them, and runs `CalcRnRate`, writing `rnrate.png`, `vis.png` and `plots.root` to `<run>/` and the daily Po rates to `rnmon/`.
On the first analysis of a run, `config/RD-anaconfig.json` is copied to `<run>/RD-anaconfig.json`; that per-run copy is what is used afterwards (only its `DAQ` section is refreshed from `RD.cnf`), so per-run settings such as excluded periods go there.

`vis.png` shows the number of events remaining after each selection step: all triggers -> time exclusion -> area/pulse-height cut -> negative-polarity veto -> rise/fall-time shape cut (= "Selected events" in all plots). The "All events" histograms (including "Waveform (all events)") are filled after the time exclusion.

If you want to exclude events from analysis by time range (e.g. noise bursts), add one or more time windows under `ana.exclude_unixtime_ranges` in `<run>/RD-anaconfig.json` (or in `config/RD-anaconfig.json` before the run is first analyzed).
Each entry should contain a Unix time `start` and `end` value, and any event whose time span overlaps one of these intervals is skipped.
The excluded live time is also removed from the rate normalization, so both the plotted rate values and the associated error bars are corrected accordingly.

```json
{
  "ana": {
    "exclude_unixtime_ranges": [
      {"start": 1710000000, "end": 1710003600},
      {"start": 1710010000, "end": 1710015000}
    ]
  }
}
```

The same excluded intervals are shown as gray shaded bands in the rate plot for quick visual inspection.

## Combining runs
```
$ cd ~/RD?/ana
$ run_combine_runs.py 20261003_1 20261010 -o combined_results/20261003_20261010
```
Combines the per-run rate results (`plots.root`) on one elapsed-time axis starting at the first run's `RUN START` (`rootmacros/CombineRuns.cc`), and writes `Rn_rate_combined.png`, a merged `RD-anaconfig.json` (union of the excluded periods) and `run_list.txt`. Without `-o`, the output directory is `<oldest date>-<newest date>`. Note that it writes `run_list.txt` in the current directory as well.

## Analysis including influxdb update
`run_rd_mon.py` performs **one monitoring pass and exits** (runs on **na16**, since its config points at the local InfluxDB/grafana-image host 10.37.0.216): for each `activate: true` detector in `config/RD-monconfig.json`, it runs the same analysis as `run_rd_ana.py`, rsyncs the resulting `rnrate.png`/`vis.png` to the grafana image host (requires passwordless ssh key auth to `hostuser@host` from that config), and writes the Po rates to InfluxDB. Periodic execution is left to a scheduler such as cron; the `interval` key in the config is no longer used.

```
# crontab -e  (every 5 minutes)
*/5 * * * * /path/to/RDsoft/scripts/cron_rd_mon.sh
access http://10.37.0.216:3000/
check the energy spectrum on na16:~/RD?/ana/YYYYmmDD/rnrate.png
```
`scripts/cron_rd_mon.sh` sources the environment script (`RD_ENV`, default `~/setup.sh`), runs `run_rd_mon.py` in `~/status/radon`, and appends the output with start/end times and the exit code to `~/status/radon/logs/run_rd_mon_YYYYMMDD.log`. `RDSW`, `RD_ENV`, `LOG_DIR`, `WORK_DIR` can be overridden by environment variables. Check the log for progress/errors. The exit code is 1 if any detector failed (or InfluxDB is unreachable), otherwise 0.

If a previous run is still going when the next one starts, the new run exits immediately (lock file `run_rd_mon.lock` in the temp directory). Errors (rsync/ssh failure, missing `rnmon` files, malformed rate files, analysis failures) are printed as `Warning:`/`Error:` lines and only skip that step or that detector for the current run. A missing `rnmon` directory is created automatically. Only rate files that are new or changed since the last successful write are sent to InfluxDB; the sent mtimes are stored in `<ana_dir>/rnmon/mon_state.json` (delete it to resend the full history).

`run_rd_mon.py` also uses the same exclusion config and skips events whose `#Ev.` header timestamp falls inside any excluded period.
