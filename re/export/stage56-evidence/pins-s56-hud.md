# Stage 56 lane hud pins: strip art (#274, #306), button feedback callers (#280), Zoom (#275)

## #274 ButtonBar1's 0x503 repaint (004bad20)

- 4bb2fc..4bb32a: `FUN_004550c0(hwnd, cut, &DAT_005815d0, 0, 0)` with `cut` = `DAT_004f2da8` in phase 0x3a0,
  else `DAT_004f2dc0`. 004554b0 cuts both from SCRNPART.LBM: `4f2da8` (3, 0x32) 0x6f x 0x17, `4f2dc0`
  (0x1c3, 0x32) 0x72 x 0x17, unkeyed. That is plain wood (SCRNPART rows 0..74 hold no icons). Drawn on every
  0x503, before the phase test.
- 4bb332..4bb348: phases 0x3a0/0x3a1 only. 4bb350..4bb374: `g_NumUnits != 0 && 0 <= DAT_005e1730 <
  g_NumUnits`, else nothing more. So with no unit selected the three buttons are bare wood. Oracle 12
  (turn-open modal, nothing selected) shows exactly that: the strip left of the tent is blank.
- `DAT_005e1730` is the playing side's selection only: `input_SelectUnit` 0044a790 writes it when the unit's
  side is `g_CurrentPlayer`, else `g_DefendingUnitNum`.
- 4bb3b1..4bb3ce: class (UNITTYPE +0x2c) == 2 picks `004bbbc0(unit)`: nonzero `5812df`, else `5812e5`.
  Otherwise `004bb8b0(unit)`: nonzero `58300f`, else `582112`. Drawn at window (+3, +2) (4bb40a, 4bb417).
- 4bb433..4bb44f: `004bb690(unit)`: nonzero `5815c3`, else `5815cc`, at (+0x28, +2).
- 4bb47c..4bb49a: `0045db30(unit, 0)`: nonzero `5815c8`, else `5812db`, at (+0x4d, +2).
- 4bb4c7..4bb4d5: present the 0x6f x 0x18 rect; 4bb4dd: `InvalidateRect`.
- Cuts (00453f70, MOUSE01.LBM): `58300f` (0x61,0x3d) 0x24, `582112` (0x11,0xcd) 0x22, `5812df` (0x111,0x11b)
  0x22, `5812e5` (0xc9,0x11b) 0x22, `5815c3` (0x85,0x3d) 0x24, `5815cc` (0x35,0xcd) 0x22, `5815c8` (0xa9,0x3d)
  0x24, `5812db` (0x59,0xcd) 0x22; all 0x13 high. None has a colour-0 pixel (scratch scan), so a 34-wide cut
  leaves the window's wood in its last two columns.
- Placement in the port: the normal cuts sit byte-exact at SCRNPART strip offsets 2/39/76 (Stage 50
  `hud_cut_match.py`), and 0x503 draws them at window +3/+0x28/+0x4d, +2, so the window's origin is one column
  left of the strip block and two rows above it. A composite of wood + normal cuts at that origin matches every
  icon pixel of the strip row (`bb1_compose.py`, this dir); the wood itself differs from the strip's.
- Oracle 23 (a leader selected) shows Dig In with the disabled cut and Rest and Formation normal. Oracle 16
  (an enemy selected, the own unit still in the left panel) shows all three icons: picking an enemy leaves
  `DAT_005e1730` alone.

### ButtonBar2's 0x503 (0048a110)

- Its wood `4f2dac` (0x72, 0x32) 0x50 x 0x17 in phase 0x3a0, else `4f2dc4` (0x236, 0x32); then the Tent
  `58373e` (0xcd,0x3d) at (+3, +2) and the Menu `5811f0` (0xf1,0x3d) at (+0x28, +2). No phase or selection
  gate. `0049de60`, `state_ExecuteMoveOrder`, `004b70b0` and `004b7120` send 0x503 to `5f28f4` (ButtonBar1)
  first, then `5f28fc`, then `5f4d7c`.
- `4f2dc4`'s 0x50 columns from 0x236 end at 646, 6 past SCRNPART's 640. The port's blitImageRect clips them
  (those 6 columns keep the strip's pixels). What the cutter `00455ce0` does past the sheet is unread; not
  ported either way.
- This is all of #282's Work: the wood cell from the `5815d0` set (SCRNPART) by phase, the Tent `58373e` and
  the Menu `5811f0`, drawn by the port's ButtonBar2 repaint.
- ButtonBar1's window is 0x6f wide (side 0) and Formation's normal cut (36 wide at +0x4d) runs two columns
  past it, into ButtonBar2's window, whose wood then covers them. After a ButtonBar1-only repaint (Dig In,
  Rest effects) the two columns show until the next broadcast; the port paints both every frame, in the
  broadcast order.
- The Tent's normal cut sits at strip block offset 113 (Stage 50), so ButtonBar2's window starts at block
  column 110, exactly where ButtonBar1's 0x6f ends on side 0.

### The twins against the port's checks

- `004bb8b0`: out of range, `DAT_004ffa08`, routed, dug in, class 2 -> `004bbbc0`, terrain Dig In? (+0x20) 0,
  editor -> 1, MP 0, MP != type MP. Port `checkDigIn` has these but `DAT_004ffa08` and the class-2 hand-off.
- `004bbbc0` (class 2): `DAT_004ffa08`, editor, the works probe (per-case 00410550 / 00410760 / 004100d0 /
  004102b0 / 0040d710), Dig In? 0, MP 0, MP != type MP. It has no routed or dug-in test. The press runs
  `004bbf30`, which also calls it. The works probe is #87's; the port asks `checkDigIn` for every class, for
  the icon as for the press.
- `004bb690`: out of range, editor, `DAT_004ffa08`, routed, Rest (+0x24) 0, MP 0, MP != type MP. Port
  `checkRest` has these but `DAT_004ffa08`.
- `0045db30`: `DAT_004ffa08`, routed (+0xac == 2), out of range, +0x4c 0, then (editor 0) Form (+0x14) < 1,
  MP 0, MP - Form < 0. Port `checkFormationToggle` lacked the routed test (#306); added, ahead of the rest.
- The applier `0045dc00` tests only +0x4c and the Form cost (resolved, >= 1, <= MP); only the twin reads +0xac
  (45db58). 'F' (0044cee0) calls the applier at 44cf29, and the attack click's reform (00416c10,
  416e31..416e7c) has no routed test. So the routed test lives in the pre-check alone: `applyFormationToggle`
  (and `prepareAttackFormation` through it) keeps the applier's gates, and `issueFormationToggle` asks the
  pre-check first. Found by the stage audit: with the test in the shared gate, a routed infantry unit
  (formation 0 after every rout, weapon Range 0) had its attack refused.

### TurnDisplay's paint (004c4bb0)

- Its wood (`4f2dcc` in phase 0x3a1 else `4f2db4`), the flag (004c4c80), then Undo at (+0x24, +2):
  `583008` (0xeb,0xec) when `g_UndoSnapshotPending`, else `5812e2` (200,0xec), both 0x22 x 0x13, opaque;
  Zoom `5815c9` at +0x49; End Turn `5812d8` at +0x8f. The port's strip has Undo's normal cut at block offset 33,
  so the disabled cut goes there too.

### When the original repaints

0x503 goes to the three bar windows from `0049de60` (the unit panel repaint `input_SelectUnit` calls), from
`state_ExecuteMoveOrder`, `004b70b0`, `004b7120`, and ButtonBar1 alone from `ui_ApplyDigInEffects` 004bc690
and `ui_ApplyRestEffects` 004bb760. The port reads the pre-checks at every paint
(`BattleScreen::render` -> `BattleScreenInput::buttonBar1Art`), as it does the mode icon.

### The port (as built)

- `BattleHud::setButtonBar1Art(optional<ButtonBar1Art>)`, pushed before each HUD paint. `drawBottomBar` blits
  ButtonBar1's wood (`kBb1WoodSrc`, by side) at the block origin (-1, -2), then the chosen cuts (nothing when
  nullopt), then ButtonBar2's wood at block column 110 and its Tent and Menu cuts. With MOUSE01 or SCRNPART
  missing it leaves the strip's own art. The Menu is now MOUSE01's cut, which differs from the strip's in
  10 pixels (Stage 50).
- The unit: `BattleScreenInput::buttonBar1Art` keys on `hud_.lastSelected(currentSide)` (`resolvePanelUnit`),
  the port's `DAT_005e1730`: the playing side's panel unit, kept when an enemy is inspected. The press path
  (`pressButtonBar1`, D/R/F, menu 0x9c97..9) still keys on `ownSideSelection()`, so after inspecting an enemy
  the icons show the own unit but a press does nothing; in the original it acts on `DAT_005e1730`. Out of
  this lane (to file).
- Undo: the disabled cut replaces the old stipple (`drawDisabledStipple`, deleted).
- `checkFormationToggle` refuses a routed unit first (#306), which the Formation press, 'F', menu 0x9c99, the
  icon, `issueFormationToggle` and the AI's Dig In chain all ask; the applier and the attack's reform do not.

## #280 audio_PlayButtonFeedback's other callers

| Caller | Phase / window | Buttons | Port |
|---|---|---|---|
| `0042c8b0` ui_GeneralsWndProc | 0x3dd, Reinforcements Report (reinfrpt.lbm) | 0x365, 0x366, 0x379, 0x37a | not ported (menu 0x9ca0 only) |
| `0048fb20` | 0x3df with `g_ScenarioLoaded`, the after-combat report (comb_rpt.lbm, oracle 33) | done 0x367: `5815cb` / `5815c7` | the attack-result NoticeBox table |
| `00429a10` | 0x3df without `g_ScenarioLoaded` | done 0x367 | not reached |
| `0042d6a0` | 0x3d9 (armopart.lbm) | 0x365, 0x366, 0x367 | dead screen (campaign.md) |
| `004bc930` | per-unit resupply ladder | OK 0x367: `5815cb` / `5815c7` | ResupplyModal |
| `004bde40` | bulk resupply ladder | OK 0x367 | ResupplyModal |

- `004bc930` and `0048fb20` act on WM_LBUTTONDOWN (0x201); Enter and Space send 0x201 through SendMessageA
  (4bd4b1 per-unit, 4be7a2 bulk) with the override 0x367 (`DAT_004fd2f0`; the bulk ladder's `DAT_004fd308`,
  set at 4be790; `DAT_004f9f04` for 0048fb20), so all three confirm routes flash. The OK cuts are MOUSE01
  (0x195,0x89) pressed and (0x172,0x89) normal, 0x23 x 0x12.
- `00485090` plays Butpress itself (`audio_PlaySfx(3,1)`, skipped only for 0x357), then the two 60 ms frames;
  `004bc930` confirms after it returns (0x367 case: `DAT_004f6d48 = 0`, re-enables the main window).
- Ruled (a), ladders only: `ResupplyModal` flashes on the OK click, Enter and Space, with the style's pressed
  face, and confirms at 120 ms; input in between is held and handled after the ladder closes. The port's OK
  still fires on mouse-up and draws the style face, not the MOUSE01 cuts (to file). The combat report's
  flash and the Reinforcements Report are to file.

## #275 Zoom

The port has no map zoom: camera, map_bits, unit_sprites and modifier_cells are full zoom only, and none of the
half-zoom art loads. The original's 0x37f (and menu 0x9cc4, Z) always zooms after its flash. Ruled: nothing
ported; the coordinator comments on the issue.

## Evidence

- `mutate_s56_hud.py`: 28 mutants, all killed in the audit fix's full run (`mutate_s56_hud.log`, the last run).
  An earlier run's kill by the wrong file, and a rare crash of the `[stage56]` run, came from the #274 screen
  test's `noteSelection(0, -1)`, which read and refreshed `units[-1]`'s morale (ASan: heap-buffer-overflow in
  refreshUnitMorale). The test now clears the panel unit as a board exit does. A full ASan ctest is clean; it
  also needed `buildMinimapPage` to skip cells a fixture's small HEX sheet lacks (21 render tests read past it).
- `headless_sweep_s56_hud.log` (rerun after #280) identical to `stage54-evidence/headless_sweep_s54.log` below its header.
