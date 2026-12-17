#!/usr/bin/env python3
"""Find and stop the DAQ processes (RD-daq / run_rd_daq.py, optionally the test pulse ones)."""

import os
import sys
import time
import signal
import argparse
import subprocess

DAQ_NAMES = ["run_rd_daq.py", "RD-daq"]
TESTPULSE_NAMES = ["run_rd_testpulse.py", "RD-testpulse"]

# INT first (same as Ctrl+C), then TERM, then KILL if a process still does not exit.
STOP_SIGNALS = [(signal.SIGINT, 5.0), (signal.SIGTERM, 5.0), (signal.SIGKILL, 2.0)]


def arg_parser():
    parser = argparse.ArgumentParser(description="Find and stop RD-daq / run_rd_daq.py processes of the current user")
    parser.add_argument("-y", "--yes", action="store_true", help="Do not ask for confirmation")
    parser.add_argument("-l", "--list", action="store_true", help="Only list the processes, do not stop them")
    parser.add_argument("--testpulse", action="store_true", help="Also stop RD-testpulse / run_rd_testpulse.py")
    return parser.parse_args()


def find_processes(names):
    out = subprocess.run(["ps", "-u", str(os.getuid()), "-o", "pid=,etime=,args="], capture_output=True, text=True).stdout
    procs = []
    for line in out.splitlines():
        parts = line.split(None, 2)
        if len(parts) < 3:
            continue
        pid, etime, args = int(parts[0]), parts[1], parts[2]
        if pid == os.getpid():
            continue
        tokens = args.split()
        # Match the program itself (argv[0] or the script run by python), not e.g. an editor or grep.
        candidates = [os.path.basename(t) for t in tokens[:2]]
        if any(name in candidates for name in names):
            procs.append((pid, etime, args))
    return procs


def is_alive(pid):
    try:
        os.kill(pid, 0)
    except ProcessLookupError:
        return False
    except PermissionError:
        return True
    return True


def stop(pids):
    remaining = list(pids)
    for sig, wait_sec in STOP_SIGNALS:
        if not remaining:
            break
        for pid in remaining:
            try:
                os.kill(pid, sig)
            except ProcessLookupError:
                pass
        deadline = time.time() + wait_sec
        while time.time() < deadline:
            remaining = [pid for pid in remaining if is_alive(pid)]
            if not remaining:
                break
            time.sleep(0.2)
        if remaining:
            print(f"  still running after {signal.Signals(sig).name}: {remaining}")
    return remaining


def main():
    args = arg_parser()
    names = DAQ_NAMES + (TESTPULSE_NAMES if args.testpulse else [])
    procs = find_processes(names)
    if not procs:
        print("No DAQ process found.")
        return 0

    print("DAQ processes:")
    for pid, etime, cmd in procs:
        print(f"  {pid:>7}  {etime:>12}  {cmd}")
    if args.list:
        return 0

    if not args.yes:
        answer = input("Stop these processes? [y/N] ").strip().lower()
        if answer not in ("y", "yes"):
            print("Aborted.")
            return 1

    remaining = stop([pid for pid, _, _ in procs])
    if remaining:
        print(f"Error: could not stop {remaining}")
        return 1
    print("Stopped.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
