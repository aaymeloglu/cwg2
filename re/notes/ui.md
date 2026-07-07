# UI lane — dialogs, screens, and in-engine panels

Maps `Cwg2.exe`'s user-interface layer: the Win32 dialogs, the registered
child-window classes ("in-engine panels"), and the window procedures that draw
them. This is the Stage 4 port shopping list — the screens a re-implementation
must reproduce. Addresses and paraphrase only; no decompiled bodies. Function
rows land in `functions.d/ui.tsv`: 587 functions placed — 26 named on evidence,
541 tag-only `ui` (module placement), and 20 reclassified to `unknown` (the
00473600–004748a0 span, loader/save-adjacent, not ui — see below). Mostly
tag-only, with the anchors below named on evidence.

## Two UI technologies

CWG2's UI is split across two rendering paths — a port must handle both:

1. **Win32 dialogs** (standard GDI): resource-template dialogs opened with
   `DialogBoxParamA` (modal) or `CreateDialogParamA` (modeless). Controls are
   real USER32 controls (edit boxes, combos, list boxes, radios) driven with
   `GetDlgItem`/`SendDlgItemMessageA`. Used for the editor tools and setup
   screens (scenario editor, leader editor, organization editor, terrain-mod
   editor, find dialogs, load/save). **Almost all dialog procs are `LAB_`
   labels Ghidra never promoted to functions — they cannot be annotated; see
   the registration table below.**
2. **In-engine panels** (software framebuffer + sprite blitter): registered
   *child window classes* whose window procedures do **not** paint through GDI
   in WM_PAINT. Instead they composite into the 640×480×8bpp software buffer
   `g_FrameBuffer` (005f4170) with `sprite_PutSprite` (004b4530) and push it via
   the render-lane present path. These are the gameplay HUD: the button bars,
   unit info panel, generals panel, command tent, turn display, weapons/unit
   boxes, and the two strategic-overview minimaps. `sprite_PutSprite` has ~40 ui
   callers confirming this. (Their WM_PAINT handlers push the software buffer,
   not GDI primitives.)

## Named window procedures (FUNC)

The three wndprocs handed over from Task 8's class table, plus panel wndprocs
found while mapping the cluster:

| addr | name | class / role |
|---|---|---|
| `00419110` | `ui_OverviewWndProc` | OverviewWindowClass — strategic minimap; loads overview.lbm, forwards arrows to map, click-recenters |
| `004317e0` | `ui_DRLOverviewWndProc` | DRLOverviewWindowClass — live minimap; blits `g_WinGDibA` at 3× into overview HWND `DAT_005e0690` |
| `004613d0` | `ui_ChatWndProc` | ChatWindowClass — multiplayer chat panel; blits `g_WinGDibB`, edits chat input line |
| `0042c8b0` | `ui_GeneralsWndProc` | Pc_gener.c — generals panel; WM_PAINT sprite_PutSprite general portraits into g_FrameBuffer |
| `00459b30` | `ui_ChoiceWndProc` | Pc_choice.c — in-engine option/choice prompt panel |
| `004bad20` | `ui_ButtonBar1WndProc` | PC_BBAR1.C — button-bar panel (registered class wndproc `LAB_004bac90` likely thunks here; unconfirmed) |
| `004cb650` | `ui_WeaponsWndProc` | pc_weap.c — weapons display panel; dispatches weapon sub-handlers |

## Screen / dialog inventory (Stage 4 targets)

### Win32 dialogs — named control-owning functions

Each is identified by its `<Ctrl>Hwnd!=NULL` control-handle asserts (the exact
control set names the screen):

| addr | name | screen | key controls (from asserts) |
|---|---|---|---|
| `0046f340` | `ui_ScenSelectDlg` | Scenario selection | EdtDescription, LstFullName |
| `004706c0` | `ui_ScenEditDlg` | Scenario editor | Edt{MapName,Turns}, Edt{C,U}VP, Edt{C,U}Morale, Edt{C,U}Supply, EdtFileName, Cmb{L,F}{Time,Year,Day,Month} |
| `0046dc10` | `ui_OrgDlg` | Army organization editor | Lst{Corps,Division,Brigade,Regiment}, Rad{Confed,Union} |
| `0041d860` | `ui_LeaderEditDlg` | Leader editor ("Edit/Create Leader") | EdtLeader, Cmb{Rank,Branch}, Rad{Confed,Union}, EdtL{Loyalty,Health,Influence,Org}, ScrlPortrait, ButConfirm |
| `0041de70` | `ui_LoadLeaderPortrait` | (leader editor support) | loads uleader.lbm/cleader.lbm portraits |
| `00418280` | `ui_FindLeaderDlg` | Find leader | RadID, RadName, EdtFForm, CmbFLeader |
| `00418ae0` | `ui_FindUnitDlg` | Find unit | RadID, RadName, EdtFForm, CmbFUnit |
| `00432de0` | `ui_LeaderPoolDlg` | Leader-pool assignment | CmbPLeader, CmbPool |
| `004b5070` | `ui_TerrainModDlg` | Terrain-modifier editor | EdtTMID, EdtTM{PCover,NCover,Attack,Move,Morale}, ScrlPicture |
| `004dab80` | `ui_EditUnitDlg` | Unit editor | EdtID, EdtCommand |
| `004d51d0` | `ui_LoadSaveCreate` | Load/Save game window | LoadSaveClass, hwndLoadSave (CreateWindowExA 640×440) |
| `0047c010` | `ui_MsgBoxCreate` | Custom message box | MyMsgBoxWindowClass, hwndMyMsgBox |
| `004b1760` | `ui_MsgBoxNewCreate` | Custom message box (v2) | MyMsgBoxWindowClassNew, hwndMyMsgBoxNew |
| `00446a40` | `ui_ToolbarInit` | Toolbar | TurnCombo |

### In-engine panels — module → panel map

The gameplay HUD child windows (drawn via `g_FrameBuffer` + `sprite_PutSprite`).
Most are tag-only in the DB; the port must reproduce each as a panel:

| module (seed) | panel | notes |
|---|---|---|
| Pc_gener.c (`0042c8b0`) | Generals panel | named `ui_GeneralsWndProc` |
| PC_BBAR1.C (`004bad20`) | Button bar 1 | named `ui_ButtonBar1WndProc`; PC_BBAR2.C folds in here |
| PC_UNIT1.C (`00478950`) | Unit info panel | PC_UNIT2.C folds in here; seed is a `void(HWND,int,int)` draw fn, tag-only |
| unitbox.c (`0049a820`) | Unit box (weapon portraits) | `ui_LoadWeaponPortraits` loads weap_sml/big.lbm |
| pc_weap.c (`004cb650`) | Weapons panel | named `ui_WeaponsWndProc` (83 fns, biggest ui module) |
| Pc_cmdtn.c (`004cb2e0`) | Command tent | CommandTentClass; tag-only |
| PC_TURND.C (`004c4c80`) | Turn display | TurnDisplayClass; tag-only |
| Pc_choice.c (`00459b30`) | Choice/prompt panel | named `ui_ChoiceWndProc` |
| toolbar.c (`00446a40`) | Toolbar | `ui_ToolbarInit` |
| CSPUI.c (`0043c740`) | In-engine panel factory | `ui_CreateUiWindow` (0043c8d0) builds windows from a descriptor table |
| ui.c (`00448210`) | Shared ui helpers | tag-only |

### UiWindow group manager

`ui_RegisterUiWindows` (`00440270`) is a second class registrar (alongside
`main_RegisterWindowClasses` 00419de0) that manages a `UiWindow[]` table
(`NumOfUiWindows`/`MAX_NUM_UI_WINDOWS`). `UiWindow[group].hWnd` is looked up at
`00460490` (PC_MAINW region, render bucket) and `0049de60` (unitbox). This table
is how the in-engine panels are addressed by group id — a Stage 4 lead for how
the HUD panels are enumerated.

## Dialog-proc registration inventory (LAB_ procs — notes only)

Every `DialogBoxParamA`/`CreateDialogParamA` call site. The dialog procs are all
`LAB_` labels **absent from `re/functions.txt`** — they cannot be annotated as
function rows (ApplyAnnotations hard-fails on non-function addresses). Documented
here to satisfy "every registration named or tagged." `proc-module` is the
Ghidra module the LAB_ address falls in (screen guess); imprecise near module
boundaries. Template = the resource dialog ID (2nd arg).

**Naming reservation:** the `ui_<Screen>Dlg`-suffixed function rows in the DB
name the *control-owning* functions (WM_INITDIALOG populate/read helpers), not
the dialog procedures themselves. A future pass that force-promotes these `LAB_`
procs to functions should name the promoted procs `ui_<Screen>DlgProc` — that
suffix is deliberately reserved here and left unused so the two never collide.

**Screen names now PINNED** by the PE resource dump — the "screen guess" column
below is replaced with the real resource title (see
[resources.md](resources.md), which reconciles every guess). 5 guesses
confirmed, 13 corrected, 1 newly pinned (0x7f, which had only a module tag).

| template | proc (LAB_) | kind | pinned screen (resources.md) | opened from |
|---|---|---|---|---|
| 0x95 | `LAB_0045b3c0` | modal | **Victory Points** (was: choice/prompt) | 004159f0 |
| 0x96 | `LAB_0045b820` | modal | **Map Label** (was: choice/prompt) | 004159f0 |
| 0x76 | `LAB_004b4c70` | modal | **Edit Terrain Modifiers** ✓ (terrmod) | 004159f0 |
| 0x7c | `LAB_0047bbe0` | modal | **Name Change** ✓ (rename prompt) | unitsel 0044e000, PC_UNIT1 00478560 |
| 0xc3 | `LAB_0044d8d0` | modal | **(MP "Waiting for player to join…")** (was: unit-selection) | 0044d990 |
| 0xc4 | `LAB_0044d810` | modal | **Name Game** (was: unit-selection) | 0044d970 |
| 0x67 | `LAB_004cb410` | modal | **About Civil War Generals II** (was: command tent) | PROCMAIN 004d03b0 |
| 0x83 | `LAB_004d01a0` | modal | **Game Speed Control** (was: pc_weap/load_save) | PROCMAIN 004d03b0 |
| 0xa1 | `LAB_0041cca0` | modal | **Create/Edit Leader** (was: leader/unit find — find is 0x9d/0xa4) | PROCMAIN 004d03b0 |
| 0xbe | `LAB_004d3150` | modal | **Options** (was: save/load prompt) | PROCMAIN 004d03b0, Pc_battl 004d6cb0 |
| 0xb8 | `LAB_004b5900` | modal | **Select a Session** (MP host/join; was: terrain-mod editor) | Pc_games 004dcee0 |
| 0x9c | `LAB_004a06c0` | modal | **Map Size** (was: LOADINFO/drlinit) | 00412610 |
| 0x8d | `LAB_0046b2d0` | modeless | **Unit Organization** ✓ (org editor) | PROCMAIN 004d03b0 |
| 0x94 | `LAB_00445cd0` | modeless | **Terrain** (26-button palette; was: ui.c/drlgraph; → DAT_004f2380) | PROCMAIN 004d03b0 |
| 0x9b | `LAB_0046fa50` | modeless | **Scenario Setup** ✓ (scendlg.c) | PROCMAIN 004d03b0 |
| 0x9e | `LAB_004d9a40` | modeless | **Add/Edit Brigade** (unit editor; was: pc_load_save) | mainclik 00417010 |
| 0x82 | `LAB_0040c680` | modeless | **Chat Mode** (MP; was: network game setup) | Modem03 00457da0 |
| 0x7f | `LAB_004b5770` | modeless | **(untitled info panel, 7 statics)** | 004b56a0 |
| 0x7e | `LAB_0041a4c0` | modeless | **title/splash** ✓ ("CIVIL WAR GENERALS II … Copyright 1997"); the startup "hModeless" `DAT_005e1750` | main_WinMain 00434740 |

Note the `DAT_005e1750` "hModeless" handle (skeleton lane) is reused: created by
main_WinMain at startup (template 0x7e, proc `LAB_0041a4c0`) and re-created
several times with different templates/procs — by PROCMAIN (`004d03b0`) as 0x8d
and 0x9b, and by mainclik (`00417010`) as 0x9e. So the one modeless-dialog slot
hosts different context panels across game phases.

## LAB_ window-class wndprocs (from Task 8 class table — notes only)

`main_RegisterWindowClasses` (00419de0) registers ~14 child classes whose
wndprocs are `LAB_` labels not in the inventory (cannot be annotated). The
window class → wndproc → panel mapping (screen guesses by module neighborhood):

| class | wndproc (LAB_) | panel |
|---|---|---|
| frame "Civil War Generals II" | `LAB_004cfb20` | top-level frame (gap after FUN_004cf890) |
| Unit1WindowClass | `LAB_00478500` | unit info panel (PC_UNIT1.C) |
| Unit2WindowClass | `LAB_0044df70` | secondary unit panel |
| MessageBarClass | `LAB_0042c5a0` | message/status bar |
| ButtonBar1Class | `LAB_004bac90` | button bar 1 (→ ui_ButtonBar1WndProc 004bad20?) |
| ButtonBar2Class | `LAB_0048a080` | button bar 2 |
| TurnDisplayClass | `LAB_004c3c10` | turn display (PC_TURND.C) |
| CommandTentClass | `LAB_004cabf0` | command tent (Pc_cmdtn.c) |
| GenericWindowClass / WithCursor | `LAB_0042c660` | generic panels |
| LoadSaveClass | `LAB_004d4580` | load/save window (paired with ui_LoadSaveCreate) |
| MyMsgBoxWindowClass | `LAB_0047c2b0` | message box (paired with ui_MsgBoxCreate) |
| MyMsgBoxWindowClassNew | `LAB_004b1910` | message box v2 (paired with ui_MsgBoxNewCreate) |
| GameIntroClass | `LAB_00431240` | intro-movie window (video-adjacent) |

A Stage 4 port can treat each class as a panel widget; a deeper RE pass would
need to force-promote these `LAB_` addresses to functions in Ghidra first.

## Render-lane DIB handoff — RESOLVED

render.md asked for the roles of the two unconfirmed WinG DIBs. The ui call
sites confirm both:

- **`g_WinGDibA` (005f4d98)** = the **DRL strategic-overview / minimap layer**.
  Created 640×480 by `ui_DRLOverviewCreateDib` (`00431d20`, via
  render_CreateWinGBufferGlobal); `ui_DRLOverviewWndProc` (004317e0) WM_PAINT
  blits it at 3× (`g_MapInfo*3` × `DAT_00518634*3`) into overview HWND
  `DAT_005e0690`. FUN_00431da0 refreshes it on private messages 0x501/0x509.
- **`g_WinGDibB` (005f28dc)** = the **multiplayer chat panel layer**. Created
  640×480 by `ui_ChatCreateDib` (`00461760`, via render_CreateWinGBuffer);
  `ui_ChatWndProc` (004613d0) WM_PAINT blits a 0x1ae×0x57 (430×87) region into
  chat HWND `DAT_005f3dd0`.

Neither is the "map/unit layer" that render.md tentatively guessed — they are
the overview and chat surfaces. Both `globals.d/render.tsv` rows were upgraded
`tentative` → `confirmed` on this evidence in commit 3e0afdf (the ui findings
appended to the render lane's original observations).

## Cursor handling

Two layers, split across lanes:

- **Win32 standard cursors** — ui panels call `SetCursor`/`LoadCursorA` to swap
  arrow/wait cursors: PC_BBAR1 (`004bc7c0/004bc930/004bdce0/004bde40`),
  pc_load_save (`004d3b60/004d51d0`), the idle tick (`004d2eb0`), plus the
  registrars (00419de0, 004311d0). `GenericWindowWithCursor` is the class variant
  registered with an arrow cursor.
- **In-game sprite cursor** — the custom hardware-independent mouse cursor
  (`mouse01.lbm`/`mouse02.lbm`, `ShapeCursor`, `load_mouse_cursors`,
  `load_mouse_cursor_areas`, `mouse.clk` hit regions) lives in **CSPMOUS1.C /
  input lane (Task 16)**, not ui. `NumOfMouseCursors`/`NumOfMouseCursorAreas`
  asserts at 0044f3f0/0044e5e0/0044f8f0. The ui panels register hit regions;
  input owns the cursor sprite. Cross-lane handoff — input lane to characterize.

## Key globals (ui)

- `DAT_005e1750` — "hModeless" shared modeless-dialog HWND (also skeleton lane).
- `DAT_004f2380` — second modeless dialog HWND (template 0x94).
- `DAT_005e0690` — strategic-overview window HWND (both overview wndprocs blit here).
- `DAT_005f3dd0` — multiplayer chat window HWND.
- `DAT_005f44f0` — chat-active flag; when set, `ui_DRLOverviewWndProc` routes
  keys to `ui_ChatWndProc` and main-loop accelerators are disabled (skeleton
  called this the "accelerator-disable flag" — same global, dual meaning).
- `DAT_005f4950` — Load/Save window HWND (LoadSaveClass, CreateWindowExA).

## Open questions

- The `LAB_` dialog/window procs (~30 total across both tables) resist naming
  until force-promoted to functions in Ghidra. The registration tables above map
  each to a template ID and a screen guess; a future pass could disassemble the
  `LAB_` addresses, re-export, and name them then.
- ~~Template-ID → screen names are inferred from the proc's module neighborhood~~
  **RESOLVED** by the PE resource dump — every DIALOG/MENU template is now read
  at the byte level and the registration table above carries pinned titles. See
  [resources.md](resources.md) for the full inventory (52 dialogs, 4 menu bars,
  strings, accelerators) and the dialog-unit→pixel conversion.
- PC_UNIT2.C / PC_BBAR2.C carry no asserts and fold into the PC_UNIT1 / PC_BBAR1
  spans (confirmed: their module-path strings have empty referencer lists); the
  secondary panels (Unit2WindowClass `LAB_0044df70`, ButtonBar2Class
  `LAB_0048a080`) live in those spans.
- `ui_ButtonBar1WndProc` (004bad20) vs the registered `LAB_004bac90`: whether the
  label thunks into the named function is unconfirmed (they are 0x90 bytes apart).
- **Span 00473600–004748a0 reclassified `ui` → `unknown`.** The module map
  bucketed it under scendlg.c, but it holds no dialog/window/control code: the
  loader lane already owns `00473650` (loader_BuildDataPath) and `00473890`
  (loader_ResolveDataFile) inside it, and its only strings are data-file/save
  paths (netsaves, savegame, campaign, scenario, spread, dean.log). It is
  loader/save plumbing, not ui. (Resolved in Task 18 — see
  [campaign.md](campaign.md): the three campaign name-token helpers
  `00474470`/`004744b0`/`00474540` were reclaimed to `campaign`; the remaining
  17 rows are shared misc utils — dean.log writers, parity/rounding, dlg-item
  cache — left `unknown` for Phase 3 util triage; triaged unknown→util in
  Task 21.) (scendlg.c proper, 0046f340/004706c0, stays `ui`: it has the
  real scenario-select/edit dialog controls.)
- **Task 19 reclassifications (format-lead sweep):** 11 formerly tag-only ui
  rows changed hands or gained names while resolving scf.md/udt.md/tmd.md
  leads. Six left ui.tsv for their owning lanes: `00430da0`
  (campaign_ComputeBattleOutcome, Pc_gener.c span → `campaign`),
  `00471a30`/`00471b30` (the `.FTD` raw-blob readers → `loader`),
  `004c0320`/`004c0750`/`004c0970` (reinforcement arrival / battle-end check /
  per-turn unit reset, PC_BBAR1.C span → `state`). Five scenario-editor
  scendlg.c rows stayed `ui` but were named: `ui_ScenEditCountTurns`
  (`004702d0`), `ui_ComputeTotalTurns` (`00470410`),
  `ui_ScenEditInitNewScenario` (`00470e70`), `ui_ScenEditApplySettings`
  (`00470f90`), `ui_FillTurnTimeCombo` (`004717a0`) — evidence for scf.md's
  ftime/ltime and 0-based date encodings. terrmod.c's `004b4f40` (tagged via
  the combat lane) was also named `ui_TerrainModDlgApply` (tmd.md/mhx.md).
