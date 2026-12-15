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

## Configured turn limit (#263)

The Options handlers store 0, 5, 10, 15, 20 or 30 minutes at
`005f3de0` (`004d3150`, IDs `4e1..4e6`). `004d3700` disables these
radios with fewer than two network players. The port keeps that local
UI restriction and reads the existing `timeLimit` preference (index 0–5).

After the handover and before the rally sweep, `4bfea4..4bfec9` saves
the time at `00514f28` and starts timer 17 at 500 ms for a nonzero limit.
`004c4860` formats the remaining whole seconds for string 416 with
`%2.d:%2.2d` (`004fd7b0`), or `0:00` after expiry. The timer handler
`4d0026..4d00e9` refreshes the title and returns while elapsed seconds
are **at most** the limit. It then kills the timer before showing
`00483e50(0x78,0,0,...)`. Cache slots 0x17a and 0x1b1 map through
`0041a570` to strings 377 (“Question?”) and 604 (“Time just ran out.”).
Audience 0 hides it on computer halves. Type 0x78 gives it 30 seconds.
The next call builds the ordinary End Turn command (`0044c1a0`, tag T),
including bulk resupply, then submits it.

The port accumulates frame time and delivers expiry once the current
action or dialog has finished, without replacing a pending decision.
