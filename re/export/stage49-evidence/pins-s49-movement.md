# Stage 49 lane A pins: ordinary moves' road loop, hexside test and flood tie order (#233 #232 #231)

The bytes were first derived by Stage 44 lane A (the addendum to
`re/export/stage44-evidence/pins-rout-target.md`). This file is the second reading of them, and covers only
what ordinary moves add. Labels: (bytes), (decomp), (corpus), (sweep).

## 1. The step cost `00414e30(U, D, S, 0)`: Move takes the same path as Flee

- **The hexside test runs first** (bytes `414e99..414ea3`). `call 0x415520`, then `test eax, eax; je 4151dc`.
  `4151dc` zeroes Move (`[0x502100]`) and Flee (`[0x50210c]`) and returns. `00415680` follows at `414ec8`, with
  the same `je 4151dc` at `414ed2`, then `00415200` at `414ee8`. `00415520`'s own bytes are in the Stage 44
  addendum; the port's `hexsideAdmits` is unchanged. **#232:** `moveCost` now calls it before the Move range
  check.
- **The road loop folds Move and Flee alike** (bytes `414b30..414bbd`). `00414b30` copies the accumulator to
  `0x5021d8`. The row's id (`[esp+0x74]`) is compared with the road id (`[esp+0xd8]`):
  - The road's row with Contig (`[esp+0x80]`) neither 0 nor `0x378`: Flee `[0x5021f4]` += Contig, and Move
    `[0x5021e8]` = acc.Move (`[esp+0x20]`, record `+0x10`) + Contig (`414b61..414b6d`).
  - Any row with Contig `0x378` (888), the road's or not: Flee += 2, Move = acc.Move + 2 (`414b75..414b8a`).
  - O-Move/H-Move (`[0x502208]`/`[0x50220c]`, `+0x30`/`+0x34`) are added unconditionally (`414ba2`, `414bac`).
  - The caller zeroed Move and Flee first, so acc.Move + X is X. Its restore is at `41507a..415099`: Move `jg`
    0 keeps the fold, otherwise the seed comes back (`[esp+0x2c]`), and the same for Flee (`[esp+0x30]`).
  - **#233:** `roadFoldedCost`, shared by `moveCost` and `fleeStepCost`. An abatis on a road costs Contig + 2.
    A road row whose own Contig is 888 gives 2 (the port gave seed + 2).
- **Not ported, and no port reader:** O-Move/H-Move are not modelled by the port. The coast ladder of
  `00415680` is ordinary moves' only remaining `00414e30` gap (§4).

## 2. The flood's open list (`0045e300`/`0045e340`/`0045e3f0`/`0045e490`, bytes `45e300..45e4ce`)

Re-read in full; it agrees with addendum A0.
- `0045e300` resets every record to 99999 and makes record 0 the sentinel: cost 88888 (`45e31f`), links 0, head
  `[0x4f40f0]` = 0, count `[0x4f40f4]` = 0.
- `0045e340` walk (`45e34e..45e367`): `cmp [rec.cost], ebp; jg insert`, else follow `+0x10`. It stops at the
  first record whose cost is strictly greater. The new record goes in front of it (`45e3b8..45e3da`), and it
  becomes the head when that record was the head.
- `0045e3f0` unlinks a record and marks it free (`45e472`). `0045e490` finds a hex's record by walking from the
  head. `0045e4d0` returns the first free slot.
- The ordinary flood is `0045e520` with mode 0 and flee 0 (decomp). Its budget −1 is the unit's live MP
  (`+0xa0`), not UNITTYPE MP. It pops the head (`0045e3f0(.., [0x4f40f0])`) and expands directions 0..5
  (`00474650`).
  - A step is kept when cost so far + step ≤ budget.
  - A queued hex is removed and queued again only on a strictly lower cost.
  - A popped hex is never queued again.
- **Equal costs leave in insertion order.** **#231:** `FloodOpenList` is a min-queue on (cost, insertion
  sequence), now shared by `floodFillMoveRange` and `floodFleeRange`. The port's own rules for ordinary moves
  are unchanged: post-debit MP labels, the fixed command origin, and transit-only stacking.

## 3. Executable evidence

- **Census** (scratch test, kept outside the tree): every hexside of every hex, for each class present in a
  scenario, formations 0 and 1, where the Move seed is in 1..19. 213 scenarios, 24,639,657 edges.
  - **#233** changes the cost of 15,765 of the 2,069,983 road edges. Bucketed, every one is a destination
    with the Abatis bit (0x80000) whose new cost is the old + 2, e.g. `u2` 524801 (Grass + Major Road + Abatis),
    old 2, new 4. No shipped road row has Contig 888, and no stripped word drops the road row.
  - **#232** refuses 185,961 edges, on the river maps only (none on BULL, KERNH, DALTON, CHANCE).
- **Flood digest.** Every unit of every scenario at its start position, 13,332 units. `legalMoves` and
  `strictStackingMoveRange` are identical before and after #231. The path to each unit's farthest reachable hex
  differs for 2,005 units: the tie order changes predecessors, not reach or cost.
- **Mutations.** `mutate_s49_movement.py` and `.log`: 9 mutants, all killed. `movecost-old-single-row-arm`
  restores the pre-#233 arm in `moveCost` only and runs under `[stage49]` alone, so the new `moveCost` cases
  kill it; the other fold mutants sit in the shared helper and are also covered by Stage 44's `[flee]` cases.

## 4. Sweep attribution

There are three sweeps, one per change, each against the one before:
- `headless_sweep_s49_movement_233.log`: #233 alone.
- `headless_sweep_s49_movement_232.log`: #233 + #232.
- `headless_sweep_s49_movement.log`: all three.

Only a run's first diverging battle needs a cause; later battles inherit a changed army. A scratch build
reproduced the sweep's line exactly for each of the three battles traced below. It computed the step costs and paths both with and without one change and
logged the first move where they differed. Scratch binaries need the build directory's `aiprefs.txt` and
`Civilwar.ini` beside them (exec-dir default); without them KernH already differs from the baseline.

**#233 vs `stage47-evidence/headless_sweep_s47.log`: 24 runs change.**
- The first diverging battle of each has a nonzero #233 census: McDl1, 2Vicks1/2/5, ShiloD1, Dalton4H, Cross3,
  Harp2H, Chance2H.
- 10 runs are identical: 63_TENN, BULLRUN, PENINSU, WILDERN, ALL_WAR_1, VICKS_1.
- **Worked example** (LEES2ND side 0, Chance2H, turn 1, side 1). The unit at 3619 (unit 9, UNITTYPE row 0,
  formation 0, 13 MP) has the major road through 3522–3524 ahead of it. Those three hexes are road hexes with an
  abatis (`u2` 524801). Each step along the road onto them used to cost the road's 2 MP and now costs 4, the
  road's 2 plus the abatis's 2.
  - 3622 now costs 13 instead of 12.
  - 3423 and 3623 (13 before) are out of reach.

**#232 vs the #233 sweep: 17 runs change.**
- The first diverging battle of each has a nonzero #232 census: PRep2/PRep3, Chat2H/3/4, Harp2H, Wilder2H.
- **Worked example** (WILDERN side 0, Wilder2H, turn 33, side 1). 2906 is a river-bend hex (`u12` 0111011):
  a land centre and five water side digits; side 3's is the only land one.
  - Directions 3 and 4 both read side 3's digit (table pairs (3,4) and (4,5)), so 2906 can now be entered only
    from 2907 or 2806. From 2905, 3005, 3006 or 2805 the step is refused.
  - The unit at 3107 (unit 1, formation 1, 13 MP) used to reach it for 10 MP across one of the water sides. Going round by
    2907 costs 13.
  - A turn later, from 3106, 2906 and 2805 fall out of reach altogether.

**#231 vs the #232 sweep: all 34 runs change.**
- 15% of units have a different path at the start, and a path decides which hexes a unit claims as it passes.
- **Worked example** (62_EAST side 0, KernH, turn 7, side 0). Unit 0 at 811 (18 MP) moves to 714, and both
  routes cost 11.
  - The old (cost, hex id) order popped 712 first and went 712 → 713 → 714.
  - The original queues 812 (direction 3 from 811) before 712 (direction 4), so the unit now marches 812 → 813 →
    714, down the other side.
  - Its reachable hexes are unchanged; the hexes it steps through, and so the hexes it takes ownership of,
    differ.
  - KernH's result moves from VP 1528/181 to 1758/146, still a Major Victory.

No difference was found that these three changes do not explain.

## 5. Out of scope (for the coordinator to file)

- **`00415680`'s coast ladder is still unported for ordinary moves.** `fleeStepCost`, `retreatAdmits` and
  arrival apply it; `moveCost` checks only the Move range. orders.md already records this gap, and no issue
  tracks it.
  - Census: 271,403 edges onto a hex the ladder refuses, on the river and coast maps.
  - Example (CHAT1): hex 35 has `u12` 1011111, a water centre with five water sides, and `u2` 129. A land
    brigade at 34 crosses its one land side, and the hexside test admits the step (Move 3). The original then
    refuses the hex as water, where the port lets the brigade stand in the river.

## Audit note: 00415200's default road/rail id (not ported, no effect today)
Bytes `415318..41536c` start esi = 0x100 (rail: 0x400) and keep it when the hex has none of 0x100/0x200/0x4000/2
(rail: 0x400/0x800), so a road/rail side digit on a hex without the bit still resolves to the Road (Rail) id; the
port's `probeTerrFxId` returns 0 there. Census of all 213 .MHX: 6 such edges (TUTORIAL 1914 from 2014; WINC1..5
1707 from 1806), none with an Abatis, so the fold is 0, the seed comes back, and the cost is identical
(Stage 49 audit).
