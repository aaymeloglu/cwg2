# State lane — the game-state machine

Reconstructs `Cwg2.exe`'s game-state / turn machine: the master phase variable,
the phase-transition functions, the per-command dispatcher, the turn-advance
engine, and the after-action report module. Addresses and paraphrase only; no
decompiled bodies. Function rows land in `functions.d/state.tsv`; state globals
in `globals.d/state.tsv`.

## The machine is one enum plus a handful of flags

The state machine is **not distributed** — it centers on a single master
variable, `g_CurrentPhase` (`005f3dc0`), read/written across ~100 functions.
The original source calls it **CurrentPhase**: the modem debug string
`packet_type=%d  CurrentPhase=%d` (`004f70f8`, used at `0047d490`) prints
`g_CurrentPhase (005f3dc0)`. A small set of companion flags (below) qualify it.

### Phase values (`g_CurrentPhase`)

Phase IDs are 3-digit hex constants in `0x3a0`–`0x3e4`, plus `8` and `-1`.
`state_BuildPhaseControls` (`0043d060`, PHASECHG.C) and `state_ChangePhase`
(`0043cce0`) both `switch` on this range; each phase installs its own on-screen
mouse-click regions, msg-bar hover regions and cursor regions.

| value | meaning | evidence |
|---|---|---|
| `-1` (0xffffffff) | uninitialised / no phase | set by `state_ResetGameState` (`00419af0`) |
| `8` | network game lobby/setup | `00456930` case 10 `if (phase==8) FUN_0040c660(1)`; mouse handler `0042a150` |
| `0x3a0` | in-battle turn phase, side 0 | turn-advance sets phase 0x3a0 with `g_CurrentPlayer=0` |
| `0x3a1` | in-battle turn phase, side 1 | turn-advance sets phase 0x3a1 with `g_CurrentPlayer=1` |
| `0x3a2`–`0x3a3` | in-battle sub-modes | grouped in `004532d0`/`004b9420` |
| `0x3b1`,`0x3b3`–`0x3b6` | in-battle view/overlay modes | scattered reads (`render_DrawHexGridOverlay` gates on `0x3b3`) |
| `0x3d3` | in-battle (grouped with 0x3a0–0x3a3) | `FUN_004b70b0`/`004b7120`: `0x39f<phase && (phase<0x3a4 || phase==0x3d3)` |
| `0x3d2`,`0x3d4`–`0x3e4` | setup / summary / network screens | the PHASECHG `switch` arms in `0043cce0`/`0043d060` build each screen's controls |
| `0x3d6`/`0x3d7` | 0x3d6 post-game exit / 0x3d7 campaign summary | Refined in Task 18 — see [campaign.md](campaign.md): `campaign_FinishBattle` (00458d30) enters 0x3d7 and `campaign_AutosaveCampaign` (00459a10) forces it during the checkpoint write; the victory screen (0042d020) exits non-campaign games via 0x3d6. `00456930` case 10 `if (phase!=0x3d7) state_ChangePhase(0x3d6)` is the net path through the same phases |

The `0x3a0`↔`0x3a1` **side-color mapping (0 = Confederate, 1 = Union) is
probable**, not confirmed: `g_CurrentPlayer` tracks the phase 0/1 and the report
module labels sides Confederate/Union, but no code string binds phase 0x3a0 to
"Confederate" directly. The precise semantics of the individual `0x3b*`/`0x3d*`
screens beyond "in-battle vs setup" are left for the ui/subsystem-map pass; the
PHASECHG `switch` arms (`0043d060`) are the ground truth for what each builds.

### Companion state globals

| addr | name | conf | role |
|---|---|---|---|
| `005f3dc0` | `g_CurrentPhase` | confirmed | master phase enum (above) |
| `005f3164` | `g_CurrentPlayer` | confirmed | active side 0/1; logger `0047f590` prints it as `CurrentPlayer=%d` |
| `005f291c` | `g_CurrentTurn` | confirmed | turn counter; logger prints `CurrentTurn=%d` |
| `005e0624` | `g_TurnScheduleIndex` | probable | turn-schedule slot; `(idx+1) % g_NumTurns`; indexes turn-time table `&g_TurnTimeTable (007d0d10)` |
| `007d0cec` | `g_NumTurns` | probable | turn-time-table row count (loader-populated); rotation modulus |
| `00518338` | `g_ModemGameActive` | probable | gates the play-mode packet pump (see below) |
| `004ec244` | `g_ScenarioLoaded` | tentative | set on "New Scenario"; gates in-battle commands |
| `004ec248` | `g_EditorMode` | tentative | scenario-editor mode (menu 0x66↔0x67 swap) |
| `005f3de4` | `g_LocalPlayerSide` | tentative | local human's side; `== g_CurrentPlayer` is the "my turn" test |

`DAT_005e069c` (main-loop quit / game-over flag) is documented by the skeleton
lane and left with that lane; state code reads it as "battle over" (e.g. the
`DAT_005e069c!=0 && g_LocalPlayerSide (005f3de4)==g_CurrentPlayer (005f3164)` guards in the turn-advance).

clusters.md also listed five assert-derived config globals to place. Their
disposition: **CurrentPlayer** is rowed here as `g_CurrentPlayer` (`005f3164`);
**gNumUnits** is already rowed by the loader lane as `g_NumUnits` (`007d0bd8`,
`globals.d/loader.tsv`) and **NumOfUnitsOnBoard** is the same on-board unit count
(loader-owned, not re-rowed); **NumOfCampaigns** (referenced by
`loader_ReadDataDat` building `campaign_battle_info`) and
**current_battle_of_campaign** (campaign-progress counter, assert at `00480210`
in the PLAY09 span) are campaign-progress state — left to the **campaign/save
lane (Task 18)** and not rowed here.

### Skeleton candidate globals — triage (not game state)

The skeleton lane handed this lane 14 candidate state globals. Only
`DAT_005e069c` (above) is game-adjacent; the other 13 are Win32 main-loop /
window plumbing, verified below and **not rowed** in `globals.d/state.tsv`
(they stay with the skeleton lane). Each was re-checked in the decomp, not
copied from skeleton.md:

| addr | what it is | why it is plumbing, not game state |
|---|---|---|
| `004f2f54` | play-mode / packet reentrancy counter | inc/dec around net_PumpModemPackets (004580d0)/004581f0/00456930/0047d490 (values 0/1/2, `+ -1`); a call-depth guard, not a phase |
| `004ede80` | pending deferred scroll direction (0=none, 1..8) | reset each main-loop iteration, consumed by `main_PostDeferredScrollKey`; input/scroll plumbing |
| `005f417c` | top-level frame HWND | `CreateWindowExA("Civil War Generals II")` in main_CreateMainWindow |
| `005f4ec4` | map / gameplay child HWND | scroll-key + mouse target (skeleton); a window handle |
| `005e1750` | shared modeless-dialog HWND ("hModeless") | `CreateDialogParamA` (templates 0x7e/0x8d/0x9b/0x9e/0x82); ui/skeleton handle |
| `005f4e9c` | hInstance | set from WinMain param, used in Create*/LoadAcceleratorsA |
| `005f4158` | hInstance copy | set from init/registration param; same handle, second slot |
| `005f4d6c` | HACCEL accelerator table | `LoadAcceleratorsA(hInst, 0x6b)` |
| `005f44f0` | chat-active / accelerator-disable flag (0/1) | ui lane's chat routing; toggles accelerators, not phase |
| `005f44d4` | MyMsgBox HWND used as the idle-tick gate | assigned a `CreateWindowExA(MyMsgBoxWindowClass)` handle; `main_IdleTick` gates optional work on it being non-null (a modal-active gate, not a state value) |
| `005e05dc` | WM_PAINT suppression flag (0/1) | set while an offscreen composite is in progress; render plumbing |
| `005f3e14` | last mouse X (map coords) | `lParam & 0xffff` / `point.x` from WM_MOUSE*; input cache |
| `005f3e18` | last mouse Y (map coords) | `lParam >> 0x10` / `point.y` from WM_MOUSE*; input cache |

## Transition graph

```
  state_ResetGameState (00419af0)   g_CurrentPhase = -1  (new game / reset)
        │
        ▼
  state_ChangePhase (0043cce0)  ◄──────────────── 39 call sites (Task 22
        │   the phase-transition hub:            callgraph recount; was "~38")
        ├─ state_ExitPhase (0043cf70)          tear down old phase resources
        ├─ g_CurrentPhase = new                (also written at 0043ce90)
        ├─ audio_PlayMusicId(set) (004aff50)        install phase's mouse-click areas
        └─ state_ActivatePhaseScreen (0043ce90)
                 ├─ ui_RegisterUiWindows (00440270, ui lane)
                 ├─ state_BuildPhaseControls (0043d060)   per-phase click regions + rects
                 └─ FUN_0043ffe0 / FUN_0043fec0            per-phase setup helpers

  TURN ADVANCE (0x3a0 ⇄ 0x3a1, rotate side, bump turn, reload map, → state_ChangePhase)
     state_AdvanceTurnLocal    (004c4050)   local/hotseat: side 0/1, idx % 0x1d
     state_AdvanceTurnCampaign (004bf710)   campaign/net:  side from g_ScenFirstPlayer (004ec188), idx % g_NumTurns
```

**ADDED (Stage 6 Task 2) — end-turn is order-queue-dispatched, not a direct
call.** The player-facing END TURN button (TurnDisplay strip hit-area
`0x367`) does not call `state_AdvanceTurnLocal` directly when a scenario is
loaded — it builds and submits a `'T'`-tagged command
(`input_ApplyEndTurnCommand`, `0044d0e0`) through the same order-queue
pipeline every other player action uses (`re/notes/orders.md` §1/§7), which
itself calls `state_AdvanceTurnCampaign(-1)`. `state_AdvanceTurnLocal` is
reached directly only from the editor/no-scenario fallback. This doesn't
change the turn-advance machinery documented above, only where the
player-triggered entry point sits in the order-dispatch lane.

**ADDED (Stage 6 Task 2) — half-start/half-end internals traced.** Full
detail (previously untraced: fired/MP resets, reinforcement entry-hex
selection + stacking-overflow deferral, the arrival modal, the exact
turn-counter-increment/day-night-flip site) now lives in
`re/notes/orders.md` §4a-4c. Summary for cross-reference: the turn-counter
bump and the `g_TurnScheduleIndex` (day/night) rotation are the SAME
statement pair inside `state_AdvanceTurnLocal`'s `0x3a1→0x3a0` branch —
confirming the plan's empirical "increments when the FIRST player's half
begins" pin at the code level, and showing the day→night flip is passive
(no dedicated reload trigger; consumers just read the rotated index next
time they run). `state_StartSideHalf` (`0042af70`)/`state_EndSideHalf`
(`0042b570`) are the two half-boundary hooks `state_AdvanceTurnLocal` calls;
both place due reinforcements (`state_PlaceDueReinforcements`, `00446ae0`,
PLAY06.C) via a per-side "reinforcement area" table, one modal-enabled pass
for the incoming side and one silent pass for the outgoing side.

`g_CurrentPhase` is written at exactly nine sites (all `g_CurrentPhase (005f3dc0) = …`
assignments in the export): the two setters inside the phase hub (`0043cce0`,
`0043ce90`), the two turn-advance functions (`004c4050`, `004bf710`), the reset
(`00419af0` → -1), and four module-local direct sets that push a specific
screen — `00459a10` (→ `0x3d7`, then a computed value), `0040bfa0` (→
`0x3a0`/`0x3a1`), `loader_ReadNscScenario` (`00405080` → `0x3a1` on scenario
load), and `004057a0` (→ `0x3a1`). All the rest of the ~100 referencers only
**read** it to branch.

## Turn / phase dispatch — how a state acts

Two dispatch surfaces drive the machine forward:

1. **Menu commands** → `state_ProcessMenuCommand` (`004d03b0`, PROCMAIN.C). The
   frame window's `WM_COMMAND` handler, `switch(0x9c41..0x9cf2)` gated on the
   `g_CurrentPhase` range. Routes to save/load, end-turn, the editor toggle
   (`0x9cb9` swaps menu `0x66`↔`0x67`), and opens the modal/modeless dialogs
   (`0x67`/`0x83`/`0xa1`/`0x8d`/`0x9b`/`0xbe`/`0x94` — matches the ui lane's
   dialog registration table, all "opened from PROCMAIN 004d03b0").
2. **Unit processing** → `state_PlayModeSelectUnit` (`004b6cd0`, PLAYMODE.C).
   Picks the next unit into `DAT_005e1730` (interactive `FUN_0042b280` when
   `g_ScenarioLoaded==0`, else the move-order queue `FUN_0044a3e0`); when no
   units remain it invokes the turn-advance.

### The play-mode loop is the network pump, not the local tick

`main_IdleTick` (`004d2e70`, skeleton) fans out to `net_IdleNetPump (004581f0)`, which runs
`net_PumpModemPackets (004580d0)` ("In play_mode loop", `004f349c`) **only when
`g_ModemGameActive` (`00518338`) is set**. That loop drains modem packets
via `net_ReceiveModemPacket (0047d860)`/`00456930` (the packet-type dispatcher, `Packet Type of %d
received`). So the play-mode loop is the **modem turn-sync pump** (net-adjacent),
not the single-player per-frame tick. Local single-player advances entirely
through menu commands and mouse clicks, not through this loop. `net_DispatchModemMessage (00456930)`
and the `004580d0`/`004581f0` wrappers are left **un-rowed** here — they belong
to the (currently unowned) `net` cluster; flagged for whoever takes `net`.

This **supersedes skeleton.md's "hook to follow for the game-tick /
turn-processing subsystem" framing** of the `main_IdleTick` fan-out (a
supersession pointer was added at that spot in skeleton.md).

### The rest of the main_IdleTick fan-out (disposition)

`main_IdleTick` (`004d2e70`) calls five branches; none is the local state tick.
Each was read enough to place it and its owning lane. Only `net_IdleNetPump (004581f0)` is
state-adjacent (the net pump above); the rest are input/render/ai and are left
to those lanes (notes-only, not rowed here):

| branch | what it does | owning lane |
|---|---|---|
| `net_IdleNetPump (004581f0)` | net packet pump (runs `net_PumpModemPackets (004580d0)` when `g_ModemGameActive`) | net (unowned) |
| `input_EdgeScrollTick (004d2eb0)` | edge-scroll + cursor: `GetCursorPos`, screen-edge hit sets the deferred scroll dir `DAT_004ede80`, swaps cursor (`SetCursor`/`LoadCursorA`). ui.md's "the idle tick" reference is this function — reconciled: it is the input-lane edge-scroll/cursor updater, not a game-state tick | input (Task 16) |
| `FUN_004480c0` | one-liner: posts app message `0x505` carrying the cached mouse pos `DAT_005f3e14`/`DAT_005f3e18` — a per-frame hover / repaint-under-cursor notify | render/ui |
| `ai_ProcessTurn (004c0a20)` | AI turn processing: gated `DAT_005f44d4==0` (no modal box); when autoplay (`g_AiAutoPlay (005f4e58)`) runs the AI brain `ai_GetNextOrder (004c0ab0)` + apply (`ai_ExecuteOrder (004c0be0)`/`004c1fe0`/`004c22c0`). clusters.md places it in Ai.c | ai (Task 15) |
| `input_ProcessCommandQueue (0044bd20)` | unit-selection / mouse-interaction processing (unitsel.c region `0044a790`+); gated `DAT_005f44d4==0` alongside the AI branch | input (Task 16) |

The `DAT_005f44d4==0` gate on the last pair means AI + unit-interaction run only
while **no modal message box is up** (`DAT_005f44d4` is the MyMsgBox HWND, null
when none) — the refinement recorded in the skeleton-globals triage above.

## The 19 head functions — after-action battle report writer

The head module `00401000`–`0040204f` (source path stripped, no `__FILE__`
assert) is the **after-action / battle report writer**, confirmed by its string
set. Named entries:

| addr | name | role |
|---|---|---|
| `00401c40` | `state_FormatBattleReport` | builds the report text: Battles Fought / Victory Level, per-battle losses, CONFEDERATE/UNION LOSSES (Killed/Wounded), Confederate/Union Victory Points (from `DAT_004ed170`–`17c`, `180`/`184`) |
| `004019b0` | `state_ShowBattleResultScreen` | win/defeat screen: `unonwin3.lbm`/`unondef3.lbm` via `sprite_DecodeImage`, then calls the formatter |
| `00401300` | `state_LoadHospitalScreen` | loads `hospital.lbm` (casualty screen); calls the file writer |
| `004013b0` | `state_WriteReportFile` | filename `%s%d.txt`; writes the report file |
| `004015f0` | `state_ShowAfterActionReport` | top-level driver; calls the result screen + `00401910` |
| `00401000` | `state_BuildCasualtyReport` | tentative top-level entry; tabulates casualty/VP data |

The remaining 13 head functions are tag-only `state` (report helpers). The two
top-level entries (`00401000`, `004015f0`) have **no direct call edge** in the
callgraph — the report is reached through a phase click-area callback (function
pointer), consistent with it being a phase/menu-triggered screen rather than a
called subroutine.

## State-cluster modules (tag-only placement)

Positively placed by their `D:\gbcw\...\<MODULE>.C` source-path asserts and
tagged `state` (interiors not individually characterized):

| module | seed | asserted fns | role |
|---|---|---|---|
| PHASECHG.C | `0043d060` | `0043d060`,`0043fec0`,`0043ffe0` | phase transitions (hub named above) |
| PROCMAIN.C | `004d03b0` | `004d03b0`,`004d2700` | per-frame processing / command dispatch |
| PLAYMODE.C | `004b6cd0` | `004b6cd0`,`004b7120` | play-mode unit selection |
| PLAY02.C | `0042b280` | 7 fns | gameplay glue (CurrentUnit selection) |
| PLAY06.C | `00446f80` | 4 fns | gameplay glue (turn-time table reads) |
| PLAY09.C | `00480630` | 5 fns | gameplay glue |
| drlmove.c | `0045bd70` | 9 fns | unit movement execution |
| moveordr.c | `0044a3e0` | 1 fn | move-order queue |
| drlsupp.c | `004748d0` | 5 fns | supply state |
| newterr.c | `00412950` | 5 fns | terrain / map model |
| vpoints.c | `0045bb90` | 1 fn | victory points |
| Pc_battl.c | `004d6810` | 5 fns | battle-session state |

**Note — `00440270` is NOT state.** It sits in the PHASECHG address span but is
`ui_RegisterUiWindows` (ui lane, cross-module); left untouched.

**Reclassification.** Five functions were ui-lane module-span tags ("not
individually characterized") that this read shows are state-machine functions:
`0043cce0`/`0043ce90`/`0043cf70` (PHASECHG hub, ui had bucketed as CSPUI.c span),
`004bf710` (turn-advance, ui had PC_BBAR1.C span), and `00419af0` (reset, ui had
leadfind.c span). Their rows were moved from `ui.tsv` to `state.tsv` with
evidence. The address-span buckets remain fine for the un-reclassified neighbors.

## Cross-lane notes / open questions

- **combat / ai:** `g_CurrentPlayer` (`005f3164`) is the "whose side" variable
  those lanes' `.player == CurrentPlayer` asserts test; `g_CurrentPhase`
  `0x3a0`/`0x3a1` is the phase they run inside. The turn-advance
  (`004c4050`/`004bf710`) is where a side hands off — combat resolution and AI
  moves happen between advances.
- **net:** the `004580d0`/`004581f0`/`00456930` play-mode packet pump
  and `g_ModemGameActive` gate belong to the net cluster; documented here, not
  rowed. (Owned in Task 18.5 — see [net.md](net.md): now
  `net_PumpModemPackets`/`net_IdleNetPump`/`net_DispatchModemMessage`, all
  rowed in net.tsv.)
- **render / Task 20:** `FUN_00484800` (hex→screen mapping, flagged by the
  render lane) was not needed to reconstruct the machine and is left to Task 20;
  the turn-advance's map reload path (`render_LoadHexTiles` /
  `render_LoadMainScreen`) is the state→render seam.
- The exact meaning of individual `0x3b*`/`0x3d*` phase screens (which specific
  summary/setup panel each is) needs the resource-table / ui cross-reference to
  pin; only their in-battle-vs-setup grouping is established here.
