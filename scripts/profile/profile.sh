#!/bin/sh
# CPU profile of the C++ search on the nine laws of the extended suite (clean data, seed 0,
# 5 s each, one core) with perf; writes results/profile/LABEL.folded for the flame graph.
#
#   scripts/profile/profile.sh LABEL
#
# perf needs kernel.perf_event_paranoid <= 2 (Ubuntu default is 4); for example, until reboot:
#   sudo sysctl kernel.perf_event_paranoid=2
set -eu
LABEL=${1:?usage: profile.sh LABEL}
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
BUILD=$ROOT/build-profile
WORK=$BUILD/profile-$LABEL
DATA=${DATA:-$ROOT/results/extended/data}

# Release flags plus debug info (inlined functions are named) and a static binary (libm symbols).
cmake -S "$ROOT" -B "$BUILD" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF \
    -DCMAKE_CXX_FLAGS="-g -fno-omit-frame-pointer" -DCMAKE_EXE_LINKER_FLAGS="-static" >/dev/null
cmake --build "$BUILD" -j "$(nproc)" --target sr_benchmark sr_generate >/dev/null
[ -d "$DATA" ] || "$BUILD/sr_generate" "$DATA" 20261019 --suite extended
rm -rf "$WORK" && mkdir -p "$WORK"
"$BUILD/sr_benchmark" plan "$DATA" "$WORK/plan.csv" --suite extended --budget 5 --seeds 0 >/dev/null

for law in ideal_gas lens energy coulomb range relativistic gaussian damped resonance; do
    perf record -q -e cycles:u --user-callchains --call-graph dwarf,16384 -F 999 -o "$WORK/$law.perf" -- \
        taskset -c 3 "$BUILD/sr_benchmark" search "$WORK/plan.csv" "$DATA" "$WORK/out" --only "${law}_clean_s0" >/dev/null
    perf script -F ip,sym -i "$WORK/$law.perf" > "$WORK/$law.stacks" 2>/dev/null
done
python3 "$ROOT/scripts/profile/fold.py" "$ROOT/results/profile/$LABEL.folded" "$WORK"/*.stacks
