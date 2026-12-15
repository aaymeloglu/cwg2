# Menu bar + Command Tent (Stage 6 Task 4)

The battle-screen menu bar's full PE `MENU` resource tree, the
`state_ProcessMenuCommand` handler map, and the Command Tent screen. Cross-linked
from [`state.md`](state.md) (owns the end/victory/report lanes) and
`battlefield.md` (Stage 5's own menu-bar mechanism/geometry note). Addresses
and paraphrase only; verbatim strings.txt citations in double quotes.

**Method**: `Cwg2.exe`'s PE resource directory was walked directly with
`re/scripts/dump_resources.py` (a pre-existing scratch tool from an earlier
stage; not part of CI, output gitignored under `re/export-resources/`) — this
is exact, no OCR/live-capture guessing needed for menu labels/accelerators.
`gh​idra_run.sh` + targeted scratch scripts (raw instruction operand scans,
`LoadStringA` call-site tracing) resolved the handler map and the
string-resource mechanism; see `state.md`'s "String-cache correction" note for
why address-based string xrefs are unreliable for this binary's UI text.

## The menu tree — code-exact, 4 resources found

`Cwg2.exe` ships exactly 4 `RT_MENU` resources. Two are the in-battle menu bar
(normal play vs. scenario-editor mode); two (ids 106/107) are an
older/alternate menu layout (more items, un-accelerated Game-Controls labels,
different Options submenu) not reached from the live battle phases traced
this pass — left uninvestigated, flagged for whoever needs them.

**Resource ids 102 (`0x66`) and 103 (`0x67`) are the live battle menu bar**,
confirmed by `state_ProcessMenuCommand`'s (`004d03b0`) editor-toggle handler
(case `0x9cb9`, below): `LoadMenuA(hInst, 0x67)` on entering editor mode,
`LoadMenuA(hInst, 0x66)` on leaving — i.e. **102 = normal play, 103 = editor
mode**, code-exact, resolving state.md's own "0x9cb9 swaps menu 0x66↔0x67"
citation to specific resource ids.

### Menu 102 (0x66) — normal play, verbatim

Matches gameplay.md §10's live-captured top-level bar exactly ("File", "Game
Controls", "Display", "Officer's Reports", "Reports", "Help") and §11's File
tree capture exactly ("New | Save Game, Save As, Load Saved Game | Options |
Exit"). No item is greyed in this resource (grey state is applied at runtime
by individual `EnableMenuItem`/`CheckMenuItem` calls, not baked into the
template).

```
File
  New                             Ctrl-N   cmd 0x9c47 (40007)
  ---
  Save Game                       Ctrl-S   cmd 0x9c45 (40005)
  Save As                         Ctrl-A   cmd 0x9ccf (40143)
  Load Saved Game                 Ctrl-L   cmd 0x9c46 (40006)
  ---
  Options                         Ctrl-O   cmd 0x9cd5 (40149)
  ---
  Exit                            Ctrl-X   cmd 0x9c41 (40001)
Game Controls
  End Turn                        Ctrl-T   cmd 0x9c96 (40086)
  ---
  Undo Move or Formation Change   U        cmd 0x9cc3 (40131)
  Dig In                          D        cmd 0x9c97 (40087)
  Rest and Resupply Current Unit  R        cmd 0x9c98 (40088)
  Change Formation                F        cmd 0x9c99 (40089)
  ---
  Select Next Unit                +        cmd 0x9c77 (40055)
  Select Previous Unit            -        cmd 0x9c78 (40056)
  Center on Current Unit          C        cmd 0x9c8c (40076)
  Skip Unit                       S        cmd 0x9c9e (40094)
  ---
  Re-Assign Division Commanders   A        cmd 0x9c9f (40095)
  ---
  Talk (Multiplayer Chat Mode)    T        cmd 0x9ca3 (40099)
Display
  Grid                            G        cmd 0x9c48 (40008)
  Overview Map                    O        cmd 0x9c55 (40021)   [CHECKED]
  Zoom In/Out                     Z        cmd 0x9cc4 (40132)
  Times Defended Markers          I        cmd 0x9cd7 (40151)   [CHECKED]
  Movement/LOF Range Grayout      Ctrl-M   cmd 0x9c76 (40054)   [CHECKED]
  ---
  Show Victory Point Locations    Ctrl-F2  cmd 0x9cda (40154)
  Show Ready Units                Ctrl-F3  cmd 0x9cee (40174)
  Show Fleeing Units              Ctrl-F4  cmd 0x9cef (40175)
  Show Low Supplied Units         Ctrl-F5  cmd 0x9cf0 (40176)
  Show Corps/Division Commanders  Ctrl-F6  cmd 0x9cf1 (40177)
  Show Reinforcement Areas        Ctrl-F7  cmd 0x9cf2 (40178)
Officer's Reports
  Command Tent                    Ctrl-C   cmd 0x9c74 (40052)
  Casualty Report                 Ctrl-P   cmd 0x9c95 (40085)
  Reinforcements Report           Ctrl-R   cmd 0x9ca0 (40096)
  Objectives Report               Ctrl-B   cmd 0x9ca1 (40097)
  Weapon Purchase Screen          Ctrl-W   cmd 0x9cd8 (40152)
  Hospital Report                 Ctrl-H   cmd 0x9cd9 (40153)
Reports
  Unit Firepower                  F2       cmd 0x9cdc (40156)
  Natural Cover                   F3       cmd 0x9cdd (40157)
  Movement Max                    F4       cmd 0x9cde (40158)
  ---
  Unit Morale Level               F5       cmd 0x9cdf (40159)
  Prepared Cover                  F6       cmd 0x9ce0 (40160)
  Movement Remaining              F7       cmd 0x9ceb (40171)
  ---
  Terrain Morale Boost            F8       cmd 0x9cea (40170)
  Terrain Height                  F9       cmd 0x9ce3 (40163)
  Toggle Hexnumbers               F10      cmd 0x9ce4 (40164)
  ---
  Victory Points                  F11      cmd 0x9ce5 (40165)
  ---
  Labels                          F12      cmd 0x9ce6 (40166)   [CHECKED]
Help
  Contents                        F1       cmd 0x9c8d (40077)
  Search...                       Shift-F1 cmd 0x9c94 (40084)
  ---
  About                                    cmd 0x9c75 (40053)
```

### Menu 103 (0x67) — scenario editor, differences from 102

Same skeleton; File→Save/Save As/Load/Options are `GRAYED` (the editor
autosaves via its own path, not the play-mode save flow), Game-Controls items
lose their accelerators and several are `GRAYED` (Undo, Rest, Get Next/Prev
Unit, Skip Unit, Reassign division commanders — all play-mode-only actions),
the Officer's Reports popup is itself `GRAYED` (whole submenu inert in editor
mode), and an extra **`Editor`** popup is inserted before Help: "Scenario
Dialog" (Alt-S), "Unit Organization Dialog" (Alt-U), "Clear All Terrain Mods"
(Alt-T).

### Menus 106/107 — not the live battle bar, unresolved

Both contain a superset/variant layout (an `Options` submenu with
Beginner/Intermediate/Advanced difficulty, video/sound/music toggles, "End of
Turn Resupply" and "Set Time Limit" sub-popups, and a differently-organized
Reports menu) not matching gameplay.md's live capture or code-confirmed by
any `LoadMenuA` call traced this pass. Left uninvestigated — flagged as an
open item if a future task needs them (possibly an older build's menu, or a
network/lobby-context menu bar not reached from the battle phases this pass
traced).

## HUD menu toggle (#249)

ButtonBar2 (`0048a110`) calls `input_CanHumanAct(1)` (`004869b0`) on
`WM_LBUTTONDOWN` before testing either zone. Only an accepted click on
`0x359` plays button feedback (`00485090`) and calls `004d2d10(1,0)`.
Refusal leaves the strip as it was, with no sound or flash. The port uses
the same `panelClicksRefused()` check as the Tent button, including deviation
30 (#252) for the computer's half when the human plays the Union.

## Handler map — `state_ProcessMenuCommand` (`004d03b0`), read directly

The full `switch(command)` body was read end to end (not inferred from the
plate comment). Every command id below is a hard `case` in that switch; grey
conditions are the function's own runtime gates (in addition to whatever the
menu TEMPLATE bakes in, e.g. menu 103's `GRAYED` flags above).

| cmd | item | target | grey condition (code-read) |
|---|---|---|---|
| 0x9c41 | Exit | confirm modal (`FUN_00483e50`) → on Yes, `PostMessageA(WM_CLOSE)` | `FUN_004869b0()` (a "can we leave the current screen" gate reused across most save/load/exit items) |
| 0x9c45/0x9ccf | Save Game / Save As | `save_CanSaveNow`-gated write via a temp-file swap, `save_WriteGameIniSet` | `004869b0(1)`, then `0049e0b0` refuses either computer side (#243) |
| 0x9c46 | Load Saved Game | `FUN_0049e190` gate → `save_ReadGameIniSet` reload | `FUN_004869b0()` |
| 0x9c47 | New | multiplayer (`g_NetPlayerCount>1`): submits an `'N'`-tag-adjacent command via the normal order queue instead. Solo: confirm modal → on Yes, resets `g_CurrentPlayer=0`, net cleanup, `g_GameType=6`, `state_ChangePhase()` — **no report screen reached from this path** (confirms gameplay.md §11's "no ending screen, no after-action report on abort") | editor mode OR `FUN_00486980()`, AND `FUN_0049e160()` |
| 0x9c48 | Grid | toggles the grid overlay | `FUN_004869b0()` |
| 0x9c55 | Overview Map | `ShowWindow`/`CheckMenuItem` toggle on the minimap child window | `FUN_004869b0()` |
| 0x9c5d/e/f | Beginner/Intermediate/Advanced | sets `DAT_005f3df8` = 0/1/2 (the same discriminant `combat_LeaderDeathCheck`'s `baseFactor` reads per combat.md — difficulty level feeds leader-death chance directly) | `FUN_004869b0()` |
| 0x9c63/4/5 | Video Clips / Sound Effects / Music | toggles, distinct handler each | `FUN_004869b0()` |
| 0x9c74 | **Command Tent** | `state_ChangePhase(0x3d2)` (`4d0ac6`) | `g_CampaignSideFlag == g_CurrentPlayer` AND `FUN_004869b0(1)` (`4d0a7e..4d0a9b`, push 1 at `4d0a8f`). The flag is the side picked at setup, except in hotseat, where `004bf710:72-74` sets it to `g_CurrentPlayer` every half: so the human's half vs the AI, side 0's half with both sides AI (`g_LocalPlayerSide` stays 0), every half in hotseat. The HUD tent button is a separate route: ButtonBar2's `0048a110`, zone `0x35a`, gated by `004869b0(1)` alone at the head of `WM_LBUTTONDOWN` (no flag test), then its button sound and `state_ChangePhase(0x3d2)`. In single-player `g_LocalPlayerSide` stays 0 (its writers are modem, net and binary-save load code), so that gate refuses only side 1's AI half; the port refuses every AI half (deviation 30, #252). Ported in #246. |
| 0x9c75 | About | `DialogBoxParamA` dialog `0x67` | `FUN_004869b0()` |
| 0x9c76 | Movement/LOF Range Grayout | toggles `DAT_005f3e08` | `FUN_004869b0()` |
| 0x9c77/8 | Select Next/Previous Unit | scans the move-order queue (`FUN_004b7120`/`004b70b0`) | `DAT_004ffa08==0` (NOT in the leader-reassignment UI mode, orders.md §7) AND `FUN_004869b0()` |
| 0x9c8c | Center on Current Unit | camera recenter (`FUN_004b7660`) | `DAT_005e1730 >= 0` (a unit is selected) |
| 0x9c95 | **Casualty Report** | `state_ChangePhase()` | `FUN_00486980()` |
| 0x9c96 | **End Turn** | `g_ScenarioLoaded==0` → `state_AdvanceTurnLocal()` directly (editor fallback); else builds+submits the `'T'` end-turn command through the normal order queue — CONFIRMS orders.md §5's pin exactly, code-exact | `FUN_00486980()` |
| 0x9c97/8/9 | Dig In / Rest and Resupply / Change Formation | posts an internal command id (`0x355`/`0x356`/`0x357`) to the button-strip window (`DAT_005f28f4`) — routes through the SAME click handler as the on-screen button-strip buttons, not a separate code path | `-1 < DAT_005e1730` (unit selected) AND `FUN_004869b0()` |
| 0x9c9e | Skip Unit | `g_ScenarioLoaded!=0` → `FUN_0044a5d0`; else the interactive selection-scan path | `DAT_004ffa08==0` |
| 0x9c9f | Re-Assign Division Commanders | **THE ALTERNATE ENTRY POINT into the big-star leader-reassignment UI mode** — sets `DAT_004ffa08=1`, the exact flag orders.md §7 pinned as `sprite_DrawUnit`'s (`004d9180`) big-star trigger, after instruction 658 (see commanders.md) | `DAT_005e1730 != -1`, `ai_IsAutoPlayEnabled()==0`, selected unit has a commander AND full movement points |
| 0x9ca0 | Reinforcements Report | `state_ChangePhase()` | `FUN_004869b0()` |
| 0x9ca1 | Objectives Report | `state_ChangePhase()` (also `FUN_004d6810()` — the scenario/battle-list builder, reused here for an unclear purpose) | `FUN_00486980()` |
| 0x9ca3 | Talk (Multiplayer Chat Mode) | `FUN_00461b90`/`FUN_00461b40` (net lane, out of scope) | none (ungated) |
| 0x9ca6/7 | End of Turn Resupply Confederate/Union (menu 106/107 only) | toggles a per-side auto-resupply flag (`DAT_005f3df0`/`f1`) | `g_CurrentPlayer==0/1` AND (not network OR `g_LocalPlayerSide` matches) — i.e. only the acting/local side may toggle its own setting |
| 0x9cae | Set Speed Controls | `DialogBoxParamA` dialog `0x83` | local player's own turn, or not networked with autoplay off |
| 0x9cb9 | (Editor toggle, not on the live menu — reached via a hardcoded id, not a visible menu item on 102/103's own trees) | swaps `LoadMenuA(0x67)`↔`LoadMenuA(0x66)`; full editor asset/state reload | `g_ScenarioLoaded != 0` |
| 0x9cc3 | Undo | restores `g_UndoUnitSnapshot` over the roster record, reselects, clears the move-order-queue "done" flag, recenters camera, clears `g_UndoSnapshotPending` — CONFIRMS orders.md §4's mechanism, code-exact | `g_UndoSnapshotPending != 0` (else plays a rejection sound, matching the greyed-button-is-inert behavior) |
| 0x9cc4 | Zoom In/Out | posts internal id `0x37f` to the button-strip window (same routing as dig-in/rest/formation), toggles `g_ZoomHalfFlag` | `g_ScenarioLoaded != 0` |
| 0x9cc5 | Terrain Morale Boost (editor) | `FUN_004b4f10` (terrain-mod apply) | `g_ScenarioLoaded != 0` |
| 0x9cd8 | Weapon Purchase Screen | `state_ChangePhase()`, sets `DAT_004fe538=1` (a return-path flag `ui_HospitalReportWndProc`'s own OK-button branch also reads) | `g_EditorMode==0` AND `FUN_00486980(1)` (`4d22f3`): single player, `g_CampaignSideFlag == g_CurrentPlayer` (`486980..486994`), then `004869b0(1)`: the same gate as 0x9c74. The Armory keys its side and money on `g_CampaignSideFlag` (`4cc30c`, `4cdf71`, `4cf5bf`), the current player in hotseat. Ported in Stage 48 (#253). |
| 0x9cd9 | Hospital Report | `state_ChangePhase(0x3d8)`, same `DAT_004fe538=1` flag; done returns to the battle | `g_IsCampaignGame != 0` (`4d234b`) AND `FUN_00486980(1)` (`4d2358`) — **campaign-only; `0041f880` greys it in a standalone battle** |
| 0x9cda,ee,ef,f0,f1,f2 | Display "Show ..." toggles (VP locations, ready/fleeing/low-supply units, corps commanders, reinforcement areas) | one shared handler, `FUN_00455ff0` | none additional |
| 0x9cdc..ceb (Reports menu bulk) | Unit Firepower / Natural Cover / Movement Max / Morale / Prepared Cover / Movement Remaining / Terrain Morale Boost / Terrain Height / Toggle Hexnumbers / Victory Points / Labels | one shared handler, `FUN_00456280` | none additional |

Items NOT reached in this switch at all (End of Turn Resupply Confederate/Union
aside, which ARE handled): none observed — every command id present in menu
102/103's own templates has a matching `case`.

## Command Tent

The painted scene is original phase `0x3d2`, loaded by
`ui_CommandTentIdleHandler` (`004caeb0`): `CCOMMAND.LBM` for Confederate,
`UCOMMAND.LBM` for Union. `ui_CommandTentWndProc` (`004cabf0`) selects the
separate `cmdmap.lbm` handler for phase `0x3d5`. This corrects the earlier
phase conflation; `cmdmap.lbm` is absent from the shipped corpus.

`ui_RegisterUiWindows` (`00440270:333–357`) creates the 640×480 painted scene
and its message window `(197,439,252,19)`. The loader saves that same panel
rectangle (`004caeb0:121–122`). `input_DrawMsgBarText` (`0042acc0:10–15,42`)
selects the tent panel and draws `DAT_005f28d4` at message-window offset
`(20,6)` with color sentinel `-1`. `00484e80:12–17` adds the window origin
and selects preserve ink: caption origin **(217,445)**, left aligned.

The raw WIN95 executable's dispatch entry `0x4f24c8` points to `0x448e80`.
Hover-enter at `0x448f83–0x448f94` reads the caption cache and calls
`input_DrawMsgBarText`; hover-exit calls `input_ResetMsgBarText` at
`0x448fd1`. The latter restores the saved panel (`0042ad60:15–19`).
The hit test `00448e40` samples a color map on each side (see #269 below).
The phase-0x3d5 done registration is not evidence for those painted regions.

Both assets have the same wooden panel, with index-zero padding at y=460–479.
The eight-row menu font's existing lowercase captions use indices 124 and
126, RGB `(215,163,67)` and `(239,207,87)` in both palettes. Override index
224 varies by side and is unsuitable here. The port now uses preserve ink
at the recovered origin and repaints the backdrop to clear hover text.
The four existing caption strings remain the gameplay.md §4 capture-based
port strings; this repair does not claim a new original-string audit.
The Armory opens in view-only mode during battle.

**Navigation targets** (from gameplay.md §4, code-confirmed only for the
Objectives Report leg): "objectives report" reuses the pre-battle
`BriefingScreen` (battlefield.md's Task 10.5 pin) mid-battle — matches
`state_ProcessMenuCommand`'s own Objectives Report menu item (`0x9ca1`)
sharing the identical `DAT_004f1ef8 = DAT_004feca8; FUN_004d2d10();
state_ChangePhase();` shape with the Tent's own Command-Tent/Casualty-Report/
Reinforcements-Report menu items — all five report-opening menu commands
funnel through the same three-statement pattern, differing only in
whatever phase `DAT_004feca8`/the surrounding call site sets up (not
individually resolved to a literal phase id per item this pass — bounded,
same class of gap as the Tent's own `WM_LBUTTONDOWN` (`0x201`) target).

## Resupply and the battle menu (#264)

On creation both ladder windows disable the main window at [005f4ec4]
with EnableWindow(hwndMain, FALSE) (004bc930 at 004bc9f5..004bc9fc,
004bde40 at 004bdf00..004bdf08). The OK handlers (zone 0x367) restore it
before destroying the ladder. Route both ladders through the modal switch
ahead of the menu, including the File and Game Controls columns. Input
queued during the OK flash still runs after the action (00485090).

### Command Tent mouse capture (#269)

004caeb0 registers five kind 4 widgets with 004d8b10. At 004fe470 the
mask values 1 through 5 map to commands 0x67, 0x66, 0x65, 0x68 and 0x69
(objectives, return, reinforcements, casualties and Armory). 00448e40
compares the byte at y × 640 + x with the widget's mask index. C5COLOR
and U5COLOR place the same actions at different coordinates.

00447eb0 captures on left press. 00448efa saves the pressed state and
00448f11..00448f46 posts only if the release still hits that mask.
Hover changes go to uncaptured widgets (00448f58 and 00448fb6).
The port keeps the Done shortcut and falls back to measured rectangles
if the mask is missing.

## Saving during a computer half (#243)

Both File commands call `input_CanHumanAct(1)` (Save Game at `4d048e..4d0490`,
Save As at `4d1fb3..4d1fb5`). Even when that side check passes, each calls
`save_CanSaveNow` (`4d04c3`, `4d1fe8`). In a local game `49e0ed..49e10c`
returns zero for autoplay, including computer vs computer. The refusal
uses `004b55a0`, whose audience 0 message is suppressed by `00483e50`
on computer halves. Neither command opens a dialog or writes a save.
This covers the opening half too (`42c50c` sets autoplay before the
opening `0042af70`).

Gate the File commands together, ahead of the named quick save and
unnamed Save As paths. Keep the campaign result prompt separate.
`004c0800` clears autoplay before asking question 651 and sending
`0x9ccf` on Yes, even when the computer ended the battle.
