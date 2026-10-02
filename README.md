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

### Live oscilloscope (signal check before a run)
`run_rd_scope.py` connects directly to the ADALM2000 and continuously plots CH1/CH2 with matplotlib (free-running, no triggering). No data is saved; use it to check the signal/threshold before starting a real DAQ run.

```
$ cd RDsoft
$ python3 -m venv --system-site-packages venv && source venv/bin/activate && pip install matplotlib
$ run_rd_scope.py
```

### Live DAQ monitor (event count / rate)
`monitor_rd_daq.py` launches `RD-daq` and shows a live, overwritten "Events / Rate" line in the terminal. The line is finalized (a new line is started) whenever the output subrun file switches.

```
$ cd ~RD?/data (?=1 or 2 or 3)
$ monitor_rd_daq.py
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
Grafana monitoring will be performed by: 
```
# If you want to output a result plot, use ssh key authentication.
$ cd ~status/radon
$ nohup runRD-mon.py &(monitoring runner including auto analysis)
access http://10.37.0.216:3000/
check the energy spectrum on na16:~/RD?/ana/YYYYmmDD/rnrate.png
```

`runRD-mon.py` also uses the same exclusion config and skips events whose `#Ev.` header timestamp falls inside any excluded period.
