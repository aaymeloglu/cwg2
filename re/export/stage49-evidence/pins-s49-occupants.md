# Stage 49 lane B pins: the occupant insert 0045d430 (#234, #102)

One pass over the bytes (`disasm.py 0x45d430 0x45d4f0`, `0x45d540 0x45d5d0`) and a whole-binary scan for `E8`/`E9`
rel32 calls and absolute dword references to `0045d430`, `0045cdd0` and `0045c1e0` (scratch script, no hits beyond the
ones listed).

## 0045d430(unit, col, row): the insert

Cell `c = col*100 + row`; cell stride 0xa8; the occupant slots are dwords at `0x636390 + c*0xa8` (slot 0 first),
the count at `+0x10` (`0x6363a0 + c*0xa8`).

```
45d463  eax = count                       45d471  slot[count] = unit          (append)
45d47a..45d492  UNITTYPE[ unit +0x60 ] +0x2c == 2 ?   (record 0xf8 at [0x7d0fc0]; UNITTYPE 0x64 at [0x7d0d0c])
45d499  count > 0 ?                        (the count before this insert: the hex was occupied)
45d4a2  eax = slot[0]
45d4a8  slot[0] = unit
45d4b6  slot[count] = eax                  (the old slot 0 takes the new slot)
45d4bd..45d4c4  count += 1
45d4ca  count > 2 -> util_AssertFail(0, ..., drlmove.c, 0x432)   (no recovery; returns)
```

So: every mover is appended, then a class-2 (Engineer) mover entering an occupied hex swaps with slot 0. With one
occupant A: `[A] -> [E, A]`. With two (refused by every live path, see below): `[A, B] -> [E, B, A]`. Under the
two-unit cap the swap is a front insert.

## 0045d540(unit, pos, col, row, 0): the removal

`pos < 1` shifts slot 1 down into slot 0 (`45d57f..45d595`, loop count `1 - pos`; the decrement arm needs arg 5,
passed 0 here); then slot 1 = -1 (`45d5b9`) and count -= 1 (`45d5c3`). Order-preserving under the cap.
`0045d4f0` finds `pos` by a linear scan of the slots.

## 0045cdd0(.., unit, S, D, ..): the per-step place

Sets `+0x8c` and the placement to D, visibility work (`00434610`, `0045d0c0`, `00434500`, the fog 'N' sync), then
**inserts into D first** (`0045d430` at `45cfd4`) and **then removes from S** (`0045d4f0` / `0045d540`, `45cfec`,
`45d043`). An Engineer passing through a one-occupant hex: `[A] -> [E, A] -> [A]`; any other mover:
`[A] -> [A, M] -> [A]`. A transit leaves the hex's order unchanged, so the port's single place at the destination
gives the same lists. (A transit through a two-occupant hex would corrupt the cell, but the move flood's cap-two
admission `0045e900` refuses it, as the port's `evaluateMoveStep` does.)

## Who reaches 0045d430

- `0045d430`: one caller, `45cfd4` in `0045cdd0`. No absolute references.
- `0045cdd0`: `45c6e6` and `45c884` (the two arms of `0045c1e0`'s step loop, each unconditional per taken step);
  `49411e` (`00493a80`) and `494dc4` (`00494880`), both dead. `00493a80` is called only from `00492130` (combat
  rules 7 and 0xc: `492232`, `4922fa`); `00494880` only from `00492130` cases 8, 9 and 0x1e (`49225c`, `492286`,
  `492a6b`). combat.md's "Task 10 dig" (the `{1,2,3,0x18,0x1c,0x1d}` passage) shows the live wrappers dispatch only
  rules 1, 2, 3, 0x18, 0x1c and 0x1d.
- `0045c1e0`, the move executor: `44d55f` (`0044d4e0`, input_ApplyMoveCommand, whose one caller is the command dispatch at `44bf8e`:
  every move order), `44d78b` (`0044d710`, the retreat move of `00498be0`'s found branch at `498fc0`),
  `497d68` (`00497760`, the rout flight).
- Not reached: board entry and reinforcements, the attacker lift and re-place (`004974c0` / `00497550` -> `00412950`,
  roster order), deletion, Undo and load (`00412b90`, #101).

## Port

`BattleState::stepUnit(unit, hex, unitTypes)` = `moveUnit` (the append) plus the swap, called from exactly the three
live paths: `executeMovePath` (ordinary and AI moves, the attack's move), `walkFleePath` (rout flight) and
`retreatOrDestroy` (the 00498be0 retreat). `moveUnit` keeps the lift, the #125 put-back, Undo and
`placeUnitInRosterOrder`. Test: `engine/tests/occupant_order_test.cpp`.

## Readers of the order (no change needed: they already read the original's list)

Every `unitsAt` reader in `engine/src` was classified (unfiltered grep).
- Slot 0 decides: the rear-attack / surprise check `00463840` at `48ac87` (`classifyMeleeDispatch`, the first
  occupant's facing log); the Charge opponent (`orders.cpp`, occupants[0]); the ladders' notice walk (first matching
  occupant, `combat_eligibility.cpp`); the top unit for a click (`battle_screen_input.cpp`, `devSelectHex`) and the
  drawing order (`map_renderer.cpp`).
- The defender slots start from this order. For an Engineer and a Stack-2 partner (the only pair a move or a
  retreat can end on: 004dca30 refuses two Stack-1 units) `fixupDefenderSet` gives [Engineer, partner] either way.
  A rout flight's walk can stop short on a transit hex (the flee flood has no stack-pair test), so an Engineer can
  end on a Stack-1 unit's hex; there the slots follow the list, and `stepUnit` gives the original's
  [Engineer, partner].
- Order-free: the fire estimates and return fire (sums: `fire_estimate.cpp`, `combat.cpp` shooter loop,
  `ai_planner.cpp` hexFireEstimate), occupancy counts (stacking cap, the Specialist-alone constants, the stack modal),
  and every side-only test (`enemyOccupied`, strict stacking, VP accrual, attack eligibility, the support count, the
  AI's friendly-or-empty scans, the restore validator), since a hex holds one side.
- Saves keep the list as it is (`multiOccupantHexOrders` / `applyHexOrder`); the abatis strip re-places in roster
  order (`00412950`), as the original does.

## #102

Its addresses (`45d492..45d4b6`) are this swap; this port settles it.

## Sweep and reach

`headless_sweep_s49_occupants.log`: identical to `headless_sweep_s47.log`. A temporary counter in `stepUnit` showed the
swap fired 0 times over the whole sweep: the AI seats almost never move an Engineer (BULLRUN_0: 1,011 steps, none by
class 2). Over the 33 scenarios with an on-board Engineer (`--play-to-end`, 150 s cap: 31 finished, EWASH1 and FRED1 were cut
short), Engineers stepped 37 times and the swap fired once (STONES1, turn 16, hex 2316); STONES1's outcome line is the same as on main. Mutations:
`mutate_s49_occupants.log`, 8/8 killed.
