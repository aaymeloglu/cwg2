# SPREAD/*.TXT — Rule Tables

**Corpus:** 13 files in `SPREAD/`. Tab-separated; 11 of 13 have a real header row (`SpreadTable::header`) with case-insensitive name-based cell access; `TERRMOD.TXT` is headerless (see below).
**Loader:** `cwg2::loadSpreadTable` / `parseSpreadTable` (`engine/src/gamedata/spread.cpp`), returning `SpreadTable` (`engine/src/gamedata/spread.h`).

## Shapes

Counting method: **Cols** is the header row's field count and **Rows** the data-row count, both as parsed by `parseTable` + `SpreadTable` — blank lines dropped, one trailing tab absorbed per row (see the trailing-tab note below), first parsed row consumed as the header, all remaining rows counted as data. Re-measured directly against the shipped files with a byte-exact `parseTable` reimplementation, 2026-07-05 (correcting earlier row counts for TERRFX/TILEINFO/TRANSFX/TURNTIME/CAMPAIGN/WEAPON that had been transcribed from a different, unstated count).

| File | Cols | Rows | Structural note |
|---|---|---|---|
| `BRANCH.TXT` | 30 | 4 | Branch id (1001-1004), name, 4 name suffixes (Corps/Div/Bde/Reg per branch), then 24 columns of per-echelon (Corps/Div/Brig/Reg) × per-side (Union/Confed) × (max/target/min) rank thresholds |
| `CAMPAIGN.TXT` | 11 | 16 | Same 11-column shape as `.BTL` (btl.md) — `Current Battle` + 5 outcome (`next`,`text`) pairs; a shared rule-table analogue rather than a per-campaign file. Of the 16 data rows, 3 are `#BattleN` comment rows and 13 are real branching rows |
| `MUSIC.TXT` | 2 | 40 | **Not real tabular data** — a semicolon-commented cue-sheet listing screen names to track numbers (`;\tCredits/Main Menu = 0\t...`), parsed as a table only incidentally |
| `RANK.TXT` | 2 | 13 | `Rank ID` (1001-1013), `Name` — joined by `.LDR`'s `rankId` (ldr.md) |
| `SOUNDFX.TXT` | 2 | 137 | **Not real tabular data** — each row is a single `"Name = id"` text field (e.g. `Infantry = 1001`), not two separate tab-delimited cells |
| `TERRFX.TXT` | 29 | 503 | Terrain-effect rules per `(terrain, formation)` pair: movement/formation-change/attack/flee/entrenchment costs, split by ordered (O-) vs. hidden (H-) variants. **Typed, Stage 6 Task 8**: `gamedata/terrfx.h`'s `TerrFxTable`/`parseTerrFx` — the on-disk source of the original's `gTerrFX` movement-cost table (newterr.c, `re/notes/orders.md` "MP cost"), keyed `(ID, Class, Formation)`. **Promoted columns (Stage 6 Task 8/8.5), each a CONSUMED, dword-per-column read starting at `Move`'s own already-pinned `+0x10`:** `Move` (+0x10, moveCost's own gate), `Form` (+0x14, applyFormationToggle's MP cost), `"Dig In?"`/`Rest` (+0x20/+0x24, applyDigIn/applyRest's own legality gates) — all four independently exercised by a real `rules/` consumer and corpus-shape-checked (Dig In?/Rest boolean-shaped, Form varying, matching the observed formation-toggle MP trajectory). **`Attack`/`Flee` (the intervening +0x18/+0x1c) are POSITIONALLY INFERRED ONLY** — same "one dword per column, same header order" assumption that placed the other four, but NEITHER is read by any `rules/` code, so the offset is unverified by any actual consumer (spec-review fix round flagged this distinction; do not treat Attack/Flee as pinned the way Move/Form/DigIn/Rest are). Note also a live TENSION, not yet resolved: `re/notes/orders.md`'s own pre-existing "MP cost" section describes `state_ComputeHexMoveCost`'s OWN local result-struct field `+0x1c` as "the attack-approach/alternate-mode cost" — a DIFFERENT struct (that function's own transient computation buffer) that HAPPENS to share the `+0x10`/`+0x1c` numeric offsets with this table's own row layout, but was never proven to be the SAME memory shape; whether TERRFX.TXT's own `Flee` column and that struct's `+0x1c` field are the same quantity is open, not assumed. Column 0's own header is a genuine `" ID"` (leading space) — read positionally, not by name (same tolerance `TERRMOD.TXT`'s headerless quirk gets). The hex→`TerrFxRow::id` join (which numeric id(s) a map hex's `TileInfoRow::terrFx` bitmask resolves to) is now **corpus-pinned** via `TRANSFX.TXT` (below) — an earlier pass's name-matching heuristic table is deleted. Two-tier resolution (round-2 correction, `terrFxIdsForMask`'s own citation): a hex whose FULL combined mask matches a `TRANSFX.TXT` row directly (a plain single-bit terrain, or one of 52 real multi-bit bridge/ford combos) resolves to that ONE id; only an unmatched/no-bridge combo falls back to per-bit decomposition + summing every resolved id's own `Move` value (see `rules/movement.cpp`'s own citation on the accumulation evidence) |
| `TERRMOD.TXT` | 5 | 72 (all data — headerless, so `SpreadTable` misreports 71 + a fake header; see below) | **Headerless** — see below |
| `TILEINFO.TXT` | 16 | 1317 | Per-tile-graphic id (1-1989), terrain-effect id, description, atlas page/X/Y, and adjacency-pattern fields (`Road pat`, `Coast`, `Stream`, `Rail`, `Wall`, `Fort`, `Rocky Knoll`) — joined by `.MHX`'s `tileId` and `list3` (mhx.md) (dedicated doc: tileinfo.md, Stage 3) |
| `TRANSFX.TXT` | 7 | 309 | Terrain-transition/overlay graphics: `TerrFX ID`, `Index`, `Graphic id`, `LOS Block?`, `Name`, (blank), `Comment`. **Typed, Stage 6 Task 8 spec-review fix round**: `gamedata/terrfx.h`'s `TransFxTable`/`parseTransFx` -- this table, NOT a name-matching heuristic, is the real on-disk join the original's own bitmask->TERRFX-id resolution (`FUN_00414700`/`FUN_004df580`, a binary search this table's own `loader_ReadTransFx` `00413550` builds) performs. Column 0 (`TerrFX ID`) is the raw lookup key: for the 20 rows where it's a single bit (a power of two, matching `TileInfoRow::terrFx`'s own domain), column 1 (`Index`) is the corresponding `TERRFX.TXT` numeric id (verified corpus-wide: all 20 non-zero, all distinct, 1-20). Of the other 289 multi-bit combo rows, **52 ALSO carry a nonzero Index** (round-2 correction -- the earlier "combo rows are never a valid direct id" claim was wrong): these are real bridge/ford combinations (e.g. raw=577 "Grass/River/Major Road" -> Index 22 "Maj Rd Bridge"; raw=328 "Swamp/River/Road" -> Index 21 "Road Bridge") the original resolves DIRECTLY, without decomposition -- 4 real BULL1 hexes hit this path. The remaining 237 combo rows keep Index==0 (not a valid direct id; `terrFxIdsForMask` falls through to per-bit decomposition for those) |
| `TURNTIME.TXT` | 2 | 28 (+1 data row consumed as the fake header — 29 real rows) | Clock-time → turn-skip lookup (see scf.md's `ftime`/`ltime` discussion) — first row (`3:00`,`1`) is real data, not a header, but `SpreadTable` treats it positionally as the header since the format is a simple 2-column lookup with no name-based access needed |
| `UNITTYPE.TXT` | 15 | 16 | Unit-type id (1001-1012, 2001-2004), description, class, MP, stacking, graphic id, weapon-capable flag, side, branch, and combat-modifier flags — joined by `.UDT` field 4 and `.ORG` field 3, both re-identified Stage 3 as `unitTypeId` (the resolved echelon-id finding, org.md/udt.md), and by `.UDT`'s `movePoints` refresh (udt.md field 15) |
| `VIDEO.TXT` | 11 | 328 | Each row is one long semicolon-prefixed quoted comment describing a cutscene-trigger rule (e.g. duel/casualty sequencing), not structured columns |
| `WEAPON.TXT` | 38 | 330 (182 begin with a numeric weapon id — 170 distinct ids; the rest are `;`-prefixed comment rows and alternate/section rows) | Weapon id, side, unit-type (joins `UNITTYPE.TXT`), name/nickname, combat stats, full-supply rating, availability-by-year (1861-1865), range, and 16 columns of ranged-artillery accuracy-by-range-band — joined by `.UDT`/`.ORG`'s `weaponId` (udt.md, org.md) |

## The double-trailing-tab quirk (`MUSIC`, `SOUNDFX`, `TERRMOD`, `VIDEO`)

Four files' first row ends with a **genuine double trailing tab** in the shipped bytes. `parseTable`'s convention absorbs exactly one trailing tab as the row terminator (see `engine/src/assets/table.h`), so these four files' *parsed* column count is one less than a naive raw-tab-count of the first line would suggest. This isn't a bug in any of the four cases — `MUSIC.TXT`/`SOUNDFX.TXT` are commented rule listings, not header+data tables at all; `TERRMOD.TXT` has no header row (every row is data); `VIDEO.TXT`'s "row" is one long quoted comment. None of the four rely on `SpreadTable`'s name-based column access in practice.

## `TERRMOD.TXT` is headerless

Unlike the other 12 files, `TERRMOD.TXT`'s first row is ordinary numeric data (`0\t0\t0\t0\t0`), not column names — every row is a plain 5-integer data row. `SpreadTable::header` therefore holds that first data row rather than real header names; consumers of `TERRMOD.TXT` should use `parseTable` directly and index positionally, not `SpreadTable::cell(row, name)` (documented in `engine/src/gamedata/spread.h`). This table's relationship to the per-scenario `.TMD` terrain-modifier files (same 5-column shape) was investigated (tmd.md) but no join was established this stage.

## `UNITTYPE.TXT` in-memory record offsets (Stage 5 Task 2)

`loader_ReadUnitTypeTable` (`Cwg2.exe` `00406df0`) parses each row into a fixed
100-byte (`0x64`) `g_UnitTypeTable` record (id at `+0`, description string from
`+4`, then one dword per remaining column starting at `+0x2c`). Two columns
are load-bearing for the Stage 5 unit-sprite lane (re/notes/unitgfx.md Q1/Q2,
gap 1): column 5 (`graphic id`) lands at record `+0x38` — this is
`sprite_SelectUnitCell`'s (`004d9740`) unit gfx-class selector — and column 2
(`class`) lands at record `+0x2c` — this indexes the strength-tier threshold
table (`DAT_005073e0`) consumed by `sprite_UnitStrengthTier` (`004d9880`).
Column 13 (one of the `combat-modifier flags`, record `+0x5c`) gates whether a
unit type has strength-tier art variants at all (0 = no tiers). Full column
offset map (dword index × 4 relative to record start, `+0` = id): col2 `+0x2c`,
col3 `+0x30`, col4 `+0x34`, col5 (`graphic id`) `+0x38`, col6
(`weapon-capable flag`) `+0x3c`, col7 (`side`) `+0x40`, col8 (`branch`) `+0x44`,
col9 `+0x4c` (col skips `+0x48`, unused/reserved), col10 `+0x50`, col11
`+0x54`, col12 `+0x58`, col13 `+0x5c`, col14 `+0x60`.

## `CAMPAIGN/*.TXT` and `SAVEGAME/*.CPS` are (almost always) empty

Not `SPREAD/` files, but adjacent placeholder-format facts recorded here for completeness: the 17 `CAMPAIGN/*.TXT` `End_battle_text` targets are empty in 16 of 17 cases (the one exception, `63_TENN.TXT`, is documented in cmp.md), and both shipped `SAVEGAME/*.CPS` campaign-summary files are unconditionally empty (sav.md).

**Status:** parsed ✓ for all 13 files; semantics: full for `BRANCH`, `RANK`, `UNITTYPE`, `WEAPON` (all corpus-joined this stage), `TILEINFO`/`TRANSFX`/`TERRFX` (column meanings read directly off their own header rows), `CAMPAIGN.TXT` (shares `.BTL`'s well-understood shape); structural-only for `MUSIC`/`SOUNDFX`/`VIDEO` (not real tabular data) and `TERRMOD`/`TURNTIME` (headerless/positional).
