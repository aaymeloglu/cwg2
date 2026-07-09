# Annotation DB

Git-tracked reverse-engineering annotations for `Cwg2.exe`, applied to a
fresh Ghidra project by `re/scripts/ApplyAnnotations.py`. This DB — not the
gitignored Ghidra project — is the durable Stage 3 artifact.

## Layout

- `subsystems.txt` — the tag vocabulary. Lint rejects tags not listed here.
- Every fragment starts with a header row naming its columns.
- `functions.d/<lane>.tsv` — function annotations, one fragment per analysis
  lane. Columns: `address  name  subsystem  confidence  evidence`.
  - `address`: 8 lowercase hex digits, as in `re/functions.txt`.
  - `name`: empty (tag-only row) or `<subsystem>_<CamelCase>`, e.g.
    `loader_ReadUdtFile`, `combat_ResolveAttack`. `crt`/`thunk` functions
    are generally left with their Ghidra names; rename only high-value
    anchors (e.g. the CRT entry point).
  - `confidence`: `confirmed` | `probable` | `tentative`.
  - `evidence`: **required when `name` is non-empty.** The string xref,
    import call, constant, or docs/formats field-offset match justifying
    the name. Cite addresses where useful.
  - **Double quotes are reserved for verbatim string-constant citations.**
    A `"..."` substring in evidence must `grep -F` against
    `re/export/strings.txt` verbatim, using its escaped form (`\\` for a
    literal backslash in paths, `\n` for a newline); put truncation markers
    outside the quotes. Lint enforces this whenever `strings.txt` is present.
  - Use **backticks** (`` `...` ``) for non-verbatim references — prose
    fragments, `<...>`-placeholder reconstructions, IFF FourCCs, or a
    string that does not appear in `strings.txt`. Backticks are not checked.
- `globals.d/<lane>.tsv` — labeled data. Columns:
  `address  name  type  confidence  evidence` (`type` is a C type or empty).
- `comments.d/<lane>.tsv` — Ghidra comments. Columns: `address  kind  comment`
  (`kind`: `plate` | `pre` | `eol`).
  Fields must not contain raw tabs; in `comment`, `\n` becomes a newline
  (`\\n` for a literal backslash-n).
- Addresses must be unique across all fragments of `functions.d/` and of
  `globals.d/`; comments are unique per (`address`, `kind`). Non-empty
  names must be unique across `functions.d/` + `globals.d/`.

**`functions.d/ui-dlgprocs.tsv` (Task 6):** the 33 dialog/window procedures
force-promoted from `LAB_` labels to functions (see `re/README.md` "Promoted
functions" and `re/notes/ui.md`). These addresses are absent from
`re/functions.txt` (the pristine auto-analysis inventory) and appear only in
`re/functions-promoted.txt`, so they get their own fragment and their own
strict-coverage gate against that inventory (LIVE — see Commands below).
Dialog procs use `ui_<Screen>DlgProc` (deliberately distinct from the existing
`ui_<Screen>Dlg` control-owning functions); class wndprocs use
`ui_<Panel>WndProc` (plus `main_FrameWndProc` and `video_SmackerWndProc` for the
frame and Smacker surface). All 33 are named on evidence — no tag-only rows.

## Subsystem vocabulary

`subsystems.txt` is **frozen** as of the clustering pass (Task 9,
`re/notes/clusters.md`); after that, tags change only with a documented reason.
The set: `main state render sprite ui input combat ai loader campaign save net
audio video rng util unknown crt thunk`.

As of Task 21 (coverage closure) the DB contains zero `unknown` rows — a
consequence of the monotonic module partition (every function falls inside
some module bracket), not of individual characterization; the tag stays
available for future boundary re-draws.

`net` was added in Task 9: the DPLAYX + serial-modem multiplayer subsystem
(~121 functions across `Network.c`, `Modem01/02/03.c`, `patconn.c`) has no home
in any other tag. Everything else matched an existing tag. See
`re/notes/clusters.md` for the first-cut function→tag worklist each lane starts
from.

## Commands

```bash
# validate (no Ghidra needed; runs on CI)
python3 re/scripts/LintAnnotations.py re/annotations
# coverage gate (CI runs with --strict; exits 1 on any uncovered function)
python3 re/scripts/CheckCoverage.py re/functions.txt re/annotations --strict
# second coverage gate (LIVE as of Task 6): the force-promoted LAB_
# dialog/window procs (re/functions-promoted.txt; see re/README.md "Promoted
# functions"). Their rows live in functions.d/ui-dlgprocs.tsv; this gate runs
# strict in CI (.github/workflows/ci.yml) alongside the functions.txt gate.
python3 re/scripts/CheckCoverage.py re/functions-promoted.txt re/annotations --strict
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
