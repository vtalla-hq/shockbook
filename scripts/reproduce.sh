#!/usr/bin/env bash
# Builds, tests, runs every experiment, then redraws the charts and README tables. BUILD overrides the build folder.
set -euo pipefail
cd "$(dirname "$0")/.."
build=${BUILD:-build}
cmake -S . -B "$build" -DCMAKE_BUILD_TYPE=Release
cmake --build "$build" -j 4
ctest --test-dir "$build" --output-on-failure
# Separate processes, one output file each, so running them side by side cannot change a result.
pids=()
for part in known summary fixed breakeven; do
  "$build/experiments" results "$part" & pids+=($!)
done
for pid in "${pids[@]}"; do wait "$pid"; done
"${PYTHON:-python3}" scripts/report.py
