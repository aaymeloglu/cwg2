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
