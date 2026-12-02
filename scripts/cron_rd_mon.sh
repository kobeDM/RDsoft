#!/bin/bash
# Cron wrapper for run_rd_mon.py: sets up the environment and appends the
# result of each run to a per-day log file.
#
# Optional environment variables:
#   RDSW     RDsoft top directory (default: parent of this script's directory)
#   RD_ENV   environment setup script to source (default: ~/setup.sh)
#   LOG_DIR  log directory (default: ~/status/radon/logs)
#   WORK_DIR working directory (default: ~/status/radon)

WRAP_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
export RDSW="${RDSW:-$(dirname "$WRAP_DIR")}"
RD_ENV="${RD_ENV:-$HOME/setup.sh}"
LOG_DIR="${LOG_DIR:-$HOME/status/radon/logs}"
WORK_DIR="${WORK_DIR:-$HOME/status/radon}"

mkdir -p "$LOG_DIR" "$WORK_DIR"
LOG="$LOG_DIR/run_rd_mon_$(date +%Y%m%d).log"

{
  echo "=== start $(date '+%F %T') ==="
  if [ -f "$RD_ENV" ]; then
    source "$RD_ENV"
  else
    echo "Warning: environment script not found: $RD_ENV"
  fi
  cd "$WORK_DIR" || exit 1
  "$WRAP_DIR/run_rd_mon.py"
  rc=$?
  echo "=== end $(date '+%F %T') exit=$rc ==="
} >> "$LOG" 2>&1
