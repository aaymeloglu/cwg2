# .MHX — Map Hex Grid

**Corpus:** 215 files (213 in `SCENARIO/` + 2 in `SAVEGAME/`). Tab-separated, CRLF, trailing tab per row, 21 canonical fields (measured uniform across all 215 files). Fields 3, 8, 10, 18 embed comma sub-lists inside the tab field.
**Loader:** `cwg2::loadMapHexes` / `parseMapHexes` (`engine/src/gamedata/map.cpp`), returning `std::vector<MapHex>` (`engine/src/gamedata/map.h`).

Row count = `xsize × ysize` from the matching `.MPF` (verified corpus-wide for all 213 scenario `.MHX`/`.MPF` pairs; the 2 save-directory `.MHX` have no sibling `.MPF` — the save's `.MPF` reference in its `.SAV` manifest points back at the original scenario's shared file, see sav.md).

| Field | Name | Type | Meaning | Evidence |
|---|---|---|---|---|
| 0 | `hexId` | int | this hex's id | **verified**: `hexId == column×100 + row` for every one of 615,462 hexes across all 213 scenario files, using each file's own `.MPF` `xsize`/`ysize` and column-major storage order (index `i` → `column = i / ysize`, `row = i % ysize`). Read_Map.wri: "the top left hex is number 0. The second column is number 100 ... the top row is number 0." Zero exceptions. |
| 1 | `tileId` | int | terrain tile graphic/type id | **verified**: every one of 616,912 values (215 files) ⊆ `SPREAD/TILEINFO.TXT`'s id column (1..1989, 1311 distinct ids) |
| 2 | `u2` | int | unknown | range 1–540673, 96 distinct; no join tested resolves it |
| 3 | `list3` | `int[4]` | **overlay tile ids** (up to 4; comma sub-list, always exactly 4 elements) | **verified**: 89.4% sentinel (99999); of the remaining 262,289 non-sentinel entries, **100%** ⊆ `SPREAD/TILEINFO.TXT` ids (range 420–1989, 522 distinct). Stage 2 read them as alternate/hidden tile ids (Read_Map.wri "hidden fords", revealed under some in-game condition) — **resolved Stage 3 (Task 20): drawn as stacked overlay tiles.** The map loader resolves each non-sentinel id to its TILEINFO row (`00412950`) and `render_DrawMapHex` (`00442890`) draws all non-sentinel entries **unconditionally**, every frame, as up to 4 overlay tiles on top of the base tile (render.md Task 20, tileinfo.md) — contradicting the "revealed under some condition" reading |
| 4 | `u4` | int | unknown, bitfield-shaped | up to 7 digits (max `1222101`); string-length distribution spans 1–7 digits (not cleanly bimodal — see fields 11/13/14/15 for a cleaner version of this pattern) |
| 5 | `u5` | int | unknown | range 1–7, 7 distinct |
| 6 | `u6` | int | unknown | range 3–15, 13 distinct |
| 7 | `u7` | int | unknown | range 0–2, 3 distinct |
| 8 | `list8` | `int[2]` | comma sub-list, always exactly 2 elements | 99.6% literal `0`. Hypothesis tested: "TMD row index" — **fails**: the 4,472 non-zero corpus values include negative entries (`-200,-150,-100,-80,-75,...,-15`) and round magnitudes (`25,50,75,100,150,...,400`), which cannot be array indices; this is much better explained as a **signed percentage-style terrain modifier** (matching Read_Scn.wri/Read_Map.wri's "terrain modifiers" vocabulary) than an index into the sibling `.TMD`. Not corroborated against a specific rule table this stage |
| 9 | `u9` | int | unknown, candidate secondary unit/leader reference | 98.8% sentinel (99999); of the 7,575 non-sentinel values, 3,634 resolve to a sibling `.LDR` id and 1,947 to a sibling `.UDT` id (73.7% combined) — not clean enough to pin |
| 10 | `list10` | `int[2]` | comma sub-list, always exactly 2 elements | field is column-major-independent per-hex "occupants." Nonzero/non-sentinel values (26,470 of them) resolve 92.2% to the sibling `.UDT` unit-id set and a further 1.8% to the sibling `.ORG` id set (94.0% combined per-file); the 6.1% residue clusters in campaign-series files (e.g. `2VICKS1.MHX`) and is consistent with the same cross-battle carryover-id phenomenon documented in udt.md/org.md. Read as: **unit(s) placed on this hex** |
| 11 | `u11` | int | unknown, bitfield-shaped | bimodal: literal `0` (496,362×) or exactly 7 digits (120,550×, max `4101000`) — the cleanest example of the "7-digit code, else 0" pattern also seen in fields 13, 14, 15 |
| 12 | `u12` | int | unknown | range 0–1111111, 95 distinct; digit-length spans 1–7 (not cleanly bimodal) |
| 13 | `u13` | int | unknown, bitfield-shaped | bimodal: `0` (543,658×) or exactly 7 digits (73,254×, max `5101000`) |
| 14 | `u14` | int | unknown, bitfield-shaped | bimodal: `0` (605,937×) or exactly 7 digits (10,975×, max `3101000`) |
| 15 | `u15` | int | unknown, bitfield-shaped | bimodal: `0` (615,286×) or exactly 7 digits (1,626×, max `1101000`) |
| 16 | `terrModIdx` | int | **resolved Stage 3 (was `u16`).** Row index (0-71) into the scenario's `.TMD` terrain-modifier table; `99999` = no terrain mod on this hex — the hex→`.TMD` reference tmd.md was missing | `Cwg2.exe` `00413d10` (case 0x10) stores it at hex-record dword 0x25 (`006363d4`); consumers index `g_TerrainMods[value]` (`00436ba0`, `00415680`); the scenario editor's terrain-mod apply stamps the same slot (`004b4f40`). Corpus re-check 2026-07-06: all 12,147 non-sentinel values ∈ [0,71] — an index space, which is why no *id* join could ever resolve it. (Count delta vs. Stage 2's 12,074: both are correct — 12,074 counts the 213 `SCENARIO/` files only; 12,147 is all 215 `.MHX` including the 2 `SAVEGAME/` copies; re-verified 2026-07-06, zero out-of-range in either set) |
| 17 | `u17` | int | unknown | range 0–2000000, 40 distinct; digit-length spans 1–7 (not cleanly bimodal) |
| 18 | `list18` | `int[2]` | comma sub-list, always exactly 2 elements | values are **only ever `0` or `1`** (943 non-zero entries, all literally `1`) — this is a pair of boolean flags, not an index or id list. Hypothesis "TMD row index" technically "matched" for 99.4% of non-zero entries but that is a coincidence of small-integer overlap (any table with ≥2 rows makes index `1` valid); rejected once compared against the true value domain |
| 19 | `u19` | int | unknown | range 0–100000, 2 distinct |
| 20 | `u20` | int | unknown | range 0–3, 3 distinct |

## Bitfield-shaped fields (4, 11, 12, 13, 14, 15, 17)

Several fields take either the literal value `0` or an up-to-7-digit number. Fields 11, 13, 14, 15 show a clean bimodal split (exactly `0` or exactly 7 digits, no in-between lengths) — consistent with a fixed-width, 7-slot per-digit code (one digit per hex side plus one or two reserved/center slots, echoing the hex-adjacency vocabulary in Read_Map.wri: roads, rivers, rail and walls must all connect from hex to hex). Fields 4, 12, 17 have the same maximum width but a wider spread of intermediate lengths, so the "7-digit code" reading is weaker there — they may be ordinary variable-magnitude integers instead. None of the individual digit positions were decoded this stage; recorded as a structural lead for Stage 3.

## Open questions

- Fields 2, 4, 5, 6, 7, 9, 12, 17, 19, 20: unidentified: `u<N>` positional names, ranges recorded above (field 16 resolved Stage 3 as `terrModIdx` — see its row).
- List field 3: **resolved Stage 3 (Task 20)** — the second source is the decompiled renderer: non-sentinel entries are ordinary always-drawn overlay tiles (`00442890`), not conditionally-revealed alternates (see the field-3 row).
- List field 8's negative/round-percentage values strongly suggest a terrain modifier magnitude, but no corpus rule table pins the exact semantics.

**Status:** parsed ✓, semantics: partial (5 of 21 fields pinned: `hexId`, `tileId`, `list3` = overlay tile ids (code-pinned Stage 3, Task 20), `list10`≈unit-placement, `terrModIdx` (field 16, code-pinned Stage 3); `list18` is characterized as a boolean pair but not semantically named; the rest are ranged-but-unidentified or refuted hypotheses recorded for the record).
