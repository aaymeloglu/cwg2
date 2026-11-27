# Stage 29 pins: #77 splitting `vpOwner` (owner `+0x3c`) from `.MHX` field 18 (cell `+0x98[side]`)

Labels: **(bytes)** = read this pass from `Cwg2.exe` with `re/export/stage15-evidence/disasm.py`;
**(S26 bytes)** = byte-pinned in `re/export/stage26-evidence/pins-412950.md`, not re-read;
**(decomp)** = Ghidra export only; **(corpus)** = `owner_corpus.log` / data files; **(inferred)**.
Cell record: base `0x636340`, stride `0xa8`, index `col*100+row`. `+0x3c` owner = `0x63637c`;
`+0x40/+0x44` list8 = `0x636380/84`; `+0x60` occupant count = `0x6363a0`; `+0x98/+0x9c` list18 = `0x6363d8/dc`;
`+0xa4` = `0x6363e4`. Roster base `[0x7d0fc0]`, stride `0xf8`: `+0x8c` hex, `+0x98` arrivalTurn, `+0xb4` side.

## 0. Headline findings

1. **`+0x98` is static in battle and is the "supply hex" flag.** Writers are the loader and the editor only.
   The #76 comment "`004c0320` zeroes it at reinforcement arrival" is wrong: that store is **roster** `+0x98`
   (arrivalTurn), not the cell (§2).
2. **The original has a per-half held-hex VP accrual, `0045a8a0`, and the port has none** (§3). It reads the
   owner byte. `re/notes/state.md` ("No per-turn passive tick exists") is wrong. The port's only hex VP is
   the per-step "capture" award in `executeMovePath`, which has no original counterpart (#76, #55: `0044cfa0`
   is "exit the board"). This is the scope question for #77: seeding the owner is a pick-off; making the VP
   score right is not.
3. **Unowned is the value 2, and it is the reset default.** The grid reset writes owner 2 into every cell
   before a load (`49a19a`), which corrects Stage 26's "no other initial value" (§2). No battle-time writer
   stores 2, so a hex never returns to unowned.
4. **`0043ba70` does not read ownership at all** (§1). It returns the first own *supply hex* in a
   column-major scan. The port's "nearest own-owned hex" is a different function.

## 1. Port readers and writers of `BattleState::vpOwner`, and the original field each stands for

| # | port site | original | field read, from bytes | label |
|---|---|---|---|---|
| R1 | `battle/map_renderer.cpp:497` flag: any entry draws `vpFlag(owner)` | `0045ae60` / `0045b110` | f18 pair: `[+0x98] != 0` or `[+0x9c] != 0` draws a supply icon and suppresses the flag (`45ae8d`, `45ae98`, `45af06`). Otherwise, when `list8[0] != 0 \|\| list8[1] != 0`, owner `+0x3c` picks one of **three** sprites: 0 → `005acee0`, 1 → `0058f190`, 2 → `005a8bb0` (`45afd2`). A second mode (`[0x4f2e1c] != 0`) draws per-side value markers and owner sprites `005acc70` / `005a8cc0` / `005aca30` | sites (bytes); gate structure and sprites (decomp) |
| R2 | `rules/ai_planner.cpp:217` `ownedHexCount` (entry count, `(a+1)/(b+1)`) | `ai_CalcVpHexRatio` `0043b2f0(a, b)` | all cols × rows, column-major: owner `== a` → `sumA += list8[a]` (`43b355..43b35a`); else owner `== b` → `sumB += list8[b]` (`43b35e..43b367`). Result `sumA / sumB`, or **1000.0** when `sumB == 0` (`43b394..43b3a0`, `0x408f4000`). No f18 gate, no occupancy. Sole caller `0043af20` passes `(own, other)`: `43b01f push ebx; 43b020 push edi`, with `edi` = the side argument (`43af61`) and `ebx` = 1 when it is 0, else 0 (`43af65..43af73`) | (bytes) |
| R3 | `rules/ai_planner.cpp:413` `computeObjectiveHex` tail (nearest own-owned entry) | `ai_DrlFindOwnedObjectiveHex` `0043ba70(unit)` | **Not the owner.** `side = unit +0xb4` (`43ba97`); pointer `&cell.+0x98[side]` (`43baa0`); per cell: `[+0x98[side]] != 0` (`43babb`), then `00415680(col, row, unit, 0, 0) != 0` (`43bacd`), then `list8[side] > 0` (`43bad9 cmp [esi-0x58], 0; jg`). Returns the **first** match, column-major (col outer `[0x518630]`, row inner `[0x518634]`): the matched cell's hexId `[cell+0x0]` (`43bb0b..43bb23`); **99999** when none (`43bafe`). No distance term | (bytes) |
| R4 | `rules/ai_planner.cpp:741` scorer VP term gated on "no entry" | `004369e0` | `[+0x9c] + [+0x98] > 0` skips the VP term (`436b02..436b19 jg`). Otherwise `score += list8[other] * ([0x4f1a88] / 2) + list8[side] * [0x4f1a88]` (`436b30..436b55`). **Static f18 only; the owner is not read** | (bytes) |
| R5 | `rules/ai_planner.cpp:822` `findWeakEnemyObjectiveHexes` (walks entries, owner != side, `vpAt` sum > 0, empty hex) | `ai_DrlFindWeakEnemyObjectiveHexes` `00437520` | col `0..cols` × row `0..rows` (**inclusive** bounds, `jl`/`jge`), `00475620(col,row)` on-map (`43755c`); owner `!= unit side` (`437575..437582`; **owner 2 passes**); `list8[0]+list8[1] > 0` (`437584..43758c`); `[+0x98]+[+0x9c] <= 0` (`43758e..437596`); appends hexId; stops at 2000 (`4375a2`). Column-major. **No occupancy test** (the port's "empty hex" filter is its own approximation) | (bytes) |
| R6 | `rules/movement_flow.cpp:290` `alreadyOurs`, the per-step award | `45c736..45c784` (and `45c8d8..`) | owner `!= mover side` and `list8[0] & 0x7fffffff != 0` → submits an `'N'` no-op (`0044c790`, `44bbd0`). **No VP is awarded there.** The only award in the function is the final-hex `'E'` behind `list8[side] != 0` (`45c9b0`), `[+0x98[side]] != 0` (`45c9bd`), unit `+0xac == 0` (`45c9ca`) and the modal | (bytes; `raw-45c1e0-owner.txt`) |
| W1 | `rules/movement_flow.cpp:295` per-step write | `45c7b1`, `45c951` | owner ← mover side, every stepped hex, unconditional | (S26 bytes) |
| W2 | `rules/battle_state.cpp:163` `placeUnitInRosterOrder` | `412b1d` | owner ← occupant side | (S26 bytes) |
| W3 | `rules/retreat.cpp:254` | `45c7b1` through `0044d710` | owner ← unit side at the destination | (S26 bytes) |
| W4 | `rules/movement_flow.cpp:241` undo restore | none: Undo reruns `00412b90` and cannot un-own stepped hexes | port deviation, already recorded as a Stage 26 lead | (decomp) |
| S1 | `shell/save_file.cpp:368`, `:429`, `:553` | the original saves the `.MHX` with field 7 = live owner | see §5 | (S26) |
| S2 | `shell/battle_restore.cpp:176` | none | on-map check only | — |

Nothing else in `engine/src` reads or writes it (grep).

**So the split is uneven.** R3 and R4 stop reading state altogether (they become `MapHex::list18` reads). R1,
R2, R5 and R6 keep reading the owner but need list8 / f18 gates and the value 2.

Original `+0x98` readers with **no** `vpOwner` stand-in in the port (nothing to change now):
`00436ba0` `ai_ScoreHexDefensiveValue` (`436c40..436c4e`, same `sum > 0` skip as R4; unported), `00432570`
(`432812`, the overview map marks hexes with f18 sum < 1 and list8 sum > 0; decomp), `0045a7b0` (`45a7eb`,
#60), `0045a8a0` / `0045a960` (§3), `004701c0` (editor warning, §2), `00498810` (flee target, called from
`00497760` `4979f9` and `004975e0`; unported, #45), `45c9bd` (the exit gate, #76).

Original `+0x3c` readers with no `vpOwner` reader in the port:

| site | function | comparison (bytes) | port today | rests on the seeded invariant? |
|---|---|---|---|---|
| `4353fc..435411` | `00435300` | `+0x28` when owner `!= side` **and** owner `!= 2` | unported (`ai_planner.cpp:387` "unopened") | n/a |
| `4355ee..435601` | `00435480` | `-0x28` when owner `!= side` (2 included); `-10` when count `> 0` (`4355dc`) | unported | n/a |
| `4907b9..4907d3`, `490bee..490c07` | `00490430` | target-hex owner `== attacker side` → the "own hex" arm; else hostile (count tests follow, `490c0d cmp [+0x60], 2`) | `combat_eligibility.cpp` uses the first occupant's side | **yes**: equal only because an occupied hex has owner == occupant side, which the load pass establishes. For an empty target hex the original reads a stale owner; the port's empty-target arm was not compared here |
| `4979e0` | `00497760` | the unit's own-hex owner `== ebx` | unported (#45) | n/a |
| `45a8fb`, `45a9b4..45aa40` | `0045a8a0`, `0045a960` | §3 | unported | n/a |

## 2. Writers

**Owner `+0x3c`.** Absolute-address stores (S26 bytes): `412b1d` (`00412950` occupant loop), `413fa1` (loader,
field 7 raw), `45b5c5` (editor dialog), `45c7b1` / `45c951` (move executor). New this pass, from a scan of
every function that loads a cell-0 address (`0x636340..0x6363e7`) into a register, for stores whose base
field + displacement lands on `+0x3c`, `+0x98` or `+0x9c` (245 functions):

- **`49a19a mov dword ptr [edi+0x3c], 2`** in `0049a090` (bytes), the per-cell grid initialiser (also hexId
  `49a168`, list3 ← 99999, `+0x38` ← 5, list8 and list18 ← 0 at `49a1a1..49a1a7`). Called from `00412bd0`
  (`412bf1`), which the four loaders call first (`4050cd`, `4057ea`, `40bfe7`, and `412573` / `412659` /
  `4a0d94`). So every cell starts at owner 2, list8 0, f18 0, and the `.MHX` then overwrites the hexes it
  lists. Stage 26's "`00412bd0` only zeroes `+0x60`" missed the `0049a090` call.
- No other pointer-form store. The scan does not cover whole-record copies (S26 noted the pattern functions'
  save and restore of a cell) or a cell pointer passed into a callee.

**No battle-time writer stores 2.** `412b1d` and `45c7b1` / `45c951` store a unit's `+0xb4` (0 or 1).

**Cell `+0x98` / `+0x9c`.** Loader `4141b6` (field 18); editor `45b5cb` / `45b5d1` (copy of dialog values) and
`45b5e2` (← 1 for tool 0x17) (S26 bytes); reset `49a1a1..49a1a7` ← 0 (bytes). Nothing else.

- **`004c0320` does not write it.** `4c0488 mov dword ptr [eax+ebx+0x98], 0` has `eax = [0x7d0fc0]` (roster
  base, `4c0483`) and `ebx` = the unit's record offset, the same base as the `+0x8c` / `+0x94` / `+0xb0`
  stores just above (`4c0456..4c0476`). It clears the arriving unit's arrivalTurn so `00412950` (`4c04bb`)
  admits it. (bytes) The #76 research note should be corrected.
- `0044cfa0` (the `'E'` handler) holds no reference to `0x6363d8/dc` (the 13 + 11 abs32 sites are all listed
  in `stage26-evidence/cell-98-sites.txt`). (S26 bytes)
- `0045a7b0` writes `+0xa4` (`45a85e`, a per-hex counter) and list8, not `+0x98`. (bytes for the sites)

**What field 18 means.** Two sets of evidence, both true of the same flag:
- *Supply hex:* the editor warning at `004701c0` scans `[+0x98]` and `[+0x9c]` over all cells and, unless
  both sides have one, shows "You have not yet placed supply hexes for both sides…" (`0x4f6258`) (bytes);
  editor tool 0x17 sets it (decomp); the flag drawer draws a distinct icon for it and never a VP flag
  (decomp); `00498810(side, unit)` picks a routed unit's flee target among hexes with `[+0x98[side]] != 0`
  (`498883`) (bytes).
- *Exit hex:* `45c9bd` requires it for the "exit the board for %d victory points" prompt (bytes); 908
  (hex, side) pairs pass both cell gates, 316 on the outer row or column (#76 comment, corpus).

So it is the side's supply source, and a unit may leave the board through it. Name the port accessor for
what the designers called it (`isSupplyHex(hex, side)`), with the exit use in the comment. `MapHex::list18`
stays the storage.

## 3. What reads the owner, and how a side's VP is scored

**Original VP accumulators** (every abs32 reference to `0x7d0fb0/b4`, `0x4ec1a4/a8`, `0x7d0fb8/bc`; bytes):

| cell | role | battle-time writers |
|---|---|---|
| `[0x4ec1a4 + side*4]` | the `.SCF` / `.SAF` `VP=` pair (`g_CurrentSaveStem + 0x84c`); editor-set | `44d02b` (exit), `45a90a` (accrual), `46247e` / `4626cc` (combat) |
| `[0x7d0fb0 + side*4]` | `victory_pts`; **seeded from the `VP=` pair at load** (`405512..405522`, `4059ca..4059da`); the grade reads it (`430da3`) | `44d045`, `45a903`, `46248e` / `4626dc` |
| `[0x7d0fb8 + side*4]` | saved (`40a7c1`), read by `004306e0` (`430a2c`); the only battle-time writer is the accrual | `45a911` |

**`0045a8a0(side)`** (bytes, `45a8a0..45a951`): for every col < `[0x518630]`, row < `[0x518634]`, column-major:
1. `[+0x98] + [+0x9c] != 0` → skip the hex (`45a8e5..45a8ea`).
2. `0045a960(col, row, side)` (`45a8f3`).
3. owner `== side` (`45a8fb cmp [ebx-0x60], edi`; `ebx` = `&cell.+0x9c`, so `-0x60` = `+0x3c`) →
   `v = list8[side]` (`45a900`, read **after** step 2); `[0x7d0fb0+side*4] += v`, `[0x4ec1a4+side*4] += v`,
   `[0x7d0fb8+side*4] += v` (`45a903..45a911`).

Caller: `004bf710` (turn advance) at `4bf7bf`, with `[0x5f3164]` (the current player, before the phase
flip at `4bf7c7..`), skipped when `[0x4ed160] != 0` (`4bf7b0`). So **each `004bf710` call adds, for the
player current at entry, `list8[side]` of every non-supply hex it owns.** No occupancy test, no "newly
captured" test. `004bf710` has 11 call sites (bytes, xref): the three loaders (`40567c`, `405b13`, `40c5ab`),
`44d16b`, `46c81c`, `477373`, `4b6e89`, `4b702d`, `4c0006`, `4c214b`, `4c47e3`. **Not traced:** whether the
load-time call accrues once before the first half (the `[0x4ed160]` clear at `405744` sits after the
`40567c` call in address order), and which of the other sites are half-ends. The accrual port must pin that.

**`0045a960(col, row, side)`** (bytes, `45a960..45aa67`): runs only when the turn-schedule phase cell
`[0x7d0d20 + idx*0x14] == 0` (day, `45a96e`), the hex is not a supply hex (`45a9a1..45a9ae`), owner `!= 2`
(`45a9ba`) and `list8[0] + list8[1] > 0` (`45a9c9..45a9d3`). Then `0045aa70(owner, col, row, 5)` (`45a9de`;
decomp: 1 when a unit of a side other than the owner stands within 5 hexes):
- non-zero: for `i == side` with owner `== side` only, `list8[side] += min(5, round(list8[side] * [0x5811a8]))`
  (`45a9fc..45aa1e`, `00475280`), and a result over 100 is stored as **50** (`45aa20..45aa25`);
- zero, owner `== side`: both `list8[0]` and `list8[1]` decrement, floored at 0 (`45aa48..45aa5e`).

So hex values move during the battle: contested held hexes grow, quiet ones decay to nothing. `0045a7b0`
(melee tails, #60) is a third list8 writer.

**Port today.** `awardVp` has three callers: the two combat terms (`combat.cpp:1973/1975`, `00462190`) and
the per-step award in `executeMovePath` (`movement_flow.cpp:316`), which pays `list8[side]` once when a
stepped hex was not already the mover's. There is no accrual, no value drift, list8 is read from the
immutable `ScenarioMap`, and `vpAccrued` is not seeded from `VP=` (grep: `awardVp` and the save reader are
its only writers). `[0x5811a8]`, the growth factor, is not in the image (BSS); its loader was not chased.

**Double-award under seeding.** With the owner seeded and today's award kept:
- No hex pays twice. `alreadyOurs` becomes true for every start hex the side owns by field 7 or by
  occupation, so the award fires on fewer steps, never more.
- What changes: a side no longer collects `list8` for walking onto a VP hex it owned from the start (today
  the map is empty, so the first step onto any VP hex pays). Corpus (non-supply VP hexes): 717 start at
  owner 0, 676 at owner 1, 366 at owner 2 (`owner_corpus.log` cross-tab: 330+385+2, 296+380, 366).
- CHANCE5 1409 (list8 15,5) and 1817 (5,5): side 1 units stand on them; field 7 says 0. Seeded, side 1 owns
  them. Under the original they pay side 1 5 each on every `004bf710` call made with side 1 current (subject
  to the `0045a960` drift); under the port they pay nothing until a side 0 unit steps there (+15 / +5 once).
- So seeding is safe for the port's totals but does not make them faithful. The faithful score is the
  accrual, which **needs** the seeded owner (hexes held from the start pay every half).

## 4. What "unowned" (2) means to each reader, and the port representation

| reader | owner 2 |
|---|---|
| flag `0045ae60` / `0045b110` | its own third sprite (`005a8bb0`; `005aca30` in the value mode). A VP hex nobody owns still shows a flag (decomp) |
| `0043b2f0` | counts for neither side (bytes) |
| `00437520` | **is** a candidate: "not mine" (bytes) |
| `00435300` | excluded explicitly: `cmp eax, 2; je` (`43540c`) (bytes) |
| `00435480` | counts as "not mine": −0x28 (bytes) |
| `00490430` | "not mine" → hostile arm; only matters for an empty target hex (bytes) |
| `0045a960` | no drift (`45a9ba`) (bytes) |
| `0045a8a0` | pays nobody (bytes) |
| move executor `45c736` | "not mine" → the `'N'` sync when list8[0] is non-zero, then the store (bytes) |

Port: keep the sparse map, **absent entry == 2**. It is exact because nothing stores 2 after load. The
readers that must treat absence as a value (R1's third sprite, R5's candidate) need to walk the map's
hexes, not the entries. An accessor `ownerAt(hex)` returning 0 / 1 / 2 keeps that in one place.

## 5. Save format

- Now: `[vp] vpowner=hex:side,…` sorted; validation `side(owner)` and `0 <= hex < 10000`
  (`save_file.cpp:368`, `:429`, `:553`). `list8` / `list18` come from the scenario map at restore.
- After seeding the same key carries more entries (field 7 is 0 or 1 on about 125 hexes a map on average:
  27,006 of 615,462). **No new key and no version bump are needed for the split**: f18 is static scenario
  data and is not saved; 2 is never stored, so "absent" still round-trips.
- Old saves (written before seeding) hold only stepped and placed hexes. Restore rule that is exact for new
  saves and the best available for old ones: baseline = field 7 where it is 0 or 1; overlay the saved
  entries; then stamp each on-board unit's hex with its side (the invariant, so harmless on a new save).
  Bound for an old save: a start hex whose occupant differed from field 7 and has since moved away reads
  field 7 (at most the 389-hex class). If Andy wants old saves refused or flagged instead, that is a
  version bump; it is not required.
- `battle_restore.cpp:143` already builds the authored state with `buildBattleState(scenario)`, so the
  baseline is available there without a new input.
- Not in scope, but it will bite the accrual port: list8 becomes mutable (`0045a960`, `0045a7b0`), and that
  does need saved state.

## 6. Campaign battles 2+ (`004057a0`, `405a1d`)

- `00449ba0` takes `loader_ReadNscScenario` unless `g_IsCampaignGame != 0 && g_CampaignBattleNum != 0`,
  then `004057a0` (decomp, `00449ba0:81-85`).
- The roster for that battle is rebuilt earlier by `loader_ReloadRosterDatabase` `004aa7d0`, called from
  `ui_WeaponsWndProc` `004cb650` with `g_NextBattleName` (decomp, `004cb650:109`); it reads the next
  battle's tables through the same `.UDT` field parser `00405ff0` (call site `4aaa49`, S26 bytes). So at
  `405a1d` the roster's `+0x8c` / `+0x98` / `+0xb4` are the next battle's `.UDT` columns, and the pass
  behaves as in battle 1. (decomp; the order of the two calls across the campaign screens was not traced
  in bytes.)
- Bound: decompiler-only, and it assumes nothing between `004aa7d0` and `004057a0` rewrites `+0x8c`. The
  port has no campaign flow to diverge, so nothing rests on it today.

## 7. Smallest correct port change (not written)

**Load seeding rule** (`buildBattleState`, which already has the `ScenarioSet` and its map):
1. For every map hex with `u7 == 0 || u7 == 1`: `vpOwner[hexId] = u7` (`413fa1`). `u7 == 2` → no entry.
2. Then for every at-start unit placed on the board (`arrivalTurn == 0`, on-map hex), in roster order:
   `vpOwner[unit.hexId] = unit.side` (`412b1d`; last roster unit wins, and the corpus has no mixed stacks).
   Pending reinforcements and off-board units are skipped (`412abb`, and no cell matches 99999).

**Reads** (port site → new read):
1. `map_renderer.cpp:497` → draw only when `list8[0] != 0 || list8[1] != 0` and `list18` is `{0,0}`; sprite
   by `ownerAt(hex)`. The neutral (owner 2) sprite and the supply icons are new art lookups: **check
   whether the chrome sheet has the `005a8bb0` cell before promising this in the pick-off**; if not, draw
   nothing for 2 and file it.
2. `ai_planner.cpp:217` → `sum list8[s]` over hexes with `ownerAt == s`; ratio `sumA / sumB`, 1000.0 when
   `sumB == 0`. `computeStrategyCandidate` has no map argument today (`AiMapContext` exists on the other
   scorers), so this changes a signature and two callers. Minimum if that is unwanted: count only entries
   on VP hexes; it still needs the map.
3. `ai_planner.cpp:413` → `0043ba70`: first hex in column-major order with `list18[side] != 0`,
   `list8[side] > 0` and the `00415680` admission; no owner read. Returns 99999 when none in the original;
   the port returns `fromHex`. **This changes AI behaviour** (first-in-scan supply hex with a VP value, not
   nearest owned hex) and needs `00415680`'s port counterpart named in the brief. It is the row most
   likely to be more than a pick-off; the alternative is to leave it as the documented approximation and
   only stop it reading seeded non-objective hexes (gate the existing loop on `list18[side] != 0 &&
   list8[side] > 0`).
4. `ai_planner.cpp:741` → `list18[0] + list18[1] < 1` from the map. Pure static read; no state.
5. `ai_planner.cpp:822` → walk map hexes column-major; `ownerAt != side` (2 included), `list8` sum > 0,
   `list18` sum < 1; cap 2000. Keep or drop the port's "empty hex" filter explicitly (the original has
   none).
6. `movement_flow.cpp:290..316` → unchanged in this stage. The award stays wrong in the #76 way; seeding
   only makes it fire less.
7. Save / restore → the baseline-overlay-stamp rule of §5.

**Order matters:** land the reader changes before (or with) the seed. Seeding first reproduces the three
regressions #77 lists.

**Tests.**
- Seed unit tests on a synthetic map: field 7 0 / 1 / 2 on empty hexes; an occupant overriding field 7;
  a pending reinforcement and an off-board unit not stamping.
- Corpus test (needs `CWG2_DATA`): over the shipped scenarios, count hexes where the seeded owner differs
  from field 7 → **389 hexes in 21 maps**; CHANCE5 **1409 and 1817** seeded to side 1 with field 7 == 0;
  field 7 distribution 13,269 / 13,737 / 588,456 as the control that the test reads the right column.
  (`owner_corpus.py` is the reference; it counts 213 maps / 13,332 on-map units / 12,869 occupied hexes.
  Check that the port's scenario loader accepts the same 213 before pinning the totals.)
- Reader tests: a unit's own non-VP hex draws no flag; a supply hex draws no flag; R4's term is present on
  an occupied non-supply hex and absent on a supply hex; R5 returns an unowned VP hex and skips a supply
  hex; R2's 1000.0 arm.
- Save: round-trip with seeded entries; an old-format fixture (entries for stepped hexes only) restores
  with the field 7 baseline.
- Fixtures that fake f18 through `vpOwner` and will move: `ai_planner_test.cpp` (22 references: `9998` /
  `9999` strategy tie-break entries at 437, 570, 607, 646, 662, 680, 768, 829; objective entries at 769,
  782, 791-792, 830; scorer at 1110-1120; weak-objective at 1444-1447, 1594-1595), `ai_turn_test.cpp:1243`,
  `map_renderer_test.cpp:966-967`. The strategy tests put an entry at hex 9998 / 9999, which is off any
  map; a list8-weighted R2 makes those entries count for nothing.

- Other tests that touch `vpOwner` (nine more test files; `movement_test.cpp` has 14 references): most set an entry and
  check a writer, and do not move. The ones that assume an empty map at start will: `movement_test.cpp:893-894`
  and `:1047` (`count(...) == 0` after undo, including the mover's own start hex) and the capture cases at
  `:962-1064` (first step onto a VP hex pays). Whether they move depends on how each fixture builds its
  state.
- **Trap: `MapHex::u7` defaults to 0** (`gamedata/map.h:33`). A hand-built test map would seed every hex as
  side 0's. Default it to 2, the original's reset value (`49a19a`), in the same change.

**More than a pick-off:** reads 2 and 3 (AI behaviour and a signature), the neutral flag art, and the
grind / AI deltas that follow. The seed, reads 1 (without the neutral sprite), 4 and 5, and the save rule
are a pick-off.
