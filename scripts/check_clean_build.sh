#!/usr/bin/env bash
# Builds and tests the committed sources (git HEAD) in a fresh temporary directory, without
# any file from the working tree or an existing build directory.
set -euo pipefail
cd "$(dirname "$0")/.."
work=$(mktemp -d "${TMPDIR:-/tmp}/sr-clean-XXXXXX")
trap 'rm -rf "$work"' EXIT
git archive --format=tar HEAD | tar -x -C "$work"
echo "Sources of $(git rev-parse --short HEAD) extracted to $work"
cmake -S "$work" -B "$work/build" -DCMAKE_BUILD_TYPE=Release
cmake --build "$work/build" -j
ctest --test-dir "$work/build" --output-on-failure
echo "Clean build and tests passed"
