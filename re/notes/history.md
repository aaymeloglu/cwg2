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

## Rest and Dig In

Plan for the order lane: reuse the supply credit's roster pass after the
order effects. Cover each schedule period, the idle sweep, refusals and
the direct selection refresh.

- `0044cc60..0044cc74` runs Rest effects before kind `0x0f`, including
  idle Rest from `004c00b0`. `0044ce05..0044ce19` runs Dig In effects before
  kind `0x0e` only for the ordinary order. The engineer terrain arm skips it.
- Both level tables agree (`004680b3..004680ee`, `00468482..004684b7`).
  Only the actor gets points. Rest gives 8 at night and 4 otherwise.
  Dig In gives 1 by day and 2 otherwise. Schedule periods 0, 1 and 2/3
  correspond to the existing day-phase boosts 0, 4 and 2 respectively.
- The first morale store reads Over Supply but precedes the order credit.
  The selection at `0044ccaf` for human direct Rest or `0044ce48` for
  visible Dig In refreshes the panel again after the credit
  ([panel stores](unit-panel-strip.md#103-executable-evidence)).
  Idle Rest and computer Rest skip this selection.
- In `re/dumps/dyntrace-oracle-w3` after attacks 2 and 3, HARDEE1 unit
  1000 goes from supply 8 to 10 and history 0 to 8. The idle day Rest
  accounts for both values: Over +8, Rest +4, ending decay −4.

## Move

Use the order roster pass after a successful walk and the computer’s
stop in place. Check rejection, transit, schedule, clamping and Undo.

`0044d572` calls kind `0x10` after `0045c1e0` returns, including its
current-hex return, before the remaining action check. Both tables
(`4680ee..4680fc`, `4684b7..4684c1`) subtract 16 from the mover only
at night. The clamp still runs by day. Retreat and flight do not enter
the Move command handler.

## Capturing a hex

Reuse the order pass for matching formations and check both scenario
levels and the live VP pair. The actor’s org supplies the side. At
`467ae1..467b84` matching +0x90, +0x98 and +0xa0 raw ancestor IDs
contribute independently, even when both are 99999. The two active
columns are corps and division for level 2, division and brigade
otherwise. An unresolved org supplies no ancestry.

After placement, kind 12 gives 2 to the mover, 2 per matching echelon
and 1 to the side. A nonzero sum of the live VP pair gives kind 19
as well (2, 1 per echelon, 1). Both precede VP creation or growth.
See `48b643..48b682`, `48c250..48c28f`, `48cfdb..48d01a`,
`48dbf2..48dc36` and the emulated rows in the Stage 15 history table.

## Friendly fire

Use the formation pass once per struck slot. Test the same two-unit
stack with and without friendly fire. The long-range tail at `48f601`
applies kind 17 to each friendly defender before deletion. Each costs
20 personally and 10 per matching formation, including a shooter that
shares an ancestor. There is no side term.

## Holding a melee position

Apply kind 11 when an active defender’s final check holds. Exercise both
wrappers with a single exchange and with a Charge. At `48b5ae`, `48cf46`,
`48c1bb` and `48db5d`, each hold adds one to the defender and one to
its lower formation. Equal unset IDs match. Ranged fire has no such call.

## Repulse

Apply kind 10 once on the relocation branch, including a return to the
same hex. Test both wrappers with and without a second exchange.
`48b6ba` and `48d059` skip an advance and defer the deduction if a Charge
continues. `48c2be` and `48dc6c` settle the second exchange. Both tables
deduct two from the attacker alone before `00498990`.

## Broken melee attacker

Credit an attacker loss only once and each unflagged defender separately.
Test the two-defender case and the Charge clamp. At `48b411..48b486`,
`48c01d..48c092`, `48cda3..48ce1a` and `48d9bb..48da32`, a slot of 2
uses kinds 8 and 9. Any other nonzero slot uses 6 and 7. Retreat costs
two personally and two per matching level. The winner earns two and one
per level. A rout doubles both. These entries precede the lift and follow
any `48c006` adjustment.

## Broken melee defender

Apply the break terms before displacement, including a trapped defender.
Check both wrappers and compare the unadjusted history and morale of
both participants in the HARDEE1 replay. The ordinary wrapper debits
first (`48b519..48b576`, `48c12b..48c186`), the rear wrapper credits
first (`48ceaf..48cf0d`, `48dacd..48db27`). In attack five, Hall’s
Brigade retreats from 14 to 8 history. Unit 1013 earns 4 for winning,
7 for advancing and 5 for capturing an objective.
Units 1009 and 1010 share only its corps and rise from −2 to 4.
The third attack’s defender starts at an inferred 10, so its ending 12
checks consistency only. Attacks two and four use recorded starts.
The replay reconstructs the live objective at 6959 by running the
shipped three-attack creation rule for attacks two through four.
Replaying on a fresh map misses five points for 1013 and two each
for 1009 and 1010.

## Short and long fire

Use the melee break terms before displacement. Check a retained short
retreat, a discarded long prediction, friendly scatter and an attacker
rout. At `48e4b8..48e511` and `48f39d..48f3d2`, a broken defender
costs its side the loss even in friendly fire. Only the shooter’s
win is suppressed. At `48f481..48f4b4` the attacker loses first and
the last standing long-range opponent wins. A seeded loss with no
such opponent has no recipient. The existing single attacker and
interleaved defender checks remain bounds of the port.

## Independent rout check

Apply kinds 4 and 5 immediately after the `00463df0` store. Test
the org level, active side, friendly fire and the additional break award.
A rout from the prediction or retreat check alone skips these terms.
The ordinary calls at `48b385..48b399` and `48bf6b..48bf80` use the
loser’s level for both. Rear (`48cd0a..48cd20`, `48d924..48d939`)
and defender fire outcomes (`48e411..48e428`, `48f1d1..48f1e6`)
use the winner’s level for the loss. The ranged attacker uses its own
level (`48f2f3..48f306`). Only the second ordinary and the ranged
attacker paths pay the loss first.

In the Stage 15 emulated rows, top level is 0 for level 2 scenarios
and 1 otherwise. For self, lower, upper and side the top loss is
(0, 0, −10, −8), otherwise (0, −4, −3, −3). The win is (5, 3, 3, 5)
or (3, 2, 2, 4). Reduce the side gain by one when the loser is active.
A friendly hit omits the win on the defender check only.

## Leader hits

Capture the struck index before replacement. Test the three ranks in
both scenario tables, a surviving officer and a death with replacement.
`00462a60` returns the hit index. Both credits use the victim’s org
level and that leader’s health after damage. Kinds −2 and −1 select
0/1 at zero health and 2/3 otherwise. The personal loss is rounded
from +0x70 times 4 or 2, then times 0.1. The Stage 15 emulation
table gives the remaining side and formation terms.

Melee calls at `48af37..48af4c`, `48b242..48b255`, `48bad0..48bae5`,
`48be24..48be37`, `48c9a9..48c9bc`, `48cbba..48cbcf`,
`48d5c5..48d5d8` and `48d7e1..48d7f6` always process the attacker’s
side first. Short fire uses `48e2c9..48e2dc`. Long fire suppresses
the shooter’s credit on friendly hits (`48ecd9..48ecec`). Both
refresh all defenders after the volley, so the first slot sees any
shared change from the second. The port uses the return pair
(`48f093..48f0a4`) for its existing return shot. The actual duel,
its gates and its second attacker remain under #11.

In BULL1 with seed 1, the first hit on Bonham’s Brigade costs 20
history (14 personal, 6 shared) and four morale. The five stored
values are 59, 54, 49, 44 and 40.

**Ranged timing bound (#67, ledger S15-B3).** The original refreshes
each long defender again at `48f161` before its check. A first defender’s
kind 4 can therefore affect the second. The port still resolves each
defender beside its check and uses the common post-volley refresh.
Repeating the refresh alone would also expose the first defender’s
kind 6 or 8 before the original applies it.
