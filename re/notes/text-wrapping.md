# Text wrapping (#200, #293)

One lane. Share the scan, separate the scroll count from painted lines, and
check the select description against re/oracle/10-battle-select-populated.png.

004d7d20 paints SCF +0x46 in phase 0x3e1 and CMP +0xec otherwise.
0045a460 paints the campaign choice. Both inset (107,270,530,341)
at 004ff848 / 004f3e18 by four and call 004d5c80 with 005e0618, ink -1,
alignment zero. 004d5cb0 starts at the top, advances by font leading and
stops before a partial line. Capture 10 breaks after “battle”, “Brigadier”,
“ill-” and “was”. Capture 05 shows the unselected campaign welcome.

004d5cb0, 004d5ee0 (004d5f6a before 004d5f89) and 004d6130 skip spaces
after soft breaks only for drawing. Their measurement starts before the skip.
004d63b0 skips before measuring and controls report scrolling.
