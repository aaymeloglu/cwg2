# Selection controls (#269)

`004d76a0` and `004d7870` build the same controls for a new battle and
a new campaign. `004ff728` holds the Options, Back and Start plate records
(commands 1, 2 and 4). The normal/pressed pairs in STARTJ start at sprites
0, 2 and 6 of `004ff4e0`. `00448210` shifts a kind-0 plate's label two
pixels right and down while held. The separate campaign battle choice
builds only Start for local play (`0045a250`, `004f3d68`, cuts `004f3b98`).
Use the shared `UiWidgetList` for plate capture and release (Stage 50,
widget pins W2–W4).

`004d8920` builds kind-1 flags from `004ff7c8` (Confederate, command 5,
first cut 8) and `004ff7e8` (Union, command 6, first cut 12). Each group
has faded, half, full and mask cuts. `004485e0` checks the inclusive
rectangle and then the mask byte, using the pointer at first sprite
+0x8c. `004b4950` stores the data pointer at +0x20 with stride 0x24, so
this is cut 3 in the group. The mask origins are (269,100) and (270,168).

`00448630` draws state 0, 1 or 2. A hover sets 0 to 1 and leaving clears
1 (`448738..44876e`). A press remembers the state and draws 2. Dragging
off restores the remembered state and dragging back draws 2. Release
outside resets to 0 without posting. Release inside posts the command
(`4486a3..448733`). `004d7fb0` resets the previous flag on a change of
side. Choosing a flag does not commit until release.

## Captured rows and scrollbars (#269)

004d89b0 makes a kind 2 list with a kind 3 bar. Rows use the height of
005e0618 plus 2 (9 + 2, see fonts.md). The page step is one less than
the number of visible rows, with a minimum of one. These tables all
give a 184 × 110 list and an 11 × 110 bar.

| Screen | Table | List origin | Bar x | Command |
| --- | --- | --- | --- | --- |
| Campaign choice | 004f3df8 | 21,129 | 216 | 10 |
| Campaign or historical scenario | 004ff808 | 21,129 | 216 | 10 |
| Alternate scenario | 004ff828 | 412,129 | 607 | 11 |
| Load and Save | 004ff2e8 | 130,179 | 325 | 12 |

0044889c..00448910 clamps the row under a press, captured motion or idle
tick to the item range. Selection uses the previous scroll position.
00448960 steps the view when the pointer leaves the visible rows and
the linked bar's 31 ms timer permits. A change posts the list command.
Release posts again without recalculating selection (0044891b..00448947).

00448c19 stores the pressed part from 00448c80. Motion and idle repeat
only over that part, except that a captured thumb continues outside
the bar (00448b4b..00448bd7). The two arrow zones step one row and the
track pages by nine. Thumb travel is height minus 33. The drag calculation
subtracts 16 from the pointer offset and rounds to the nearest row
(00448dc0). The port runs one idle tick on a tap batched into one frame,
as for the briefing arrows.
