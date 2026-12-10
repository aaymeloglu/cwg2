# Stage 50 lane A pins: the ui.c widget class on the campaign end and hospital screens (#199)

One pass over the bytes (disasm.py 0x448400..0x4485e0; decomp 00447d00..004485e0, 004d8830..004d8b90,
00401000, 00401360, 004015f0, 004015a0, 00401c10, 004d2e70). Data via va.py.

## W1. The widget record and the kind table

- Builder base 004d88d0: +0 next, +4 kind, +8 x, +0xc y, +0x10 w, +0x14 h, +0x18 id, +0x28 enabled = 1,
  +0x30 the backbuffer. The group builders zero all 0x48 bytes first (004de010 then 0x12 dwords), so
  +0x24 (pressed) and +0x2c (last repeat time) start at 0. +0x34 = table[5] (sticky), +0x38 = table[7]
  (command), +0x3c = sprite table + table[6] * 0x24, +0x40 / +0x44 = table[8] / table[9] (label).
  The new widget is linked in FRONT of the list (+0 = old head), so the head is the last built.
- Kind vtable 0x4f2488, 0x10 per kind: handler, draw, hit test, destroy.
  kind 0: 00448400, 00448210, 00447d00. kind 1: 00448660, 00448630, 004485e0. kind 2: 00448850,
  004487b0, 00447d00. kind 3: 00448b00, 004489c0, 00447d00. kind 4: 00448e80, 00448e70, 00448e40.
  kind 5: 004484d0, 00448210, 00447d00.
- Builders: 004d8830 kind 0, 004d8920 kind 1, 004d89b0 kind 2 (adds a kind 3 through 004d8aa0),
  004d8aa0 kind 3, 004d8b10 kind 4, 004d8b90 kind 5.

## W2. Hit test 00447d00 (inclusive)

`x <= px && y <= py && px <= x + w && py <= y + h`. No enabled check: a disabled widget is hit like an
enabled one.

## W3. Dispatch 00447d60 -> 00447eb0

- 00447d60 (each widget window's WndProc calls it first): 0x201 SetCapture, remembers the window and
  list (0x5024cc, 0x5024d4), 447eb0(0x201); 0x202 447eb0(0x202) then ReleaseCapture; 0x505 447eb0(0x505);
  0x200 447eb0(0x200) then input_HandleMouseMessage. It returns 0 for 0x201/0x202/0x505, so the
  window's own 0x201 handler still runs after the widgets took the click. Left button only.
- 00447eb0 0x201: the first widget in list order whose hit test passes is captured (0x5024d8) and gets
  0x201. 0x200/0x505: to the captured widget if any; else 0x200 does hover (0x506/0x507, which kinds 0
  and 5 ignore) and 0x505 does nothing. 0x202: to the captured widget, then the capture clears.
- 004480c0 sends 0x505 at the cached pointer (0x5f3e14, 0x5f3e18). main_IdleTick 004d2e70 calls it,
  and WinMain 00434740 calls main_IdleTick whenever PeekMessage finds nothing: one 0x505 per idle pass.

## W4. Kind 0 (button) handler 00448400

- 0x200: pressed (+0x24) = hit(pointer) (44841c..448440, through 00448180, which redraws on change).
- 0x201: pressed = 1 (448445).
- 0x202: if hit(pointer) (448456..44846f): post 0x508 with +0x38 (44847b -> 004484b0), then pressed = 0
  unless sticky (+0x34). Outside: pressed = 0, nothing posted (448496).
- 0x505 is ignored.

## W5. Kind 5 (repeating arrow) handler 004484d0

- 0x201 (4484fd..44851e): pressed = 1, post +0x38 at once. +0x2c is NOT written here.
- 0x202 (448520..44855a): pressed = 0 (inside and not sticky, or outside). Nothing posted.
- 0x505 (44855b..4485a6): 004485b0(w, 0x1f); if it passes, post +0x38. Then pressed = hit(pointer).
  The post is not gated on the pointer: a held arrow keeps posting after the pointer leaves it, only
  the pressed look follows the pointer.
- 0x200 (448582): pressed = hit(pointer).
- 004485b0(w, gap): `now - [w+0x2c] > gap` (signed) -> [w+0x2c] = now, 1; else 0 (timeGetTime).

Consequence (harmless, ported): +0x2c starts at 0 and the press does not stamp it, so the first idle
pass after a press posts again at once. Even the shortest click moves the text two lines, then one
more per 32 ms held (> 31 ms). Worked example: a 40-line hospital report at the top; a click on the
down arrow held about 100 ms (press, the idle pass at once, then 32, 64, 96 ms) leaves line 6 at the
top, not line 2.

No double-click messages reach these windows: the GenericWindowClass (main_RegisterWindowClasses
00419de0, style 0x1023) has no CS_DBLCLKS, so every press is a 0x201.

## W6. Draw 00448210 (kinds 0 and 5)

Enabled (+0x28): sprite_PutSprite(frame +0x24, set +0x3c) at (x, y), i.e. the widget's first sprite
plus 1 while pressed; then a label for +0x44 = 1 or 2 (none here, table[9] = 0). Disabled: 00448380
copies the rect back from the backbuffer (+0x30), so the painting shows, pressed or not.

## W7. The two screens' widgets

- Hospital 00401360: 004d8b90(0x4eb1f8, 2) arrows, then 004d8830(0x4eb1d0, 1) done.
  0x4eb1f8: id 1 (22,78,27,35) sticky 0 sprite 0 cmd 1; id 2 (22,386,27,35) sticky 0 sprite 2 cmd 2.
  0x4eb1d0: id 0 (590,439,42,19) sticky 0 sprite 4 cmd 3. Sprites 0x4eb0b8 (6 cuts): up (302,1),
  up pressed (358,1), down (329,1), down pressed (385,1), all 27x35; done (302,37), done pressed
  (338,37), 35x17.
- Campaign end 00401c10: 004d8b90(0x4eb3e0, 2) arrows only. 0x4eb3e0: id 1 (22,78,27,35) sprite 0
  cmd 1; id 2 (22,386,27,35) sprite 2 cmd 2; sticky 0. Sprites 0x4eb278 (4 cuts, 25x33): up (17,314),
  up pressed (17,351), down (46,314), down pressed (46,351).
- Both WndProcs gate the scroll in their 0x508 handler (004012d0/004012e0, 00401980/00401990), so a
  disabled arrow's posted command does nothing. Campaign end's own 0x201 (004015f0) runs 004015a0
  after the widgets on every left click, so an enabled arrow's edge pixels (x = 22, x = 49, or the
  up arrow's top row y = 78) scroll and then leave. The down arrow's top row stays: 004015a0's
  up-arrow entry (bottom bound compared with x) keeps any 22 < x < 49 below y = 78.

## W8. The other 00447d60 users (not converted in this lane)

| Original | Widgets | Port screen |
|---|---|---|
| 00449030 briefing (004493b0 -> 00449500) | kind 5 arrows x2, kind 0 | BriefingScreen (screens lane) |
| 00459b30 ui_ChoiceWndProc (00459dc0 -> 0045a250) | kind 0, kind 2 (+ kind 3) | CampaignSelectScreen |
| 004d4580 ui_LoadSaveWndProc (004d4ce0 -> 004d4e90) | kind 0 x3, kind 2 (+ kind 3) | LoadSaveScreen |
| 004d6cb0 (004d76a0 -> 004d7870) | kind 0, kind 2 (+ kind 3), kind 1 x2 | ScenarioSelectScreen |
| 004cb650 ui_WeaponsWndProc | kind 3 x3 | ArmoryScreen (ArmoryStepper, Stage 42, already ports W2/W3/004485b0) |
| 004caeb0 Command Tent | kind 4 | CommandTentScreen |

The kind 0 button-up (W4) and the inclusive hit test (W2) apply to the kind 0 buttons on the first four
as well; the briefing's arrows are kind 5 (W5).
