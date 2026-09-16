#!/usr/bin/env python3
import os
import json
import subprocess
import argparse
from copy import deepcopy


RDSW = os.environ["RDSW"]
ROOT_MACRO_PATH = os.path.join(RDSW, "rootmacros", "CombineRuns.cc")

RUN_LIST_FILE = "run_list.txt"
ANACONFIG_FILE = "RD-anaconfig.json"


def arg_parser():
    parser = argparse.ArgumentParser(description="Combine RD analysis results from multiple runs")
    parser.add_argument("periods", nargs="+", help="List of period names to combine (e.g. 20260101 20260102)")
    parser.add_argument("-o", "--output", help="Output directory for combined results (default: <oldest period date>-<newest period date>)", default=None)
    return parser.parse_args()


def period_date(period):
    """Leading YYYYMMDD date of a period directory name (handles suffixes like _1, .org)."""
    return period[:8]


def sort_periods(periods):
    return sorted(periods, key=period_date)


def make_output_dir(output_dir):
    if not os.path.exists(output_dir):
        os.makedirs(output_dir)
        print(f"  Created output directory: {output_dir}")
    else:
        print(f"  Output directory already exists: {output_dir}")


def make_run_list(periods, current_dir):
    run_dirs = []
    for period in periods:
        run_dir = os.path.join(current_dir, period)
        if not os.path.exists(run_dir):
            print(f"  Warning: Run directory '{run_dir}' does not exist. Skipping.")
            continue
        run_dirs.append(run_dir)

    with open(RUN_LIST_FILE, "w") as f:
        for run_dir in run_dirs:
            f.write(run_dir + "\n")

    return RUN_LIST_FILE, run_dirs


def load_config(run_dir):
    with open(os.path.join(run_dir, ANACONFIG_FILE)) as f:
        return json.load(f)


def make_combined_config(run_dirs, output_dir):
    """Merge each run's RD-anaconfig.json into one config for the combined output, so
    later analysis (e.g. fitting) on the combined result can follow a single config:
      - base fields (calibration, thresholds, DAQ.RUN START, ...) come from the earliest run
      - ana.exclude_unixtime_ranges is the union of all runs' deadtime windows (already
        absolute unixtimes, so no offset conversion is needed)
      - ana.integ_win_end_in_days / ana.fit_win_end_in_days are extended to cover the
        latest run so a fit over the full combined range isn't silently truncated
    """
    configs = [load_config(run_dir) for run_dir in run_dirs]
    combined_config = deepcopy(configs[0])

    exclude_ranges = []
    for config in configs:
        exclude_ranges.extend(config.get("ana", {}).get("exclude_unixtime_ranges", []))
    combined_config["ana"]["exclude_unixtime_ranges"] = exclude_ranges

    earliest_run_start = float(combined_config["DAQ"]["RUN START"])
    latest_config = configs[-1]
    latest_offset_days = (float(latest_config["DAQ"]["RUN START"]) - earliest_run_start) / 86400.0
    for key in ("integ_win_end_in_days", "fit_win_end_in_days"):
        combined_config["ana"][key] = latest_offset_days + latest_config["ana"][key]

    output_path = os.path.join(output_dir, ANACONFIG_FILE)
    with open(output_path, "w") as f:
        json.dump(combined_config, f, indent=4)
    print(f"  Wrote combined config: {output_path}")
    return output_path


def execute_root_macro(run_list, output_dir):
    cmd = f"root -l -b -q '{ROOT_MACRO_PATH}(\"{run_list}\", \"{output_dir}\")'"
    print(f"Executing ROOT macro to combine runs: {cmd}")
    subprocess.run(cmd, shell=True)


def main():
    print("### run_combine_runs.py ###")
    args = arg_parser()
    periods = sort_periods(args.periods)
    print(f"Periods to combine (chronological): {periods}")

    output_dir = args.output
    if output_dir is None:
        output_dir = f"{period_date(periods[0])}-{period_date(periods[-1])}"
    print(f"Output directory  : {output_dir}")

    make_output_dir(output_dir)
    run_list, run_dirs = make_run_list(periods, os.getcwd())
    if not run_dirs:
        print("  Error: no valid run directories found.")
        return
    make_combined_config(run_dirs, output_dir)
    execute_root_macro(run_list, output_dir)


if __name__ == "__main__":
    main()
