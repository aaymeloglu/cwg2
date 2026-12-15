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
   editor, find dialogs, load/save). **The dialog procs were `LAB_` labels
   Ghidra never auto-promoted; Task 5 force-promoted 33 of them (dialog procs +
   class wndprocs) to functions and Task 6 named each on evidence — see the two
   registration tables and the "Dialog proc behavior (Stage 4 read)" section
   below.**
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
| `004bad20` | `ui_ButtonBar1WndProc` | PC_BBAR1.C — button-bar panel (registered class wndproc `ui_ButtonBar1ClassProc` 004bac90 **confirmed** to thunk here — Task 6) |
| `004cb650` | `ui_WeaponsWndProc` | pc_weap.c — weapons display panel; dispatches weapon sub-handlers |

### Mouse buttons by window procedure (Stage 52, #271)

No window or dialog procedure handles 0x207..0x209 (WM_MBUTTON*): a middle click goes to DefWindowProc
and does nothing anywhere. Only `main_MainWindowProc` (`0045eae0`: 0x204, 0x206, the map selection) and
`004d3b60` (0x201 and 0x204 together) act on a right press; `ui_OverviewWndProc` swallows 0x202, 0x204 and
0x205 (its `switch (param_2 - 0x201)`). Every other procedure acts on 0x201 at most, the widget class
`00447d60` on 0x201/0x202, and nothing acts on 0x205. The live minimap recenters on 0x201 only (`004317e0`)
and is dragged by WM_NCLBUTTONDOWN (0xa1) on its caption: `004317e0` passes it to `004a8690`, which hands
a caption hit to DefWindowProc. `004a8690` has no 0xa4 case, so a right press on the caption does not drag.
That covers the press only: `004a8690`'s 0x84 hit test returns 2 (HTCAPTION) on its drawn caption and 3
(HTSYSMENU), 8 or 9 on its boxes, so a right release there reaches DefWindowProc as WM_NCRBUTTONUP and may
open the system menu (unchecked; the port has no window menus). Search method and table:
`re/export/stage52-evidence/pins-s52-input.md` §1.

Port screens by procedure (Stage 55, #290), all left-only: Command Tent `004caeb0` (widgets), credits
`00431240` (0x201), movie skip `00404510` (0x201; the Smacker window is full-screen, `00403aa0`),
casualty report `0042cdd0` and result screen `0042d020` (0x201), briefing `00449030`, scenario and
campaign select `004d6cb0`, campaign choice `00459b30` and load/save `004d4580` (widgets only). `004d3b60`
(phase 0x3e4, end1/end2/introscr.lbm) is unreachable in this build: no 0x3e4 reaches `0043cce0`, its
mode `[0x514ae0]` has no writer, and the LBMs are not on the disc. Table:
`re/export/stage55-evidence/pins-s55-shell.md` §1, §2.

### Command Tent and campaign choice cursors (#277)

- `004caeb0` saves the previous mode, enters mode 7 (`4caf65..4caf77`)
  and restores it on exit (`4cb118`). `4cafd6` and `4cb023` select the
  current side's idle ID, Union 0x1d or Confederate 0x15. `4cb0d5` stores
  it at `00583b40`, read by `44e714`. The five colour regions in
  `004fe470..004fe4bf` match mask indices 1 through 5 via `00448e40`.
  `004d8b10` records the active and idle IDs at +0x48/+0x4c. Entering a
  region selects 0x1e or 0x16 (`448f9c..448fa5`), leaving restores the
  idle ID (`448fd9..448fe2`). The port uses the mask for the cursor.
  Captions and clicks still use approximate rectangles outside the
  reinforcement region (#269), so their edges can differ from the cursor.
- The result screen clears both ID and mode before opening 0x3e3
  (`42d5f0..42d5f5`). Phase exit clears the cursor areas (`0043cf70`).
  Both branches of 0x3e3 in `0043d060` add message areas only. Choice
  setup (`00459b30` → `00459dc0` → `0045a250`) leaves mode zero, so
  `0044e6c0` returns index 0, the hand. ID 0x25 in `004d3b60` is for
  mode 1 of the unreachable 0x3e4 slideshow described above.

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

## Dialog-proc registration inventory (promoted procs — Task 6 named)

Every `DialogBoxParamA`/`CreateDialogParamA` call site. **Task 5 force-promoted
these procs from `LAB_` labels to functions, and Task 6 named each with an
evidence row in `functions.d/ui-dlgprocs.tsv`.** They remain absent from
`re/functions.txt` (they live only in `re/functions-promoted.txt`, guarded by
the second strict-coverage gate). `proc` is the now-named function; template =
the resource dialog ID (2nd arg).

**Naming reservation (now realized):** the `ui_<Screen>Dlg`-suffixed function
rows in the DB name the *control-owning* functions (WM_INITDIALOG populate/read
helpers); the promoted dialog procedures carry the reserved `ui_<Screen>DlgProc`
suffix so the two never collide (e.g. `ui_ScenEditDlg` 004706c0 the control
owner vs `ui_ScenEditDlgProc` 0046fa50 the window procedure).

**Screen names now PINNED** by the PE resource dump — the "screen guess" column
below is replaced with the real resource title (see
[resources.md](resources.md), which reconciles every guess). 5 guesses
confirmed, 13 corrected, 1 newly pinned (0x7f, which had only a module tag).

| template | proc (Task 6 name) | addr | kind | pinned screen (resources.md) | opened from |
|---|---|---|---|---|---|
| 0x95 | `ui_VictoryPointsDlgProc` | 0045b3c0 | modal | **Victory Points** (was: choice/prompt) | 004159f0 |
| 0x96 | `ui_MapLabelDlgProc` | 0045b820 | modal | **Map Label** (was: choice/prompt) | 004159f0 |
| 0x76 | `ui_TerrainModDlgProc` | 004b4c70 | modal | **Edit Terrain Modifiers** ✓ (terrmod) | 004159f0 |
| 0x7c | `ui_NameChangeDlgProc` | 0047bbe0 | modal | **Name Change** ✓ (rename prompt) | unitsel 0044e000, PC_UNIT1 00478560 |
| 0xc3 | `ui_MpWaitDlgProc` | 0044d8d0 | modal | **(MP "Waiting for player to join…")** (was: unit-selection) | 0044d990 |
| 0xc4 | `ui_NameGameDlgProc` | 0044d810 | modal | **Name Game** (was: unit-selection) | 0044d970 |
| 0x67 | `ui_AboutDlgProc` | 004cb410 | modal | **About Civil War Generals II** (was: command tent) | PROCMAIN 004d03b0 |
| 0x83 | `ui_GameSpeedDlgProc` | 004d01a0 | modal | **Game Speed Control** (was: pc_weap/load_save) | PROCMAIN 004d03b0 |
| 0xa1 | `ui_LeaderEditDlgProc` | 0041cca0 | modal | **Create/Edit Leader** (was: leader/unit find — find is 0x9d/0xa4) | PROCMAIN 004d03b0 |
| 0xbe | `ui_OptionsDlgProc` | 004d3150 | modal | **Options** (was: save/load prompt) | PROCMAIN 004d03b0, Pc_battl 004d6cb0 |
| 0xb8 | `ui_SelectSessionDlgProc` | 004b5900 | modal | **Select a Session** (MP host/join; was: terrain-mod editor) | Pc_games 004dcee0 |
| 0x9c | `ui_MapSizeDlgProc` | 004a06c0 | modal | **Map Size** (was: LOADINFO/drlinit) | 00412610 |
| 0x8d | `ui_OrgDlgProc` | 0046b2d0 | modeless | **Unit Organization** ✓ (org editor) | PROCMAIN 004d03b0 |
| 0x94 | `ui_TerrainPaletteDlgProc` | 00445cd0 | modeless | **Terrain** (26-button palette; was: ui.c/drlgraph; → DAT_004f2380) | PROCMAIN 004d03b0 |
| 0x9b | `ui_ScenEditDlgProc` | 0046fa50 | modeless | **Scenario Setup** ✓ (scendlg.c) | PROCMAIN 004d03b0 |
| 0x9e | `ui_EditUnitDlgProc` | 004d9a40 | modeless | **Add/Edit Brigade** (unit editor; was: pc_load_save) | mainclik 00417010 |
| 0x82 | `ui_ChatModeDlgProc` | 0040c680 | modeless | **Chat Mode** (MP; was: network game setup) | Modem03 00457da0 |
| 0x7f | `ui_InfoPanelDlgProc` | 004b5770 | modeless | **(untitled info panel, 7 statics)** | 004b56a0 |
| 0x7e | `ui_TitleSplashDlgProc` | 0041a4c0 | modeless | **title/splash** ✓ ("CIVIL WAR GENERALS II … Copyright 1997"); the startup "hModeless" `DAT_005e1750` | main_WinMain 00434740 |

Note the `DAT_005e1750` "hModeless" handle (skeleton lane) is reused: created by
main_WinMain at startup (template 0x7e, proc `ui_TitleSplashDlgProc` 0041a4c0) and re-created
several times with different templates/procs — by PROCMAIN (`004d03b0`) as 0x8d
and 0x9b, and by mainclik (`00417010`) as 0x9e. So the one modeless-dialog slot
hosts different context panels across game phases.

## Window-class wndprocs (from Task 8 class table — Task 6 named)

`main_RegisterWindowClasses` (00419de0) registers ~14 child classes. **Task 5
promoted their wndprocs to functions and Task 6 named each** (rows in
`functions.d/ui-dlgprocs.tsv`, except SmackerWinClass which is `video`-tagged).
The window class → wndproc → panel mapping:

| class | wndproc (Task 6 name) | addr | panel |
|---|---|---|---|
| frame "Civil War Generals II" | `main_FrameWndProc` | 004cfb20 | top-level frame (`main` tag; §2 main loop) |
| Unit1WindowClass | `ui_Unit1WndProc` | 00478500 | unit info panel (PC_UNIT1.C) |
| Unit2WindowClass | `ui_Unit2WndProc` | 0044df70 | secondary unit panel (PC_UNIT2.C) |
| MessageBarClass | `ui_MessageBarWndProc` | 0042c5a0 | message/status bar |
| ButtonBar1Class | `ui_ButtonBar1ClassProc` | 004bac90 | button bar 1 — **confirmed** thunks into `ui_ButtonBar1WndProc` (004bad20) |
| ButtonBar2Class | `ui_ButtonBar2WndProc` | 0048a080 | button bar 2 (PC_BBAR2.C) |
| TurnDisplayClass | `ui_TurnDisplayWndProc` | 004c3c10 | turn display (PC_TURND.C) |
| CommandTentClass | `ui_CommandTentWndProc` | 004cabf0 | command tent: phase 0x3d5 (the command map, cmdmap.lbm) goes to `004cac30`, every other phase to the hotspot tent `004caeb0` |
| GenericWindowClass / WithCursor | `ui_GenericPanelWndProc` | 0042c660 | phase→screen router (see behavior notes) |
| LoadSaveClass | `ui_LoadSaveWndProc` | 004d4580 | load/save window (paired with ui_LoadSaveCreate) |
| MyMsgBoxWindowClass | `ui_MsgBoxWndProc` | 0047c2b0 | message box (paired with ui_MsgBoxCreate) |
| MyMsgBoxWindowClassNew | `ui_MsgBoxNewWndProc` | 004b1910 | in-battle decision box (paired with ui_MsgBoxNewCreate) |
| GameIntroClass | `ui_GameIntroWndProc` | 00431240 | credits/intro window (credit0.lbm; video-adjacent) |
| SmackerWinClass | `video_SmackerWndProc` | 00404510 | Smacker movie surface (`video` tag) |

A Stage 4 port can treat each class as a panel widget; the named procs above map
message handling to concrete behavior.

## Dialog proc behavior (Stage 4 read)

Per-screen message-handling facts pulled from the promoted decompilations
(paraphrase; addresses only). Focused on the Stage-4 in-scope screens; editor
and MP procs get one line each. Common idiom: `FUN_004856f0(hDlg, hParent)` is
the shared dialog-position/palette helper every WM_INITDIALOG calls; the shell's
one modeless slot is `DAT_005e1750` (created/destroyed by the modeless procs).

**Title / splash — `ui_TitleSplashDlgProc` (0041a4c0), template 0x7e.** The
startup screen. Created by `main_WinMain` (00434740) as the modeless
`DAT_005e1750`. WM_INITDIALOG (0x110) `sprintf`s the version/build string,
writes it into static **ctrl 3000** via SetWindowTextA, and caches the composed
string at `DAT_00604b70` (the About box later reuses that same buffer).
WM_CLOSE (0x10) destroys `DAT_005e1750`. No OK/Cancel — dismissed by the
startup sequence advancing.

**Options — `ui_OptionsDlgProc` (004d3150), template 0xbe.** Modal. WM_INITDIALOG
populates from the option globals via 004d3700. WM_COMMAND radios/checks write
directly to per-option globals: **difficulty** radios 0x4e7/0x4e8/0x4e9 →
`DAT_005f3df8` (0/1/2 = Beginner/Intermediate/Advanced); **time-limit** radios
0x4e1–0x4e6 → `DAT_005f3de0` (0/5/10/15/20/30 minutes); **music** radios
0x4ee–0x4f2 → `DAT_005f3e02` and call `audio_PlayMusicId`; the **sound** toggle
0x4dd → `DAT_005f3e03` and calls `audio_StopSfxAll` when disabled;
visibility/LOS/LOF checkboxes (0x4cf/0x4d9/0x4da/0x4db/0x4dc/0x4df/0x4e0) toggle
their flags, and 0x4d9 enables/disables ctrl 0x4da. **Confirm** = ctrl 0x46e
(applies, then EndDialog); there is no separate Cancel — closing commits the
live globals. Two speed **scrollbars** ctrls 0x435/0x436 (WM_HSCROLL, clamped
0..0x96=150) → `DAT_005f3df2`/`DAT_005f3df3`.

**Game Speed Control — `ui_GameSpeedDlgProc` (004d01a0), template 0x83.** Modal;
a two-slider subset of Options. Ctrls 0x435/0x436 (SetScrollRange 0..0xff) edit
a working copy of the **same** speed globals `DAT_005f3df2`/`DAT_005f3df3`; OK
ctrl 1 commits the working copy + calls 00485550, Cancel ctrl 2 discards. Stage
4 can share one speed-slider widget between this and Options.

**Load/Save window — `ui_LoadSaveWndProc` (004d4580), LoadSaveClass** (paired
with `ui_LoadSaveCreate` 004d51d0, a 640×440 `CreateWindowExA`, not a
DLGTEMPLATE). In-engine, not GDI: WM_PAINT composites `g_WinGCompositeDib` via
`render_WinGBitBlt` into the file-list rect (100,120)–(537,359).
`004d4e90` builds three non-sticky kind-0 plates through `004d8830` from
`004ff270`, `004ff298` and `004ff2c0`. Each takes a left press and sends
`0x508` only on release inside the same inclusive rectangle (`00447d00`,
`00448400`). The port keeps its procedural plate layout and shows the held
state with a sunken bevel. The command switch (`4d4753..4d4764`) handles
0 for delete with confirmation, 1 for Back, 2 for Save or Load and
`0xc` for list selection. Enter dispatches 2 (`4d463c..4d4648`).
The keyboard edits the description field. Menu command `0x9c45` (Save Game) determines
which path runs. The related **generic file dialogs** are separate DLGTEMPLATEs
opened by the scenario/campaign flows: File List **0x99**, Description **0x98**,
Select Item **0x9a** (see resources.md; procs LAB_0046ee40 / LAB_00471930 /
LAB_0046f890 are *unpromoted* — Task 21 inputs, not in this batch).

**About box — `ui_AboutDlgProc` (004cb410), template 0x67.** Modal. WM_INITDIALOG
sets version static **ctrl 3000** from `DAT_00604b70` (the buffer the splash
built) and ctrl 0x432 from `DAT_00604cf0`; OK ctrl 1 → EndDialog(1).

**Choice/prompt procs.** `ui_VictoryPointsDlgProc` (0045b3c0, 0x95): OK ctrl 1
applies+EndDialog(1), Cancel ctrl 2, control-ownership radios 0x43b/0x43c/0x43d
→ `DAT_005811a4`. `ui_MapLabelDlgProc` (0045b820, 0x96): bare OK/Cancel text
prompt. Both are editor tools, but their OK/Cancel skeleton is the model for the
shell's generic prompts.

**Message boxes.** `ui_MsgBoxWndProc` (0047c2b0, MyMsgBoxWindowClass): the modal
custom message box — disables the frame HWND `DAT_005f417c` on create, hit-tests
its buttons by keyboard/mouse, and on WM_DESTROY re-enables the frame and clears
the **modal-box gate `DAT_005f44d4`** (the same gate that pauses AI/command-queue
in the idle tick — §2 of the subsystem map). `ui_MsgBoxNewWndProc` (004b1910,
MyMsgBoxWindowClassNew): a heavier in-battle decision box — sets phase 0x3d3,
its buttons emit `net_SendModemMessage` (0x20/0x21/0x22) for MP sync and drive
combat resolution; less relevant to the shell.

**Frame — `main_FrameWndProc` (004cfb20).** The top-level window. Routes
WM_COMMAND (menu) to `state_ProcessMenuCommand`; WM_TIMER 1 drives
`input_ProcessCommandQueue` + `render_CyclePalette` in battle phases; WM_CLOSE
and the WM_SYSCOMMAND 0xf060 close (with a confirm box) quit via 00419d10;
keydown forwards to `ui_ChatWndProc` when chat is active (`DAT_005f44f0`) else to
the map HWND `DAT_005f4ec4`; WM_ACTIVATEAPP pauses/resumes audio; WM_GETMINMAXINFO
pins the client size from `g_PresentWidth` (640/800/1024). The shell app loop
must reproduce the menu-command dispatch and the activate-app audio pause.

**Intro/credits — `ui_GameIntroWndProc` (00431240), GameIntroClass.** WM_CREATE
loads `credit0.lbm` (loader_ResolveDataFile + sprite_DecodeImage) and starts a
1 s timer; WM_TIMER decrements a 6-tick countdown (`DAT_00502400`, init 6) and
advances the credit frame only when it reaches 0 — i.e. every ~6 s, not every
tick (a port must honor this or credits run 6× fast); WM_PAINT composites into `g_FrameBuffer`
then blits `g_WinGCompositeDib` (StretchBlt when `g_StretchMode`); any click/key
kills the timer and calls `state_ChangePhase(0x3d6)`. **Smacker movie surface** is
the separate `video_SmackerWndProc` (00404510, SmackerWinClass): WM_PAINT
`video_SmackOnPaint`, input dismisses via `video_StopPlayback`, WM_PALETTE*
forwards to SmackBufferSetPalette.

**Phase→screen router — `ui_GenericPanelWndProc` (0042c660),
GenericWindowClass.** Not a single screen: it switches on `g_CurrentPhase`
(0x3d6–0x3e4) and forwards each phase to its handler — 0x3da `ui_WeaponsWndProc`,
0x3dd `ui_GeneralsWndProc`, 0x3e1/0x3e3 `ui_ChoiceWndProc`, 0x3d8
`ui_HospitalReportWndProc`, 0x3db `state_ShowAfterActionReport`, 0x3d6 the
session/summary handler (004dcee0). This is the in-engine equivalent of a screen
manager and is the most likely host of the *runtime* post-intro screens (see the
0x65 open question below).

**Editor / MP procs (rows only, brief).** Editors: `ui_LeaderEditDlgProc`
(0041cca0, 0xa1, via ui_LeaderEditDlg + leaddlg.c), `ui_OrgDlgProc` (0046b2d0,
0x8d, via ui_OrgDlg), `ui_ScenEditDlgProc` (0046fa50, 0x9b, via ui_ScenEditDlg /
ui_ScenEditApplySettings / ui_ScenEditCountTurns), `ui_EditUnitDlgProc`
(004d9a40, 0x9e, via ui_EditUnitDlg), `ui_TerrainModDlgProc` (004b4c70, 0x76, via
ui_TerrainModDlg/Apply), `ui_TerrainPaletteDlgProc` (00445cd0, 0x94, 26 owner-draw
buttons), `ui_MapSizeDlgProc` (004a06c0, 0x9c, mapdlg.c EdtXSize/EdtYSize),
`ui_VictoryPointsDlgProc`, `ui_MapLabelDlgProc`, `ui_NameChangeDlgProc` (0047bbe0,
0x7c). MP: `ui_ChatModeDlgProc` (0040c680, 0x82), `ui_SelectSessionDlgProc`
(004b5900, 0xb8, sets `g_NetTransportMode`), `ui_NameGameDlgProc` (0044d810,
0xc4), `ui_MpWaitDlgProc` (0044d8d0, 0xc3, polls `input_PumpRemoteCommands`).
Panels: `ui_Unit1WndProc`/`ui_Unit2WndProc`, `ui_MessageBarWndProc`,
`ui_ButtonBar1ClassProc`/`ui_ButtonBar2WndProc`, `ui_TurnDisplayWndProc`,
`ui_CommandTentWndProc`, `ui_InfoPanelDlgProc` (004b5770, 0x7f, 7 statics).

## The ui.c widget class (`00447d00`..`00448e80`)

The original's owner-drawn widgets: a linked list per window, each record 0x48 bytes (004d88d0:
+4 kind, +8..+0x14 rect, +0x24 pressed, +0x28 enabled, +0x2c last repeat, +0x38 command), kind
vtable at `0x4f2488` (handler, draw, hit test, destroy). Kinds: 0 button (`00448400`), 1 (`00448660`),
2 list (`00448850`), 3 scroller (`00448b00`), 4 (`00448e80`), 5 repeating arrow (`004484d0`).
Full pin: `re/export/stage50-evidence/pins-s50-widgets.md`.

- Hit test `00447d00` is inclusive on all four edges and ignores +0x28 (a disabled widget takes the
  press; the WndProc's 0x508 handler gates the command).
- `00447d60` (each owning WndProc calls it first) captures on 0x201 and returns 0, so the window's own
  0x201 still runs. Only 0x201/0x202 (left) reach widgets.
- Kind 0 posts its command on 0x202 if the pointer is still inside; kind 5 posts on 0x201 and on each
  idle pass's 0x505 (`main_IdleTick` → `004480c0`) when `004485b0` finds more than 31 ms since its
  last repeat, wherever the pointer is. The press does not stamp the timer, so a click moves two steps.
- Draw `00448210`: the first sprite + the pressed flag; disabled copies the backbuffer (`00448380`).

The campaign end and hospital report (#199) and the three Load/Save plates
(#269) use `UiWidgetList` (shell/ui_widget_list.h). The Armory uses
`ArmoryStepper` for its kind 3. Issue #269 tracks the remaining widget work.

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

- ~~The `LAB_` dialog/window procs resist naming until force-promoted.~~
  **RESOLVED** (Tasks 5–6): all 33 promoted and named on evidence in
  `functions.d/ui-dlgprocs.tsv`; see the two registration tables and the
  "Dialog proc behavior (Stage 4 read)" section above.
- **Top-level shell dialogs (0x65 main menu, 0x6c Battle Selection, 0xba
  Campaign) have no opener in the decomp.** A grep of `re/export/decomp` for
  `DialogBoxParamA`/`CreateDialogParamA` finds template ids 0x67–0xc4 but
  **never 0x65/0x6c/0xba**; `main_WinMain`'s only `CreateDialogParamA` opener is
  the 0x7e splash; the other six `CreateDialogParamA` sites open
  0x7f/0x82/0x8d/0x94/0x9b/0x9e — none of them 0x65/0x6c/0xba. So the "Game Start
  Dialog" (0x65) proc
  cannot be identified from a call site — these DLGTEMPLATEs appear to be
  **unused/vestigial resources**, and the live shell flow runs through the 0x7e
  splash + the phase-driven in-engine screens routed by `ui_GenericPanelWndProc`
  (0042c660), not these templates. **Task 17 input:** do not assume 0x65 is the
  runtime main menu — confirm against the oracle capture (Task 1) which screen
  actually appears after the intro.
- ~~Template-ID → screen names are inferred from the proc's module neighborhood~~
  **RESOLVED** by the PE resource dump — every DIALOG/MENU template is now read
  at the byte level and the registration table above carries pinned titles. See
  [resources.md](resources.md) for the full inventory (52 dialogs, 4 menu bars,
  strings, accelerators) and the dialog-unit→pixel conversion.
- PC_UNIT2.C / PC_BBAR2.C carry no asserts and fold into the PC_UNIT1 / PC_BBAR1
  spans (confirmed: their module-path strings have empty referencer lists); the
  secondary panels (Unit2WindowClass `ui_Unit2WndProc` 0044df70, ButtonBar2Class
  `ui_ButtonBar2WndProc` 0048a080) live in those spans.
- ~~`ui_ButtonBar1WndProc` (004bad20) vs the registered `LAB_004bac90`: thunk
  unconfirmed.~~ **RESOLVED** (Task 6): `ui_ButtonBar1ClassProc` (004bac90) is the
  registered class wndproc and phase-gates then forwards to `ui_ButtonBar1WndProc`
  (004bad20) — confirmed.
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
