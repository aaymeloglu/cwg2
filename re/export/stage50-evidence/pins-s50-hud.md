# Stage 50 lane B pins: HUD button feedback (#255), the AI's Charge icon (#254)

## #255 `audio_PlayButtonFeedback` 00485090

Args (cdecl, 7): pressed sprite, normal sprite, sprite set, x, y, zone, click-area index.
Every HUD caller passes x = y = area = -1 and set = `&DAT_00583010`.

- 4850a3: `y == -2` is a debug flag (message boxes at 4851ed / 485255); never passed.
- 4850b0..4850f8: with x and area both -1, the area is `input_FindClickAreaByWindow(zone)` (0044eee0); the
  sprite goes at the area's (x0, y0) (`+0`, `+4` of the 0x14-byte record), and the present rect is its
  width/height (`+2 - +0`, `+6 - +4`).
- 485108..48511b: `if (zone != 0x357) audio_PlaySfx(3, 1)`: Butpress, FIRST, before any sprite. The gate
  skips the sound only.
- 48512e..485185: maps the area's window point to the main window.
- 485189..4851dd: `if (pressed > -1)`: `sprite_PutSprite(pressed)` (4b4530), `render_PresentFrameRect`
  (4548e0), `input_OnMouseMove`, `util_DelayMs(0x3c)` (485980: a GetTickCount spin; it pumps only the
  audio service 4afef0 every 50 ms, no messages).
- 4851fa..48524b: `if (normal > -1)`: the same with the normal sprite, then another 60 ms.
- 485262: `input_OnMouseMove`; return. The caller's action runs after, about 120 ms after the click.
- So: sound, pressed 60 ms, normal 60 ms, action. 0x357 (Formation): pressed 60 ms, normal 60 ms, no sound.
  The normal sprite stays in the frame buffer until the window's next 0x503 repaint.

### Sprite set `DAT_00583010` (00453f70), sheet MOUSE01.LBM

`DAT_005f3dc4` = MOUSE01.LBM (`input_LoadCursors` 0044f3f0). 00453f70 cuts it (`FUN_00455ce0(set, &ctr, x,
y, w, h, 1, 0x33)`), colour 0 keyed (the Armory's done cut from the same table is drawn keyed).

| Button (zone) | Pressed (param 1) | Normal (param 2) | Call site |
|---|---|---|---|
| Dig In 0x355, class 2 | `5812da` (0xed,0x11b) 34x19 | `5812df` (0x111,0x11b) | 4baed2..4baef2 |
| Dig In 0x355, other | `58300b` (0x61,0x52) 36x19 | `58300f` (0x61,0x3d) | 4baf37..4baf57 |
| Rest 0x356 | `5815c1` (0x85,0x52) | `5815c3` (0x85,0x3d) | 4bb0de..4bb0fe, 4bb1bb..4bb1db |
| Formation 0x357 | `5815c4` (0xa9,0x52) | `5815c8` (0xa9,0x3d) | 4bb251..4bb271, 4bb2bc..4bb2dc |
| Tent 0x35a | `58300e` (0xcd,0x52) | `58373e` (0xcd,0x3d) | 0048a110 (2nd call) |
| Menu 0x359 | `58373c` (0xf1,0x52) | `5811f0` (0xf1,0x3d) | 0048a110 (1st call) |
| End Turn 0x367 | `5811f1` (0x115,0x52) | `5812d8` (0x115,0x3d) | 4c3e02..4c3e23 |
| Zoom 0x37f | `5815c5` (0x10f,0x101) 34x19 | `5815c9` (0x10f,0xec) | 4c3eaa..4c3ecb |
| Undo 0x380 | `582110` (0xeb,0x101) 34x19 | `583008` (0xeb,0xec) | 4c3f9a..4c3fba |

### Where the port draws them

The port's strip is SCRNPART.LBM row y=418 (two 190-px blocks). `hud_cut_match.py` (this dir) searches
that row for each MOUSE01 cut, colour 0 ignored. Every normal cut is found byte-exact at the strip top
(y=418): Dig In at block offset 2 (src x 452), Rest 39, Formation 76, Tent 113 (ButtonBar block, src x 450);
End Turn 155, Undo 33, Zoom 70 (TurnDisplay block, src x 2). Menu matches at 150 with 10 differing pixels.
No pressed cut and no class-2 or disabled cut appears in the row. So the strip's resting art is the normal
cut, and a pressed cut drawn at the normal cut's offset replaces it exactly.

### Callers and their gates (sound and flash happen only past them)

- ButtonBar1 `ui_ButtonBar1WndProc` 004bad20, WM_LBUTTONDOWN: `004869b0` (no arg), hit test, then the
  `DAT_004feca0` override (menu ids 0x9c97/8/9 post zone 0x355/6/7 here: 004d03b0:413-438, accelerator
  table 107: D, R, F). Each zone: no unit selected (`DAT_005e1730 == -1`) returns silently; `004869b0`
  again; then the pre-check:
  - 0x355: class 2 `004bbf30`, else `004bb9d0` (the 0x355 feedback sits inside `g_EditorMode == 0`).
  - 0x356: `004bb500`.
  - 0x357: `0045d9c0`.
  A failed pre-check returns before the feedback: no Butpress, no flash, and no text. Each pre-check
  first calls a silent twin returning 0 for the same conditions (`004bb9d0` -> `004bb8b0` at 4bb9d9,
  `004bb500` -> `004bb690` at 4bb506, `0045d9c0` -> `0045db30` at 45d9d8, `004bbf30` -> `004bbbc0`), so
  its own `00483e50` notices (0x66, 0x71) and `audio_PlaySfx(0x41b)` are dead. (Corrected in the lane
  review; the first draft said the refusal posts its message.)
- ButtonBar2 `0048a110`, WM_LBUTTONDOWN: `004869b0(1)` at the head, hit test; 0x359: feedback, then
  `FUN_004d2d10(1, 0)` (menu toggle). 0x35a: `g_EditorMode == 0 && 004869b0(1)`, feedback, then the tent
  (`state_ChangePhase(0x3d2)`).
- TurnDisplay `004c3ca0`, WM_LBUTTONDOWN in phases 0x3a0/0x3a1: 0x367 (End Turn) gated on editor/`4ffa08`/
  net, feedback, then the turn advance. 0x37f (Zoom): feedback, then the zoom. 0x380 (Undo): only when
  `g_UndoSnapshotPending` (`[0x4f2788]`, 4c3f72): feedback, then posts 0x9cc3; otherwise
  `audio_PlaySfx(0x41b, 1)` (4c3fdd, silent) and no flash.
- Not routed through 00485090: the menu's End Turn (0x9c96, 004d03b0:387) and Undo (0x9cc3) items.

## #254 the computer's Charge icon

- 477426..47743e (00476e60, the AI's attack order): `if (004373d0(...)) [0x4f4924] = 1`, then
  `call 416c10` (input_HandleAttackClick). The AI sets the human's shared Charge flag.
- `ui_DrawUnitModeIcon` 0049af00: mode = `input_GetSelectedUnitMode()` (live, at paint time); mode 2 draws
  the charge cell lit when `[0x4f4924] != 0`. A mode other than 2 ignores the flag.
- 0048aba0:43: `DAT_004f4924 = g_HthcfMode` (1 for a charge) at the melee's entry; :58 `00490290` ->
  `input_SelectUnit(-1, attacker, 0)` repaints the panel with the flag set; the attacker's MP is zeroed only by
  the order's tail after the combat (orders.md "input_ApplyAttackCommand's MP-zeroing tail").
- The tail, 0048aba0:407 / :760: `input_SelectUnitAndSync(-1, DAT_005e1730)` (004175e0) ->
  `input_ResetSelectionUiState` (0042af20) zeroes the flag. With the attacker gone (`DAT_005e1730 == -1`)
  004175e0 returns before the reset, and the flag waits for the next selection.
- A refused charge: 00491260's rungs with codes 1, 3, 6, -1 keep the flag (Stage 47 #153), so it shows
  until the AI's next order selects (4773b1, `input_SelectUnitAndSync`).

### The port (as built)

- #255: `BattleScreen::pressHudButton` / `pressButtonBar1` run each handler's gate first, then
  `startButtonPress`: Butpress (not Formation), `BattleHud::setPressedButton`, `ButtonPressFlash::start`.
  `update` advances the flash and does nothing else meanwhile; `handleEvent` holds input. At 60 ms the
  pressed cut goes; at 120 ms the action runs, then the held input. The F and R keys take the same path.
  The cut table in `battle_hud.cpp` places each pressed cut at its normal cut's strip offset; the corpus
  test `corpus #255` checks both cuts per button and side.
- Before Stage 50 the port played Butpress on every strip click before asking the order: a refused Dig In
  (terrain, or nothing selected), an empty Undo, and Rest with nothing selected all sounded. The original's
  gates come first, so those clicks are silent and unflashed; the port's are now too (the [hud-255]
  refusal cases; mutants `digin-terrain-refusal-flashes` and `empty-undo-flashes`).
- #254: `issueAttackOrderWithChoice` lights the computer's Charge at the decision
  (`BattleHud::showComputerCharge`, with the charger and its mode then); `finalizeAttack` lights it again
  after its reset for an accepted computer Charge, since the port presents the melee after resolving it.
  Any selection (`noteSelection` -> `endComputerCharge`), a disarming refusal and the half change end it.
  The other side's selection ending it is the port's choice: the original clears the flag only on the
  playing side's selection (00417010:141 -> 004175e0); the other side's (00417010:115-124, 0044a790)
  never reaches 0042af20, and the computer's half takes no selection click (ai_IsCurrentOrderUnitSelectable).
  Residual: the original clears it at the wrapper's tail, after the clips and notices; the port at the
  next selection, which for the computer is its next order (after the presentation) or the half change.
- Evidence: `mutate_s50_hud.py` (22 mutants after the review round, all killed, `mutate_s50_hud.log`);
  `headless_sweep_s50_hud.log` identical to `stage48-evidence/headless_sweep_s48.log` below its header;
  soak BULLRUN side 0 passive and side 1 active: 0 defects.
