# .LDR — Leader Roster

**Corpus:** 215 files (213 in `SCENARIO/` + 2 in `SAVEGAME/`). Tab-separated, CRLF, trailing tab per row, 19 canonical fields.
**Loader:** `cwg2::loadLeaders` / `parseLeaders` (`engine/src/gamedata/roster.cpp`), returning `std::vector<LeaderRecord>` (`engine/src/gamedata/roster.h`).

| Field | Name | Type | Meaning | Evidence |
|---|---|---|---|---|
| 0 | `id` | int | unique leader id (range 1000-80006 corpus-wide — wider than `.UDT`'s per-scenario id space because senior campaign leaders carry over across battles) | referenced by `.UDT` field 1, `.ORG` field 5/19 |
| 1 | `name` | string | leader display name | e.g. "B.D. Bearpaw" |
| 2 | `unitName` | string | the unit this leader is nominally attached to (display string, not an id) | e.g. "Bearpaw's Division" |
| 3 | `u3` | int | unknown, candidate side flag | {0,1}, 2 distinct — plausibly Union/Confederate given the 0/1 "Side" convention used throughout `SPREAD/WEAPON.TXT`/`UNITTYPE.TXT`, not independently corroborated |
| 4 | `branchId` | int | **pinned this stage.** joins `SPREAD/BRANCH.TXT`'s id column | **verified**: 413,027 of 413,027 rows (100%) ∈ {1001,1002,1003,1004}, matching `BRANCH.TXT` exactly. Read_Arm.wri: "The branch of a leader must be the s[ame as his unit's]" |
| 5 | `rankId` | int | **pinned this stage.** joins `SPREAD/RANK.TXT`'s id column | **verified**: 413,027 of 413,027 rows (100%) ∈ {1001,1003-1013} ⊆ `RANK.TXT`'s 13 ids (1002 "Commodore" never used for a land-battle leader) |
| 6 | `u6` | int | unknown, stat-cluster candidate (influence/organization/loyalty per Read_Arm.wri) | range 4-99, 45 distinct |
| 7 | `u7` | int | unknown, stat-cluster candidate | range 4-99, 45 distinct |
| 8 | `u8` | int | unknown, stat-cluster candidate | range 4-99, 45 distinct |
| 9 | `u9` | int | strong candidate: **"body"** (per Read_Arm.wri: "We suggest a body of 99 for healthy leaders") | 412,918 of 413,027 (99.97%) are exactly `99`; the remainder is `80` (83×), `70` (7×), `59` (19×) — a near-constant stat with rare wounded-leader deviations, exactly matching the doc's description |
| 10 | `u10` | int | unknown, stat-cluster candidate | range 0-99, 28 distinct |
| 11 | `portraitGfxId` | int | **pinned Stage 5 (was `u11`).** the leader's portrait/graphic id, indexing `CLEADER.LBM` (Confederate) / `ULEADER.LBM` (Union)'s 43×54 14-column grid (`col=gfx%14, row=gfx/14`) — the same grid `ui_LoadLeaderPortrait` (`0041de70`) uses for the briefing screen | range 0-46, 47 distinct. **Verified 2/2 exact** against `.SCF`'s independently-sourced supreme-commander gfx ids: `BULL1.LDR` id 1000 (Beauregard) field 11 `=21` == `BULL1.SCF` `r_leader_gfx_id=21`; `BULL1.LDR` id 15504 (McDowell) field 11 `=39` == `BULL1.SCF` `u_leader_gfx_id=39`. See battlefield.md "Round-2 live-session findings — Leader portrait graphic id" |
| 12 | `commandId` | int | **pinned this stage.** the unit or org node this leader commands, joins sibling `.UDT` or `.ORG` id, or `99999` = none | 71,492 sentinel (17.3%), 14,234 resolve to `.UDT` (3.4%), 326,182 resolve to `.ORG` (79.0%), 1,119 (0.27%) resolve to neither — read at Stage 2 as the same campaign-carryover phenomenon as `.UDT`'s reference gaps. (Stage 3 note: `.UDT`'s "gaps" turned out to be join-target artifacts — its fields resolve 100% against the code-implied tables, see udt.md's id-overlap trap; field 12's own 0.27% residue was not re-examined and stands) |
| 13 | `u13` | int (always 0) | unknown, unused in shipped data | always `0` |
| 14 | `u14` | int | unknown flag | {0,1} |
| 15 | `u15` | int | unknown flag | {0,1} |
| 16 | `u16` | int | unknown flag | {0,1} |
| 17 | `u17` | int | unknown flag | {0,1} |
| 18 | `u18` | int | unknown | range 0-9, 5 distinct |

## Pinned this stage: `branchId`, `rankId`, `commandId`

All three are exact, corpus-wide, per-row referential-integrity checks in `engine/tests/corpus_gamedata_test.cpp` ("corpus: UDT/LDR/ORG parse; unit references resolve"): `branchId` and `rankId` are unconditional rule-table joins with **zero exceptions across 413,027 rows**; `commandId` tolerates the `99999` sentinel plus a closed set of 1,119 unresolved rows pinned exactly (0.27%; Stage 2 read these as the same campaign-carryover gap as `.UDT`'s, but Stage 3 dissolved `.UDT`'s gap as a join-target artifact — see the field-12 row above and udt.md's id-overlap trap — so field 12's own residue, not re-examined this stage, is the only such gap still standing).

## The influence/organization/loyalty/"body" cluster (cols 6-10)

Read_Arm.wri: "the attributes of influence, organization and loyalty should be in the 70-85 range for most corps level leaders, and progressively lower numbers for lower level leaders. We suggest a body of 99 for healthy leaders." Five candidate columns exist (6-10) for four named stats, mirroring the same "one extra slot" pattern seen in `.UDT`'s org/health/quality/exp cluster and `.ORG`'s own stat block. Column 9 is unambiguously **"body"**: 99.97% exactly `99`, with the rare deviations (`80`, `70`, `59`) reading as wounded-leader states rather than noise. Columns 6, 7 and 8 are statistically identical (same range 4-99, same distinct count 45) and plausibly the influence/organization/loyalty triad (their wide range, well below the doc's "70-85 for corps level," is explained by the doc's own caveat that lower-echelon leaders score progressively lower) — but with no rule table to join against, which of the three is which was not established this stage. Column 10 (range 0-99, 28 distinct) is left unidentified.

**Status:** parsed ✓, semantics: partial (7 of 19 fields pinned: `id`, `name`, `unitName`, `branchId`, `rankId`, `commandId`, `portraitGfxId` [col 11, pinned Stage 5]; `body` [col 9] is a high-confidence distributional identification not promoted to a typed field; the influence/organization/loyalty triad is narrowed to 3 candidate columns without a column-level pin; the rest are ranged-but-unidentified).

**Port-side follow-up: LANDED (Stage 5 Round-3).** `LeaderRecord::u11` → `portraitGfxId` (`engine/src/gamedata/roster.h`/`.cpp`); the battle unit panel's leader portrait now indexes `CLEADER.LBM`/`ULEADER.LBM` per-unit, keyed off the selected unit's `leaderId` (`.UDT` field 6) → this table, via a shared `ui/leader_portrait.h` helper (also used by the briefing screen). See battlefield.md's Round-2/Round-3 findings.
