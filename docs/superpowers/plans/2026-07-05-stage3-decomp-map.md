# CWG2 Stage 3 — Decompilation Map Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Turn the auto-analyzed Ghidra project for `Cwg2.exe` into a git-tracked, reproducible annotation DB + subsystem map document, resolving the queued Stage 2 RE leads into `docs/formats/`.

**Architecture:** Annotations live as TSV fragments under `re/annotations/` (never in the gitignored Ghidra project). PyGhidra batch scripts export all decompiled C/call graph/strings/imports to gitignored `re/export/`; analysis tasks read those text files and write annotation rows with evidence; `ApplyAnnotations.py` replays the DB onto a fresh project. Spec: `docs/superpowers/specs/2026-07-05-cwg2-stage3-decomp-map-design.md`.

**Tech Stack:** Ghidra 12.1.2 (Homebrew) via PyGhidra (Python 3.11 venv at `re/.venv`, see `re/README.md`), stdlib-only Python 3 for lint/coverage (runs on CI without the exe), unittest, GitHub Actions.

**Ground rules for every task:**
- Decompiled C output is derivative of the copyrighted exe: it lives only under gitignored `re/export/`. Notes and docs may cite **addresses, identifiers, constants, and short paraphrases** — never paste decompiled function bodies into committed files.
- Every named function row must carry evidence. No evidence → leave the name empty (tag-only row).
- `re/functions.txt` stays pristine (the auto-analysis inventory); coverage is keyed by address against it.
- Commit after each task with a conventional message.

---

## Phase 0 — Infrastructure

### Task 1: Branch, gitignore, annotation scaffolding, Ghidra wrapper

**Files:**
- Modify: `.gitignore`
- Create: `re/scripts/ghidra_run.sh`
- Create: `re/annotations/README.md`
- Create: `re/annotations/subsystems.txt`
- Create: `re/annotations/functions.d/seed.tsv`
- Create: `re/annotations/globals.d/.gitkeep`
- Create: `re/annotations/comments.d/.gitkeep`

- [ ] **Step 1: Create the working branch**

```bash
cd ~/git/cwg2 && git checkout -b stage3-decomp-map
```

- [ ] **Step 2: Add `re/export/` to .gitignore**

Append to `.gitignore`:

```
re/export/
```

- [ ] **Step 3: Create the PyGhidra wrapper script**

`re/scripts/ghidra_run.sh`:

```bash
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
```

Then: `chmod +x re/scripts/ghidra_run.sh`

- [ ] **Step 4: Create the subsystem vocabulary**

`re/annotations/subsystems.txt` (Phase 1 Task 9 may amend this; lint validates against it):

```
# One subsystem tag per line. Comments start with '#'.
main
state
render
sprite
ui
input
combat
ai
loader
campaign
save
audio
video
rng
util
unknown
crt
thunk
```

- [ ] **Step 5: Create the annotation DB README**

`re/annotations/README.md`:

```markdown
# Annotation DB

Git-tracked reverse-engineering annotations for `Cwg2.exe`, applied to a
fresh Ghidra project by `re/scripts/ApplyAnnotations.py`. This DB — not the
gitignored Ghidra project — is the durable Stage 3 artifact.

## Layout

- `subsystems.txt` — the tag vocabulary. Lint rejects tags not listed here.
- `functions.d/<lane>.tsv` — function annotations, one fragment per analysis
  lane. Columns: `address  name  subsystem  confidence  evidence`.
  - `address`: 8 lowercase hex digits, as in `re/functions.txt`.
  - `name`: empty (tag-only row) or `<subsystem>_<CamelCase>`, e.g.
    `loader_ReadUdtFile`, `combat_ResolveAttack`. `crt`/`thunk` functions
    are never renamed.
  - `confidence`: `confirmed` | `probable` | `tentative`.
  - `evidence`: **required when `name` is non-empty.** The string xref,
    import call, constant, or docs/formats field-offset match justifying
    the name. Cite addresses where useful.
- `globals.d/<lane>.tsv` — labeled data. Columns:
  `address  name  type  confidence  evidence` (`type` is a C type or empty).
- `comments.d/<lane>.tsv` — Ghidra comments. Columns: `address  kind  comment`
  (`kind`: `plate` | `pre` | `eol`; `\n` in `comment` becomes a newline).
- Addresses must be unique across all fragments of a directory; names must
  be unique across `functions.d/` + `globals.d/`.

## Commands

```bash
# validate (no Ghidra needed; runs on CI)
python3 re/scripts/LintAnnotations.py re/annotations
# coverage report (which functions.txt entries have no row yet)
python3 re/scripts/CheckCoverage.py re/functions.txt re/annotations
# apply to the Ghidra project, then re-export with current names
re/scripts/ghidra_run.sh "$PWD/re/scripts/ApplyAnnotations.py" "$PWD/re/annotations"
re/scripts/ghidra_run.sh "$PWD/re/scripts/ExportDecomp.py" "$PWD/re/export"
```

## Lane procedure (for analysis tasks)

1. Ensure `re/export/` is fresh (run the apply + export commands above).
2. Find anchor functions: grep `re/export/strings.txt` / `imports.txt` for
   the lane's anchors; the third column lists referencing function addresses.
3. Walk `re/export/callgraph.txt` (`grep '^<addr>'` = callees,
   `grep ' <addr>$'` = callers) to delimit the lane's cluster.
4. Read `re/export/decomp/<addr>_*.c` for candidates; name what the evidence
   supports, tag the rest.
5. Append rows to this lane's fragments; run the lint; run apply + export
   and confirm the new names appear in `re/export/decomp/` filenames.
6. Write/refresh `re/notes/<lane>.md`: what the cluster does, key addresses,
   open questions. **Never paste decompiled C bodies into committed files.**
7. Commit.
```

- [ ] **Step 6: Seed the DB with the PE entry point**

`re/annotations/functions.d/seed.tsv` (single data row; `entry` at `004e1270` per `re/functions.txt`):

```
address	name	subsystem	confidence	evidence
004e1270	crt_WinMainCRTStartup	crt	confirmed	PE entry point per Ghidra auto-analysis ('entry', re/functions.txt); MSVC CRT startup that calls WinMain
```

Also `touch re/annotations/globals.d/.gitkeep re/annotations/comments.d/.gitkeep`.

- [ ] **Step 7: Commit**

```bash
git add .gitignore re/scripts/ghidra_run.sh re/annotations
git commit -m "feat(re): annotation DB scaffolding and PyGhidra wrapper"
```

---

### Task 2: `LintAnnotations.py` (TDD)

**Files:**
- Create: `re/scripts/LintAnnotations.py`
- Test: `re/scripts/test_lint_annotations.py`

- [ ] **Step 1: Write the failing tests**

`re/scripts/test_lint_annotations.py`:

```python
import os
import tempfile
import unittest

from LintAnnotations import lint

HEADER_F = "address\tname\tsubsystem\tconfidence\tevidence\n"
HEADER_G = "address\tname\ttype\tconfidence\tevidence\n"
HEADER_C = "address\tkind\tcomment\n"


class LintFixture(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.ann = self.dir.name
        for d in ("functions.d", "globals.d", "comments.d"):
            os.makedirs(os.path.join(self.ann, d))
        self.write("subsystems.txt", "# comment\nloader\ncombat\ncrt\n")

    def tearDown(self):
        self.dir.cleanup()

    def write(self, rel, content):
        with open(os.path.join(self.ann, rel), "w") as f:
            f.write(content)


class TestLint(LintFixture):
    def test_clean_db_passes(self):
        self.write("functions.d/a.tsv", HEADER_F +
                   "00401000\tloader_ReadUdt\tloader\tconfirmed\txrefs .UDT string\n" +
                   "00401260\t\tcombat\ttentative\t\n")
        self.write("globals.d/a.tsv", HEADER_G +
                   "004f0000\tg_GameState\tint\tprobable\twritten by main loop\n")
        self.write("comments.d/a.tsv", HEADER_C +
                   "00401000\tplate\tReads a .UDT file.\n")
        self.assertEqual(lint(self.ann), [])

    def test_bad_address_rejected(self):
        self.write("functions.d/a.tsv", HEADER_F +
                   "0x401000\tloader_X\tloader\tconfirmed\tevidence\n")
        self.assertTrue(any("address" in p for p in lint(self.ann)))

    def test_unknown_subsystem_rejected(self):
        self.write("functions.d/a.tsv", HEADER_F +
                   "00401000\t\trender\ttentative\t\n")
        self.assertTrue(any("subsystem" in p for p in lint(self.ann)))

    def test_named_function_requires_evidence(self):
        self.write("functions.d/a.tsv", HEADER_F +
                   "00401000\tloader_X\tloader\tconfirmed\t \n")
        self.assertTrue(any("evidence" in p for p in lint(self.ann)))

    def test_bad_confidence_rejected(self):
        self.write("functions.d/a.tsv", HEADER_F +
                   "00401000\t\tloader\tmaybe\t\n")
        self.assertTrue(any("confidence" in p for p in lint(self.ann)))

    def test_duplicate_address_across_fragments_rejected(self):
        self.write("functions.d/a.tsv", HEADER_F + "00401000\t\tloader\ttentative\t\n")
        self.write("functions.d/b.tsv", HEADER_F + "00401000\t\tcombat\ttentative\t\n")
        self.assertTrue(any("duplicate address" in p for p in lint(self.ann)))

    def test_duplicate_name_across_functions_and_globals_rejected(self):
        self.write("functions.d/a.tsv", HEADER_F +
                   "00401000\tloader_X\tloader\tconfirmed\tev\n")
        self.write("globals.d/a.tsv", HEADER_G +
                   "004f0000\tloader_X\t\tconfirmed\tev\n")
        self.assertTrue(any("duplicate name" in p for p in lint(self.ann)))

    def test_bad_name_shape_rejected(self):
        self.write("functions.d/a.tsv", HEADER_F +
                   "00401000\tloader X\tloader\tconfirmed\tev\n")
        self.assertTrue(any("name" in p for p in lint(self.ann)))

    def test_bad_comment_kind_rejected(self):
        self.write("comments.d/a.tsv", HEADER_C + "00401000\tbanner\thi\n")
        self.assertTrue(any("kind" in p for p in lint(self.ann)))

    def test_wrong_header_rejected(self):
        self.write("functions.d/a.tsv", "addr\tname\n00401000\tx\n")
        self.assertTrue(any("header" in p for p in lint(self.ann)))


if __name__ == "__main__":
    unittest.main()
```

- [ ] **Step 2: Run tests to verify they fail**

Run: `cd ~/git/cwg2 && python3 -m unittest discover -s re/scripts -v`
Expected: FAIL — `ModuleNotFoundError: No module named 'LintAnnotations'`

- [ ] **Step 3: Implement `re/scripts/LintAnnotations.py`**

```python
#!/usr/bin/env python3
"""Validate the annotation DB (re/annotations/) without Ghidra or the exe.

Checks TSV headers/shape, address format, cross-fragment address and name
uniqueness, subsystem tags against subsystems.txt, confidence vocabulary,
evidence-required-for-named-rows, and comment kinds.

Usage: python3 re/scripts/LintAnnotations.py <annotations_dir>
Exit: 0 clean; 1 with one problem per line on stderr.
"""
import csv
import glob
import os
import re
import sys

ADDR_RE = re.compile(r"^[0-9a-f]{8}$")
NAME_RE = re.compile(r"^[A-Za-z_][A-Za-z0-9_]*$")
CONFIDENCE = {"confirmed", "probable", "tentative"}
KINDS = {"plate", "pre", "eol"}

FUNC_HEADER = ["address", "name", "subsystem", "confidence", "evidence"]
GLOBAL_HEADER = ["address", "name", "type", "confidence", "evidence"]
COMMENT_HEADER = ["address", "kind", "comment"]


def read_tsv(path, expected_header, problems):
    rows = []
    with open(path, newline="") as f:
        reader = csv.reader(f, delimiter="\t")
        header = next(reader, None)
        if header != expected_header:
            problems.append("%s: header %r, want %r" % (path, header, expected_header))
            return rows
        for lineno, row in enumerate(reader, start=2):
            if len(row) != len(expected_header):
                problems.append("%s:%d: %d columns, want %d"
                                % (path, lineno, len(row), len(expected_header)))
                continue
            rows.append((path, lineno, dict(zip(expected_header, row))))
    return rows


def fragments(ann_dir, subdir, expected_header, problems):
    rows = []
    for path in sorted(glob.glob(os.path.join(ann_dir, subdir, "*.tsv"))):
        rows.extend(read_tsv(path, expected_header, problems))
    return rows


def lint(ann_dir):
    problems = []
    subs_path = os.path.join(ann_dir, "subsystems.txt")
    try:
        with open(subs_path) as f:
            subsystems = {ln.strip() for ln in f
                          if ln.strip() and not ln.startswith("#")}
    except OSError as e:
        return ["%s: %s" % (subs_path, e)]

    func_rows = fragments(ann_dir, "functions.d", FUNC_HEADER, problems)
    glob_rows = fragments(ann_dir, "globals.d", GLOBAL_HEADER, problems)
    comment_rows = fragments(ann_dir, "comments.d", COMMENT_HEADER, problems)

    def check_common(rows, seen_addrs):
        for path, lineno, row in rows:
            where = "%s:%d" % (path, lineno)
            if not ADDR_RE.match(row["address"]):
                problems.append("%s: bad address %r" % (where, row["address"]))
            elif row["address"] in seen_addrs:
                problems.append("%s: duplicate address %s" % (where, row["address"]))
            else:
                seen_addrs.add(row["address"])
            if row["name"] and not NAME_RE.match(row["name"]):
                problems.append("%s: bad name %r" % (where, row["name"]))
            if row["name"] and not row["evidence"].strip():
                problems.append("%s: named row %s lacks evidence"
                                % (where, row["name"]))
            if row["confidence"] not in CONFIDENCE:
                problems.append("%s: bad confidence %r" % (where, row["confidence"]))

    check_common(func_rows, set())
    check_common(glob_rows, set())

    for path, lineno, row in func_rows:
        if row["subsystem"] not in subsystems:
            problems.append("%s:%d: unknown subsystem %r"
                            % (path, lineno, row["subsystem"]))

    seen_names = {}
    for path, lineno, row in func_rows + glob_rows:
        if not row["name"]:
            continue
        if row["name"] in seen_names:
            problems.append("%s:%d: duplicate name %s (also %s)"
                            % (path, lineno, row["name"], seen_names[row["name"]]))
        else:
            seen_names[row["name"]] = "%s:%d" % (path, lineno)

    for path, lineno, row in comment_rows:
        where = "%s:%d" % (path, lineno)
        if not ADDR_RE.match(row["address"]):
            problems.append("%s: bad address %r" % (where, row["address"]))
        if row["kind"] not in KINDS:
            problems.append("%s: bad kind %r" % (where, row["kind"]))

    return problems


def main():
    if len(sys.argv) != 2:
        sys.exit("usage: LintAnnotations.py <annotations_dir>")
    problems = lint(sys.argv[1])
    for p in problems:
        print(p, file=sys.stderr)
    if problems:
        sys.exit(1)
    print("LintAnnotations: OK")


if __name__ == "__main__":
    main()
```

- [ ] **Step 4: Run tests to verify they pass**

Run: `python3 -m unittest discover -s re/scripts -v`
Expected: all tests PASS

- [ ] **Step 5: Lint the real DB**

Run: `python3 re/scripts/LintAnnotations.py re/annotations`
Expected: `LintAnnotations: OK`

- [ ] **Step 6: Commit**

```bash
git add re/scripts/LintAnnotations.py re/scripts/test_lint_annotations.py
git commit -m "feat(re): annotation DB lint (CI-safe, stdlib only)"
```

---

### Task 3: `CheckCoverage.py` (TDD)

**Files:**
- Create: `re/scripts/CheckCoverage.py`
- Test: `re/scripts/test_check_coverage.py`

- [ ] **Step 1: Write the failing tests**

`re/scripts/test_check_coverage.py`:

```python
import os
import subprocess
import sys
import tempfile
import unittest

from CheckCoverage import coverage

HEADER_F = "address\tname\tsubsystem\tconfidence\tevidence\n"

SCRIPT = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                      "CheckCoverage.py")


class TestCoverage(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.root = self.dir.name
        os.makedirs(os.path.join(self.root, "ann", "functions.d"))
        with open(os.path.join(self.root, "functions.txt"), "w") as f:
            f.write("00401000 FUN_00401000 597\n"
                    "00401260 FUN_00401260 108\n"
                    "004e1270 entry 351\n")

    def tearDown(self):
        self.dir.cleanup()

    def ann(self, content):
        with open(os.path.join(self.root, "ann", "functions.d", "a.tsv"), "w") as f:
            f.write(content)

    def run_cli(self, *extra):
        return subprocess.run(
            [sys.executable, SCRIPT,
             os.path.join(self.root, "functions.txt"),
             os.path.join(self.root, "ann")] + list(extra),
            capture_output=True, text=True)

    def test_reports_missing_addresses(self):
        self.ann(HEADER_F + "00401000\t\tutil\ttentative\t\n")
        covered, missing = coverage(
            os.path.join(self.root, "functions.txt"),
            os.path.join(self.root, "ann"))
        self.assertEqual(covered, {"00401000"})
        self.assertEqual(missing, ["00401260", "004e1270"])

    def test_full_coverage_reports_nothing_missing(self):
        self.ann(HEADER_F +
                 "00401000\t\tutil\ttentative\t\n"
                 "00401260\t\tutil\ttentative\t\n"
                 "004e1270\t\tcrt\tconfirmed\t\n")
        _, missing = coverage(
            os.path.join(self.root, "functions.txt"),
            os.path.join(self.root, "ann"))
        self.assertEqual(missing, [])

    def test_stray_annotation_address_does_not_inflate_summary(self):
        # An annotation row whose address is not in the inventory (lint/
        # apply's concern) must not push the summary past the inventory:
        # full coverage plus one stray row still reads 3/3, not 4/4.
        self.ann(HEADER_F +
                 "00401000\t\tutil\ttentative\t\n"
                 "00401260\t\tutil\ttentative\t\n"
                 "004e1270\t\tcrt\tconfirmed\t\n"
                 "deadbeef\t\tutil\ttentative\t\n")
        result = self.run_cli()
        self.assertEqual(
            result.stdout.splitlines()[0],
            "CheckCoverage: 3/3 functions annotated, 0 missing")

    def test_duplicate_inventory_address_counted_once(self):
        with open(os.path.join(self.root, "functions.txt"), "a") as f:
            f.write("00401000 FUN_00401000_dup 597\n")
        _, missing = coverage(
            os.path.join(self.root, "functions.txt"),
            os.path.join(self.root, "ann"))
        self.assertEqual(missing, ["00401000", "00401260", "004e1270"])
        result = self.run_cli()
        self.assertEqual(
            result.stdout.splitlines()[0],
            "CheckCoverage: 0/3 functions annotated, 3 missing")

    def test_strict_exits_1_when_anything_missing(self):
        self.ann(HEADER_F + "00401000\t\tutil\ttentative\t\n")
        self.assertEqual(self.run_cli("--strict").returncode, 1)

    def test_strict_exits_0_when_fully_covered(self):
        self.ann(HEADER_F +
                 "00401000\t\tutil\ttentative\t\n"
                 "00401260\t\tutil\ttentative\t\n"
                 "004e1270\t\tcrt\tconfirmed\t\n")
        self.assertEqual(self.run_cli("--strict").returncode, 0)

    def test_non_strict_exits_0_despite_missing(self):
        self.ann(HEADER_F + "00401000\t\tutil\ttentative\t\n")
        self.assertEqual(self.run_cli().returncode, 0)


if __name__ == "__main__":
    unittest.main()
```

- [ ] **Step 2: Run tests to verify they fail**

Run: `python3 -m unittest discover -s re/scripts -v`
Expected: FAIL — `ModuleNotFoundError: No module named 'CheckCoverage'`

- [ ] **Step 3: Implement `re/scripts/CheckCoverage.py`**

```python
#!/usr/bin/env python3
"""Report annotation coverage: which functions in the auto-analysis
inventory (re/functions.txt) have no row in the annotation DB yet.

The summary counts against the inventory: annotated = inventory minus
missing. An annotation row whose address is not in the inventory is
lint/apply's concern and never inflates the numbers here.

Usage: python3 re/scripts/CheckCoverage.py <functions.txt> <annotations_dir> [--strict]
Exit: 0 normally; with --strict, 1 if anything is uncovered (Phase 4 gate).
"""
import csv
import glob
import os
import sys


def read_inventory(functions_txt):
    """Inventory addresses in file order, first occurrence wins."""
    inventory = []
    seen = set()
    with open(functions_txt, encoding="utf-8") as f:
        for line in f:
            parts = line.split()
            if parts and parts[0] not in seen:
                seen.add(parts[0])
                inventory.append(parts[0])
    return inventory


def read_covered(ann_dir):
    """Addresses that have an annotation row (may include non-inventory)."""
    covered = set()
    for path in sorted(glob.glob(os.path.join(ann_dir, "functions.d", "*.tsv"))):
        with open(path, newline="", encoding="utf-8") as f:
            # QUOTE_NONE: fields are tab-separated raw text, not CSV-quoted;
            # mirrors LintAnnotations.py's read_tsv so a literal '"' in an
            # evidence field can't merge rows together here either.
            reader = csv.DictReader(f, delimiter="\t", quoting=csv.QUOTE_NONE)
            for row in reader:
                covered.add(row["address"])
    return covered


def coverage(functions_txt, ann_dir):
    inventory = read_inventory(functions_txt)
    covered = read_covered(ann_dir)
    missing = [a for a in inventory if a not in covered]
    return covered, missing


def main():
    args = [a for a in sys.argv[1:] if a != "--strict"]
    strict = "--strict" in sys.argv
    if len(args) != 2:
        sys.exit("usage: CheckCoverage.py <functions.txt> <annotations_dir> [--strict]")
    inventory = read_inventory(args[0])
    covered = read_covered(args[1])
    missing = [a for a in inventory if a not in covered]
    total = len(inventory)
    print("CheckCoverage: %d/%d functions annotated, %d missing"
          % (total - len(missing), total, len(missing)))
    for a in missing:
        print("missing %s" % a)
    if strict and missing:
        sys.exit(1)


if __name__ == "__main__":
    main()
```

- [ ] **Step 4: Run tests to verify they pass**

Run: `python3 -m unittest discover -s re/scripts -v`
Expected: all tests PASS

- [ ] **Step 5: Run against the real DB**

Run: `python3 re/scripts/CheckCoverage.py re/functions.txt re/annotations | head -3`
Expected: `CheckCoverage: 1/2434 functions annotated, 2433 missing` (was 2434 pre-rebaseline; post-Task-7 this reads `1/2403 functions annotated, 2402 missing`) then `missing ...` lines.

- [ ] **Step 6: Commit**

```bash
git add re/scripts/CheckCoverage.py re/scripts/test_check_coverage.py
git commit -m "feat(re): annotation coverage report against the function inventory"
```

---

### Task 4: CI job for the annotation DB

**Files:**
- Modify: `.github/workflows/ci.yml`

- [ ] **Step 1: Add an `annotations` job**

Append to `.github/workflows/ci.yml` (same indentation level as `build-test`):

```yaml
  annotations:
    runs-on: ubuntu-latest
    timeout-minutes: 5
    steps:
      - uses: actions/checkout@v4
      - name: Annotation script unit tests
        run: python3 -m unittest discover -s re/scripts -v
      - name: Annotation DB lint
        run: python3 re/scripts/LintAnnotations.py re/annotations
      - name: Annotation coverage report (informational)
        run: python3 re/scripts/CheckCoverage.py re/functions.txt re/annotations > coverage.txt; head -5 coverage.txt
```

- [ ] **Step 2: Verify the commands locally (CI parity)**

Run all three commands from the yaml locally.
Expected: tests pass, `LintAnnotations: OK`, coverage summary line.

- [ ] **Step 3: Commit**

```bash
git add .github/workflows/ci.yml
git commit -m "ci: lint annotation DB and run re/ script tests"
```

---

### Task 5: `ExportDecomp.py` — batch export decomp/callgraph/strings/imports

**Files:**
- Create: `re/scripts/ExportDecomp.py`

- [ ] **Step 1: Regenerate the Ghidra project if absent**

[Superseded by re/README.md after Task 7: project lives at re/CWG2/, inventory
is 2403 functions, and regeneration is address-stable but not byte-identical —
judge drift by the address column.]

`re/CWG2/` is gitignored and may not exist. Check and (re)create per `re/README.md`:

```bash
ls re/CWG2 2>/dev/null || re/scripts/ghidra_run.sh "$PWD/re/scripts/ExportFunctions.py" "$PWD/re/functions.check.txt"
```

Expected (fresh run): a couple of minutes of auto-analysis ending in `Exported 2434 functions ...` (was 2434 pre-rebaseline; post-Task-7 this reads `Exported 2403 functions ...`).
Then confirm the inventory is unchanged and drop the check file:

```bash
diff re/functions.txt re/functions.check.txt && rm re/functions.check.txt
```

Expected: no diff. If there IS a diff, STOP — Ghidra version drift; reconcile `re/functions.txt` + pin note before continuing (see Task 7). Post-Task-7: compare the address column only (`diff <(cut -d' ' -f1 re/functions.txt) <(cut -d' ' -f1 re/functions.check.txt)`), since per-function analysis detail (body size, FunctionID matches) is known to wobble across runs without indicating drift.

- [ ] **Step 2: Write `re/scripts/ExportDecomp.py`**

```python
# Ghidra post-analysis script: batch-export decompilation artifacts for
# offline analysis into <out_dir> (gitignored re/export/):
#   decomp/<addr>_<name>.c  decompiled C, one file per non-thunk function
#   callgraph.txt           "<caller_addr> <callee_addr>", one edge per line
#   strings.txt             "<addr>\t<escaped string>\t<space-sep ref fn addrs>"
#   imports.txt             "<library>\t<symbol>\t<space-sep ref fn addrs>"
#   failures.txt            "<addr> <name> <reason>" for undecompilable fns
# Usage: re/scripts/ghidra_run.sh re/scripts/ExportDecomp.py <out_dir>
# @category CWG2
import os
import shutil

from ghidra.app.decompiler import DecompInterface
from ghidra.util.task import ConsoleTaskMonitor

args = getScriptArgs()
out_dir = args[0]
decomp_dir = os.path.join(out_dir, "decomp")
if os.path.isdir(decomp_dir):
    shutil.rmtree(decomp_dir)
os.makedirs(decomp_dir)

monitor = ConsoleTaskMonitor()
fm = currentProgram.getFunctionManager()
refman = currentProgram.getReferenceManager()
listing = currentProgram.getListing()


def fn_addr(fn):
    return fn.getEntryPoint().toString()


def ref_fn_addrs(addr):
    found = set()
    for ref in refman.getReferencesTo(addr):
        f = fm.getFunctionContaining(ref.getFromAddress())
        if f is not None:
            found.add(fn_addr(f))
    return sorted(found)


ifc = DecompInterface()
ifc.openProgram(currentProgram)

count, failures = 0, []
for fn in fm.getFunctions(True):
    if fn.isThunk():
        continue
    res = ifc.decompileFunction(fn, 60, monitor)
    if res.decompileCompleted():
        path = os.path.join(decomp_dir, "%s_%s.c" % (fn_addr(fn), fn.getName()))
        with open(path, "w") as f:
            f.write(res.getDecompiledFunction().getC())
        count += 1
    else:
        msg = (res.getErrorMessage() or "unknown").replace("\n", " ").strip()
        failures.append("%s %s %s" % (fn_addr(fn), fn.getName(), msg))
ifc.dispose()

with open(os.path.join(out_dir, "failures.txt"), "w") as f:
    for line in failures:
        f.write(line + "\n")

with open(os.path.join(out_dir, "callgraph.txt"), "w") as f:
    for fn in fm.getFunctions(True):
        for callee in sorted(fn.getCalledFunctions(monitor), key=fn_addr):
            f.write("%s %s\n" % (fn_addr(fn), fn_addr(callee)))

with open(os.path.join(out_dir, "strings.txt"), "w") as f:
    for d in listing.getDefinedData(True):
        if d.hasStringValue():
            s = (str(d.getValue()).replace("\\", "\\\\").replace("\t", "\\t")
                 .replace("\n", "\\n").replace("\r", "\\r"))
            f.write("%s\t%s\t%s\n"
                    % (d.getAddress(), s, " ".join(ref_fn_addrs(d.getAddress()))))

with open(os.path.join(out_dir, "imports.txt"), "w") as f:
    for sym in currentProgram.getSymbolTable().getExternalSymbols():
        callers = set()
        for ref in sym.getReferences():
            fn = fm.getFunctionContaining(ref.getFromAddress())
            if fn is not None:
                callers.add(fn_addr(fn))
            # imports are usually reached via a thunk; fold in the thunk's callers
            thunk = fm.getFunctionAt(ref.getFromAddress())
            if thunk is not None:
                for caller in thunk.getCallingFunctions(monitor):
                    callers.add(fn_addr(caller))
        f.write("%s\t%s\t%s\n" % (sym.getParentNamespace().getName(),
                                  sym.getName(), " ".join(sorted(callers))))

print("ExportDecomp: %d functions decompiled, %d failures -> %s"
      % (count, len(failures), out_dir))
```

- [ ] **Step 3: Run the export**

```bash
mkdir -p re/export
re/scripts/ghidra_run.sh "$PWD/re/scripts/ExportDecomp.py" "$PWD/re/export"
```

Expected: several minutes; final line `ExportDecomp: ~2400 functions decompiled, <small n> failures -> .../re/export`. If the script hits a PyGhidra API mismatch (Ghidra 12.x API details), fix the call in place — the intent of each block is stated in its output file's format.

- [ ] **Step 4: Sanity-check the artifacts**

```bash
ls re/export/decomp | wc -l            # ≈2400 files
grep -c . re/export/callgraph.txt      # thousands of edges
grep -i "TURNTIME" re/export/strings.txt   # known data filename appears, with ref fns
grep -i "WinGCreateDC" re/export/imports.txt  # WinG import appears, with callers
```

Expected: all four non-empty; note the numbers for the commit message.

- [ ] **Step 5: Verify nothing under `re/export/` is tracked**

Run: `git status --porcelain | grep export`
Expected: no output.

- [ ] **Step 6: Commit**

```bash
git add re/scripts/ExportDecomp.py
git commit -m "feat(re): batch decompilation export (decomp shards, callgraph, strings, imports)"
```

---

### Task 6: `ApplyAnnotations.py` + round-trip verification

**Files:**
- Create: `re/scripts/ApplyAnnotations.py`

- [ ] **Step 1: Write `re/scripts/ApplyAnnotations.py`**

```python
# Apply the git-tracked annotation DB (re/annotations/) onto the analyzed
# CWG2 program: function names + subsystem tags (Ghidra function tags),
# global labels, comments, and types from types.h. Fails loudly (raises,
# non-zero exit) if any address does not resolve — the Ghidra-version-drift
# detector. Re-run ExportDecomp.py afterwards so re/export/ shows the names.
# Usage: re/scripts/ghidra_run.sh re/scripts/ApplyAnnotations.py <annotations_dir>
# @category CWG2
import csv
import glob
import os

from ghidra.program.model.symbol import SourceType

args = getScriptArgs()
ann_dir = args[0]
errors = []


def rows(subdir):
    out = []
    for path in sorted(glob.glob(os.path.join(ann_dir, subdir, "*.tsv"))):
        with open(path, newline="") as f:
            for row in csv.DictReader(f, delimiter="\t"):
                out.append((os.path.basename(path), row))
    return out


fm = currentProgram.getFunctionManager()
applied = {"names": 0, "tags": 0, "labels": 0, "comments": 0}

for frag, row in rows("functions.d"):
    fn = fm.getFunctionAt(toAddr(row["address"]))
    if fn is None:
        errors.append("%s: no function at %s (%s)"
                      % (frag, row["address"], row["name"] or "tag-only"))
        continue
    if row["name"]:
        fn.setName(row["name"], SourceType.USER_DEFINED)
        applied["names"] += 1
    if row["subsystem"]:
        fn.addTag(row["subsystem"])
        applied["tags"] += 1

for frag, row in rows("globals.d"):
    addr = toAddr(row["address"])
    if addr is None or not currentProgram.getMemory().contains(addr):
        errors.append("%s: bad address %s (%s)" % (frag, row["address"], row["name"]))
        continue
    createLabel(addr, row["name"], True, SourceType.USER_DEFINED)
    applied["labels"] += 1

comment_setters = {"plate": setPlateComment, "pre": setPreComment,
                   "eol": setEOLComment}
for frag, row in rows("comments.d"):
    setter = comment_setters.get(row["kind"])
    addr = toAddr(row["address"])
    if setter is None or addr is None:
        errors.append("%s: bad comment row %s/%s" % (frag, row["address"], row["kind"]))
        continue
    setter(addr, row["comment"].replace("\\n", "\n"))
    applied["comments"] += 1

types_path = os.path.join(ann_dir, "types.h")
if os.path.exists(types_path):
    from ghidra.app.util.cparser.C import CParser
    parser = CParser(currentProgram.getDataTypeManager())
    with open(types_path) as f:
        parser.parse(f.read())

if errors:
    for e in errors:
        print("ERROR: " + e)
    raise Exception("ApplyAnnotations: %d errors" % len(errors))
print("ApplyAnnotations: OK (%(names)d names, %(tags)d tags, "
      "%(labels)d labels, %(comments)d comments)" % applied)
```

- [ ] **Step 2: Run the apply**

```bash
re/scripts/ghidra_run.sh "$PWD/re/scripts/ApplyAnnotations.py" "$PWD/re/annotations"
```

Expected: `ApplyAnnotations: OK (1 names, 1 tags, 0 labels, 0 comments)`

- [ ] **Step 3: Round-trip — re-export and confirm the seed name persisted**

```bash
re/scripts/ghidra_run.sh "$PWD/re/scripts/ExportDecomp.py" "$PWD/re/export"
ls re/export/decomp/004e1270_*
```

Expected: `re/export/decomp/004e1270_crt_WinMainCRTStartup.c`. (This exercises apply → project save → fresh session → export.) If the rename did NOT survive the second session, the PyGhidra CLI didn't save the program: add `currentProgram.getDomainFile().save(ConsoleTaskMonitor())` (import `ConsoleTaskMonitor` from `ghidra.util.task`) as the last line of `ApplyAnnotations.py` and repeat Steps 2–3.

- [ ] **Step 4: Verify drift detection fails loudly**

```bash
printf 'address\tname\tsubsystem\tconfidence\tevidence\n99999999\tbogus_X\tutil\ttentative\ttest\n' > re/annotations/functions.d/zz_tmp.tsv
re/scripts/ghidra_run.sh "$PWD/re/scripts/ApplyAnnotations.py" "$PWD/re/annotations"; echo "exit=$?"
rm re/annotations/functions.d/zz_tmp.tsv
```

Expected: `ERROR: zz_tmp.tsv: no function at 99999999 ...` and `exit=` non-zero.

- [ ] **Step 5: Commit**

```bash
git add re/scripts/ApplyAnnotations.py
git commit -m "feat(re): apply annotation DB to Ghidra project with loud drift failure"
```

---

### Task 7: Pin Ghidra version and document the toolchain in `re/README.md`

**Files:**
- Modify: `re/README.md`

- [ ] **Step 1: Record the exact installed version**

Run: `brew list --versions ghidra`
Expected: `ghidra 12.1.2` (use whatever it prints).

- [ ] **Step 2: Update `re/README.md`**

Add after the "What's here" section:

```markdown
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
```

Update the two mentions of function counts/steps if they changed in Task 5 Step 1's diff check (expected: unchanged).

- [ ] **Step 3: Commit**

```bash
git add re/README.md
git commit -m "docs(re): document annotation toolchain, pin Ghidra 12.1.2"
```

---

## Phase 1 — Skeleton

### Task 8: Entry chain, main loop, window procedures

This is an analysis task. Follow the **lane procedure** in `re/annotations/README.md`; lane name: `skeleton`.

**Files:**
- Create: `re/annotations/functions.d/skeleton.tsv`
- Create: `re/annotations/comments.d/skeleton.tsv`
- Create: `re/notes/skeleton.md`

- [ ] **Step 1: Locate WinMain**

`crt_WinMainCRTStartup` (004e1270) calls WinMain with 4 args. Find it:

```bash
grep '^004e1270' re/export/callgraph.txt
```

Read `re/export/decomp/004e1270_*.c`; the callee taking `(HINSTANCE, HINSTANCE, LPSTR, int)`-shaped args near the end is WinMain. Confirm in its decomp: registers a window class / creates a window / enters a message loop, directly or via callees.

- [ ] **Step 2: Locate the message pump and window procedures**

```bash
grep -iE "GetMessageA|PeekMessageA|DispatchMessageA|RegisterClassA?|CreateWindowExA?|DefWindowProcA" re/export/imports.txt
```

The third column lists candidate functions. The pump caller containing the Get/Translate/Dispatch loop = main loop. The address stored into `WNDCLASS.lpfnWndProc` before `RegisterClassA` (visible in the registrar's decomp) = the main window proc; its switch on the message parameter (0xF = WM_PAINT, 0x201 = WM_LBUTTONDOWN, 0x100 = WM_KEYDOWN...) confirms it.

- [ ] **Step 3: Name what the evidence supports**

Create `re/annotations/functions.d/skeleton.tsv` (header row as in the DB README) with at minimum: WinMain (`main_WinMain`), the message pump (`main_MessagePump` — may be inside WinMain; if so name only WinMain and note it), the main window proc (`main_MainWndProc`), plus every helper on the entry chain you actually read (init/shutdown routines: `main_InitApp`, `main_ShutdownApp`, or tag-only rows where naming is premature). Evidence column: the import xref or message-constant switch you saw. Plate comments for the main loop and wndproc into `comments.d/skeleton.tsv` (e.g. dispatch table summary: which WM_ messages are handled and which callee each goes to).

- [ ] **Step 4: Validate, apply, re-export**

```bash
python3 re/scripts/LintAnnotations.py re/annotations
re/scripts/ghidra_run.sh "$PWD/re/scripts/ApplyAnnotations.py" "$PWD/re/annotations"
re/scripts/ghidra_run.sh "$PWD/re/scripts/ExportDecomp.py" "$PWD/re/export"
ls re/export/decomp/ | grep main_WinMain
```

Expected: lint OK, apply OK, the renamed shard exists.

- [ ] **Step 5: Write `re/notes/skeleton.md`**

Contents: entry chain (address → name, one line each), where the main loop lives, how messages dispatch, candidate state-machine variables observed (global addresses the wndproc/main-loop branch on) — these feed Task 9 and the `state` lane. Addresses and paraphrase only; no decompiled C bodies.

- [ ] **Step 6: Commit**

```bash
git add re/annotations re/notes/skeleton.md
git commit -m "re: skeleton lane — entry chain, main loop, window procedures"
```

---

### Task 9: First-cut subsystem clustering; finalize the vocabulary

Analysis task; lane name: `cluster`. Purpose: give every later lane a starting worklist, and freeze `subsystems.txt`.

**Files:**
- Create: `re/notes/clusters.md`
- Modify: `re/annotations/subsystems.txt` (only if a tag is missing/wrong)
- Modify: `re/annotations/README.md` (only if the vocabulary changes)

- [ ] **Step 1: Cluster by imports**

For each API family, list the functions that call it (3rd column of `imports.txt`):

```bash
grep -E "WinG" re/export/imports.txt                      # → render
grep -E "^WAIL32|^MSS32|AIL_" re/export/imports.txt       # → audio
grep -iE "Smack" re/export/imports.txt                    # → video
grep -E "CreateFileA|ReadFile|_fopen|__fsopen" re/export/imports.txt  # → loader candidates
grep -E "DialogBoxParamA|GetDlgItemTextA|CheckDlgButton" re/export/imports.txt  # → ui
grep -E "BitBlt|CreateDIBSection|SetDIBits|GetDC" re/export/imports.txt  # → render/GDI
```

- [ ] **Step 2: Cluster by string anchors**

```bash
grep -iE "\.(MPF|MHX|UDT|SCF|ORG|FTD|LDR|MLB|NSC|OVW|TMD|CMP|BTL|MRT|SAV|PCX|LBM|SMK|WAV|CLK)" re/export/strings.txt
grep -iE "TURNTIME|UNITTYPE|TERRMOD|TILEINFO|aiprefs|Civilwar\.ini|Data\.dat" re/export/strings.txt
```

Record which functions reference which data files — this is the loader/sprite worklist.

- [ ] **Step 3: Cluster by call-graph neighborhoods**

From each anchor set, expand one hop out/in via `callgraph.txt` and note densely connected groups that share no imports (candidate combat/ai/state logic — pure computation clusters reached from the main loop).

- [ ] **Step 4: Write `re/notes/clusters.md`**

One section per subsystem tag: seed function addresses, how identified (import family / string anchor / graph neighborhood), estimated cluster size, which Phase 2 lane owns it. Explicitly list big FUN_ clusters that resisted classification (they go to `unknown` until a lane claims them).

- [ ] **Step 5: Freeze the vocabulary**

If clustering shows a tag is missing or two should merge, update `subsystems.txt` + the DB README now; after this task the vocabulary only changes with a documented reason. Run `python3 re/scripts/LintAnnotations.py re/annotations`.

- [ ] **Step 6: Commit**

```bash
git add re/notes/clusters.md re/annotations
git commit -m "re: first-cut subsystem clustering; freeze tag vocabulary"
```

---

## Phase 2 — Subsystem lanes

Every lane task below follows the **lane procedure** in `re/annotations/README.md` and starts from its worklist section in `re/notes/clusters.md`. Shared step layout (repeated per task): anchor → walk callgraph → read decomp shards → write fragment rows with evidence → lint → apply+re-export → notes → commit. Confidence honesty over coverage bravado: a correct `tentative` beats a wrong `confirmed`.

### Task 10: Loader lane — file loaders vs `docs/formats/`

**Files:**
- Create: `re/annotations/functions.d/loader.tsv`, `re/annotations/globals.d/loader.tsv`, `re/annotations/comments.d/loader.tsv`, `re/notes/loader.md`

- [ ] **Step 1: Build the worklist** — every function referencing a data-file extension or known data filename (Task 9 Step 2 greps), plus `__fsopen`/`CreateFileA` callers from `imports.txt`.
- [ ] **Step 2: For each format in `docs/formats/INDEX.md`**, find its loader: the function whose parse sequence (field sizes, offsets, delimiters, magic values in the decomp) matches the documented layout. **Cross-check field-by-field.** A mismatch is a finding: either the code reveals the doc is wrong (fix the doc, cite the address) or the function isn't the loader.
- [ ] **Step 3: Name and annotate.** `loader_Read<Ext><What>` names (e.g. `loader_ReadUdtRoster`, `loader_ReadMpfMap`); evidence = "parses <format> per docs/formats/<f>.md: <two or three matched fields/offsets>". Label the destination globals/structs you can identify (`globals.d/loader.tsv`, e.g. `g_ScenarioMap`); plate-comment each loader with the format name and doc path.
- [ ] **Step 4: Validate, apply, re-export** (commands as in Task 8 Step 4).
- [ ] **Step 5: Notes** — `re/notes/loader.md`: format → loader address table (every INDEX.md format gets a row, "not found in code" is a valid entry), struct sketches for Task 19's `types.h` consideration, and a list of observations relevant to Phase 3 leads (anything touching TURNTIME/UDT cols/BTL/SCF first_player/ORG echelons/TERRMOD/MLB).
- [ ] **Step 6: Acceptance** — every `docs/formats/INDEX.md` format has a loader row or a documented absence; lint passes; renamed shards present in `re/export/decomp/`.
- [ ] **Step 7: Commit** — `git add re/annotations re/notes/loader.md && git commit -m "re: loader lane — format loaders mapped against docs/formats"`

### Task 11: Render & sprite lane

**Files:**
- Create: `re/annotations/functions.d/render.tsv`, `re/annotations/globals.d/render.tsv`, `re/annotations/comments.d/render.tsv`, `re/notes/render.md`

- [ ] **Step 1: Worklist** — WinG + GDI import callers (Task 9 Step 1), TILEINFO.TXT/PCX/LBM string referencers, plus any loader-lane handoffs (sprite-sheet loaders).
- [ ] **Step 2: Map the frame pipeline**: WinGCreateDC/WinGCreateBitmap init (`render_InitWinG`), the blit-to-screen path (`render_PresentFrame`), palette handling (`WinGSetDIBColorTable` callers → `render_SetPalette`), dirty-rect/scroll logic. Evidence = WinG/GDI call sequences.
- [ ] **Step 3: Map sprite drawing**: functions that index into loaded sheet data with per-cell rectangles; identify where cell geometry comes from (TILEINFO.TXT rows? hardcoded?) — groundwork for Task 20. Name (`sprite_DrawUnit`, `sprite_DrawTerrainTile`, …) only what the evidence supports.
- [ ] **Step 4: Validate, apply, re-export** (commands as in Task 8 Step 4).
- [ ] **Step 5: Notes** — `re/notes/render.md`: pipeline diagram (init → compose → present), framebuffer global(s), palette flow, sprite-sheet access pattern, open questions for the TILEINFO lead.
- [ ] **Step 6: Acceptance** — WinG init/present/palette chains named with evidence; sprite-draw cluster at least tagged; lint passes.
- [ ] **Step 7: Commit** — `git add re/annotations re/notes/render.md && git commit -m "re: render/sprite lane — WinG pipeline and sprite drawing"`

### Task 12: UI & menus lane

**Files:**
- Create: `re/annotations/functions.d/ui.tsv`, `re/annotations/comments.d/ui.tsv`, `re/notes/ui.md`

- [ ] **Step 1: Worklist** — dialog/window import callers (`DialogBoxParamA`, `CreateWindowExA`, `GetDlgItem*`, `CheckDlgButton`, cursor APIs + `Mouse.clk` string referencers), wndprocs found from Task 8's dispatch table.
- [ ] **Step 2: Name dialog procs and screens**: each `DialogBoxParamA` call site pairs a template ID with a dialog proc — name procs `ui_<Screen>DlgProc` where the controls manipulated (or referenced string/resource IDs) identify the screen; tag-only where they don't. Map the in-game (non-Win32) UI: functions drawing panels/buttons through the render lane's primitives.
- [ ] **Step 3: Validate, apply, re-export** (commands as in Task 8 Step 4).
- [ ] **Step 4: Notes** — `re/notes/ui.md`: screen inventory (title, menus, scenario picker, in-battle panels), which are Win32 dialogs vs in-engine drawing, cursor handling. This is the Stage 4 shopping list.
- [ ] **Step 5: Acceptance** — every dialog-proc registration named or tagged; lint passes.
- [ ] **Step 6: Commit** — `git add re/annotations re/notes/ui.md && git commit -m "re: ui lane — dialogs, screens, in-engine panels"`

### Task 13: Game-state machine lane

**Files:**
- Create: `re/annotations/functions.d/state.tsv`, `re/annotations/globals.d/state.tsv`, `re/annotations/comments.d/state.tsv`, `re/notes/state.md`

- [ ] **Step 1: Worklist** — the state variables observed in Task 8 Step 5 (globals the main loop/wndproc branch on), plus the functions that write them (find writers via a live query or by grepping the decomp shards for the global's address literal, e.g. `grep -l "DAT_004fxxxx" re/export/decomp/`).
- [ ] **Step 2: Reconstruct the machine**: enumerate states (menu/setup/battle/campaign/video...), the transition writers (`state_EnterBattle`, `state_ReturnToMenu`, …), and per-state tick/draw dispatch. Label the state global(s) (`g_GameState`) with evidence.
- [ ] **Step 3: Validate, apply, re-export** (commands as in Task 8 Step 4).
- [ ] **Step 4: Notes** — `re/notes/state.md`: state enumeration table (value → meaning → evidence), transition graph, which lane owns each state's logic. Core input for the subsystem map doc.
- [ ] **Step 5: Acceptance** — state global labeled; ≥ the battle and menu states' transition writers named; lint passes.
- [ ] **Step 6: Commit** — `git add re/annotations re/notes/state.md && git commit -m "re: state lane — game-state machine reconstruction"`

### Task 14: Combat lane

**Files:**
- Create: `re/annotations/functions.d/combat.tsv`, `re/annotations/globals.d/combat.tsv`, `re/annotations/comments.d/combat.tsv`, `re/notes/combat.md`

- [ ] **Step 1: Worklist** — three inbound routes: (a) callers of the active `_rand` (Task 17 identifies which copy; combat rolls call it), (b) consumers of the unit-stat tables the loader lane labeled (UNITTYPE/UDT data), (c) the battle state's tick path from Task 13.
- [ ] **Step 2: Map the resolution pipeline**: order issue → movement/range check → attack resolution (the arithmetic on attacker/defender stats + rand) → casualties → morale/rout. Name the chain (`combat_ResolveAttack`, `combat_ApplyCasualties`, `combat_CheckMorale`, …) with the stat-field or rand-call evidence per name. Plate-comment `combat_ResolveAttack` with a plain-language sketch of the formula's shape (operands and order, not pasted code) — Stage 6 ports this exactly, so precision of *location* matters more than full decoding now.
- [ ] **Step 3: Validate, apply, re-export** (commands as in Task 8 Step 4).
- [ ] **Step 4: Notes** — `re/notes/combat.md`: pipeline (address chain), which UDT/UNITTYPE columns feed which step (cross-pollinates the UDT col-15 lead), rand call sites, unresolved branches.
- [ ] **Step 5: Acceptance** — an evidence-backed attack-resolution chain from order to casualty application; every function on it named or explicitly tagged tentative; lint passes.
- [ ] **Step 6: Commit** — `git add re/annotations re/notes/combat.md && git commit -m "re: combat lane — resolution pipeline mapped"`

### Task 15: AI lane

**Files:**
- Create: `re/annotations/functions.d/ai.tsv`, `re/annotations/globals.d/ai.tsv`, `re/annotations/comments.d/ai.tsv`, `re/notes/ai.md`

- [ ] **Step 1: Worklist** — `aiprefs.txt` string referencers, the computer-player branch of the turn loop (Task 13's battle state: where the human/computer control check happens), dense unclassified clusters from Task 9 reachable from there.
- [ ] **Step 2: Map structure, not full logic** (Stage 7 decodes; Stage 3 maps): AI entry per turn (`ai_TakeTurn`), phase structure (evaluate/plan/move/attack if discernible), the evaluation functions feeding decisions (`ai_ScoreHex`-type; tag-only if opaque), aiprefs parameter influence points.
- [ ] **Step 3: Validate, apply, re-export** (commands as in Task 8 Step 4).
- [ ] **Step 4: Notes** — `re/notes/ai.md`: entry points, cluster size, what is/isn't understood (explicit "opaque from here" markers — the parent spec calls AI the Stage 7 schedule risk; honest boundaries now de-risk it).
- [ ] **Step 5: Acceptance** — AI turn entry named with evidence; the reachable AI cluster fully tagged `ai`; lint passes.
- [ ] **Step 6: Commit** — `git add re/annotations re/notes/ai.md && git commit -m "re: ai lane — structure and entry points mapped"`

### Task 16: Audio, video & input lane

**Files:**
- Create: `re/annotations/functions.d/av.tsv`, `re/annotations/comments.d/av.tsv`, `re/notes/av.md`

- [ ] **Step 1: Worklist** — Mss32/Wail32 (`AIL_*`, ordinals) callers → audio; `Smack*` callers → video; mouse/keyboard message handlers from Task 8's wndproc dispatch + `Mouse.clk` referencers → input.
- [ ] **Step 2: Name the wrappers**: init/shutdown, WAV load/play (`audio_PlaySfx`, `audio_PlayMusic`), SMK open/frame/close (`video_PlaySmk`), cursor load/set (`input_LoadCursors`). These are thin API-wrapping layers; evidence is the import call itself.
- [ ] **Step 3: Validate, apply, re-export** (commands as in Task 8 Step 4).
- [ ] **Step 4: Notes** — `re/notes/av.md`: which sounds/videos are triggered from where (grep strings.txt for `.WAV`/`.SMK` filenames), input routing.
- [ ] **Step 5: Acceptance** — all Mss32/Wail32/Smackw32 caller functions named or tagged; lint passes.
- [ ] **Step 6: Commit** — `git add re/annotations re/notes/av.md && git commit -m "re: audio/video/input lane"`

### Task 17: PRNG + CRT triage lane

**Files:**
- Create: `re/annotations/functions.d/crt.tsv`, `re/annotations/comments.d/crt.tsv`, `re/notes/rng.md`

- [ ] **Step 1: Resolve the two `_rand` copies** (`00486aa0`, `004df000` in `re/functions.txt`): check `callgraph.txt` for callers of each; check both decomps for the MSVC LCG constants (`0x343fd`, `0x269ec3`, `>> 0x10 & 0x7fff`). Determine which the game logic calls, whether a custom PRNG exists elsewhere (grep decomp shards for those constants and other LCG-multiply patterns), and where seeding happens (`_srand`/`time`/`GetTickCount` callers).
- [ ] **Step 2: Annotate**: tag the game-called copy `rng` with a plate comment stating algorithm + constants + seed source (the parent-spec RNG-fidelity answer, cited by address); tag the dead/CRT copy `crt`.
- [ ] **Step 3: CRT sweep**: the ~150 FID-named functions plus obvious runtime helpers (`re/functions.txt` names not starting `FUN_`, minus true imports) get tag-only `crt`/`thunk` rows in `crt.tsv`. Generate mechanically:

```bash
grep -v " FUN_" re/functions.txt | awk '{print $1"\t\tcrt\tconfirmed\t"}'
```

then hand-fix: header, thunks → `thunk`, `entry` already in seed.tsv (drop it), the game-called rand → `rng` (Step 2), correct column order (`address name subsystem confidence evidence` — name stays empty). Run the lint to catch slips.
- [ ] **Step 4: Validate, apply, re-export** (commands as in Task 8 Step 4).
- [ ] **Step 5: Notes** — `re/notes/rng.md`: which rand is live, algorithm, seed discipline, call-site count, implications for Stage 6 replication.
- [ ] **Step 6: Acceptance** — PRNG question answered (or explicitly documented open with what was tried); all pre-named functions covered by rows; lint passes.
- [ ] **Step 7: Commit** — `git add re/annotations re/notes/rng.md && git commit -m "re: prng identified; crt/thunk triage"`

### Task 18: Campaign & save lane

**Files:**
- Create: `re/annotations/functions.d/campaign.tsv`, `re/annotations/globals.d/campaign.tsv`, `re/annotations/comments.d/campaign.tsv`, `re/notes/campaign.md`

- [ ] **Step 1: Worklist** — `.CMP`/`.BTL`/`.MRT` loader handoffs from Task 10, `SAVEGAME`/`.SAV` string referencers, `GetSaveFileNameA`/`GetOpenFileNameA` callers.
- [ ] **Step 2: Map campaign flow**: scenario-sequence advance (`campaign_AdvanceBattle`), army carryover between battles (the `.MRT` roster read/write pair — Stage 8's core), save/load entry points (`save_WriteGame`, `save_ReadGame`) and what they serialize (cross-check `docs/formats/sav.md`).
- [ ] **Step 3: Validate, apply, re-export** (commands as in Task 8 Step 4).
- [ ] **Step 4: Notes** — `re/notes/campaign.md`: flow sketch, carryover mechanism, save-file writer↔`sav.md` agreement/discrepancies.
- [ ] **Step 5: Acceptance** — save read+write and campaign-advance functions named with evidence; lint passes.
- [ ] **Step 6: Commit** — `git add re/annotations re/notes/campaign.md && git commit -m "re: campaign/save lane"`

---

## Phase 3 — RE-lead resolution

Each lead: locate the consuming code (the relevant lane's notes give the starting address), determine the answer, update the format doc **with the code address as evidence**, and add any newly named functions/comments to the owning lane's fragments. "The engine ignores this field" is a valid, documentable answer; a lead the code can't settle gets its findings + explicit open status written into the doc. Run `python3 re/scripts/LintAnnotations.py re/annotations` and the engine test suite is untouched (docs-only + fragments) — commit per lead group.

### Task 19: Text/loader leads (FTD, SCF, UDT, BTL, ORG/CMP, TMD, MLB)

**Files:**
- Modify: `docs/formats/ftd.md`, `docs/formats/scf.md`, `docs/formats/udt.md`, `docs/formats/btl.md`, `docs/formats/org.md`, `docs/formats/cmp.md`, `docs/formats/tmd.md`, `docs/formats/mlb.md` (as answers land)
- Modify: the owning lane fragments under `re/annotations/`

- [ ] **Step 1: ftime/ltime numeric base** — find TURNTIME.TXT's consumer (loader notes); does it parse those columns with base 10 or 16 (`_atoi`/`_atol`/`strtol` base arg or manual digit loop)? → `ftd.md`.
- [ ] **Step 2: first_player** — find the SCF field's consumer; trace to the side-selection branch (which army moves first / is rendered as player). Confirm or refute 0=Confederate → `scf.md` (upgrade the statistical pin to code-confirmed, cite address).
- [ ] **Step 3: UDT col 15 & col 22** — from the UDT loader's destination struct, find field 15's consumers (movement-point deduction in the combat/movement path?) and field 22's (leader-pool indexing?) → `udt.md`.
- [ ] **Step 4: BTL value column (always 99999)** — is the column read at all? If read, into what; if never read, document as unused → `btl.md`.
- [ ] **Step 5: Echelon-id resolution** — how does campaign code resolve `parentOrgId` against UNITTYPE ids (direct index, search, constant table)? Look for the constant table near the ORG/CMP consumers → `org.md`/`cmp.md`.
- [ ] **Step 6: TERRMOD.TXT ↔ .TMD** — which does the engine actually read, and does one generate/override the other? → `tmd.md`.
- [ ] **Step 7: MLB embedded-CRLF labels** — does the MLB reader handle embedded CRLF specially (authoring artifact tolerated) or meaningfully? → `mlb.md`.
- [ ] **Step 8: Validate + commit per completed group**

```bash
python3 re/scripts/LintAnnotations.py re/annotations
git add docs/formats re/annotations re/notes
git commit -m "docs(formats): resolve RE leads from decompilation — <which>"
```

### Task 20: Sprite-cell lead — TILEINFO.TXT ↔ HEX*/NHEX* sheets

**Files:**
- Create: `docs/formats/tileinfo.md`
- Modify: `docs/formats/INDEX.md` (add the new doc)
- Modify: `re/annotations/functions.d/render.tsv` (+comments) and `re/notes/render.md`

- [ ] **Step 1:** From the render lane's sprite-draw functions, determine the cell-rect source: does the code read TILEINFO.TXT (1,317 rows × 16 cols) into a table indexed by tile/unit id, and which columns are x/y/w/h/anchor/frame-count?
- [ ] **Step 2:** Verify against pixels: pick 2–3 documented rows, extract the implied rect from a HEX*/NHEX* sheet with `tools/` viewers, and eyeball that the rect frames a coherent sprite.
- [ ] **Step 3:** Write `docs/formats/tileinfo.md` in the house style (column table, semantics, evidence: code address + pixel verification), add to `INDEX.md`.
- [ ] **Step 4:** Lint + commit: `git add docs/formats re/annotations re/notes && git commit -m "docs(formats): TILEINFO.TXT cell layout from decompiled renderer"`

---

## Phase 4 — Synthesis

### Task 21: Coverage closure

**Files:**
- Create: `re/annotations/functions.d/sweep.tsv`
- Modify: `.github/workflows/ci.yml`

- [ ] **Step 1:** `python3 re/scripts/CheckCoverage.py re/functions.txt re/annotations` — list the stragglers.
- [ ] **Step 2:** Triage each: one-hop callgraph neighbors of a classified cluster inherit its tag (`tentative`); genuinely unplaceable functions get `unknown`. Batch into `sweep.tsv`. No naming pressure — tags only.
- [ ] **Step 3:** `python3 re/scripts/CheckCoverage.py re/functions.txt re/annotations --strict` → exits 0.
- [ ] **Step 4:** Flip CI's coverage step to strict by replacing the run command with `python3 re/scripts/CheckCoverage.py re/functions.txt re/annotations --strict`.
- [ ] **Step 5:** Apply + re-export once more (commands as in Task 8 Step 4); run `python3 -m unittest discover -s re/scripts` and the lint.
- [ ] **Step 6:** Commit: `git add re/annotations .github/workflows/ci.yml && git commit -m "re: full subsystem-tag coverage; strict coverage gate in CI"`

### Task 22: Subsystem map document

**Files:**
- Create: `docs/re/subsystem-map.md`

- [ ] **Step 1:** Write the document from the lane notes (`re/notes/*.md`) and the DB. Required sections, every claim address-cited:
  1. **Overview** — binary facts, toolchain, how to regenerate the annotated project (pointer to `re/README.md`), how to read this doc.
  2. **Entry & main loop** — entry chain, message pump, dispatch.
  3. **Game-state machine** — state table + transition graph (from `re/notes/state.md`).
  4. **Subsystem inventory** — per tag: purpose, entry points, named-function highlights, function count (compute: `awk -F'\t' 'FNR>1 {n[$3]++} END {for (s in n) print s, n[s]}' re/annotations/functions.d/*.tsv`), confidence profile.
  5. **Combat pipeline** — the Stage 6 porting surface, address chain + formula-shape notes.
  6. **AI structure** — what's mapped, what's explicitly opaque (Stage 7 input).
  7. **PRNG** — algorithm, seeding, call sites (Stage 6 fidelity answer).
  8. **Key globals** — from `globals.d/*.tsv`, grouped.
  9. **Open questions** — unresolved leads, `unknown`-tagged cluster inventory.
- [ ] **Step 2:** Cross-check: every address cited in the doc exists in the DB or `re/functions.txt` (spot-check with grep); coverage/lint/tests all green.
- [ ] **Step 3:** Commit: `git add docs/re/subsystem-map.md && git commit -m "docs(re): subsystem map — Stage 3 deliverable"`

### Task 23: Final verification, reviews, PR

- [ ] **Step 1: Full local verification**

```bash
python3 -m unittest discover -s re/scripts -v
python3 re/scripts/LintAnnotations.py re/annotations
python3 re/scripts/CheckCoverage.py re/functions.txt re/annotations --strict
re/scripts/ghidra_run.sh "$PWD/re/scripts/ApplyAnnotations.py" "$PWD/re/annotations"
cmake --build build && ctest --test-dir build --output-on-failure   # engine untouched, must stay green
git status --porcelain | grep -E "export|CWG2\.rep" ; echo "(expect no output)"
```

- [ ] **Step 2: Two-stage review** per the established workflow (superpowers:requesting-code-review): spec-conformance review against `docs/superpowers/specs/2026-07-05-cwg2-stage3-decomp-map-design.md`, then code/evidence-quality review (reviewers check evidence columns against export artifacts, not just plausibility). Fix loops until clean.

- [ ] **Step 3: Open the PR**

```bash
git push -u origin stage3-decomp-map
gh pr create --title "Stage 3: decompilation map — annotation DB, subsystem map, RE leads resolved" --body "<summary per repo convention>"
```

Andy merges.

---

## Self-review results (already applied)

- Spec coverage: deliverables 1–5 → Tasks 1–7 (DB+scripts+README), 8–18 (annotation passes), 19–20 (RE leads → docs/formats), 21–22 (coverage + map doc), 23 (reviews/PR). Cleanup carryover: no Stage 3 task touches the listed engine files; carryover stays queued for Stage 4 (spec §Deliverable 5 allows this).
- Types: `types.h` is applied by `ApplyAnnotations.py` when present; lanes create it only if struct recovery pays for itself (loader/state lanes most likely). Its absence is valid (`os.path.exists` guard).
- Naming/columns are consistent across Tasks 1, 2, 3, 6, 17 (checked header strings and TSV examples against `LintAnnotations` constants).
