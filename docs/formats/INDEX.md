# Stage 2 File Formats — Index

Evidence-cited documentation for every format loaded by `cwg2_gamedata`/`cwg2_assets`, produced by Stage 2 Task 9's column-semantics analysis. Evidence base: `gamefiles/WIN95/Read_{Scn,Map,Arm}.wri` (extracted text), the full `iso/CWG2DATA/` corpus (~2,400 files), and per-column corpus statistics/joins run against the shipped data (scratch analysis, not committed).

Status legend: **parsed ✓** = the loader handles every corpus file without error. **semantics: full** = every field/column/key is named with evidence. **semantics: partial(N of M)** = N of M columns are identified; the rest are ranged-but-unidentified (still documented — that range/distinct-count *is* the deliverable for those columns). **semantics: structural** = the container format is understood but no/few individual fields are identified.

| Format | Corpus | Doc | Status |
|---|---|---|---|
| `.NSC` | 213 | [nsc.md](nsc.md) | parsed ✓, semantics: full (8/8 keys) |
| `.SCF` | 213 | [scf.md](scf.md) | parsed ✓, semantics: full (22/22 keys; `ftime`/`ltime` resolved Stage 3 as 0-based `TURNTIME.TXT` row indices, `first_player` code-confirmed) |
| `.MPF` | 213 | [mpf.md](mpf.md) | parsed ✓, semantics: full (3/3 keys) |
| `.MHX` | 215 | [mhx.md](mhx.md) | parsed ✓, semantics: partial (5/21 fields; field 16 = `.TMD` row index, code-pinned Stage 3) |
| `.TMD` | 213 | [tmd.md](tmd.md) | parsed ✓, semantics: fully resolved (cols 0-1 mechanism-pinned Stage 3; per-hex reference = `.MHX` field 16; cols 0-4's role inside the terrain-effects bundle code-pinned Stage 10 Task 4, `FUN_00414bc0`) |
| `.MLB` | 213 | [mlb.md](mlb.md) | parsed ✓, semantics: full (2/2 fields) |
| `.UDT` | 215 | [udt.md](udt.md) | parsed ✓, semantics: partial (14/35 fields, code-evidenced Stage 3) |
| `.LDR` | 215 | [ldr.md](ldr.md) | parsed ✓, semantics: partial (10/19 fields; `side`/`health`/`outOfAction` pinned Stage 15) |
| `.ORG` | 215 | [org.md](org.md) | parsed ✓, semantics: partial (11/25 fields, code-evidenced Stage 3) |
| `.FTD` | 230 | [ftd.md](ftd.md) | parsed ✓ (raw text), semantics: structural; engine consumption pinned Stage 3 (raw-blob readers, no field parser by design) |
| `.OVW` | 215 | [ovw.md](ovw.md) | parsed ✓, semantics: full (structural — image format/dims fully characterized) |
| `.CMP` | 17 | [cmp.md](cmp.md) | parsed ✓, semantics: full (11/11 keys) |
| `.BTL` | 17 | [btl.md](btl.md) | parsed ✓, semantics: full (`value` column + `#BattleN` marker semantics code-confirmed Stage 3) |
| `.MRT` | 21 | [mrt.md](mrt.md) | parsed ✓, semantics: full (structural — campaign-overview image) |
| `.SAV`/`.SAF`/`.CPS` | 2 saves | [sav.md](sav.md) | parsed ✓, semantics: full (`.SAV`, `.CPS`); partial (`.SAF` session-state keys enumerated, not exhaustively verified — only 2 samples) |
| `SPREAD/*.TXT` | 13 | [spread.md](spread.md) | parsed ✓, semantics: full (8/13: BRANCH, RANK, UNITTYPE, WEAPON, TILEINFO, TRANSFX, TERRFX, CAMPAIGN); structural (5/13: MUSIC/SOUNDFX/VIDEO are not real tabular data; TERRMOD/TURNTIME headerless) |
| `SPREAD/BRANCH.TXT`, `SPREAD/RANK.TXT` | 1 each | [branch-rank.md](branch-rank.md) | parsed ✓ (typed, Stage 15), semantics: full for the columns the leader chain reads (id, max/min rank slots); the rest kept raw |
| `SPREAD/TILEINFO.TXT` | 1 | [tileinfo.md](tileinfo.md) | parsed ✓, semantics: full (16/16 cols; sprite-cell mapping `(Page*9+X)*8+Y` + load/extract/draw pipeline code-pinned Stage 3, pixel-verified) |
| `Data.dat` | 1 | [data-dat.md](data-dat.md) | parsed ✓ (generic INI), semantics: full for the keys; `.scn` link resolved Stage 3 (binary container), on-disk `.scn` provenance still open |

## Fields/columns newly pinned this stage (Task 9)

> **Stage 3 note (Task 19):** the sections below are the Stage 2 (Task 9) historical record. Stage 3 code tracing (`Cwg2.exe`) has since **superseded specific entries** — where a row below conflicts with a format doc, the format doc is authoritative; superseded rows carry an inline pointer.

Corpus-wide joins verified and promoted to typed struct fields, each with a corpus `CHECK` in `engine/tests/corpus_gamedata_test.cpp`:

| Field | Join | Result |
|---|---|---|
| `UnitRecord::weaponId` (UDT field 5) | → `SPREAD/WEAPON.TXT` id | 15,982/15,982 (100%) |
| `LeaderRecord::branchId` (LDR field 4) | → `SPREAD/BRANCH.TXT` id | 413,027/413,027 (100%) |
| `LeaderRecord::rankId` (LDR field 5) | → `SPREAD/RANK.TXT` id | 413,027/413,027 (100%) |
| `LeaderRecord::commandId` (LDR field 12) | → sibling `.UDT`/`.ORG` id, or `99999` | 411,908/413,027 resolve (99.73%) |
| `OrgRecord::unitTypeId` (ORG field 3; `parentOrgId` before Stage 15) | → sibling `.ORG` id, or `SPREAD/UNITTYPE.TXT` id | 234,923/234,923 (100%) — **re-identified Stage 3:** the field is `unitTypeId`, resolved only against UNITTYPE ids; the `.ORG`-id fits were id-space overlap (see org.md) |
| `OrgRecord::weaponId` (ORG field 4) | → `SPREAD/WEAPON.TXT` id | 234,914/234,923 (99.996%; 9 exceptions all weapon 152 in `TUTOR1.ORG`, undefined in `WEAPON.TXT`) |
| `OrgRecord::leaderId` (ORG field 5) | → sibling `.LDR` id, unconditional | 234,923/234,923 (100%) |
| `OrgRecord::leaderPool` (ORG field 19) | → sibling `.LDR` id, or `99999` | 67,338/67,338 non-sentinel entries (100%) |
| `MapHex::hexId` formula | `hexId == column×100 + row` per-map (using `.MPF` dims) | 615,462/615,462 (100%) |
| `MapHex::tileId` | ⊆ `SPREAD/TILEINFO.TXT` id | 616,912/616,912 (100%) |

## Hypotheses tested this stage — held / failed / partial

| Hypothesis | Outcome |
|---|---|
| UDT cols 7-11 are org/health/quality/exp | partial — 5 candidate columns for 4 named stats, no join test possible (no rule table); ranges don't cleanly cluster as hypothesized |
| UDT col 12 vs. WEAPON.TXT supply | **failed** — no clean value relationship (99.7% exceed the weapon's "oversupply" bound) |
| UDT col 5 → WEAPON.TXT id | **held**, 100% — pinned as `weaponId` |
| UDT cols 14/15 → BRANCH/UNITTYPE id (direct) | **failed** — neither column's domain overlaps those id ranges |
| UDT col 15 → UNITTYPE.TXT MP (via weaponId → WEAPON.UnitType) | **held**, 99.7% (refined hypothesis, not the plan's original) — strong "current movement points" lead, not pinned. **Pinned Stage 3 as `movePoints`** (see udt.md) |
| UDT col 22 = second/pool leader id | **held**, 97.7% (sentinel + resolved); 2.3% match the known campaign-carryover pattern exactly — strong lead, not pinned. **Re-identified Stage 3 as `attachedOrgId`, an org reference** — the leader-id fits were id-space overlap (see udt.md) |
| LDR cols 6-10 = influence/organization/loyalty/body | partial — col 9 identified cleanly as "body" (99.97% literal 99); cols 6-8 narrowed to a 3-column candidate set for the other 3 named stats, no further discrimination possible |
| LDR col 4 = branch id | **held**, 100% — pinned as `branchId` |
| MHX hexId == column×100 + row | **held**, 100%, corpus-wide across all 213 scenario maps using each map's own `.MPF` dims — pins the grid orientation |
| MHX tileId ⊆ TILEINFO ids | **held**, 100% |
| MHX comma-list joins vs. MLB/TMD/unit ids | mixed — field 3 **held** (100% ⊆ TILEINFO, not MLB/TMD/unit as hypothesized); field 8 **failed** as a TMD-row-index (its true domain includes negative/round-percentage values, better read as a modifier magnitude); field 10 **held partially** (94% ⊆ UDT/ORG ids, unit-placement reading); field 18 **failed** as a TMD-row-index (it's a plain boolean pair, the apparent match was small-integer coincidence) |

## New findings beyond the plan's listed hypotheses

- **ORG's own `parentOrgId` (field 3)** resolves 100% to either a sibling `.ORG` id or `SPREAD/UNITTYPE.TXT`'s exact 16-id set — sharpening the `.UDT`/`.LDR` campaign-carryover echelon-id finding from "a closed 15-value set of unknown origin" to "exactly the unit-type id space, extended by one value (`2004`, Naval HQ)." Strong new lead for Stage 3 (Ghidra): look for a comparison against a `UNITTYPE.TXT`-shaped constant table at org-parent resolution. **Resolved Stage 3: no constant table exists** — field 3 is simply the node's unit-type id, resolved against the loaded `UNITTYPE.TXT` rows (`00408b70`); see org.md.
- **ORG field 19's literal-quote wrapping**: 149,921 of 234,923 rows (117 of 215 files) wrap the leader-pool comma sub-list in a literal `"..."` pair, not documented before this stage. Handled locally in `parseLeaderPool` (`engine/src/gamedata/roster.cpp`), not in the generic table reader (no other format shows this pattern).
- **The GETTY2H date anomaly resolved**: `GETTY2H.SCF`'s `fmonth`/`lmonth` (5, i.e. June under the 0-based encoding) is off by one month from its `GETTY1`/`3`/`4`/`5` siblings (6, July) depicting the same three-day battle — an isolated data-entry error in one shipped file, not a different date encoding (independently confirmed via Bull Run and Antietam cross-checks). See scf.md.
- **`.SCF`'s `filename` key is universal, not a one-off "stray" key** as an earlier survey recorded — present in all 213 files, first line, always equal to the file's own stem.
- **`CAMPAIGN/*.TXT` is not always empty**: 16 of 17 are, but `63_TENN.TXT` (646 bytes) holds real end-of-campaign flavor text.

**Total:** 17 format docs + this index. All corpus tests green (85/85, including 10 new join `CHECK`s added this stage) against the full `iso/CWG2DATA/` corpus.
