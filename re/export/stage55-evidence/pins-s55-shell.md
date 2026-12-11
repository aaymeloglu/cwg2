# Stage 55 lane shell pins (#290, #294)

Sources: Ghidra decompilations under `re/export/decomp/` (root checkout) and raw disassembly with
`re/export/stage15-evidence/disasm.py` against `gamefiles/WIN95/Cwg2.exe`. Builds on
`re/export/stage52-evidence/pins-s52-input.md` §1 (which procedures take which buttons).

## §1 #290: port screen → window procedure, and the buttons each takes

The phase router `ui_GenericPanelWndProc` (`0042c660`) switches on `g_CurrentPhase`: 0x3d6 `004dcee0`,
0x3d7 `0042d020`, 0x3d8 `00401000`, 0x3da `ui_WeaponsWndProc`, 0x3dc `0042cdd0`, 0x3dd `0042c8b0`,
0x3df `0048fb20` (scenario loaded) / `00429a10`, 0x3e0/0x3e2 `00449030`, 0x3e1/0x3e3 `ui_ChoiceWndProc`
`00459b30` when `[0x4ed188]` != 0 else `004d6cb0`, 0x3e4 `004d3b60`.

| port screen | window procedure | mouse buttons | port before | after |
|---|---|---|---|---|
| CommandTentScreen | `004caeb0` (`004cabf0` routes every phase but 0x3d5 here) | its hotspots are widgets: `00447d60` first (`004caeb0` head), commands on 0x508 (0x65..0x69); its own 0x201 returns 0 | any press routes a hotspot | right press ignored |
| CreditsScreen | `ui_GameIntroWndProc` `00431240` | 0x201 (and keys 0x100, 0x102) → kill timer, `state_ChangePhase(0x3d6)`; nothing else | any press | right press ignored |
| movie skip (`pollSkipEvents`) | `video_SmackerWndProc` `00404510` | 0x201, 0x100, 0x102 → `video_StopPlayback`; 0x204 to DefWindowProc. The Smacker window is a full-screen popup (`video_EnterVideoMode` `00403aa0`: CreateWindowExA(..., 0, 0, g_PresentWidth, g_PresentHeight)), so every click lands on it | left or right press skips | left only |
| ReportScreen kMidBattle | `0042cdd0` (0x3dc) | 0x201 only: `ChangePhase(0x3d2)` when `[0x4fe46c]`, else `004ddd40` when `[0x4fe460]` | any press dismisses | right press ignored |
| ReportScreen kEndgame | `0042d020` (0x3d7) | 0x201 only | already left-only (Stage 39) | unchanged |
| BriefingScreen | `00449030` (0x3e0/0x3e2) | widgets only (`00447d60`, then 0x508 cmd 1 up, 2 down, 3 START); no 0x201..0x205 case | any press on scroll/START | right press ignored |
| ScenarioSelectScreen, CampaignSelectScreen (list mode) | `004d6cb0` (0x3e1 / 0x3e3) | widgets only (`00447d60` at entry, 0x508 cmds) | any press | right press ignored |
| CampaignSelectScreen (choice mode) | `ui_ChoiceWndProc` `00459b30` | widgets only (`00447d60(DAT_005039a8, ...)`, 0x508 cmd 4, 10, 11) | any press | right press ignored |
| LoadSaveShellScreen | `ui_LoadSaveWndProc` `004d4580` | widgets only (`00447d60(DAT_0050694c, ...)` at the loop head; above 0x503 only 0x508; 0x503 repaint; keys 0x100/0x102) | any press | right press ignored (its delete ConfirmModal already goes through WidgetGroup) |

- `00447d60` acts on 0x201/0x202 only (S52 §1, ui.md "The ui.c widget class"), so a widget-only procedure
  is left-only.
- `0048fb20` (0x3df, the after-combat report) is not a port screen (#280). The port's attack-result
  notice is a NoticeBox whose OK is a WidgetGroup Button, already right-gated (`widget.cpp`).
- `004cac30` (phase 0x3d5) is the command map, `cmdmap.lbm` on WM_CREATE plus
  `ui_DrawCommandTentMapFigurines` on paint; 0x201 → `ChangePhase(0x3d2)` / `004ddd40`. Not ported.
  ui.md's class table called `004cabf0` "command tent (phase 0x3d5)"; corrected.

## §2 #290: `004d3b60` maps to no port screen and is unreachable

- It is phase 0x3e4's procedure (`0042c660`). It pages LBMs by a mode `[0x514ae0]`: start index
  `[0x4ff0d0 + mode*4]` = {0, 2}, count `[0x4ff0d8 + mode*4]` = {2, 1}, names `[0x4ff0e0 + i*4]` =
  end1.lbm, end2.lbm, introscr.lbm (`004d3dd0`). Mode 0 calls `00419d10` (quit) after its last page,
  mode 1 `ChangePhase(0x3e2)` (`4d3d6b`, `4d3d8e`).
- `[0x514ae0]` has four abs32 references, all reads (`4d3c07`, `4d3d0f`, `4d3d44`, `4d3e1e`); static
  value 0.
- No instruction pushes or moves the immediate 0x3e4 into a `0043cce0` call: the only 0x3e4 immediate in
  .text is `4d03f8 cmp eax, 0x3e4` (a range check in `state_ProcessMenuCommand`). The computed
  `ChangePhase(eax)` callers re-enter a saved `g_CurrentPhase` (`[0x4f9efc]`, `[0x4fcd80]`, `[0x4fd2f4]`,
  `[0x4ee9dc]`, all -1 statically) or `g_CurrentPhase` itself.
- end1.lbm, end2.lbm and introscr.lbm are not on the disc (`iso/`, `gamefiles/`).
- So the right press it accepts (0x201 || 0x204, `4d3bb5`/`4d3bc1`) is not reachable in this build.

## §3 #294: the phase-change drain

- `state_ChangePhase` (`0043cce0`) calls `audio_MusicIdlePump` (`004afef0`, `43cce1`), then `00486e70`
  and `00486e30` (`43cce6`, `43cceb`), before `state_ExitPhase`. It calls them again near its end
  (`43cded`, `43cdf2`), after `state_ActivatePhaseScreen` and the music call, followed by a second
  `audio_MusicIdlePump` (`43cdf7`).
- `00486e70`: `PeekMessageA(&msg, 0, 0x200, 0x209, PM_REMOVE)` until empty, at most 51 messages.
  `00486e30`: the same over 0x100..0x108. So mouse moves and button presses and releases (left, right,
  middle) and WM_KEYDOWN/KEYUP/CHAR/DEADCHAR/SYS* are discarded; WM_MOUSEWHEEL (0x20a) is outside the
  range and kept. The 51 cap is not reachable by hand (Windows coalesces WM_MOUSEMOVE).
- Other callers: the net packet paths `0047d650` (`47d69e`/`47d6a3`, `47d72f`/`47d734`) and `0047e270`
  (`47e306`/`47e30b`). Not ported (no network play).
- Port mapping. The original drains synchronously inside the click that changes the phase; the port
  defers the switch to `applyPending`. So: (a) `ScreenManager::handleEvent` drops MouseDown, MouseUp,
  KeyDown and TextChar while a phase request is pending (the rest of the SDL batch after the click, the
  entry drain); (b) `applyPending` discards queued SDL button, key and text events before `exit()` and
  after `enter()` and the music (both drains). Motion is kept so the cursor stays current (the issue's
  ruling). The wheel is kept too, but not quite as in the original: a wheel event in the same batch as
  the phase-changing click reaches the outgoing screen in the port, while the original's drain leaves
  0x20a queued and the new screen receives it.
- Not every port switch is a `0043cce0` call. OPTIONS is a dialog box (`004d6cb0` 0x508 case 1,
  `DialogBoxParamA(0xbe, ui_OptionsDlgProc)`), and the main menu's load (`004dcee0` case 0x375) runs
  `004dd9f0` → `004d4f90` and calls `state_ExitPhase` itself, not `0043cce0`. The port drains on its
  Options and LoadSaveShell switches as on every other (uniform, as the issue asked), so a quick second
  click on OPTIONS is dropped where the original's dialog would receive it. A loaded save probably reaches
  `0043cce0` through `save_ReadGameIniSet` (`0040bfa0`) → `state_AdvanceTurnCampaign(0)` (its computed
  `ChangePhase` at `4bfc9c`); not traced further.
- Flows checked for an event that must arrive after a phase change: the dev screenshot path (main.cpp's
  `--screenshot` battle driver with `--end-turn`, `--ai-ticks` and friends) calls `applyPending` before
  each scripted `handleEvent`, so a request is pending only if a battle ends during `--ai-ticks` (later Enters are then
  dropped until the settle frames' `applyPending`; dev-only, harmless; Stage 55 audit); `--play-to-end` and `--campaign` go
  through `playBattleToEnd` / `headless_battle.cpp`, which drives a BattleScreen directly, not
  ScreenManager; the menu_flow e2e test
  and the soak test send a press (plus a release) and then call `applyPending`; the release after a
  phase-changing press is now dropped. The e2e test passes unchanged, and the soak (BULLRUN side 0
  passive, BULLRUN side 1 active, ATLANTA side 0 active, seed 7) logs the same lines before and after
  once timings are masked (the masked logs: `soak_s55_shell_{before,after}_{bull0p,bull1a,atl0a}.log`;
  `ms` and decimal values read F/N, and the slowest AI half's turn, which follows wall time, is masked).
