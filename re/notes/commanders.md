# Commander reassignment and influence (#54)

## Reassignment in play

* Menu 102 command 0x9c9f (A), 004d1238..004d1355. The current player's selection
  (00417010 treats enemy inspection separately) and no autoplay are required.
  +0xc0 must name a commander and MP must equal UNITTYPE +0x30, else string 657.
  String 658 uses rank name and leader name. Both are notices (00483e50,
  0x66/3/0). There is no Yes/No test. The placing record 005072e0 comes from
  004dc6d0 on the attached org (index +0xc4), with placement gate from org +0xd8 (004dc7c2, f21).
* 004dcdb0 tests the placing org's level +0xd4 against scenario scale 2 → 1
  or 3 → 2. 004d9180 draws only units matching that org's +0x98 (scale 2)
  or +0xa0 (scale 3). The selected attached unit takes the large star. Ordinary
  selection still draws the small marker. The command flag 004ffa08 blocks
  cycling, Skip (004d03b0), the End Turn button (004c3ca0), Rest (004bb500),
  formation change (0045d9c0) and Dig In (004bb9d0).
* 00417010 clears mode on right-click. 004161e0..004163ac on left-click
  requires a playable hex (00475620), a first occupant with strictly deeper
  level and matching ancestor and placement gate. Neither target MP nor
  distance enters. A rejected click leaves mode active.
* 00416392..004163a7 → 0044c720 encodes source, target and attached org index.
  0044bbd5..0044bc04 clears the undo snapshot on submission.
  0044bd20 dispatches C to 0044d610, which clears source +0xc0/+0xc4, sets
  both on target, resolves references (00408b70), selects the target, waits
  500 ms, leaves mode and redraws. MP is unchanged. The native save already
  carries +0xc4. The engine derives org partners and commander references
  from the live indices. The other stores mentioned in #54 are editor-only.
  004165ba follows the editor branch of 004161e0. 0046bc16 belongs to
  0046b2d0, the organization editor (menu 103 command 0x9cb6, 004d1851).

## Influence

* 0044abe0 caches distances on scenario load (00405080), reload (004057a0,
  00405c20, 0040bfa0) and after arrivals and MP reset (004c02d0), including
  pending units. No refresh in C or after individual moves. Both lookup
  helpers use the last remaining roster reference to the ancestor (org +0xd0,
  00408b70). 0044acf0 uses +0x94 at scale 2, otherwise +0x9c. 0044ade0
  uses +0x9c at scale 2, otherwise +0xa4. A self ancestor is excluded.
  Distance 00434080 in 0..3 sets +0xdc to 1, 4..8 sets 2, else 0.
  +0xe0 is 1 at 0..3 inclusive, otherwise 0.
* 0044aed0 uses the attached commander if present. At nonzero difficulty
  0044af7e..0044b0a3 takes the first partner's own leader. Add half the
  signed difference at band 1, a quarter at 2, truncating toward zero.
  Only +0x6c always blends. +0x68 and +0x70 need partner formation 1.
  Without an attached commander and with +0xe0 set, 0044b0c7..0044b191
  adds half the difference to the second partner's attached commander
  across all three slots. Both lookups use live references. Rescale each
  contributing record by its own health (0044b8b0) before arithmetic,
  clamp only at the end (0044b197..0044b209).
* 0044b220's display copy uses its existing side gate and excludes level 0
  from the first blend and levels 0 and 1 from the second (0044b366..0044b68b).
  0044b7a0's raw comparison remains unchanged. HARDEE1's recorded roster
  dumps include both distance fields, but no leader scratch blocks.

## Replay

`commander_test.cpp` compares both bands with the 49 HARDEE1 records
for each of three attack snapshots. The second snapshot retains the first
bands despite position changes. The third uses the next half's distances.
Synthetic tests cover the live ratings, the two scenario scales, inspection
of an enemy before pressing A, cancellation, transfer, the hold and save/load.
