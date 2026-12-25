#!/bin/sh
# Loss evaluations per second of the C++ search on the nine laws of the extended suite (clean
# data, seed 0, 5 s each, one core), for several builds or settings, interleaved to even out
# thermal throttling. Appends rows label,law,round,evaluations,search_s to OUTPUT.csv.
#
#   scripts/profile/throughput.sh OUTPUT.csv ROUNDS LABEL=SR_BENCHMARK[,SETTING]...
# e.g. v3=old/sr_benchmark v4=build-release/sr_benchmark v4-scalar=build-release/sr_benchmark,vector_math=0
set -eu
OUTPUT=$1; ROUNDS=$2; shift 2
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
DATA=${DATA:-$ROOT/results/v3/extended/data}
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
first=${1#*=}; first=${first%%,*}
"$first" plan "$DATA" "$WORK/plan.csv" --suite extended --budget 5 --seeds 0 >/dev/null
[ -f "$OUTPUT" ] || echo "label,law,round,evaluations,search_s" > "$OUTPUT"
round=1
while [ $round -le "$ROUNDS" ]; do
    for law in ideal_gas lens energy coulomb range relativistic gaussian damped resonance; do
        for config in "$@"; do
            label=${config%%=*}; spec=${config#*=}; binary=${spec%%,*}
            set_args=""; [ "$spec" != "$binary" ] && set_args="--set ${spec#*,}"
            rm -rf "$WORK/out"
            # shellcheck disable=SC2086
            taskset -c 3 "$binary" search "$WORK/plan.csv" "$DATA" "$WORK/out" --only "${law}_clean_s0" $set_args >/dev/null
            awk -F, -v l="$label" -v r=$round 'NR==2 {print l "," $2 "," r "," $12 "," $9}' "$WORK/out/${law}_clean_s0/summary.csv" >> "$OUTPUT"
        done
    done
    round=$((round + 1))
done
