# Skeleton lane — entry chain, main loop, window procedures

Analysis of `Cwg2.exe`'s Win32 skeleton: the CRT-to-WinMain chain, the game
loop, and the window/dialog procedures. Addresses and paraphrase only; no
decompiled bodies. All addresses are from `re/functions.txt` unless noted as a
label (`LAB_`) that Ghidra never promoted to a function.

## Entry chain (address -> name)

- `004e1270` `crt_WinMainCRTStartup` (seed) — MSVC CRT startup. Parses the
  command line, then calls WinMain as
  `main_WinMain(GetModuleHandleA(0), 0, lpCmdLine, nCmdShow)` (`00434740`).
- `00434740` `main_WinMain` — the WinMain. Init + main loop (below).
- `00419770` `main_CheckDisplayMode` — display color-depth gate
  (GetDeviceCaps RASTERCAPS/BITSPIXEL/PLANES); MessageBoxA + returns 0 if the
  mode is unsupported. WinMain aborts window creation when it fails.
- `00419810` `main_CreateMainWindow` — registers the top-level window class
  "Civil War Generals II" (wndproc `LAB_004cfb20`), CreateWindowExA (0x286 x
  0x1e4) into `DAT_005f417c`, loads menus (0x66/0x67) and accelerators (0x6b
  -> `DAT_005f4d6c`), and allocates the WinG offscreen DIB buffers. Calls
  `FUN_00419bd0` -> `main_RegisterWindowClasses`.
- `00419de0` `main_RegisterWindowClasses` — one RegisterClassA per child /
  feature window class (see class table below).
- `004311d0` `main_RunIntro` — plays intro1.smk / intro2.smk then
  ShowWindow(main window); the last step before the loop.

WinMain also calls, at startup (not yet characterized, left for other lanes):
`FUN_00486b50`, `FUN_0041a570`, `FUN_004a0c60`, `FUN_004848f0(lpCmdLine)`,
`FUN_0041a370`, and `FUN_0041cb80` (a gate — its zero return means "proceed").
It opens `data.dat` via `loader_ReadDataDat(s_data_dat)` (`0047f660`) (loader lane) and creates a
modeless dialog `DAT_005e1750` via CreateDialogParamA (dlgproc `LAB_0041a4c0`).

## Main loop (inside `main_WinMain`, 00434740)

The loop is **inline in WinMain**, not a separate pump function. It is a
`PeekMessageA`-driven game loop (not a blocking GetMessage pump):

1. Guarded by run gates: continues while `DAT_005e069c == 0` (and requires
   `DAT_004f2f54 != 0` to have started). `DAT_005e069c` reads as the quit flag.
2. `PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)`:
   - **No message** -> `main_IdleTick` (`004d2e70`), then if `DAT_004ede80 != 0`
     call `main_PostDeferredScrollKey` (`00434a80`). `DAT_004ede80` is reset to
     0 at the top of each iteration.
   - **WM_QUIT (0x12)** -> run end-of-game hooks and `return msg.wParam`.
   - **Other** -> `audio_MusicIdlePump (004afef0)`, then
     `IsDialogMessageA(DAT_005e1750, &msg)` (modeless dialog); if not consumed,
     `TranslateAcceleratorA(DAT_005f417c, DAT_005f4d6c, &msg)` (unless
     `DAT_005f44f0` disables accelerators); otherwise
     `TranslateMessage` + `DispatchMessageA`.

`main_IdleTick` (`004d2e70`) is the per-frame update: fans out to
`net_IdleNetPump (004581f0)`, `input_EdgeScrollTick (004d2eb0)`, `FUN_004480c0`, and conditionally
`ai_ProcessTurn (004c0a20)` / `input_ProcessCommandQueue (0044bd20)` (gated on `DAT_005f44d4 == 0`, i.e. no modal
message box active).

[Superseded by `re/notes/state.md` (Task 13): this fan-out is **not** the local
game-tick. `net_IdleNetPump (004581f0)` is the modem/net packet pump (runs only in modem
games); the other branches are edge-scroll/cursor (input), a mouse-position
notify (render/ui), AI turn processing (ai), and unit-selection (input). Local
single-player play advances via menu/click-driven phase changes, not this
fan-out — see state.md §"Turn / phase dispatch" and the fan-out disposition
table there.]

`main_PostDeferredScrollKey` (`00434a80`) maps a queued direction code 1..8 to
`SendMessageA(DAT_005f4ec4, WM_KEYDOWN 0x100, VK 0x21..0x28, 0)` — i.e. it
injects auto-scroll keystrokes into the map window each iteration.

## Window procedures

Two window handles matter at the skeleton level:
- `DAT_005f417c` — top-level frame window ("Civil War Generals II"), wndproc
  `LAB_004cfb20`.
- `DAT_005f4ec4` — the map / gameplay child window (class "MainWindowClass"),
  wndproc `main_MainWindowProc` (`0045eae0`). Receives scroll keys and mouse.

`main_MainWindowProc` (`0045eae0`) dispatch table (switch on message):

| msg    | meaning              | handling                                        |
|--------|----------------------|-------------------------------------------------|
| 0x0f   | WM_PAINT             | BeginPaint -> `FUN_0045f080` redraw -> EndPaint (skipped if `DAT_005e05dc`) |
| 0x14   | WM_ERASEBKGND        | returns 1 (no erase)                            |
| 0x100  | WM_KEYDOWN           | arrow/page VKs 0x21-0x28 -> `input_ScrollKeyToDir (00484660)` scancodes |
| 0x84   | WM_NCHITTEST         | -> `input_HandleMouseMessage (0044f840)`                               |
| 0x200  | WM_MOUSEMOVE         | MapWindowPoints -> `DAT_005f3e14/18`, drag/hover|
| 0x201  | WM_LBUTTONDOWN       | map hit-test via `FUN_004869b0`                 |
| 0x203  | WM_LBUTTONDBLCLK     | map hit-test                                    |
| 0x204  | WM_RBUTTONDOWN       | map hit-test                                    |
| 0x206  | WM_RBUTTONDBLCLK     | map hit-test                                    |
| 0x501  | app-private          | offscreen blit / `FUN_00455080`                 |
| else   |                      | DefWindowProcA                                  |

### Window classes registered by `main_RegisterWindowClasses` (00419de0)

Each is `RegisterClassA` with the listed class-name string and wndproc. Only
the wndprocs Ghidra promoted to functions (marked FUNC) can be named as
function rows; the rest are `LAB_` labels reached only through the class
pointer and are **absent from `re/functions.txt`** (cannot be annotated as
functions — candidates for other lanes to promote/name).

| class name              | wndproc      | in functions.txt? |
|-------------------------|--------------|-------------------|
| MainWindowClass         | `0045eae0`   | FUNC (named here) |
| Unit1WindowClass        | `LAB_00478500` | no              |
| Unit2WindowClass        | `LAB_0044df70` | no              |
| MessageBarClass         | `LAB_0042c5a0` | no              |
| ButtonBar1Class         | `LAB_004bac90` | no              |
| ButtonBar2Class         | `LAB_0048a080` | no              |
| TurnDisplayClass        | `LAB_004c3c10` | no              |
| CommandTentClass        | `LAB_004cabf0` | no              |
| GenericWindowClass      | `LAB_0042c660` | no              |
| LoadSaveClass           | `LAB_004d4580` | no              |
| GenericWindowWithCursor | `LAB_0042c660` | no (reuses GenericWindowClass wndproc, w/ arrow cursor) |
| MyMsgBoxWindowClass     | `LAB_0047c2b0` | no              |
| MyMsgBoxWindowClassNew  | `LAB_004b1910` | no              |
| OverviewWindowClass     | `00419110`   | FUNC (ui lane)    |
| ChatWindowClass         | `004613d0`   | FUNC (ui lane)    |
| DRLOverviewWindowClass  | `004317e0`   | FUNC (ui lane)    |
| GameIntroClass          | `LAB_00431240` | no              |
| SmackerWinClass         | `LAB_00404510` | no (video lane)   |

The top-level frame wndproc `LAB_004cfb20` (set by `main_CreateMainWindow`) is
also a label, not a function — it lives in the gap after `FUN_004cf890`
(+575 -> 004cfacf) and before `state_ProcessMenuCommand (004d03b0)`. Left undocumented in the DB; a
future pass could force-disassemble it to a function first.

**RESOLVED in Stage 4 (Tasks 5–6):** all wndprocs in the table above — plus the
frame `004cfb20` — were force-promoted to functions and named on evidence; see
`re/notes/ui.md` (two registration tables) and `re/functions-promoted.txt`
(guarded by a strict-coverage CI gate). They remain absent from the pristine
`re/functions.txt`, so the "in functions.txt?" column stays `no`.

## State-machine variables (feed Task 9 / `state` lane)

Globals the loop / wndproc branch on:

- `DAT_005e069c` — main-loop quit flag (loop runs while == 0).
- `DAT_004f2f54` — secondary run gate (must be non-zero to enter the pump).
- `DAT_004ede80` — pending deferred scroll direction (0 = none, 1..8),
  reset each iteration, consumed by `main_PostDeferredScrollKey`.
- `DAT_005f417c` — top-level frame HWND.
- `DAT_005f4ec4` — map / gameplay child HWND (target of scroll keys, mouse).
- `DAT_005e1750` — modeless dialog HWND ("hModeless", dlgproc `LAB_0041a4c0`).
- `DAT_005f4e9c` — hInstance (resource loads).
- `DAT_005f4158` — hInstance copy set by init/registration.
- `DAT_005f4d6c` — HACCEL accelerator table.
- `DAT_005f44f0` — accelerator-disable flag.
- `DAT_005f44d4` — idle-tick gate (in `main_IdleTick`).
- `DAT_005e05dc` — WM_PAINT suppression flag (offscreen-composite in progress).
- `DAT_005f3e14` / `DAT_005f3e18` — last mouse position in map coordinates.

## Open questions

- The startup helpers (`FUN_00486b50`, `FUN_0041a570`, `FUN_004a0c60`,
  `FUN_004848f0`, `FUN_0041a370`, `FUN_0041cb80`) are on the entry chain but
  uncharacterized — likely config/loader/state init; deferred to those lanes.
- No explicit `main_ShutdownApp` was isolated: teardown is the end-of-game hook
  block executed on WM_QUIT inside WinMain (calls `FUN_004859c0` /
  `FUN_00427990` / `ai_DebugLog (004c28f0)` with the "end of the game" marker string).
- `LAB_004cfb20` (frame wndproc) and the many `LAB_` child wndprocs need to be
  promoted to functions in Ghidra before they can be named.
