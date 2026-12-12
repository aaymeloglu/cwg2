# Reinforcements Report (#314)

The existing reinforcement fixtures exercise placement. The on-demand report
uses the pending roster independently. Pins below are for WIN95/Cwg2.exe.

## RR1. Entry and controls

- 004d1364..004d13a0 calls 004869b0(1) for 0x9ca0 (accelerator 107 Ctrl-R),
  saves the battle phase and enters 0x3dd. This checks the AI/local player
  gate, with no extra campaign-side test. 0043cce0 picks music 5.
  0042c660 dispatches to 0042c8b0. WM_CREATE installs REINFRPT.LBM
  indices 10..245 and requests the first page. The offset at 0058f084
  persists on reopen. Done plays sample 3, returning to the caller via
  004ddd40 from battle. The command-tent return flag is clear on this path.
- 004caeb0 calls 004d8b10 on U5COLOR or C5COLOR with the five records
  at 004fe470. Pixel value 3 (00448e40) is the third record, 004fe490,
  command 65 and caption slot 148 (resource 149). This sets 004fe46c before 3dd, so Done in
  0042c8b0 returns to the Command Tent (3d2).
- 0043d060 registers the following bounds. 0042a150 and 0041a570 map
  hover messages to the indicated string resources. 00453f70 cuts
  MOUSE01.LBM at y 352. 0042c8b0 paints the first sprite of each pair
  and passes those same pairs to 00485090 (av.md). Done has no flash.

| Command | Left, top, right, bottom | Hint | Pair x |
|---|---|---|---|
| 365 up | 36,48,59,84 | 126 | 296,319 |
| 366 down | 36,356,59,392 | 125 | 342,365 |
| 379 earlier | 486,150,522,173 | 94 | 389,425 |
| 37a later | 538,150,574,173 | 95 | 461,497 |
| 367 done | 590,439,625,457 | 127 | baked |

## RR2. Rows and times

- 0042c8b0 changes the offset by one turn, clamping earlier at zero
  and later at the current player's last nonzero placement turn minus
  current turn, floored at zero. Either requests the first page.
- 00447650 prints the current date at (67,34), heading row at y 68
  with x 68,191,351. 004f242c..004f2487 give casing, punctuation and
  spacing. 004d5c80 centers the selected arrival date without year in
  (440,85)..(620,320). Dates use 004704a0 with the corresponding
  TURNTIME row. 0049fa20 builds the header font 005f44d0 from FONT5
  rows 277/307, the body 005f4144 from FONTS rows 212/221.
- 00447854..00447896 collects current-side roster slots with nonzero
  +98 exactly equal to that turn. 00447600 compares the third record
  field (roster +5c, unit type id) ascending. Same-type order matters.
  004df390 swaps the middle to the front, partitions past ties and
  uses 004df4f0 for eight or fewer (swap the first maximum to the end).
  00447aa0 prints type text, roster name and original men (+b8) at x
  69,192,358 and y 80 + row * (9 + 5). Name clip ends at x 327.
- 00447668 clears the line counter. 004479d2 increments it before the
  first draw. 004479f3 advances by two, making the equality with 18 at
  00447a0a and 00447a1f..00447a29 unreachable (#339). 00447999 counts
  18 back, 0044792d advances past the last shown, and the page flag
  remains set until a new time resets it (004478e2).

### Deviation #339

004479e7 pushes the line number before 004479f3 adds two. The roster
index advances by one at 00447a12. The result is extra vertical space
between entries, with no units skipped in roster order. The original
draws at y 94, 122, 150 and so on. In CHAT5 the last of 18 Union arrivals
on turn 29 would start at y 570, below the 480-pixel screen.

Keep the first entry at y 94 and use one 14-pixel line per unit. Line
18 starts at y 332. Show both arrows when the selected turn needs more
than one page. Use the existing 18-record page step and reset to the
first page on a time change. Check the rendered names for CHAT5 and a
19-record fixture, including the return trip from the second page.

## RR3. Report overview

00440270 registers a DRL overview, 3 pixels per cell plus 2 by 12 chrome.
00431bb0/00431cc0 place it at x 530 minus half client width, y 180.
00447650 sends 509 with current player and selected turn. 004317e0
omits the viewport frame and calls 00431da0. Draw base and overlays with
odd columns shifted one pixel up. 00432390/004321d0 draw the selected
arrivals only, clamped at the top, 3x3 markers in colors 249/252
(004f1128/2c), outlined for WEAPON Range >= 2 (004b4be0). 00432570
then draws the Display highlights, as described in battle-display.md. 00447bc0 also attempts
the legacy overview under the window. Its cache loader 004196f0 is
on the older scenario path (004d2700), and 004b4070 rejects a null
cache. Use the live DRL minimap.

The floating Win32 overview has to fit inside the port's 640x480 canvas.
Preserve its client pixels at 3 per cell, scaling down the displayed image
only if the full window would cover the names, time arrows or Done.
