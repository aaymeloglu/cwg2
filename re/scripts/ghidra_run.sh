#!/bin/bash
# Run a PyGhidra script against the CWG2 Ghidra project (imports and
# auto-analyzes gamefiles/WIN95/Cwg2.exe on first run, reuses after).
# Usage: re/scripts/ghidra_run.sh <script.py> [script args...]
set -euo pipefail
REPO="$(cd "$(dirname "$0")/../.." && pwd)"
GHIDRA_INSTALL_DIR="$(brew --prefix ghidra)/libexec"
[[ -d "$GHIDRA_INSTALL_DIR" ]] || { echo "Ghidra not found at $GHIDRA_INSTALL_DIR (brew install ghidra)" >&2; exit 1; }
JAVA_HOME_OVERRIDE="$(/usr/libexec/java_home)"
export GHIDRA_INSTALL_DIR JAVA_HOME_OVERRIDE
[[ $# -ge 1 ]] || { echo "Usage: ghidra_run.sh <script.py> [args...]" >&2; exit 2; }
SCRIPT="$1"; shift
# Project flags MUST precede the positional binary/script args: pyghidra's
# argparse treats everything after the script path as script_args (REMAINDER),
# so trailing options get swallowed and the project lands at the default
# gamefiles/WIN95/Cwg2.exe_ghidra instead of re/CWG2.rep.
exec "$REPO/re/.venv/bin/python" -m pyghidra \
  --project-name CWG2 --project-path "$REPO/re" \
  "$REPO/gamefiles/WIN95/Cwg2.exe" \
  "$SCRIPT" "$@"
