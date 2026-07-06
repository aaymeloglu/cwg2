# Reverse-engineering artifacts

Ghidra analysis of the original game binary, used as the RE foundation for the
native rebuild.

## What's here

- `scripts/ExportFunctions.py` — Ghidra post-analysis script. Dumps
  `entry_address name size_in_bytes`, one line per discovered function.
- `functions.txt` — the generated inventory: 2403 functions from
  auto-analyzing `gamefiles/WIN95/Cwg2.exe` (a 1.4MB 32-bit x86 MSVC PE).
  Most are unnamed `FUN_*`; MSVC runtime routines and imported thunks appear
  under their real names.

The Ghidra project itself is gitignored — it's a large binary artifact and is
fully regeneratable from the steps below. PyGhidra nests the project one
level under the `--project-path` you give it, so `--project-path re
--project-name CWG2` lands the live project at `re/CWG2/` (containing
`CWG2.rep/` and `CWG2.gpr`), not flat at `re/CWG2.rep`. So is the local
`.venv/` used for the reproduction below.

## Stage 3 annotation toolchain

Annotations are git-tracked under `re/annotations/` (see its README for the
schema and lane procedure) and applied to the regenerable project by script.
`re/export/` (gitignored) holds the batch decompilation export that analysis
works from. **Decompiled C never gets committed** — it is derivative of the
copyrighted exe.

- `scripts/ghidra_run.sh` — wrapper that sets the env from the procedure
  below and runs a PyGhidra script against the CWG2 project.
- `scripts/ExportDecomp.py` — decomp shards + callgraph + strings + imports
  → `re/export/`.
- `scripts/ApplyAnnotations.py` — DB → project; fails loudly on any
  unresolved address (version-drift detector).
- `scripts/LintAnnotations.py`, `scripts/CheckCoverage.py` — stdlib-only
  validation/coverage; run on CI (no exe needed).

**Pinned Ghidra version: 12.1.2 (Homebrew).** Function addresses in the
annotation DB are only guaranteed to resolve against this version's
auto-analysis; `re/functions.txt` is the pristine inventory from it. After
any Ghidra upgrade: regenerate the project, rerun ApplyAnnotations (loud
errors = drift), and reconcile before committing anything new.

Auto-analysis on the pinned version is **address-stable but not
bit-for-bit reproducible**: across 4 from-scratch trials the 2403-entry
address inventory was identical every time, but per-function analysis
detail wobbled twice — the body size of one function (`004613d0`) came
back as 577 addresses in 3 runs and 559 in 1, and the FunctionID match on
another (`004dfa10`) came back as `FID_conflict:_memcpy` in 3 runs and
unmatched `FUN_004dfa10` in 1. Judge regeneration drift by the **address
column** (`diff <(cut -d' ' -f1 old.txt) <(cut -d' ' -f1 new.txt)`) and by
ApplyAnnotations' loud failures, not by byte-identity of `functions.txt`.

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

# 4. Import, auto-analyze, and export. Project flags MUST precede the
#    positional binary/script args — pyghidra's argparse treats everything
#    after the script path as script_args (REMAINDER), so trailing options
#    get swallowed and the project lands at the default
#    gamefiles/WIN95/Cwg2.exe_ghidra instead of re/CWG2/.
python -m pyghidra \
  --project-name CWG2 --project-path "$PWD/re" \
  "$PWD/gamefiles/WIN95/Cwg2.exe" \
  "$PWD/re/scripts/ExportFunctions.py" \
  "$PWD/re/functions.txt"
```

This lands the project at `re/CWG2/` (containing `CWG2.rep/` and
`CWG2.gpr`). Expect a couple of minutes of analysis ending in `Exported 2403
functions ...`.

`re/scripts/ghidra_run.sh` wraps steps 3-4 (env plus flag ordering) and is
the maintained way to run any script against the project — use it instead
of invoking `pyghidra` directly once the venv is set up.
