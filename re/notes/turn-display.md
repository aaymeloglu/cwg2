# Turn display (#158, #315)

One HUD lane. Feed the schedule period at entry and half changes. Recompose the
window over the baked strip and compare both sides against the source pixels.

004554b0 loads SCRNPART at 005e1738 and cuts the window wood from (451,50)
or (3,50). 00454b50 cuts eight 28 by 16 icons from (290,213) on that sheet.
004c4c80 maps TURNTIME flags 0 through 3 to cells 1,3,0,2 plus four per side.
004c4bb0 paints the icon at (3,2), then Undo, Zoom and End Turn at x offsets
36, 73 and 143 (0x8f) on the same row. These are window coordinates. The
precomposed row at y 418 has a different layout. The port keeps its strip
baseline at y 458 and uses the window origins from battlefield.md.

0043d060 phase 0x349 registers Undo, Zoom and End Turn at inclusive x ranges
36–71, 73–108 and 143–178. Their y ranges are 2–18, 2–18 and 2–16 (0044e960).
