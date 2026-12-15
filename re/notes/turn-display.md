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

## Computer turns and the HUD (#283)

The Turn Display is a child window in both layouts (`00440270`, id
`0x349`, style `0x40000000`). Its parent is the frame `[005f417c]`
(`0043c8d0`). The class registered by `00419de0` passes both battle
phases from `004c3c10` to `004c3ca0`.

* At handover, `004bf710` disables the frame for the incoming computer
  side. Both branches do this (`4bf974` or `4bfa1d`, `4bfae2` or
  `4bfb83`). A temporary enable for the phase change is undone, and
  `4bffda` repeats the disable if needed. The child gets no clicks.
* On a fresh start, `0042c4a0` instead sets autoplay at `42c50c` for
  types 1, 2, 11 and 12 and calls `0042af70` directly. That path
  lacks the frame disable. The normal message pump (`434959` in
  `00434740`) dispatches input between idle ticks. `004d2e70` runs
  `004c0a20` → `00475740` for one order then `0044bd20` to drain
  commands. The reentrancy guard protects order processing, not input.
* A HUD click on End Turn (`0x367`) in local play only checks the editor
  and reassignment flags before submitting T (`0044c1a0`, `4c3e6c`).
  `0044d0e0` advances even on a computer half. The menu and shortcut
  use a separate test (`0x9c96`, `4d0e91..4d0e93`, `00486980(1)`)
  that checks the human side in a single-player battle.
* Undo (`0x380`, `4c3f72..4c3fdb`) requires a pending snapshot in local
  play. Even the computer can leave one. For example, `4770b6..4770e9`
  submits a formation change with the last argument to `0044c200` set
  to zero. That sets command byte 3 to zero, so `0044bbd0` stores an
  undo snapshot. The `0x9cc3` handler in `004d03b0` restores it without
  an autoplay test.

Deviation 41 keeps both buttons inactive on every computer turn. This
extends the handover protection to the opening turn. Zoom and the other
spectator controls are tracked separately in #405.
