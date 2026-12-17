#!/usr/bin/env python3

import os
import re
import sys
import argparse
import shlex
import subprocess
from datetime import datetime

RDSW = os.environ["RDSW"]
TESTPULSE_EXE = os.path.join(RDSW, "bin", "RD-testpulse")

SUBENTRIES    = 1000      # events per file
SAMPLING_NUM  = 1024      # clocks
SAMPLING_RATE = 10000000  # Hz
DYNAMIC_RANGE = 1         # 0: 25V, 1: 2.5V
TRIGGER_EDGE  = 0         # rising edge


def arg_parser():
    parser = argparse.ArgumentParser(description="Output a square test pulse from ADALM Analog Out (W1) and record Analog In like RD-daq")
    parser.add_argument("-f", "--frequency", type=float, default=100.0, help="Test pulse frequency (Hz) (default: %(default)s)")
    parser.add_argument("-a", "--amplitude", type=float, default=1.0, help="Test pulse height (V), square wave 0 V -> amplitude, 50%% duty (default: %(default)s)")
    parser.add_argument("-n", "--events", type=int, default=1000, help="Number of pulses (events) to record (default: %(default)s)")
    parser.add_argument("-v", "--voltage", type=float, default=0.1, help="Trigger threshold on CH1 (V) (default: %(default)s)")
    parser.add_argument("--comment", default="testpulse", help="Comment written to RD.cnf (default: %(default)s)")
    parser.add_argument("--force", action="store_true", help="Allow running inside a normal measurement data directory (.../RD?/data)")
    return parser.parse_args()


def is_measurement_data_dir(path):
    # Normal runs live in .../RD<N>/data, which run_rd_mon (cron) scans for the latest run.
    return re.search(r"/RD\d+/data/?$", os.path.realpath(path)) is not None


def make_run_dir():
    base = datetime.now().strftime("%Y%m%d")
    dir_name = base
    counter = 1
    while os.path.exists(dir_name):
        dir_name = f"{base}_{counter}"
        counter += 1
    os.makedirs(dir_name)
    print(f"Created directory: {dir_name}")
    return dir_name


def main():
    print("### run_rd_testpulse.py ###")
    args = arg_parser()

    if is_measurement_data_dir(os.getcwd()) and not args.force:
        print("Error: the current directory is a normal measurement data directory (.../RD?/data).")
        print("       Test pulse runs here would be picked up by run_rd_mon as the latest run.")
        print("       Run it in e.g. ~/RD?/testpulse/data instead (or pass --force).")
        sys.exit(1)

    dir_name = make_run_dir()
    cmd = [
        TESTPULSE_EXE,
        f"{dir_name}/RD",
        str(args.events),
        str(SUBENTRIES),
        str(SAMPLING_RATE),
        str(SAMPLING_NUM),
        str(DYNAMIC_RANGE),
        str(args.voltage),
        str(TRIGGER_EDGE),
        str(args.frequency),
        str(args.amplitude),
        args.comment,
    ]
    cmd_str = " ".join(shlex.quote(c) for c in cmd)
    print("Running command:", cmd_str)
    result = subprocess.run(cmd_str, shell=True)
    if result.returncode != 0:
        print("Error: command exited with code", result.returncode)
        # Do not leave an empty run directory behind when nothing was recorded.
        try:
            os.rmdir(dir_name)
            print(f"Removed empty directory: {dir_name}")
        except OSError:
            pass
        sys.exit(result.returncode)


if __name__ == "__main__":
    main()
