# .ORG — Command-Structure Chart

**Corpus:** 215 files (213 in `SCENARIO/` + 2 in `SAVEGAME/`). Tab-separated, CRLF, trailing tab per row, 25 canonical fields; field 19 is a comma sub-list.
**Loader:** `cwg2::loadOrgs` / `parseOrgs` (`engine/src/gamedata/roster.cpp`), returning `std::vector<OrgRecord>` (`engine/src/gamedata/roster.h`). One row = one command-structure node (Corps/Division/Brigade HQ).

| Field | Name | Type | Meaning | Evidence |
|---|---|---|---|---|
| 0 | `id` | int | this node's own id (range 1000-70739 corpus-wide — wider than a single scenario's space; carries over across a campaign series like `.LDR` ids) | referenced by `.UDT` fields 1 (`orgNodeId`) and 22 (`attachedOrgId`), `.LDR` field 12, and this table's own fields 15-17 (command chain) — corrected Stage 3; `.UDT` field 4 and this table's field 3 turned out to be `UNITTYPE.TXT` references, see below |
| 1 | `name` | string | node display name | e.g. "Potomac Army" |
| 2 | `u2` | string | command-structure path string, same convention as `.UDT` field 3 | e.g. "bull1st Corps" |
| 3 | `unitTypeId` | int | **re-identified Stage 3 (was `parentOrgId`).** This node's **`SPREAD/UNITTYPE.TXT` id** (type/echelon code) — not a parent reference; the actual command-chain ancestors are fields 15-17 | engine resolves field 3 **only** against `g_UnitTypeTable` (`00408b70`: raw @+0x54, resolved index @+0x58). Corpus re-check 2026-07-06: **234,923/234,923 values ⊆ the 16-value UNITTYPE id set** — see "the echelon-id finding — resolved," below |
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
| 15 | `corpsOrgId` | int | **re-identified Stage 3 (was a leader-successor candidate).** The node's **corps-level ancestor org id** — fields 15/16/17 are the command chain (self-inclusive at the node's own echelon: `2FRED1` org 10077 "13th GA Reg" has f15→"2nd Corps", f16→"Early's Division", f17→"Gordon's Bde"; org 10076 "Gordon's Bde" has f17→itself) | engine joins fields 15/16/17 against **org** ids (`00408b70`: raw @+0x90/+0x98/+0xa0, resolved org indices @+0x94/+0x9c/+0xa4). Corpus re-join 2026-07-06: **234,923/234,923 (100%)** resolve against the sibling `.ORG` — the Stage 2 76-87% `.LDR` fits were the org/leader id-space overlap (udt.md, "the id-overlap trap") |
| 16 | `divisionOrgId` | int | **re-identified Stage 3.** Division-level ancestor org id (`99999` = none, e.g. for corps-level nodes) | same join as field 15; corpus re-join 2026-07-06: **230,189/230,189 non-sentinel (100%)** resolve against the sibling `.ORG` |
| 17 | `brigadeOrgId` | int | **re-identified Stage 3.** Brigade-level ancestor org id (`99999` = none) | same join as field 15; corpus re-join 2026-07-06: **219,090/219,173 non-sentinel (99.96%)** resolve against the sibling `.ORG` (83 exceptions corpus-wide — the residue, not the rule) |
| 18 | `u18` | int | leader reference, nearly identical to field 5 | equals field 5 (`leaderId`) in 234,911 of 234,923 rows (99.995%); differs in exactly 12 rows (11 in `TUTOR2.ORG`, 1 in `PEACH4H.ORG`). Stage 3: the engine **does** join field 18 against leader ids, independently of field 5 (`00408b70`: raw @+0xa8, resolved leader index @+0xac, same leader-marking side effects as field 5) — corpus re-join 2026-07-06: 234,923/234,923 (100%) resolve against the sibling `.LDR`. A second live leader slot (plausibly current vs. native commander), semantics of the 12-row divergence still open |
| 19 | `leaderPool` | `int[4]` | **pinned this stage.** comma sub-list, leader pool — every non-`99999` entry joins sibling `.LDR` | see "leader pool," below |
| 20 | `orgLevel` | int | **pinned Stage 3 (original symbol `org_level`).** The node's echelon level, 0-3; **2 = BRIGADE** is proven by assert, 0/1/3 = Corps/Division/Regiment inferred from the game's four-level hierarchy (Read_Arm.wri) and field 15-17 structure | assert string `"gOrgTable[brignum].org_level==BRIGADE"` (`004fb980`, database.c) guards reads of org record **+0xd4** — exactly this field's slot — against the constant 2 (`004acd40`, `004ae0a0`, `004dc950`) |
| 21 | `u21` | int | unknown | range 0-99, 50 distinct |
| 22 | `u22` | int | unknown | range ±2,106,589,168, 140 distinct — large-magnitude, not id-shaped |
| 23 | `u23` | int (always 0) | unknown, unused in shipped data | always `0` |
| 24 | `u24` | int | unknown flag | {0,1} |

## Pinned this stage: `parentOrgId`, `weaponId`, `leaderId`, `leaderPool`

All four are exact, corpus-wide, per-row referential-integrity checks in `engine/tests/corpus_gamedata_test.cpp` ("corpus: UDT/LDR/ORG parse; unit references resolve"). `weaponId` and `leaderId` mirror the same joins already pinned on `.UDT`/`.LDR`; `parentOrgId` and `leaderPool` are new findings this stage, detailed below. (Stage 3 note: `parentOrgId` was since **re-identified as `unitTypeId`** — the Stage 2 join was correct as a value-domain fact but the field is not a parent reference; see the field-3 table row and "the echelon-id finding — resolved" below. The section header keeps the Stage 2 name as the historical record.)

### The echelon-id finding — resolved (Stage 3)

Stage 2 measured field 3 resolving per row to **either** a sibling `.ORG` id (88,762 of 234,923, 37.8%) **or** one of exactly {1001-1012, 2001-2004} = `SPREAD/UNITTYPE.TXT`'s id column — zero rows to neither — and hypothesized "engine-side placeholder parent codes for top-level command nodes."

**Answer (from `Cwg2.exe` `00408b70`, the roster resolver):** field 3 is not a parent reference at all — it is simply the org node's **unit-type (echelon) id**. The resolver linear-searches field 3's raw id against `g_UnitTypeTable` **only** (a direct id match over the loaded `UNITTYPE.TXT` rows, count `007d0d08` — no constant table, no fallback org search, no special-casing of any sentinel), and stores the matched array index at record +0x58. Re-measured 2026-07-06: **all 234,923 field-3 values corpus-wide are in the 16-value UNITTYPE id set**, so nothing is ever left unresolved. Stage 2's "37.8% resolve to a sibling `.ORG`" bucket was the id-overlap accident — many `.ORG` files define nodes with ids 1001..2004, so small type ids also matched org rows when the join was tried in the wrong order (see udt.md, "the id-overlap trap"). The actual parent/command-chain linkage lives in fields **15/16/17** (corps/division/brigade ancestor org ids, resolved against `g_OrgTable` in the same function), and the `.UDT` side of the same question resolves identically (udt.md field 4 = `unitTypeId`). The `99999` "echelon sentinel" flagged for this lead in Task 10 turns out to belong to the *resolved-index* slots the resolver initializes (e.g. org +0xd0 attached-unit back-ref), not to field 3's value domain.

### Leader pool (field 19) — and a corpus-wide quoting quirk

Every list is exactly 4 comma-separated integers (verified with the fixed quote-stripping parser: all 234,923 rows, 939,692 entries total). Excluding the `99999` "none" sentinel (872,354 entries, 92.8%), **100% of the remaining 67,338 entries resolve to a sibling `.LDR` id, zero exceptions** — the cleanest join found this stage. (Corrected 2026-07-05: an earlier scratch count predated `parseLeaderPool`'s quote handling and silently dropped one parseable entry per quoted row — its 149,921-entry shortfall matched the quoted-row count exactly.) Read_Arm.wri: "Select a unit and click the Pool button to create or assign up to three leaders to a unit pool" (four slots are stored; the fourth may be a reserved/unused slot, or "up to three" undercounts by one in the doc — not resolved).

**Corpus discovery:** in 149,921 of 234,923 rows (63.8%, spanning 117 of 215 files, e.g. `2VICKS1.ORG`), the entire field-19 sub-list is wrapped in a **literal leading and trailing `"` character** — e.g. `"20008,99999,99999,99999,"` instead of the bare `20008,99999,99999,99999,` seen in the other 85,002 rows. This is always both-or-neither per row (never a partial quote) and was not previously documented. No other tabular format or field in the corpus shows this pattern. The likely explanation is an artifact of a tool in the original data pipeline that auto-quotes comma-containing fields (as spreadsheet CSV export commonly does) being run against some but not all of the shipped `.ORG` files; not investigated further. The loader strips a single matching leading/trailing quote pair before splitting the list (`engine/src/gamedata/roster.cpp`, `parseLeaderPool`) — this is the same "load-bearing local special-case, not a generic reader change" approach used for `.MLB`'s embedded-CRLF empty-label pattern (mlb.md).

## Unresolved leads

- Fields 15-17 — **resolved Stage 3** (were "leader-successor candidates"): the engine joins all three against **org** ids; they are the node's corps/division/brigade ancestor chain (see the table rows above). The 76-87% `.LDR` fits were the id-overlap artifact.
- Field 18 — engine-confirmed as a second live **leader** slot (joined against `.LDR` at `00408b70` with the same marking side effects as field 5); the meaning of its 12-row divergence from field 5 (current vs. native commander?) remains open.
- Fields 6-10: a five-column stat cluster parallel to `.UDT`'s and `.LDR`'s, with no rule table to pin against — still open.
- Field 17's 83 corpus-wide non-resolving rows (0.04%) — uncharacterized residue.

**Status:** parsed ✓, semantics: substantially pinned — 11 of 25 fields identified with code evidence (`id`, `name`, `unitTypeId` (f3), `weaponId`, `leaderId`, `corpsOrgId`/`divisionOrgId`/`brigadeOrgId` (f15-17), `u18` (leader slot, exact role open), `leaderPool`, `orgLevel` (f20)); the stat cluster and the remainder are ranged-but-unidentified. The port's `OrgRecord::parentOrgId` name (field 3) no longer matches the code-correct semantics (`unitTypeId`) — a port-side rename is a follow-up.
