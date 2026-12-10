# SPREAD/*.TXT — Rule Tables

**Corpus:** 13 files in `SPREAD/`. Tab-separated; 11 of 13 have a real header row (`SpreadTable::header`) with case-insensitive name-based cell access; `TERRMOD.TXT` is headerless (see below).
**Loader:** `cwg2::loadSpreadTable` / `parseSpreadTable` (`engine/src/gamedata/spread.cpp`), returning `SpreadTable` (`engine/src/gamedata/spread.h`).

## Shapes

Counting method: **Cols** is the header row's field count and **Rows** the data-row count, both as parsed by `parseTable` + `SpreadTable` — blank lines dropped, one trailing tab absorbed per row (see the trailing-tab note below), first parsed row consumed as the header, all remaining rows counted as data. Re-measured directly against the shipped files with a byte-exact `parseTable` reimplementation, 2026-07-05 (correcting earlier row counts for TERRFX/TILEINFO/TRANSFX/TURNTIME/CAMPAIGN/WEAPON that had been transcribed from a different, unstated count).

| File | Cols | Rows | Structural note |
|---|---|---|---|
| [`BRANCH.TXT`](branch-rank.md) | 30 | 4 | Branch id (1001-1004), name, 4 name suffixes (Corps/Div/Bde/Reg per branch), then 24 columns of per-echelon (Corps/Div/Brig/Reg) × per-side (Union/Confed) × (max/target/min) rank thresholds |
| `CAMPAIGN.TXT` | 11 | 16 | Same 11-column shape as `.BTL` (btl.md) — `Current Battle` + 5 outcome (`next`,`text`) pairs; a shared rule-table analogue rather than a per-campaign file. Of the 16 data rows, 3 are `#BattleN` comment rows and 13 are real branching rows |
| `MUSIC.TXT` | 2 | 40 | **Not real tabular data** — a semicolon-commented cue-sheet listing screen names to track numbers (`;\tCredits/Main Menu = 0\t...`), parsed as a table only incidentally |
| [`RANK.TXT`](branch-rank.md) | 2 | 13 | `Rank ID` (1001-1013), `Name` — joined by `.LDR`'s `rankId` (ldr.md) |
| `SOUNDFX.TXT` | 2 | 137 | **Structural parse is misleading for this file — see full semantics below.** `SpreadTable`'s naive column count sees each of the file's first 17 rows as a single `Name = id` text field (e.g. `Infantry = 1001`), because those rows are a human-readable **legend**, not data. The bulk of the file underneath IS real 4-column tab-delimited data (`UnitTypeID`, `Formation`, `Action`, `Filename`); the game's own loader (`audio_LoadSoundTable`, not `SpreadTable`) parses it correctly (see below) |
| `TERRFX.TXT` | 29 | 503 | Terrain-effect rules per `(terrain, formation)` pair: movement/formation-change/attack/flee/entrenchment costs, split by ordered (O-) vs. hidden (H-) variants. **Typed, Stage 6 Task 8**: `gamedata/terrfx.h`'s `TerrFxTable`/`parseTerrFx` — the on-disk source of the original's `gTerrFX` movement-cost table (newterr.c, `re/notes/orders.md` "MP cost"), keyed `(ID, Class, Formation)`. **Promoted columns (Stage 6 Task 8/8.5), each a CONSUMED, dword-per-column read starting at `Move`'s own already-pinned `+0x10`:** `Move` (+0x10, moveCost's own gate), `Form` (+0x14, applyFormationToggle's MP cost), `"Dig In?"`/`Rest` (+0x20/+0x24, applyDigIn/applyRest's own legality gates) — all four independently exercised by a real `rules/` consumer and corpus-shape-checked (Dig In?/Rest boolean-shaped, Form varying, matching the observed formation-toggle MP trajectory). **`Attack`/`Flee` (the intervening +0x18/+0x1c) are POSITIONALLY INFERRED ONLY** — same "one dword per column, same header order" assumption that placed the other four, but NEITHER is read by any `rules/` code, so the offset is unverified by any actual consumer (spec-review fix round flagged this distinction; do not treat Attack/Flee as pinned the way Move/Form/DigIn/Rest are). **`Prepared`/`Natural` (+0x28/+0x2c, Stage 6 Task 9) are CONSUMED and instruction-confirmed**: the live `rules/combat.cpp` cover reads (`firePowerCore`/`attackSeverity`; originally ported in the since-removed `rules/formula.cpp`, PR #30) read these two columns via the same `state_BuildTerrainEffects`-family machinery `moveCost`/`applyFormationToggle` already use — confirmed by reading BOTH the DRL casualty twin `00493a80` and the DRL firepower-defend twin `FUN_00468eb0` directly (Task 9's own DRL-twin verification pass, fix round). **The Prepared-vs-Natural selection is call-site-specific, not a bare dug-in test** (an earlier pass of this port wrongly collapsed both call sites to one `unit.dugIn` check — corrected): the casualty formula (formerly `coverForCasualty`) selects Prepared only when the defender is being shot AND `g_CombatType!=10` AND dug in; the firepower-defend formula (formerly `coverForFirepower`) selects Prepared only when dug in AND NOT a rear attack. This **supersedes** combat.md's older Combat.c-side reading of `cover` via a `g_UnitDbTable`/UNITTYPE-record lookup (`FUN_00486870`-based, `+0x27`/`+0x2e`) — that reading belongs to the dead Combat.c engine (combat.md's "Dyntrace 2026-07-11" verdict); the live DRL engine sources cover from TERRFX.TXT, not UNITTYPE.TXT at all. Note also a live TENSION, not yet resolved: `re/notes/orders.md`'s own pre-existing "MP cost" section describes `state_ComputeHexMoveCost`'s OWN local result-struct field `+0x1c` as "the attack-approach/alternate-mode cost" — a DIFFERENT struct (that function's own transient computation buffer) that HAPPENS to share the `+0x10`/`+0x1c` numeric offsets with this table's own row layout, but was never proven to be the SAME memory shape; whether TERRFX.TXT's own `Flee` column and that struct's `+0x1c` field are the same quantity is open, not assumed. Column 0's own header is a genuine `" ID"` (leading space) — read positionally, not by name (same tolerance `TERRMOD.TXT`'s headerless quirk gets). The hex→`TerrFxRow::id` join (which numeric id(s) a map hex's `TileInfoRow::terrFx` bitmask resolves to) is now **corpus-pinned** via `TRANSFX.TXT` (below) — an earlier pass's name-matching heuristic table is deleted. Two-tier resolution (round-2 correction, `terrFxIdsForMask`'s own citation): a hex whose FULL combined mask matches a `TRANSFX.TXT` row directly (a plain single-bit terrain, or one of 52 real multi-bit bridge/ford combos) resolves to that ONE id; only an unmatched/no-bridge combo falls back to per-bit decomposition + summing every resolved id's own `Move` value (see `rules/movement.cpp`'s own citation on the accumulation evidence). **Six more columns pinned AND promoted, Stage 8 W3 (per-attack org/health decrement package, `re/notes/combat.md`'s own section) — `gamedata/terrfx.h`'s `TerrFxRow::formFatigue7/8`, `attackDamage7/8`, `defendDamage7/8` (58860eb)**: columns 17-18, `O-Form`/`H-Form` (the SAME `+0x10`-stride pattern's own `+0x3c`/`+0x40`, between `Morale`'s `+0x38` and `O-digin`'s `+0x44`) feed the formation-change fatigue severityClass (`state_ApplyFormationChange`'s own toggle cost, UNSCALED, wired into `rules::applyFormationToggle`) — never previously mentioned in this row at all. Columns 23-26, `O-Attack`/`H-Attack`/`O-Defend`/`H-Defend`, continue the same pattern past `H-Rest`'s own `+0x50` (col 22) at `+0x54`/`+0x58`/`+0x5c`/`+0x60` — read by the live per-attack stat-decrement pair `combat_DrlApplyTerrainOrgDamage`/`HealthDamage` (`00466730`/`00466870`, `re/annotations/functions.d/combat.tsv`), attacker role reading O-/H-Attack, defender role reading O-/H-Defend, each scaled by `g_FormulaSeverityCap` (0.5) and fed into a shared binomial roll (`rules::applyTerrainStatDamage`). Name-keyed parse, same `findColumn`/`cellIntAt` convention as `O-digin`/`H-digin`/`O-Rest`/`H-Rest` |
| `TERRMOD.TXT` | 5 | 72 (all data — headerless, so `SpreadTable` misreports 71 + a fake header; see below) | **Headerless** — see below |
| `TILEINFO.TXT` | 16 | 1317 | Per-tile-graphic id (1-1989), terrain-effect id, description, atlas page/X/Y, and adjacency-pattern fields (`Road pat`, `Coast`, `Stream`, `Rail`, `Wall`, `Fort`, `Rocky Knoll`) — joined by `.MHX`'s `tileId` and `list3` (mhx.md) (dedicated doc: tileinfo.md, Stage 3) |
| `TRANSFX.TXT` | 7 | 309 | Terrain-transition/overlay graphics: `TerrFX ID`, `Index`, `Graphic id`, `LOS Block?`, `Name`, (blank), `Comment`. **Typed, Stage 6 Task 8 spec-review fix round**: `gamedata/terrfx.h`'s `TransFxTable`/`parseTransFx` -- this table, NOT a name-matching heuristic, is the real on-disk join the original's own bitmask->TERRFX-id resolution (`FUN_00414700`/`FUN_004df580`, a binary search this table's own `loader_ReadTransFx` `00413550` builds) performs. Column 0 (`TerrFX ID`) is the raw lookup key: for the 20 rows where it's a single bit (a power of two, matching `TileInfoRow::terrFx`'s own domain), column 1 (`Index`) is the corresponding `TERRFX.TXT` numeric id (verified corpus-wide: all 20 non-zero, all distinct, 1-20). Of the other 289 multi-bit combo rows, **52 ALSO carry a nonzero Index** (round-2 correction -- the earlier "combo rows are never a valid direct id" claim was wrong): these are real bridge/ford combinations (e.g. raw=577 "Grass/River/Major Road" -> Index 22 "Maj Rd Bridge"; raw=328 "Swamp/River/Road" -> Index 21 "Road Bridge") the original resolves DIRECTLY, without decomposition -- 4 real BULL1 hexes hit this path. The remaining 237 combo rows keep Index==0 (not a valid direct id; `terrFxIdsForMask` falls through to per-bit decomposition for those). Column 2 (`Graphic id`, 0..21, Stage 35) is the unit panel's terrain thumbnail cell: `FUN_0049b720` finds the row whose column 0 equals the hex's whole `u2` word and returns row +8, or 0 on a miss (`TransFxRow::graphicId`; `re/notes/unit-panel-strip.md` "Stage 35 pins") |
| `TURNTIME.TXT` | 2 | 28 (+1 data row consumed as the fake header — 29 real rows) | Clock-time → turn-skip lookup (see scf.md's `ftime`/`ltime` discussion) — first row (`3:00`,`1`) is real data, not a header, but `SpreadTable` treats it positionally as the header since the format is a simple 2-column lookup with no name-based access needed |
| `UNITTYPE.TXT` | 15 | 16 | Unit-type id (1001-1012, 2001-2004), description, class, MP, stacking, graphic id, weapon-capable flag, side, branch, and combat-modifier flags — joined by `.UDT` field 4 and `.ORG` field 3, both re-identified Stage 3 as `unitTypeId` (the resolved echelon-id finding, org.md/udt.md), and by `.UDT`'s `movePoints` refresh (udt.md field 15) |
| `VIDEO.TXT` | 5–13 (variable) | 306 real data rows (naive `parseTable` sees 328 — see full semantics below) | **Structural parse is misleading for this file — see full semantics below.** Same shape as `SOUNDFX.TXT`: a 22-line human-readable legend (rows 2–23, `;`-prefixed/blank) followed by real tab-delimited data with a *variable* column count (5 fixed metadata columns + 1–8 filename columns, exactly matching each row's own `#Clips` value) — the game's own dedicated parser (`video_LoadClipTable`, not `SpreadTable`) handles this correctly |
| `WEAPON.TXT` | 38 | 330 (182 begin with a numeric weapon id — 170 distinct ids; the rest are `;`-prefixed comment rows and alternate/section rows) | Weapon id, side, unit-type (joins `UNITTYPE.TXT`), name/nickname, combat stats, full-supply rating, availability-by-year (1861-1865), range, and 16 columns of ranged-artillery accuracy-by-range-band — joined by `.UDT`/`.ORG`'s `weaponId` (udt.md, org.md) |

## The double-trailing-tab quirk (`MUSIC`, `SOUNDFX`, `TERRMOD`, `VIDEO`)

Four files' first row ends with a **genuine double trailing tab** in the shipped bytes. `parseTable`'s convention absorbs exactly one trailing tab as the row terminator (see `engine/src/assets/table.h`), so these four files' *parsed* column count is one less than a naive raw-tab-count of the first line would suggest. This isn't a bug in any of the four cases — `MUSIC.TXT`/`SOUNDFX.TXT` are commented rule listings, not header+data tables at all; `TERRMOD.TXT` has no header row (every row is data); `VIDEO.TXT`'s first row is one long quoted comment (its REAL data rows, further down, are ordinary tab-delimited fields — see full semantics below). None of the four rely on `SpreadTable`'s name-based column access in practice.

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
col9 `+0x4c` (`+0x48` is the resolved BRANCH row index written by `004a11e0`,
`4a1210`), col10 `+0x50`, col11 `+0x54`, col12 `+0x58`, col13 `+0x5c`, col14
`+0x60`.

**Column 3, `+0x30`, is `MP`** (Stage 10 Task 10 pin, 2026-09-10) — the
row's own header (`head -1 iso/CWG2DATA/SPREAD/UNITTYPE.TXT`: `ID
Description class MP Stack Gfx id# Weapon Side Branch Form Change ZOC Spot
Range Charge? 3Sizes? 4th dude`, 0-indexed, col2=`class`@`+0x2c` col3=`MP`
@`+0x30`) names it directly; `re/notes/orders.md`'s own descriptive name for
this field is **`fullMP`** — an RE-notes label only, NOT a port symbol
(`grep -rn fullMP engine/src` is empty; the port reads this column BY NAME,
`findColumn(unitTypes, "MP")`, at `engine/src/rules/orders.cpp:643` and
`engine/src/rules/turn.cpp:23`). `fullMP` was already in use twice in
`re/notes/orders.md` before this pass (the ZOC-allowance threshold at
`orders.md:376`, and decisively `FUN_004c00b0`'s — the idle-unit
auto-rest/resupply sweep — own "MP untouched this half" discriminator at
`orders.md:1297`, `movePoints(+0xa0)==UNITTYPE[unitTypeId].fullMP
(g_UnitTypeTable+0x30)` verbatim). Corroborated by a fourth independent
reader (`state_ComputeHexMoveCost`, `00414e30:183`) and the corpus's own
`MP` column values (6-21 across all 17 unit types — a plausible base
move-allowance range, never boolean/fractional-shaped). This is the field
`input_HandleUnitActionClick`'s Rally-click MP-affordability gate
(`00417d20`) compares the unit's CURRENT `movePoints` against — see
`re/notes/orders.md`'s "Manual Rally (Stage 10 Task 10 pin)" section.

## `WEAPON.TXT` in-memory record offsets (Stage 47, #217)

`loader_ReadWeaponTable` (`Cwg2.exe` `00406960`) parses each data row into a
fixed 0xdc-byte (0x37-dword) `g_WeaponTable` (`007d0fc8`) record: the pointer
steps `add ebx, 0xdc` per row (`406d14`). A row is data iff `atoi(line)` is in
1..9999, so the table is the numeric rows compacted in file order (182 rows;
`g_NumWeapons` `007d24ec`). **The table index is that compacted index, not a
`SpreadTable` row index**, which counts comment rows too
(`re/export/stage40-evidence/pins-reload.md` §5.8).

Fields are `strtok` tokens; switch case N stores token N, and `strtok`
collapses an empty field, shifting every later token left. So case N is
header column N only while columns 0..N−1 are non-empty. Corpus (the 182
numeric rows): columns 0..18 are never empty (0..16 also checked in
`re/export/stage42-evidence/pins-armory-logic.md` §2), so cases 0..0x12 are
exact. Columns 19..36 (`CanSee`, `Can't See`, the range bands `0`..`15`) are
empty in 118..176 rows each, so cases 0x13..0x24 hold "token N", which is
column N only in a row with no earlier empty cell. Only truly empty cells
collapse: a space-only cell (columns 20 and 27..33 have some) is a token and
keeps its place. Stores read from the
bytes:

| Offset | Case | Header | Store |
|---|---|---|---|
| `+0x00` | 0 | `ID` | `406a0c` |
| `+0x04` | 1 | `Side` | `406a55` |
| `+0x08` | 2 | `UnitType` (joins `UNITTYPE.TXT`) | `406a66` |
| `+0x0c` | 3 | `Weapon Name` (string copy) | decomp |
| `+0x34` | 4 | `Nickname` (string copy) | decomp |
| `+0x5c` | 5 | `Power` | `406ac5` |
| `+0x60` | 6 | `HandtoHand` | `406ad6` |
| `+0x64` | 7 | `Morale effect` | `406ae7` |
| `+0x68` | 8 | `Full Supply` | `406af8` |
| `+0x6c` | 9 | `Supply Cost` | `406b09` |
| `+0x70` | 10 | `Weapon Cost` | `406b1a` |
| `+0x74` | 0xb | `Graphic ID`, stored **minus 1** (`dec eax`, `406b2b`) | `406b2c` |
| `+0x78 + 4y` | 0xc..0x10 | `1861`..`1865` availability, y = 0..4 | `406b3d`..`406b87` |
| `+0x8c` | 0x11 | `Range` | `406b9b` |
| `+0x90` | 0x12 | `Indirect?` | `406baf` |
| `+0x94 + 4k` | 0x13..0x24 | tokens 19..36, one dword each, to `+0xd8` (see above) | `406bc3`.. |

Column 37, `Notes`, would be token 37; there is no case for it, so it is never
stored.

The availability columns end at `+0x88`, abutting `Range` at `+0x8c`. That
agrees with the independent reader `00491260`, which tests
`weapon * 0xdc + 0x8c + g_WeaponTable` as the range class (decomp, three
reads). Readers of the cost fields: the Armory's trade-in `004ae690` (`+0x70`)
and full-supply price `004ae650` (`+0x6c`) (pins-armory-logic §2); the reload's
regeneration and org→unit copy read `+0x68` (pins-reload §5–§6).

## `SOUNDFX.TXT` semantics — record layout and id→filename rule (Stage 7 Task 5)

Unlike the other 12 files, `SOUNDFX.TXT` is loaded by a dedicated
fopen/fgets/`_strtok` parser (`audio_LoadSoundTable`, `Cwg2.exe` `004aee00`),
**not** `SpreadTable`/`loader_ReadSpreadTables`'s generic path — though
`loader_ReadSpreadTables` (`004a0de0`) is still what resolves the filename
and hands it off. A physical line is treated as data iff `atoi(line)` lands
in `(0,10000)`; this is exactly what lets the parser skip the file's own
17-row human-readable legend (`Infantry = 1001`, `Movement=0`, `WILDCARD =
9999	WILDCARD=9`, …) and `;`-comment rows while picking up the real
tab-delimited data underneath. Corpus-verified: 138 physical lines, **111**
qualify as data.

Each data row parses into a fixed 0x1c (28-byte) record in
`g_SoundDescTable` (`00516c30`), in file order:

| offset | field | domain |
|---|---|---|
| `+0x0` | `UnitTypeID` | `UNITTYPE.TXT` id space (1001–1012, 2001–2004), or wildcard `9999` |
| `+0x4` | `Formation` | `0`/`1` (movement-or-mounted / combat-or-dismounted), or wildcard `9` |
| `+0x8` | `Action` | see the full enum below |
| `+0xc` | `Filename` | **copied verbatim** from the row's own 4th token — no id arithmetic, the token *is* the WAV filename |

**Action code enum**, by name, straight from the file's own 17-row legend
(so Task 6 doesn't have to re-derive it):

| code | name (legend spelling) |
|---|---|
| `0` | `Movement` |
| `1` | `FormationChange` |
| `2` | `Rout` |
| `3` | `Attack` |
| `4` | `Charge` |
| `5` | `Digin` |
| `6` | `Rest` |
| `7` | `ArtyShellImpact` |
| `8` | misc/system bucket (not in the named legend — inferred from usage; see below) |

Rows whose `UnitTypeID` is the literal `888` (not the `9999` wildcard) are a
separate misc/system-sound bucket (code `8`) — Dawn/Dusk/Night/ButtonClick/
No-Sir/Rally — that can never match any real unit (no unit ever has TypeID
888); those sounds are instead played by direct positional row index
elsewhere in the exe (`audio_PlaySfx(3,1)`=Butpress.wav,
`audio_PlaySfx(4,1)`=No_sir.wav — both confirmed live callers). See
`re/notes/av.md`'s SOUNDFX.TXT semantics section for the full unit-voice-lookup mechanism, the two-mechanism row-count story, the sound-id bounds check
that makes a whole family of higher-numbered ids (1001+) dead code in the
shipped build, and the combat-voice timing sequence.

## `VIDEO.TXT` semantics — combat-clip selection table (Stage 7 Task 7)

Same shape as `SOUNDFX.TXT`: a 22-line human-readable legend (rows 2–23,
`;`-prefixed or blank) followed by real tab-delimited data, parsed by a
dedicated fopen/fgets/`atoi`/`strtok` loader (`video_LoadClipTable`,
`Cwg2.exe` `00403890`) — `loader_ReadSpreadTables` (`004a0de0`) only resolves
the file handle. A physical line is data iff `atoi(line)` lands in
`(0,10000)` (same filter shape as `SOUNDFX.TXT`), skipping the legend.
Corpus-verified: **306 qualifying data rows** (not the naive-`parseTable` 328
figure in the table above, which double-counts the legend lines as "data").

**Column layout is variable width**, not a fixed 11 columns: 5 fixed metadata
columns plus 1–8 filename columns, the count set by column 1's own value.
Corpus-verified against all 306 rows: `#Clips` exactly equals the row's own
populated filename-slot count in every case (0 mismatches).

| col | name | domain |
|---|---|---|
| 1 | `#Clips` | 1–8, number of filename columns that follow |
| 2 | `SIDE` | `0`=confederate, `1`=union |
| 3 | `UNITTYPE` | `0`=Inf/Eng, `1`=HQ, `2`=specialist, `3`=cav/scout, `4`=arty/hvyarty, `5`=horse-arty, `6`=mortar, `7`=boats, or wildcard `9` |
| 4 | `ACTION` | `0`=Attacker fires, `1`=Defender fires, `2`=Retreat, `3`=Rout, `4`=Eat arty shell, `5`=Charge, `6`=leaderkilled, `7`=destroyenemyunit, `8`=surrender, `9`=handtohand |
| 5 | `TERRAIN` | `0`=Grass, `1`=Woods, `2`=Fort (no wildcard — always exact; corpus-verified: exactly 102 rows of each value, a perfectly even split) |
| 6…6+`#Clips`-1 | clip filenames | `VIDEO/*.smk` names; one row is one *variant set* for its (SIDE,UNITTYPE,ACTION,TERRAIN) combination, one played at random per occurrence |

Selection is a first-match linear scan on (SIDE exact, UNITTYPE exact-or-`9`
wildcard, ACTION exact, TERRAIN exact) by `video_QueueCombatClip`
(`00403650`), which also derives the UNITTYPE/TERRAIN bucket values from
runtime unit/hex state (`UNITTYPE.TXT`'s own `class` column; hex terrain
flag bits) rather than reading them from any other table. See
`re/notes/av.md`'s Video section for the full selection rule, the per-attack
clip-sequence order (four distinct `do_the_combat` wrapper variants — normal,
rear-attack, short-range, and mutual-return-fire ranged — each queue a
different order/role assignment), the video-mode playback contract, and the
corpus join against the 141 shipped `VIDEO/*.smk` files (139 referenced, 1
missing asset, 3 orphaned files).

## `CAMPAIGN/*.TXT` and `SAVEGAME/*.CPS` are (almost always) empty

Not `SPREAD/` files, but adjacent placeholder-format facts recorded here for completeness: the 17 `CAMPAIGN/*.TXT` `End_battle_text` targets are empty in 16 of 17 cases (the one exception, `63_TENN.TXT`, is documented in cmp.md), and both shipped `SAVEGAME/*.CPS` campaign-summary files are unconditionally empty (sav.md).

**Status:** parsed ✓ for all 13 files; semantics: full for `BRANCH`, `RANK`, `UNITTYPE`, `WEAPON` (all corpus-joined this stage), `TILEINFO`/`TRANSFX`/`TERRFX` (column meanings read directly off their own header rows), `SOUNDFX` (record layout + id→filename rule pinned Stage 7 Task 5), `VIDEO` (selection-rule table pinned Stage 7 Task 7, above), `CAMPAIGN.TXT` (shares `.BTL`'s well-understood shape); structural-only for `MUSIC` (not real tabular data) and `TERRMOD`/`TURNTIME` (headerless/positional).
