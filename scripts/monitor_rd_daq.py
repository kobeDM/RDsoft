#!/usr/bin/env python3

import argparse
import re
import shlex
import subprocess
import sys
import time

from run_rd_daq import build_daq_command

TRIGGER_RE = re.compile(r"TRIGGER NUM\s*:\s*(\d+)")
SUBRUN_RE  = re.compile(r"SUBRUN")

RATE_WINDOW_SEC = 3.0  # sliding window used for the live event-rate estimate


def arg_parser():
    parser = argparse.ArgumentParser(description="Run RD-daq and show a live event count / rate line")
    parser.add_argument("-v", "--voltage", type=float, help="Threshold voltage (V)", default=0.1)
    args = parser.parse_args()
    return args


def format_status(trigger_num, rate_hz):
    return f"\rEvents: {trigger_num:8d}  Rate: {rate_hz:7.2f} Hz"


def monitor(cmd):
    cmd_str = " ".join(shlex.quote(c) for c in cmd)
    print("Running command:", cmd_str)

    proc = subprocess.Popen(cmd_str, shell=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, bufsize=1)

    history = []  # (monotonic_time, trigger_num) pairs within RATE_WINDOW_SEC
    line_open = False  # whether the current terminal line is an unfinished \r overwrite line

    try:
        for raw_line in proc.stdout:
            line = raw_line.strip()
            if not line:
                continue

            match = TRIGGER_RE.search(line)
            if match:
                trigger_num = int(match.group(1))
                now = time.monotonic()
                history.append((now, trigger_num))
                while history and now - history[0][0] > RATE_WINDOW_SEC:
                    history.pop(0)

                rate_hz = 0.0
                if len(history) >= 2:
                    dt = history[-1][0] - history[0][0]
                    dn = history[-1][1] - history[0][1]
                    if dt > 0:
                        rate_hz = dn / dt

                sys.stdout.write(format_status(trigger_num, rate_hz))
                sys.stdout.flush()
                line_open = True
                continue

            # Subrun (output file) boundary: finalize the live line before
            # resuming overwrite output for the new subrun.
            if SUBRUN_RE.search(line):
                if line_open:
                    sys.stdout.write("\n")
                    line_open = False
                print(line)
                history.clear()
                continue

            if line_open:
                sys.stdout.write("\n")
                line_open = False
            print(line)
    except KeyboardInterrupt:
        pass
    finally:
        if line_open:
            sys.stdout.write("\n")
        proc.terminate()
        proc.wait()


def main():
    args = arg_parser()
    cmd = build_daq_command(args.voltage)
    monitor(cmd)


if __name__ == "__main__":
    main()
