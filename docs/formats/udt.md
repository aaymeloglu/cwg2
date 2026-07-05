# .UDT — Unit Roster

**Corpus:** 215 files (213 in `SCENARIO/` + 2 in `SAVEGAME/`). Tab-separated, CRLF, trailing tab per row, 35 canonical fields (some files have a leading blank line, skipped by the reader).
**Loader:** `cwg2::loadUnits` / `parseUnits` (`engine/src/gamedata/roster.cpp`), returning `std::vector<UnitRecord>` (`engine/src/gamedata/roster.h`). One row = one unit (Corps/Division/Brigade/Regiment per Read_Arm.wri's four-level hierarchy).

| Field | Name | Type | Meaning | Evidence |
|---|---|---|---|---|
| 0 | `id` | int | unique unit id (per-scenario; not globally unique — 213 distinct values reused across the corpus, range 1000-2094) | referenced by `.ORG`, `.LDR`, `.MHX` |
| 1 | `leaderId` | int | commanding leader, joins `.LDR` field 0, or `99999` = none | `2FRED1.UDT` unit 1000's `leaderId` 10077 resolves exactly to `2FRED1.LDR` id 10077; corpus-wide: 1,477 of 15,982 rows (9.2%) don't resolve — see "campaign carryover," below |
| 2 | `name` | string | unit display name | e.g. "13th GA Reg" |
| 3 | `commandStructure` | string | "corps/division/brigade" path string | e.g. "2nd/Early's/Gordon's Bde" |
| 4 | `parentOrgId` | int | joins `.ORG` field 0, or one of a closed 15-value set | see "campaign carryover," below |
| 5 | `weaponId` | int | **pinned this stage.** joins `SPREAD/WEAPON.TXT`'s id column | **verified**: 15,982 of 15,982 rows (100%, all 215 files) resolve, zero exceptions |
| 6 | `u6` | int | unknown, candidate secondary reference | range 1000-80006 (1,642 distinct) — overlaps `.LDR`'s own id range exactly, but not corroborated by a join test this stage |
| 7 | `u7` | int | unknown, stat-cluster candidate (org/health/quality/exp per Read_Arm.wri) | range 1-99, 41 distinct |
| 8 | `u8` | int | unknown, stat-cluster candidate | range 1-99, 43 distinct |
| 9 | `u9` | int | unknown, stat-cluster candidate | range 4-99, 24 distinct |
| 10 | `u10` | int | unknown, stat-cluster candidate | range 50-88, 39 distinct |
| 11 | `u11` | int | unknown, stat-cluster candidate | range 51-80, 29 distinct |
| 12 | `u12` | int | unknown, candidate supply/ammunition count | range 1-7854 (3,164 distinct, high cardinality) — see "supply hypothesis," below |
| 13 | `u13` | int | unknown | range 0-64, 49 distinct |
| 14 | `u14` | int | unknown | range 0-14, 12 distinct — branch/unitType join tested, **fails** (see below) |
| 15 | `u15` | int | unknown, strong candidate: current movement points | range 0-21, 11 distinct — see "movement points," below |
| 16 | `u16` | int (always 0) | unknown, unused in shipped data | literal `"000000"` (12,120×) or `"0"` (3,862×) — always zero either way |
| 17 | `u17` | int | unknown, almost always 0 | 15,981 of 15,982 rows are `0`; one row is `2` |
| 18 | `u18` | int | unknown flag | {0,1}, 2 distinct |
| 19 | `u19` | int | unknown flag | {0,1}, 2 distinct |
| 20 | `men` | int | current strength ("Men" per Read_Arm.wri) | range 16-5752 |
| 21 | `origMen` | int | starting strength ("Orig Men" per Read_Arm.wri) | range 16-5752 |
| 22 | `u22` | int | unknown, candidate second/pool leader id | see "pool leader," below |
| 23 | `u23` | int | unknown | 123 distinct, dominated by a handful of large repeated constants per file/context (e.g. `401040261`×1433, `329172`×1163) — not id-shaped |
| 24 | `u24` | int | unknown | range 0-5, 4 distinct |
| 25 | `u25` | int | unknown flag | {0,1} |
| 26 | `u26` | int | unknown | range 0-10, 7 distinct |
| 27 | `u27` | int | unknown, signed modifier | range -100..100, 21 distinct |
| 28 | `u28` | int | unknown | range 0-2, 3 distinct |
| 29 | `u29` | int | unknown flag | {0,1} |
| 30 | `u30` | int | unknown | range 0-2, 3 distinct |
| 31 | `u31` | int (always 0) | unknown, unused in shipped data | always `0` |
| 32 | `u32` | int (always 0) | unknown, unused in shipped data | always `0` |
| 33 | `u33` | int | unknown flag | {0,1} |
| 34 | `u34` | int | unknown, sentinel-heavy | `99999` (12,198×), `0` (3,653×), `10025464` (130×, single constant), `1923` (1×, outlier) |

## Pinned this stage: `weaponId` (field 5)

Corpus-wide join against `SPREAD/WEAPON.TXT`'s id column: **15,982 of 15,982 rows resolve, zero exceptions** across all 215 files (`engine/tests/corpus_gamedata_test.cpp`, `unresolvedUdtWeapon == 0`). This is the cleanest join tested this stage and the only UDT field promoted to a typed struct member (`UnitRecord::weaponId`).

## Hypothesis: cols 7-11 are the "org/health/quality/exp" stat cluster

Read_Arm.wri: "The Org, Health, Quality and Exp windows allow you to determine the starting statistics of the men within the unit." Five candidate columns (7-11) exist for four named stats — one slot is unaccounted for. Ranges (1-99, 1-99, 4-99, 50-88, 51-80) are not the tight "50-99 cluster" the plan hypothesized; only the last two are tightly clustered. No rule table exists to join against for these (they're per-unit authored values, not ids), so this cannot be resolved by a corpus join — recorded as an open identification (positional names retained).

## Hypothesis: col 12 is "supply," joined against `WEAPON.TXT`'s Full Supply — fails as a direct value relationship

`WEAPON.TXT`'s "Full Supply" column ranges only 6-14 (182 weapons). UDT col 12 ranges 1-7854 with no clean relationship to the matched weapon's Full Supply or "oversupply" (Full Supply + 2, per Read_Arm.wri: "may not be set higher than oversupply level (full supply + 2)"): of 15,982 rows, only 9 equal their weapon's Full Supply exactly, 46 are ≤ oversupply, and 15,936 (99.7%) exceed it, often by 100-1000×. Col 12 is not a weapon-supply-rating copy; more likely a running ammunition/supply *quantity* (e.g. scaled by unit strength) rather than the per-weapon *rating* — not corroborated further this stage.

## Hypothesis: cols 14/15 join `BRANCH.TXT`/`UNITTYPE.TXT` ids — refined

Neither column's value domain (col 14: 0-14; col 15: 0-21) overlaps the id domains of `BRANCH.TXT` (1001-1004) or `UNITTYPE.TXT` (1001-1012, 2001-2004), so the plan's original hypothesis (a direct id join) **fails**. A refined test succeeded for col 15: joining `weaponId` (field 5) → `WEAPON.TXT`'s `UnitType` column → `UNITTYPE.TXT`'s `MP` (movement points) column reproduces col 15's value in **15,940 of 15,982 rows (99.7%)**. The 42 exceptions are either `0` (13 rows — plausibly a unit that has exhausted its movement for the turn) or a handful of HQ-type units (`unitTypeId=2004`, Naval HQ, weapon 151/550 — a generic corps-level placeholder weapon) whose stored value (20) exceeds the nominal 18 MP a literal 2004 lookup would predict. This is strong evidence that **col 15 is the unit's current movement points, initialized from its unit type's MP stat** — not pinned to the struct because the join isn't literally 100% and the exception pattern (state-dependent decrement vs. a corps/HQ-specific base) isn't fully characterized. Col 14 shows no comparable relationship (only 3,134 of 15,982, ~20%, coincidental).

## "Campaign carryover": `leaderId`/`parentOrgId` referential gaps

Per-scenario referential integrity: `leaderId` (field 1) should resolve to the sibling `.LDR`; `parentOrgId` (field 4) should resolve to the sibling `.ORG`. Standalone scenarios resolve 100% (e.g. `2FRED1.UDT` unit 1000 → `2FRED1.LDR`/`2FRED1.ORG` exactly). Campaign-series scenarios (Vicksburg, NHOPE, CHICK, ...) reference:

- (a) `parentOrgId` values from a **closed 15-value set** {1001-1012, 2001-2003} that never materializes in the sibling `.ORG` file (checked: none appear in any of NHOPE1-5's five `.ORG` files) — corpus-pinned at exactly **7,181 of 15,982 rows (44.9%)**. This is not a rare exception: of all UDT `parentOrgId` references corpus-wide (none use the `99999` sentinel), 8,801 (55.1%) resolve to the sibling `.ORG` and 7,181 (44.9%) hit this closed set instead, spread across 110 of the 215 files — heavily concentrated in the campaign-series scenarios. This stage's ORG-internal analysis (see org.md) found the *same* set — extended by one value, `2004` — is exactly `SPREAD/UNITTYPE.TXT`'s id column (1001-1012, 2001-2004, 16 values total). The leading hypothesis: these are not real `.ORG` records at all but a small set of **engine-side echelon/type constants** used as a placeholder parent for top-level command nodes (armies, corps-HQ) — a Stage 3 (Ghidra) question. `RANK.TXT` (ids 1001-1013) and `BRANCH.TXT` (ids 1001-1004) were checked as alternative explanations for this id range and found **no clean fit** (wrong count/domain).
- (b) `leaderId` values pointing at senior leaders defined in an earlier battle of the same campaign series (96 distinct ids, mostly ≥10000; matches Read_Arm.wri: "Databases for subsequent battles in a campaign should be built out of the database from the immediately preceding battle") — corpus-pinned at exactly **1,477 of 15,982 rows (9.2%)**.

## Hypothesis: col 22 is a second/pool leader id

Corpus-wide: of 15,982 rows, 12,821 (80.2%) are the `99999` sentinel, 2,798 (17.5%) resolve to the sibling `.LDR`, and 363 (2.3%) don't — but those 363 collapse to just **23 distinct values**, all matching the same campaign-carryover phenomenon documented above (e.g. `2VICKS1.UDT`/`2VICKS2.UDT` both reference id `30402`, `20246`, etc., not present in their own `.LDR` but plausibly from an earlier Vicksburg battle). This is exactly as clean as the already-pinned `leaderId`/`parentOrgId` joins, but was not promoted to a typed field this stage to keep the pinning batch focused on zero-exception joins (`weaponId`, `.LDR`/`.ORG`'s branchId/rankId/leaderId) — a good Stage 3 candidate (`UnitRecord::poolLeaderId`).

**Status:** parsed ✓, semantics: partial (8 of 35 fields pinned: `id`, `leaderId`, `name`, `commandStructure`, `parentOrgId`, `weaponId`, `men`, `origMen`; the "movement points" and "pool leader" leads are documented but not promoted to typed fields; the remainder are ranged-but-unidentified or refuted hypotheses recorded for the record).
