# Display menu 102

## Controls

* Accelerator 107 has 03 G/O/I (0x9c48/55/d7), 0b M (0x9c76)
  and 0b VK_F2..VK_F7 (0x9cda, 0x9cee..f2). 004d03b0 calls
  004869b0(1) for G/O/Ctrl-M (004d07fb, 004d0836, 004d0b24).
  Reuse panelClicksRefused including deviation 30. The other seven
  have no such guard.
* 0049f370 sets grid 005f3e0d off and range 005f3e08 on. 004d2c00
  flips Grid. 0041f880 checks both. 004d03b0 toggles Overview
  (004fecc4) by hiding or restoring its window, initially checked.
  Times Defended toggles 004f2e24 (initial dword 1).
* 00455ff0 and 004561a0 clear all six Show checks, check the active
  one only, and use 004f2e28 (initial dword 0) as a single choice
  1..6 in Ctrl-F2..Ctrl-F7 order. Repeating a choice clears it.

## Overview

00431da0 draws terrain, normal dots (00432390), highlights (00432570),
then viewport. The highlights are 3x3 in palette 250 (004f1134), placed
by 004321d0 at 3×column, 3×row minus 1 for odd columns, clamped at zero.
004317e0 sends left clicks in client coordinates to 00432230, which
subtracts (11,5). 00432350 divides each result by 3 and clamps at zero.
00432290 limits the resulting scroll origin to the map at the active scale.
The choices leave the main map alone, including the ownership flags
(0045ae60) and F11 report.

1. VP uses live grid +0x40/+0x44 sum > 0 and +0x98/+0x9c supply sum < 1.
2. Ready uses placement +0x98 < 1, MP +0xa0 > 0, side = viewer.
3. Fleeing uses placement < 1 and outcome +0xac = 2.
4. Low supply uses placement < 1 and +0x9c / weapon +0x68 <= 0.5
   (double 004ea110). The field is Full Supply (00406af8).
5. Commanders uses placement < 1, viewer's side and attachment +0xc0
   or org level +0xd4 = 0 at scale 2, otherwise level 1.
6. Reinforcements uses placement != 0. All unit choices test 004b79b0
   including the pending rows. Fleeing, Low and Reinforcements have
   no additional side test. 00434300 initially sets or clears every
   roster mark but only scans for placed targets. A pending enemy
   cannot be discovered. Restore rebuilds pending marks because older
   native saves left them set even under fog.

## Map

* 004b7a40 uses the outline sprite at y - 1, full or half, with palette
  index 0x76 (third argument of sprite_PutSpriteClipped). This precedes
  range shading. The ordinary movement and LOF overlays need 005f3e08
  and the current side = viewer. 0044a790 checks the same display byte
  when selecting. The native planner keeps its move caches regardless.
* 004d9180 between org and dug-in markers draws the +0xcc defenses
  count if positive and 004f2e24 is set. Counts above two use cell 3,
  with side and UNITTYPE Stack (only on double occupancy, else 0)
  selecting the MAPBITS row and column as registered by 00443dd0.
