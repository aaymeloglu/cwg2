# Morale history (#42)

## Ending half

Plan for the turn lane: use `ceilAwaySlack` for the ending roster pass in
`TurnController::closeHalf`. Test the sign, threshold, side and order of the
write. Combat credits remain separate.

- `004bf72d..004bf790` runs after the ending side's `004c0070` and before
  VP accrual at `004bf7bf` and the phase test at `004bf7c7`. The same load
  guard as arrivals applies. The loop visits every roster row with side
  (`+0xb4`) equal to the current player and nonzero history (`+0xd8`).
  Removed and exited slots in the port no longer exist in that roster.
- `00467c11..00467c37` multiplies history by 4 and then 0.01
  (`004ea230`, `004ea200`), calls `00475280` (round away with slack),
  and multiplies by four. `004752b0` gives the signed step's direction.
  `00467c45..00467c75` subtracts the step, limited to the magnitude of
  the original history. This changes the input to future morale calculations
  without refreshing the stored morale.

## Over Supply

Plan for the orders lane: apply kind `0x12` in `applyResupplyToUnit` on an
accepted Over request, before the Rest or Dig In stat calculation. Exercise
downgrades, refusals, the other tiers and the roster clamp.

- `004bdc69..004bdca2` bypasses No and calls `00467c80` with kind `0x12`
  for Over (`0x410`) before either the cost or grant routine limits the
  effective tier. The port's affordability check precedes all of these
  writes, so an unaffordable request cannot leave a credit behind.
- Both level tables give the requesting unit +8 (`00468119`, `004684d8`).
  All shared terms are zero. The common `00468501` call still visits
  every arrived row (`+0x98 == 0`, `00467adb`) matching the actor's org
  side (`+0x84` against roster `+0xb4`, `00467acf`). It adds the unit
  term at `00467b7c` and clamps *every* such row to [-100,100] via
  `00467b84` → `00467bb0`. A manual Rally or Charge can exceed that bound.
  For a missing org the port uses the actor's side.
- The effects in `004bb760` and `004bc690` consume supply before storing
  morale (`004bb859`, `004bc76b`), so that store already sees the credit.
