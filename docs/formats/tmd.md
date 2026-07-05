# .TMD — Terrain Modifier Table

**Corpus:** 213 files in `SCENARIO/`. Tab-separated, CRLF, trailing tab per row, 5 canonical integer fields.
**Loader:** `cwg2::loadTerrainMods` / `parseTerrainMods` (`engine/src/gamedata/map.cpp`), returning `std::vector<TerrainMod>` (`engine/src/gamedata/map.h`) — currently a flat `raw` int vector; no fields are individually named.

Row counts vary per file (observed 5–213+ rows; e.g. `2FRED1.TMD` has 72 rows). Read_Scn.wri references "terrain modifiers" as scenario-placed features (its example: "creating hidden fords ... north of the stone bridge at Bull Run") with an editor "Show Terrain Mod ID#'s" report — i.e. each row is one placed terrain-modifier instance, distinct from the shared `SPREAD/TERRMOD.TXT` rule table (which defines modifier *types*; see spread.md) and from `SPREAD/TERRFX.TXT`/`TRANSFX.TXT` (terrain-effect and transition-graphic rule tables).

| Col | Name | Type | Meaning | Evidence |
|---|---|---|---|---|
| 0 | `u0` | int | unknown | range -2..6, 7 distinct |
| 1 | `u1` | int | unknown | range -50..59, 8 distinct |
| 2 | `u2` | int | unknown | range 0..10, 3 distinct |
| 3 | `u3` | int | unknown | range -3..1, 5 distinct |
| 4 | `u4` | int | unknown | range 0..2, 2 distinct |

No column resolved against `SPREAD/TERRMOD.TXT`'s own 5-column shape (headerless — see spread.md) by direct join (row-index or value-membership); `.TMD`'s narrow per-file row counts and small integer ranges are consistent with per-scenario modifier *instances* rather than a shared type table, but which column (if any) indexes into `TERRMOD.TXT`'s type rows was not established this stage.

**Open questions:** all 5 columns unidentified. `MHX`'s comma-list fields 8/10/18 were tested against `.TMD`'s row count as a candidate index (see mhx.md) — the results (matches only for the field-8 hypothesis's small non-negative values, refuted once the full value range including negatives and round percentages was examined) do not establish a working reference from hex to `.TMD` row either.

**Status:** parsed ✓, semantics: structural (0 of 5 columns identified).
