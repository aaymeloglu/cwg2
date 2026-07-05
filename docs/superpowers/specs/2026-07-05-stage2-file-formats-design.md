# Stage 2: File Formats — Design

**Date:** 2026-07-05
**Status:** Approved
**Parent spec:** `2026-07-04-cwg2-mac-port-design.md` (Stage 2 row)
**Builds on:** Stage 1 asset toolkit (`cwg2_assets`, `cwg2tool`, corpus-test pattern)

## Goal

Documented, corpus-tested parsers for all remaining game data formats, plus a
typed game-data layer the engine's later stages consume. Column semantics are
established from evidence now; fields we cannot pin are documented unknowns for
Stage 3's Ghidra pass to resolve.

## Corpus facts (measured)

Scenario set: 213 scenarios × 11 files in `SCENARIO/`; 17 campaigns in
`CAMPAIGN/`; 2 shipped saves in `SAVEGAME/`; 13 rule tables in `SPREAD/`.

| Format | Count | Reality |
|---|---|---|
| `.NSC` / `.SAV` | 213 / 2 | Text manifests: `key=filename` lines naming the sibling files of a scenario/save |
| `.SCF` / `.SAF` | 213 / 2 | Key=value scenario metadata (name, wrapped `description=` lines, parameters) |
| `.MPF` | 213 | Key=value map metadata (`xsize`, `ysize`, `description`, …) |
| `.MHX` | 213+2 | Tab-separated hex-grid records (per-hex terrain data; column semantics to establish) |
| `.TMD` | 213 | Tab-separated terrain-modifier records |
| `.MLB` | 213 | Tab-separated map labels: id, text |
| `.UDT` | 213+2 | Tab-separated unit rosters (~34 columns: ids, names, command structure, stats, strengths) |
| `.LDR` | 213+2 | Tab-separated leader records (~18 columns: id, name, unit, stats) |
| `.ORG` | 213+2 | CSV org-chart records |
| `.FTD` | 213+17 | Free-text battle briefings (CRLF/CR mixed line endings) |
| `.OVW` | 213+2 | **PCX 3.0 images** (8-bit) — overview maps; the only new binary decoder needed |
| `.CMP` | 17 | Key=value campaign metadata |
| `.BTL` | 17 | Tab-separated battle-outcome branching table **with header row** |
| `.MRT` | 21 | **IFF PBM images** — already parsed by Stage 1's `loadLbm` (campaign map art) |
| `CAMPAIGN/*.TXT`, `.CPS` | 17 / 2 | Empty placeholder files — parse as empty, no decoder |
| `Data.dat` | 1 | INI (campaign/battle IDs and description strings) |
| `SPREAD/*.TXT` | 13 | Tab-separated **game-rule tables with header rows** (ranks, branches, weapons, …) |

**Resolved fears from the parent spec:** sprites and fonts are ordinary LBM
sheets in `PICS/` (`FONTS.LBM`, `FONT5.LBM`, `HEX1–18`, `NHEX*`, masks, unit
art) — already decodable by Stage 1. There is no custom sprite container.

**Out of scope:**
- `Mouse.clk` — measured to be a playtest click log, not game data. Ignored.
- Sprite-sheet **cell layouts** (which rectangle is which unit/tile) — encoded
  in game code, not data; Stage 3 (Ghidra) recovers them for Stage 5 rendering.
- Semantics that only decompilation can prove — recorded as named unknowns with
  observed ranges; Stage 3 closes them.

## Evidence sources for semantics

1. **Sierra's own editing docs shipped on the CD** — `Read_Scn.wri`,
   `Read_Map.wri`, `Read_Arm.wri` describe the domain model: unit hierarchy
   (Corps→Division→Brigade→Regiment), leader stats (influence, organization,
   loyalty, body), unit stats (org, health, quality, exp; orig-men/men;
   turn-available), branches (infantry/cavalry/artillery/navy), weapons/supply,
   map constraints (25×20–100×100 hexes, 200 yd/hex), hex numbering (id =
   column×100 + row convention), supply sources and victory points.
2. **Header rows** where present (`SPREAD/*.TXT`, `.BTL`).
3. **Value analysis across the corpus** (ranges, distinct values, id joins).
4. **Cross-file referential integrity** (manifest targets exist; `MHX` grid
   size matches `MPF`'s `xsize`/`ysize`; unit/leader/org id references resolve).

Every column name in the format docs cites which source justifies it.
Unpinnable columns are named `unknownN` with observed range recorded.

## Architecture

Reader primitives join the existing pure asset layer (`engine/src/assets/`):

- `table.h/.cpp` — generic delimited-text reader: handles CRLF/CR, tab or
  comma delimiters, optional header row, trailing delimiters (the corpus has
  them); quote characters are literal text (no quoting observed in the corpus);
  loud errors carrying file, line, column.
- `ini.h/.cpp` — key=value / `[section]` reader tolerating repeated keys
  (wrapped `description=` lines, `Data.dat`'s repeated `IdOfBattle`), comment
  lines (`;`), CRLF; preserves repeated-key order.
- `pcx.h/.cpp` — PCX 3.0 8-bit decoder (RLE + 768-byte trailing palette) →
  the same indexed-image struct LBM produces. A shared `IndexedImage` type is
  extracted; `LbmImage` becomes an alias so Stage 1 callers are unaffected.

A new library `cwg2_gamedata` (`engine/src/gamedata/`) holds typed records
built on those readers — this is the layer Stages 4–8 consume:

- `scenario.h/.cpp` — `Scenario`: loads an `.NSC`/`.SAV` manifest and all parts
  it names (metadata, map, units, leaders, org, labels, briefing).
- `map.h/.cpp` — `MapData`: `MPF` metadata + `MHX` grid + `TMD` modifiers +
  `MLB` labels; validates grid size against declared dimensions.
- `units.h/.cpp` — `UnitRecord` (typed fields where evidence supports; the
  rest `unknownN`), full-roster load from `.UDT`.
- `leaders.h/.cpp` — `LeaderRecord`, from `.LDR`.
- `org.h/.cpp` — `OrgRecord`, from `.ORG`.
- `campaign.h/.cpp` — `Campaign`: `.CMP` metadata + `.BTL` branching table +
  pointers to `.MRT` art and `.FTD` text.
- `spread.h/.cpp` — the 13 rule tables, each loaded into a typed struct keyed
  by its header row.
- `gamedata_paths.h` — resolves the data-directory layout (scenario dir,
  campaign dir, spread dir) from a root, mirroring `Civilwar.ini`'s path keys.

`cwg2_gamedata` links `cwg2_assets` (PUBLIC) and stays SDL-free like the rest
of the pure layers.

## Deliverables

1. The three reader primitives + PCX decoder, TDD'd with synthetic fixtures in
   the established style (loud-error tests included).
2. `cwg2_gamedata` typed loaders for every format above.
3. **`docs/formats/`** — one Markdown doc per format: structure, column table
   (name, type, meaning, evidence source, observed range), open unknowns. An
   index page lists coverage status.
4. `cwg2tool` grows: `info` handles `.PCX`-bearing `.OVW`, scenario summaries
   via `.NSC`/`.SCF` (name, map size, unit/leader counts), campaign summaries
   via `.CMP`; `view` displays `.OVW` (PCX) images alongside LBM.
5. Corpus tests: every one of the ~2,400 data files parses through its typed
   loader; referential-integrity suite over all 213 scenarios + 17 campaigns +
   2 saves (manifest targets exist and parse; `MHX` size matches `MPF`; unit →
   org and leader → unit references resolve; `BTL` outcome targets name real
   scenarios). Exact file counts are asserted (SCENARIO 213×11; CAMPAIGN 17
   each of CMP/BTL/FTD/TXT plus 21 MRT; SAVEGAME 2×8; SPREAD 13).
6. Analysis notes: column-statistics evidence gathered during reverse
   engineering is recorded in the format docs, not thrown away.

## Error handling

Per the established pattern: loud `std::runtime_error` with file, line/offset,
column, and expected-vs-found. Referential failures name both the referencing
and referenced file. `cwg2tool` exits nonzero with the parser's message.

## Testing

- TDD with synthetic fixtures for the reader primitives and PCX decoder.
- Corpus + referential-integrity tests as above (extends `corpus_test.cpp`
  pattern; may split into `corpus_gamedata_test.cpp` to keep files focused).
- Stage 1 carryover folded in where the relevant code is touched: sized
  `f.read` replacing byte-at-a-time reads (shared file-slurp helper for all
  loaders), shared RGBA-packing helper, error-label convention (full path),
  duplicate-CMAP guard.

## Risks

- **`MHX` per-hex encoding** is the densest unknown (multi-value comma fields
  inside tab fields). Mitigation: it's self-consistent across 215 files, grid
  dims are declared in `MPF`, and terrain tile ids should correlate with the
  `HEX*/NHEX*` tile sheets; whatever resists analysis becomes a named unknown
  for Stage 3.
- **`.WRI` extraction** — the editing docs are Windows Write files; we read
  them via `strings`-level extraction for evidence, not as a parsed format.
- **Shipped saves are only 2 files** — save-format coverage is thin until the
  Wine oracle or our own engine can generate more; noted, not blocking.
