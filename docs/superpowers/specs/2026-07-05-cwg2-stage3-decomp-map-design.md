# CWG2 Stage 3 — Decompilation Map: Design

**Date:** 2026-07-05
**Status:** Approved pending user review
**Parent spec:** [2026-07-04-cwg2-mac-port-design.md](2026-07-04-cwg2-mac-port-design.md) (Stage 3 row)

## Goal

Turn the auto-analyzed Ghidra project for `Cwg2.exe` (2,434 discovered functions,
almost all unnamed `FUN_*`) into an annotated decompilation map that Stages 4–7 can
build on: main loop, game-state machine, subsystems, combat and AI routines
identified and named; a subsystem map document; the queued Stage 2 RE leads
resolved into `docs/formats/`.

## Decisions (brainstormed 2026-07-05)

- **Annotations persist as a scripted annotation DB**, not a committed Ghidra
  project. The Ghidra project stays gitignored and regeneratable; git-tracked data
  files under `re/annotations/` are the durable artifact, applied to a fresh
  project by script.
- **Depth: subsystem-complete.** Every non-runtime function gets at least a
  subsystem tag; critical paths (main loop, state machine, combat resolution, AI,
  file loaders, PRNG) get real names, signatures, and comments. MSVC runtime/CRT
  and import thunks are tagged `crt`/`thunk` and not renamed.
- **Method: batch export + live queries.** A one-time PyGhidra batch export puts
  all decompiled C, the call graph, string xrefs, and imports into gitignored
  `re/export/`; subagents analyze those text files in parallel. A live PyGhidra
  session supplements for targeted follow-ups (re-decompile after renames, data
  xrefs, constant hunts).
- **Decompiled C never lands in git** — it is derivative of the copyrighted exe,
  same rule as the game assets. Only metadata (addresses, names, tags, comments,
  evidence notes, recovered type definitions) is committed.
- The incidental `gamefiles/WIN95/Cwg2.exe_ghidra` GUI project (Stage 0 leftover,
  documented as incidental in `docs/oracle/setup.md`) is ignored; Stage 3 works
  from its own headless project under `re/` per `re/README.md`.

## Deliverables

### 1. Annotation DB — `re/annotations/` (git-tracked)

- `functions.tsv` — one row per annotated function:
  `address, name, subsystem, confidence, evidence`.
  - `subsystem` from a fixed vocabulary (e.g. `main`, `state`, `render`,
    `sprite`, `ui`, `combat`, `ai`, `loader`, `audio`, `video`, `input`,
    `campaign`, `save`, `rng`, `util`, `crt`, `thunk` — final list fixed in
    Phase 1 and documented in the DB README).
  - `confidence` ∈ {`confirmed`, `probable`, `tentative`}; names of tentative
    quality stay honest via this column, not via name mangling.
  - `evidence` — required for every named function: the string xref, import
    call, constant, or `docs/formats/` field-offset match that justifies the name.
- `globals.tsv` — labeled data addresses (same columns).
- `comments.tsv` — plate/EOL comments keyed by address.
- `types.h` — recovered struct/enum definitions as a C header (applied to the
  project as Ghidra data types; doubles as reference for the C++ port).

### 2. Scripts — `re/scripts/`

- `ExportDecomp.py` — post-analysis batch export to gitignored `re/export/`:
  decompiled C per function (sharded files), `callgraph.txt` (caller→callee
  edges), `strings.txt` (string + referencing functions), `imports.txt`
  (import → calling functions).
- `ApplyAnnotations.py` — applies the annotation DB to a freshly analyzed
  project (names, comments, types), then re-runs the export so `re/export/`
  reflects current names. Fails loudly on any address that doesn't resolve to a
  function/data start (Ghidra version drift detector).
- `LintAnnotations.py` — validates the DB without needing
  the exe or Ghidra: unique addresses, valid subsystem tags, evidence non-empty
  for named functions, well-formed addresses. Runs in CI.
- `re/README.md` updated: full regenerate-annotated-project procedure, pinned
  Ghidra version (addresses are only guaranteed stable for that version).

### 3. Subsystem map — `docs/re/subsystem-map.md`

Evidence-cited (addresses + evidence, same discipline as `docs/formats/`):

- Entry point → WinMain → main loop → message dispatch; window procedures.
- Game-state machine (menus → setup → battle → campaign) and where states live.
- Subsystem inventory: entry points, key routines, function counts per subsystem.
- Combat-resolution pipeline (the Stage 6 porting surface).
- AI structure (the Stage 7 schedule risk — mapped, not fully decoded).
- PRNG identification (parent-spec risk item: RNG fidelity for Stage 6).
- Key globals (game state, current scenario, player structures).

### 4. RE leads resolved into `docs/formats/`

Each queued lead becomes a targeted task; findings update the relevant format doc
(with code addresses as evidence) rather than living only in the map:

| Lead | Target doc |
|---|---|
| ftime/ltime numeric base (TURNTIME.TXT anchor) | `ftd.md` |
| Echelon-id constant table; engine resolution of campaign parentOrgId ↔ UNITTYPE id | `org.md` / `cmp.md` |
| first_player 0=Confederate (statistically pinned; confirm in code) | `scf.md` |
| UDT col 15 = movement points (99.7% lead); col 22 = pool leader id | `udt.md` |
| BTL value column (always 99999) | `btl.md` |
| TERRMOD.TXT ↔ `.TMD` relationship | `tmd.md` |
| MLB embedded-CRLF labels — authoring artifact? | `mlb.md` |
| Sprite-sheet cell layouts: TILEINFO.TXT (1,317×16) columns ↔ HEX*/NHEX* sheets | `tileinfo.md` (new) + `INDEX.md` |

A lead may resolve to "engine ignores this column" — that is a valid, documentable
answer. Leads that the code genuinely cannot settle are written up with what was
found and explicitly left open.

### 5. Cleanup carryover

The Stage 2 cleanup list (aggregate loader types, from_chars/case-insensitive
dedup, etc.) applies **where touched**: Stage 3 is mostly `re/`-side, so items are
picked up only when a task already has its hands on the relevant engine file. The
rest stays queued for Stage 4.

## Execution pipeline

Subagent-driven with two-stage reviews and fix loops, PR integration, CI —
the established workflow.

- **Phase 0 — infra.** Build `ExportDecomp.py`, `ApplyAnnotations.py`, lint;
  regenerate the project per `re/README.md`; verify apply→export round-trip
  locally. CI runs the lint only (no exe on CI, same SKIP convention as corpus
  tests).
- **Phase 1 — skeleton.** Entry point chain, main loop, window procs, message
  dispatch. First-cut subsystem clustering from three angles: import usage
  (WinG/GDI → render, Mss32/Wail32 → audio, Smackw32 → video, file I/O →
  loaders), string anchors (known data filenames from Stage 2), call-graph
  neighborhoods. Fix the subsystem vocabulary.
- **Phase 2 — parallel subsystem passes.** One lane per subsystem: loaders
  (field-by-field cross-check against `docs/formats/` layouts — validates both
  the code names and the format docs), render/sprites, combat, AI, UI/menus,
  audio/video, input, campaign/save, PRNG + CRT triage.
- **Phase 3 — RE-lead resolution**, riding on the relevant lanes (most leads
  live in loader/render code found in Phase 2).
- **Phase 4 — synthesis.** Subsystem map doc; coverage check (every non-runtime
  function tagged); doc/DB consistency pass; two-stage review; PR.

## Error handling

- `ApplyAnnotations.py` fails loudly per unmatched address (file, address, name)
  and exits non-zero — no silent skips.
- Lint failures are CI failures.
- Export script fails loudly if decompilation of a listed function errors,
  recording the address (some functions legitimately fail to decompile; those are
  recorded, not dropped).

## Testing

- **CI (no exe):** annotation-DB lint; subsystem-vocabulary check; TSV
  well-formedness.
- **Local (exe present):** full round-trip — fresh analysis → apply → export →
  assert every DB name appears in the export; runs like the corpus tests
  (SKIP on CI).
- **Cross-validation:** loader annotations must match `docs/formats/` field
  offsets; mismatches are findings (either the name or the doc is wrong), not
  test noise.

## Risks

- **Ghidra version drift** shifts auto-analysis (function discovery, addresses).
  Mitigation: pin the working Ghidra version in `re/README.md`; ApplyAnnotations'
  loud failure surfaces drift immediately.
- **Guess-quality names** polluting downstream stages. Mitigation: mandatory
  evidence column + confidence tags; review stages check evidence, not just
  plausibility.
- **AI code opacity** (parent-spec risk). Stage 3 maps AI structure and entry
  points; full decoding is Stage 7's job. The map documents what is and isn't
  understood.
