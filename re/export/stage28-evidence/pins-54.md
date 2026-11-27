# Pins for #54 part 1: leader health rescale (`0044b8b0` / `0044b8f0`)

Labels: **B** = byte-verified (raw disassembly of `gamefiles/WIN95/Cwg2.exe` via
`re/export/stage15-evidence/disasm.py`), **D** = decompiler-only (`re/export/decomp/`),
**I** = inferred. One pass; nothing here was re-derived from an earlier note unless cited.

## 1. The rescale itself

- **B** `0044b8f0(stat, health)` (`44b8f0..44b90d`): `eax = health - 0x63; cdq; sub eax,edx; sar eax,1`
  (signed truncating /2), `+ 0x64`, `imul stat`, `cdq; idiv 100` (signed truncating).
  Result `stat * (100 + trunc((health - 99) / 2)) / 100`.
- **B** `0044b8b0(block)` (`44b8b0..44b8ef`): three calls, each re-reading `[block+0x78]` as health:
  `+0x70` (`44b8b8` read, `44b8cb` write), `+0x6c` (`44b8c8`/`44b8de`), `+0x68` (`44b8db`/`44b8eb`).
  It writes only those three dwords. `+0x78` (health) and `+0x74` are not touched.
- **I** (arithmetic on the pinned formula) factor/100: health 98, 99, 100 -> 100 (identity);
  97 -> 99; 80 -> 91; 70 -> 86; 59 -> 80; 61 -> 81; 41 -> 71; 1 and 0 -> 51.

## 2. The three call sites in `0044aed0` (`44aed0..44b218`)

Order of events, all **B**:

1. `44aef7..44af17`: `rep movsd` of 0x28 dwords from `g_LeaderTable[roster+0x70]` into the global
   scratch block `0x5028e0`. Unconditional.
2. `44af19 cmp [roster+0xc0],0x1869f; je 44af5e`. When not 99999: `44af25..44af54` copies the leader
   at `g_OrgTable[roster+0xc4].+0x68` (attached org's commander) over the same scratch, whole
   record, and sets the local flag `[esp+0x10] = 1` (`44af56`). No difficulty test, no guard on the
   commander index.
3. **`44af5e push 0x5028e0; 44af63 call 0044b8b0`**. This is the join of both paths (the `je` at
   `44af23` lands on `44af5e`), so it runs exactly once per call, on whichever record was copied:
   own leader, or attached-org commander. It is unconditional (no difficulty gate, no side gate).
4. First blend (part 3), `44af6b..44b0a3`. Neighbour record copied to a stack block `esp+0x14`
   (`44afb6..44afd2`), **`44afd9 call 0044b8b0`** on that stack copy, then the blend into
   `0x502948/0x50294c/0x502950` (scratch `+0x68/+0x6c/+0x70`).
5. Second blend (part 3), `44b0a9..44b191`. Neighbour org commander copied to the same stack block
   (`44b11f..44b140`), **`44b147 call 0044b8b0`**, then the blend.
6. Clamp `[1, 99]` of scratch `+0x70`, `+0x6c`, `+0x68` (`44b197..44b209`): upper bound first
   (`cmp 0x63; jle`), then lower (`cmp 1; jge`).
7. `44b209 mov eax,0x5028e0; ret` (single exit).

Consequences:

- **B** Every path returns the same block and that block has been through exactly one rescale by
  its own health (`44af63`). Each blended neighbour is rescaled by its own health exactly once
  (`44afd9`, `44b147`) before it is mixed in. No path skips the rescale; no path applies it twice
  to the same record.
- **B** Order: copy -> (override copy) -> rescale -> blend(s) -> clamp. The rescale is before the
  clamp, so a rating of 1 at health <= 97 becomes 0 and is clamped back to 1; a rating of 99 at
  health 80 is 90 (no clamp interaction at the top).
- **B** The rescale acts on copies only: the global scratch `0x5028e0` and the stack block. Neither
  call site passes a `g_LeaderTable` pointer, and the scratch is refilled from `g_LeaderTable` at
  the top of every call (`44af17`), so the rescale is not cumulative and the stored leader record
  keeps its raw u6/u7/u8.
- **B** The returned block's `+0x78` is the copied record's raw health (own leader, or the
  attached-org commander when attached). `00475450` reads it (section 5).

## 3. Part 3 gate only (not walked)

All **B**. The byte `[0x5f3df8]` is the difficulty (0/1/2 Beginner/Intermediate/Advanced:
`re/notes/menu.md` cmd 0x9c5d/e/f; same byte as `466193`, `4665b6`).

- First blend runs when all hold: `44af70 cmp [roster+0xdc],0; jle 44b0a9` (roster `+0xdc` > 0),
  `44af7e cmp byte [0x5f3df8],0; je 44b0a9` (difficulty != 0), `44af93 call 0044acf0(unit)`,
  `44af9b cmp eax,0x1869f; je 44b0a9` (a partner unit exists). Inside it branches on roster
  `+0xdc` == 1 / == 2 (`44afed`, `44b044`) and on the partner's `+0xb0` == 1 (`44aff2`, `44b04e`).
  It is **not** gated on the attached flag.
- Second blend runs when all hold: `44b0ae cmp [roster+0xe0],0; jle 44b197` (roster `+0xe0` > 0),
  `44b0bc cmp [esp+0x10],0; jne 44b197` (the unit is **not** attached), `44b0c7 cmp byte
  [0x5f3df8],0; je 44b197` (difficulty != 0), `44b0dc call 0044ade0(unit)`, `44b0e4 cmp
  eax,0x1869f; je` (found), `44b0fb..44b110` (that unit's `+0xc4` in `[0, g_NumOrgs)`).
- So the precise port bound after part 1: "at difficulty != 0, the blends at `44af7e..44b0a3`
  (roster `+0xdc` > 0 and `0044acf0` != 99999) and `44b0c7..44b191` (roster `+0xe0` > 0, unit not
  attached, `0044ade0` found with an in-range `+0xc4`) are not ported". At difficulty 0 the block
  is exactly: record, rescale, clamp.

## 4. The other three callers of `0044b8b0`

- **B** `44b366`, `44b45c`, `44b68b` are all inside one function, `0044b220..44b795`
  (`input_BuildSelectedUnitInfo`, unitsel.c per its trace strings), a display twin of `0044aed0`
  that builds into a different global, `0x502840` (slots `0x5028a8/ac/b0`). Callers: `49bb12`
  (in `0049ba10`) and `49d837` (in `0049d7e0`). Both are unit-panel draw code (unitbox.c).
- **D** Differences from `0044aed0`: the attached-org override is taken only when the unit's side is
  `g_CurrentPlayer` or the commander's leader `+0x8c` != 0; the first blend also needs
  `org[roster+0x8].+0xd4 != 0`, the second needs it to be neither 0 nor 1. Same rescale placement
  (primary block once at `44b366`; each neighbour once).
- **D** `0049ba10` prints the three slots from `0044b220` and, beside each, the signed difference
  from `0044b7a0`'s block (`0x5027a0`). `0044b7a0` is a third builder: copy, conditional override,
  clamp, **no rescale and no blend** (callers `49ad00`, `49bb05`, `49d726`). So the panel shows
  "effective rating" and its delta from the raw rating; a wounded leader shows a negative delta.
  `0049d7e0` draws a bar from the `0044b220` block.
- **Port counterparts:** none. `engine/src/shell/screens/battle_hud.cpp` draws the leader name and
  portrait only (it cites `0044b7a0` for the name lookup); there is no leader-rating readout. Issue
  draft A.

## 5. Health source

- **B, cited not re-derived:** `re/notes/combat.md` "Q10. Leader live health": `.LDR` reader
  `00407040` jump table stores f9 -> `+0x74`, f10 -> `+0x78`; `00462b80` subtracts from `+0x78`,
  `00462cf0` bands it, the mint writes 99 to both.
- **D** `00492e90` (`combat_DrlLeaderDeathCheck`) decrements `g_LeaderTable[idx*0xa0 + 0x78]` and
  floors it at 0; its asserts name the field `gLeaderTable[ldr_ptr].curr_health` and allow 0..100.
- **Port:** `LeaderState::health` (`engine/src/rules/battle_state.h`, "+0x78, live health = .LDR
  f10") is loaded from `.LDR` field 10 (`gamedata/roster.cpp`), copied in `buildBattleState`,
  decremented by the wound roll in `rules/leader_replacement.cpp` (`leader.health = max(0, health -
  dmg)`), set to 99 on a minted leader, and round-tripped by `shell/save_file.cpp` (`health=`). It
  is the same quantity as block `+0x78`. No new state is needed for part 1.

## 6. Readers

Original callers of `0044aed0` (24 call sites in 23 functions; `--xref 44aed0`; `004651c0` calls it twice) and the port reader
for each. Slot from the decompilation (**D**) unless the note cited pins it.

| Original | Slot | Port reader (all through `leaderInfluenceValue`) |
|---|---|---|
| `00467860` morale refresh | +0x68 | `refreshUnitMorale`, `combat.cpp` (`kMoraleBlend`) |
| `00466190` fire term 1, difficulty != 0 arm | +0x68 | `fireEstimateBaseTerm`, `fire_terms.cpp` (used by `combat.cpp` firepower and `fire_estimate.cpp`, hence the AI scorers and HUD estimate) |
| `00466b80` stat roll, success probability (difficulty-2 arm) | +0x6c | `leaderU7For` -> `statDamageSuccessProbability`: `applyTerrainStatDamage`, `applyHotLeadStatDamage` (`combat.cpp`), `statFieldRecovery` (`orders.cpp`), `rollFoundBranchStats` (`retreat.cpp`) |
| `00465100` Charge readiness | +0x6c | `chargeReadiness`, `combat.cpp` (`u7`, `kSeverityBias`) |
| `00466640` rest/dig-in cap | +0x6c | `applyRestDigInCap`, `orders.cpp` |
| `00466a80` rest recovery (stat8) | +0x6c, trace log only | n/a (the value is only printed; p comes through `00466b80`) |
| `004651c0` "too beat up" gate (2 sites) | +0x6c, +0x70 | `meleeDifficultyGatePasses` call in `combat_eligibility.cpp` (both slots) |
| `00464f70` attack number | +0x70 | `attackNumberCore`, `combat.cpp` (`leaderStat`; behind `calcAttackNumber` / `calcAttackNumberAtHex`) |
| `004677a0` org/health break point | +0x70 | `routCheck`, `combat.cpp` (`leaderRaw`, the breakPoint term) |
| `00463df0` rout check (`463dfc`, the combinedScore term) | +0x70 | `routCheck`, same `leaderRaw` read (one port read serves both originals) |
| `00466e40`, `00466ff0` routed settle | +0x70 | `settleScaledN`, `orders.cpp` (its PORT BOUND comment names #54) |
| `00466730`, `00466870`, `004669a0`, `004671a0`, `00467340` | block built, no slot read in the decompile | n/a (the call's result is unused there; the p input comes through `00466b80`) |
| `00464e00`, `004650b0` (callers `464cfb`, `464dd4`, `464d08`: morale-bar colour) | +0x70, +0x6c | not ported (`battle_hud.cpp` uses one fixed colour, by its own comment) |
| `0045df00`, `0045e100` march org/health fatigue (callers `45c644`, `45c633`) | +0x6c | not ported (`re/notes/combat.md` "movement-fatigue pair"; no port reference) |
| `00475450` "check leader levels" (callers `416a3f`, `416aec`) | +0x78 (health < 61 -> modal 0x67) | not ported (`re/notes/orders.md` "Stage 14 T1: empty-hex left-click precedence") |
| `0049c5e0` expanded stat block | +0x6c | not ported (display) |

Port facts for the implementer:

- `leaderInfluenceValue` (`engine/src/rules/combat.cpp`) is the only reader of `LeaderState::u6/u7/u8`
  in `engine/src/rules` and `engine/src/shell` (grep for `.u6`/`.u7`/`.u8`: the other hits are
  load, save, restore, the mint, and `BattleUnit::stat7/8` from `.UDT` u7/u8, which is a different
  record). `leaderU7For` is a thin wrapper over it. Nothing bypasses the accessor.
- Stage 23's `0044acf0` users (`commandingHqUnit` / `commandingHqNearInLine`, `org_chart.cpp`) do not
  read leader ratings; they only feed the +15 / 3.0 terms. They matter to part 3 (the first blend's
  partner is `0044acf0`), not to part 1.
- `ai_planner.cpp` has no direct leader read; it reaches the block only through
  `fire_estimate.cpp` -> `fireEstimateBaseTerm` and the shared eligibility gate.

## 7. Evidence that can test the rescale

- **No dump covers it.** `re/dumps/dyntrace-oracle-w3` and `re/extracted/dyntrace-oracle-w3` hold
  the unit roster (`g_UnitDataTable`), a 60-byte scratch at `0x6026a0`, `0x519e30` and `0x602694`
  only; `g_LeaderTable` (`[0x7d0d04]`) and the `0x5028e0` block were never dumped.
  `re/extracted/dyntrace-2026-07-11/leader_*.bin` is `g_CombatLeaderTable` (`0x5f44c8`, stride
  0x68), a different table.
- HARDEE1 (the w3 scenario): `HARDEE1.LDR` has one wounded row, leader 60867 "S.S. Fry" (f10 = 80),
  but no `HARDEE1.UDT` unit has him as own leader and no `HARDEE1.ORG` row has him as commander, so
  the dumps only exercise the identity case. That is why all 46 units matched without the rescale.
  BULL1 (the 2026-07-11 scenario) has no row below 99.
- **Corpus, static inputs (usable in a test):** of the rows with f10 != 99, 5 are read by a unit
  through the attached-org path: `STONES1..5` (incl. `STONES3H`), unit 2035 "Harlan's Bde",
  `.UDT` f22 = 60645 ("3rd Division"), commander 60867 S.S. Fry, u6/u7/u8 = 80/80/80, health 80.
  Expected block: 80 * 91 / 100 = 72 in all three slots (the port reads 80 today). The unit's own
  leader (60878, health 99) happens to be 72/72/72 too, so this row shows that a rescale happened on
  the commander's record and nothing finer: 72 comes out the same for truncation or floor and for
  `- 99` or `- 100`. The discriminating inputs belong in the helper's unit test (section 8). 8 more are own-leader readers, all in
  `SAVEGAME/TUTOR2` (units 2001, 2011, 2014, 2015, 2016, 1004, 1002, 1006; healths 62..93).
  Everything else is unreferenced by a unit (111 rows) or commands an org no unit is attached to
  (13 rows).
- **Corpus, weak behavioural evidence:** `SAVEGAME/TUTOR2.UDT` f9 is the original's stored stat9
  for those 8 units. The rescale moves the `00467860` result by 1-2 points there, but the terrain,
  history and weapon terms and the time of the last refresh are not recoverable from the save
  offline; a residual check with only the stat and attrition terms does not discriminate (tried:
  residuals for wounded and healthy units overlap). Not an oracle for this.
- So the fidelity basis for part 1 is the bytes (sections 1-2) plus one independent check; an
  oracle session is not needed for the formula. If Andy wants executable confirmation, the
  cheapest is a STONES1 session reading unit 2035's leader panel (section 4: the panel prints the
  rescaled value and its delta; expected 72 with delta -8 at difficulty 0, and only the delta
  discriminates; the override in `0044b220` needs the unit's side to be the current player).

## 8. Smallest correct port change

In `leaderInfluenceValue` only: after selecting the record (own leader or attached-org commander)
and reading `raw`, apply `raw = raw * (100 + (leader.health - 99) / 2) / 100` with C++ `int`
arithmetic (both divisions truncate toward zero, as `cdq; sub; sar` and `idiv` do), then the
existing `std::clamp(raw, 1, 99)`. Inputs: the selected `LeaderState`'s `u6/u7/u8` and `health`.
No signature change, no new state, no save-format change. Put the helper next to the accessor
(e.g. `leaderHealthRescale(int stat, int health)`) so part 3 can call it on the neighbour records.
The unresolved-leader case stays 0 -> clamp 1. Update the PORT BOUNDS comment in `combat.h` and the
comments in `combat.cpp` (accessor and break point) and `orders.cpp` (`settleScaledN`) to drop the
rescale and state the part-3 bound as in section 3.

Tests: a unit test of the helper with inputs that separate the variants: stat 99 at health 80 ->
90 (floor of -19/2 would give 89), stat 99 at health 98 -> 99 and at 97 -> 98 (`- 100` would give
98 and 98), stat 99 at health 0 -> 50 (51 * 99 / 100; a factor of 50 gives 49), health 100 and 99
identity, stat 1 at health 80 -> 0 -> clamp 1. A [corpus] smoke test on STONES1 unit 2035
(72/72/72). A wound-then-read test (health drops, the same unit's slots drop). Mutations for the gate: `/2` rounding direction, `- 99` vs `- 100`, rescale
after clamp, rescale on the own leader when attached.

## Issue drafts (out of scope for part 1)

- **A. Leader-rating readout on the unit panel.** `0049ba10` prints `0044b220`'s three slots and the
  delta from `0044b7a0`'s raw block; `0049d7e0` draws a bar from the same block. The port HUD has
  neither. Not new as a gap: `battle_hud.h` already records the `0049ba10` sub-draws as deferred;
  what is new is what they show. Needs `0044b220`'s extra conditions (side / leader `+0x8c`, org `+0xd4`) pinned from
  bytes.
- **B. `00475450` "check leader levels" on a move order.** Block `+0x78` < 61 asks modal 0x67 (Yes
  replaces the leader through `combat_DrlSelectAndReplaceLeader`); No returns 0 and the order is
  refused. Already noted as unported in `re/notes/orders.md`; related to #48.
- **C. March fatigue `0045df00` / `0045e100`.** Unported movement mechanic that reads block `+0x6c`;
  it will inherit the rescale once ported.
- **D. Morale-bar colour `00464e00` / `004650b0`.** Reads `+0x70` / `+0x6c`; port uses a fixed colour.
