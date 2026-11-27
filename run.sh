#!/usr/bin/env bash
# Build the port (incrementally) and launch it. Usage: ./run.sh [cwg2 arguments...]
#
# Game data: --data <CWG2DATA dir> among the arguments, else $CWG2_DATA (the CWG2DATA directory, as the
# executable reads it), else iso/CWG2DATA beside this script. A fresh build/ is configured with Ninja.
#
# The MacOSX27.0 SDK's .tbd stubs list an arm64e.x1 architecture the current linker rejects, so when SDKROOT
# is unset and the 26.5 SDK is installed, build against that (CLAUDE.md "Environment").
set -euo pipefail
sdk26=/Library/Developer/CommandLineTools/SDKs/MacOSX26.5.sdk
if [[ -z "${SDKROOT:-}" && -d $sdk26 ]]; then export SDKROOT=$sdk26; fi
repo="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
build="$repo/build"

[[ -f "$build/build.ninja" ]] || cmake -S "$repo/engine" -B "$build" -G Ninja
cmake --build "$build" --target cwg2

args=("$@")
has_data=0
for a in "${args[@]+"${args[@]}"}"; do [[ $a == --data ]] && has_data=1; done
if [[ $has_data == 0 && -z "${CWG2_DATA:-}" ]]; then args=(--data "$repo/iso/CWG2DATA" "${args[@]+"${args[@]}"}"); fi
exec "$build/cwg2" "${args[@]+"${args[@]}"}"
