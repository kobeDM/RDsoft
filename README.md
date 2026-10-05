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

```
$ cd RDsoft
$ mkdir build && cd build && cmake ../source && make && make install
```

### Run
```
$ cd ~RD?/data (?=1 or 2 or 3)
$ runRD-daq.py (daq runner, use with adalm) 
$ runRD-daq.py & (daq runner, use with adalm, run in BG from remote) 
$ RD-daqkiller.py (daq killer)

```
`run_rd_daq.py` streams `RD-daq`'s own live progress (subrun markers, event count) straight to the shell.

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
$ cd ~RD?/data (?=1 or 2 or 3)
$ runRD-ana.py (analysis runner) 
```

If you want to exclude events from analysis by time range, edit the analysis config in `config/RD-anaconfig.json` and add one or more time windows under `ana.exclude_unixtime_ranges`.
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

## Analysis including influxdb update
`run_rd_mon.py` is a long-running daemon (runs on **na16**, since its config points at the local InfluxDB/grafana-image host 10.37.0.216) that loops forever: for each `activate: true` detector in `config/RD-monconfig.json`, it runs the same analysis as `run_rd_ana.py`, rsyncs the resulting `rnrate.png`/`vis.png` to the grafana image host (requires passwordless ssh key auth to `hostuser@host` from that config), and writes the Po rates to InfluxDB. It then sleeps for `interval` seconds (default 300) and repeats.

```
$ cd ~status/radon
$ nohup run_rd_mon.py > nohup.out 2>&1 & disown
access http://10.37.0.216:3000/
check the energy spectrum on na16:~/RD?/ana/YYYYmmDD/rnrate.png
```
Check `~status/radon/nohup.out` for progress/errors; `ps aux | grep run_rd_mon.py` to see if it's running. The script's shebang already runs it unbuffered (`env -S python3 -u`), so log lines show up as they happen rather than only being flushed in bursts.

Errors (rsync/ssh failure, missing `rnmon` files, malformed rate files, analysis failures) are printed as `Warning:`/`Error:` lines in `nohup.out` and only skip that step or that detector for the current cycle; the loop keeps running. A missing `rnmon` directory is created automatically. Only rate files that are new or changed since the last successful write are sent to InfluxDB (the full history is sent once at startup).

`run_rd_mon.py` also uses the same exclusion config and skips events whose `#Ev.` header timestamp falls inside any excluded period.
