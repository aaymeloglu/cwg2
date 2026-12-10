# CWG2 subsystem map — Stage 3 deliverable

The entry-point document for the decompilation map of `Cwg2.exe`. It
synthesizes the Stage 3 lane notes (`re/notes/*.md`) and the annotation DB
(`re/annotations/`) into one navigable picture: how the binary is organized,
where every subsystem lives, and what later stages (4 UI port, 5 engine port,
6 combat/determinism fidelity, 7 AI, 8 campaign) must build on or budget for.
Every claim is address-cited; addresses, identifiers, constants, and
paraphrase only — no decompiled bodies appear here or anywhere in the repo.

## 1. Overview

**The binary.** `gamefiles/WIN95/Cwg2.exe` — a 1.4 MB 32-bit x86 MSVC PE
(Visual Studio 98-era toolchain per FunctionID matches on the statically
linked CRT; see [rng.md](../../re/notes/rng.md)). Ghidra 12.1.2 auto-analysis
yields **2403 functions** (`re/functions.txt`, the pristine inventory). The
shipped debug `assert()` macros embed original `D:\gbcw\Game\<MODULE>.C`
source paths, which is what makes the map possible: the original **86-module
source layout** is recoverable from strings, modules occupy contiguous
address ranges, and the game/runtime boundary is the exact address
`004dde96` (first import thunk, `GetOpenFileNameA`) — everything from
`00402050` up to that boundary is game code in a named module span; below
`00402050` sits a 19-function head module (base `00401000`) with its source
path stripped (the after-action report writer, §3); and the 244-function
tail at/after `004dde96` is import thunks plus statically linked MSVC CRT
([clusters.md](../../re/notes/clusters.md)).

**The durable artifact** is the git-tracked annotation DB, not the Ghidra
project. As of Stage 3 close: **2403/2403 functions annotated (strict
coverage), 437 named, 155 labeled globals, 70 Ghidra comments**; function
confidence profile 372 `confirmed` / 438 `probable` / 1593 `tentative`
(counts computed from `re/annotations/functions.d/*.tsv` and
`globals.d/*.tsv` at commit time). Schema, lint/coverage commands, and the
lane procedure: [re/annotations/README.md](../../re/annotations/README.md).
To regenerate the annotated Ghidra project from scratch (pinned Ghidra
12.1.2, PyGhidra, address-stability caveats): [re/README.md](../../re/README.md).

**How to read this document.** Addresses are 8-hex-digit function or data
addresses from `re/functions.txt` / the annotation DB, or a data address
documented in the owning lane note when deliberately un-rowed (§8 lists the
categories left row-less and why). `LAB_xxxxxxxx`
addresses are Ghidra labels never promoted to functions — they are real code
(mostly window/dialog procedures) but are **absent from `re/functions.txt`**
and cannot carry DB rows; every LAB_ citation below carries that caveat.
Names follow `<subsystem>_<CamelCase>`; a name in the DB always has an
evidence string. Confidence hedges in the lane notes are preserved here —
where this doc says "probable" or "tentative", the underlying note says why.
Each section links into its lane notes for depth; this doc is written for a
reader who has not read them.

## 2. Entry & main loop

Source: [skeleton.md](../../re/notes/skeleton.md), refined by
[state.md](../../re/notes/state.md).

**Entry chain:** `crt_WinMainCRTStartup` `004e1270` (MSVC CRT startup) →
`main_WinMain` `00434740`. WinMain runs init — display-depth gate
`main_CheckDisplayMode` `00419770`, window creation `main_CreateMainWindow`
`00419810` (registers the top-level class "Civil War Generals II", wndproc
`LAB_004cfb20`, a label not a function), per-panel class registration
`main_RegisterWindowClasses` `00419de0`, `data.dat` open via
`loader_ReadDataDat` `0047f660`, intro movies `main_RunIntro` `004311d0` —
then enters the message pump.

**The pump is inline in WinMain** — a `PeekMessageA`-driven game loop, not a
blocking GetMessage pump and not a separate function. Quit flag `005e069c`;
messages route through `IsDialogMessageA` (shared modeless dialog `005e1750`)
and `TranslateAcceleratorA` before dispatch. On idle (no message) it calls
`main_IdleTick` `004d2e70`, which fans out five ways — **none of which is a
local game tick** (established in state.md, superseding skeleton.md's first
reading):

| branch | what it is | owner |
|---|---|---|
| `004581f0` `net_IdleNetPump` | modem packet pump; runs only when `g_ModemGameActive` `00518338` is set | net (§4) |
| `004d2eb0` `input_EdgeScrollTick` | screen-edge scroll + cursor swap | input |
| `004480c0` | one-liner hover/repaint notify (posts app message 0x505 with cached mouse pos) | render/ui |
| `004c0a20` `ai_ProcessTurn` | AI turn processing, gated `005f44d4 == 0` (no modal message box up) | ai (§6) |
| `0044bd20` `input_ProcessCommandQueue` | drains the command-record queue (the determinism seam, §7), same modal gate | input |

Local single-player play advances via menu/click-driven phase changes (§3),
not this fan-out.

**Window procedures.** The map/gameplay child window (class
"MainWindowClass") is `main_MainWindowProc` `0045eae0`: WM_PAINT (whose
redraw callee `0045f080` is an empty stub — painting happens through the
render present path, §4), WM_KEYDOWN scroll keys → `input_ScrollKeyToDir`
`00484660`, mouse messages → hit-test/click routing. **~14 registered window
classes have `LAB_` wndprocs Ghidra never promoted to functions** (frame
`LAB_004cfb20`, unit panels, button bars, message bar, command tent, turn
display, message boxes, `LAB_00404510` SmackerWinClass, …) — they remain
outside the annotatable set; the full class → LAB_ table is in
[ui.md](../../re/notes/ui.md) and skeleton.md, flagged as a known gap for any
future force-promotion pass.

## 3. Game-state machine

Source: [state.md](../../re/notes/state.md).

The machine is **one master enum plus companion flags**, not distributed
state: `g_CurrentPhase` `005f3dc0`, read across ~100 functions but **written
at exactly nine sites**. The original name is `CurrentPhase` (leaked by the
modem debug format string used at `0047d490`).

**Phase values** are 3-digit hex constants `0x3a0`–`0x3e4`, plus `8`
(network lobby/setup) and `-1` (uninitialized, set by `state_ResetGameState`
`00419af0`):

| value(s) | meaning |
|---|---|
| `0x3a0` / `0x3a1` | in-battle turn phase, side 0 / side 1 (side mapping 0 = Confederate is probable, not confirmed) |
| `0x3a2`–`0x3a3`, `0x3d3` | in-battle sub-modes (grouped by the range tests at `004b70b0`/`004b7120`) |
| `0x3b1`, `0x3b3`–`0x3b6` | in-battle view/overlay modes |
| `0x3d2`, `0x3d4`–`0x3e4` | setup / summary / network screens; per-screen ground truth is the `switch` in `state_BuildPhaseControls` `0043d060` |
| `0x3d6` / `0x3d7` | post-game exit / campaign summary (Task 18 refinement: `campaign_FinishBattle` `00458d30` enters `0x3d7`; the victory screen exits non-campaign games via `0x3d6`) |
| `8` | network game lobby/setup |

**Transition graph** (all writers of `005f3dc0`):

```
state_ResetGameState (00419af0)            phase := -1 (new game / reset)
      │
      ▼
state_ChangePhase (0043cce0)  ◄── 39 call sites (the hub)
      ├─ state_ExitPhase (0043cf70)          tear down old phase's controls
      ├─ phase := new  (also written in 0043ce90)
      └─ state_ActivatePhaseScreen (0043ce90)
             └─ state_BuildPhaseControls (0043d060)  per-phase click regions

TURN ADVANCE (0x3a0 ⇄ 0x3a1: rotate side, bump turn, → state_ChangePhase)
   state_AdvanceTurnLocal    (004c4050)   local/hotseat
   state_AdvanceTurnCampaign (004bf710)   campaign/net (per-turn autosave)

Direct sets (module-local): 00459a10 (campaign autosave → 0x3d7),
   0040bfa0 (INI save-set load → 0x3a0/0x3a1),
   loader_ReadNscScenario 00405080 (→ 0x3a1 on scenario load), 004057a0 (→ 0x3a1)
```

**Dispatch — how a phase acts.** Two surfaces drive the machine:
`state_ProcessMenuCommand` `004d03b0` (PROCMAIN.C, the WM_COMMAND switch,
routes save/load/end-turn/editor-toggle and opens the dialogs) and
`state_PlayModeSelectUnit` `004b6cd0` (PLAYMODE.C, picks the next unit,
invokes the turn advance when none remain). Companion globals:
`g_CurrentPlayer` `005f3164` (active side 0/1, confirmed),
`g_CurrentTurn` `005f291c` (confirmed), `g_TurnScheduleIndex` `005e0624` /
`g_NumTurns` `007d0cec` (probable), `g_ScenarioLoaded` `004ec244` and
`g_LocalPlayerSide` `005f3de4` (tentative — the former gates the DRL-twin
question in §6).

The 19-function head module (base `00401000`, §1) is the **after-action /
battle report writer** (state-tagged): formatter `state_FormatBattleReport`
`00401c40`, result screen `004019b0`, report-file reader `004013b0`, driver
`state_ShowAfterActionReport` `004015f0`. Its two top-level entries
(`state_BuildCasualtyReport` `00401000` and `state_ShowAfterActionReport`
`004015f0`) have no direct call edge — reached through phase click-area
function pointers.

## 4. Subsystem inventory

Per-tag function counts and confidence profiles computed fresh from
`re/annotations/functions.d/*.tsv` (`awk -F'\t' 'FNR>1 {n[$3]++} END {…}'`);
named = rows with a non-empty name. Tag vocabulary:
`re/annotations/subsystems.txt` (frozen since Task 9; `unknown` is reserved
and currently empty — see §9).

| tag | fns | named | confirmed / probable / tentative | purpose & key entry points |
|---|---|---|---|---|
| ui | 559 | 32 | 20 / 12 / 527 | dialogs + in-engine HUD panels ([ui.md](../../re/notes/ui.md)); wndprocs `ui_OverviewWndProc` `00419110`, `ui_ChatWndProc` `004613d0`, `ui_DRLOverviewWndProc` `004317e0`; panel factory `ui_CreateUiWindow` `0043c8d0`; registrar `ui_RegisterUiWindows` `00440270` |
| ai | 301 | 45 | 16 / 26 / 259 | computer player (§6); `ai_ProcessTurn` `004c0a20`, planner `ai_SetupTurnOrders` `00486fb0`, strategy `ai_CalculateGlobalStrategy` `0043af20` |
| combat | 277 | 45 | 38 / 118 / 121 | attack resolution (§5); `combat_DoTheCombat` `00421200`, rule machine `combat_DoCombatRule` `00422210` |
| crt | 230 | 2 | 134 / 96 / 0 | statically linked MSVC CRT tail (≥ `004dde96`); mostly FID-named, left with Ghidra names; `crt_WinMainCRTStartup` `004e1270`, `crt_TimeNow` `004df630` |
| state | 197 | 19 | 8 / 10 / 179 | phase machine + turn advance + movement/supply/terrain state (§3); hub `state_ChangePhase` `0043cce0` |
| render | 189 | 31 | 17 / 49 / 123 | WinG pipeline, palette, tiles, fonts ([render.md](../../re/notes/render.md)); present `render_PresentFrame` `004547e0`, tile draw `render_DrawMapHex` `00442890` |
| net | 129 | 22 | 9 / 11 / 109 | DPLAYX/modem/SIGS multiplayer ([net.md](../../re/notes/net.md)); record transport `net_SendRecord` `00402350` / `net_ReceiveRecord` `00402700`; modem dispatcher `net_DispatchModemMessage` `00456930`; protocol internals deliberately unmapped |
| input | 123 | 57 | 15 / 26 / 82 | mouse/keyboard routing + the command queue ([av.md](../../re/notes/av.md)); `input_ProcessCommandQueue` `0044bd20`, `input_SubmitCommand` `0044bbd0`, sprite cursor `input_ShapeCursor` `0044f350` |
| loader | 120 | 33 | 19 / 32 / 69 | data-file byte parsers ([loader.md](../../re/notes/loader.md)); manifest dispatcher `loader_ReadNscScenario` `00405080`, path resolver `loader_ResolveDataFile` `00473890`; every format in [docs/formats/INDEX.md](../formats/INDEX.md) has a bound parser or an explicit owner |
| util | 77 | 6 | 2 / 4 / 71 | SUPPORT.C helpers absorbed by callers; `util_AssertFail` `004842c0` (sink of every leaked `__FILE__` assert) |
| save | 62 | 40 | 14 / 23 / 25 | two save families ([campaign.md](../../re/notes/campaign.md)): INI save-set `save_WriteGameIniSet` `0040b510` / `save_ReadGameIniSet` `0040bfa0`; binary `.scn`/`.sav` container `save_WriteScnFile` `0041e200` / `save_ReadScnFile` `0041e500` |
| audio | 42 | 42 | 29 / 7 / 6 | Miles Sound System wrappers ([av.md](../../re/notes/av.md)); `audio_PlaySfx` `004af790`, `audio_PlayEventWav` `004afb20`, init `audio_MssStartup` `004af260` |
| campaign | 41 | 29 | 13 / 12 / 16 | campaign sequencing + army carryover ([campaign.md](../../re/notes/campaign.md)); the live `.CMP` carryover runs `004adf70` → `004ab480` → `004aab80` → the Armory → `004aa7d0`; `campaign_FinishBattle` `00458d30` and `campaign_CarryoverBattleStats` `00458f60` are a vestige behind `campaign_IsCampaignGame` `00486960` |
| thunk | 14 | 0 | 14 / 0 / 0 | import jump-thunks (`004dde96`–`004dded2` block + 3 stragglers) |
| video | 13 | 13 | 9 / 4 / 0 | Smacker player ([av.md](../../re/notes/av.md)); `video_PlaySmkFile` `00403d50`, combat-clip queue `video_QueueCombatClip` `00403650` |
| sprite | 12 | 8 | 5 / 6 / 1 | shared IFF image decoder + cell blitter; `sprite_DecodeImage` `004b2e40` (39 call sites), `sprite_PutSprite` `004b4530` |
| main | 12 | 8 | 5 / 2 / 5 | entry chain + main loop (§2); `main_WinMain` `00434740`, `main_IdleTick` `004d2e70` |
| rng | 5 | 5 | 5 / 0 / 0 | both PRNG copies + seed/get companions (§7) |

Totals: 2403 rows, 437 named. The confidence skew is by design: `tentative`
dominates in ui/state/ai because module-span placement (source-path bucket)
is the evidence for tag-only rows; `confirmed` concentrates where a string,
import, or format-field match names the function. Named-function highlights
per tag live in the lane notes linked above.

## 5. Combat pipeline (the Stage 6 porting surface)

Source: [combat.md](../../re/notes/combat.md).

**Two parallel engines share one math library**: Combat.c (`004205c0`+, the
local/hotseat engine) and combatrl.c (`00492130`+, the DRL/networked twin
with `DRL_*` debug strings), both over FORMULA.C (`004c5e40`+). The
resolution chain:

```
combat_CanWeAttackThisHex (004205c0)     legality gate (class/terrain/adjacency/range/supply)
      ▼
combat_DoTheCombat (00421200)            sequencer + loss bookkeeping (no formula math);
      │                                  branches on g_CombatType (004ee800, 1..0xe)
      ▼  (per CR_* step, 1..0x23)
combat_DoCombatRule (00422210)           switch over the CR_* rule enum
      ├─ setup (00424950), move-up (00425030), defender select (00425390)
      ├─ fire power: defense 00425c30 / attack 00426c90 (HTHCF melee variants 00425a30/00426d90)
      ├─ combat_TakeEffectOfBeingShot (004231c0)   THE casualty formula + game-stream _rand
      ├─ morale/retreat/flee checks (00425f80), surrender/desertion (00426b40/00426a10)
      ├─ combat_LeaderDeathCheck (00423af0)        leader-death roll
      └─ retreat resolution (004207f0 / 00420c10)
```

**Formula shapes** (shapes only — exact float constants are an explicit
Stage 6 extraction task, see §9):

- *Fire power* (FORMULA.C): dispatcher `combat_FirePowerAttackCalc`
  `004c6240` → per-class variants, e.g. `combat_FpInfDefendAndCavalry`
  `004c65a0`. Shape: a product of stat-derived factors —
  `f(leaderInfluence + experience + quality + morale, weaponPower,
  terrainCover, organization, health, numMen)` — scaled by float constants;
  zeroed when out of supply. The **five per-unit stats**
  (experience/quality/health/organization/morale) are exactly the
  [.UDT](../formats/udt.md) stat-cluster columns resolved in Stage 3.
- *Casualties* (`004231c0`): `pct = (firePower − cover·8·firePower·k1) /
  (defenderStrength·k2)`, clamped to [0,1]; `menKilled = round(pct·origMen)`
  modulated by `_rand()` and capped. Cover comes from the per-hex terrain
  type indexed into the unit-type record (natural vs dug-in cover).

**The three-unit-record-layout hazard (do not merge these structs).** The
same logical unit exists in three different in-memory layouts with different
offsets and widths:

| layout | base | stride | used by |
|---|---|---|---|
| on-board battle array `g_UnitBattleData` | `005e067c` | 0xc8 | Combat.c engine (offset table in combat.md) |
| loader roster `g_UnitDataTable` | `007d0fc0` | 0xf8 | DRL/combatrl.c engine, directly, at different offsets |
| campaign unit DB `g_UnitDbTable` | `005f3e1c` | 0x66 | campaign carryover / binary save container |

A port cannot use one `UnitRecord` for both engines (verified field-by-field
in combat.md: strength is `short`@+0x5e in one, `int`@+0xbc in the other),
and Stage 8 adds the third. The in-combat stat tables
(`g_CombatWeaponPwrTable` `005f4514`, `g_CombatLeaderTable` `005f44c8`,
stride 0x68) also do not match the loader's `g_WeaponTable` `007d0fc8`
(0xdc/rec) — likely derived/compacted views; reconcile before porting.

**Stage 6 landmine:** `combat_MyRandom` `004c9200` (leaked original name
`f_my_random`, a d10 table roll off the game stream) honors a **one-shot
override** `g_FixedRandomOnce` `004fdc2c` — self-clearing, forces a roll of
100, set from a live parameter of both fire-power dispatch variants
(`004c6240` and the drlform twin `00468ae0`). Not debug-only; a port that
drops it diverges on those paths.

Casualties land in three distinct accumulator sets (per-attack role totals
`g_AttackerCasualties`/`g_DefenderCasualties` `006026bc`/`006026c0`;
cumulative per-side battle totals feeding the after-action report; per-side
elimination tallies) — combat.md's accumulator section keeps them straight.

## 6. AI structure (Stage 7 input)

Source: [ai.md](../../re/notes/ai.md). This was a **structure pass**: the
plumbing is mapped; the decision heuristics are deliberately opaque.

**What is mapped.** Two nested loops: the per-idle executor
`ai_ProcessTurn` `004c0a20` (reached from `main_IdleTick` `004d2e70`, gated
on `g_AiAutoPlay` `005f4e58` and the no-modal-box gate) fetches one planned
order per tick — `ai_GetNextOrder` `004c0ab0` → `ai_ExecuteOrder` `004c0be0`
(switch on action code) → `ai_CommitOrder` `004c1ff0`; the per-turn planner
`ai_SetupTurnOrders` `00486fb0` (Aibrain.c, 'Setting up AI for player=…')
fills the queue when a computer side's turn starts. The queue:
`g_AiOrderQueue` `005b0880`, **0x24-byte (9-dword) records** (action code
+0x04, unit_num +0x14; the other seven dwords unpinned), bounded by
MAX_AI_ORDERS = 0x1450, indices `g_AiNumOrders` `005df2b0` /
`g_AiCurrentOrderNum` `005e01a8`. Order lifecycle traces to `logs\ai.log`
via `ai_TraceOrder` `004c27c0`.

The strategy layer (newai.c): `ai_CalculateGlobalStrategy` `0043af20` picks
Attack/Defend per side into `g_AiGlobalStrategy` `005df2b8` from
VP/hex/men ratios vs `g_AiGlobalAttackThreshold` `005de3c4`, with a
`rand()%100` flip gate drawn from the **utility** stream (§7);
`ai_AssignGroupOrders` `0043b420` propagates downward. The six
`aiprefs.txt` knobs are enumerated in ai.md with their globals and shipped
values — **fidelity note:** with `aiprefs.txt` missing, `ai_ReadPrefs`
`0043c430` returns early and four of the six knobs stay 0; a port must
reproduce the missing-file behavior, not bake in shipped values.

The AI does no combat math: it scores candidate attacks through the shared
`combat_FirePowerAttackCalc` `004c6240` (exactly two AI callers:
`004883f0`, `004c0be0`), via the handoff
globals `g_AttackingUnitNum` `006027a8` / `g_HexBeingAttacked` `00602694`.
**CORRECTED (Stage 6 Task 4.6 dyntrace, 2026-07-11)**: the AI does NOT
issue through the same path into `combat_DoTheCombat` that human orders
take — that framing was wrong. The live AI order path
(`ai_DrlProcessTurn`/`ai_DrlProcessOrderMessage`) funnels attacks through
`input_HandleAttackClick` (`00416c10`) into the DRL/roster combat engine,
the same entry human clicks use; `combat_DoTheCombat`/Combat.c is dead code
during a real standalone battle. See
[combat.md](../../re/notes/combat.md)'s "Dyntrace 2026-07-11" section.

**What is explicitly opaque (Stage 7 must budget for):**

1. **pattern.c (42 fns, `0040c920`–`004128b0`) + pattsupp.c (7 fns): zero
   named.** No strings, no asserts — nothing to anchor names to; reading the
   arithmetic cold is the only way in.
2. **Planner internals** `00487720`/`00487300`/`00487770`/`00487070` — the
   four-step sequence that actually fills the order queue; outputs visible,
   decision logic not.
3. **Group-order heuristics** inside `ai_AssignGroupOrders` `0043b420` /
   `ai_UpdateSupportGroups` `00488df0`.
4. **Order action-code semantics** (codes 1–7 and 0x46–0x4c across the two
   switches — executor `004c0be0` and `ai_CommitOrder` `004c1ff0` —
   enumerated, not labeled).
5. **The DRL twin** (drlai.c `00475740`+, drlaibrn.c `004a6e70`+): placed
   but essentially unread.
6. **newai.c's un-named middle** (~70 group-geometry/evaluation helpers).

**The unresolved primary-path question (budget-shaping):** when
`g_ScenarioLoaded` `004ec244` is set, both the executor and the planner
branch to the DRL twins (`ai_DrlProcessTurn` `00475740`,
`ai_DrlSetupTurnOrders` `004a6e70`). The state lane's reading of
`g_ScenarioLoaded` ("set on New Scenario, gates in-battle commands") is
tentative — **if it holds, the under-read DRL twins are the code that
actually runs in ordinary single-player play, and Stage 7 should budget
drlai/drlaibrn first**, with Ai.c/Aibrain.c as the secondary twin. Per the
combat lane's hazard, do not assume the twins share the local path's data
layout.

## 7. PRNG (the Stage 6 fidelity answer)

Source: [rng.md](../../re/notes/rng.md), transport half in
[net.md](../../re/notes/net.md).

**Algorithm.** One algorithm, two live copies, no third PRNG anywhere in the
binary (a grep of all decomp shards for the constants hits exactly two
functions). MSVC VS98 CRT LCG:
`seed = seed*0x343fd + 0x269ec3; return (seed >> 0x10) & 0x7fff`.
Stage 6 replicates all randomness with one ~15-line LCG and two `uint32`
state words.

**Stream 1 — `rng_RandGame` `00486aa0`** (seed word `004f9348`, companions
`rng_SrandGame` `00486a90` / `rng_GetSeedGame` `00486ad0`): the
**synced combat/campaign stream**. 10 callers, exclusively combat
resolution + campaign/formula math — `combat_TakeEffectOfBeingShot`
`004231c0`, `combat_LeaderDeathCheck` `00423af0`, their DRL twins
`00493a80`/`00492e90`, Campaign.c carryover rolls
`00459080`/`00459100`/`00459590`, FORMULA.C `004c78a0`/`004c7b10`, and
`combat_MyRandom` `004c9200` (with the `g_FixedRandomOnce` `004fdc2c`
one-shot override, §5). Seeded only at game reset (`state_ResetGameState`
`00419af0`) and by the **modem game-setup message type 0x2b**: builder
`net_BuildModemMessage` `004575f0` draws a value, calls `rng_SrandGame`, and
packs it; dispatcher `net_DispatchModemMessage` `00456930` (case 0x2b)
reseeds from the received bytes — after the handshake both machines share
one combat stream. No per-command or per-battle reseed; within a session the
stream advances only by consumption.

**Stream 2 — `rng_RandCrt` `004df000`** (the statically linked CRT `rand`,
seed word `004ffe3c`, `rng_SrandCrt` `004deff0`): the **per-command-reseeded
utility stream**, 26 callers across ai (including the strategy flip gate
`0043af20`), audio (`004afb20`), video (`00403650`), drlform, ui, state.
The Task 9 assumption that this copy was dead was **wrong** — it is
gameplay-relevant (AI strategy) and is the stream the command queue resyncs.
Seeded `srand(time)`-style at startup (`00419bd0`, `0041a250`) and — the
determinism mechanism — **per command**: `input_ProcessCommandQueue`
`0044bd20` calls `rng_SrandCrt(record+8)` before dispatching command-record
types `A B C D G M R Y` (the record builders stamp `GetTickCount()` at
offset +8 at creation); types `E F K T X` dispatch without reseeding.

**The determinism seam.** All player actions serialize as 100-byte
letter-tagged records (13-letter vocabulary `A B C D E F G K M R T X Y`,
[av.md](../../re/notes/av.md)) in `g_CommandQueue` `00583b50`; the net layer
mirrors every record verbatim (`net_SendRecord` `00402350` /
`net_ReceiveRecord` `00402700`, modes: play-by-mail file `temp.pbm`,
DirectPlay, SIGS TCP — `g_NetTransportMode` `005862c4`). Because records
cross the wire byte-intact, both machines dispatch identical records with
identical +8 seeds. Consequences for Stage 6: the record stream alone is
**replay-sufficient for the reseeded types only** (E F K T X handlers run on
whatever stream state precedes them — verify per handler before relying on
record-only replay); combat replication needs the stream-1 seed at battle
start; network play needs the msg-0x2b handshake or an equivalent; and no
fixed-seed shortcut exists — both seed words are time-derived at startup.

## 8. Key globals

The 155 labeled globals (`re/annotations/globals.d/*.tsv`), grouped. Names
and per-row confidence/evidence are in the TSVs; this is the orientation
view. Confidence: 73 `confirmed` / 69 `probable` / 13 `tentative`; the
`tentative` rows are chiefly the state flags called out in §3/§6 and the
render/combat derived-table entries.

- **State machine (state.tsv, 9):** `g_CurrentPhase` `005f3dc0`,
  `g_CurrentPlayer` `005f3164`, `g_CurrentTurn` `005f291c`, turn schedule
  `005e0624`/`007d0cec`, `g_ModemGameActive` `00518338`, and the tentative
  trio `g_ScenarioLoaded` `004ec244` / `g_EditorMode` `004ec248` /
  `g_LocalPlayerSide` `005f3de4`.
- **Roster & rule tables (loader.tsv, 22):** per-scenario roster
  `g_UnitDataTable` `007d0fc0` + `g_NumUnits` `007d0bd8`, `g_OrgTable`
  `007d0fc4`, `g_LeaderTable` `007d0d04`, map `g_MapHexGrid` `00636340`
  (0x2a-dword/hex, indexed col×100+row), labels/terrain-mods/map-info; the
  load-once rule tables `g_UnitTypeTable` `007d0d0c`, `g_WeaponTable`
  `007d0fc8`, `g_RankTable` `007d0ce0`, `g_BranchTable` `007d0cd8`,
  `g_TileInfoTable` `007d05c4`, `g_TurnTimeTable` `007d0d10`, and the .SCF
  scalars (`g_ScenFirstPlayer` `004ec188` …).
- **Combat (combat.tsv, 17):** the order handoff `g_AttackingUnitNum`
  `006027a8` / `g_HexBeingAttacked` `00602694`, engine state
  (`g_CombatType` `004ee800`, fire-power pair `004ee830`/`004ee82c`,
  `g_CombatAborted` `004ee838`), the on-board array `g_UnitBattleData`
  `005e067c`, derived stat tables `005f4514`/`005f44c8` (tentative), and
  the casualty accumulators `006026bc`/`006026c0`.
- **AI (ai.tsv, 15):** `g_AiAutoPlay` `005f4e58`, the order queue trio
  `005b0880`/`005df2b0`/`005e01a8`, `g_AiGlobalStrategy` `005df2b8`, and
  the six aiprefs knobs (§6).
- **Render surfaces (render.tsv, 25):** the software composite buffer
  `g_FrameBuffer` `005f4170` (640×480×8bpp — where frames are actually
  assembled), the five WinG DIBs (`005f4dd8` source, `005e01b4` screen,
  `005f451c` overview, `005f4d98` DRL-minimap, `005f28dc` chat — the last
  two pinned by the ui lane), `g_Palette` `005f4e6c`, tile-cell arrays
  `g_TileCellsFull` `0058f1c0` / `g_TileCellsHalf` `0059bc40`, font sheets.
- **Input / command queue / AV (av.tsv, 27):** `g_CommandQueue` `00583b50`
  with head/tail `00583b44`/`005862c8` (the determinism seam, §7), the three
  per-phase hit-region tables (`g_MouseClickAreas` `005f3158`,
  `g_MouseCursorAreas` `005f4d94`, `g_MsgBarAreas` `005f28f8` — rebuilt by
  `state_BuildPhaseControls` `0043d060` on every phase change), MSS/Smacker
  handles and descriptor tables (`g_SoundDescTable` `00516c30`,
  `g_MusicDescTable` `00516d3c`, `g_SampleSlots` `00516c40`).
- **Net (net.tsv, 11):** `g_NetTransportMode` `005862c4`, DPlay/modem
  handles and packet buffers (`g_ModemPort` `00518330`, `g_ModemSendPacket`
  `00518370`), and `g_FixedRandomOnce` `004fdc2c` (§5's landmine — filed
  with the lane that found it).
- **Campaign & save (campaign.tsv, 29):** campaign progress
  (`g_IsCampaignGame` `005811ac`, `g_CampaignBattleNum` `005811b4`,
  `g_NextBattleName` `005178d0`, `g_BattleOutcome` `004ed164`), the
  carryover shadow tables `004f39d4`/`004f39d8`/`004f39dc` + counts, the
  third unit layout `g_UnitDbTable` `005f3e1c` + DB counts, and the binary
  container's section directory `g_ScnSectionOffsets` `006027b0`.

Win32 plumbing handles (frame HWND `005f417c`, map HWND `005f4ec4`, shared
modeless dialog `005e1750`, quit flag `005e069c`, modal-box gate
`005f44d4`, …) are deliberately **not** rowed as game state — the state
lane's triage table ([state.md](../../re/notes/state.md)) records each with
the reason.

## 9. Open questions

**The `unknown` tag: zero rows, and why.** Per
[re/annotations/README.md](../../re/annotations/README.md) (Task 21
statement): the DB contains **zero `unknown` rows** — a consequence of the
monotonic module partition (every one of the 2403 functions falls inside
some named module bracket or the classified head/tail regions), **not** of
individual characterization; the tag stays available for future boundary
re-draws. The one span that was parked as `unknown` mid-stage
(`00473600`–`004748a0`, a mislabeled ui bucket) was triaged to
campaign/util by Tasks 18/21.

Unresolved leads carried forward, by owner:

- **Stage 4 / ui:** ~30 `LAB_` dialog/window procedures (the registered
  wndprocs and every dialog proc, §2) resist naming until force-promoted to
  functions in Ghidra; the template-ID → screen guesses in
  [ui.md](../../re/notes/ui.md) need a PE resource-table dump to pin.
- **Stage 5 / render-state seam:** who fills the precomputed per-hex screen
  coordinates read by `00484800`, and the scroll-offset globals' owners;
  the `g_FrameBuffer` → `g_WinGCompositeDib` copy/alias step is still
  unlocated ([render.md](../../re/notes/render.md)).
- **Stage 6 / combat & determinism:** exact FORMULA.C float constants and
  factor combination (only the shape is captured, §5); the killed-vs-wounded
  split assignment in the per-side accumulators; `g_CombatType` value labels
  (1..0xe); per-handler RNG audit of the non-reseeded command types
  `E F K T X` (§7); `00466b80`'s unrecovered `rng_SrandCrt` argument;
  reconciling the derived in-combat stat tables with the loader tables.
- **Stage 6/7 seam — ANSWERED (Stage 6 Task 4.6 dyntrace, 2026-07-11), was:**
  "`0045f350`, the shared attack-issue path between UI/AI and
  `combat_DoTheCombat` `00421200` (human orders and `ai_CommitOrder`
  `004c1ff0` both go through it), is un-owned." It is not shared, and it is
  not live: `0045f350` and `ai_CommitOrder`'s whole order family are only
  reachable when `g_ScenarioLoaded == 0` (not during a real battle); the
  live attack-issue path for both UI and AI is
  `input_HandleAttackClick`/`ai_DrlProcessOrderMessage` into the DRL/roster
  combat engine. See [combat.md](../../re/notes/combat.md)'s "Dyntrace
  2026-07-11" section; [ai.md](../../re/notes/ai.md) updated to match.
- **Stage 7 / ai:** the six opaque boundaries listed in §6 — above all the
  DRL planner's own decision heuristics (drlaibrn.c, mostly unread; the
  DRL-twin PRIMARY-PATH question that used to gate this is itself now
  ANSWERED — see the seam item above and combat.md's Dyntrace section — so
  Stage 7 can read drlaibrn.c/drlai.c directly, no `g_ScenarioLoaded`
  branch to resolve first), and pattern.c's 42 string-less functions.
- **Stage 8 / campaign:** **where do `.scn` files come from?** None ship in
  the ISO capture, yet the campaign flow loads battles only through the
  binary container (`save_ReadScnFile` `0041e500`) — verify against a real
  install tree (blocker-grade, [campaign.md](../../re/notes/campaign.md));
  the unidentified `.scn` sections listed there; the carryover budget
  threshold counter `005f4f1a`; `g_CampaignSideFlag` `004ed15c` semantics.
- **net (post-Stage 3 protocol lane, if multiplayer is ever ported):** the
  DirectPlay/modem/SIGS protocol internals are deliberately unmapped
  ([net.md](../../re/notes/net.md)); smaller items: the mode-4 send
  asymmetry, dispatcher case 8, and `00427990` — the keyed trace logger
  behind the `f_*` leaked-name strings, flagged as a cheap future harvest of
  original function names.
- **Misc:** whether the vestigial-looking MIDI (`AIL_*sequence*`) path is
  ever reached ([av.md](../../re/notes/av.md)); the four unresolved
  unit-voice sound-id bases; `ai_WriteBattleStats` `004aa610` purpose.
