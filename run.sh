#!/usr/bin/env bash
# Build the port (incrementally) and launch it. Usage: ./run.sh [cwg2 arguments...]
#
# Game data: --data <CWG2DATA dir> among the arguments, else $CWG2_DATA (the CWG2DATA directory, as the
# executable reads it), else iso/CWG2DATA beside this script. A fresh build/ is configured with Ninja; on a
# Mac whose newest SDK breaks the configure, export SDKROOT first (CLAUDE.md "Environment").
set -euo pipefail
repo="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
build="$repo/build"

[[ -f "$build/build.ninja" ]] || cmake -S "$repo/engine" -B "$build" -G Ninja
cmake --build "$build" --target cwg2

args=("$@")
has_data=0
for a in "${args[@]+"${args[@]}"}"; do [[ $a == --data ]] && has_data=1; done
if [[ $has_data == 0 && -z "${CWG2_DATA:-}" ]]; then args=(--data "$repo/iso/CWG2DATA" "${args[@]+"${args[@]}"}"); fi
exec "$build/cwg2" "${args[@]+"${args[@]}"}"
