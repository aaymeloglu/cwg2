# Options during battle

## Pins

* Menu 102, accelerator 107 and 004d03b0 (004d226c) open dialog 190
  for 0x9cd5 without changing phase. In 004d3700, outside the two
  selection phases, 4d9..4db and 4e1..4e9 are disabled. Time is also
  disabled with fewer than two network players. Control 4cf starts
  disabled in the resource. The timer in #263 is separate.
* 004d3150 initializes 004fecd4 to 1 during play. Controls 4ef, 4f1,
  4f2 start music 19, with the 004aff50 remap. 4ee turns music off.
  4dd stops all effects on disable. 4dc controls clips, 4df next-unit
  selection and 4e0 the startup Windows display-mode flag (0041a3a0).
  46e saves flags via 00485550 and closes. Changes are live.
* Dialog 190 labels 4eb Always and 4ea Never, reversed in numeric
  order. 0048f7a0 skips the final table for 4ea, for 4ec during
  autoplay and for 4ed outside autoplay. This is after separate rout,
  retreat and leader notices in the combat wrappers.
* Scroll 435 is the delay in 00484350. Move 436 is the delay after
  each drawn point in 004c4d00, 004c5220. Stage 53 move pin V6 gives
  the point counts. WIN95/flags.cfg byte 0x16 is zero (every point).
  004d35b8..004d35bd snaps a user change at 100 or above to 150.

## Deviation #340

004d354d selects Scroll at 005f3df2 and 004d3560 selects Move at
005f3df3. The handler at 004d3578..004d35bd operates on four bytes
starting at either address. With Scroll 0, Move 4 and the next two
bytes zero, one click to increase Scroll reads 1024, adds one and
clamps to 150. Storing 150 clears Move. A thumb drag at 004d3590
also overwrites the adjacent bytes.

Keep each slider bound to its own preference. Preserve the endpoint
snap for the edited slider alone. Check both directions through the
battle dialog and reload the saved preferences after each edit.

## Plan

Reuse the battle overlay and OptionsScreen widgets. Preserve the map,
selection, palette and phase on return. Use the existing battle playlist,
effect player and combat modal queue. Share movement timing between
the walk, voice and video hold. Exercise the live menu and accelerator,
locked groups, audio, report gates and both slider paths headlessly.
