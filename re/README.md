# Reverse-engineering artifacts

Ghidra analysis of the original game binary, used as the RE foundation for the
native rebuild.

## What's here

- `scripts/ExportFunctions.py` — Ghidra post-analysis script. Dumps
  `entry_address name size_in_bytes`, one line per discovered function.
- `functions.txt` — the generated inventory: 2434 functions from
  auto-analyzing `gamefiles/WIN95/Cwg2.exe` (a 1.4MB 32-bit x86 MSVC PE).
  Most are unnamed `FUN_*`; MSVC runtime routines and imported thunks appear
  under their real names.

The Ghidra project itself (`CWG2.rep/`, `CWG2.gpr`, `CWG2/`) is gitignored —
it's a large binary artifact and is fully regeneratable from the steps below.
So is the local `.venv/` used for the reproduction below.

## Reproduce on current Homebrew Ghidra (12.x)

Homebrew's `ghidra` formula is 12.x, which **bundles PyGhidra (native CPython)
and dropped Jython**. `.py` scripts run through the PyGhidra bridge rather than
`analyzeHeadless -postScript`, so the procedure is:

```bash
# 1. Install (pulls in openjdk@21 as a dependency)
brew install ghidra

GHIDRA_LIBEXEC="$(brew --prefix ghidra)/libexec"
PYGHIDRA_DIST="$GHIDRA_LIBEXEC/Ghidra/Features/PyGhidra/pypkg/dist"

# 2. Python 3.11 venv (the bundled jpype1 wheel targets 3.11; system python3
#    may be newer and have no matching wheel). Install pyghidra + jpype1 from
#    Ghidra's own bundled wheels — no network needed.
python3.11 -m venv re/.venv
source re/.venv/bin/activate
pip install --no-index --find-links "$PYGHIDRA_DIST" pyghidra jpype1

# 3. Point Ghidra at a JDK matching this bottle's bytecode. Ghidra 12.1.2's
#    bottle contains classes compiled for Java 24 (class file v68), so the
#    declared openjdk@21 fails with UnsupportedClassVersionError. Use the
#    system JDK 24 that /usr/libexec/java_home resolves to.
export GHIDRA_INSTALL_DIR="$GHIDRA_LIBEXEC"
export JAVA_HOME_OVERRIDE="$(/usr/libexec/java_home)"   # was jdk-24 here

# 4. Import, auto-analyze, and export.
python -m pyghidra \
  "$PWD/gamefiles/WIN95/Cwg2.exe" \
  "$PWD/re/scripts/ExportFunctions.py" \
  "$PWD/re/functions.txt" \
  --project-name CWG2 --project-path "$PWD/re"
```

Expect a couple of minutes of analysis ending in `Exported 2434 functions ...`.

## Simple path (older Ghidra, ≤11.x with Jython)

On Ghidra versions that still ship Jython, the intended one-liner works
directly — no venv, no PyGhidra:

```bash
"$GHIDRA_SUPPORT/analyzeHeadless" "$PWD/re" CWG2 \
  -import "$PWD/gamefiles/WIN95/Cwg2.exe" \
  -postScript ExportFunctions.py "$PWD/re/functions.txt" \
  -scriptPath "$PWD/re/scripts"
```
