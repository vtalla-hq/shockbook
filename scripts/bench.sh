#!/usr/bin/env bash
# Benchmarks this checkout and saves the output. Timings depend on the machine. BUILD overrides the build folder.
set -euo pipefail
cd "$(dirname "$0")/.."
build=${BUILD:-build-bench}
out=${1:-results/bench_optimized.txt}
cmake -S . -B "$build" -DCMAKE_BUILD_TYPE=Release -DBENCH=ON
cmake --build "$build" -j 4 --target bench_book
{ grep -m1 "model name" /proc/cpuinfo; "$build/bench_book" --benchmark_report_aggregates_only=true; } 2>&1 | tee "$out"
