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
pipeline every other player action uses (`re/notes/orders.md` §1/§5), which
itself calls `state_AdvanceTurnCampaign(-1)`. `state_AdvanceTurnLocal` is
reached directly only from the editor/no-scenario fallback. This doesn't
change the turn-advance machinery documented above, only where the
player-triggered entry point sits in the order-dispatch lane.

**ADDED (Stage 6 Task 2) — half-start/half-end internals traced.** Full
detail (previously untraced: fired/MP resets, reinforcement entry-hex
selection + stacking-overflow deferral, the arrival modal, the exact
turn-counter-increment/day-night-flip site) now lives in
`re/notes/orders.md` §5a-5c. Summary for cross-reference: the turn-counter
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

**CORRECTED (Stage 6 Task 4): `state_FormatBattleReport`/`state_WriteReportFile`
are the CAMPAIGN summary, not the per-battle casualty/endgame report.** Reading
both bodies directly (not just their names) shows `state_FormatBattleReport`
(`00401c40`) sprintfs a running "Battles Fought" list plus CAMPAIGN-cumulative
CONFEDERATE/UNION LOSSES and Victory Points (`g_CampaignKilledBySide`/
`g_CampaignWoundedBySide` `004ed170`/`178`, `g_CampaignVpBySide` `004ed180`) —
this is the multi-battle wrap-up screen, reached from `state_ShowBattleResultScreen`
(`004019b0`). `state_WriteReportFile` (`004013b0`) does not compute or write
casualty numbers at all despite its name: it builds the filename `"%s%d.txt"`
(campaign battle-name stem + `g_CampaignSideFlag`) and **READS** that
pre-existing text file line-by-line into a display buffer, then word-wraps it
for the casualty-report window's scrollable text panel — the SAME mechanism
`state_FormatBattleReport`'s own campaign text uses downstream (both funnel
through the shared word-wrap engine `FUN_004d63b0`). The single-battle
casualty/endgame report gameplay.md captured (`45-casualty-report.png`,
`59/60-endgame-report.png` — "Men Killed"/"Men Wounded"/.../"Turn %d of %d")
is a **third, separate text artifact** — see "Report writer" below.

## Battle end, victory grading, VP accrual, and the report writer (Stage 6 Task 4)

Ghidra/notes-only pass; ground truth cross-checked against gameplay.md §9/§11
(VP accrual, battle end) throughout. No engine code touched.

### End-check lane

Two independent army-collapse/turn-limit checkers exist, one per turn-advance
path (state.md's existing transition graph):

- **`state_CheckBattleEnd` (`004c0750`, already named/rowed pre-Stage-6, Task
  19) gates `state_AdvanceTurnCampaign` (`004bf710`)** — the path the
  player-facing END TURN command actually reaches (orders.md §5:
  `input_ApplyEndTurnCommand` → `state_AdvanceTurnCampaign(-1)`, NOT
  `state_AdvanceTurnLocal` — that function is reached directly only from the
  editor/no-scenario fallback). This is **the** end-check for Stage 6's
  hotseat scope. Tests, in order:
  1. `state_CheckSideHasLivingUnits(g_CurrentPlayer, 1)` (`004c08b0`) — does
     the **current player's own side** still have a living roster unit
     (status field ≠ 3, the removed/eliminated sentinel)? If not: battle over.
  2. `state_CheckSideHasLivingUnits(g_CurrentPlayer, 0)` — does the
     **opposing side** still have a living unit? If not: battle over.
  3. Only if BOTH sides still have units: on the SECOND half of a full turn
     (`g_IsSecondHalfOfTurn` `005f4958` == 1) AND `g_CurrentPhase != 0x3b1`,
     compare `g_CurrentTurn` against `ui_ComputeTotalTurns()` (`00470410`,
     already pinned by `docs/formats/scf.md`: `(ltime−ftime) + daySpan ×
     g_NumTurns + 1`, the scenario's own `.SCF` first/last-turn-time span —
     this is the `battleTurnCount` quantity the plan asked "who consumes").
     Turn limit not yet reached → NOT over.
  4. Any of the above firing → `state_EndBattleAndAdvancePhase` (`004c0800`):
     resets `g_CurrentPlayer`/AI-autoplay, rebuilds chrome, and (for
     standalone/non-campaign battles, `g_IsCampaignGame==0`) calls
     `state_ChangePhase(0x3d7)` unconditionally — the SAME landing phase
     `campaign_FinishBattle` (`00458d30`) uses for campaign battles. Campaign
     battles get an extra save-before-continuing confirm first (`FUN_00483e50`)
     that can short-circuit the phase change to post a Save-As command instead.
  - **What does NOT exist**: no VP-threshold/VP-sudden-death early-out
    anywhere in this chain — the only conditions that end a battle are
    all-units-eliminated (either side) and the turn limit. Explicitly
    confirmed absent, not merely unfound.
- **`state_AdvanceTurnLocal` (`004c4050`) has its OWN, simpler, parallel
  check** — `state_CheckOnBoardSideEliminated` (`004c4800`), the same
  (side, mode) elimination test but over the ON-BOARD combat table
  (`g_UnitBattleData`/`g_NumUnitsOnBoard`) instead of the full roster, called
  unconditionally after every half-turn phase flip; nonzero fires
  `campaign_FinishBattle` directly. It has **NO turn-limit check of its own**
  — relevant only to the editor/no-scenario fallback, not normal hotseat play.
  A safety-net re-check, `state_SafetyNetBattleEndRecheck` (`0042b030`),
  guards against re-entering `state_AdvanceTurnLocal`'s loop after the battle
  should already have ended.

**"New" (File menu) abort path — confirmed no report on abort.** Traced
`state_ProcessMenuCommand`'s (`004d03b0`) case `0x9c47` (File → New) directly:
shows a confirm dialog (`FUN_00483e50` — the string is now pinned by the T15
live oracle to **id 214** "Do you wish to abort the game in progress?", NOT id
213 "…the current game?"; see the T15-BACKLOG RESOLVED entry below); on Yes,
resets several
globals (`g_CurrentPlayer=0`, network-message cleanup, editor-mode toggle if
active) and sets `g_GameType=6` before calling `state_ChangePhase()` — this
path never touches `state_CheckBattleEnd`/`state_EndBattleAndAdvancePhase`,
confirming gameplay.md's observed "no ending screen, no after-action report
on abort" at the code level, not just empirically.

### Victory evaluation + VP accrual

**Grading label family (from strings.txt, resource-string mechanism — see the
"String-cache correction" note below):** two DISTINCT label sets exist, in two
separate STRINGTABLE bundles:
- Bundle ids 233–~240 (near `"Victory Points"` id 230): `"A Draw"`, `"Draw"`,
  `"Tactical Victory"`, `"Minor Victory"`, `"Strategic Victory"`, `"Major
  Victory"`, template `"A %s for the Confederate player"`/`"A %s for the
  Union player"`.
- Bundle ids 677/678/686/687: `"Minor Defeat"`, `"Major Defeat"`, template
  `"The Confederacy has suffered a %s"`/`"The Union has suffered a %s"` — the
  EXACT family gameplay.md's live capture pinned ("The Confederacy has
  suffered a Major Defeat", §11).
  The two sentence templates plausibly key off which HALF of a shared
  win↔lose tier scale the result lands in (positive outcome → "A %s for the
  ... player" + a Victory-tier label; negative outcome → "The ... has
  suffered a %s" + a Defeat-tier label; a neutral "Draw" in between) — not
  instruction-confirmed as one unified selector this pass (bounded).

**The grading FORMULA, code-exact, two implementations found:**
- **`campaign_ComputeBattleOutcome`** (`00430da0`, already named/rowed
  pre-Stage-6, Task 19): `ratio = g_BattleVpBySide / g_BattleVpTotal` (both
  clamped to a floor of 1) → 1..5 tier via four thresholds
  (`_DAT_004ea0e0`/`e8`/`f0`/`f8`), THEN a ±1 early-finish adjustment (finish
  with turns to spare → bump tier up or down by one depending on an
  unread condition, clamped [1,5]) — this is the per-single-battle grading
  formula, run regardless of `g_IsCampaignGame` (only the campaign-total
  ACCUMULATION step at the end is campaign-gated). Its own row already had
  most of this; Stage 6 Task 4 adds the connection to `g_BattleVpBySide`'s
  WRITER (below) and to the report rows.
- **`state_ShowBattleResultScreen`** (`004019b0`) independently implements
  the SAME 5-tier shape over a DIFFERENT input pair (`DAT_007d235c[]` summed
  / `DAT_007d0fd0`, campaign-cumulative) against a DIFFERENT threshold-constant
  set (`_DAT_004ea000`/`008`/`010`/`018`) — selects the win/defeat backdrop
  (`unonwin3.lbm`/`unondef3.lbm` for campaign; a non-campaign-specific
  filename pair for standalone battles) and writes `g_BattleOutcome`
  (`004ed164`, already confirmed). Two grading passes exist; they were not
  found to be unified into one shared formula this pass.

  **Porting ruling for Task 12**: port `campaign_ComputeBattleOutcome`'s
  ratio+tier+adjust arithmetic as THE outcome grading. `state_ShowBattleResultScreen`'s
  parallel 5-tier implementation only selects win/defeat backdrop art from
  campaign-cumulative inputs — a consumer, not a second grading formula to
  replicate.

**IMPLEMENTED (Stage 6 Task 12) — `rules/turn.h`'s `computeBattleGrade`,
with three corrections to the pin above:**

1. **The denominator is the ENEMY side's VP, NOT a separate total.** The
   grading-formula line above reads `ratio = g_BattleVpBySide /
   g_BattleVpTotal`, and `globals.d/campaign.tsv`'s `007d0fb4` row calls that
   dword `g_BattleVpTotal` ("a per-scenario total-VP-available constant... never
   seen incremented"). Reading `campaign_ComputeBattleOutcome` (`00430da0`) in
   full corrects both: `007d0fb4` is `g_BattleVpBySide[1]` (the Union slot, +4
   from the Confederate `007d0fb0`). Proof: (a) the function's campaign-
   accumulation loop iterates offsets 0 AND 4 of `g_BattleVpBySide`, adding
   BOTH into `g_CampaignVpBySide`'s two per-side slots — treating `007d0fb4` as
   Union's accrued VP; (b) `input_ApplyOrgCaptureCommand` (`0044cfa0`) DOES
   increment `g_BattleVpBySide[side]`, i.e. `007d0fb4` for a Union capture, so
   "never seen incremented" simply missed that writer; (c) decisively, the four
   raw-PE thresholds are `4.0`/`2.0`/`0.5`/`0.25` — the two `>1` values are
   unreachable for an own/TOTAL share (which is bounded [0,1]) and only make
   sense as an own/ENEMY ratio symmetric about 1. So the grade is
   `own_side_VP / enemy_side_VP`. `campaign.tsv`'s `g_BattleVpTotal` row is
   stale; flagged for a future annotation pass.

2. **The four thresholds, raw-PE-verified** (scratch PE-header parser over
   `gamefiles/WIN95/Cwg2.exe`, RVA→file-offset, 8-byte LE double — the same
   method as combat.md's Task 9 audit): `_DAT_004ea0e0` = **4.0**
   (`00 00 00 00 00 00 10 40`), `_DAT_004ea0e8` = **2.0**
   (`…00 40`), `_DAT_004ea0f0` = **0.5** (`…e0 3f`), `_DAT_004ea0f8` = **0.25**
   (`…d0 3f`). Boundary operators (read off the `<=`/`<` mix): tier 1 = ratio
   `> 4.0`; tier 2 = `> 2.0`; tier 3 (draw) = `[0.5, 2.0]` inclusive; tier 4 =
   `[0.25, 0.5)`; tier 5 = `< 0.25`. The two supply-scale constants the ±1
   branch also loads: `_DAT_004ea100` = **1.25** (`…f4 3f`), `_DAT_004ea108` =
   **0.75** (`…e8 3f`).

3. **The ±1 early-finish DIRECTION — PINNED (Stage 43, #211/#212; `re/export/stage43-evidence/pins-early-finish.md`).**
   The nudge fires only when `g_CurrentTurn < ui_ComputeTotalTurns() - 1` (an early finish) and moves the tier one
   step, clamped [1,5]. Its direction is `00475680(0)` (`430e94 push 0`) first, then `00475680(1)` (`430ea1 push 1`):
   side 0 is favoured if it has any record, else side 1, else neither. `00475680(s)` (bytes `475680..4756b5`) scans
   `g_UnitDataTable` `7d0fc0` up to `g_NumUnits` `7d0bd8`, stride 0xf8, for `+0xb4 == s`, with no status filter. It
   equals `!004c08b0(s, 1)`, because `+0xac == 3` is never stored. The only live entry to 0x3d7 is an elimination or
   the turn limit, so on an early end the favoured side is the survivor; when both rosters are empty there is no nudge.
   The same branch scales the per-side **Weapon Cost Captured** pair `7d0fa8`/`7d0fac` (the Armory's money, not
   Supply Captured, which is `7d0fa0`/`7d0fa4`) by `roundHalfAway` (`00475250`) of ×1.25 for the favoured side and
   ×0.75 for the other. This is not campaign-gated. The tail then adds the leftover supply pool
   `[0x4ec194]`/`[0x4ec198]`, unscaled. The in-battle writer is `00494750`'s weapon arm
   (`re/export/stage42-evidence/pins-armory-logic.md` §1.1–§1.3; ported in Stage 42, `settleCapturedWeapons`).

**VP accrual mechanism — CORRECTED (Stage 38, #108; `re/export/stage38-evidence/pins-vp.md` §2-§4).** The
Task 12 reading ("capture-driven, no per-turn passive tick") was wrong. `0045a8a0(side)` runs once per half for the
ending side, inside `004bf710` after its `004c0070` arrivals and before the flip and `state_CheckBattleEnd` (call
`4bf7bf`, behind `[0x4ed160] == 0`, so never at load). It walks every non-supply cell column-major, runs the drift
`0045a960` (day halves only: grow the owner's slot by `min(5, ceil(v × VP_hold))` with an enemy within 5, else both
slots −1), then adds the owner's post-drift `list8[side]` to `[0x7d0fb0]` (grade), `[0x4ec1a4]` (`.SCF` `VP=`) and
`[0x7d0fb8]` (pts_from_VPs). Both totals start at the `.SCF` `VP=` seed. The move path awards nothing (pins-vp.md
§6.1, #76). Port: `rules/vp_accrual.h`, `TurnController::closeHalf`.

**VP-flag polarity — RESOLVED at the WRITER (Task 12).** The Stage 5 dual
reading (map_renderer.cpp's round-1 caveat) is settled: the ownership WRITER
`state_ExecuteMoveOrder` (`0045c1e0`) stores the occupying unit's `.side`
(0/1) into the hex ownership slot on every occupied hex, so the flag is drawn
in the OWNING side's colors once captured (matches the oracle). The
`render_DrawHexGridOverlay` (`00451ea0`) `& 0x30 == 0` "clear/neutral"
condition gates a SEPARATE neutral-objective reticle overlay, not this
owned-side flag — no contradiction. map_renderer.cpp's comment updated to the
single confirmed reading.

**End-check ORDER — ported verbatim (Task 12), `rules/turn.h`'s
`TurnController::checkBattleEnd`.** Confirmed by reading `state_CheckBattleEnd`
(`004c0750`) + `state_CheckSideHasLivingUnits` (`004c08b0`) directly: (1) own
side (`g_CurrentPlayer`, mode 1) eliminated → over, enemy wins; (2) enemy
(mode 0) eliminated → over, current side wins; (3) turn limit — `g_IsSecondHalf
OfTurn == 1` (the port: `currentSide == 1`, Confederate opens) AND
`ui_ComputeTotalTurns() == g_CurrentTurn` EXACTLY (the original early-out is
`!=` → not-over) AND `g_CurrentPhase != 0x3b1` → over, VP-graded. "living" =
`status != 3` (the port: `men > 0`, since combat sets `men=0` and never
erases). **NO VP-threshold/sudden-death early-out** anywhere — a VP lead never
ends a battle; the port asserts this negatively.

**Per-turn VP accrual + the TWO distinct report quantities — resolved via the
org/HQ-hex-capture writer, `input_ApplyOrgCaptureCommand` (`0044cfa0`, the
`'E'` command tag orders.md §1 already named but left "not fully
disambiguated").** Reading its body: on entering a hex carrying an org
marker (orders.md's own established `'E'`-tag trigger), it reads a per-side
VP-value pair straight out of the hex's `.MHX` data —
`g_MapHexGrid[hex].unk_0x30 + side*4 + 0x10` — which is exactly the runtime
slot the loader (`loader_ReadMhxHexGrid` `00413d10` case 8) fills from
**`.MHX` field 8** (`list8`, `docs/formats/mhx.md`) at scenario load. This
value is added to BOTH `g_VpHexValueBySide[side]` (`004ec1a4`) and
`g_BattleVpBySide[side]` (`007d0fb0`) in the same two lines. **This resolves
`mhx.md`'s field-8 "signed percentage-style terrain modifier" hypothesis as
WRONG** — the values are per-side VP POINT AWARDS for capturing that specific
hex (99.6% zero; a corpus cross-check against field 10's org-id occupancy
list found ~50% direct overlap on the nonzero rows — real enrichment over
field 10's own ~1.8% baseline, but not a clean one-to-one identity with
"org-marker hex"), not a terrain percentage. [SUPERSEDED (Stage 38): see the corrected VP accrual paragraph and the report table below.] Working hypothesis for the
plan's "two distinct
quantities" ask (not consumer-confirmed against the report-row PAINTER this
pass, since that painter wasn't located — see "Report writer" below):
`g_VpHexValueBySide` = **"Value of Controlled Victory Hexes"** (mid-battle,
current holding — the accumulator most directly named "controlled") and
`g_BattleVpBySide` = **"Victory Points"** / **"Victory Points from Victory
Hexes"** (accrued total — the SAME accumulator `campaign_ComputeBattleOutcome`
grades on). **No separate PER-TURN passive accrual mechanism was located**
(a recurring award for hexes already held, independent of a fresh capture
event) — the leading hypothesis is that gameplay.md's "Victory Points changes
turn to turn on its own" observation is fully explained by NEW org/HQ-hex
captures landing on different turns as the battle progresses, without a
second mechanism; not proven, flagged for Task 12's implementation to
re-derive if exactness matters. Combat.md's own "Morale/VPs" coupled
accumulator (CR 0x1a/0x1b, `_DAT_005f4e74`/`78` scaled by `DAT_004ee83c`/`840`
percent) is a THIRD, independent VP-adjacent accumulator (combat-morale-linked,
not hex-capture-linked) — three VP-touching mechanisms coexist, not one.

**VP hex ownership writer (closes Stage 5's polarity conflict):** already
pinned by orders.md §3 — `state_ExecuteMoveOrder` (`0045c1e0`) writes
`g_MapHexGrid[hex].unk_0x30+0xc = unit.side` unconditionally on every hex a
unit steps into, immediately, no message (matches gameplay.md §9's live
observation exactly). Stage 6 Task 4 adds the LOADER-SIDE half: this is the
SAME slot **`.MHX` field 7** seeds at scenario load (0–2, 3 distinct values —
a plausible neutral/side-A/side-B tri-state authoring value collapsing to the
runtime 0/1 domain once occupied). See `docs/formats/mhx.md`'s field 6/7/8
corrections for the full struct-slot picture (field 6 = elevation, a
by-product finding while tracing this struct's neighbors).

### Report writer + screens

**Structural finding: the mid-battle casualty report and the endgame report
are NOT one shared field-by-field builder — they share a lower-level TEXT
PANEL mechanism, but the actual 10-row content comes from a pre-written text
file whose writer was not located this pass.**

- **Mid-battle casualty report**: `state_LoadHospitalScreen` (`00401300`)
  loads `"hospital.lbm"` (verbatim strings.txt, sole real caller — the
  literal art behind gameplay.md's "sepia photo-montage backdrop"), then
  calls `state_WriteReportFile` (`004013b0`) which — despite its name —
  READS a pre-existing `"%s%d.txt"` file (campaign battle-name stem +
  `g_CampaignSideFlag`) into a display buffer and word-wraps it
  (`FUN_004d63b0`) for a scrollable text panel drawn every `WM_PAINT`
  (`FUN_00401560`). Its own WndProc, `state_BuildCasualtyReport` (`00401000`),
  handles scroll-button clicks (`FUN_004012d0`/`004012e0`, up/down) and a
  two-branch OK/done command (`param_3==3`): one branch checks a flag
  (`DAT_004fe538`) and either transitions `state_ChangePhase(0x3da)` or calls
  a generic close helper (`FUN_004ddd40`) — the mechanism behind the
  two-stage dismissal pattern this stage's live captures observed elsewhere.
- **Endgame report**: `state_ShowBattleResultScreen` (`004019b0`) decodes the
  win/defeat/draw backdrop per the grading tier (above), then calls a
  DIFFERENT inner builder (`FUN_00401c10`) → `state_FormatBattleReport`
  (`00401c40`) — but per the correction above, THIS is the CAMPAIGN
  multi-battle summary text, not the per-battle 10-row report gameplay.md
  captured. The genuinely single-battle endgame report's own field-by-field
  text (the "Men Killed"/"Turn %d of %d" content) was not traced to a
  specific writer function this pass — **BOUNDED DEAD END**, see below.
- **Confirmed SHARED layer**: both screens call the SAME generic UI-widget
  constructor, `state_BuildReportWidgetGroup` (`004d8b90`, widget-kind 5) —
  the casualty screen ALSO calls its sibling `state_BuildCasualtyPanelWidgetGroup`
  (`004d8830`, widget-kind 0) for a second control group. Each builds exactly
  TWO generic controls from a 10-dword-stride table, NOT the report's ten
  text rows (those are plain word-wrapped prose inside the text panel, not
  individually laid-out label/value widgets with their own rects/fonts —
  this **closes the plan's "layout rects/fonts per row" ask negatively**:
  there is no per-row rect table to pin, because the original doesn't lay
  the report out that way. The backdrop art + one shared text-panel rect +
  font is the entire "layout").

**Data-source table (row → accumulator), best evidence available without the
missing writer:**

| row | confidence | source |
|---|---|---|
| Men Killed / Men Wounded | CONFIRMED | combat.md's per-side battle totals, set 2 (`_DAT_005f413c`/`5e1754` Confed, `_DAT_005f4140`/`5e1758` Union) |
| Leaders Killed / Leaders Wounded | CORRECTED, Stage 6 Task 5 spec review — see note below | one combined tally CONFIRMED (`_DAT_005f416c`/`4174`); which report row (if either) it feeds is OPEN |
| Men Deserted | CONFIRMED | combat.md set 4, `_DAT_005e066c`/`0670` (`combat_DefenderDesertionCheck`) |
| Men Surrendered | CONFIRMED | combat.md set 3, `_DAT_005f4184`/`4188` (also catches eliminated-attacker strength) |
| Supply Captured / Weapon Cost Captured | CONFIRMED (Stages 42, 43) | `[0x7d0fa0]`/`[0x7d0fa8]` pairs. The in-battle writer of both is `00494750` (supply arm `4947a8`, weapon arm `494865`); `00430da0`'s tail scales the weapon pair on an early finish and adds the leftover pool (`re/export/stage42-evidence/pins-armory-logic.md` §1, `re/export/stage43-evidence/pins-supply.md`) |
| Value of Controlled Victory Hexes (mid-battle) | CONFIRMED (Stage 38) | `00430c70(side)`, a live scan of own non-supply VP hexes, not an accumulator (`004306e0` `4306ec..4306fd`; pins-vp.md §4.3) |
| Victory Points from Victory Hexes (endgame) | CONFIRMED (Stage 38) | `[0x7d0fb8]` pts_from_VPs, the held-hex accrual alone (`430a00..430a31`) |
| Victory Points (both reports) | CONFIRMED (Stage 38) | `g_BattleVpBySide` `[0x7d0fb0]` (`430a42..430a6a`), `campaign_ComputeBattleOutcome`'s grading input |
| Turn X of Y | CONFIRMED | `g_CurrentTurn` / `ui_ComputeTotalTurns()` — the same pair `state_CheckBattleEnd` grades on |
| Ending Time | NOT TRACED | presumably the `g_TurnScheduleIndex`-indexed `TURNTIME.TXT` row string (scf.md), not independently confirmed this pass |

**Leaders Killed/Wounded row — CORRECTED (Stage 6 Task 5 spec review,
2026-07-11).** The original entry above read both "Leaders Killed" and
"Leaders Wounded" as CONFIRMED against the same `_DAT_005f416c`/`4174`
pair; that overstated the evidence. A direct read of
`combat_CheckForAndReplaceLeader` (`00423ee0`) at this review shows
`_DAT_005f416c`/`4174` is **ONE combined per-side tally**, incremented
from BOTH the `<=0` (dead) and `1-40` (badly-wounded) health bands
(combat.md "Leader replacement") — the `41-60` (mortally-wounded, the
"replaced by his second-in-command" confirm-modal band) does NOT
increment it, and no second accumulator exists anywhere in that function.
So the tally itself is CONFIRMED, but WHICH report row it feeds — "Leaders
Killed" alone, "Leaders Wounded" alone, or a single row this port's report
screen should just label to match the data (rather than split into two
rows the original data can't actually support) — is OPEN, unchanged from
before this correction. `rules/battle_state.h`'s `LossTotals::leadersLost`
models the single combined tally directly; Task 13's report screen must
not invent a killed/wounded leader split when wiring this field. (The Men
Killed/Wounded split, `combat.md`'s "Killed-vs-wounded split" section, is
a separate, fully-confirmed, unrelated 6-way roll and is NOT affected by
this correction — Task 13's own test brief citing "the killed/wounded
split pin" refers to that formula, not the leader tally.)

**Music cues**: not re-verified this pass beyond gameplay.md's own live
observations (funeral music on casualty-report entry, sad music on the
endgame report) and `state_ShowBattleResultScreen`'s own tier-keyed
`audio_PlayMusicId` calls (id 8/9/10/0xb by tier, already read above).

**BOUNDED DEAD END — the single-battle report-content WRITER.** Extensive
search this pass (instruction-level scalar scan across all ~278k
instructions for the ten row-label string addresses; a data-xref scan for a
pointer-to-string table; tracing every function that touches the accumulator
globals above) did not surface the function that formats "Men Killed: 24"
etc. into the `"%s%d.txt"` file `state_WriteReportFile` reads back. **Key
finding that explains the dead end and should save the next pass real time:
these ten row-label strings (and the grading labels above) are Win32
STRINGTABLE resources loaded by numeric id, not raw string addresses embedded
in code** — see the "String-cache correction" note immediately below.
Whoever picks this up next should search by resource ID (`re/export-resources/string_*.txt`
already has the id→text map: "Men Killed"=223 in bundle 14,
"Supply Captured"=228/"Weapon Cost Captured"=229/"Turn %d of %d"=231/"Ending
Time : %s on %s"=232 in bundle 15, "Value of Controlled Victory Hexes"=650 in
bundle 41, "Victory Points from Victory Hexes"=666 in bundle 42) — trace the
string-id CACHE TABLE's consumers by id, not by address.

**String-cache correction (a genuine finding, not a guess): `0041a570` is not
simply noise.** Prior stages' CAUTION note (orders.md, combat.md) correctly
observed that string-address xrefs pointing at `0041a570` are unreliable
evidence for a specific caller, but the explanation offered (a "stale
auto-analysis artifact") undersells it. Verified this pass: `0041a570`'s sole
real callee, `FUN_0041cb10`, is the ONE non-CRT wrapper around the real Win32
`LoadStringA` anywhere in the binary (confirmed by reading its own
decompiled body directly — one real call site inside `FUN_0041cb10` plus the
import table's own data reference, no other caller). `0041a570` is therefore
a genuine, single, ~500+-case STARTUP STRING-CACHE LOADER — it calls
`FUN_0041cb10(resourceId, slot)` once per resource-string id, which does an
ORDINARY buffered `LoadStringA(hInstance, resourceId, &DAT_005f2950,
0x400)` (cchBufferMax=0x400 — **not** 0; no no-copy/raw-`.rsrc`-pointer
trick) into a shared scratch buffer, then `__strdup`s a heap copy into the
cache table `g_ResourceStringCache` (`005e0ab0`) at the given slot index.
Ghidra's own auto-string-detection SEPARATELY finds "string data" living at
the RESOURCE's own mapped address (e.g. `0081c4ba` "Men Killed") purely
because the `.rsrc` section is mapped into the program's address space and
contains recognizable text — not because any code dereferences that raw
address; every real consumer reads the CACHED HEAP COPY via
`g_ResourceStringCache[slot]` by slot index, which static address-based xref
search cannot trace back to the resource id. The original CAUTION still
stands as practical guidance; this is its mechanism.

### Menu bar tree + Command Tent

Moved to a new file, cross-linked here: [`menu.md`](menu.md) — the full PE
MENU-resource tree (labels/accelerators verbatim), the `state_ProcessMenuCommand`
handler map (grey conditions, targets), and the Command Tent (backdrop,
window class, phase gating, hotspot search trail).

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

## T15-BACKLOG (Stage 6 Task 13 — after-action report + Command Tent)

Grep marker `T15-BACKLOG`. Honest deferrals from Task 13 (report_screen.cpp /
command_tent_screen.cpp) — data sources that could NOT be pinned, rendered
faithfully rather than invented, for a future RE/fidelity pass to close:

- **Supply Captured / Weapon Cost Captured rows** [RESOLVED (Stages 42, 43): both are written by
  `00494750` in battle and settled by `00430da0`'s tail; see the data-source table.]
- **"Victory Points" grand-total row** [RESOLVED (Stage 38): it is `[0x7d0fb0]` (seed, accrual, exit, combat VP);
  the endgame hex row is `[0x7d0fb8]`, the accrual alone, so the two differ as in the captures.]
- **"Ending Time : %s on %s" (string id 232)** is OMITTED — its source is NOT
  TRACED (a `g_TurnScheduleIndex`-indexed TURNTIME.TXT row, unconfirmed). The
  port does not fabricate a timestamp.
- **Funeral / endgame music cue** is NOT wired. gameplay.md observes funeral
  music on the casualty report and sad music on the endgame report; the looping
  `MusicPlayer::play` seam exists, but the track filename is unpinned (only the
  tier-keyed music ids 8/9/10/0xb via `g_MusicDescTable`, runtime-loaded, no
  id→filename map; av.md's pinned event WAVs `casrpt`/`eog` are one-shot speech,
  and the port has no one-shot event-WAV player).
- **Endgame per-battle backdrop** uses the NO-SUFFIX win/lose/draw art
  (`REBDEF.LBM`/`UNONWIN.LBM`/`DRAW.LBM`/...). VERIFIED by decoding: the `*3`
  suffix family is the CAMPAIGN-summary art (bakes its own headline into the
  pixels — "THE CAMPAIGN HAS ENDED IN A DRAW"), so state.md's unonwin3/unondef3
  pin belongs to the campaign screen. The no-suffix clean scene matches
  gameplay.md §11 capture 59; WHICH suffix the original's per-battle report
  loads is still a BOUNDED DEAD END — Task 15 to reconcile against a live
  capture.
- **Report window wood-frame chrome** — DONE (Task 15 Batch B, F3). The bottom
  band is now a real `WoodStyle::drawPanel` wood frame (was a neutral dark
  placeholder), tall enough to seat the code-exact `done` button, which now
  draws through `WoodStyle::drawButtonFace` (raised gold face + dark label).
  Body/header/turn-line ink switched from cream/gold (224) to `WoodStyle::
  textColor(true)` (dark brown, target (39,23,0)) — matches capture 45's
  oracle-sampled report ink (~(63,30,10)). CORROBORATED by capture 60 (the
  painted endgame defeat report): its body text AND its "The Confederacy has
  suffered a Major Defeat" headline are both dark brown, no drop shadow, no
  backing panel — the original keeps them legible by placing the block over the
  LIGHT hazy region of the painting, not by re-inking. Eyeball-verified via
  `--casualty`/`--endgame --screenshot`: legible dark ink + wood band + gold
  done button.
  - **Block horizontal placement re-measured (review fix).** capture 45 AND
    capture 60 agree under a 40px grid: labels start x~172, Conf value column
    right-aligns ~405, Union ~462. The port's old 150/470/590 pushed labels left
    over the darker art and spread the columns too wide; now 172/405/462. Dual-
    corroborated (not one-frame over-fit); improves both, casualty match verified.
  - STILL OPEN (live oracle), NARROWED: `DRAW.LBM`-specific legibility. The dark
    ink + placement are oracle-correct, but the `DRAW.LBM` painting is dark
    across the whole center-left where the block sits (unlike capture 60's light
    hazy defeat scene and capture 45's light sepia), so on a DRAW the block reads
    low-contrast — verified via `--endgame --screenshot` (scenario grades to a
    draw). This is entangled with the already-open "endgame per-battle backdrop"
    suffix reconcile below: possibly the original uses a lighter draw backdrop,
    or handles the dark case differently. Pin the DRAW case in the live session;
    do NOT re-ink globally (that would regress the capture-45/60-verified light
    scenes).
  - **Endgame headline ink observation.** capture 60 draws the endgame headline
    in the SAME dark brown as the body (no shadow); the port still draws it
    cream+drop-shadow (a legibility hedge from Task 13, over the light haze).
    Not changed here (only capture 60 shows a painted-endgame headline, and the
    cream+shadow is safer on a dark DRAW scene) — flagged for the live session to
    confirm the treatment across all win/lose/draw variants.
  - **Report bottom-band recessed center panel** (a sunken inset field visible
    in capture 45's wood band, left of the done button) is NOT drawn — its exact
    rect isn't cleanly measurable from the letterboxed static capture. Low
    priority cosmetic; pin in the live oracle session if wanted.
- **Command Tent hotspot rects** — DONE (Task 15 Batch B, F4). Re-measured
  against capture 43 under a 40px game-coordinate grid overlay and tightened to
  each figure group; eyeball-verified by overlaying the new rects on capture 43.
  Values: return {20,62,230,278}, objectives {212,70,145,250}, casualty
  {300,15,130,290}, armory {428,150,212,198}. Still MEASURED (no code table
  exists — menu.md BOUNDED DEAD END), but now visibly aligned; overlaps resolve
  by hitTest's return>objectives>casualty>armory priority.
- **Command Tent backdrop** is `CCOMMAND.LBM`/`UCOMMAND.LBM` (side-keyed),
  which match capture 43 exactly; menu.md cites "cmdmap.lbm" from the decompile
  but that file is NOT in the shipped corpus (likely the figurine-overlay map,
  a separate asset). Recorded discrepancy.

### Task 14 provisional (battle menu bar — menu_bar.cpp / battle_screen.cpp)

Grep marker `T15-BACKLOG`. Same honest-deferral contract — greyed/provisional
rather than invented, for the live-oracle fidelity pass to close:

- **Reinforcements Report greyed.** menu.md pinned `0x9ca0` as a
  `state_ChangePhase()` to a report screen the port has NOT built (its target
  phase id was itself unresolved in Task 4). Correctly greyed + inert in the
  menu bar; wiring it needs both the phase-id pin AND a new
  ReinforcementsReport screen. Tracked deferral, not a silent drop.
- **RESOLVED (T15 live oracle).** Exit/New confirm-modal wording + routing,
  settled against screenshots of the original (owner at keyboard):
  - Both File→New and File→Exit show the SAME verbatim prompt: **"Do you wish
    to abort the game in progress?"** — string **id 214** (STRINGTABLE bundle
    `re/export-resources/string_14.txt`; `strings.txt` @ `0081c0ec`, xref
    `0041a570`). NOT id 213 ("…the current game?"). Buttons **No (left) / Yes
    (right)**. The invented wording is gone; `ConfirmModal` button order was
    flipped to match.
  - Yes routing DIVERGES: **File→New → MAIN MENU** (`requestPhase(MainMenu)`);
    **File→Exit → QUITS THE APPLICATION** (`ctx.quitRequested`, the same lane
    MainMenuScreen's Quit button/Escape use) — NOT `previousPhase()` for
    either. The old Exit→previousPhase bug is fixed + mutation-tested.
  - **NO victory-point-forfeit prompt** appears for File→Exit: string id 406
    ("…exit the board for %d victory points?") is a SEPARATE mid-battle
    board-exit flow, not this menu item. Candidate list 115/294/661/406 is
    retired.
  - Code: `battle_screen.cpp` dispatch switch + confirm handler;
    `confirm_modal.cpp` button order. Tests: `battle_screen_test.cpp` Task 15
    abort cases.
- **kHeight=18 and header padding** are eyeballed-close to the oracle
  (capture 30), not code-pinned — the real bar height is `GetSystemMetrics(
  SM_CYMENU)` (the `DAT_005f4de8` content shift), a Windows-runtime value.
  Fidelity-refine candidate.
- **Four template-`[CHECKED]` Display items** (Overview Map, Times Defended,
  Movement/LOF Grayout, Labels) render with no visible tick because they are
  greyed (their toggles are unimplemented). Cosmetic; closes when/if those
  display toggles are wired.
