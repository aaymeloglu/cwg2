#!/usr/bin/env bash
# Build the port (incrementally) and launch it. Usage: ./run.sh [cwg2 arguments...]
#
# The executable resolves --data, CWG2_DATA and the bundled default.
#
# The MacOSX27.0 SDK's .tbd stubs list an arm64e.x1 architecture the current linker rejects, so when SDKROOT
# is unset and the 26.5 SDK is installed, build against that (AGENTS.md "Environment").
set -euo pipefail
sdk26=/Library/Developer/CommandLineTools/SDKs/MacOSX26.5.sdk
if [[ -z "${SDKROOT:-}" && -d $sdk26 ]]; then export SDKROOT=$sdk26; fi
repo="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
build="$repo/build"

[[ -f "$build/build.ninja" ]] || cmake -S "$repo/engine" -B "$build" -G Ninja
cmake --build "$build" --target cwg2

exec "$build/cwg2" "$@"
