# .TMD — Terrain Modifier Table

**Corpus:** 213 files in `SCENARIO/`. Tab-separated, CRLF, trailing tab per row, 5 canonical integer fields.
**Loader:** `cwg2::loadTerrainMods` / `parseTerrainMods` (`engine/src/gamedata/map.cpp`), returning `std::vector<TerrainMod>` (`engine/src/gamedata/map.h`) — currently a flat `raw` int vector; no fields are individually named.

**Every `.TMD` is a fixed 72-row × 5-column table** — the same shape as the shared `SPREAD/TERRMOD.TXT` rule table (spread.md: headerless, 72 rows, 5 cols). Two independent lines of evidence: (a) corpus check (re-run 2026-07-05, `iso/CWG2DATA/SCENARIO/*.TMD`, case-insensitive) — **all 213 files have exactly 72 data rows, zero exceptions**; (b) the original engine's reader consumes exactly 72 rows and errors if the file is shorter (see "Stage 3 cross-check" below). So a `.TMD` is the **per-scenario terrain-modifier table** — a full 72-entry, row-for-row counterpart of `TERRMOD.TXT` (row index = terrain-modifier type), i.e. a per-scenario override of the shared type table.

> **Superseded (was recorded in an earlier survey):** the claim that "row counts vary per file (observed 5–213+ rows)" is **false** — the `213` was a file-count artifact, and every file has 72 rows. The accompanying "each row is one placed terrain-modifier *instance*" reading (drawn from Read_Scn.wri's "creating hidden fords ... north of the stone bridge at Bull Run" and its editor "Show Terrain Mod ID#'s" report) is superseded by the fixed-72×5-table reading above: `.TMD` is a type table indexed by row, not a variable-length instance list. `SPREAD/TERRFX.TXT`/`TRANSFX.TXT` remain the separate terrain-effect and transition-graphic rule tables.

| Col | Name | Type | Meaning | Evidence |
|---|---|---|---|---|
| 0 | `u0` | int | unknown | range -2..6, 7 distinct |
| 1 | `u1` | int | unknown | range -50..59, 8 distinct |
| 2 | `u2` | int | unknown | range 0..10, 3 distinct |
| 3 | `u3` | int | unknown | range -3..1, 5 distinct |
| 4 | `u4` | int | unknown | range 0..2, 2 distinct |

The 72-row alignment with `SPREAD/TERRMOD.TXT`'s own 72-row 5-column shape (headerless — see spread.md) is now established (see above); what remains open is the per-column mapping — no individual column was resolved against `TERRMOD.TXT`'s columns by a value-level join this stage. The reading is "`.TMD` row *i* overrides `TERRMOD.TXT` type *i*'s 5 modifier values for this scenario."

**Open questions:** all 5 columns unidentified. `MHX`'s comma-list fields 8/10/18 were tested against `.TMD`'s row count as a candidate index (see mhx.md) — the results (matches only for the field-8 hypothesis's small non-negative values, refuted once the full value range including negatives and round percentages was examined) do not establish a working reference from hex to `.TMD` row either.

## Stage 3 (Ghidra) cross-check — the reader is a fixed 72×5 table

The original engine's `.TMD` reader (`Cwg2.exe` `00413880`, invoked from the newscen.c `.NSC` loader `00405080` on the `terrmod=` key) consumes **exactly 72 rows of 5 integers** into a fixed `g_TerrainMods` buffer (`007d05d0`): its parse loop runs `while (row < 0x48)` and aborts with a `"Not enough entries"` error if `fgets` returns EOF before 72 rows; any rows past 72 are read but ignored. This matches the corpus fact above (213/213 files × 72 rows): the engine reads exactly the 72 rows every file provides, so there is no `.TMD` in the shipped data the original loader would reject, and the port's row-agnostic `parseTable` and the fixed-72 engine reader agree on every file. The 5 columns remain individually unidentified (the engine `atoi`s them into the 5 slots without further per-column logic here); which column, if any, keys into the `TERRMOD.TXT` type space is still open.

**Status:** parsed ✓, semantics: structural (0 of 5 columns identified).
