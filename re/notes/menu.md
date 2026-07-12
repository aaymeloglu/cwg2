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

## Handler map — `state_ProcessMenuCommand` (`004d03b0`), read directly

The full `switch(command)` body was read end to end (not inferred from the
plate comment). Every command id below is a hard `case` in that switch; grey
conditions are the function's own runtime gates (in addition to whatever the
menu TEMPLATE bakes in, e.g. menu 103's `GRAYED` flags above).

| cmd | item | target | grey condition (code-read) |
|---|---|---|---|
| 0x9c41 | Exit | confirm modal (`FUN_00483e50`) → on Yes, `PostMessageA(WM_CLOSE)` | `FUN_004869b0()` (a "can we leave the current screen" gate reused across most save/load/exit items) |
| 0x9c45/0x9ccf | Save Game / Save As | `save_CanSaveNow`-gated write via a temp-file swap, `save_WriteGameIniSet` | `FUN_004869b0()` |
| 0x9c46 | Load Saved Game | `FUN_0049e190` gate → `save_ReadGameIniSet` reload | `FUN_004869b0()` |
| 0x9c47 | New | multiplayer (`g_NetPlayerCount>1`): submits an `'N'`-tag-adjacent command via the normal order queue instead. Solo: confirm modal → on Yes, resets `g_CurrentPlayer=0`, net cleanup, `g_GameType=6`, `state_ChangePhase()` — **no report screen reached from this path** (confirms gameplay.md §11's "no ending screen, no after-action report on abort") | editor mode OR `FUN_00486980()`, AND `FUN_0049e160()` |
| 0x9c48 | Grid | toggles the grid overlay | `FUN_004869b0()` |
| 0x9c55 | Overview Map | `ShowWindow`/`CheckMenuItem` toggle on the minimap child window | `FUN_004869b0()` |
| 0x9c5d/e/f | Beginner/Intermediate/Advanced | sets `DAT_005f3df8` = 0/1/2 (the same discriminant `combat_LeaderDeathCheck`'s `baseFactor` reads per combat.md — difficulty level feeds leader-death chance directly) | `FUN_004869b0()` |
| 0x9c63/4/5 | Video Clips / Sound Effects / Music | toggles, distinct handler each | `FUN_004869b0()` |
| 0x9c74 | **Command Tent** | `state_ChangePhase()` (target phase not resolved from this decompile — see Command Tent section) | `g_CampaignSideFlag == g_CurrentPlayer` AND `FUN_004869b0()` — i.e. gated to whichever side is the "owning" side for this battle, not simply the acting player |
| 0x9c75 | About | `DialogBoxParamA` dialog `0x67` | `FUN_004869b0()` |
| 0x9c76 | Movement/LOF Range Grayout | toggles `DAT_005f3e08` | `FUN_004869b0()` |
| 0x9c77/8 | Select Next/Previous Unit | scans the move-order queue (`FUN_004b7120`/`004b70b0`) | `DAT_004ffa08==0` (NOT in the leader-reassignment UI mode, orders.md §7) AND `FUN_004869b0()` |
| 0x9c8c | Center on Current Unit | camera recenter (`FUN_004b7660`) | `DAT_005e1730 >= 0` (a unit is selected) |
| 0x9c95 | **Casualty Report** | `state_ChangePhase()` | `FUN_00486980()` |
| 0x9c96 | **End Turn** | `g_ScenarioLoaded==0` → `state_AdvanceTurnLocal()` directly (editor fallback); else builds+submits the `'T'` end-turn command through the normal order queue — CONFIRMS orders.md §5's pin exactly, code-exact | `FUN_00486980()` |
| 0x9c97/8/9 | Dig In / Rest and Resupply / Change Formation | posts an internal command id (`0x355`/`0x356`/`0x357`) to the button-strip window (`DAT_005f28f4`) — routes through the SAME click handler as the on-screen button-strip buttons, not a separate code path | `-1 < DAT_005e1730` (unit selected) AND `FUN_004869b0()` |
| 0x9c9e | Skip Unit | `g_ScenarioLoaded!=0` → `FUN_0044a5d0`; else the interactive selection-scan path | `DAT_004ffa08==0` |
| 0x9c9f | Re-Assign Division Commanders | **THE ALTERNATE ENTRY POINT into the big-star leader-reassignment UI mode** — sets `DAT_004ffa08=1`, the exact flag orders.md §7 pinned as `sprite_DrawUnit`'s (`004d9180`) big-star trigger, gated behind a confirm modal | `DAT_005e1730 != -1`, `ai_IsAutoPlayEnabled()==0`, selected unit has a commander AND full movement points |
| 0x9ca0 | Reinforcements Report | `state_ChangePhase()` | `FUN_004869b0()` |
| 0x9ca1 | Objectives Report | `state_ChangePhase()` (also `FUN_004d6810()` — the scenario/battle-list builder, reused here for an unclear purpose) | `FUN_00486980()` |
| 0x9ca3 | Talk (Multiplayer Chat Mode) | `FUN_00461b90`/`FUN_00461b40` (net lane, out of scope) | none (ungated) |
| 0x9ca6/7 | End of Turn Resupply Confederate/Union (menu 106/107 only) | toggles a per-side auto-resupply flag (`DAT_005f3df0`/`f1`) | `g_CurrentPlayer==0/1` AND (not network OR `g_LocalPlayerSide` matches) — i.e. only the acting/local side may toggle its own setting |
| 0x9cae | Set Speed Controls | `DialogBoxParamA` dialog `0x83` | local player's own turn, or not networked with autoplay off |
| 0x9cb9 | (Editor toggle, not on the live menu — reached via a hardcoded id, not a visible menu item on 102/103's own trees) | swaps `LoadMenuA(0x67)`↔`LoadMenuA(0x66)`; full editor asset/state reload | `g_ScenarioLoaded != 0` |
| 0x9cc3 | Undo | restores `g_UndoUnitSnapshot` over the roster record, reselects, clears the move-order-queue "done" flag, recenters camera, clears `g_UndoSnapshotPending` — CONFIRMS orders.md §4's mechanism, code-exact | `g_UndoSnapshotPending != 0` (else plays a rejection sound, matching the greyed-button-is-inert behavior) |
| 0x9cc4 | Zoom In/Out | posts internal id `0x37f` to the button-strip window (same routing as dig-in/rest/formation), toggles `g_ZoomHalfFlag` | `g_ScenarioLoaded != 0` |
| 0x9cc5 | Terrain Morale Boost (editor) | `FUN_004b4f10` (terrain-mod apply) | `g_ScenarioLoaded != 0` |
| 0x9cd8 | Weapon Purchase Screen | `state_ChangePhase()`, sets `DAT_004fe538=1` (a return-path flag `state_BuildCasualtyReport`'s own OK-button branch also reads) | `g_EditorMode==0` AND `FUN_00486980()` |
| 0x9cd9 | Hospital Report | `state_ChangePhase()`, same `DAT_004fe538=1` flag | `g_IsCampaignGame != 0` — **campaign-only; always greyed in a standalone battle** |
| 0x9cda,ee,ef,f0,f1,f2 | Display "Show ..." toggles (VP locations, ready/fleeing/low-supply units, corps commanders, reinforcement areas) | one shared handler, `FUN_00455ff0` | none additional |
| 0x9cdc..ceb (Reports menu bulk) | Unit Firepower / Natural Cover / Movement Max / Morale / Prepared Cover / Movement Remaining / Terrain Morale Boost / Terrain Height / Toggle Hexnumbers / Victory Points / Labels | one shared handler, `FUN_00456280` | none additional |

Items NOT reached in this switch at all (End of Turn Resupply Confederate/Union
aside, which ARE handled): none observed — every command id present in menu
102/103's own templates has a matching `case`.

## Command Tent

**Backdrop art: side-keyed `CCOMMAND.LBM` / `UCOMMAND.LBM`** (Confederate /
Union) — the painted full-screen scene gameplay.md's `43-command-tent.png`
captured (capture 43 shows the Confederate flag = `CCOMMAND.LBM`). CORRECTED
Stage 6 Task 13 (state.md's `T15-BACKLOG` reconciliation): the decompile's
`ui_CommandTentActiveHandler` (`004cac30`) references a `"cmdmap.lbm"` string,
but NO such file ships in the corpus — that name is most likely the figurine-
overlay map (`render_BuildCellGrid(8,...)` composite, `ui_DrawCommandTentMap-
Figurines` `004cb2e0`, below), a SEPARATE asset from the painted backdrop. The
side-keyed `[C/U]COMMAND.LBM` scenes are what actually match capture 43 and are
what the port loads (`ui_CommandTentIdleHandler` `004caeb0`'s own side-keyed
decode is the likely real backdrop loader). `command_tent_screen.cpp` uses
these; the exact in-binary loader/string for the painted backdrop stays a
minor open item.

**Window class: `CommandTentClass`**, `lpfnWndProc = ui_CommandTentWndProc`
(`004cabf0`, already named pre-Stage-6) — registered once
(`main_RegisterWindowClasses` `00419de0`) and reused by several `0x3d*`-family
phases (`ui_RegisterUiWindows` `00440270`'s case list includes `0x3d2` AND
`0x3d5` both mapping to `CommandTentClass`). `ui_CommandTentWndProc` itself
just gates on `g_CurrentPhase==0x3d5` and forwards to
`ui_CommandTentActiveHandler` (`004cac30`, the real tent logic) or
`ui_CommandTentIdleHandler` (`004caeb0`, other phases sharing the window,
not traced past that role). **Phase `0x3d5` is the interactive Command Tent
screen** (not `0x3d2` as an early read of `ui_RegisterUiWindows`'s CreateWindow
table alone suggested — `0x3d2`'s own `state_BuildPhaseControls` case only
registers a passive full-screen cursor area, no click regions, and turns out
to be a phase the Tent's own WM_COMMAND handler can navigate TO, not the tent
itself).

**Size**: full-screen, `{0,0,0x280,0x1e0}` = 640×480 (from
`ui_RegisterUiWindows`'s `0x3d2`-case CreateWindow record, the same window
size the tent's own class reuses).

**WM_CREATE**: decodes `cmdmap.lbm`, then calls `render_BuildCellGrid(8, ...)`
(`004b4380`) to lay out an 8-cell grid over the "Map of the Battlefield" area
(strings.txt id 645) that `ui_DrawCommandTentMapFigurines` (`004cb2e0`) reads
every `WM_PAINT` — a small live-unit-position overview drawn INSIDE the tent
scene (side/class-keyed figurine icons per on-board unit), not a hotspot
itself.

**`WM_LBUTTONDOWN` (`0x201`)** — a raw left-click anywhere on the window, not
a `WM_COMMAND` from a registered click area — gated on `DAT_004fe46c`: either
`state_ChangePhase(0x3d2)` or falls back to a generic close helper
(`FUN_004ddd40`). That this is a whole-window mouse message rather than a
per-area `WM_COMMAND` reinforces the missing hotspot-rect-table finding
below: the tent's own click handling doesn't obviously discriminate by
screen position at this level either.

**Four hotspot rects — BOUNDED DEAD END, not located this pass.**
`state_BuildPhaseControls`'s own `0x3d5` case (`0043d060`) registers only ONE
click area (id `0x367`, rect `(0x24e,0x1b7)-(0x271,0x1c9)` — the recurring
bottom-right "next/done" button battlefield.md's Task 10.5 already flagged as
shared across several `0x3d*` screens), not four distinct hotspots. Neither
`ui_CommandTentActiveHandler`'s own WM_CREATE nor its paint composite
(`ui_DrawCommandTentMapFigurines`) contain a visible per-hotspot rect table.
The four hotspots gameplay.md captured live ("return to game" / "objectives
report" / "casualty report" / "weapons report", hover-captioned) are
evidently hit-tested some OTHER way — candidates for whoever picks this up:
(a) a rect table inside `ui_CommandTentActiveHandler`'s own body this pass
did not fully unwind (the function was read for its message-switch shape,
not exhaustively for every literal inside the WM_CREATE/WM_PAINT branches);
(b) the shared `input_HandleMouseMessage`/`g_MouseCursorAreas` path
(orders.md's cursor-shape table) with per-hotspot rects registered from a
DIFFERENT site than `state_BuildPhaseControls`. Until this is resolved, the
port's Command Tent hotspot rects should come from gameplay.md's own
`43-command-tent.png` pixel measurement (Stage 5 Task 10.5's own precedent
for un-code-pinned rects), not from a code source.

**Armory tips-modal gate**: gameplay.md §4 captured `"Welcome to the Armory,
General."` + `"(Show these tips again next time?)"` on first visit. Not
traced to a specific preference global this pass — bounded, low priority
given the Armory itself is DEFERRED (Andy's scope ruling, gameplay.md
"Scope rulings from this session"). The Command Tent's own hotspot for it
only needs to route to a not-implemented notice per that ruling, which needs
no additional RE.

**Hover captions** ("return to game" / "objectives report" / "casualty
report" / "weapons report"): gameplay.md §4's own live capture is the
evidence; not independently re-derived from strings.txt this pass (no
distinct hover-caption string set was searched for — the message-bar hover
mechanism orders.md documents elsewhere for the battle screen proper is a
plausible carrier, not confirmed here).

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
