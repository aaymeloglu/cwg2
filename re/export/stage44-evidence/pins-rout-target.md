# Stage 44 pins (TARGET): where a routed unit flees, and the move (`00497760`'s helpers) (#45)

One pass over the bytes of `00497eb0`, `00498650`, `00498710`, `00498810`, `00498000`, `0044acf0`, `00474650`,
`00475620`, `004748a0`, the flood `0045e520` (`45e700..45e8e7`), `00414e30`'s Flee tail (`415140..4151e6`),
and the executor `0045c1e0`'s path call and step loop (`raw-45c1e0.txt`, stage16). `00497760`'s own control flow,
its exits, notices and callers are in `pins-rout-body.md`; this file cites it and pins only the helpers.
Labels: (bytes), (decomp), (corpus), (dump). Roster `[0x7d0fc0] + unit*0xf8`; map cell `0x636340 + (col*100+row)*0xa8`;
the reach table `0x529350 + (col*100+row)*0x10` (cost; `+0xc` predecessor), 99999 = unreachable.

## Headline findings

1. **The flee state is a persistent mode, not scratch.** Roster `+0xe4` = mode (0 none yet, 1 toward the HQ
   partner, 2 toward a supply hex) and `+0xe8` = the mode-2 target hex (99999 none). They are `.UDT` fields 30
   and 34 (loader `00405ff0`: `piVar6 = rec+0x90`, f30 → `[0x15]` = `+0xe4` clamped to 0..2 else 0, f34 → `[0x16]` =
   `+0xe8` kept if 0..9999 else 99999) (decomp); the save writer `00407be0` emits both (`407ed8`, `407ef8`) (bytes).
   This corrects orders.md:233 ("1 = retreat hex found, 2 = trapped") and resolves combat.md:1329's "FLEE mode"
   dead end: the persistent driver is this state plus the half-start sweep (body §8).
2. **00497eb0 is the "has reached its flee target" test** (bytes `497eb0..497f58`): mode ∉ {0, 1} and `+0xe8` equals
   the unit's hex or one of its six neighbours (`00474650` order). Mode 1 never passes it, so a unit heading for
   its HQ is never removed by it. Inputs: `00475510` (col*100+row), `00474650` (neighbour, −1 off the grid). No RNG.
3. **Player terms: a routed unit runs to its commander, then to its own supply train, then leaves the field.**
   Mode 2's target is the side's supply hex (`.MHX` f18, cell `+0x98[side]`, port `isSupplyHex`), the hex the
   tail notice 257 calls "the supply train". Worked example in §2.
4. **`00498810` has a latch bug: it can skip the cheapest supply hex, or every one** (bytes `4988fb..498951`). A
   candidate that loses stays latched and is scored again in place of every later directly-enterable supply hex,
   until a refused one's neighbour wins. If the first is enterable but unreachable, the target is 99999 and a
   half-start flight becomes the no-path surrender (body §3). Needs Andy's ruling (Q1).
5. **Stage 27's lead is refuted: the flight never stops on the attacker's vacated hex** (bytes). `00498000` has
   no `[0x519e74]` test, but the flood that builds the path prices a step into `[0x519e74]` (attacker) or `[0x519e70]`
   (defender) at 99999 while `g_AttackInProgress` is set (`45e7c0..45e7d9`), and `00498000` only walks back along
   that path. So the flee cannot end on the attacker's hex; #51's open refusal closes. The window still matters:
   a lifted attacker is off its cell, so it projects no ZOC (`45d860` reads the cell), and the flee must still run
   with the attacker lifted at the lifting wrappers (body §7).
6. **A partner trapped earlier in the same attack sends the unit toward hex 0000** (bytes `498650..49870a`;
   `00475620` decomp): its `+0x8c` −1 splits to
   (0, −1); of its neighbours only (0, 0) passes `00475620`; if hex 0000 is reachable the unit's HQ leg heads for the
   top-left corner. Needs Andy's ruling (Q2).
7. **The move is the ordinary executor with `useFlee` = 1, and the port cannot serve it as is.** The flee costs
   the TERRFX **Flee** column (≠ Move in 169 of 480 rows, corpus), has no MP budget in the decision flood (1000),
   excludes the two combat hexes, ignores the port-only stack-pair transit rule, and runs for a routed unit, which
   both the port's flood and executor refuse. Scope check below.
8. **RNG:** none in any target helper or the flood (bytes, xref census of `00486aa0`, `004c9200`, `004df000`). The
   executor draws only in the march-fatigue pair, and only for a flight **inside an attack** (`45c5ff`); a half-start
   flight skips it. That is #112's (unported) and the rout voice's CRT pick (av.md:381).
9. **Equal-cost routes leave the flood in insertion order, not by hex id** (decomp `0045e340`): the port's heap
   breaks ties by hex id, which can change the path and so the stop hex. The flee flood must match (§4).
10. **One corpus datum:** the shipped save `SAVEGAME/TUTOR2.UDT` row 23 (unit 1002 "23rd VA Reg", side 0) is routed
   (f17 = 2), formation 0, supply 0, MP 0, mode 2, target 1923, and 1923 is a side-0 supply hex (`TUTOR2.MHX` f18
   `1,0`). The five w3 dumps show only the start state (0, 99999) for all 49 units, matching `HARDEE4H.UDT` f30/f34.

## 1. `00497eb0(col, row, unit)` (bytes)

```
mode = rec+0xe4; if mode == 1 or mode == 0: return 0            497ece..497edc
if rec+0xe8 == 00475510(col,row): return 1                       497ee8..497efd
for d in 0..5: if rec+0xe8 == 00474650(col,row,&c,&r,d): return 1  497f0c..497f36
return 0
```
`00474650` (bytes `474650..474724`) uses the same parity table as the port's `hexNeighbors` (even column:
N, (+1,0), (+1,+1), S, (−1,+1), (−1,0); odd: N, (+1,−1), (+1,0), S, (−1,0), (−1,−1)) and returns −1 only off the
grid (0..W−1, 0..H−1), not `00475620`. `+0xe8` = 99999 never matches. Called at `4977b9` (before anything else)
and `497e58` (after the move) (body §1, §4). Port counterpart: none (new).

## 2. The destination

### The helpers (bytes)

- **`0044acf0(unit)`** (`44acf0..44ad72`): org one echelon up (`+0x94` when `[0x4ec18c]` = 2, else `+0x9c`), its
  `+0xd0` leading unit, 99999 when none or the unit's own org. Port: `commandingHqUnit` (`org_chart.cpp`), already
  ported (Stage 23/24); it includes pending and pending-removal partners, as the original's `+0xd0` does.
- **`00498650(hq)`** "a hex next to the HQ is reachable" (`498650..49870a`): hq outside 0..`g_NumUnits`−1 → 0
  (so 99999 → 0). Split hq `+0x8c`; for d 0..5: neighbour on the original map (`00475620`) and `reach != 99999` → 1.
  No admission test. Port: none.
- **`00498710(hq, unit)`** the HQ leg's end (`498710..49880a`): assert hq in range (`0xbe5`); over hq's six neighbours
  in direction order, keep the first with `00475620`, `004dca30(c, r, unit, 0)` and the strictly lowest reach;
  99999 when none. Port: none; `admitsUnit(…, fleeFlag = false)` is `004dca30(…, 0)`.
- **`00498810(side, unit)`** the supply target (`498810..498982`): scan col 0..W−1 outer, row 0..H−1 inner; for each
  cell with `00475620` and `+0x98[side] != 0`: if `004dca30(c, r, unit, 0)` refuses, try its neighbours d 0..5 with
  `004dca30(…, 0)` and take the first that admits (none → the supply hex itself). Score `reach[candidate]`; a
  candidate wins only with `reach < best` (best starts 99999), so an unreachable one never wins; result 99999 when
  none wins. Port: none; `isSupplyHex` reads the flag.
- **The latch** (Q1): the candidate cell `(nx, ny)` starts at (−1, −1) and is reset to −1 **only when a candidate
  wins** (`49893d`, `498945`). A directly admitted supply hex is used only if `nx == −1` (`4988fb..498906`);
  otherwise the stale `(nx, ny)` from the last loser is scored again. A refused supply hex overwrites `(nx, ny)`
  in its neighbour loop, so it is unaffected.
- **`00475620(col, row)`** (decomp, port `originalHexOnMap`): negative col or row → 0; row > H−2 or col > W−2 → 0;
  odd col with row < 1 → 0.
- **`004748a0(a, b)`** (decomp): 1 if `004747e0(a, d) == b` for some d; `004747e0` returns −1 for a neighbour off
  the original map. So with b = −1 it returns 1 for any `a` on the map's edge.

### How `00497760` uses them (body §1 C–F, §4 step 8)

The decision flood is `0045d5d0(unit, 0, 1000, 0, 1)` (`497865..497871`, bytes): budget 1000, mode 0 (ZOC on),
flee 1 (Flee column, enemy hexes refused). `hq = 0044acf0`, `ok = 00498650(hq)` from that flood. Mode 2 re-picks
its target when the old one is unreachable now, the unit stands on a hex its side does not own (cell `+0x3c`), or
the target is 99999. Mode 0 becomes 1 if `hq != 99999 && ok`, else 2 with a fresh target. Mode 1 aims at
`00498710(hq, unit)` (never stored); no path → mode 2 with a fresh target. After the flight a mode-1 unit next to
its HQ (`004748a0`), or with no HQ or none reachable, drops to mode 2 with target 99999.

**Persistence:** a mode-2 target survives across halves until one of the three re-pick conditions holds.
Only Rally's `0044c850` clears the mode (body headline 8); the target stays.

### Worked example (BULL1, side 0; supply hexes from `BULL1.MHX` f18)

Side 0's supply hexes are 3853, 6553, 7053 (bottom edge) and 7851 (right edge); side 1's are 6301, 7400 (top) and
7819 (corpus). Hypothetical positions: a side-0 brigade routs at 6545 with its division commander's unit at 6748. A hex next to 6748 is
reachable, so it takes mode 1: it flees with 2/3 of its MP along the cheapest Flee-cost path to the cheapest
enterable hex next to the commander, stopping at the last hex on the path it may end in (§3). If it ends next to
6748, mode becomes 2 with no target. At its next flight (a failed half-start rally, or a new rout) it picks the
side-0 supply hex with the cheapest Flee path, here likely 6553, and walks toward it, 2/3 MP per flight. When it
ends a flight on or next to 6553, notice 257: "General, the brigade has fled to the supply train. If we do not get
control of them quick, they'll run all the way back to their farms." If it is still there at the next flight,
`00497eb0` passes at entry and it is removed: notice 255, "A brigade done run back to their farms" (body §2).
A commander not yet on the board is read at his stored arrival hex, so the first leg can head for an empty
entry hex (`commandingHqUnit` returns pending partners).

### The trapped partner (Q2)

A partner trapped earlier in the same attack (`004974c0` sets `+0x8c` = −1) splits to (0, −1) (port `hexColRow`
already does this). `00498650`: of (0,−1)'s neighbours only (0, 0) (d3) is on the original map ((1, 0) is odd col
row 0); the reach read stays in bounds. If hex 0000 is reachable, mode 1, and `00498710` returns 0000 when
`004dca30(0, 0, unit, 0)` admits. The tail test `004748a0(unitHex, −1)` counts any edge hex as "adjacent".
The port reads the −1 through `BattleState::recordHexId` (Stage 24, #91), as `commandingHqNearInLine` does.

## 3. `00498000(unit, path, n, flee)` the stop hex (bytes `498000..49821e`)

```
n == 1 → path[0];  n == 0 → rec+0x8c
save = rec+0xa0 (MP); stop = 99999
for i in 0..n−2:                                                     49807e..498140
    e = 00414e30(U, D=path[i+1], S=path[i], 0)                       (ZOC on; reads the live MP)
    c = flee ? e+0x1c (Flee) : e+0x10 (Move);  if c == 0: c = e+0x18 (Attack)   4980fa..49810d
    rec+0xa0 −= c;  if rec+0xa0 < 0 or c <= 0: break;  stop = path[i+1]
rec+0xa0 = save                                                      498156
if stop == 99999 → rec+0x8c
loop (tries = 0):                                                    49818e..498206
    if 004dca30(stop, unit, flee) admits → stop
    if tries >= n → stop;  tries++;  if rec+0x8c == stop → stop
    j = index of stop in path; not found → 99999; stop = j > 0 ? path[j−1] : path[0]
```
- The walk spends the flight MP (`round(UNITTYPE.MP × 0.6667)`, body §4) with **no 1 → 0 collapse**, then steps back
  along the path until `004dca30(…, 1)` (Flee terrain 1..19, occupancy, stack pair) admits; reaching the start
  returns the unit's own hex, and `00497760` then does not move (`497d45..497d59`).
- **No `[0x519e74]` test** (bytes: only `0x7d0fc0` and the grid are read), but see headline 5: the path cannot hold
  the combat hexes during an attack.
- The Attack fallback: the flight MP is below full MP for any MP ≥ 2, so a ZOC-to-ZOC step's Flee is 0 here and its
  Attack column is charged instead (0 on most formation-0 rows → stop). Such a step can be on the path only as its
  first step, when the unit's MP at flood time was at least full MP.
- **Other callers** (decomp): `00435700` ×3, `00438640`, `0043a810` ×2, `00476e60` and `004975e0`, all with flee = 0
  after `RecomputeMoveRange(…, 0, 0)`. The port's AI movers use stand-ins (`closestReachableHexToward`), so a port
  helper here is new and later shareable.

## 4. The move

**Call** (bytes `497d5b..497d68`): `0045c1e0(unit, stop, 0, 1, 0, &tmp)` = (attacking 0, **useFlee 1**, suppress 0).
Not through `0044d4e0`, so dug-in is **not** cleared (orders.md: the clear is `0044d4e0`'s).

**Its own path** (bytes `45c296..45c2b9`): `0045d600(unit, from, stop, &n, buf, suppress=0, useFlee=1)`, which
floods `0045d5d0(unit, 0, −1, 0, 1)` (decomp `0045d600`); budget −1 with flee set = UNITTYPE.MP (decomp `45e520`).
Same costs as the decision flood, smaller budget. Its ZOC operand is the flight MP (set at `497cc4`), the decision
flood's the unit's earlier MP, so the two can disagree only on a first ZOC-to-ZOC step.

**The flood** `0045e520(unit, redraw, budget, mode, flee)`: Dijkstra from the unit's hex; edge cost `0045e900`; the
edge's ZOC operand is `savedMP − raw cost so far` (Stage 13 T1 matrix); during an attack a step into
`[0x519e74]`/`[0x519e70]` costs 99999 (`45e7c0..45e7d9`, bytes); `[0x52934c]` = 1 while flee is on, no abs32 reader
(`45e69e`, `45e8d6`). `0045e900` with flee 1 (decomp, orders.md Stage 7 re-read): both hexes on the original map,
naval exclusivity, occupancy 2 refused, **enemy hex refused**, cost = `00414e30(U, D, S, mode).+0x1c` (Flee; also
whenever `+0xac == 2`), `> 0` else 99999.

**The Flee step cost** `00414e30(U, D, S, 0)`: legality `00415680(…, flag = 4th arg = 0)` (bytes `414ea9..414ec8`):
**Move** in 1..19 plus the coast ladder (port `arrivalTerrainAdmits`), then the Flee seed; road override sets Flee to
the road row's Contig (888 → +2) and restores the seed if < 1 (orders.md item 4, decomp); ZOC-to-ZOC (M < F or
distance(D, origin) > 1) zeroes Flee (`41515d`); an enemy D zeroes it (`41518d`); **no negative clamp and no climb
for Flee**: both touch `[0x502100]` (Move) only (bytes `415192..4151c6`).

**Step loop** (bytes): cost = `+0x1c` when useFlee (`45c511..45c524`); suppress 0 adds the ZOC test, both hexes ZOC
and MP < full → cost 0 (`45c52f..45c5a9`); cost 0 → stop with the refusal sound (`45c5ab..45c5d2`); MP − cost < 0 →
stop (`45c5d7..45c5ef`); flee and no attack → plain debit (`45c5f5..45c61e`); otherwise (in an attack) march fatigue
`0045e100`/`0045df00` then debit (`45c620..45c652`); MP 1 → 0 (`45c665`, Stage 13). Owner write per step, 'N' sync,
org capture, camera, the stat9 tail store, and the rout voice (action 2, `45c3f3`) as for any move. The board-exit
offer needs `+0xac == 0` (`45c9ca`), so a routed unit never gets it.

**Consequences (inferred from the above).** With the flight MP below full MP, every ZOC-to-ZOC step stops the flight. The executor can stop
**short** of `00498000`'s hex, because only it collapses MP 1 → 0 (flight MP 9, costs 2,2,2,2,1: `00498000` stops on
hex 5, the executor on hex 4), and hex 4 was not admission-tested, so it can end on a stack-pair-refused hex. Port
this as the original does.

**Tie order** (decomp `0045e300`, `0045e340`, `0045e3f0`, `0045e490`): the open list is a linked list sorted by
cost; `0045e340` inserts after every entry of equal cost and the head is popped, so equal costs leave in
insertion order (direction 0..5 within one expansion). A queued hex is replaced only by a strictly cheaper cost;
a popped hex is never queued again. The port's heap ranks (cost, hexId), which can pick a different equal-cost
predecessor and so a different path and stop hex. Flee costs are small integers, so ties are common: the flee
flood must use insertion order (a byte check of `0045e340`'s `<=` walk is owed; issue draft 3 for ordinary moves).

**Port gaps.** `floodFillMoveRange`/`legalMoves` (`movement_flow.cpp`) refuse a routed unit, cost Move, cap by the
live MP, collapse remainder 1 during the search, use a fixed-origin ZOC with post-debit MP, and apply the port-only
stack-pair transit rule. `executeMovePath` refuses routed units (`previewMovePath`), rejects a path it cannot finish
instead of stopping, costs Move, pushes undo, clears `dugIn`, and sets `movedThisHalf`. `moveCost` is Move-only
(movement.h: "The Flee column's … treatment of movement EXECUTION … has no port consumer"). March fatigue is #112.

## 5. `004975e0(unit)`: the "to the rear" prompt (bytes `45c183..45c1c4`, decomp)

Its only caller is `state_ValidateMoveOrder` (`45c1bf`). When `param_5 == 0` and the unit fails `004651c0` (the
difficulty-keyed condition gate; port `meleeDifficultyGatePasses`, `combat_eligibility.cpp`) and `ebx != 0`, the order asks modal 0x74, string 189: "If these boys can move at
all, it will be to the rear. Should they try to retreat wherever they can?" On Yes (6), `004975e0` floods with
`(unit, 0, 1000, 0, 0)` (Move column), sets mode 0 → 1/2 as `00497760` does (persistent), aims at `00498710(hq)` or
`00498810(side)` (not stored), `00498000(…, 0)`, and submits an ordinary 'M' (`input_BuildMoveCommand`,
`input_SubmitCommand`). It is a voluntary withdrawal for a battered, unrouted unit, not part of the rout. **Not
needed this stage**; issue draft 1. Its mode write later steers that unit's rout flight.

## 6. RNG (bytes)

The three RNG entry points (`00486aa0` game, `004c9200`, `004df000` CRT) have no call site in `00497eb0`, `00498000`,
`00498650..00498990`, `0044acf0`, `0045d5d0..0045d7c0`, `0045e300..0045eac0`, `00414700..00415960`, `004dca30`,
`0045d7c0..0045d9f0` or `0045c1e0` itself. Draws on the flight, in order: the voice variant's CRT pick, once, before
the step loop (`45c3f3`, when the unit is visible; av.md:381), then per step inside an attack only, `0045e100`
(`45c633`, CRT sites `45e198`, `45e2aa`) and `0045df00` (`45c644`, sites `45df98`, `45e0ac`). Their draw counts
(the effects record's `+0x34`/`+0x30`) and difficulty-byte arms are #112's. All are on the CRT stream.

## 7. Executable evidence

- **Dumps:** `re/dumps/dyntrace-oracle-w3` (HARDEE4H, five melee attacks): all 49 units `+0xac` 0, `+0xe4` 0,
  `+0xe8` 99999 in every dump (dump), equal to `HARDEE4H.UDT` f30/f34 (corpus): confirms the loader mapping, no rout.
- **Corpus save:** `TUTOR2.UDT` row 23, headline 9: a routed unit mid-flight in mode 2 with a side-0 supply hex as
  target. 1923 is the farther of side 0's two supply hexes from 1105 (22 hexes against 19); the target is sticky
  and may date from an earlier hex, or 1223 cost more by Flee path. It is consistent with §2. It does not test
  the latch (a reachable 1223 would have won first; an unreachable one would have left 99999). A load test can check that the port reads f30/f34 into the new fields.
- **No differential test** covers the flood, the stop hex or the flight. The claims rest on bytes.

## 8. Port map

Reuse: `hexNeighbors` (`00474650`/`004747e0` order), `hexColRow`/`hexIdOf` (`00475530`, −1 → (0, −1) / `00475510`),
`computeMovePath`'s predecessor walk (`0045d650`), `evaluateMoveStep` (ordinary `0045e900`), `originalHexOnMap`
(`00475620`), `admitsUnit(…, fleeFlag)` (`004dca30` flags 0 and 1), `commandingHqUnit` (`0044acf0`),
`BattleState::recordHexId` (the −1 partner), `isSupplyHex` (`+0x98`), `ownerAt` (`+0x3c`), `configuredUnitFullMp`
(F), `isZocHex`, `mpAfterDebit` (1 → 0), `arrivalTerrainAdmits` (Flee-step legality), `terrainEffectSum(…,
&TerrFxRow::flee)`, the round in `combat_basics.h`, and `executeMovePath`'s owner/'N'/stat9 pieces.

| Piece | Original | Files |
|---|---|---|
| Flee state | `+0xe4`, `+0xe8`; `.UDT` f30/f34 | `battle_state.h` (replaces the unresolved `fleeing`), build in `battle_state.cpp`, `gamedata/roster.*`, `shell/save_file.cpp`, `orders.cpp` `commitManualRally` (zero the mode, `44c904`) |
| Flee step cost | `00414e30(…, 0)` Flee arm | `movement_cost.cpp` beside `moveCost`; share the road probe |
| Flee flood + path | `0045e520`(1000 / F, 0, 1), `0045d650` | `movement_flow.cpp`: a flee mode of the Dijkstra core plus predecessors |
| Flee walk | `0045c1e0` useFlee 1 | `movement_flow.cpp`, next to `executeMovePath` |
| Targets and stop hex | `00497eb0`, `00498650`, `00498710`, `00498810`, `00498000` | new `rules/rout_flight.{h,cpp}` (`00498000` may go in movement for the AI later) |
| Adjacency | `004748a0` (−1 quirk) | `combat.h` `hexDirection` plus the −1 case |

## Scope check

Porting the destination needs three movement pieces the port lacks: a Flee-column step cost, a flee flood
(budget, combat-hex exclusion, routed allowed, no transit rule, original ZOC operands) and a flight walk that stops
early. All three are variants of existing code in two files, with no new subsystem. Options, smallest first:

- **(a) Destination and stop hex on the existing Move flood**, no flee costs: small, but wrong costs for 169 of 480
  TERRFX rows and the wrong legality column.
- **(b) Recommended: the flee cost and flee flood, then walk the extracted path with the executor's step rules**
  (ZOC stop, debit, 1 → 0, stop when unaffordable). Same result as the executor's own re-search except when the two
  floods' ZOC operands differ on a first step.
- **(c) Full:** (b) plus the executor's own budget-F re-search.

March fatigue inside an attack stays #112 in all three.

## Open questions for Andy

**Q1. The supply-train choice can skip the nearest supply train, or all of them** (`00498810` latch, bytes
`4988fb..498951`). The scan goes column by column. After a supply hex that does not beat the best so far, every
later open supply hex is skipped and the loser is scored again in its place; only a blocked supply hex (whose
neighbours are tried) breaks the latch. Two worked examples, side-0 supply trains A (col 38), B (col 65), C (col 70):
- Costs 50, 60, 20: A sets best 50; B loses and is latched; C is scored as B. The brigade heads for A (50) instead
  of C (20): about 2.5 times as many flights to leave the field, more chances to rally. Harmless on its own.
- A is open but cut off (behind the enemy line or across impassable ground; cost 99999), B and C open and
  reachable: A loses and is latched, B and C are both scored as A. No target. At a half start the brigade then
  surrenders for lack of an escape route (body §3: notice 167, its supply and weapons captured by the enemy),
  though a supply train is reachable. Inside an attack it stays put.
The second case is broken play. Options: (a) port faithfully; (b) deviation: score each supply hex (or its
substitute) on its own and pick the cheapest. My recommendation is (b), since the second case surrenders a unit that
has a way out.

**Q2. A brigade whose commander was trapped earlier in the same attack runs toward the top-left corner** (bytes;
Stage 24 lead). Worked example: a brigade and its division commander's unit share a hex; the attack traps the
commander's unit first (lifted, hex −1), then the brigade routs. Its "commander" is at (0, −1), so the only hex
next to him is 0000, which the 1000-MP flood nearly always reaches: the brigade flees up to 2/3 MP toward the map's
top-left corner instead of its supply train. After that flight the commander's unit is gone, and the next flight
should pick a supply train (unchecked: the tail at `497e05..497e1d` keeps mode 1 unless the brigade is on an edge,
so the next flight depends on what `0044acf0` returns once the trapped unit is deleted). A brigade on the map edge
counts as "next to" him. Options: port faithfully, as #91's
`commandingHqNearInLine` reads the −1 (my recommendation, since the effect is one flight), or rule a deviation (treat
a −1 partner as no partner, mode 2).

## Issue drafts (out of scope)

1. **The "to the rear" withdrawal prompt (`004975e0`, string 189) is unported.** `state_ValidateMoveOrder` (`45c19a..45c1bf`)
   asks a battered unit (fails `004651c0`) whether to retreat; Yes floods with Move costs, sets the flee mode, and
   submits an 'M' toward the HQ or supply hex via `00498710`/`00498810`/`00498000`. Shares this stage's helpers.
2. **The AI movers' stop-hex choice uses stand-ins for `00498000`.** `00435700`, `00438640`, `0043a810` and `00476e60`
   all truncate their path with `00498000(…, 0)` (Move or Attack fallback, `004dca30(…, 0)` walk-back). The port's
   `closestReachableHexToward` does not; reuse the helper this stage adds.
3. **The ordinary move flood's tie order differs from the original's.** `0045e340` queues equal costs in insertion
   order (FIFO); `floodFillMoveRange` ranks (cost, hexId). An equal-cost route can differ, and with it the hexes a
   move steps through (owner writes, 'N'). Pin `0045e340` in bytes and align the shared core.
4. **Notes:** fold headline 1 into orders.md:233 and combat.md:1329 (the coordinator's commit, not an issue).

## Addendum (lane A, bytes): the tie order, and the flee step's tail

**A0. `0045e340`'s insertion walk** (bytes `45e340..45e3e9`). Open-list records are 5 dwords at `0x550450 + i*0x14`:
`+0` hex, `+4` cost, `+8` predecessor, `+0xc` previous link, `+0x10` next link. `0045e300` makes record 0 the sentinel
(hex 99999, cost `0x15b38` = 88888) and the head `[0x4f40f0]` = 0.
```
ebx = [0x4f40f0]; ebp = cost                         45e343, 45e34a
loop: cmp [ebx*0x14 + 0x550454], ebp; jg insert      45e355..45e35f   (stop at the first cost > new)
      ebx = [ebx*0x14 + 0x550460]; jmp loop          45e361..45e367
insert: new record before ebx; head = new when ebx was the head (45e3b8, 45e3d8..45e3da)
```
The walk passes every entry with cost `<=` the new cost (`jg` exits only on strictly greater), so a new entry goes after
all its equals: FIFO among equal costs. The flood pops the head (`0045e3f0(.., [0x4f40f0])`, decomp `45e520`). A
strictly cheaper relaxation of a queued hex removes it (`0045e3f0`) and inserts it again, so it queues behind the
entries already at its new cost; an equal or dearer one is ignored; a popped hex (reach != 99999) is never queued
again. Equivalent: a min-queue on (cost, insertion sequence), a relaxation taking a fresh sequence number.

**The flee step's tail** (`raw-45c1e0.txt`, stage16; for A4).
- **No VP capture, no board exit.** The one VP path in the step is the board-exit offer at the last step (`45c975..45ca5c`):
  it needs `+0xac == 0` (`45c9ca`), which a routed unit fails, and with `useFlee` set the modal is skipped (`45ca35 jne
  45ca59`, esi stays 7, not Yes 6). The owner write (`45c7b1` / `45c951`) and the 'N' test before it (`45c736..45c784`,
  `45c8d8..45c924`) run for every step, flee or not.
- **The debit** (`45c5f5..45c652`): `useFlee` and `[0x4f2794]` (g_AttackInProgress) == 0 → plain debit (`45c617`);
  otherwise march fatigue `0045e100` / `0045df00` then the debit (#112). Then MP 1 → 0 (`45c665`). MP 0 after the debit
  (`45c675`) takes the `45c68b` arm, which writes MP 0 again and continues; any later step with a cost > 0 then
  stops at `MP − cost < 0` (`45c5ef`).
- **A zero-cost step is skipped, not a stop** (correcting §4's "cost 0 → stop" and its "every ZOC-to-ZOC step stops the
  flight"). Cost 0 (`45c5ab test edi, edi; jne 45c5d7`) plays the refusal sound and jumps to `45c975` (`45c5d2`),
  which for a step short of the destination goes to `45ca62`, increments i and loops (`45ca8a jg 45c42f`) without
  calling `0045cdd0` or writing the owner. The next pair is (`path[i+1]`, `path[i+2]`) while the unit is still on
  `path[i]`; if it costs > 0 the unit is moved straight onto `path[i+2]`. Only `MP − cost < 0` (`45c5ef js 45cac7`)
  leaves the loop early.
- **The ZOC zero** (`45c52f..45c5a9`): both hexes ZOC (`0045d7c0` on `path[i]` and `path[i+1]`) and MP < UNITTYPE MP
  → cost 0. `0045cdd0` moves the unit's `+0x8c` onto each stepped hex, so the 00414e30 call of a step measures its ZOC
  distance from the unit's live hex: 1 after a taken step, 2 after a skipped one (which zeroes a ZOC-to-ZOC Flee
  whatever the MP).
- **A zero cannot occur on the executor's own path** (corrected in lane A's review; this replaced "When a zero can
  occur on the decision path", which assumed the walk followed the decision flood's path). The executor walks the path
  from its own flood (`45c296..45c2b9`: `0045d600` → `0045d5d0(unit, 0, −1, 0, 1)`), whose edges are priced by the
  same `00414e30` for the same S and D. That flood's ZOC operand is the stored MP less the cost so far, never above
  the walk's MP at that step (equal unless a 1 → 0 collapse, and a collapse leaves no budget for a further step). Its
  distance test is from the origin, never nearer than the walk's live hex (one hex behind D after a taken step). So
  every step the loop would zero, the flood has already refused; the skip is the loop's rule but unreachable here.
  No path to the stop (`0045d650` gives n ≤ 1, a stop above the budget among them): `45c37f jle 45cb36`, which zeroes
  a local, skips two network-only stores (`[0x5e069c]`) and joins `45cb64`, the tail (stat9 store), with no step.
  `0045cc20` between (`45c2e6`) returns its n argument either way; `45c2f2..45c37c` runs only in a networked game
  (`[0x5f4e58]`) or when attacking.
- **The stat9 tail store** (`45cbaf` / `45cbc7`) is the join of every return through `45cb64` (the loop's exits at
  `45ca90`, `45cac7`, `45cad1`, `45cade`), so a flee move stores `00467860` at the hex it ends on, as any move does. The
  entry store (`45c218` / `45c22d`) is #112's, as for an ordinary move (movement_flow.cpp).
- **`0045cdd0`, the per-step move** (decomp, read in full with its callees `00434500`, `00434610`, `0045d0c0`,
  `0045d430`, `0045d4f0`, `0045d540`): it sets the unit's `+0x8c` and placement to D, takes it out of S's occupant list
  and into D's, refreshes visibility, zeroes `[0x4f40ec]` and returns 0 (so `45c7c0` / `45c960` never fire). Under fog
  (no-fog byte `[0x5f3dfb]` != 0) a step that spots a new enemy (`00434500`) onto a hex `004dca30(…, 0)` admits submits an
  'N' sync and sets `[0x4f40ec]` = 1, and the loop leaves at the next pair (`45c438`). The port's all-visible model
  (orders.md, `4b79b0` row) has the byte at 0, so that exit never fires. Nothing else is written: there is no
  "org capture" in the step, and none in `executeMovePath`.
- **Not ported, ordinary moves too (issue draft):** `0045d430` puts a mover whose UNITTYPE class is 2 (Engineer) at
  the front of D's occupant list (swapping the old front to the back); `moveUnit` appends. This changes a stack's
  order (return fire, the slot setup) after an engineer moves or flees onto an occupied hex.

**`00415520(U, D, S)`, the hexside test** (bytes `415520..41567f`; for A1). 00414e30 calls it at `414e9e`, before
`00415680`; a refusal zeroes Move and Flee (`414ea3 → 4151dc`).
- Naval flag = UNITTYPE class 11 or 12 (`415544..415552`).
- D's `+0x94` (.TMD index) != 99999 with .TMD col 1 (`[0x7d05d4 + idx*0x14]`) > 0: a land unit passes, a naval one is
  refused (`41555b..4155ab`).
- Otherwise d = the direction from D toward S (`00474650` loop, `4155dc..415613`; none asserts `0x5f0`). D's `+0x78`
  (MapHex::u12) split into seven digits (`00499de0`), and the pair at `0x4edc48 + d*8` = (6,1), (1,2), (2,3), (3,4),
  (4,5), (5,6), i.e. sides d−1 and d: refused when neither digit equals the naval flag (`415636..415672`).
- **Corpus census** (scratch, class-1 formation-0 unit, every hexside of every hex on the original map that
  `00415680(…, 0)` admits): 213 scenarios, 3,302,817 hexsides, **6,242 refused, on 106 scenarios** (the river maps:
  227 on each CHAT, 153 on each VICKS). `moveCost` does not apply it: flee and ordinary moves disagree there (issue
  draft).

**The road loop's Abatis fold** (decomp `00414b30`, bytes `414f09..415099`; for A1). With a road from `00415200`, Move
and Flee are zeroed, then over the ids of D's word without Stream (0x20) and River (0x40): a row that is the road's
with Contig ∉ {0, 888} adds Contig; **any** row with Contig 888 (Abatis) adds 2; a total below 1 restores the seed.
An abatis on a road costs Contig + 2. `moveCost` reads only the road row and gives seed + 2 for an 888 road row (issue
draft). `fleeStepCost` folds as the original. Scratch census over 213 scenarios, classes 1/3/5/7 in both formations:
1,122,696 admitted road steps with Contig ∉ {0, 888}, and the fold gives Contig (+2 with the Abatis bit) on every one.
