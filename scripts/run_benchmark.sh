#!/usr/bin/env bash
# Reproduces the C++/PySR comparison: 3 problems x 2 variants x 3 seeds x 2 systems = 36 runs
# with a 90 s budget each (about 65 minutes in total). Every run is pinned to one logical CPU.
# Requirements: CMake, a C++23 compiler, taskset, and the PySR environment in .venv (see README).
#   BUDGET=90 CPU=2 OUT=results/benchmark scripts/run_benchmark.sh
set -euo pipefail
cd "$(dirname "$0")/.."

BUILD=${BUILD:-build-release}
OUT=${OUT:-results/benchmark}
BUDGET=${BUDGET:-90}
SEEDS=${SEEDS:-0,1,2}
CPU=${CPU:-2}
TEX=${TEX:-report/generated}
PIN=(taskset -c "$CPU")

cmake -S . -B "$BUILD" -DCMAKE_BUILD_TYPE=Release >/dev/null
cmake --build "$BUILD" -j >/dev/null
rm -rf "$OUT/cpp" "$OUT/pysr"
mkdir -p "$OUT" "$TEX"

# Frozen inputs: the generated data and the run list read by both systems.
"$BUILD"/sr_generate "$OUT/data"
"$BUILD"/sr_benchmark plan "$OUT/data" "$OUT/plan.csv" --budget "$BUDGET" --seeds "$SEEDS"

{
    echo "date: $(date -u +%Y-%m-%dT%H:%M:%SZ)"
    echo "commit: $(git rev-parse HEAD)$(git diff --quiet HEAD -- . ':!results' ':!report/generated' || echo ' (uncommitted changes)')"
    echo "kernel: $(uname -sr)"
    echo "cpu: $(lscpu | sed -n 's/^Model name: *//p'), pinned to logical CPU $CPU"
    echo "compiler: $(sed -n 's/^CMAKE_CXX_COMPILER:[A-Z]*=//p' "$BUILD/CMakeCache.txt") $("$(sed -n 's/^CMAKE_CXX_COMPILER:[A-Z]*=//p' "$BUILD/CMakeCache.txt")" --version | head -1)"
    echo "build type: $(sed -n 's/^CMAKE_BUILD_TYPE:STRING=//p' "$BUILD/CMakeCache.txt")"
    echo "python: $(.venv/bin/python --version 2>&1)"
    echo "budget per run: $BUDGET s; seeds: $SEEDS"
    echo "data sha256:"
    (cd "$OUT/data" && sha256sum ./*.csv)
} > "$OUT/environment.txt"

echo "== C++ evaluation microbenchmark"
"${PIN[@]}" "$BUILD"/sr_benchmark eval "$OUT/data" "$OUT/microbenchmark_cpp.csv"
echo "== C++ runs"
"${PIN[@]}" "$BUILD"/sr_benchmark search "$OUT/plan.csv" "$OUT/data" "$OUT/cpp" | tee "$OUT/cpp.log"
echo "== PySR runs"
"${PIN[@]}" .venv/bin/python baseline/run_pysr.py --plan "$OUT/plan.csv" --data "$OUT/data" --output "$OUT/pysr" \
    --microbenchmark "$OUT/microbenchmark_pysr.csv" | tee "$OUT/pysr.log"
# PySR checkpoints are pickled models; the CSV hall of fame of each run is kept instead.
find "$OUT/pysr" \( -name '*.pkl' -o -name '*.bak' \) -delete
rm -rf "$OUT/pysr/_warmup"

echo "== Comparison"
"$BUILD"/sr_benchmark compare "$OUT/plan.csv" "$OUT/data" "$OUT" "$TEX"
