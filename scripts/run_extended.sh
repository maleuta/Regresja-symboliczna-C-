#!/usr/bin/env bash
# Extended C++/PySR comparison: 9 further laws x 3 noise levels (0, 1%, 10%) x 5 seeds x 2 systems
# = 270 runs with a 60 s budget each. Three C++ and three PySR processes run at the same time, each
# pinned to its own physical core (the SMT siblings stay idle), so both systems share the same
# thermal and memory conditions. About 50 minutes on a 6-core CPU.
#   BUDGET=60 SEEDS=0,1,2,3,4 CPP_CPUS="0 1 2" PYSR_CPUS="3 4 5" scripts/run_extended.sh
set -euo pipefail
cd "$(dirname "$0")/.."

BUILD=${BUILD:-build-release}
OUT=${OUT:-results/extended}
BUDGET=${BUDGET:-60}
SEEDS=${SEEDS:-0,1,2,3,4}
CPP_CPUS=(${CPP_CPUS:-0 1 2})
PYSR_CPUS=(${PYSR_CPUS:-3 4 5})
TEX=${TEX:-report/generated/extended}

cmake -S . -B "$BUILD" -DCMAKE_BUILD_TYPE=Release >/dev/null
cmake --build "$BUILD" -j >/dev/null
rm -rf "$OUT/cpp" "$OUT/pysr" "$OUT/logs"
mkdir -p "$OUT/logs" "$TEX"

"$BUILD"/sr_generate "$OUT/data" 20261019 --suite extended
"$BUILD"/sr_benchmark plan "$OUT/data" "$OUT/plan.csv" --suite extended --budget "$BUDGET" --seeds "$SEEDS"

{
    echo "date: $(date -u +%Y-%m-%dT%H:%M:%SZ)"
    echo "commit: $(git rev-parse HEAD)$(git diff --quiet HEAD -- . ':!results' ':!report/generated' || echo ' (uncommitted changes)')"
    echo "kernel: $(uname -sr)"
    echo "cpu: $(lscpu | sed -n 's/^Model name: *//p'); C++ on logical CPUs ${CPP_CPUS[*]}, PySR on ${PYSR_CPUS[*]}, run concurrently"
    echo "power profile: $(powerprofilesctl get 2>/dev/null || echo unknown)"
    echo "compiler: $("$(sed -n 's/^CMAKE_CXX_COMPILER:[A-Z]*=//p' "$BUILD/CMakeCache.txt")" --version | head -1)"
    echo "build type: $(sed -n 's/^CMAKE_BUILD_TYPE:STRING=//p' "$BUILD/CMakeCache.txt")"
    echo "python: $(.venv/bin/python --version 2>&1)"
    echo "budget per run: $BUDGET s; seeds: $SEEDS"
    echo "data sha256:"
    (cd "$OUT/data" && sha256sum ./*.csv)
} > "$OUT/environment.txt"

pids=()
for k in "${!CPP_CPUS[@]}"; do
    taskset -c "${CPP_CPUS[$k]}" "$BUILD"/sr_benchmark search "$OUT/plan.csv" "$OUT/data" "$OUT/cpp" \
        --shard "$k/${#CPP_CPUS[@]}" > "$OUT/logs/cpp_$k.log" 2>&1 &
    pids+=($!)
done
for k in "${!PYSR_CPUS[@]}"; do
    taskset -c "${PYSR_CPUS[$k]}" .venv/bin/python baseline/run_pysr.py --plan "$OUT/plan.csv" --data "$OUT/data" \
        --output "$OUT/pysr" --shard "$k/${#PYSR_CPUS[@]}" > "$OUT/logs/pysr_$k.log" 2>&1 &
    pids+=($!)
done
status=0
for pid in "${pids[@]}"; do wait "$pid" || status=1; done

find "$OUT/pysr" \( -name '*.pkl' -o -name '*.bak' \) -delete
rm -rf "$OUT/pysr/_warmup"
"$BUILD"/sr_benchmark compare "$OUT/plan.csv" "$OUT/data" "$OUT" "$TEX"
exit "$status"
