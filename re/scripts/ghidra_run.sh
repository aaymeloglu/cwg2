#!/bin/bash
# Run a PyGhidra script against the CWG2 Ghidra project (imports and
# auto-analyzes gamefiles/WIN95/Cwg2.exe on first run, reuses after).
# Usage: re/scripts/ghidra_run.sh <script.py> [script args...]
set -euo pipefail
REPO="$(cd "$(dirname "$0")/../.." && pwd)"
export GHIDRA_INSTALL_DIR="$(brew --prefix ghidra)/libexec"
export JAVA_HOME_OVERRIDE="$(/usr/libexec/java_home)"
SCRIPT="$1"; shift
exec "$REPO/re/.venv/bin/python" -m pyghidra \
  "$REPO/gamefiles/WIN95/Cwg2.exe" \
  "$SCRIPT" "$@" \
  --project-name CWG2 --project-path "$REPO/re"
