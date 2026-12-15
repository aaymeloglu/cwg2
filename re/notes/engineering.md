# Engineering and captured forts

## Pins

- 004bad20 for class 2, 004bbbc0 and 004bbf30 probe the terrain operation
  on copies. The result, Dig In terrain flag and untouched full MP gate the
  order. 0044cda0 with works payload calls 004bc390 instead of 004bc690.
  004bc390 picks river before fort before abatis, then spends all MP.
- 004100d0 checks TRANSFX (00414700) for the combined terrain. 00410470
  chooses the first abatis tile whose BasePat list starts with zero or
  includes the cell's low byte at +34. 004102b0 removes it. 00499b40
  replaces a like overlay or fills a free slot. 00499bf0/00499c80 sort
  by terrain mask with empty slots last. 00412950 updates occupancy.
- 0040c920 tests the fort bit before the abatis bit. 0040ca10 drops
  fort overlays and clears the lead digit of MHX field 17 (+88, 00413d10).
  0040d710 sets it to 2, connects to intact and ruined neighbours and
  restores each reverse digit (4,5,6,1,2,3). Both passes retile adjacent
  fortifications, restoring the cells if any pattern fails.
- 0040d150 and 0040dad0 match intact and ruined tiles in file order.
  Compare BasePat, ground pattern (00499010 or 00499070, each actual
  digit reduced by one for the latter), road (004993f0) and Fort. Nine
  is a wildcard on either side except Fort, where only the tile has it.
  00412950 rebuilds the terrain word from resolved overlays, so capture
  replaces 0x10 with 0x20000.

## Computer orders (#87)

The computer selects its unit and calls `004bb9d0` at `476f16`. For a
class-2 unit this delegates to `004bbf30`, so the terrain must admit
works. When that succeeds `476f22..476f44` sends tier `0x411` and works
flag zero. The other works probe (`476f82`) follows a failed check.
The AI order dispatcher has already diverted routed and dug-in units.
`0044cda0` repeats the check before applying `004bc690` for flag zero
or `004bc390` for flag one. The human button uses flag one (`4baed2..4bafd9`).
Use the existing works probe for both seats and the ordinary supply
and recovery path for computer engineers.

## Engineer button (#87)

`004bad20` uses `004bbbc0` to paint the Engineer button and `004bbf30`
on a press. Both require an available operation, terrain permission
and untouched movement. Neither checks routed or dug-in status. A press
can therefore flash and submit a command which `004bb9d0` then refuses.
The submission flushes the pending undo snapshot (`44bbd5..44bc04`).
`0044cda0` skips work and sound on refusal but still calls `0044a670`.
This checks the costs of attacking, changing formation and moving. Only
a unit with no affordable action loses its remaining movement points.
Use the full grid bounds from `00474650` and the `00414e30` price with
enemy occupation and ZOC. This probe never enters the move flood, so
routed status, a full friendly stack and the playable map edge do not
suppress the price. An actual move still has to pass those checks.

## Plan

One terrain lane. Share mhxCodeDigits and the existing abatis helpers.
Use a local copy of the affected cells for the pre-check and commit.
Route human and computer orders through the same check and update the
capture tails. Save the net change and replay it on the loaded map before
resuming. Test failed probes, repeated changes, adjacency and saves.

## Campaign check

The bundled 17 campaigns ran to completion from both sides. Compared
with stage 57, 22 runs matched line for line. Twelve changed, including
these three with a different length or final battle result.

| Campaign and side | Stage 57 | With engineering |
|---|---|---|
| ALLWEST 0 | 17 battles, Major Defeat | 18 battles, Major Defeat |
| BIGWAR 0 | Minor Defeat | Draw |
| BIGWEST 0 | Major Defeat | Draw |

The combined five-feature run matched the engineering-only log across
all 241 battles. A control build disabled the two engineer branches
in `checkDigIn` and `applyDigIn` and the fort branch in `captureWorks`. This leaves the old abatis removal and the new table reader
in place. The 34 runs then matched all 240 stage 57 battles exactly.
The control isolates the changed orders and fort handling. It does
not establish the Windows outcome for an entire campaign.

River work is tracked separately in #333.
