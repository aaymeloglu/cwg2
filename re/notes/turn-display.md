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

In phases 0x3a0/0x3a1, `ui_RegisterUiWindows` (`00440270`) lists the battle
windows and `ui_CreateUiWindow` (`0043c8d0`) creates each with the frame
`[005f417c]` as parent. All are `WS_CHILD` (`0x40000000`) except two popups:

| id | class | style |
|---|---|---|
| `0x67` | MainWindowClass (the map) | child |
| `0x68` | DRLOverviewWindowClass (the floating Overview) | popup `0x80c04000`, owned by the frame |
| `0x69` | ChatWindowClass (net games) | popup `0x80c84000` |
| `0x74` / `0x75` | Unit1 / Unit2 panels, elements `0x34a`..`0x35c` | child |
| `0x346` / `0x347` | ButtonBar1 (Dig In, Rest, Formation) / ButtonBar2 (Tent, Menu) | child |
| `0x348` | MessageBarClass | child |
| `0x349` | TurnDisplayClass (Undo, Zoom, End Turn) | child |

The Turn Display's class, registered by `00419de0`, passes both battle
phases from `004c3c10` to `004c3ca0`.

**Every computer half disables the frame.** `004bf710` calls
`EnableWindow(frame, 0)` when the incoming half is the computer's. Both
branches do this (`4bf974` or `4bfa1d`, `4bfae2` or `4bfb83`). It hides the
sprite cursor too. A temporary enable around its phase change is undone, and
`4bffda` repeats the disable after the handover modal.

The opening half takes the same path. The briefing's START in phase 0x3e2
(`00449030`, `4492f7`) submits command `G` type 7 (`0044c490`). The command
runs through `0044bd20` → `0044d9b0` case 7 → `00449a10` → `00449ba0` →
`00405080` (`004057a0` for campaign battle 2+). The loader leaves phase
0x3a1 and calls `004bf710(0)` at `40567c` (`405b13`). Loading an INI save
also goes through `004bf710(0)` (`0040bfa0`, `40c5ab`).

`0042c4a0` sets autoplay at `42c50c` for types 1, 2, 11 and 12 and calls
`0042af70` directly, without the disable. It belongs to the `Data.dat`
`.scn` family, and no `.scn` file ships (campaign.md "The vestige"). Its
three callers:

* `4ddcff` in `004ddca0`, the phase-0x3e0 START;
* `45984b` in `00459790`, reached only from `0042d6a0` (`42da1d`), which
  nothing calls;
* `45839a` in `004582b0`, reached from `004ddca0`'s net branch (`4ddcf2`)
  and from `004dd9f0` behind `g_ModemGameActive` (`4dda6a`).

So in single-machine play it is not an opening path. Modem and net games
are out of the port's scope.

Every frame enable reachable during a computer half is paired with a
re-disable:

* `00483e50`, the shared notice and question box, and `0048f7a0`, the
  combat report;
* `video_EnterVideoMode` `00403aa0` / `video_ExitVideoMode` `004040f0`,
  which use the flag `[4eb8b8]`;
* `004297c0`.

The MsgBox close paths in `0047c2b0` enable the frame unconditionally, but
during battle they run only inside `00483e50`. The frame's other enables
belong to modem and net code, the legacy `004c4050`, the battle end
`004c0800`, and quitting to the menu (`0044de40`).

**What the disable blocks.** A disabled window and its children get no mouse
input (EnableWindow remarks), in the client or the non-client area. On a
computer half, no click or hover reaches:

* the strip: the Turn Display buttons, both button bars, the panels and
  their rows, the name strips, the mode icon and the message bar;
* the map `0x67`, so a right-click inspection does nothing either;
* the menu bar, which belongs to the frame itself.

The owned Overview popup is not disabled, so it still recenters and drags.

**Edge scroll is not blocked.** `main_IdleTick` (`004d2e70`) calls
`input_EdgeScrollTick` (`004d2eb0`) on every half, before `ai_ProcessTurn`.
It reads `GetCursorPos`. At a screen edge it forces the window's instance
to 0 (`[5f4158]` is the instance), so the scroll direction depends only on
the position and the flag `[5f28e8]`, which the display-mode code
`004cfb20` sets (`4cfc4b`, `4cfd14`). `WindowFromPoint` only decides the
cursor. `main_PostDeferredScrollKey` (`00434a80`) delivers the direction
with `SendMessageA(map, WM_KEYDOWN)`, and a disabled window still processes
sent messages. `input_ScrollMapView` (`00484350`) tests only the modem flag
and the phase. So the view scrolls at the screen edge while the computer
plays.

**The Overview forwards scroll keys.** `ui_DRLOverviewWndProc` (`004317e0`)
passes VK `0x21`..`0x28` on to the map with `PostMessageA`, and the
Overview keeps the keyboard focus on a computer half because it is not
disabled. So the arrow keys still scroll the map while the computer plays.
The port's scroll keys are not filtered by the frame gate and work on any
half, whatever has focus, so nothing is missing.

**The computer half uses the system cursor (#458).** When the preceding
half left the frame disabled, `004bf710` calls `input_ShowSpriteCursor`
(`0044f1d0`, at `4bf8d0` or `4bfa3e`) before re-enabling it. Show sets the
active flag and clears the system cursor with `SetCursor(NULL)`. This
leaves a human half with the sprite. The end path also shows it if the
frame is still disabled (`4bfbad`), though `004c0800` already enables it.

For autoplay, `4bf9ec` or `4bfb5a` calls `input_HideSpriteCursor` (`0044f200`)
before disabling the frame. Game types 0 and 10 on the second half
disable it earlier (`4bf974` or `4bfae2`), skipping that direct hide.
In both cases the idle tick (`004d2eb0`) hides the sprite over the disabled
frame. `WindowFromPoint` skips disabled windows, so the outside-window
path calls Hide at `4d30c6` or `4d3112`. The floating Overview's own
WM_SETCURSOR also hides it (`004317e0`). Hide clears the active flag and
restores the pixels under the sprite. It sets no system shape. The
explicit arrow loads (`0x7f00` at `4d30df` and `4d312b`) are on the other
branch, so the port uses SDL's default arrow as the replacement without
assuming which cursor Windows supplies over the disabled frame.

**Keyboard input is not settled.** The message loop passes the frame to
`TranslateAcceleratorA`. Its documentation lists a disabled window only as
suppressing `WM_INITMENU`/`WM_INITMENUPOPUP`, which suggests the
accelerator's `WM_COMMAND` still reaches `004d03b0` and each command's own
gate. Whether a disabled frame keeps the keyboard focus for plain keys is
not documented either. Neither the bytes nor a Wine run settles this, so the
port leaves keys as they were: each command keeps its own gate.

**HUD clicks.** A click on End Turn (`0x367`) in local play checks only the
editor and reassignment flags before submitting T (`0044c1a0`, `4c3e6c`);
`0044d0e0` advances even on a computer half.
Undo (`0x380`, `4c3f72..4c3fdb`) needs only a pending snapshot. The computer
can leave one: `4770b6..4770e9` submits a formation change with byte 3 = 0,
so `0044bbd0` stores a snapshot, and the `0x9cc3` handler in `004d03b0`
restores it without an autoplay test. Neither button is reachable while the
frame is disabled. The menu's End Turn and its shortcut use their own test
(`0x9c96`, `4d0e91..4d0e93`, `00486980(1)`), which checks the human side in
a single-player battle.

Port: on every computer half, `BattleScreen::routeEvent` drops clicks and
hover everywhere except on the Overview (`BattleHud::overviewTakesMouse`),
and `BattleScreen::update` keeps edge scrolling. Deviation 41 (#283) is
withdrawn: its "opening" case was the `.scn` path.
