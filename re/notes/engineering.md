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

## Plan

One terrain lane. Share mhxCodeDigits and the existing abatis helpers.
Use a local copy of the affected cells for the pre-check and commit.
Route human and computer orders through the same check and update the
capture tails. Save the net change and replay it on the loaded map before
resuming. Test failed probes, repeated changes, adjacency and saves.
