# .UDT — Unit Roster

**Corpus:** 215 files (213 in `SCENARIO/` + 2 in `SAVEGAME/`). Tab-separated, CRLF, trailing tab per row, 35 canonical fields (some files have a leading blank line, skipped by the reader).
**Loader:** `cwg2::loadUnits` / `parseUnits` (`engine/src/gamedata/roster.cpp`), returning `std::vector<UnitRecord>` (`engine/src/gamedata/roster.h`). One row = one unit (Corps/Division/Brigade/Regiment per Read_Arm.wri's four-level hierarchy).

| Field | Name | Type | Meaning | Evidence |
|---|---|---|---|---|
| 0 | `id` | int | unique unit id (per-scenario; not globally unique — 213 distinct values reused across the corpus, range 1000-2094) | referenced by `.ORG`, `.LDR`, `.MHX` |
| 1 | `orgNodeId` | int | **re-identified Stage 3 (was `leaderId`).** The unit's **own `.ORG` command-chart node** — the org row with the same display name (unit 1000 "13th GA Reg" → org 10077 "13th GA Reg") | engine joins it against **org** ids, not leader ids: `00408b70` (resolved org index stored at record +0x08; org's +0xd0 back-ref set to the unit index). Corpus re-join 2026-07-06: **15,982/15,982 (100%) resolve against the sibling `.ORG`, zero exceptions** — the Stage 2 "leaderId" reading (and its 9.2% "carryover gap") was an artifact of the org/leader id-space overlap, see "the id-overlap trap" below |
| 2 | `name` | string | unit display name | e.g. "13th GA Reg" |
| 3 | `commandStructure` | string | "corps/division/brigade" path string | e.g. "2nd/Early's/Gordon's Bde" |
| 4 | `unitTypeId` | int | **re-identified Stage 3 (was `parentOrgId`).** The unit's **`SPREAD/UNITTYPE.TXT` id** (type/echelon: Infantry 1001 ... Naval HQ 2004) — not an org reference at all | engine resolves it **only** against `g_UnitTypeTable` (`00408b70`; the resolved index at record +0x60 is the slot every UNITTYPE consumer reads, e.g. MP refresh `004c0970`, class checks `0044c850`). Corpus re-check 2026-07-06: **15,982/15,982 values ⊆ the 16-value UNITTYPE id set** — the Stage 2 "55.1% resolve to sibling `.ORG`" was the id-overlap artifact (org files also define nodes with ids 1001..2004) |
| 5 | `weaponId` | int | **pinned this stage.** joins `SPREAD/WEAPON.TXT`'s id column | **verified**: 15,982 of 15,982 rows (100%, all 215 files) resolve, zero exceptions |
| 6 | `leaderId` | int | **pinned Stage 3 (was `u6`).** The unit's commanding leader, joins `.LDR` field 0; `99999` = none | engine joins it against leader ids (`00408b70`: raw @+0x6c, resolved leader index @+0x70, leader's +0x80 "assigned" flag set). Corpus re-join 2026-07-06: **15,982/15,982 non-sentinel values resolve against the sibling `.LDR`, zero exceptions** |
| 7 | `u7` | int | unknown, stat-cluster candidate (org/health/quality/exp per Read_Arm.wri) | range 1-99, 41 distinct. **Consumer pinned Task 13** (Stage 5 battlefield.md "STRENGTH NUMBER"): `FUN_00475180`/`FUN_00475250` read this as one of two multiplicands (`f(u7)*f(u8)*men`, `f(x)=(x+(100-x)*0.25)*0.01`) feeding the battle HUD's boxed strength number — verified exact against 5 corpus pairs. Still doesn't say WHICH of the four named stats (Org/Health/Quality/Exp) this positionally is |
| 8 | `u8` | int | unknown, stat-cluster candidate | range 1-99, 43 distinct. Same Task 13 consumer as field 7, above |
| 9 | `u9` | int | unknown, stat-cluster candidate | range 4-99, 24 distinct |
| 10 | `u10` | int | unknown, stat-cluster candidate | range 50-88, 39 distinct |
| 11 | `u11` | int | unknown, stat-cluster candidate | range 51-80, 29 distinct |
| 12 | `hexId` | int | **re-identified Stage 3 (was the "supply quantity" candidate).** The unit's map position, encoded `column×100 + row` — the same hex-id encoding as `.MHX` field 0 | stored raw at record +0x8c; the loader immediately decodes it into the (col,row) pair at +0x90/+0x94 (`00405ff0` → `00475120`/`00484700`; generic decoder `00475530` = `/100`,`%100`); consumers treat +0x8c as "the unit's hex" throughout (e.g. distance calc `00436ba0`, arrival placement `004c0320`). Range 1-7854 = max col 78, row 54 — map-sized, not supply-sized |
| 13 | `arrivalTurn` | int | **re-identified Stage 3 (was `u13`).** Reinforcement arrival turn: `0` = on the map from the start; non-zero = withheld until `g_CurrentTurn` reaches the value | the loader's hex-occupancy placement is gated on `field13 == 0` (`00405ff0`); the turn-start arrival scan places every unit of the moving side with `0 < arrivalTurn <= currentTurn` at its stored hex and zeroes the field (`004c0320`, "has arrived" announcement path); on-map checks test `< 1` (`00438030`). Range 0-64 = turn numbers |
| 14 | `u14` | int | unknown | range 0-14, 12 distinct — branch/unitType join tested, **fails** (see below); record +0x9c; no engine consumer identified in the Task 19 pass |
| 15 | `movePoints` | int | **pinned Stage 3.** Current movement points | see "movement points — resolved," below |
| 16 | `u16` | int (always 0) | six per-turn transient digit flags, unused in *shipped* data | loader splits the 6-digit literal into 6 single-digit **bytes** at record +0xa4..+0xa9 (`00405ff0` case 0x10); the per-turn reset zeroes all six every new turn (`004c0970`) — turn-scoped state the editor always saves as zero, explaining the literal `"000000"` (12,120×) / `"0"` (3,862×) corpus shape |
| 17 | `u17` | int | unknown, almost always 0 | 15,981 of 15,982 rows are `0`; one row is `2` |
| 18 | `u18` | int | unknown flag | {0,1}, 2 distinct |
| 19 | `side` | int | **pinned Stage 3 (was `u19`).** The unit's side: 0 = Confederate, 1 = Union (same mapping as `.SCF` `first_player`, scf.md) | record +0xb4; compared against `g_CurrentPlayer` for enemy/own-side tests (`00438030`), selects the moving side in the reinforcement scan (`004c0320`), and indexes the per-side morale accumulator pair on unit loss (`0044c850`: `morale[side] -= ...`) |
| 20 | `men` | int | current strength ("Men" per Read_Arm.wri) | range 16-5752 |
| 21 | `origMen` | int | starting strength ("Orig Men" per Read_Arm.wri) | range 16-5752 |
| 22 | `attachedOrgId` | int | **re-identified Stage 3 (was the "pool leader" candidate).** An **`.ORG` reference**, `99999` = none: the org (typically this unit's brigade/division HQ node, e.g. unit 1000 "13th GA Reg" → org 10076 "Gordon's Bde") whose commanding leader is attached to / rides with this unit | engine joins it against **org** ids (`00408b70`: raw @+0xc0, resolved org index @+0xc4); the resolver's final pass follows +0xc4 → that org's resolved leader and sets the leader's +0x9c "attached to a unit" flag; the unit-info UI walks the same unit+0xc4 → org → leader chain (`0044b220`). Corpus re-join 2026-07-06: **3,161/3,161 non-sentinel values resolve against the sibling `.ORG`, zero exceptions** (12,821 rows are the `99999` sentinel) |
| 23 | `u23` | int | unknown | 123 distinct, dominated by a handful of large repeated constants per file/context (e.g. `401040261`×1433, `329172`×1163) — not id-shaped |
| 24 | `u24` | int | unknown | range 0-5, 4 distinct |
| 25 | `u25` | int | unknown flag | {0,1} |
| 26 | `u26` | int | unknown | range 0-10, 7 distinct |
| 27 | `u27` | int | unknown, signed modifier | range -100..100, 21 distinct |
| 28 | `u28` | int | unknown | range 0-2, 3 distinct |
| 29 | `u29` | int | unknown flag | {0,1} |
| 30 | `u30` | int | unknown, loader-clamped to [0,2] | range 0-2, 3 distinct; the loader forces any out-of-range value to 0 after the row parse (`00405ff0`) |
| 31 | `u31` | int (always 0) | unknown, unused in shipped data | always `0` |
| 32 | `u32` | int (always 0) | unknown, unused in shipped data | always `0` |
| 33 | `u33` | int | unknown flag | {0,1} |
| 34 | `u34` | int | unknown, sentinel-heavy; loader-clamped | `99999` (12,198×), `0` (3,653×), `10025464` (130×, single constant), `1923` (1×, outlier). The loader forces any value outside [0,9999] to `99999` after the row parse (`00405ff0`) — so the `10025464` constant (and `99999` itself) load as the sentinel; only `0`..`9999` values (`0`, `1923`) survive as-is |

## Pinned this stage: `weaponId` (field 5)

Corpus-wide join against `SPREAD/WEAPON.TXT`'s id column: **15,982 of 15,982 rows resolve, zero exceptions** across all 215 files (`engine/tests/corpus_gamedata_test.cpp`, `unresolvedUdtWeapon == 0`). This is the cleanest join tested this stage and the only UDT field promoted to a typed struct member (`UnitRecord::weaponId`). Code-confirmed Stage 3: `00408b70` resolves it against `g_WeaponTable` (raw @+0x64, index @+0x68).

## Stage 3 (Ghidra): the roster resolver, and the id-overlap trap

`loader_ResolveRosterRefs` (`Cwg2.exe` `00408b70`) is the ground truth for which table each reference field joins. For units it linear-searches, per field: **field 1 → `g_OrgTable` ids**, **field 4 → `g_UnitTypeTable` ids**, field 5 → `g_WeaponTable` ids, **field 6 → `g_LeaderTable` ids**, **field 22 → `g_OrgTable` ids** — writing each resolved array index into the dword slot after the raw id. Re-running the corpus joins against the *code-implied* targets (2026-07-06) gives **100.00% resolution with zero exceptions for every one of these fields**, including the campaign-series files.

This overturns three Stage 2 readings at once, and the reason is the same each time: **per-scenario `.ORG` and `.LDR` id spaces overlap heavily** (in `2FRED1`, 1,230 of 1,275 org ids are also leader ids — the editor evidently assigns an org node and its commander adjacent/identical ids), and `.ORG` files also define nodes with ids equal to `UNITTYPE.TXT`'s 1001..2004. Stage 2's statistical joins therefore "succeeded" against the wrong tables: field 1 mostly matched `.LDR` by accident (90.8%), field 4 matched `.ORG` (55.1%) because those small type ids also exist as org rows, and field 22's partial `.LDR` fit (17.5%) was the same accident. Under the correct joins there is **no referential "campaign carryover gap" in `.UDT` at all** — every reference resolves within the sibling files (the id values themselves do carry over across a campaign series, but so do the `.ORG`/`.LDR` rows that define them).

## Hypothesis: cols 7-11 are the "org/health/quality/exp" stat cluster

Read_Arm.wri: "The Org, Health, Quality and Exp windows allow you to determine the starting statistics of the men within the unit." Five candidate columns (7-11) exist for four named stats — one slot is unaccounted for. Ranges (1-99, 1-99, 4-99, 50-88, 51-80) are not the tight "50-99 cluster" the plan hypothesized; only the last two are tightly clustered. No rule table exists to join against for these (they're per-unit authored values, not ids), so this cannot be resolved by a corpus join — recorded as an open identification (positional names retained).

## Hypothesis: col 12 is "supply" — refuted twice, now resolved (Stage 3: it is the unit's hex)

Stage 2 already refuted the direct value relationship: `WEAPON.TXT`'s "Full Supply" column ranges only 6-14 (182 weapons) while col 12 ranges 1-7854 (of 15,982 rows, only 9 equal their weapon's Full Supply, 15,936 exceed even "oversupply" by 100-1000×). The fallback reading ("running ammunition/supply quantity") is now also refuted: the engine decodes col 12 as an **encoded hex id** (`column×100 + row` — the exact `.MHX` field-0 convention) into the unit's (col,row) position slots at load (`00405ff0` → `00475120`), and every consumer treats it as the unit's map location. The 1-7854 range is a map-coordinate range (max col 78, row 54), not a quantity.

## Movement points — resolved (col 15), col 14 still open

Stage 2's refined test (joining `weaponId` → `WEAPON.TXT` `UnitType` → `UNITTYPE.TXT` `MP` reproduced col 15 in 15,940 of 15,982 rows, 99.7%) is now **code-confirmed: col 15 is the unit's current movement-point pool**, at record +0xa0:

- **Replenish:** the per-turn unit reset (`004c0970`) sets `unit+0xa0 = UNITTYPE[unit.typeIdx].MP` (`UNITTYPE.TXT` col 3, record +0x30) for every unit at each new turn — the direct source of the 99.7% correspondence in saved data (and of its exceptions: mid-turn saves keep partially-spent or stale values that the next turn overwrites, so the 42 outliers are turn-state, not a different formula).
- **Spend:** the move-path walker (`00498220`) decrements `unit+0xa0` by the per-hex cost from the terrain move-cost calc (`00414e30`) for each hex entered; the AI order executors check remaining MP the same way (`00475b00`, `00476e60`).
- **Gate:** move-candidate enumeration requires `hex cost <= unit+0xa0` (`00438030`); certain actions require *full* MP — `unit+0xa0 == UNITTYPE[type].MP`, i.e. "has not moved this turn" (`004bb500`, `00417bc0`, `00417d20`).
- **Not combat:** consistent with Task 14 (re/notes/combat.md) — fire-power reads the 5-stat cluster, never +0xa0.

Col 14 (record +0x9c) shows no comparable relationship (Stage 2: only ~20% coincidental) and no engine consumer was identified for it in the Task 19 pass — still open.

## "Campaign carryover" referential gaps — superseded (Stage 3)

> **Superseded 2026-07-06** by the resolver findings above; kept for the record. Stage 2 measured: (a) field 4 hitting a closed 15-value set {1001-1012, 2001-2003} in 7,181 of 15,982 rows (44.9%) and resolving to the sibling `.ORG` otherwise, hypothesized as "engine-side echelon constants used as placeholder parents"; (b) field 1 failing to resolve against the sibling `.LDR` in 1,477 rows (9.2%), read as cross-battle leader carryover. Both dissolve under the code-correct joins: field 4 is the **unit-type id** (all 15,982 values ⊆ `UNITTYPE.TXT`'s 16 ids; the "resolve to sibling `.ORG`" bucket was the id-overlap accident) and field 1 is the **unit's own org node** (100% sibling-`.ORG` resolution; the 9.2% "gap" only existed against the wrong table). The closed set was never a placeholder-parent convention — the column simply *is* `UNITTYPE.TXT`'s id column, one value per unit. The real carryover phenomenon (org/leader **rows** duplicated forward through a campaign series with their ids intact, per Read_Arm.wri) still exists, but it never produces a dangling reference.

## Hypothesis: col 22 is a second/pool leader id — superseded (Stage 3)

> **Superseded 2026-07-06**; kept for the record. Stage 2 measured 17.5% of non-sentinel col-22 values resolving to the sibling `.LDR` and read it as a pool-leader candidate. The engine joins col 22 against **org** ids (see the field-22 row above): it marks the referenced org's commander as attached to this unit (leader flag +0x9c, set in `00408b70`'s final pass; consumed by the unit-info UI `0044b220`). Under the org join the column resolves 3,161/3,161 (100%) with zero exceptions — including the 363 rows (23 distinct values) Stage 2 could not place in `.LDR`, which are ordinary org ids. `UnitRecord::poolLeaderId` should **not** be added to the port; `attachedOrgId` is the correct promotion.

**Status:** parsed ✓, semantics: substantially pinned Stage 3 — 14 of 35 fields identified with code evidence (`id`, `orgNodeId`, `name`, `commandStructure`, `unitTypeId`, `weaponId`, `leaderId` (col 6), `hexId` (col 12), `arrivalTurn` (col 13), `movePoints` (col 15), `side` (col 19), `men`, `origMen`, `attachedOrgId` (col 22)), plus the col-16 per-turn-transient and col-30/34 loader-clamp behaviors; the 7-11 stat cluster and the remainder are ranged-but-unidentified or refuted hypotheses recorded above.

**Port-side rename — done (Stage 5 Task 4):** `UnitRecord` now uses the code-correct field names throughout (`orgNodeId` on field 1, `unitTypeId` on field 4, plus new typed columns `leaderId` (field 6), `hexId` (field 12), `arrivalTurn` (field 13), `movePoints` (field 15), `side` (field 19)) — see `engine/src/gamedata/roster.h`. `attachedOrgId` (field 22) remains an open port-side follow-up (not yet promoted to a typed column). Fields 7/8 (`u7`/`u8`) promoted to typed columns Stage 5 Task 13, at their existing placeholder names (still not individually identified) — the strength-display formula consumer is a real port behavior, not just a doc note.
