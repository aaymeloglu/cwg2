# .ORG — Command-Structure Chart

**Corpus:** 215 files (213 in `SCENARIO/` + 2 in `SAVEGAME/`). Tab-separated, CRLF, trailing tab per row, 25 canonical fields; field 19 is a comma sub-list.
**Loader:** `cwg2::loadOrgs` / `parseOrgs` (`engine/src/gamedata/roster.cpp`), returning `std::vector<OrgRecord>` (`engine/src/gamedata/roster.h`). One row = one command-structure node (Corps/Division/Brigade HQ).

| Field | Name | Type | Meaning | Evidence |
|---|---|---|---|---|
| 0 | `id` | int | this node's own id (range 1000-70739 corpus-wide — wider than a single scenario's space; carries over across a campaign series like `.LDR` ids) | referenced by `.UDT` field 4, `.LDR` field 12, and this table's own field 3 |
| 1 | `name` | string | node display name | e.g. "Potomac Army" |
| 2 | `u2` | string | command-structure path string, same convention as `.UDT` field 3 | e.g. "bull1st Corps" |
| 3 | `parentOrgId` | int | **pinned this stage.** this node's parent: joins a sibling `.ORG` id, or one of `SPREAD/UNITTYPE.TXT`'s 16 ids | see "the echelon-id finding," below |
| 4 | `weaponId` | int | **pinned this stage.** joins `SPREAD/WEAPON.TXT`'s id column | **verified**: 234,914 of 234,923 rows (99.996%); the 9 exceptions are all weapon id `152` in `TUTOR1.ORG`, which `WEAPON.TXT` doesn't define |
| 5 | `leaderId` | int | **pinned this stage.** joins sibling `.LDR` id, unconditionally (never the `99999` sentinel — every org node has a leader) | **verified**: 234,923 of 234,923 rows (100%), zero exceptions, zero sentinel use |
| 6 | `u6` | int | unknown, stat-cluster candidate | range 28-99, 62 distinct |
| 7 | `u7` | int | unknown, stat-cluster candidate | range 28-99, 62 distinct |
| 8 | `u8` | int | unknown, narrow — candidate "body"-like stat | range 85-99, only 3 distinct values |
| 9 | `u9` | int | unknown, stat-cluster candidate | range 32-99, 50 distinct |
| 10 | `u10` | int | unknown, stat-cluster candidate | range 32-99, 44 distinct |
| 11 | `u11` | int | unknown | range 6-14, 7 distinct |
| 12 | `u12` | int | unknown flag | {0,1} |
| 13 | `u13` | int | unknown, candidate men (current strength, aggregated) | range 0-5752, 2,047 distinct — same range as `.UDT`'s `men`/`origMen` |
| 14 | `u14` | int | unknown, candidate origMen | range 0-5752, 2,045 distinct |
| 15 | `u15` | int | unknown, candidate leader-successor reference | joins sibling `.LDR` in 179,457 of 234,923 rows (76.4%), never the `99999` sentinel; 55,466 (23.6%) don't resolve — not clean enough to pin |
| 16 | `u16` | int | unknown, candidate leader-successor reference | 4,734 sentinel (2.0%), 204,531 resolve to `.LDR` (87.1%), 25,658 (10.9%) don't — not clean enough to pin |
| 17 | `u17` | int | unknown, candidate leader-successor reference | 15,750 sentinel (6.7%), 200,669 resolve to `.LDR` (85.4%), 30 resolve to `.UDT`, 18,474 (7.9%) don't — not clean enough to pin |
| 18 | `u18` | int | unknown, nearly identical to field 5 | equals field 5 (`leaderId`) in 234,911 of 234,923 rows (99.995%); differs in exactly 12 rows (11 in `TUTOR2.ORG`, 1 in `PEACH4H.ORG`) — plausibly a "native"/creation-time leader id vs. the current one, or a near-duplicate; not corroborated further |
| 19 | `leaderPool` | `int[4]` | **pinned this stage.** comma sub-list, leader pool — every non-`99999` entry joins sibling `.LDR` | see "leader pool," below |
| 20 | `u20` | int | unknown | range 0-3, 4 distinct |
| 21 | `u21` | int | unknown | range 0-99, 50 distinct |
| 22 | `u22` | int | unknown | range ±2,106,589,168, 140 distinct — large-magnitude, not id-shaped |
| 23 | `u23` | int (always 0) | unknown, unused in shipped data | always `0` |
| 24 | `u24` | int | unknown flag | {0,1} |

## Pinned this stage: `parentOrgId`, `weaponId`, `leaderId`, `leaderPool`

All four are exact, corpus-wide, per-row referential-integrity checks in `engine/tests/corpus_gamedata_test.cpp` ("corpus: UDT/LDR/ORG parse; unit references resolve"). `weaponId` and `leaderId` mirror the same joins already pinned on `.UDT`/`.LDR`; `parentOrgId` and `leaderPool` are new findings this stage, detailed below.

### The echelon-id finding (feeds the `.UDT`/`.ORG` campaign-carryover open question)

`.ORG`'s own field 3 (`parentOrgId`) resolves per row to **either** a sibling `.ORG` id (88,762 of 234,923, 37.8%) **or** one of exactly {1001-1012, 2001, 2002, 2003, 2004} — **zero rows resolve to neither.** This 16-value set is **exactly** `SPREAD/UNITTYPE.TXT`'s id column (146,116 rows at the 15 values already known from `.UDT`'s `parentOrgId` gap, plus 45 rows at `2004`, which is `UNITTYPE.TXT`'s "Naval HQ" entry and does not appear in `.UDT`'s own `parentOrgId` gap).

This sharpens the campaign-series echelon-id finding recorded in udt.md: the closed set of ids that never materialize as real `.ORG` records is not an arbitrary magic-number set — it is **precisely the unit-type id space**, one echelon code per branch/HQ-type (Infantry 1001, Cavalry 1002, Artillery 1003, Navy 1004, ..., Infantry HQ 2001, Cavalry HQ 2002, Artillery HQ 2003, Naval HQ 2004). The leading hypothesis is unchanged from udt.md — these are engine-side placeholder parent codes for top-level command nodes, not real org records — but the exact match against `UNITTYPE.TXT`'s id column (rather than a coincidental overlap) is new, stronger evidence, and a concrete lead for Stage 3 (Ghidra): look for a comparison against a small constant table shaped like `UNITTYPE.TXT`'s ids at the point the engine resolves an org node's parent.

### Leader pool (field 19) — and a corpus-wide quoting quirk

Every list is exactly 4 comma-separated integers (verified with the fixed quote-stripping parser: all 234,923 rows, 939,692 entries total). Excluding the `99999` "none" sentinel (872,354 entries, 92.8%), **100% of the remaining 67,338 entries resolve to a sibling `.LDR` id, zero exceptions** — the cleanest join found this stage. (Corrected 2026-07-05: an earlier scratch count predated `parseLeaderPool`'s quote handling and silently dropped one parseable entry per quoted row — its 149,921-entry shortfall matched the quoted-row count exactly.) Read_Arm.wri: "Select a unit and click the Pool button to create or assign up to three leaders to a unit pool" (four slots are stored; the fourth may be a reserved/unused slot, or "up to three" undercounts by one in the doc — not resolved).

**Corpus discovery:** in 149,921 of 234,923 rows (63.8%, spanning 117 of 215 files, e.g. `2VICKS1.ORG`), the entire field-19 sub-list is wrapped in a **literal leading and trailing `"` character** — e.g. `"20008,99999,99999,99999,"` instead of the bare `20008,99999,99999,99999,` seen in the other 85,002 rows. This is always both-or-neither per row (never a partial quote) and was not previously documented. No other tabular format or field in the corpus shows this pattern. The likely explanation is an artifact of a tool in the original data pipeline that auto-quotes comma-containing fields (as spreadsheet CSV export commonly does) being run against some but not all of the shipped `.ORG` files; not investigated further. The loader strips a single matching leading/trailing quote pair before splitting the list (`engine/src/gamedata/roster.cpp`, `parseLeaderPool`) — this is the same "load-bearing local special-case, not a generic reader change" approach used for `.MLB`'s embedded-CRLF empty-label pattern (mlb.md).

## Unresolved leads

- Fields 15-17: all three lean heavily toward resolving as sibling `.LDR` ids (76-87%) but none reaches the clean 100%/sentinel-only pattern of fields 5 or 19 — plausibly successor-leader or rank-order references that sometimes point outside the file (same carryover story as elsewhere), not conclusively characterized.
- Field 18 nearly duplicates field 5 (99.995% identical) — the 12-row divergence is too small a sample to characterize confidently.
- Fields 6-10: a five-column stat cluster parallel to `.UDT`'s and `.LDR`'s, with no rule table to pin against.

**Status:** parsed ✓, semantics: partial (6 of 25 fields pinned: `id`, `name`, `parentOrgId`, `weaponId`, `leaderId`, `leaderPool`; several strong-but-imperfect leader-reference leads (fields 15-18) are documented but unpinned; the remainder are ranged-but-unidentified).
