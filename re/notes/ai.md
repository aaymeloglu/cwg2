# AI lane — structure and entry points

Maps `Cwg2.exe`'s computer-player machinery: the idle-tick entry, the per-turn
order planner, the order queue + interpreter, the global strategy layer, and
the `aiprefs.txt` tuning knobs. This lane is a **structure pass**, not a
heuristics pass: the plumbing (who plans, who executes, where orders live, how
the AI hands off to combat) is mapped; the decision heuristics inside the
planners are deliberately left opaque and flagged for Stage 7.

Addresses/paraphrase only; no decompiled bodies. Rows in
`functions.d/ai.tsv` (277 functions, 53 named as of Stage 7 Task 11),
`globals.d/ai.tsv` (15), plate comments in `comments.d/ai.tsv`.

## Entry points

Two nested loops drive the AI: a **per-idle executor** that plays out one
already-planned order per tick, and a **per-turn planner** that fills the order
queue when a computer side's turn starts.

```
  main_IdleTick (004d2e70, skeleton)          every idle pass, no modal box up
        │  gate: DAT_005f44d4 == 0 (MyMsgBox HWND null — see state.md)
        ▼
  ai_ProcessTurn (004c0a20, Ai.c)             THE per-idle AI tick
        │  gates: g_AiAutoPlay (005f4e58) set; reentrancy flag DAT_004f2798
        ├─ g_ScenarioLoaded set → ai_DrlProcessTurn (00475740)   [DRL twin path]
        └─ else (local):  g_AiProcessing (004fd4dc) guard, then
             ai_GetNextOrder (004c0ab0)       fetch g_AiOrderQueue[g_AiCurrentOrderNum]
             ai_ExecuteOrder (004c0be0)       interpret it (switch on action code)
             ai_ApplyOrder   (004c1fe0)  → ai_CommitOrder (004c1ff0)   issue it
             ai_AdvanceOrderIndex (004c22c0)  bump g_AiCurrentOrderNum

  ai_SetupTurnOrders (00486fb0, Aibrain.c)    THE per-turn planner
        │  'Setting up AI for player=(%d), turn=(%d)'
        │  gate: ai_IsAutoPlayEnabled (004c0a10) — reads g_AiAutoPlay
        ├─ g_ScenarioLoaded set → ai_DrlSetupTurnOrders (004a6e70)   [DRL twin]
        └─ else: reset g_AiNumOrders/g_AiCurrentOrderNum, run the planner
           sequence 00487720 / 00487300 / 00487770 / 00487070 (un-named,
           see opaque boundaries), ai_DumpOrderStats (004c24c0),
           ai_ExecuteGroupOrder (004895b0); append terminating 0x49 order.
           assert 'num_of_ai_orders <= MAX_AI_ORDERS' (MAX_AI_ORDERS = 0x1450)
```

`ai_IsAutoPlayEnabled` (004c0a10) and `ai_ProcessTurn` (004c0a20) were
originally ui-lane span tags (PC_BBAR1 address span); this lane reclassified
them into `ai.tsv` — the corresponding `ui.tsv` rows were removed.

**The DRL twin path.** Like the combat lane's Combat.c/combatrl.c split, the AI
has a parallel DRL implementation used when `g_ScenarioLoaded` (004ec244) is
set: drlai.c (`ai_Drl*` executors, 00475740+) and drlaibrn.c (planner,
004a6e70+). The twins share debug strings nearly verbatim with their locals
('Skipping non selectable unit %d', 'Got unknown ai order of (%d)',
'AI ERROR: Cannot build Combat Line based upon', the gn=/go=/ngo= stats dump),
which is what pinned them. Per the combat lane's data-plumbing hazard, do NOT
assume the twins share the local path's data layout — that reconciliation is
Stage 6/7 work.

**Which executor runs in ordinary single-player play is unresolved** — it
hinges on the state lane's tentative reading of `g_ScenarioLoaded` ("set by
New Scenario; gates most in-battle commands"); if that reading holds, the
`Drl*` path is the **primary** one in normal scenario play and Stage 7 should
budget it first, with the Ai.c/Aibrain.c path as the secondary twin.
Supporting hint: `ai_CalcMenRatio` (0043b250) reads `g_UnitDataTable` at
+0xb4/+0xbc — combat.md's DRL data layout.

## The order queue

The planner communicates with the executor through one array of fixed-size
order records:

| addr | name | role |
|---|---|---|
| `005b0880` | `g_AiOrderQueue` | order array base, **0x24-byte (9-dword) records** (`Cwg2AiOrderRec`, types.h) |
| `005df2b0` | `g_AiNumOrders` | num_of_ai_orders; assert <= MAX_AI_ORDERS (0x1450) |
| `005e01a8` | `g_AiCurrentOrderNum` | current_ai_order_num; reset by ai_SetupTurnOrders, bumped by ai_AdvanceOrderIndex |
| `00505270` | `g_AiCurrentOrder` | global_current_ai_order pointer, set by ai_CommitOrder; a raw `&Cwg2AiOrderRec`, same layout as a queue slot |
| `004fd4dc` | `g_AiProcessing` | reentrancy guard around the brain+apply |
| `004fd4d8` | `g_AiOrderResult` | execution result code; initialized -1 by ai_ExecuteOrder/ai_DrlExecuteOrder/ai_DrlRedirectOrder; only observed non-(-1) writer is FUN_00477660 (drlai.c). See "Follow-up semantics" below. |

`ai_GetNextOrder` (004c0ab0) returns `&g_AiOrderQueue + g_AiCurrentOrderNum*0x24`
(asserts index in [0, num_of_ai_orders)). `ai_ExecuteOrder` (004c0be0) is the
interpreter — a `switch` on the action code; **action codes observed: 2, 3, 4,
5, 6, 7, 0x47, 0x48, 0x49, 0x4b, 0x4c** (0x49 doubles as the queue terminator
appended by the planner). `ai_CommitOrder`'s switch additionally handles 1,
0x46, and 0x4a, which were not observed in built queues.

Order lifecycle is traced to `logs\ai.log` by `ai_TraceOrder` (004c27c0) /
`ai_DebugLog` (004c28f0) with phase codes 0x47 (committed) / 0x48 / 0x49
(fetched) / 0x4a (advanced) — these leaked trace strings ('AI Trace:',
'AI Processing Order:') drove most of the naming in this lane. **Caution:**
the order *action* codes and the ai_TraceOrder *phase* codes are two different
enums that happen to share values (0x47/0x48/0x49/0x4a appear in both) — do
not conflate them.

### Order-record fields (Stage 7 Task 11)

The executor-arm read pins 6 of the 9 dwords (2 fully opaque, 1
multi-purpose/partially characterized), and **corrects a wrong prior pin**:

| offset | field | evidence |
|---|---|---|
| `+0x00` | `unitNum` | **CORRECTED**, was pinned at +0x14. Direct dereference as a `g_UnitDataTable`/`g_UnitBattleData` index throughout `ai_DrlExecuteOrder`, `ai_DrlProcessOrderMessage`, `ai_ExecuteOrder` (non-Drl), and the queue writer `ai_DrlAppendOrder` (004a8580, writes `param_1`→+0x0); independently confirmed by `ai_IsCurrentOrderUnitSelectable`'s (004c2320) own assert text `global_current_ai_order->unit_num >0`, which cites `*g_AiCurrentOrder` (offset 0) |
| `+0x04` | `action` | order action code (unchanged pin) |
| `+0x08` | *opaque* | written by `ai_DrlAppendOrder` param_2; no read site traced this pass |
| `+0x0c` | *opaque* | written by `ai_DrlAppendOrder` param_3; no read site traced this pass |
| `+0x10` | `auxTarget` (multi-purpose) | action 4 (Dig-In): the move-to hex before entrenching (`local_30 = param_1[4]`, fed to `ai_TraceOrder`/`ai_DrlProcessOrderMessage`). Also written by `ai_DrlAppendOrder` param_4: the unit's own hex (`[unit+0x8c]`) at the post-attack order-8 insert (`0x477476`) and the Dig In fallback (`0x477581`); an earlier pass misread the first as a weapon column (#454 pins) |
| `+0x14` | `targetHex` | **CORRECTED**, was mislabeled `unitNum`. Decoded via `util_HexIdToColRow` in `ai_DrlProcessOrderMessage`'s attack case; compared against `unit.currentHex` throughout both executors; written by `ai_DrlAppendOrder` param_6 |
| `+0x18` | `skipFlag` | nonzero → `ai_DrlGetNextOrder` (004757d0) skips this order without dispatch (bumps the index and refetches); zeroed by `ai_DrlAppendOrder` at insertion. What *sets* it nonzero is not traced this pass — tentative |
| `+0x1c` | *opaque* | NOT touched by `ai_DrlAppendOrder`'s insert (only +0x18 is zeroed); no read site traced |
| `+0x20` | `groupIndex` | **NEW pin.** "`ptr_to_group`" per `ai_GetOrderGroup`/`ai_BuildCombatLine`'s own assert text; index into `g_AiGroupTable` (`DAT_005df2c0`, stride 0x4c, bound MAX_AI_GROUPS=0x32) read by `ai_DrlBuildCombatLine`/`ai_DrlFindGroupTarget` (00476800, dead-code-under-current-callgraph per the Executor-arms section) for a combat-line staging hex / cached group-target unit; written by `ai_DrlAppendOrder` param_7 |

The correction traces to `ai_GetCurrentOrderUnit` (004c22f0, renamed
`ai_GetCurrentOrderTargetHex` this pass): its old name was circularly derived
from the field being *called* `unitNum` in the typedef, not from independent
verification — the function itself just returns `*(g_AiCurrentOrder+0x14)`
with no further use to check against. Five independent read/write sites
(`ai_DrlExecuteOrder`, `ai_DrlProcessOrderMessage`, `ai_DrlAppendOrder`,
`ai_ExecuteOrder`, `ai_IsCurrentOrderUnitSelectable`) agree the real
`unitNum` is at +0x00.

### Executor arms (Stage 7 Task 11)

`ai_DrlExecuteOrder` (00475b00) reads its record via a raw 9-dword copy, not
the applied struct (Ghidra shows local stack slots, not field accesses) —
offsets below are relative to the record start. Port lane names are
provisional (Task 13/14 own the actual port mapping):

| code | meaning | notes / port lane |
|---|---|---|
| `2` | Move to Combat Line | `ai_DrlBuildCombatLine` (00477b90) picks a group staging hex (from `groupIndex`) before an attack; falls into the shared move/attack tail below |
| `3` | Attack | direct; target = `targetHex` (+0x14); shared move/attack tail |
| `4` | Dig-In | branches on `unit.dugInFlags`: not dug in → `004758a0` sends the funnel a 0x4a (select, `477390..4773a5`), then the funnel's case 4 chain runs (`475cd4..475d27`); nothing moves; already dug in → issue Rest(5) instead; `FUN_004816f0` sets a flag at `+0xd4+0x18` and does not clear dug in (corrected Stage 54). The funnel's case 4 chain and the port (`AiTurnDriver::issueDigInOrder`) are under "Case 4 (Dig In)" below |
| `5`, `0x47`, `0x48` | Rest / move-continuation sync | a lightweight shared arm: select-and-sync the unit (`ai_DrlSelectAndSyncUnit`) and return — does **not** reach the move/attack tail. `0x47`/`0x48` are also self-assigned here: the executor rewrites an order's own action to 0x47 when the unit's outcome code `+0xac` reads 2, routed (`475c36`; Ghidra's `unk_0x9c+0x10`, earlier misread as a dug-in status; see "Order 0x47: a routed unit's Rally" below), and 0x48 is queued by the redirect handlers (`00438780`, `00438aa0`, `00439780`: `param_1[1] = 0x48`); the funnel's case 0x48 is a formation change (`4772ca..`: `0045d9c0` → `0044c200`), dropped by the executor for types with Form Change 0 (`475d62`) (corrected by the Stage 54 audit) — the ai_TraceOrder *phase* code and this *action* code genuinely collide at runtime for these two values, not just as a naming coincidence |
| `6`, `7` | **planner-intent codes — redirected before the switch, DEAD in-switch** | `ai_DrlExecuteOrder`'s own body opens with an *unconditional* gate, BEFORE the switch (00475b00, action∈{6,7,9,10} → `ai_DrlRedirectOrder()`, return): every order queued with action 6 or 7 is intercepted there and never reaches the switch's own case 6/7 arm. See "6/7/9/10: the real handler" below |
| `9`, `10` | **planner-intent codes, gate-only** | same unconditional top-of-function gate as 6/7 — caught before the switch, which doesn't even declare cases for these two. `9` is confirmed queued by the planner (newai.c sub-handlers, several sites — see below); `10` was not found queued at any directly-readable call site this pass (bounded check, see below) |
| `8` | **executor: deliberate no-op; LIVE handler is the funnel, not the executor** | `ai_DrlExecuteOrder`'s switch has no case for 8 (falls to `default: return;`) — but `ai_DrlProcessOrderMessage`'s own switch has a real `case 0x8` (00476e60.c:359-389): calls `ai_DrlSelfRepositionUnit` (0x435700) — a SELF-DIRECTED heuristic that takes only the unit number and computes its own destination (it never reads this order's own `targetHex` field at all) — and if the result isn't the "no candidate" sentinel (99999 / `0x1869f`), builds and submits a real move command to that self-chosen hex (`input_BuildMoveCommand`→`input_SubmitCommand`). Queued only by the funnel's post-attack block in the shared case-3 landing (`0x477473`, MP >= 2; #454, pins under "The remaining stop-hex sites"). The appended record runs after every planned order: the terminator re-appends itself while orders follow it (`0x477333`) |
| `0x49` | Queue terminator | appended by the planner; also the terminator `ai_DrlProcessOrderMessage` checks to end the AI half (see Pacing below) |
| `0x4b` | Attack (variant) | grouped identically with `3` in every conditional throughout the executor; the semantic distinction from plain Attack is unresolved this pass |
| `0x4c` | Move-Adjacent (regroup/rally) | if already at the target, no-op; else `ai_DrlFindAdjacentFreeHex` (0043c120) tries 5 candidate hexes around the (blocked) target and moves there |

**`ai_DrlSelfRepositionUnit` (00435700 — RENAMED, coordinator-verified
correction; was `ai_ChooseRepositionHex`, and this note's own earlier
"picks a target hex" framing was wrong. newai.c by address-range
placement).** Signature is `(int unit)` — ONE parameter, confirmed by
reading the function's own declaration; it never touches the order record
at all, let alone the `targetHex` field — this is a fully self-directed
"where should I reposition myself" query, not a target-hex resolver.
Single caller confirmed via `callgraph.txt`: `ai_DrlProcessOrderMessage`'s
case 8, exclusively. Bounded role note (the DECISION logic — WHY each
type-class picks its rule — is Task 12's planner-heuristics territory,
not opened further here): switches on the unit's type-class column
(`g_UnitTypeTable[...+0x2c]`, the same field read throughout this lane) —
type `1` computes a baseline score for the unit's CURRENT hex via
`state_BuildTerrainEffects` (terrain/dug-in/ownership terms), then scores
each of the 6 neighbor hexes via `state_ComputeHexMoveCost` (a DIFFERENT
call — not `state_BuildTerrainEffects` again, corrected from an earlier
imprecise pass of this note) and returns the best-scoring one only if it
beats the current-hex baseline, each candidate gated reachable via
`state_RecomputeMoveRange`/`state_ExtractMovePath` first; type `5` picks a
hex via `FUN_00434230`/`FUN_00434d70` up to three hexes on in the
direction from `g_ComboAttackerHex` toward `g_ComboDefenderHex` (corrected
#454: the arguments are (attacker, defender) and `00434230(a, b)` is the
direction from a toward b, the port's `hexFacingDirection`); types
`0xb`/`0xc` use `FUN_0043ba70`/`FUN_0043b910` (pinned under "The
remaining stop-hex sites" below). Every path that fails to
find a reachable improvement, or whose type matches no case, returns the
sentinel `99999` (`0x1869f`) — independently confirmed by reading this
function's own tail (`return 99999;`) against
`ai_DrlProcessOrderMessage`'s sentinel check. **Task 12 inherits three
deferred interiors from this micro-round, not just one:** this function's
own destination-scoring rules (above), `ai_DrlProcessOrderMessage`'s case
5 (Rest arm — `FUN_004bb500`'s eligibility gate and `FUN_0044c330`'s
command-record builder, both read in Stage 54, see the Rest bullet below), and
`ai_DrlRedirectOrder`'s unit-type-keyed sub-handler tree for actions 6/7/9/10
(see "6/7/9/10: the real handler" below) — all three are unit-type-keyed
DECISION logic this pass deliberately left opaque.

The shared **move/attack tail** (codes 2/3/0x4b/0x4c after the switch — NOT
6/7, see above) computes a destination hex `pCVar4`, recomputes
terrain/dug-in gates, then calls `ai_DrlProcessOrderMessage` with the
(possibly self-rewritten) record — this is the funnel into actual command
submission, below.

**6/7/9/10: the real handler is `ai_DrlRedirectOrder`, not the switch (fix round,
re-derived from the raw bytes).** The initial pass wrote up the switch's
case 6/7 body (`ai_DrlFindGroupTarget`, the "dance" tail, the
`DAT_004f9b4c` counter) as live behavior for actions 6/7 — wrong. Re-reading
`ai_DrlExecuteOrder`'s own decompile top-to-bottom: the `action∈{6,7,9,10}`
check sits at the very start of the function, before the 9-dword record
copy is even used for anything else, and unconditionally calls
`ai_DrlRedirectOrder()` then returns — it cannot be bypassed (single caller,
`ai_DrlProcessTurn`, always re-enters at the top). `ai_DrlFindGroupTarget`
(00476800) has exactly one caller in `callgraph.txt` — the now-proven-dead
switch arm — so it too is dead code under the current callgraph, not just
its "dance" tail. **`ai_DrlRedirectOrder` (newai.c by address-range placement;
its sub-handler tree's own `__FILE__` asserts confirm `D:\gbcw\game\newai.c`)
is the actual live handler for 6/7/9/10**: it reads the unit-type class
(`g_UnitTypeTable[...+0x2c]`) and dispatches through 14 directly-confirmed
sub-handlers (`callgraph.txt`'s own direct-callee list for `00436230`:
`00434cb0`, `00438640`, `00438780`, `00438aa0`, `00439660`, `00439740`,
`00439780`, `00439a90`, `00439cd0`, `0043a000`, `0043a0e0`, `0043a320`,
`0043a510`, `0043a580`, plus two non-sub-handler utility calls —
`ai_DrlIsUnitSelectable`/`00475930` and `ai_DrlProcessOrderMessage`/
`00476e60` — not part of the re-queue family). **CORRECTED (Stage 7 Task 12
fix round, exhaustive callgraph check) — the original pass's ten-caller
list overclaimed tree membership for three functions.** Seven of these 14
sub-handlers call `ai_DrlAppendOrder` directly, confirming re-queued
actions of 3 (`0043a580`), 6 (`00438780`, `00439cd0`, `0043a0e0`), and 9
(`00438aa0`, `00439780`, `00439a90`); `7` and `10` were not observed queued
by any of these seven. **`00436610`, `00437250`, `00436750` — previously
attributed to this tree — are NOT reachable from `ai_DrlRedirectOrder` at all**
(exhaustive callgraph check, both directions): their sole caller, in every
case, is `004a7bb0` (the DRL planner's own order-emission function, opened
Stage 7 Task 12 — see "Planner decisions" below), not any `00436230`
sub-handler. They remain re-queue helpers with the same action attribution
(3/6/9 respectively) — just planner-exclusive plumbing, not part of the
executor-side redirect tree. **Net effect:** 6/7/9/10 are planner-level *intent* codes
that get refined into concrete executable actions (mostly 3/Attack or
6-again) by this redirect tree before they ever run — the DECISION logic
of that refinement (which sub-handler fires, keyed on unit-type class) is
Task 12's to open, not this pass's. The port's Task 13 planner and Task 14
executor should treat 6/7/9/10 as **never directly executed** — always
resolved through this redirect before submission.

### The funnel: order → input command (`ai_DrlProcessOrderMessage`, 00476e60)

This is the DRL twin of `ai_CommitOrder`, and the single point where an order
becomes a submitted game command:

- **Attack (case 6/7, and case 3/9/0xa/0x4c share the same landing label —
  this is `ai_DrlProcessOrderMessage`'s OWN switch, a separate case-code
  space from `ai_DrlExecuteOrder`'s now-dead in-switch 6/7 arm above; not
  independently verified this pass whether a raw 6/7 ever reaches it —
  the traced caller, the shared move/attack tail, always forces the
  action to 3 before calling in, so 3/9/0xa/0x4c's shared landing is what
  that specific path actually exercises):** `util_HexIdToColRow` decodes
  `targetHex`; `FUN_004752d0` classifies the
  attacker/target relationship (`==2` gates the direct-attack path); then
  `FUN_00416c10` (**`input_HandleAttackClick`**, already confirmed as the
  live attack entry both humans and the AI use — av.tsv) is called with the
  **single argument `targetHex`** (objdump-verified at `0x47743e`-`0x477444`:
  one `push esi` / `call 0x416c10` / `add esp,0x4`, with `esi` holding the
  decoded target hex through this block). The post-attack block
  (bytes 477447..477486, #454): after `0044ba00` drains the command
  queue (so the attack has resolved), the funnel returns if the unit index
  is now `>= g_NumUnits` (47744c) or the unit is not on `g_CurrentPlayer`'s
  side (477462). Otherwise, with MP (`+0xa0`) `>= 2` (47746a) it appends
  order 8 via `ai_DrlAppendOrder` (477473..477486: `unit, 0, 0,
  [unit+0x8c], 8, targetHex, [ebp+0x20]`, so `auxTarget` is the unit's own
  hex, not a weapon column, and the 7th argument is the source order's
  `groupIndex`) and returns. With MP `< 2` it jumps (`477471 jl 4774a8`)
  into the walk below, toward the same target. The port's
  `dispatchMoveOrAttack` returns after a successful attack and has neither
  edge (#454, pins below). **When the unit is NOT yet
  close enough for a direct attack** (`FUN_004752d0()` returns something
  other than `2`), this is where the mis-attributed move machinery from an
  earlier pass of this note actually lives (#230). At 4774a8..4774cb
  the budget for 0045d5d0(unit, 0, budget, 0, 0) is ten times the hex
  distance (00434080). Extract the path to the order target at 4774f3
  (0045d650). At 47750f, 00498000(unit, path, n, 0) spends actual MP
  on Move, with Attack for a zero Move, then backs up until 004dca30
  accepts the endpoint (49807e..498206). A terminal enemy never admits
  the mover. The command submission (47753c..477567) includes a stop on
  the unit's current hex. The move clears entrenchment even in place
  (0044d4e0 before 0045c1e0), refreshes morale (45c218), skips the walk
  (45c250..45c267) and still asks 0044a670 whether any MP remain usable.
  Only failed extraction or a stop of 99999
  queues Dig In (4774fd, 47751c, 477574..47758e). The port resolves
  that fallback inline using the same action-4 handler.

  This covers the active move and attack fallback in the port. The other
  `00498000(..., 0)` sites are pinned under "The remaining stop-hex
  sites" below. **Dead-pseudocode hazard:**
  whenever `ai_DrlAppendOrder`'s call sites render as `FUN_004a8580()`
  (sic, decompiler rendering — the raw Ghidra output literally shows the
  bare, still-unnamed address at the time this passage was written, not a
  stale reference) with no visible arguments (true at all three insert
  sites in this function),
  treat every nearby decompiled stack-slot assignment as a *candidate*, not
  a fact — objdump each site to map pushes to the 7-parameter signature; the
  same three sites also insert actions 0x49 (terminator-continuation,
  `0x477333`) and 4/Dig-In (move-path-failure fallback, `0x477574`), both
  independently confirmed the same way.
- **Reposition (case 8, detailed above under "Executor arms"):** unlike the
  Attack bullet's walk-toward-target fallback above, this case's own body
  (`00476e60.c:359`-`389`) makes exactly ONE call — `ai_DrlSelfRepositionUnit`
  (self-directed, unit-type-keyed; it takes ONLY the unit number, never
  reads the order's own `targetHex` field at all) — then, if the result
  isn't the `0x1869f`/99999 sentinel, calls `input_BuildMoveCommand` →
  `input_SubmitCommand` directly on that returned hex. The
  `state_RecomputeMoveRange`/`state_ExtractMovePath` calls belong to
  `ai_DrlSelfRepositionUnit`'s OWN interior (used there only as a
  reachability filter while scoring destination candidates, not to build
  the final submitted path — that final `input_BuildMoveCommand` call
  happens back here in case 8's body, after the chooser has already
  returned). **No AUTOMOVE.C call appears anywhere in either this or the
  Attack-bullet path** — see the dead-end note below.
- **Case 5 (Rest arm) routes through NEITHER of the above** (Stage 7 Task 11
  coordinator verification, corrected from an earlier misgrouped "Move
  (case 5/8)" framing): `00476e60.c:206-239` = `input_SelectUnitAndSync` →
  `FUN_004bb500()` eligibility gate → on nonzero, `FUN_0044c330(...)` builds
  a 25-dword command record (note the `0x411` literal argument — sits in the
  `0x410`–`0x414` resupply-tier constant family orders.md pinned, consistent
  with this arm's Rest labeling) → `input_SubmitCommand`. Both interiors
  (`FUN_004bb500` gate, `FUN_0044c330` builder) are UNREAD — Task 12/13
  territory, cross-referenced with the other two deferred interiors in
  `ai_DrlSelfRepositionUnit`'s entry above ("Executor arms").
- **Terminator (case 0x49):** if more orders remain
  (`g_AiCurrentOrderNum+1 < g_AiNumOrders`), inserts a housekeeping order via
  `ai_DrlAppendOrder`; **otherwise this is where the AI half ends** — see
  Pacing.
- **Case 4 (Dig In), corrected Stage 54 from raw bytes 476f01..477161:** select and sync, then the
  first that passes: `004bb9d0` (the Dig In button's pre-check) → the 'D' command, tier `0x411`
  (Full), works flag 0 (`0044c2c0` pushes: unit, tier, flag, 1; 476f22..476f44); else `004bbf30`
  (Engineer works) → the 'D' command with flag 1 (476f7c..476fb0). That arm is live for a dug-in
  Engineer: `004bb9d0` refuses it ("Already dug in") and `004bbf30` has no dug-in test. It is reached
  through `ai_DrlRedirectEngineer` (`00439a90`: `00437750` at 439b27, the formation-1 check, then action 4
  straight to `00476e60` at 439b4a), which skips `00475b00`'s dug-in → Rest gate. The port does not
  take it: the redirect tree is unported (#17; engineering.md "River work"); else, if the type can change formation (UNITTYPE `+0x4c`) and a copy of
  the unit with its formation flipped can dig in at this hex (`00414c40` `+0x20`) and `0045d9c0`
  passes → the formation change (`0044c200`); else `004bb500` → Rest at `0x411`. The executor
  (`00475b00` case 4) sends a dug-in unit's action-4 order to Rest (action 5) before the funnel.
  Port: `AiTurnDriver::issueDigInOrder` (Stage 54), for action-4 orders and the move tail's Dig In
  fallback (`0x477574`); the Engineer step is #87's; the gates are `checkDigIn`/`checkRest` (#272).
- **Formation/select-only (0x46/0x47, 0x48, 0x4a):** thin
  select-and-sync or formation-toggle paths, no combat/move submission.
- **Default:** `'Got unknown ai order of (%d)'`.

**AUTOMOVE.C dead-end (bounded, resolved negative result).** The task asked
whether the AI's path choice depends on `ai_AutoMoveFindPath`/
`ai_AddMoveAreaHex`/`ai_BuildMoveSteps`'s cost-function interiors. It does
not: `callgraph.txt` shows `ai_AutoMoveFindPath`'s (004821e0) only callers
are interactive/UI functions (PLAYMODE.C's `state_PlayModeSelectUnit`,
button-bar `004beec0`, `state_AdvanceTurnLocal`'s own post-select tail) —
**none are in the `ai_Drl*` family.** The DRL executor's actual move
construction goes through `state_RecomputeMoveRange`/`state_ExtractMovePath`
instead, whose cost function (`state_MoveStepLegalCost`, 0045e900, Dijkstra
flood-fill via `state_FloodFillMoveRange`) is already fully pinned in
orders.md/state.tsv. **AUTOMOVE.C is human-interactive-only** (the
double-click "auto-move to this hex" convenience feature) and can be left
opaque for the port — no separate AI pathfinding formula needs porting; AI
moves reuse the human movement-range/path system exactly.

### The remaining stop-hex sites (#17, #454; pinned 2026-12-19 under #230)

`--xref 0x498000`: nine calls. `004976f2` (withdrawal) and `0047750f` (the
funnel walk) are ported through `ordinaryMovePath` (`rout_flight.cpp`);
`00497cf6` is the rout flight (flee 1). The other six have no port
counterpart, so no port code calls the walk for them. The port has no
remaining stand-in at these sites: `closestReachableHexToward`,
`tryRelocate` and `nearestHexInRange` are gone (PR #413).

- **`00435700` ×3 (`435874`, `4359eb`, `435a68`): `ai_DrlSelfRepositionUnit`,
  order 8 (#454).** Its only caller is the funnel's case 8 (`477207`; the abs32
  "reference" at `.data 4f0edb` is the string bytes `"LC\0\0WC"`). Case 8
  submits a move to the result unless it is 99999 (`47720f`), the same 'M'
  command as the walk (`44c130`, `44bbd0`), so a stop on the unit's own hex
  still clears entrenchment. Order 8 is appended only by the post-attack
  block (`477473`, MP >= 2, see the funnel's Attack bullet) and runs after
  every planned order (the only `push 8` among the 25 `004a8580` calls; no
  `mov [reg+4], 8` store in the image). The port emits no order 8 and its
  attack always zeroes MP (`combat.cpp`, the 0044d2b0 note: the original zeroes it only when
  `0044a670` finds nothing affordable), so the edge is dead in the port by
  construction, not in the original. A full sweep has 74,483 successful AI
  attacks (`re/export/ai230-evidence/s230trace_summary.log`). Jump table `435a84`,
  index bytes `435a94` (class − 1): class 1 → `43575f`, class 5 → `43596f`,
  classes 0xb/0xc → `435a02`, all others → 99999. Every arm floods
  `0045d5d0(unit, 0, -1, 0, 0)` (budget −1: UNITTYPE full MP), extracts with
  `0045d650` and walks with `00498000(unit, path, n, 0)`; a missing path or a
  99999 stop gives 99999.
  - Class 1 (Infantry). Baseline at its own hex from `00414c40(unit, hex)`
    (43579f): `+0x2c` + (`+0xd0` dug in ? `+0x28` : 0) + 4 × `+0x38` + the
    hex's live VP for its side (`grid+0x40+side*4`, 4357ef). For each
    direction 0..5 (`00474650`; −1 skips) it walks toward that neighbour; a
    stop other than its own hex scores `00414e30(unit, D = own hex, S =
    stop, 0)`'s `+0x2c` + 4 × `+0x38` (4358b5..43593a) + the stop's live VP.
    D is the unit's current hex, so the terrain terms are the current hex's
    as entered from the stop; only the VP term reads the stop (possible
    argument-order quirk, needs a ruling if ported). Best by strict `>`
    (43593d `jle`), seeded −99999; returned only when the baseline is
    strictly lower (435959 `jge` → 99999).
  - Class 5 (Cavalry). `00434230([0x519e74] attacker hex, [0x519e70]
    defender hex)` (43596f..43597c), the direction from the attacker toward
    the defender (`hexFacingDirection`), then `00434d70(own hex, dir, 3)`: up
    to three `004747e0` steps on in that direction, stopping at an off-board
    step (99999 or −1). It walks toward that hex and returns the stop even
    when it is its own hex.
    The combat hexes are whatever the last attack left; order 8 runs at the
    end of the queue, so after the other planned attacks. The port does not
    keep them past an attack.
  - Classes 0xb/0xc (naval). `0043ba70` (ported: `findOwnedObjectiveHex`),
    else `0043b910` (unported; it scores every hex in a 200-point flood with
    `00438030`, also unported). Naval units dispatch 0.6% of computer
    orders in the sweep (3,373 of 537,899).
- **`00438640` ×1 (`438752`): `ai_DrlRedirectNaval` (#17).** Callers `43642e` and
  `43648e`, both in `ai_DrlRedirectOrder` `00436230`. It walks toward
  `0043a810(order, 0)`'s hex and stores the stop as an Attack target.
- **`0043a810` ×2 (`43a8c7`, `43a944`) (#17).** Every caller (`438701`, `43891a`,
  `438c25`, `439910`, `439ca5`, `439e9b`, `43a0b1`, `43a1c9`, `43a41d`,
  `43a554`, and itself at `43a9d7`/`43aa36`) is a redirect sub-handler.
  Floods at 10 × distance, walks; within 9 hexes it repeats with
  `[0x4f40f8]` set.

The port sends redirect-bound orders (6, 7, 9, 0xa, and 3 for classes
2..6/0xb/0xc; `475b6f..475bc1`, `redirectsBeforeSelectable`) straight to the funnel walk
instead of `00436230`. That is #17's stand-in for the whole tree, so these
three sites are part of #17's port. The order-8 edge, case 8 and
`00435700` are not in that tree (#454): porting them needs the attack-MP question
first (does an attacker keep MP the original's 0044a670 says it can use?).
With the port's MP = 0, only the MP < 2 edge would fire, after every
successful AI attack: a move to the unit's own hex that clears entrenchment
(14,145 of the 74,483 attackers were dug in), or Dig In at the queue's end
when no path reaches the target.

### Order 0x47: a routed unit's Rally (Stage 54, #116; Stage 57, #302)

Pins: `re/export/stage54-evidence/pins-s54-ai.md`, `re/export/stage57-evidence/pins-s57-rally.md`. An AI order for a unit routed when the order is
dispatched (`+0xac == 2`) becomes 0x47 at one of two gates ahead of every move, attack, rest and dig-in
(all 15 callers of `00476e60` closed in the pins): `ai_DrlRedirectOrder` at `436274`, or
`ai_DrlExecuteOrder` at `475c36`, which only an order that passed the selectable test at `475bf2` reaches
(one that fails becomes action 1, see below). The 0x49 terminator passes both. The turn loop `00475740` calls the executor (`47577f`), then
the funnel through `00476e50` (`47578d`) with the same record. The funnel's case 0x47 selects the unit and
calls `0047b6f0(row 3 | 7, zone 0x35d | 0x35e)`, which in a battle goes to `input_HandleUnitActionClick`
`00417d20`. For a routed unit that is the manual Rally (orders.md §1a). The AI answers the Rally question
0x70 in `00477660` (`477799..4777cd`): Yes when `g_SideMoralePool[0] >> 2 > cost` (`[0x4fd4cc]`). The
side test at `4777ab` is dead (`sar` resets the flags), so the Confederate pool is used for either side.

The two gates differ (Stage 57). Actions 6/7/9/0xa, and 3 for type classes 2/3/4/5/6/0xb/0xc, go to
`00436230` (`475b6f..475bce`), which rewrites first thing (`436274`): such a routed unit always rallies.
Every other order meets `ai_DrlIsUnitSelectable` `00475930` at `475bf2` first (current side, on the board,
`0044a670` says it can still act); failing it, the order becomes action 1 (`475c10`): no select, no Rally.
Only past it does `475c36` rewrite to 0x47. The funnel's prologue refuses a unit not of `g_CurrentPlayer`
on either path. The cost the AI compares is the one the question names, `[0x4fd4cc] =
roundHalfAway(men * k * 0.1)` (k = the winning roll, or 5 on failure; `463c4d..463c6b`, `463d25..463d48`),
not the truncated `00463aa0` estimate the "too low" gate uses. A No builds no command (`463d19`, `463de2`):
the unit keeps its MP and stays routed. Nothing is shown: the 0x66 refusals are audience 3 (`483f55`) and
the 'Y' result notice (`0044c850`) audience 0 (`483f28..483f3e`), both answered silently on the
computer's turn. `[0x4fd4cc]`'s other writers, `0042719c` (`FUN_00427070`, dead) and `0047b8b4`
(`0047b6f0`'s `g_ScenarioLoaded == 0` branch), are not on this path.

In the port (#317), `AiTurnDriver::dispatchOrder` applies this split before checking routed status.
Failure at `475bf2` skips even an unrouted unit, including the formation and Rest fallbacks for Dig In.
For a routed unit that reaches the funnel (#302), the driver selects and calls `BattleScreen::aiRally`,
which uses the panel click's
`manualRallyRequest` / `commitRally` with `computerAcceptsRally` (orders.h) for 0x70. Ruled a deviation
(#302, deviations.md row 33): the answer reads the computer's own side's pool. The paid Charge's confirm
uses the same 0x70 answer, so it reads the attacker's own pool too (`computerAcceptsMoraleSpend`).

### Follow-up semantics: `g_AiOrderResult`

The sole writer, `FUN_00477660` (drlai.c), stores its input code verbatim
into `g_AiOrderResult` for most inputs (including all three tested
constants). Pinned this pass:

| value | meaning | follow-up (both `ai_DrlExecuteOrder` and non-Drl `ai_ExecuteOrder`) |
|---|---|---|
| `0x71` | RETRY | non-Drl dig-in (action 4) only: re-trace as 0x48 then re-issue action 4 again |
| `0x72` | NEXT | target hex rejected: `ai_DrlFindAdjacentFreeHex`/`FUN_004c37e0` finds an adjacent alternate; re-issue as Attack(3) there |
| `0x75` | ABORT-and-relocate | unit judged "too weak" at its current hex (leaked string `'Ai unit (%d) in hexnum (%d) is too w...'`); `ai_DrlFindFallbackHex`/`FUN_004c3570` rings outward (1-2 hexes) for a free legal hex; re-issue as Attack(3) there. **Dead in the DRL engine (Stage 54):** no `00483e50` call passes 0x75, and `00477660` is reached only from `00483e50` (`4841e7`), so `g_AiOrderResult` never reads 0x75 (`re/export/stage54-evidence/pins-s54-ai.md` P1) |

### The MP stash `[0x4fd4d4]` (#237)

Bytes, with the decompile as a lead. `.data` starts it at −1 and `[0x4fd4d0]` at 0. `004c09f0` resets it to
−1 (scenario/save/interlude reset).

- **Fill.** `00476e20(unit)` stores the unit's MP `+0xa0` only when the stash is −1 (`476e22`).
- **Consume.** `0045d060(unit)` writes the stash into that unit's `+0xa0` and resets it to −1 (`45d087..45d0a4`).
  It runs only while `[0x5f4e58]` (autoplay) is set, `[0x5e069c]` (modem) is 0 and `[0x4fd4d0]` is 0
  (`45d060..45d079`). In single-player play the gate is open whenever `ai_DrlExecuteOrder` (`00475b00`) runs.
  `[0x4fd4d0]` is 1 only around the funnel's end-of-half call (0x49), which fills nothing.
- **Fill sites.** All are in `00475b00`: `4760e0`, `47617f`, `476207`, `476290`, `4763f4`.
- **Consume sites.** `00475b00` has `476116`, `476147`, `4761ae`, `476266`, `47642a` and `476437`. Two more
  are elsewhere:
  - `0045c1e0` at `45c2c2`, after its flood and before the step loop. A trivial stop (the unit's own hex,
    −1 or 99999) returns at `45c250..45c267`, before it.
  - `state_ValidateMoveOrder` at `45be0c`, on the human click path, where the gate is closed.
- **Pairing.** Each fill is consumed on every path out of the same block, under the same condition:
  `4760e0`/`476116`, `47617f`/`4761ae`, `476207`/`476266`, and `476290`/`476437`, with the `0x72` retry's
  `4763f4`/`47642a` inside the last. So the stash is −1 at every order boundary.
- **The non-DRL twin.** It has its own pair, `004c1fb0`/`004c2270`, over `g_UnitBattleData` `+0x70+0xc`,
  and runs only when `g_ScenarioLoaded == 0`. It is dead in a battle (this file, "Handoff to combat").

**What the stash does.** Only `476290..476437` can execute a command between fill and consume: the funnel
calls at `4763b1` and, on a `0x72` result, `47641d`. The other two windows hold only `ai_DrlSelectAndSyncUnit`
(`004758a0`). It sends the funnel order 0x4a, which selects the unit and pumps music (`477398` → `004175e0`, `4773a0` → `004afef0`)
and submits no command. Funnel case 3 (`4773b1..`) attacks only when
`004752d0` classes the target as enemy-held (`47741a`, 2 = the first occupant is the other side). Otherwise
it submits `'M'`. The `'M'` reaches `0044d4e0` → `0045c1e0` → `45c2c2`, which writes the stash back onto
the same unit. Nothing between the fill and that write changes the MP, so the restore leaves the MP as it
was. So on a move the stash changes nothing.

**Which target hex the window gets.** It cannot be enemy-held for actions 3, 0x4b and 0x4c, or on the
`0x72` retry:

- **3 and 0x4b.** On a playable target (`004782e0` = `00475620`), `00475a20(unit, target) != 1`
  retargets to `ai_DrlFindAdjacentFreeHex` (`476213..47625f`). `00475a20` is 1 only when `004dca30` admits
  the hex. `004dca30` refuses two occupants (`4dcaa5`) and a lone occupant of the other side (`4dcb05`).
  So an enemy-held target is always swapped for a free one.
  - An off-map target is kept untested. No unit can stand there. The 213 corpus scenarios place none of
    their 13,332 on-board units on an `00475620`-rejected hex (pinsA scan). Movement, flight and retreat
    test both endpoints with `00475620` (`0045e900` `45e90e`/`45e928`), and so do arrival and
    relocation (`004dca30` `4dca49`).
- **0x4c and the `0x72` retry.** Both take `0043c120`, which returns only `004dca30`-admitted hexes.
- **6, 7, 9 and 0xa.** These never reach this body: they are redirected at `475b6f..475bce`. The redirect
  tree calls the funnel directly, outside any fill.

**Action 2 is never queued, so the window never holds an attack.** Action 2's target comes from
`ai_DrlBuildCombatLine` (`00477b90`, one caller, `475e27`), which would not rule out an enemy-held hex:

- **Ranged units** take `00477e50`. It returns a hex admitted by `00475a20`, or `0043c120`'s result
  (`477f36`).
- **Melee units** (weapon `+0x8c` < 2, `477cb8`) walk the line table at `0x5f4f50`. The test at
  `477cfb..477d1b` passes `00475a20` a dword from `[esp+0x38+4i]`. Nothing in the function writes that
  local array: every store, and every out-pointer it passes, is below `+0x38`. The hex it returns
  (`477d00..477d32`, `00475510` on the table's col/row) is untested, so it could be enemy-held.
- **The visible sign.** `477c7b` calls `util_ShowMessage` (`00483da0`) unconditionally. That is
  `MessageBoxA(GetFocus(), "AI ERROR: Cannot build Combat Line based upon ...", .., MB_YESNO |
  MB_ICONINFORMATION)` (IAT `0x7e1754`/`0x7e17d4`, `483e0e..483e15`;
  `re/export/pinsA-evidence/iat.py`).

But nothing queues action 2:

- **The only call that pushes it** is `ai_DrlEmitGroupOrders` at `4a7ebe`, in the decision-value-2 arm, of
  the 25 `004a8580` callers checked by their pushed action. That arm runs only when the phase's decision
  value is 2.
- **Where the decision value comes from** (`4a7c8b..4a7dbb`):
  - group `+0x28` in phase 0;
  - group `+0x2c` in phase 1;
  - 6 in phase 2;
  - the posture overrides 6, 0xc, 0xb and 0xd;
  - the Rest override 5.
- **Group `+0x28`** is written in the DRL engine only with:
  - 1 (group 0 at reset, `4a7637`; `00486ebe`/`004a6dae`);
  - 5, 99999, 0xe and 8 (`0043b420`);
  - 6 or 8 by strategy 0 or 1 (`43b6cd..43b725`). For any other strategy value `43b6dd` stores the local
    that holds `00438370`'s enemy count (stored at `43b4af`). That arm is dead only because `0043af20`
    (`4a7678`, before this call at `4a7729`) leaves the strategy at 0 or 1 and asserts otherwise;
  - 9, 0xa and 0xd (`0043bbb0`);
  - 99999 (`0043be70`);
  - a copy of another group's `+0x28` (`43b5b7`).
- **Group `+0x2c`** is written only with 99999 (`43bfd3`). The `00487360`/`00488c00` writers belong to the
  dead non-DRL engine.
- **No immediate 2.** A whole-`.text` scan finds no immediate store of 2 to any `+0x28`/`+0x2c` field
  outside two stack locals.

So the decision value is never 2, and the "AI ERROR" box never appears in play.

**Verdict (#237).** The stash is never live during an attack. On every path it restores the AI unit's own
MP unchanged. The DRL fill only saves the MP (`476e29..476e40`); the non-DRL twin `004c1fb0` also writes
30000 into the field (`4c1fd5`). No flight or retreat, in or out of an attack, ever takes it. The port keeps no stash,
and needs none. The port's planner cannot reach its own `kMoveToCombatLine` arm either: no `AiGroupOrder`
value is 2.

## Half-turn pacing (Stage 7 Task 11)

The full loop, end to end, confirmed by reading `ai_DrlProcessTurn`,
`state_StartSideHalf`, `state_AdvanceTurnLocal`/`state_AdvanceTurnCampaign`,
and `FUN_0042c4a0` (scenario-start setup) directly:

```
main_IdleTick (004d2e70)              gate: DAT_005f44d4==0 (no modal box up)
  ai_ProcessTurn (004c0a20)           gate: g_AiAutoPlay set, reentrancy DAT_004f2798==0
    ai_DrlProcessTurn (00475740)      ONE order per idle tick:
      ai_DrlGetNextOrder    (004757d0)  fetch (skips orders with skipFlag set)
      ai_DrlExecuteOrder    (00475b00)  interpret + (usually) call the funnel itself
      FUN_00476e50                      call the funnel AGAIN, unconditionally,
                                         on the (possibly self-rewritten) record
      ai_DrlAdvanceOrderIndex (00477630) trace phase 0x4a, g_AiCurrentOrderNum++
```

**Who starts the half, and when.** `state_StartSideHalf` (0042af70) is the
single call site for `ai_SetupTurnOrders` → `ai_DrlSetupTurnOrders`
(004a6e70) — confirmed via `callgraph.txt` (only caller besides a secondary
resupply-triggered re-setup at `004c02d0`, itself called from
`state_AdvanceTurnCampaign`'s tail). `state_StartSideHalf` runs from two
places: `FUN_0042c4a0` (the unshipped `.scn` start) and
`state_AdvanceTurnLocal`/`state_AdvanceTurnCampaign` (every turn/phase flip,
and the first half of a shipped battle: the `.NSC` loader `00405080` calls
`004bf710(0)` at `40567c`; turn-display.md "Computer turns and the HUD"), always right after `g_CurrentPhase`/`g_CurrentPlayer` are
updated and `g_AiAutoPlay` is recomputed for the new half (see seat
encoding below).

**What ends the half.** Not a UI command tag — a direct function call. In
`ai_DrlProcessOrderMessage`'s case 0x49 (terminator): if
`g_AiCurrentOrderNum+1 < g_AiNumOrders` there's more to do (insert
housekeeping via `ai_DrlAppendOrder`); **otherwise** (last order was the
terminator) it sets a reentrancy guard and calls
`state_AdvanceTurnLocal()` or `state_AdvanceTurnCampaign()` (picked by
`g_ScenarioLoaded`) directly — the same functions a human's "End Turn"
click reaches. This closes the loop: `ai_SetupTurnOrders` (called from
`state_StartSideHalf`, itself called from the turn-advance functions) fills
the queue, and processing the queue's own terminator calls right back into
those same turn-advance functions.

**Bulk-resupply / notification modals during an AI half — RESOLVED, not
skipped, not literally shown either: silently auto-answered.**
`state_AdvanceTurnLocal`/`state_AdvanceTurnCampaign` both route their
end-of-half notifications through one shared dispatcher, `FUN_00483e50`
(a modal-message wrapper — takes a message id, an "audience" class
`param_2`, and a format string). Its body computes whether the CURRENT
context needs a **real dialog** or a **silent auto-answer**: when
`FUN_00486e00` ("is_ai_game_type()", confirmed by its own debug-string
placeholder in `s_message_id__d__Modem___d___smg___004f95bc`) reports a
single-player/AI-eligible game type and it's the computer's half
(`ai_IsAutoPlayEnabled()`), the function skips window creation entirely and
calls **`FUN_00477660`** (the `g_AiOrderResult` writer, doubling as the AI's
auto-answer) instead — guarded by its own assert,
`need_ai_response_to_mesg` (strings.txt `004f9544`). Only when that
computed "needs a real window" flag is set does it fall through to
`ui_MsgBoxCreate`/`FUN_0047bff0`. **Prose simplified above** — the real
gating logic is a nested tangle of `FUN_00486e00`/`ai_IsAutoPlayEnabled`
calls keyed on the `param_2` "audience class" argument (several branches
per audience value, network vs local, whose-turn checks); read
`FUN_00483e50`'s own body directly before porting this, don't rely on this
paragraph's summary. **Verdict for Task 14:** the original
does not show a blocking modal during an AI half; it silently resolves it
via this same dispatcher, so the port's turn driver should synthesize an
equivalent auto-answer for its own end-of-half prompts (bulk-resupply
included) rather than opening a real dialog and waiting on it.

### Intelligence notice and message-bar strings (#18)

0041a570 loads 656 into slot 0x1e7. Its only direct reader (4bfd41,
address 5e124c) is in the half-start routine. 004493b0 arms 4fd490 on
briefing creation unless 4fe46c is set. The tent sets that exclusion
(004caeb0, 0x67). The menu (004d03b0, 0x9ca1) leaves it clear.
4bfd26..4bfd57 checks the arm, game type (00486e00) and autoplay
(004c0a10), then calls 00483e50 with audience 2. 4bfd5a clears the arm
regardless of who opened. A human opening consumes it silently.
For message 0x78, 00483e50 passes 30000 ms to 0047c010, which sends
Enter when time expires. An earlier acknowledgement closes it normally.

665, “Enemy Attack Imminent”, is loaded into slot 0x1ef (41c541..41c54f).
There is no absolute reference to 5e126c in WIN95/Cwg2.exe. The three
callers of the indexed AI message-bar writer 00434b70 pass constants
0x1ec (004a6e70), 0x1ed (0044d4e0) and 0x1ee (00475740). The other push
of 0x1ef at 49eb8a supplies a source line to the save writer. No AI
message-bar path displays 665.

## Seat encoding: `g_AiAutoPlay` and who is "the computer" (Stage 7 Task 11)

**`g_AiAutoPlay` is not a persistent seat marker — it's a transient
per-half flag recomputed at the start of every half-turn.** The real "who is
AI" decision lives in `g_GameType` (already partially pinned,
campaign.tsv), crossed with `g_CurrentPhase` (`0x3a0`=side 0's half in
progress, `0x3a1`=side 1's half in progress). Both `state_AdvanceTurnLocal`
(004c4050) and `state_AdvanceTurnCampaign` (004bf710) contain the identical
decision (standalone-battle values vs their `+10`/`+0xa` campaign
counterparts):

| `g_GameType` | meaning | `g_AiAutoPlay=1` when |
|---|---|---|
| `0` (standalone) / `10` (campaign) | human plays the first player (loader 4055e7..4055fe, 40c502..40c519: type 0 iff g_ScenFirstPlayer == local side) | `g_CurrentPhase==0x3a1` (the second half) |
| `1` (standalone) / `0xb` (campaign) | human plays the second player | `g_CurrentPhase==0x3a0` (the first half) |
| `2` (standalone) / `0xc` (campaign) | Computer vs Computer | always (both halves) |
| `3` (standalone hotseat) | two human players | never (`FUN_00486e00`, "is_ai_game_type()", returns 0 for this value — no AI ever runs) |

**Where the seat gets assigned.** `state_ProcessMenuCommand`'s menu handler
(004d03b0) sets both fields together from the player's setup-screen choice:
command `0x9cac` → `g_GameType=0; g_LocalPlayerSide=0` ("play side 0");
`0x9cad` → `g_GameType=1; g_LocalPlayerSide=1` ("play side 1"); `0x9cab` →
`g_GameType=3` (hotseat, no `g_LocalPlayerSide` write). **Correction (Stage 47, #252):** no menu,
accelerator or code posts `0x9cac`/`0x9cad`; the live side pick (`004d7fb0`, `004d72d0`, `004d8290`)
writes `[0x506f04]` and `g_CampaignSideFlag` only, so in single-player `g_LocalPlayerSide` stays 0. **First write of
`g_AiAutoPlay`** in a shipped battle is `004bf710(0)` from the `.NSC` loader
(`40567c`, turn-display.md). The unshipped `.scn` start, `FUN_0042c4a0` (calls
`save_ReadScnFile` then `state_ChangePhase(0x3a0)`), writes it too: if `g_GameType` is in
`{1,2,0xb,0xc}` it sets `g_AiAutoPlay=1` before the first `state_StartSideHalf`
— i.e. exactly the modes where the computer opens (human plays side 1, or
CvC). **Every subsequent half** re-derives it fresh in
`state_AdvanceTurnLocal`/`state_AdvanceTurnCampaign` per the table above,
right after the phase/player flip and before `state_StartSideHalf` runs.
Task 15 (entry split) should mirror this exact per-half recomputation, not
cache a single boolean at scenario start.

## Strategy layer (newai.c)

`ai_CalculateGlobalStrategy` (0043af20) picks **Attack(0) vs Defend(1) per
side** into `g_AiGlobalStrategy` (005df2b8, int[2]; 99999 = NAI_GLOBAL_NONE,
asserted never left there). **CORRECTED (Stage 7 Task 12 fix round) — the
polarity was previously written backwards (Attack=1/Defend=0) in this note
and in both `g_AiGlobalStrategy`'s and `ai_CalculateGlobalStrategy`'s own
`functions.d`/`globals.d` rows.** Evidence: the function's own final debug
dispatch (`0043b209`-ish tail) selects between two pre-built debug strings
via `&local_50 + strategy*10` (pointer arithmetic over `undefined4`
elements, so `*10` = a 40-byte stride) — `local_50` holds "AI Strategy will
be Attack" (built first, lower stack address) and `local_28`, exactly 40
bytes higher, holds "AI Strategy will be Defend"; `strategy==0` selects
`local_50` (Attack), `strategy==1` selects `local_28` (Defend). Inputs:
`vp_ratio`, `vp_hex_ratio` (ai_CalcVpHexRatio 0043b2f0), `men_ratio`
(ai_CalcMenRatio 0043b250) compared against `g_AiGlobalAttackThreshold`; a
`_rand()%100 < g_AiGlobalChangeChance` gate (rng_RandCrt `004df000` — see
[rng.md](rng.md)) gates changes to the standing strategy.
`ai_AssignGroupOrders` (0043b420) then propagates the global strategy down
to each group's order through the HQ/group change-chance gates.

### Opening strategy and revisions (#171, 0043af20)

`orig_VP` (007d24f0) copies the scenario's `VP=` at 405739/40573e and 405bcd.
The save writes it at 40a0c5 and reads it at 40ac1f. Older port saves recover
the pair from the scenario. The hint (005df2a8) starts unset (99999) each
call. Own positive starting VP gives Defend (1), own zero with positive
opposing VP gives Attack (0), and all other pairs leave it unset
(43af75..43afaa). Its consumers are local to this function.

- Through turn 1 the hint replaces the standing strategy (005df2b8,
  43b06d..43b083). A concrete value is final (43b16c..43b16f).
- Later the Defend hint proposes Attack if men ratio exceeds 1.2 times
  the attack threshold or the live VP ratio is below 1. The Attack hint
  proposes Defend if men ratio is below threshold and live VP ratio exceeds 1.
  The VP ratio divides the live 004ec1a4 totals, own over opponent, or
  1000.0 for zero denominator (43afc3..43afe0). Ratios are doubles, the
  threshold a float and the multiplier a double at 004ea178.
- With no standing strategy (43b095..43b134), use a successful proposal
  directly. Otherwise fall back to Attack when men ratio meets threshold
  or the owned-hex ratio (0043b2f0) is at most 1, else Defend.
- With a standing strategy (43b175..43b203), an unsuccessful hinted test
  keeps that strategy. Only an unset hint uses the fallback. A different
  candidate alone draws `rand()%100` and applies below the change chance.

### aiprefs.txt parameters

`ai_ReadPrefs` (0043c430) opens `aiprefs.txt` and parses each key into a global
— these are the AI's designer-exposed tuning knobs:

| key (aiprefs.txt) | shipped value | global |
|---|---|---|
| global attack threshold | 1.0 | `g_AiGlobalAttackThreshold` (005de3c4, float) |
| global change chance | 50 | `g_AiGlobalChangeChance` (005df2c4) |
| hq order from global change chance | 50 | `g_AiHqOrderFromGlobalChangeChance` (005e01ac) |
| group order from hq change chance | 50 | `g_AiGroupOrderFromHqChangeChance` (005de3c0) |
| defensive VP weight | 10 | `g_AiDefensiveVpWeight` (004f1a88) |
| defensive morale weight | 15 | `g_AiDefensiveMoraleWeight` (004f1a8c) |

The values above are the **shipped** `gamefiles/WIN95/aiprefs.txt` contents,
not binary defaults: only `g_AiDefensiveVpWeight`/`g_AiDefensiveMoraleWeight`
(004f1a88/004f1a8c) are static-initialized (to 10/15); the other four are
.bss zeros, and `ai_ReadPrefs` returns early on file-not-found **without
setting defaults** — with `aiprefs.txt` missing, the attack threshold and all
three change chances are 0. Stage 6/7 fidelity note: a byte-exact port must
reproduce this missing-file behavior rather than baking the shipped values in.

## Planner decisions (Stage 7 Task 12)

Opens the DRL planner twin (drlaibrn.c) that Task 11 deliberately left
opaque. Ghidra/notes-only pass — no engine code. Fidelity rule applied
throughout: exact where readable, bounded dig then flag on genuine walls.

### DRL planner skeleton: `ai_DrlSetupTurnOrders` (004a6e70) mapped

Seven real steps (not the local path's four — this is a separate sequence,
own addresses). **CORRECTED (Stage 7 Task 12 fix round, nit):** was
mis-summarized "Six" — the gate (step 1) and the trivial status-text
lookup (step 2) are genuine, separate steps and the list below has always
enumerated seven.

1. `FUN_004756c0` — gate: `DAT_005e069c==0` (the main-loop quit flag,
   already pinned skeleton.md/state.md — nothing AI-specific) AND
   `g_AiAutoPlay!=0`; returns early otherwise.
2. `FUN_00434b70(0x1ec)` — a resource-string-cache lookup (status-bar
   text, the same family as the per-tick AI status text at slot `0x1ee`
   this lane already knew about) — not decision logic.
3. `ai_DrlResetGroupTable` (004a7610) — re-aims `g_AiGroupTable`
   (`DAT_005df2c0`) at this turn's active side's table and resets it —
   see "Group table" below.
4. `ai_DrlPlanGroupOrders` (004a7660) — strategy calc, group formation,
   and per-group order assignment — see "Group formation" and "Strategy
   → group order propagation" below.
5. `ai_DrlDumpOrderStats` — stats, unopened (unchanged from before this
   pass).
6. `ai_DrlEmitGroupOrders` (004a7bb0) — walks every active group and
   emits the actual per-unit `Cwg2AiOrderRec`s via `ai_DrlAppendOrder`
   (004a8580) — **the per-decision arithmetic**, see below.
7. `ai_DrlTraceAllOrders` (00477b60) — trace-dumps every built order
   (`ai_TraceOrder(0x46, ...)`), debug-only.

Group 0 is a deliberate placeholder: `ai_DrlResetGroupTable` seeds it
active (`+0x4=1`) with a phase-0 default action of `1`, and action `1` is
confirmed a no-op on both sides of the executor — `ai_DrlExecuteOrder`'s
switch declares no case for it (falls to `default: return;`), and
`ai_DrlProcessOrderMessage`'s own switch has an explicit `case 0x1: break;`
(00476e60.c). It is never cleared by the per-turn reset loop (which only
zeroes groups 1–49's `+0x24`), and stays a no-op bucket until
`ai_AssignGroupOrders` overwrites it.

### Group table persistence (Stage 7 Task 13 fix round — code-confirmed)

**Groups are stable, multi-turn entities — NOT rebuilt from scratch every
call.** Direct read of both bodies (`re/export/decomp/004a7610_FUN_004a7610.c`,
`0043be70_FUN_0043be70.c`), correcting Task 13's original port pass, which
assumed (unstated, never actually asserted by this note) that every
`ai_DrlSetupTurnOrders` call re-clusters every unit from an empty table:

- `ai_DrlResetGroupTable` (004a7610) re-aims the table pointer for the
  active side, force-seeds group 0's own `+0x28=1`/`+0x4=1` (the existing
  placeholder note above), then loops groups 1–49 zeroing **ONLY `+0x24`**
  (`*(DAT_005df2c0 + iVar1 + 0x24) = 0`) — no other field of any group,
  including `+0x4` (active), is touched by this function. `+0x24`'s own
  role stays untraced (the table below's existing "not otherwise traced"
  note is unaffected by this finding).
- `ai_DrlFormGroups` (0043be70) only clusters new members into a slot whose
  `+0x4` (active) reads **0** (`if (*(int *)(DAT_005df2c0 + iVar3 + 4) ==
  0) { ... }`, the function's own top-level per-slot gate) — an
  already-active slot is skipped entirely, its own membership/posture/order
  left completely untouched by this pass. The function sets `+0x4=1` when
  it DOES claim an empty slot (one line inside that gated block) and
  nowhere else ever writes 0 back into `+0x4` for groups 1–49 (exhaustive
  read of this function's own body) — so once formed, a group stays
  `active` for the rest of the battle, regardless of whether its members
  later die (no cleanup path found this pass — a genuine, still-open gap:
  a fully-depopulated group is never reaped, just never re-populated
  either, since its slot no longer reads `+0x4==0`).
- Net: `ai_DrlFormGroups` only ever grows the roster of a side's groups
  (new members join by filling still-empty slots), never reshuffles an
  existing one. `ai_AssignGroupOrders`'s own "applied immediately if the
  group had no prior order" branch (already documented below) is the
  DIRECT consequence: a freshly-claimed slot's `+0x28` still reads its
  `ai_DrlFormGroups`-seeded `99999` (NAI_GLOBAL_NONE) the first time
  `ai_AssignGroupOrders` sees it, while an already-active group's `+0x28`
  holds a real prior order and takes the function's OTHER (gated) branch —
  the two branches are keyed on this SAME 99999-sentinel distinction, not
  two independently-designed code paths.

### Group table: `g_AiGroupTable` (`DAT_005df2c0`)

Two fixed 50-record (`MAX_AI_GROUPS`=0x32) tables exist, one per side
(`&DAT_005de3d0` side 0, `&DAT_005df2d0` otherwise); the pointer is
re-aimed each turn, not copied. Stride 0x4c. Fields pinned this pass (see
also `globals.d/ai.tsv`'s `g_AiGroupTable` row):

| offset | field | evidence |
|---|---|---|
| `+0x04` | active | nonzero = group has members; read throughout |
| `+0x0c` | objective/target hex | written by `ai_AssignGroupOrders`/`ai_AssignDefensiveGroupOrder`/`FUN_0043b8b0`'s combat-line pick (`FUN_00435120`); consumed as a `targetHex` source by several `ai_DrlEmitGroupOrders` arms |
| `+0x14` | objective/target hex (synced copy) | `FUN_0043b8b0`/`ai_AssignDefensiveGroupOrder` copy `+0xc` here whenever they recompute it; the two track together, not independently observed to diverge |
| `+0x20` | posture/class code | set once at group formation (`ai_DrlFormGroups`, below) from five terrain/composition predicates; consumed by `ai_DrlEmitGroupOrders`'s and `ai_AssignDefensiveGroupOrder`'s posture switches |
| `+0x24` | per-turn accumulator | zeroed for groups 1–49 at reset; not otherwise traced this pass |
| `+0x28` | current order code | the dynamic per-turn "what is this group doing" value — enum below; doubles as `ai_DrlEmitGroupOrders`'s phase-0 default action selector |
| `+0x2c` | phase-1 default action selector | same role as `+0x28`, one phase later; not independently observed written outside `ai_DrlFormGroups`'s `99999` init |
| `+0x30`/`+0x34` | phase-0 unit-list count/pointer | pointer targets a 0x8c-byte (35×uint32) buffer of unit indices, allocated per-group by `ai_DrlFormGroups` (`FUN_004df330(0x8c,1)`) |
| `+0x38`/`+0x3c` | phase-1 unit-list count/pointer | same shape, second buffer |
| `+0x40`/`+0x44` | phase-2 unit-list count/pointer | same shape, third buffer; `ai_DrlEmitGroupOrders`'s phase-2 pass hardcodes its action selector to `6` rather than reading a `+0x2c`-equivalent |

**Phase-1/phase-2 population — VESTIGIAL on the live DRL path (Stage 7 Task
13 fix round).** `ai_DrlFormGroups` (above) only ever WRITES the phase-0
buffer (`+0x30`/`+0x34`) — its clustering loop has no analog for `+0x38`/
`+0x3c`/`+0x40`/`+0x44` at all, confirmed by direct read of its own body
(`0043be70_FUN_0043be70.c`). The ONE function this pass confirmed touches
ALL THREE phase buffers by address, `FUN_004a7890` (direct read,
`004a7890_FUN_004a7890.c`), is **removal-only**: given a unit index being
retired (destroyed/removed from `g_UnitDataTable`), it scans all three
buffers of every active group hunting a match to delete, then
decrements every index greater than the retired one across all three
buffers (a "shift indices down" renumber, matching its analogous scrub
of `g_AiOrderQueue`'s own `unitNum` field and two other unit-index
globals, `DAT_005e1730`/`g_DefendingUnitNum`, in the same function) — no
INSERTION logic anywhere in its body. Net: this pass found no DRL-path
writer that ever POPULATES phase-1/phase-2 with new members — only a
function that removes/renumbers whatever might already be there. The
review round that surfaced this also flags the `0048xxxx`-range functions
occasionally seen touching similarly-shaped phase-list buffers as
belonging to the DEAD local (non-DRL) planner twin, not this lane's live
path — not independently re-walked by this note's own pass, attributed
here rather than re-derived. Consequence for the port: a from-scratch
implementation that only ever populates phase-0 (as this lane's own Task
13 port does) is not merely an approximation of an unopened mechanism —
it may be the CORRECT reading of the live DRL path's own actual behavior
(phase-1/phase-2 permanently empty), pending a future pass that traces
`FUN_004df330`'s three per-group allocation call sites (0043be70's own
"allocates the three phase-list buffers" line) forward for any INSERT
found this pass missed.

**Posture code (`+0x20`), fully enumerated via `ai_DrlFormGroups`'s
formation predicates — interiors OPENED this pass (Stage 7 Task 12 fix
round, corrects the initial pass's "none opened" flag):** default `0x7d2`
(2002) at creation; overridden (checked in this order, later wins, no
early exit) by five predicates, each keyed on the group's own phase-0
member list (`+0x30`/`+0x34`):

| predicate | → posture | reads (objdump/decomp-verified) |
|---|---|---|
| `ai_DrlGroupOrgEchelonFlagCheck` | `0x7d5` | `DAT_004ec18c==3` AND the group's first unit's org (`g_OrgTable+0xd4`, keyed by the unit's org-id field `unk_0x4+4`, stride `0xe8`) `==1`; OR `DAT_004ec18c==2` AND that org field `==0` — an org-echelon-flag match/mismatch test. **Cross-lane tension, flagged not resolved**: `DAT_004ec18c` is documented in battlefield.md (port-fix rationale, commits 88347a1 et al.) as a scenario-editor-only setting (the down-to-regiment-level checkbox, `ui_ScenEditDlgProc`/`FUN_00471310`) with no writer on the real battle-load path, defaulting to a static value the port fixed to Corps level (algebraically `0`). A fresh, comprehensive grep of every `DAT_004ec18c` reference this pass (29 functions across combat/render/input/AI/UI) confirms that claim's WRITE side (writers are exclusively the three `ui_ScenEdit*`/`FUN_00471310` editor functions) but also shows the value is READ pervasively in live gameplay code (`combat_DrlAttackSeverity`'s supply-tier gate, `combat_FireEstimateFor{Own,Enemy}Unit`, `combat_DrlSetupCombatVariables`, `input_HandleMapClick`, `sprite_DrawUnit`, and now this AI posture predicate). If the battle-load-path value genuinely stays at its static default (not confirmed by this bounded pass — would require checking whether `save_ReadScnFile`/the `.SCN` format itself can carry a nonzero value, which was NOT checked here), this predicate's `0x7d5` branch is practically unreachable in ordinary scripted-scenario play; Task 13 should verify before assuming either way rather than silently porting one behavior. |
| `ai_DrlGroupHasRangedUnit` | `0x7d6` | any unit in the group has `g_WeaponTable[+0x8c]` (weapon range-class column, `g_WeaponTable`=007d0fc8, stride `0xdc`, indexed via the unit's weapon id at `unk_0x4+100`) `> 1` — "group has a ranged-capable unit." Note this `+0x8c` is `g_WeaponTable`'s own field, reached via a genuine weapon-id indirection — a DIFFERENT storage location from the direct `g_UnitDataTable[unit]+0x8c` field `ai_DrlEmitGroupOrders`'s direct `ai_DrlAppendOrder` calls read (same offset number, unrelated tables, stride `0xf8` vs `0xdc` — resolves the ambiguity flagged in this pass's first round). |
| `ai_DrlGroupMajorityLightUnits` | `0x7d4` | more than half the group (fraction `> 0.5`, `_DAT_004ea568`, **raw-PE-verified this pass**: `.rdata` file offset `0xe8f68`, IEEE-754 double bytes `00 00 00 00 00 00 e0 3f` = exactly `0.5`) has unit-type-class (`g_UnitTypeTable[...+0x2c]`) in `{3, 5, 6}` — per combat.md's class legend, Specialist/Cavalry/Scout — "majority light/mobile units." |
| `ai_DrlGroupHasNavalUnit` | `0x7d7` | the group contains ANY unit of class `0xb` or `0xc` — Frigate/Gunboat (naval), per combat.md's class legend — matching the SAME two classes `ai_DrlSelfRepositionUnit`'s type-`0xb`/`0xc` arms special-case (tie-in: naval groups get both a distinct formation posture AND a distinct self-reposition rule elsewhere in this lane). |
| `ai_DrlGroupMajorityEngineer` | `0x7d8` | more than half the group has unit-type-class `==2` — Engineer — same `0.5` threshold constant as `0x7d4`'s predicate. |

`0x7d1`/`0x7d3` are never written by this function, so they originate
elsewhere: `0x7d3` is read as a transient "prioritize me" marker by
`ai_DrlEmitGroupOrders`'s own group-ordering pass (below), but no write
site for it was found this pass — a residual gap.

**Order code (`+0x28`) enum, assembled from `ai_AssignGroupOrders`,
`ai_AssignDefensiveGroupOrder`, and `ai_DrlFormGroups`'s init:** `5`=idle/
no-order (viability-gate failure); `6`=Attack; `8`=Defend; `9`=Defend-and-
fall-back; `10`=Defend-and-relocate-now (stronger than 9, also re-syncs
`+0x14` from `+0xc`); `0xd`=Retreat (posture `0x7d7` only); `0xe`=
Aggressive-attack (escalated-8); `99999`=none/dissolved.

### Group formation: `ai_DrlFormGroups` (0043be70)

Called once per side per turn from `ai_DrlPlanGroupOrders` with the list
of this side's ungrouped units (built by walking `g_NumUnits`, gating each
via `ai_DrlIsUnitSelectable` (00475930) and `ai_DrlIsUnitGrouped` (004a7b30) —
the latter linear-scans all 50 groups' three unit-list buffers for a
match). For each still-empty group slot: allocates the three phase-list
buffers, then clusters candidates — takes the first unclaimed unit,
computes a classification key via `ai_DrlGetUnitOrgGroupKey`
(`ai_DrlGetUnitOrgGroupKey`, 0043c0d0 — opened this pass), claims every other
unclaimed candidate sharing that same key into this new group's phase-0
list, up to the 35-slot cap. **One classification key = one new group.**

**`ai_DrlGetUnitOrgGroupKey` (0043c0d0) — CORRECTED (Stage 7 Task 12 fix
round): NOT the unit-type-class column this pass's first round guessed as
an approximation** (that guess is deleted). It's an **org-hierarchy
lookup**, not a unit-type lookup: a two-level fallback wrapper — tries
`FUN_0044ae70(unit)` first, and if that returns the sentinel `99999`
(`0x1869f`), falls back to `FUN_0044ad80(unit)` — asserting the final
result is in `[0, 0x1869e]` ("ID>0 && ID<NO_NOTHING", newai.c 0xcea). Both
sub-functions (opened this pass) read `g_OrgTable` (007d0fc4, stride
`0xe8`) at a `DAT_004ec18c`-selected offset — `FUN_0044ae70` reads
`+0x98` (`DAT_004ec18c==2`) or `+0xa0` (otherwise); `FUN_0044ad80` reads
`+0x90` (`DAT_004ec18c==2`) or `+0x98` (otherwise) — both indexed by the
unit's own org-id field (`unk_0x4+4`). These three `g_OrgTable` offsets
(`+0x90`/`+0x98`/`+0xa0`) were flagged "new to this lane" at the time this
paragraph was written — **SETTLED (Stage 7 Task 13 fix round):**
`docs/formats/org.md` already independently pins all three as `.ORG`
fields 15/16/17 (`corpsOrgId`/`divisionOrgId`/`brigadeOrgId`, the SAME
loader, `00408b70`, corpus-rejoin-verified 100%/100%/99.96%) — this lane's
own loader-cross-reference request, above, is now closed: `+0x90`=
corpsOrgId, `+0x98`=divisionOrgId, `+0xa0`=brigadeOrgId. Under the port's
own already-fixed `DAT_004ec18c`=Corps-level convention (battlefield.md,
algebraically 0, i.e. `!=2`), both sub-functions take their ELSE branch:
`FUN_0044ae70`'s primary lookup reads `+0xa0` (brigadeOrgId),
`FUN_0044ad80`'s 99999-sentinel fallback reads `+0x98` (divisionOrgId) —
i.e. the port's LIVE clustering key is brigade-level, falling back to
division-level only for a unit whose own org node has no brigade ancestor
(org.md: real for corps/division-level nodes, rare for the leaf/regiment
nodes real units attach to). This corrects Task 13's OWN first-pass port,
which substituted `corpsOrgId` (materially coarser, clustering whole
corps into one AI group) for lack of the settled offset identification
above. **Net effect: group formation clusters units by
shared org-chart ancestry (which higher-echelon org a unit ultimately
reports to), not by unit type** — the `ai_DrlSelfRepositionUnit`
type-switch comparison this pass's first round drew on was the wrong
analogy.

### Strategy → group order propagation

**`ai_AssignGroupOrders` (0043b420) — interiors opened this pass**
(previously Opaque-boundaries item 3's "not mapped"). Only touches `+0x28`
(never `+0x20`). Sequence: if the group's current order is 9 or 10, demote
to 8; a viability gate `FUN_0043b3e0()` (interior unopened) — on failure,
force `+0x28=5` and return (this pins "5" as the idle/no-order code). Then
an attrition read (`FUN_00435bb0`, unopened) and a reachability count
(`ai_DrlCountEnemiesWithinRange()`, same function `ai_DrlEmitGroupOrders`'s per-unit gate
calls with different arguments — see below) feed two escalation checks:
order `0xe` ("aggressively attacking") can be cancelled back to `99999`
(NAI_GLOBAL_NONE) if a float threshold (`FUN_00434fb0` vs `_DAT_004ea180`)
is exceeded and the reachability count is `>4`, logging "AI group %d (%s)
is no longer attacking because it engaged"; order `8` ("defending") can be
promoted to `0xe` if `rand()%100 < FUN_00475250()`-derived percentage and
the same count is `<6`, logging "AI group %d (%s) is attacking because
it's been sitting around too long" (both leaked strings, verbatim from
`strings.txt`, `0043b420`-attributed). The main order-selection block
(`FUN_0043b840`, unopened — described here only via its two observed
outcomes) either finds no HQ (`==99999`) and derives a candidate order
from `g_AiGlobalStrategy[side]` (`0`→`6` Attack baseline, refined via a
turn-count-derived value in a sub-path whose exact arithmetic is a
residual gap, flagged below; `1`→`8` Defend), applied immediately if the
group had no prior order or gated by `rand()%100 < g_AiHqOrderFromGlobalChangeChance`
otherwise (**confirmed aiprefs consumption site**); or finds an HQ and
copies the HQ's own `+0x28` down, gated by
`rand()%100 < g_AiGroupOrderFromHqChangeChance` (**second confirmed
aiprefs consumption site**) — both gates draw from `rng_RandCrt`/`004df000`
(CRT stream, consistent with [rng.md](rng.md)). A closing clamp: if the
group's posture isn't `0x7d5` and `FUN_0043bb30<0x32`, forces `+0x28=8`
(Defend) regardless of the above. **CORRECTED (Wave 7, `FUN_0043bb30`
opened — supersedes this section's prior "reachability count" label,
which was WRONG):** `FUN_0043bb30` is NOT a count of nearby enemies. It
walks the group's own `+0x30`/`+0x34` phase-0 unit array and returns the
ROUNDED AVERAGE of each member's absolute roster `+0x7c` (stat9, the
fire-readiness estimate, `[1,99]`) via `FUN_00475250` ==
`combat_DrlRoundToInt` (round-half-away-from-zero, combat.md's own
raw-disasm pin). So the real reading is "can't project attack far enough,
defend instead" only in the sense of the group's own average readiness,
not proximity/resistance — see `re/export/decomp/0043bb30_FUN_0043bb30.c`
and `engine/src/rules/ai_planner.cpp`'s `applyClosingClamp` for the full
pin (BULL1 corpus anchor: stat9==90 for every sampled row, so this clamp
does NOT fire at battle start). Leaked strings confirm
`+0x28==8` logs "AI group %d (%s) is defending" and `+0x28==6` logs "AI
group %d (%s) is attacking".

**`ai_AssignDefensiveGroupOrder` (0043bbb0) — interiors opened this pass.**
Only runs for groups with phase-0 members and `+0x28≠5`. When `+0x28==8`
(Defend): computes a defensive score (`FUN_00435210`→`+0xc`) and two
threshold calls (`FUN_00436fc0`, `FUN_00437020`, unopened) comparing the
staging value against a computed cutoff — if the cutoff wins, escalates
to `9` (leaked-string logged). A second, independent float comparison
(`FUN_00434fb0`/`FUN_00434e10`/`FUN_00434db0`, unopened) OR a low average
fire-readiness (`FUN_0043bb30<0x32` -- CORRECTED label, Wave 7, see the
"Strategy → group order propagation" section above for the pin: it's the
group's own average stat9, not a "reachability count") escalates further
to `10`, recomputing `+0xc` via `FUN_00434d10` and syncing `+0x14`. Independently:
if posture `==0x7d7`, forces `+0x28=0xd` (Retreat) and picks a fallback
objective hex via `ai_DrlFindOwnedObjectiveHex` (0043ba70, opened this
pass, below), falling back to `ai_DrlFindBestReachableHex` (0043b910,
also opened) if the first returns no candidate — either result written to
both `+0xc` and `+0x14`. If posture `==0x7d8`, calls `FUN_004375f0`
(unopened) and, if the `0x7d7` branch already found a fallback hex,
reuses it for `+0xc`/`+0x14` too.

**Stack-slot reuse between the defensive-score double and the
fallback-hex flag — CONFIRMED REAL (not a decompiler artifact), Stage 7
Task 12 fix round, objdump-verified.** Ghidra's `local_18` (the `+0x28==8`
branch's `FUN_00435210`-derived defensive-score `double`, stored via
`fstpl`) and the low dword Ghidra shows read as `local_18._0_4_` in the
`0x7d7`/`0x7d8` branches (the "did we already find a fallback hex" test)
are, by direct disassembly of `0043bbb0` cross-referencing esp-relative
offsets across each call site's push/pop windows, **the exact same stack
address** — not merely a Ghidra rendering quirk. This is genuine reused
storage in the compiled binary. Consequence: the `0x7d8` branch's
`!=99999` check (`0x43be20`: `movl 0x10(%esp),%ebx`) reads whatever this
slot holds — the just-computed defensive-score double's low bytes if
`+0x28==8` ran earlier in THIS call, or **genuinely uninitialized stack
memory left over from an earlier, unrelated call** if `+0x28` was
something else (9, 10, 6, …) and the `0x7d7` branch didn't run either
(mutually exclusive with `0x7d8` since posture is one value). Since order
(`+0x28`, dynamic per-turn) and posture (`+0x20`, fixed at formation from
the unrelated predicates above) are independent fields, this combination
is reachable, not merely theoretical — a group with posture `0x7d8`
(majority-Engineer) and any order other than `8` hits the uninitialized
read. **Port guidance:** do not attempt to faithfully replicate
stack-garbage-dependent behavior; the honest interpretation is "leave the
objective hex unchanged" for this case (equivalent to always reading the
`99999` sentinel), which is what happens whenever the leftover value is
harmlessly `99999` anyway.

### Task 11's inherited `ai_DrlSelfRepositionUnit` helpers — opened this pass

- **`ai_DrlFindOwnedObjectiveHex` (0043ba70, #117).** The first match in
  column-major order over the whole rectangle wins. It needs the side's
  supply flag (+0x98, 43babb), Move admission (00415680 flag 0 at 43bacd)
  and positive live list8 for that side (+0x40, 43bad9). Distance and owner
  play no part. A miss returns 99999. Both 00435700 and 0043bbb0 then try
  0043b910. The port's simplified group planner still uses that routine's
  terminal current-hex fallback (#17).
- **`ai_DrlFindWeakEnemyObjectiveHexes` (00437520, #117).** The playable
  board gate (43755c), other or neutral ownership, positive VP sum and
  nonpositive supply sum (437575..437596) suffice even when occupied.
- **`ai_DrlFindBestReachableHex` (0043b910, type-`0xc` helper).** For
  every hex the unit's own move range reaches
  (`state_RecomputeMoveRange(unit,0,200,0,0)` — a large 200-point cap),
  temporarily relocates the unit there (`g_UnitDataTable[unit].currentHex`
  write, restored at the end), scores the hex via `FUN_00438030`
  (interior unopened — produces a comparable scalar), and keeps the
  best-scoring one. A genuine best-of-all search, distinct from
  `ai_DrlFindOwnedObjectiveHex`'s cheaper first-match scan.
- **`FUN_00434d70` (type-5 helper, Task 11 already flagged its existence).**
  Confirmed as an iterative single-step directional walk: calls
  `FUN_004747e0(hex, direction)` up to N times (N = its own third
  parameter), stopping early if a step returns `99999` or `-1`. Consistent
  with Task 11's "steps toward `g_ComboAttackerHex`" framing; this pass
  adds that it's a bounded step-count walk with early-exit on invalid
  steps, not a full pathfind.

### Case-5 (Rest) interiors — opened this pass, closing Task 11's item (c)

- **`FUN_004bb500` (eligibility gate, PC_BBAR1.C; corrected Stage 54).** The Rest button's
  pre-check. First its silent twin `004bb690` (same conditions, no notice) must pass; then, in
  order: refused if the leader-reassign mode `DAT_004ffa08` is set, if the unit is routed (roster
  `+0xac` == 2, written `unk_0xa4+8`), if the terrain record built by `state_BuildTerrainEffects`
  for the unit's own hex (`+0x90`/`+0x94` are the col/row decode of `+0x8c`) has Rest (`+0x24`)
  0 (notice 0x71), at MP 0 (0x66), or when MP differs from the type's full MP (UNITTYPE `+0x30`,
  0x66). There is no dug-in test. The notices never show: the twin refuses first. Ported as
  `rules::checkRest` (#272).
- **`FUN_0044c330` (command builder, unitsel.c — av.tsv, cross-referenced
  here).** Builds a fixed 25-dword command record tagged `'R'` (0x52) at
  offset 0 — one of the already-known reseed-triggering command-queue
  letter tags ([rng.md](rng.md)'s A/B/C/D/G/M/R/Y list) — with a
  `GetTickCount()` timestamp at `+8` (the standard per-command CRT-stream
  reseed value) and a sub-type byte at `+3` (2, or 0 if its own last
  parameter is zero) alongside three caller-supplied dwords. Confirms
  this arm participates in the ordinary command-queue reseed discipline;
  a template-fill, not a decision — no further interior to open.

### `ai_DrlEmitGroupOrders` (004a7bb0) — the per-unit order-emission core

Objdump-verified against `gamefiles/WIN95/Cwg2.exe` throughout (dropped-
args hazard: Ghidra's `param_1..param_8` are stack-layout noise — the
function takes no real incoming arguments; its "params" are local scratch
slots reused across the body, including the fake `unaff_retaddr` name for
what is actually a per-phase unit-list *count*).

**Structure:**

1. Builds a priority-ordered worklist of this side's active groups: every
   active group whose posture is currently `0x7d3` first, then every
   other active group — ascending group-index within each bucket.
2. For each group, iterates 3 phases (matching the three unit-list
   buffers). Phase 0/1 start their decision value from the group's
   `+0x28`/`+0x2c` selector; phase 2 is hardcoded to `6`. Unless the
   group's `+0x28==5` (idle), the value is overridden by a switch on
   posture: `0x7d3`→`6` only if the phase's unit-list count is positive
   (else left at the phase default); `0x7d4`→`0xc`; `0x7d5` or `0x7d8`→
   `0xb`; `0x7d7`→`0xd`. Independent of posture, two further overrides can
   force the value to `5` (Rest): a per-turn resupply-schedule table
   lookup (`&DAT_007d0d20 + g_TurnScheduleIndex*0x14`, table/index not
   otherwise traced this pass) whose value `==1` forces `5` outright, or
   whose value is `2` or `3` triggers a conditional block — objdump-verified
   at `0x4a7d68`-`0x4a7dbb` (`cmpl $0x0, g_AiGlobalStrategy[side]; jne`): if
   `g_AiGlobalStrategy[side]` is nonzero (`1`, **Defend** — see the
   strategy-polarity correction below) it forces `5` unconditionally; if
   `0` (**Attack**) it forces `5` only when the current turn isn't the
   scenario's last turn (`ui_ComputeTotalTurns()` vs `g_CurrentTurn`) AND
   a **hardcoded, non-aiprefs** `rand()%100 < 20` gate hits (CRT stream,
   `004df000`) — roughly a 1-in-5 chance per eligible pass, distinct from
   and additional to the three aiprefs change-chance knobs.
3. The final decision value (1–0xd) selects one of 13 arms, each iterating
   every unit index in the phase's list and calling `ai_DrlAppendOrder`
   (004a8580) once per unit. Argument mapping objdump-verified against
   the confirmed 7-param signature (unit→`+0x0`, two opaque dwords→
   `+0x8`/`+0xc`, aux→`+0x10`, action→`+0x4`, targetHex→`+0x14`,
   groupIndex→`+0x20`):

| value | action queued | targetHex | aux (`+0x10`) | notes |
|---|---|---|---|---|
| `1` | **1** (confirmed no-op, both switches — see "planner skeleton" above) | `0x1f9` (505, unused sentinel) | unit's own `g_UnitDataTable+0x8c` | group 0's pre-seeded placeholder default |
| `2` | gate `ai_DrlShouldDigInInstead(unit)` (below): true→`4` (Dig-In, target=`-1`); false→**2** (Move to Combat Line), target=`0x1f9` (irrelevant — `ai_DrlBuildCombatLine` recomputes the real staging hex from `groupIndex`) | see notes | unit's own cached hex id (`+0x8c`, confirmed) | |
| `3` | same gate: true→`4`; false→**0x4b** (Attack variant), target=group's own `+0xc` | | unit's own cached hex id (`+0x8c`, confirmed) | |
| `4` | unconditional **4** (Dig-In), target=`-1`, for every unit — no gate | | unit's own cached hex id (`+0x8c`, confirmed) | |
| `5` | same gate: true→`4`; false→**5** (Rest), target=`-1` | | unit's own cached hex id (`+0x8c`, confirmed) | |
| `6` (and the posture-driven `0x7d3` synonym above) | redirect: `ai_DrlFindNearbyEnemyUnits` (scorer: args include group's `+0xc`, first unit in list) computes a value, then `ai_DrlAssignNearestUnusedTarget` re-queues action **6** (planner-exclusive helper — see below, NOT a `ai_DrlRedirectOrder` tree member despite the same action number) | | | |
| `7` | same gate: true→`4`; false→**0x4c** (Move-Adjacent), target=group's own `+0x14` | | unit's own cached hex id (`+0x8c`, confirmed) | |
| `8` | redirect: `ai_DrlFindNearbyFriendlyHexes` (scorer) → `ai_DrlAssignBestScoredHex` (Task 11: re-queues action **9**, literal `0` selecting a sub-variant) | | | |
| `9` | `ai_DrlBestAdjacentAttackHex(unit)` computes a per-unit targetHex directly, then unconditional **0xa** (10) for every unit — resolves Task 11's open "action 10 not found queued" question: the DRL *planner* queues it here | `ai_DrlBestAdjacentAttackHex(unit)`'s return | unit's own cached hex id (`+0x8c`, confirmed) | funnels through the SAME attack-submission landing as action 3 in `ai_DrlProcessOrderMessage` (its switch's case `3`/`9`/`0xa`/`0x4c` share one label) |
| `10` | redirect: `ai_DrlFindNearbyFriendlyHexes` → `ai_DrlAssignBestScoredHex` (action 9), literal `1` instead of `0` — sibling of value 8's redirect | | | |
| `0xb` | if posture`==0x7d5`: direct, per-unit `ai_DrlRepositionTargetForClass(unit)` computes targetHex, then **3** (Attack) unconditionally; else: redirect `ai_DrlFindNearbyFriendlyHexes`→`ai_DrlAssignBestScoredHex` (action 9), matching value 8/10's shape | | unit's own cached hex id (`+0x8c`, confirmed) (direct branch only) | |
| `0xc` | nested, objdump-verified end to end (fix round, `0x4a83b3`-`0x4a84b3`): `ai_DrlFindWeakEnemyObjectiveHexes` gate; if `>=1`: redirect `ai_DrlAssignBestScoredAttackHex` — **CORRECTED, consumes `ai_DrlFindWeakEnemyObjectiveHexes`'s OWN buffer** (same stack address, verified across the call's push/pop window), NOT `ai_DrlFindNearbyFriendlyHexes`'s — action **3**; if `<1`: second gate `ai_DrlFindNearbyEnemyUnits` (radius 10); if its output `>0`: redirect `ai_DrlFindNearbyEnemyUnits`-computed→`ai_DrlAssignNearestUnusedTarget` (action 6, the SAME pairing decision-value 6 uses); else: direct per-unit **6**, target computed once per phase by `FUN_00435c80(groupIndex)` | | unit's own cached hex id (`+0x8c`, confirmed) (direct branch) | the deepest-nested case; only the `<1` sub-branches reuse the `ai_DrlFindNearbyEnemyUnits`/`ai_DrlAssignNearestUnusedTarget` pairing decision-value-6 also uses — the `>=1` branch's `ai_DrlAssignBestScoredAttackHex` redirect has its OWN dedicated buffer, not shared with cases 8/10/0xb |
| `0xd` | unconditional **3** (Attack), target=group's own `+0xc`, for every unit — no gate | | unit's own cached hex id (`+0x8c`, confirmed) | |

**REFUTED (Stage 7 Task 12 fix round, exhaustive callgraph check —
correcting this pass's own initial overclaim).** The six redirect callees
(`ai_DrlFindNearbyEnemyUnits`, `ai_DrlAssignNearestUnusedTarget`, `ai_DrlFindNearbyFriendlyHexes`, `ai_DrlAssignBestScoredHex`,
`ai_DrlAssignBestScoredAttackHex`, `ai_DrlFindWeakEnemyObjectiveHexes`) are **NOT** members of, or reachable from,
`ai_DrlRedirectOrder`'s executor-side sub-handler tree — direct-caller and
BFS-from-`00436230` checks against `callgraph.txt` both come back empty.
They are **planner-exclusive queue-writer helpers**: `callgraph.txt`
shows the sole caller of `00437e60`/`00437250`/`00436750`/`00436610`/
`00437520` is `004a7bb0` (`ai_DrlEmitGroupOrders`) itself. `00437bb0` alone
has a second caller, `00435480`, itself reached only from `FUN_00435210`
(the defensive-score computation `ai_AssignDefensiveGroupOrder`'s own
`+0x28==8` branch calls, see "Strategy → group order propagation" above)
— i.e. a second PLANNER-side path (`ai_AssignDefensiveGroupOrder` →
`FUN_00435210` → `FUN_00435480` → `ai_DrlFindNearbyFriendlyHexes`), still nothing to do
with the executor's redirect tree. The apparent action-number overlap (3,
6, 9 — the same numbers `ai_DrlRedirectOrder`'s genuine sub-handlers re-queue,
see "6/7/9/10: the real handler" above) is coincidental, not shared
plumbing. Their interiors (the actual unit-type-keyed re-queue decisions)
remain a flagged wall, not opened this pass. **Smallest approximation for
a first port pass, unchanged despite the correction:** treat cases
6/8/10/0xb-else/0xc's redirect branches as "Attack via combat line" (alias
to case 2's `ai_DrlBuildCombatLine` path) until these are opened — every
observed re-queued action from this family (3, 6, 9) is
combat/positioning-adjacent, never Rest or Dig-In.

**`ai_DrlShouldDigInInstead` (the recurring "dig-in-instead" gate, cases 2/3/5/7).**
One line: calls `ai_DrlCountEnemiesWithinRange(unit, unit.currentHex, 2)` (interior not
opened) and returns whether it's nonzero. Given every "true" branch
degrades the group's per-unit order to Dig-In regardless of the group's
assigned posture, the practical reading is "can this unit not usefully
act toward its group's objective right now" — the underlying check
(stacking? adjacency-to-enemy? already-committed?) is unresolved. The
same `ai_DrlCountEnemiesWithinRange` is also called (different arguments) from
`ai_AssignGroupOrders`'s reachability-count computation, above.

**No per-unit attack-target scoring on the DRL planner path.** This
lane's existing "Handoff to combat" section already established that
exactly two functions call `combat_FirePowerAttackCalc`, and neither is
on the `ai_Drl*` path. This pass's read of `ai_DrlEmitGroupOrders`
confirms why: the DRL planner does not score candidate units or targets
per-order at all. Unit selection happens once, at group-formation time
(`ai_DrlFormGroups`'s classification-key clustering); every unit in a
group's phase list receives the SAME action from the phase's decision
value, and target hexes come from the group's own cached objective
(`+0xc`/`+0x14`), from the small set of self-directed hex-choosers above,
or are irrelevant sentinels overwritten downstream (combat-line staging,
direct-attack dispatch). **There is no DRL twin of
`ai_GetAppropriateUnitForOrder` (004883f0)** — the local path's per-order
unit-scoring step has no counterpart on the live path.

### `ai_DrlRedirectOrder`'s redirect tree — opened (Stage 7 Task 12b, Andy-ruled bounded grind)

Owner-ruled grind on the four remaining walls flagged after the fix round:
`ai_DrlRedirectOrder`'s 14-callee tree, the two per-unit targetHex computers
(`ai_DrlBestAdjacentAttackHex`/`ai_DrlRepositionTargetForClass`), the six redirect/scorer interiors, and
`ai_DrlCountEnemiesWithinRange`. Timeboxed with auto-fallback to approximation where a leaf
helper's own interior wasn't worth opening — flagged explicitly below. The
~12 `ai_Assign*GroupOrders` scoring sub-helpers were EXCLUDED from this
grind per the owner's ruling (approximate, no dig).

**`ai_DrlRedirectOrder` itself — fully pinned.** Confirms and extends Task 11's
"real handler for 6/7/9/10" framing:

1. Copies the 9-dword order record into a local buffer; reads the unit's
   type-class (`uVar1`, `g_UnitTypeTable[...+0x2c]`).
2. Gate: if the unit is routed (`+0xac == 2`, `436274..43628b`; Ghidra's
   `unk_0xa4+8`), rewrites the order's action to `0x47` and returns. The turn
   loop then hands the record to the funnel, which makes it a Rally attempt
   (see "Order 0x47: a routed unit's Rally").
3. Gate: `ai_DrlIsUnitSelectable` (`00475930`) — if the unit isn't
   selectable, the action is forced to `1` (the confirmed no-op) and the
   function returns.
4. Gate `ai_DrlShouldAttackNow` (opened — see below): if true, this is a "attack
   right now" fast path — computes a target via `FUN_00434cb0(groupIndex,3)`
   (falling back to the unit's own current hex on a sentinel), writes
   action `3`/that target directly into the order, submits it via
   `ai_DrlProcessOrderMessage` IN-LINE, then resets the order's action back
   to `1` before returning (so the caller's own unconditional second funnel
   call, per the pacing loop, doesn't double-submit).
5. Else gate `ai_DrlShouldForceReposition` (opened — see below): if true, overrides the
   local action-code copy to `9` (does NOT touch the real order record's
   action field, only the local working copy).
6. Dispatches on the (possibly-overridden) action code via a switch with
   only three live buckets — `6`/`7`, `9`/`10`, and `3` — each internally
   switching AGAIN on the unit's type-class (`uVar1`). **The `9`/`10`
   bucket has no `break` and falls through into the `3` bucket's switch**
   — i.e. for action 9 or 10, BOTH the 9/10-keyed handler AND (if the type
   also matches) the 3-keyed handler can fire for the same order, back to
   back. Full dispatch matrix (class names per combat.md's legend):

   | class | 6/7 → | 9/10 → | 3 → (also reached by 9/10 fallthrough) |
   |---|---|---|---|
   | 1 Infantry | `ai_DrlRedirectInfantry67` | `ai_DrlRedirectInfantry910` | — |
   | 2 Engineer | `ai_DrlRedirectEngineer` | `ai_DrlRedirectEngineer` | `ai_DrlRedirectEngineer` |
   | 3 Specialist | `ai_DrlRedirectSpecialist` | `ai_DrlRedirectSpecialist` | `ai_DrlRedirectSpecialist` |
   | 4 HQ | — | — | `ai_DrlRedirectHq` |
   | 5 Cavalry | `ai_DrlRedirectCavalry67` | `ai_DrlRedirectCavalry910` | `ai_DrlRedirectCavalry67` |
   | 6 Scout | `ai_DrlRedirectScout` | `ai_DrlRedirectScout` | `ai_DrlRedirectScout` |
   | 7/8/9/10 Artillery family | `ai_DrlRedirectArtillery67` | `ai_DrlRedirectArtillery910` | — |
   | 11/12 Frigate/Gunboat | `ai_DrlRedirectNaval` | `ai_DrlRedirectNaval` | `ai_DrlRedirectNaval` |

**Field-identity correction (Stage 7 Task 12b fix round — load-bearing,
read this before the shape below).** Everywhere this section previously
said "readiness"/"action points" for the `unk_0x9c` base dword, and
everywhere it treated `unk_0x9c+0x14` as an ad hoc "already moved this
activation" toggle: both were mislabeled. These are two ALREADY-PINNED
fields from other lanes, not new discoveries — `g_UnitDataTable`'s own
roster record (`Cwg2UnitRosterRec`, 0xf8 stride; `unk_0x9c` is Ghidra's
name for the field starting at raw record offset `+0x9c`, so `unk_0x9c+N`
below is always record offset `0x9c+N`) has:

- **`+0x9c` (the bare `unk_0x9c` dword) = SUPPLY**, a small integer
  (typically 6-14), corpus-confirmed 43/43 against `.UDT` field 14
  (combat.md's "Dyntrace 2026-07-11" section) — decremented by combat
  (`CR_UPDATE_SUPPLY_REDUCTION`, `unit.supply -= 1`) and bumped by
  end-turn bulk resupply. **NOT an action-point counter** — every
  `<4` gate below is a low-supply check, not a low-AP check.
- **`+0xb0` (`unk_0x9c+0x14`) = FORMATION**, a 2-way boolean
  (0=march/1=deployed), already pinned in orders.md §3b and confirmed as
  the `state_ApplyFormationChange` (0045dc00) storage target
  (state.tsv). This is a REAL, player/AI-visible unit state that changes
  via ordinary Formation-change commands — not fixed per-unit. My
  original "exactly two writers, both save-restore" sweep MISSED
  `state_ApplyFormationChange`'s own write (it toggles via an
  intermediate byte-pointer local, `pbVar1[0]=1;...`, not the direct
  inline `*(int*)(...+0x14) = X` pattern my grep matched) — see the
  rewritten termination story below for the corrected consequence.

**The common per-handler shape (all 11 type-keyed handlers share this),
in the corrected vocabulary.** Read cold, all eleven follow one template
closely enough to describe once: supply gate (`unit.supply <4`; below it,
issue Dig-In(4) or Rest(5) and return, no further logic — coherent as a
low-supply-can't-sustain-offense check, and Rest is itself a
resupply-adjacent order per the earlier `ai_DrlCheckRestEligible`
pinning) → scan nearby attackable enemies via `FUN_00438030` (candidate
buffer + count out-params, interior not opened this pass — role inferred
from every caller's identical usage pattern) → if any found, a
type-specific SELECTOR function (`FUN_0043ac40`/`FUN_00438f10`/
`FUN_00438d30`/`FUN_00438fe0`/`FUN_0043ab50`/`FUN_0043aac0`/`FUN_00439210`
— none opened, all clearly "pick one candidate from the buffer" by their
call shape) picks a target and the handler attacks it directly → else
falls back to `FUN_0043a810(order, 0)` (not opened — clearly "compute a
fallback attack hex," called identically everywhere) → the fallback
target then either (a) gets walked-to inline this same call
(`state_RecomputeMoveRange`/`state_ExtractMovePath`/
`combat_WalkMovePathSpendMp` or `FUN_00498430`, all already-pinned
movement plumbing, orders.md/state.tsv) and submitted as Attack(3), or (b)
gets queued as a FOLLOW-UP order via a direct `ai_DrlAppendOrder` call
(action re-queued matches the ORIGINAL bucket: 6 for the 6/7-bucket
handlers, 9 for the 9/10-bucket handlers) instead of walking inline — the
switch between (a) and (b) is gated by the unit's FORMATION: march (0) →
walk inline now; deployed (1) → don't walk this pass, submit a `0x48`
sync (which, per the funnel's own case `0x48` body — see the termination
story below — submits an actual Formation-change command) and queue the
real action as a follow-up instead. Several handlers
(`00439cd0`/`00439780`/`0043a0e0`/`0043a320`/`00438780`/`00438aa0`) are
near-identical modulo which selector/re-queue-action they use — e.g.
`0043a320` (Cavalry, 9/10 bucket) differs from `0043a0e0` (Cavalry, 6/7
bucket) mainly in reusing `FUN_00434cb0`'s group-cached target as a SECOND
fallback tier before the shared `FUN_0043a810` call. Two handlers deviate
more:

- **`ai_DrlRedirectHq` (HQ, class 4, case-3-only).** Instead of the shared
  scan/selector, gates on `ai_DrlCountEnemiesWithinRange(unit, currentHex, 2)` (enemies
  within 2 hexes — see below): if any, attacks the group's cached target
  (`FUN_00434cb0`) directly or falls back to current hex. Else, computes a
  candidate hex via `ai_DrlRepositionTargetForClass` (opened, below), and decides
  Attack-there vs. Dig-In/move-toward by comparing "defense value at
  current hex" vs. "defense value at the candidate hex" (`FUN_004384b0`
  ×2, ratio vs. `_DAT_004ea168`, not raw-PE-verified this pass) — a
  genuine retreat-or-hold-vs-advance decision unique to HQ units.
- **`ai_DrlRedirectEngineer` (Engineer, all three buckets share this one
  handler) — CORRECTED structure (Stage 7 Task 12b fix round; the prior
  pass conflated two separate branches into one).** Reads the unit's
  current hex's own per-hex flags (`g_MapHexGrid[...]+0xc`) once at entry.
  Two INDEPENDENT strategy-keyed checks, not one shared "Defend does two
  tests" rule: under `g_AiGlobalStrategy[side]==1` (Defend, corrected
  polarity), tests ONLY mask `0x80000` (`FUN_004740d0(flags, 0x80000)`) —
  checked at TWO entry points (unconditionally near the top of the
  function, and again inside the "already at the target hex" branch),
  both times testing the SAME single mask. Under `g_AiGlobalStrategy[side]==0`
  (Attack), the mask test ONLY happens inside the "already at target"
  branch, and cascades: test `0x80000` first, and ONLY if that's clear
  (0), ALSO test `0x40`; either mask being set routes to the same
  Dig-In(4)-if-deployed/sync(0x48)-if-march branch the Defend checks use.
  Both masks are unpinned bit values; reads as "Engineers avoid abandoning
  a flagged hex," with Defend keying off one flag and Attack (only once
  already there) additionally checking a second, weaker one.

**`ai_DrlShouldAttackNow`/`ai_DrlShouldForceReposition` (the two
top-of-function gates) — opened, corrected vocabulary.**
`ai_DrlShouldAttackNow` (attack-right-now gate): true if (`unit.supply <4`
AND `ai_DrlCountEnemiesWithinRange(unit,currentHex,1)>2`, i.e. more than 2
enemies adjacent — low supply AND surrounded) OR (a per-unit field
`unk_0x4+0x78 <0x32` AND any enemy within 1 hex) OR a computed percentage
(`combat_DrlRoundToInt` of a `FUN_00434e10`-derived value, compared
against a firepower/unit ratio) exceeds `_DAT_004ea160` (not
raw-PE-verified this pass). `ai_DrlShouldForceReposition` (force-action-9
gate): true if `unit.supply <4`, OR `FUN_00464d50(unit, 0x9999999a,
0x3fb99999)` (two raw hex constants passed straight through — likely
float bit patterns for a threshold pair, not decoded this pass) returns
0.

**`ai_DrlBestAdjacentAttackHex`/`ai_DrlRepositionTargetForClass` (per-unit targetHex computers) — opened.**
- `ai_DrlBestAdjacentAttackHex` (decision-value 9's target): tries each of the 6 neighbor
  hexes (`FUN_004747e0`), keeps the best-scoring PASSABLE
  (`FUN_004dca30`) one not already in direct-attack range
  (`FUN_004752d0(...)!=2`) via a scorer `FUN_004369e0(unit,hex)` (not
  opened — same scorer several other handlers/helpers below also call),
  starting from the unit's own current-hex score as the baseline. Same
  shape as `ai_DrlSelfRepositionUnit`'s type-1 case, different scorer
  function.
- `ai_DrlRepositionTargetForClass` (decision-value 0xb's direct-branch target): switches on
  the unit's own class — HQ (4) and Engineer (2) both try a
  "find-a-nearby-non-friendly-hex-within-range-10" pattern
  (`FUN_00435aa0`/`FUN_00436070` + `FUN_00435e60`/`FUN_00436070`, falling
  back to `FUN_00435c80`/`FUN_00435d70`, none opened); any other class
  just returns the unit's own current hex (no-op). **Note, not fully
  resolved:** the HQ branch's tail computes a direction
  (`FUN_00434230`) and calls `FUN_00434d70` (the confirmed N-step walker)
  with a literal `N=0` — since `FUN_00434d70` returns its first argument
  unchanged when `N==0`, this tail is functionally a no-op on the current
  evidence; flagged as possibly vestigial rather than asserted as
  deliberate.

**The six redirect/scorer callees — opened, and now correctly paired.**
Each "scorer" gathers candidates into a buffer; each "redirect" consumes
that buffer and calls `ai_DrlAppendOrder`:

| scorer | gathers | redirect | consumes → queues |
|---|---|---|---|
| `ai_DrlFindNearbyEnemyUnits` | up to 20 nearby ENEMY UNIT indices (side differs, arrival +0x98 `<1`, within a caller-given radius — full `g_NumUnits` scan) | `ai_DrlAssignNearestUnusedTarget` | nearest unused (usage-cap 2) candidate to each unit → action **6** |
| `ai_DrlFindNearbyFriendlyHexes` | up to 2000 nearby FRIENDLY-or-empty hex ids (radius three around the objective, `FUN_00475620` validity + occupancy-by-own-side check) | `ai_DrlAssignBestScoredHex` | best-SCORING (via `FUN_004369e0`, or `FUN_00436c90` for class-2/Engineer — same scorer family as `ai_DrlBestAdjacentAttackHex`) unused candidate, with an "exclude the unit's own current hex" toggle (the literal `0`/`1` argument cases 8/10/0xb-else pass) → action **9** |
| `ai_DrlFindWeakEnemyObjectiveHexes` | up to 2000 playable enemy or neutral VP hexes without a supply flag, including occupied cells (#117) | `ai_DrlAssignBestScoredAttackHex` | best-scoring (`FUN_00436910`) candidate used fewer than twice, first candidate after exhaustion → action **3** |

**`ai_DrlCountEnemiesWithinRange` — fully pinned.** Signature
`(unit, hex, radius)`: decodes `hex` to col/row, scans the bounded square
out to `radius`, and returns the COUNT of enemy units (opposing side)
within actual hex-distance `<= radius` (via `FUN_00434100`, an unopened
hex-distance function) that occupy a hex. In plain terms: **"how many
enemies are within N hexes."** This resolves the "dig-in-instead" gate
from the earlier pass cleanly: `ai_DrlEmitGroupOrders`'s
`ai_DrlShouldDigInInstead` calls it with `(unit, currentHex, 2)` — nonzero
means "an enemy is within 2 hexes," which is what pushes the group's
per-unit order down to Dig-In regardless of the group's assigned posture.

**`g_UnitDataTable`'s own `+0x8c` field — RESOLVED (Stage 7 Task 12b fix
round), not actually ambiguous.** The prior round flagged three call
sites reading this offset with apparently different meanings. Cross-
checking combat.md's own roster field map (43/43 corpus-confirmed against
`.UDT` col 12) settles it: **`+0x8c` is a cached HEX ID**, not a
weapon-range-class scalar — every "aux = unit's own `+0x8c`" citation in
this section's decision-value table (cases 1/2/3/4/5/7/9/0xb/0xc/0xd)
means the unit's own cached hex id, consistent with `ai_DrlFindNearbyEnemyUnits`'s
use of the SAME field (`g_UnitDataTable->unk_0x9c+iVar3-0x10`, Ghidra's
alternate rendering of the identical offset) as a hex passed straight into
`FUN_00434080` (hex-distance) — that reading was right, not the
weapon-range-class one. **The weapon-range-class citation was never
actually about this field**: it's `g_WeaponTable`'s OWN `+0x8c` (stride
`0xdc`, a completely different table, reached only via an explicit
weapon-id indirection) — Task 11's original citation and this lane's
`ai_DrlGroupHasRangedUnit` predicate both correctly use THAT one. No
correction needed to either citation individually; the error was treating
two different tables' same-numbered offset as one field needing
reconciliation.

**Re-queue loop termination — CORRECTED, second pass (Stage 7 Task 12b,
two fix rounds; the coordinator's combined review independently found the
same missed writer and confirmed the narrower claim below).** Seven of
the eleven type-keyed sub-handlers can, on their FORMATION`==1` (deployed)
branch, append a FRESH order of the SAME action family (6 or 9) to
`g_AiOrderQueue` via `ai_DrlAppendOrder` for the same unit, rather than
executing anything immediately — raising the question of whether a unit
stuck in deployed formation could requeue itself indefinitely. My original
sweep for FORMATION's writers (grep for the literal pattern
`*(int*)(...+0x14) = X`) found only two hits, both in the combat engine,
both save-mutate-restore (no durable effect, independently re-verified
this round) — and concluded FORMATION was therefore fixed per-unit. **That
sweep methodology was flawed**: it missed `state_ApplyFormationChange`
(0045dc00:72-84, already named and pinned in state.tsv as FORMATION's own
routine writer — an unconditional `0↔1` toggle, no restore) because that
function toggles the field through an intermediate byte-pointer local
(`pbVar1 = unit.unk_0x9c+0x14; pbVar1[0] = 1; ...`), a syntactic shape my
literal-pattern grep didn't match — a real methodology gap, not a
contradiction of the underlying finding once corrected. My first fix-round
rewrite of the mechanism (below, narrowed further this pass) also
overreached on HOW and WHEN the toggle happens relative to the tree's own
two dispatch passes.

**The actual mechanism, traced end to end this round, NARROWED again
per coordinator review (the previous round's framing overclaimed both
"how" and "when").** Every `0x48`-branch queue-follow-up submits action
`0x48` through the funnel (`ai_DrlProcessOrderMessage`) BEFORE appending
the follow-up order. The funnel's own `case 0x48` body (00476e60.c:418-448)
is not a no-op sync — it calls `input_SelectUnitAndSync`, then a gate
(`FUN_0045d9c0`), and on a true gate builds a full command record via
`FUN_0044c200` (objdump-confirmed: writes tag byte `0x46` = ASCII `'F'` at
record offset 0, the SAME 25-dword-template shape as the already-pinned
`'R'`/Rest builder) and submits it with `input_SubmitCommand`. `'F'` is
exactly the tag `input_ApplyFormationCommand` (0044cee0, av.tsv, already
named) dispatches on. **The defensible claim, and no stronger:** the
redirect tree's own order-issuing does not directly toggle FORMATION
within one dispatch cycle — it can cause a Formation-change COMMAND to be
submitted into the shared `g_CommandQueue`, which a SEPARATE pump
(`input_ProcessCommandQueue`) drains on its own schedule. **NOT
"fixed for the whole battle"** (the original wrong claim) — but also NOT
a proven "always flips before the follow-up order's next pass" guarantee
either. One concrete path where the drain happens sooner than "next
command-queue tick" was found this round: `ai_DrlRedirectArtillery67`
(00438780) calls `input_WaitCommandQueueDrain` (0044ba00) synchronously
within its own execution, which can process a QUEUED `'F'` record
(via `input_ApplyFormationCommand`→`state_ApplyFormationChange`,
an unconditional `0↔1` toggle, no restore, `orders.md §3b`/`state.tsv`)
mid-handler — but this drain call is specific to that ONE handler, not a
mechanism every re-dispatch path goes through, so it doesn't generalize
into a proof that formation always converges between two visits to the
tree. **Explicitly flagged as UNEXAMINED, not resolved**: cavalry has two
dedicated handlers (`ai_DrlRedirectCavalry67`/`0043a0e0`,
`ai_DrlRedirectCavalry910`/`0043a320`), and mount/dismount — a real
combat-driven event for cavalry — is ALSO a formation change per the
mounted-multiplier note this lane's own "Strategy layer" section already
cites (`unittype[+0x2c]==5 && +0xb0==1`, i.e. FORMATION doubles as the
mounted flag for class-5 units). Whether COMBAT resolution itself (not
just the explicit `'F'` command path) writes `+0xb0` for cavalry
mount/dismount was not checked this round — if it does, that's a THIRD
writer/mechanism beyond the two already traced, and a cavalry unit could
plausibly flip formation via a fight rather than a Formation command
between two redirect-tree visits. Not chased further, flagged for whoever
next touches cavalry fidelity.

**Termination therefore rests on the SUPPLY gate alone as the proven,
independent argument — the formation story is informative context, not
load-bearing support.** `unit.supply <4` (the field-identity correction
above) is checked at the top of `ai_DrlRedirectOrder` itself AND
independently at the top of every one of the 11 type handlers; real
combat/movement spend drains it over the course of a battle, and once a
unit drops below 4, every further re-dispatch — including one reached via
a self-requeued order — degrades to Dig-In(4)/Rest(5), which never calls
`ai_DrlAppendOrder` again. This argument doesn't depend on the formation
mechanism resolving cleanly. **No explicit iteration cap or requeue
counter exists anywhere in this tree.** Flagged for Task 14: given
termination now structurally rests on the supply gate ALONE (with one
unexamined potential gap — cavalry formation flips via combat, not just
via the `'F'` command path), a defensive queue-size cap in the port's own
driver loop is **REQUIRED**, not merely cheap insurance as the prior
round's phrasing suggested.

**Genuinely not opened this pass (auto-fallback to approximation, per the
owner's ruling):** the leaf helpers cited by role only above —
`FUN_00438030`, the seven type-specific target selectors
(`FUN_0043ac40`/`00438f10`/`00438d30`/`00438fe0`/`0043ab50`/`0043aac0`/
`00439210`), `FUN_0043a810`, `FUN_004369e0`/`FUN_00436c90`/`FUN_00436910`
(the three hex-scoring functions), `FUN_00434100` (hex distance used by
`ai_DrlCountEnemiesWithinRange`), `FUN_004752d0`/`FUN_004dca30` (already partially known
from Task 11/this lane), and the handful of unit-record-field-only
comparisons inside `ai_DrlRedirectEngineer`/`ai_DrlRedirectHq` (bitmask constants
`0x80000`/`0x40`, threshold `_DAT_004ea160`/`_DAT_004ea168`, not
raw-PE-verified). Smallest approximation for a first port pass: treat
every "pick a target from the candidate buffer" selector as "closest
valid candidate" (matches the ones this pass DID trace at the outer
redirect layer — nearest-unused for `ai_DrlAssignNearestUnusedTarget`, best-scoring for the
others) until these are opened individually.

### Residual walls, not chased further this pass (bounded, timeboxed)

- **Shrunk again this grind round** (Stage 7 Task 12b, Andy-ruled bounded
  grind — `ai_DrlBestAdjacentAttackHex`/`ai_DrlRepositionTargetForClass`, the six redirect/scorer callees,
  `ai_DrlCountEnemiesWithinRange`, and `ai_DrlRedirectOrder`'s own 14-callee tree were all opened;
  see "`ai_DrlRedirectOrder`'s redirect tree" above, removed from this list).
  **Remaining, EXCLUDED from the grind per the owner's explicit ruling
  (approximate now, no dig) — PORT RULE for Task 13:** `ai_AssignGroupOrders`/
  `ai_AssignDefensiveGroupOrder`'s own ~12 scoring sub-helpers
  (`FUN_0043b3e0`, `FUN_00435bb0`, `FUN_00434fb0`, `FUN_00435210`,
  `FUN_00436fc0`, `FUN_00437020`, `FUN_00434e10`, `FUN_00434db0`,
  `FUN_0043bb30`, `FUN_00434d10`, `FUN_004375f0`, `FUN_0043b840`) — pinned
  by role and call-site arguments only, interiors not opened. **Port these
  two functions using the OUTER logic already fully pinned in "Strategy →
  group order propagation" above** (the order-code enum, the two
  confirmed aiprefs change-chance gates, the posture-driven `0x7d7`/`0x7d8`
  fallback-hex branches, the closing clamp) — that outer
  logic is exact and load-bearing. Treat each of the twelve inner
  sub-helper calls as an opaque scalar/boolean produced by "some threshold
  or scoring computation over the group's unit list" per its call-site
  role (e.g. `FUN_0043b3e0` viability, `FUN_00435210` defensive score,
  `FUN_0043bb30` a reachability count -- **SUPERSEDED, Wave 7: `FUN_0043bb30`
  was subsequently opened; it's the group's own average stat9
  (fire-readiness), not a reachability count -- see "Strategy → group order
  propagation" above for the pin**) and substitute the SIMPLEST
  faithful stand-in that satisfies the surrounding branch shape (e.g. a
  fixed threshold, or a straight sum/count over the group) rather than
  reverse-engineering the exact original formula. This is a flagged,
  intentional fidelity gap, not a silent one — record it as a follow-up
  fidelity item once the port is otherwise playable, not before. **Newly
  flagged this grind round,
  auto-fallback per timebox:** the leaf helpers listed at the end of the
  `ai_DrlRedirectOrder` section above (`FUN_00438030`, the seven per-type target
  selectors, `FUN_0043a810`, the three hex-scoring functions
  `FUN_004369e0`/`FUN_00436c90`/`FUN_00436910`, `FUN_00434100`,
  `FUN_004752d0`/`FUN_004dca30`), plus the unresolved `+0x8c` field-meaning
  ambiguity (three call sites, three apparent interpretations, not
  reconciled).
- pattern.c/pattsupp.c were **not reached** from any call site actually
  traced this pass — a bounded negative result, not a wall: nothing in
  the traced planner call tree (steps 1–7 above, both `ai_AssignGroupOrders`
  functions, `ai_DrlFormGroups`, `ai_DrlEmitGroupOrders`, and the
  `ai_DrlSelfRepositionUnit`/case-5 helpers) touches that address range.
- Local-path planner internals `00487720`/`00487300`/`00487770`/
  `00487070` (Aibrain.c) remain untouched — this pass's scope was the DRL
  twin only, per the already-established primary-path finding (the
  `ai_Drl*` family is what runs in ordinary single-player play).

## Module / cluster structure

Eight source modules make up the reachable AI cluster (placed by `__FILE__`
asserts and leaked strings); ~277 functions total, **90 named — CORRECTED
count (Stage 7 Task 12b fix round): this line previously read "81,"
undercounting by 9. Root cause found: the module table's own per-row
counts were always correct (independently verified this round by
counting named rows in `functions.d/ai.tsv` directly against each
module's address range — sums to exactly 90, matching the table), but the
grand-total PROSE sentence was computed as a running
"previous-total + newly-named-this-round" chain across three separate
commits (52→58→81) rather than by summing the table, and that chain
accumulated a 9-function error somewhere in its first link. Trust the
table, not a hand-carried running total, going forward.** (Stage 7 Task 12
named 14 across its two rounds; Task 12b's bounded grind on
`ai_DrlRedirectOrder`'s tree named 23 more — the dispatcher itself, its
two top-of-function gates, the 11 type-keyed sub-handlers, the two
per-unit targetHex computers, the four redirect/scorer pairs, and
`ai_DrlCountEnemiesWithinRange`/`ai_DrlShouldDigInInstead` — all in
newai.c/drlaibrn.c, see "`ai_DrlRedirectOrder`'s redirect tree" below for
the full roster):

| module | span | fns | named | role |
|---|---|---|---|---|
| pattern.c | `0040c920`–`004128b0` | 42 | 0 | pattern/board analysis — **fully opaque** (below) |
| newai.c | `00435660`–`0043c6d0` | 78 | 35 | global strategy + group orders + aiprefs + the `ai_DrlRedirectOrder` unit-type-redirect tree |
| drlai.c | `00475740`–`00478560` | 24 | 12 | DRL twin of the Ai.c executor |
| AUTOMOVE.C | `004820f0`–`004835d0` | 14 | 3 | unit auto-move pathing (move area, move steps) |
| Aibrain.c | `00486fb0`–`0048a110` | 45 | 9 | per-turn planner, groups, unit-for-order picking |
| pattsupp.c | `00499d50`–`0049a3d0` | 7 | 0 | pattern.c support — opaque |
| drlaibrn.c | `004a6e70`–`004aa610` | 32 | 13 | DRL twin of the Aibrain.c planner (3 rows reclaimed by Task 18 — see campaign.md); planner skeleton + group formation + order emission + posture predicates + dig-in gate mapped, Stage 7 Task 12/12b |
| Ai.c | `004c0a10`–`004c4bb0` | 32 | 18 | order queue executor, tracing, combat-line build |

AUTOMOVE.C's named trio — `ai_AutoMoveFindPath` (004821e0),
`ai_AddMoveAreaHex` (00482ae0), `ai_BuildMoveSteps` (00482d30) — is a
flood-fill move-area builder plus ordered step-path extractor (asserts on
MAX_X_SIZE*MAX_Y_SIZE and MAXMOVESTEPS bound them); its cost function
interiors are unread. **RESOLVED (Stage 7 Task 11): despite the module
name, this is human-interactive-only, not part of the live AI's movement
path** — `callgraph.txt` shows `ai_AutoMoveFindPath`'s only callers are
UI/turn-transition functions (`state_PlayModeSelectUnit`, button-bar
`004beec0`, `state_AdvanceTurnLocal`'s post-select tail); the `ai_Drl*`
executor family never calls into it, using
`state_RecomputeMoveRange`/`state_ExtractMovePath` (already pinned,
orders.md/state.tsv) instead. Left opaque for the port — see "The funnel"
below.

## Handoff to combat (verified in callgraph.txt)

The AI does **no combat math of its own** — it scores and issues; combat
resolves:

- **Scoring:** exactly two AI functions call `combat_FirePowerAttackCalc`
  (FORMULA.C `004c6240`): `ai_GetAppropriateUnitForOrder` (004883f0), which
  picks the unit for an order by firepower score, and `ai_ExecuteOrder`
  (004c0be0), which scores candidate attacks before issuing. This confirms
  combat.md's prediction that the AI estimates via the shared `f_fire_power_*`
  entry rather than a private formula.
- **Issuing:** `ai_CommitOrder` (004c1ff0) issues an attack via `FUN_0045f350`
  and dig-in via `004bf2a0`. The handoff globals are combat's
  `g_AttackingUnitNum` (006027a8) and `g_HexBeingAttacked` (00602694)
  (see re/notes/combat.md). **CORRECTED (Stage 6 Task 4.6 dyntrace,
  2026-07-11) — `FUN_0045f350` is NOT "the same shared path into
  combat_DoTheCombat that human orders take"; that framing (this section's
  own prior wording) was wrong.** `ai_CommitOrder`'s whole non-Drl "Ai.c"
  order family (`ai_GetNextOrder`/`ai_ExecuteOrder`/`ai_ApplyOrder`/
  `ai_CommitOrder`) is itself only reached when `g_ScenarioLoaded == 0`
  (`ai_ProcessTurn`'s own gate) — i.e. NOT during a real battle. The LIVE
  AI order path is the separate `ai_Drl*` family (`ai_DrlProcessTurn` →
  `ai_DrlGetNextOrder`/`ai_DrlExecuteOrder` → `ai_DrlProcessOrderMessage`),
  which funnels attacks through `input_HandleAttackClick` (`00416c10`) —
  the SAME entry point human map clicks use, into the DRL/roster combat
  engine, never `combat_DoTheCombat`/Combat.c. See combat.md's "Dyntrace
  2026-07-11" section for the full dispatch trace; this section's own
  "Opaque boundaries" item 5 below already flagged the right question
  ("if `g_ScenarioLoaded` is set in ordinary single-player play... budget
  it first") — it is, and the answer resolves this bullet too.
- **State seam:** the AI runs inside phases 0x3a0/0x3a1 under
  `g_CurrentPlayer` (005f3164); `.player == CurrentPlayer` asserts pepper
  Aibrain.c/Ai.c (see re/notes/state.md).
- Misc: `ai_CheckAutoLoadAllowed` (00489cb0) / `ai_CheckAutoSaveAllowed`
  (00489ec0) gate save/load during computer-vs-computer play;
  `ai_FormatGameDate` (004c4860) formats the scenario calendar date
  ('July 4, 1863') for the log banners.

## Opaque boundaries — Stage 7 work

This is the honest edge of the map. The parent spec calls AI the Stage 7
schedule risk; everything below is **opaque from here** and is exactly the
work Stage 7 must budget for:

1. **pattern.c (42 fns, 0040c920–004128b0) + pattsupp.c (7 fns): zero named.**
   These modules leak **no strings and no asserts** — unlike every other AI
   module there is nothing to anchor names to. They are reached from the
   planner side and by size/shape look like board/terrain pattern analysis
   (the module name is from the clusters.md source-path map). Naming anything
   here requires reading the arithmetic cold. **Opaque from here — Stage 7.**
2. **Planner internals `00487720` / `00487300` / `00487770` / `00487070`
   (Aibrain.c) — LOCAL-PATH ONLY, still opaque.** The four-step sequence
   `ai_SetupTurnOrders` runs to actually fill the order queue on the local
   (non-DRL) path. Their outputs (orders appended, groups formed) are
   visible; their decision logic is not. **Opaque from here — Stage 7**
   (unchanged; this item was never about the DRL twin). **The DRL twin's
   equivalent seven-step sequence (`ai_DrlSetupTurnOrders`, 004a6e70) IS now
   mapped** — see "Planner decisions" above. Since the local path is only
   reached when `g_ScenarioLoaded==0` (not during a real battle — see
   "Handoff to combat" below), this item is now low-priority: Task 13's
   port targets the DRL twin.
3. **`ai_AssignGroupOrders` (0043b420) / `ai_UpdateSupportGroups` (00488df0)
   interiors — PARTIALLY ANSWERED (Stage 7 Task 12).**
   `ai_AssignGroupOrders`'s own interior, plus its sibling
   `ai_AssignDefensiveGroupOrder` (0043bbb0), are now mapped — order-code
   enum, aiprefs consumption sites, the Retreat/fallback-hex machinery —
   see "Strategy → group order propagation" above. Several of their own
   sub-helpers (`FUN_0043b3e0`, `FUN_00435bb0`, `FUN_00434fb0`,
   `FUN_00435210`, `FUN_00436fc0`, `FUN_00437020`, `FUN_00434e10`,
   `FUN_00434db0`, `FUN_00434d10`, `FUN_004375f0`,
   `FUN_0043b840`) remain unopened — pinned by role/call-site only, see
   the "Residual walls" list above. **`FUN_0043bb30` is NO LONGER in this
   unopened list (Wave 7) — opened, pinned as the group's own average
   stat9, see "Strategy → group order propagation" above and
   `engine/src/rules/ai_planner.cpp`'s `applyClosingClamp`.**
   **`ai_UpdateSupportGroups` (00488df0)
   is UNCHANGED — not touched this pass** (it's an Aibrain.c/local-path
   function, not on the traced DRL call tree); the entry conditions and
   leaked order-change strings are mapped, but the scoring heuristics
   inside (what makes a group flip order, when an artillery support group
   forms) are not — its only leaked string is the dissolution message.
   **Opaque from here — Stage 7.**
4. **Order action-code semantics — RESOLVED for 2/3/4/5/6/7/9/10/0x47/0x48/
   0x4b/0x4c/0x49 (Stage 7 Task 11 executor-arm read + Task 12 planner
   pass + Task 12b grind). Sync note (fix round): this item previously
   read "codes 6/7/9/10 NOT resolved" — stale since 1c3d1e8.** Codes 2, 3,
   4, 5/0x47/0x48, 0x4b, 0x4c, and 0x49 are labeled with a meaning and a
   port lane — see "Executor arms" above. **Codes 6, 7, 9, 10**:
   `ai_DrlExecuteOrder`'s own unconditional top-of-function gate redirects
   all four to `ai_DrlRedirectOrder` before its in-source switch ever
   runs (that switch's case 6/7 body, and `ai_DrlFindGroupTarget`, its
   sole caller, are dead code under the current callgraph). `ai_DrlRedirectOrder`
   (00436230) IS now fully opened: its own two top-of-function gates
   (`ai_DrlShouldAttackNow`/`ai_DrlShouldForceReposition`), its 3-bucket
   unit-type-class dispatch (6/7, 9/10, 3 — the 9/10 bucket falls through,
   no `break`, into the 3 bucket), and all 11 type-keyed sub-handlers are
   pinned — see "`ai_DrlRedirectOrder`'s redirect tree" above for the full
   dispatch matrix, the common per-handler shape, and the two handlers
   (HQ, Engineer) that deviate from it. Residual uncertainty on the
   resolved codes, bounded and non-blocking: whether 0x4b is a true
   synonym of Attack(3) or carries a narrower meaning (every conditional
   in the executor treats them identically, so a port can safely alias
   them). The order-record's field census is resolved — see
   "Order-record fields" above, including a correction to a previously
   wrong `unitNum` offset.
5. **drlaibrn.c (32 fns, 13 named; 3 rows reclaimed by Task 18 — see campaign.md) —
   SUBSTANTIALLY OPENED (Stage 7 Task 12/12b). Sync note (fix round): this
   item previously listed the redirect tree, the posture predicates, and
   the group-formation key as still-open — all resolved since dea4c58/
   1c3d1e8, stale wording removed.** The primary-path question (does this
   twin actually run in ordinary single-player play) was already answered
   yes (Stage 6 Task 4.6 dyntrace — see combat.md's "Dyntrace 2026-07-11"
   section), and the EXECUTOR half was mapped by Stage 7 Task 11 (drlai.c's
   executor arms, the order-record fields, the `ai_DrlProcessOrderMessage`
   funnel, half-turn pacing, the `g_AiAutoPlay` seat encoding — see the
   sections above). **The PLANNER half is now mapped too**:
   `ai_DrlSetupTurnOrders`'s full seven-step sequence, the per-side group
   table (`g_AiGroupTable`/`DAT_005df2c0`) record layout including both
   its posture enum (all five formation predicates opened and named) and
   its order-code enum, group formation (`ai_DrlFormGroups`, its
   classification key `ai_DrlGetUnitOrgGroupKey` opened — an org-hierarchy
   lookup, not unit-type as first guessed), strategy-to-group-order
   propagation (`ai_AssignGroupOrders`/`ai_AssignDefensiveGroupOrder`
   interiors), and the per-unit order-emission core (`ai_DrlEmitGroupOrders`,
   004a7bb0) with its full 13-arm decision-value table. **`ai_DrlRedirectOrder`'s
   own unit-type-keyed sub-handler tree for actions 6/7/9/10 is now also
   fully opened** (item 4 above) — all 11 sub-handlers, both gates, the
   dispatch matrix, the common per-handler shape, and the re-queue-loop
   termination mechanism (a genuine Formation-toggle convergence, backed
   by an independent supply-exhaustion gate — see "Re-queue loop
   termination" above). **Genuinely still open, unchanged**: the ~12
   `ai_Assign*GroupOrders` scoring sub-helpers (owner-ruled approximate,
   no dig — see their PORT RULE in "Residual walls" above) and a handful
   of leaf helpers one layer below the redirect tree (candidate scanners,
   per-type target selectors, hex-scoring functions — also "Residual
   walls" above). Aibrain.c's four local-path planner-internals functions
   (item 2 above) remain untouched — out of this lane's DRL-only scope.
6. **newai.c un-named middle (~70 fns).** Between the strategy functions sit
   group-geometry/evaluation helpers with few strings; tag-only.

What this lane asserts is understood, and Stage 7 can build on: the
**entry-point wiring, the order-queue data structure and lifecycle, the
strategy state machine and its aiprefs knobs, the combat/state handoffs, and
the module boundaries**. What it does not claim: any planner heuristic's
actual decision rule.

## Open questions / unresolved

- **ANSWERED (Stage 6 Task 4.6 dyntrace, 2026-07-11), was: "`FUN_0045f350`
  (the shared attack-issue path between UI/AI and combat_DoTheCombat) is
  un-owned."** It is not a shared path at all — `FUN_0045f350` and the
  whole non-Drl `ai_CommitOrder` family it's reached from are only
  reachable when `g_ScenarioLoaded == 0` (i.e. not during a real battle);
  the LIVE attack-issue path (both UI and AI) is
  `input_HandleAttackClick`/`ai_DrlProcessOrderMessage` into the DRL
  combat engine. See combat.md's "Dyntrace 2026-07-11" section. No longer
  open; no seam left to claim for this specific question.
- **ANSWERED (Stage 7 Task 11), was: "Whether `g_AiAutoPlay` (005f4e58)
  encodes more than on/off (e.g. which sides are computer) is unconfirmed."**
  It's plain on/off, recomputed fresh every half-turn; the actual seat
  decision lives in `g_GameType` × `g_CurrentPhase` — see "Seat encoding"
  above for the full table and the menu-command write sites.
- `ai_WriteBattleStats` (004aa610) writes a tab-separated stats report —
  purpose (balancing telemetry?) unknown, tentative.
- **ANSWERED (Stage 7 Task 11), was: "The 0x24-byte order record has 9
  dwords; only +0x04 (action) and +0x14 (unit_num) are pinned."** 6 of 9
  fields now pinned (including a correction to the +0x14 pin, which was
  actually `targetHex`, not `unitNum` — the real `unitNum` is +0x00) — see
  "Order-record fields" above and `Cwg2AiOrderRec` in types.h. Two dwords
  (+0x08, +0x0c) remain fully opaque; +0x1c is opaque but at least known
  not to be touched by the queue writer.

## Stage 14 T1: AI LOS sites (2026-09-30)

Notes-only pins; raw windows and call-site census in
`/private/tmp/cwg2-stage14-t1-evidence/` (`raw-pins.txt` "Q17",
`callsite-census.log`). LOS module itself: combat.md "Stage 14 T1 pins".

- **AI attack execution (P-5).** `ai_DrlProcessOrderMessage` (`00476e60`)
  action 3/9/0xa/0x4c (and 6/7 unless roster `+0xd4+0x1c & 4`) selects the
  unit, then calls `input_HandleAttackClick` (`00416c10`, `:277`) directly —
  not `input_HandleMapClick` — and only when `FUN_004752d0` classifies the
  target hex as kind 2 (other side, occupied). `00416c10` routes every
  Range ≥ 2 weapon through `00490430`, so the AI is subject to Line of Fire
  code 0xc under the shared `DAT_005f3df9`, and AI indirect shots perform
  the same roll/scatter CRT draws; `DAT_004f9ef4` is only ever set there and
  travels in the `'A'` command (`input_ApplyAttackCommand` copies
  `param_1[7]`). The empty-hex consent modal `0x77` is never reached by the
  AI (no kind-0 target); `00477660` case 0x77 would answer 6 (Yes) with no
  draw. `FUN_004816f0` is NOT input synthesis: it ORs a flag into roster
  `+0xd4+0x18` (or the battle-data twin).
- **`00437f10` fire richness (P-16 site).** Counts other-side units (roster
  `+0x98 < 1`) within weapon Range of the candidate hex that
  `004333f0(candidateCol, candidateRow, enemyCol, enemyRow)` can see — caller
  order, no sort, unconditional (no preference). Sole caller `00436e90`
  (`0x436f42`). `00436e90` = `((elevGrid(candidate) + richness*5)*2 +
  Prepared(+0x28))*5 + Morale(+0x38)*g_AiDefensiveMoraleWeight +
  Natural(+0x2c)*6 + 5/(dist+1)` (+ `100/nearest` for 2 < nearest < 7); the
  "unpinned +0x30+8" term is `MapHex::elevGrid` of the candidate hex (mhx.md
  field 6) — map elevation, not LOS. Owner ruling: document-only; the port
  keeps it 0 (`kElevationTermUnported`), T8 files the issue.
- **`00438030` (P-8).** Nine call sites, all in the `ai_DrlRedirect*` tree
  (`0043869f`, `004387df`, `00438b0b`, `00439821`, `00439d5b`, `0043a056`,
  `0043a16b`, `0043a3ab`) and `0043b910` (`0043b9d8`); the redirect tree is
  unported (`ai_turn_driver.cpp` default branch), and the port's
  `findNearbyEnemyUnits` is `00437e60`. No live port consumer.
- **`0043ae00` (P-8).** Count of other-side units within Range of the
  unit's own hex that `004333f0(enemy, unit)` can see. Sole caller
  `004a7460` (`0x4a7571`, drlaibrn.c), which sorts an AI group's phase
  member list by distance to the group destination with LOS-capable ranged
  units keyed 0 (first); its own caller is `004a6f20`. The port's
  `formGroups` keeps roster order and has no member sort — no consumer.
- **`00475980` / `00478310` (P-17) — DEAD in the original.** Direct call
  sites: `00475980` ← `0x475ef0` (`ai_DrlExecuteOrder`) and `0x478475`
  (`00478310`); `00478310` ← `0x475f04` (`ai_DrlExecuteOrder`) only. Both
  `ai_DrlExecuteOrder` sites sit in the `local_4c == 6 || == 7` branch
  (`475e36..475f52`), but `local_4c` is copied from the action
  (`475c4c..475c50`) AFTER the entry test `475b6f..475ba0`, which sends
  actions 6, 7, 9 and 10 straight to `ai_DrlRedirectOrder` and returns
  (`476730..476740`). Nothing in between writes 6 or 7. The branch, and
  with it `00475980`'s unit-0 LOS (`DAT_005f3168`, BSS, never stored: all
  six references are reads or the save-block round trip), is unreachable —
  no port counterpart is added.

## Stage 14 close-out (T8): AI LOS as implemented (2026-10-01)

- **Ported (T5 `9817c6f`, `1cfaef7`, `2b8e29c`).** `00437f10`'s fire-richness
  LOS sits in `scoreFriendlyHex`'s ranged branch, which edits the existing
  loop (S7-22: no fourth nearest-enemy loop). `losHexToHex(candidate,
  enemy)` uses caller order and is applied unconditionally (not tied to the
  Line of Fire preference). The `00436e90` candidate-elevation term is
  `kElevationTermUnported = 0` (document-only, owner ruling; ported in Stage 25, #40). The melee
  scorer's matching `unk_0x30+8` term is named map elevation.
- **AI attack execution (P-5).** AI attacks go through the shell's attack
  seam, so they share Line of Fire code 0xc (headless default on), the
  indirect roll and scatter on the single gameplay stream, and auto-Yes for
  the consent modal. The AI driver pre-filters targets on the LoF-aware
  `devAttackRangePtr()`, so it does not hit a reject/retry loop. Grind
  evidence: T4 dropped or retargeted four direct-fire AI attacks in
  MALVER2/WASH2 whose LOS is blocked. T7's indirect roll changed MALVER2,
  WASH2 and 2VICKS5 outcomes.
- **Not ported.** `00438030` (no live consumer: redirect tree); `0043ae00`
  (no member sort in `formGroups`); `00475980`/`00478310` (dead in the
  original, P-17). Another site uses the LOS-aware scorer `004369e0`: for
  Range > 1 it calls `00436e90` → `00437f10`. Its callers are decision 9's
  `ai_DrlBestAdjacentAttackHex` (`00436540:15,24`),
  `ai_AssignDefensiveGroupOrder` (`0043bbb0`, via `00436fc0`/`00437020`),
  `ai_DrlRedirectArtillery67` (`00438780`, via `00439400`), and
  `00435210` (via `00435480`), as well as `ai_DrlAssignBestScoredHex`
  (`00436750`), which the port does mirror. The port's
  `bestAdjacentAttackHex` (`ai_planner.cpp` ~:573) scores by
  nearest-enemy distance, so decision 9 has no LOS term. A comment for #17
  is drafted in the T8 evidence.


## Stage 25 — #40 the AI hex scorers' map-elevation term (2026-11-24)

- **Pin.** `g_MapHexGrid[hex].unk_0x30+8` (hex `+0x38`) is MHX field 6, stored raw by `00413d10` case 6
  (`_atoi`). That is the only write to it in the decompilation, so it is static map data
  (`MapHex::elevGrid`). `00436e90:19` opens the ranged score with it:
  `((elev + richness*5)*2 + Prepared)*5 + Morale*W + Natural*6 + 5/(dist+1)` (+ `100/nearest` for
  2 < nearest < 7). `004369e0:38-43` adds `elev*3` (Range < 2; the `*20` arm is dead under the Range > 1
  delegation) after the VP term, beside `Natural*6`.
- **Ported.** `elevationAt` (`ai_planner.cpp`) feeds both arms of `scoreFriendlyHex`. The Stage 14
  "document-only" hold was pending this issue.
- **Reach.** The five standard AI grinds (3VICKS2, BULL1, 2VICKS5, MALVER2, WASH2; `--end-turn 1
  --ai-ticks 400`, and `--end-turn 6 --ai-ticks 4000` on four of them) never call `scoreFriendlyHex`
  (decisions 8 / 10 / 0xb), so their logs, stdout and screenshots are byte-identical before and after. A
  throwaway corpus probe over all 213 scenarios at load (every on-board unit's radius-3 candidates through
  `findNearbyFriendlyHexes`) found that the term changes the best-scoring hex for 1,181 of 13,332 units
  (435 of them ranged). Every map has non-zero elevations.
- **Side finding (for #76).** `004369e0`'s VP gate reads `unk_0x98[0] + unk_0x98[1] < 1`: cell `+0x98`, which
  `00413d10` case 0x12 loads from MHX field 18, and which `0045c1e0`'s capture gate also reads. The port
  models that gate with `vpOwner` (no entry = unclaimed). Whether `+0x98` is ownership is unpinned.
- Tests: `ai_planner_test.cpp`, "scoreFriendlyHex adds the candidate hex's map elevation". Mutation check:
  `re/export/stage25-evidence/mutate_s25.py`.

## Stage 30 — #119 the exec dir for `aiprefs.txt`, #118 `ai_CalcMenRatio` `0043b250` (2026-11-26)

Pins: `re/export/stage30-evidence/pins-stage30.md`. Grinds: `grinds_s30.sh` / `.log` in the same directory.

- **#119.** `loadAiPrefs` reads `GameDataPaths::execDir / "aiprefs.txt"` (`0043c430`'s CWD-relative `fopen`).
  Every `GameDataPaths` in `main.cpp` (headless runner, `--scenario` and `--load-save` pre-loads, grind tables,
  interactive shell) now comes from `resolveGamePaths`: `--exec-dir <dir>`, else `CWG2_EXEC_DIR`, else the data
  root (`resolveExecDir`, `gamedata/gamedata_paths.h`). The data root ships no `aiprefs.txt`, so the default still
  gives the no-file prefs (threshold 0, change chances 0); `gamefiles/WIN95` gives 1.0 / 50 / 50 / 50.
  - Grinds with `--exec-dir gamefiles/WIN95`: BULL1-ai0 and MALVER2-ai1-end1 go Attack → Defend (men ratio
    below 1.0, VP-hex ratio above it). A run with threshold 1.0 and every change chance 0 gives the same 21
    outputs, so the change rolls moved nothing in this set.
- **#118.** `menRatio(state, a, b)` (`rules/ai_planner.cpp`, declared in `ai_planner.h`) is `0043b250`: Σ men of
  side a over Σ men of side b across `units` and `pendingReinforcements`, no gate, 1000.0 when b's sum is 0
  (`43b298`). The caller order is (side, other) (`43b046` / `43b047`). It replaces `(men+1)/(men+1)` over
  on-board units.
  - Bounds: load-dropped off-board units (hex 99999, arrivalTurn 0) are in neither vector, but the corpus has
    none. A trapped unit adds 0 in both: the port zeroes its men, and the original deletes the record at the
    wrapper tail. The one exception is #64: a defender trapped in exchange 1 of a held Charge is never deleted
    by the `48dd0a` tail, so the original keeps its `+0xbc` and counts it, while the port has zeroed it.
  - At threshold 1.0 the +1 cannot carry a ratio across 1.0, so only the pending term moves the grinds:
    GETTY1-ai0-end1 goes Attack → Defend (side 1 has 46,075 men pending; ratio 1.216 → 0.807, VP-hex 2.06).
    No existing test number moved.
  - Tests `[stage30]` in `ai_planner_test.cpp` and `aiprefs_test.cpp`. Mutation check
    `re/export/stage30-evidence/mutate_s30.py`: 12 mutants (resolver order ×4, men ratio ×8), all killed.

### Repeating the AI grind across turns (#121)

Run `./build/cwg2_tests '[ai-grind]'` with the bundled data and preferences.
The HARDEE2 case uses battle seed 11 and AI seed 23. It ends each human half
without orders and runs the Union computer through five complete halves.
With the scenario's `VP=0,200` all 24 groups defend throughout (#171).
Clearing only the hint puts all 24 groups on Attack for four turns. The fifth switches the
global strategy to Defend, with 12 groups switching and 12 keeping Attack.
This exercises the disagreement roll in `0043af20` (`43b1ea..43b203`) and
the carried group orders in `0043b420`. Rebuilding from scratch would switch
all 24. The port uses the no-HQ branch described above.

The Stage 30 `3VICKS2-ai1` command leaves the human in control. The scenario
has `first_player=0` and the computer is side 1. The screenshot driver runs
all requested End Turns before its AI updates. More ticks cannot end a human
half. With `--scenario 3VICKS2 --side 0 --ai-side 1 --ai-ticks 400`, the
combat log contains only its header. Adding `--end-turn 1` gives a turn
transition followed by computer orders in the same 400 ticks. When the
human regains control, another human End Turn is needed for the next plan.

## Group target assignment (#17)

### Nearby enemies

The AI lane keeps `findNearbyEnemyUnits` and the distance scorer, moves
usage into group emission and tests both fallback routes and the radius
boundary. The recorded combat replays do not contain planner candidate lists.

- `4a80df..4a8115` passes radius **3** and group +0xc to `00437e60`,
  then the same objective as the fallback argument to `00437250`.
  Only the second search in decision 0xc uses radius 10 (`4a8426`).
  `437ea2..437ee2` takes up to 20 opposing entries with arrival +0x98
  at most zero within the inclusive radius. The port excludes dead slots
  it retains in the active vector after deletion.
- `437253..437262` clears 20 counters at entry, once per group phase.
  `4372d3..437329` keeps the first strictly nearest enemy to each member
  among slots used fewer than twice. `43732b..43736e` takes the first
  listed enemy when all slots are full, without incrementing its count.
  An empty list uses the supplied fallback and still queues action 6
  (`437385..4373aa`). Other groups get fresh counters.

### Friendly positions

The AI lane uses `originalHexOnMap` in the friendly gatherer, applies
the assignment gates around `scoreFriendlyHex` and `scoreEngineerHex`,
and tests objective location, exclusions, ties, usage and both fallbacks.

- Decisions 8, 10 and non-org 0xb gather within three of group +0xc
  and pass that same objective as fallback (`4a81f2..4a822d`,
  `4a82a9..4a82e4`, `4a836b..4a83a6`). Only 10 excludes the
  scoring unit's current cell. `437c7f..437cf7` scans column first,
  then row, checking playable coordinates, inclusive distance, then
  empty or first occupant friendly. The width comparison on the high
  row at `437c22` cannot add or lose a valid in-radius cell because
  `00475620` and the distance test still run.
- `436769` clears the flags. `4367fe..436867` accepts unused slots
  and takes only strict improvements over −99999, using `00436c90`
  for class 2 and `004369e0` otherwise. `436877..4368ad` marks the
  winning slot once. With candidates but no winner it uses slot zero,
  even if excluded, without marking. An empty list gets the fallback
  (`4368ca..4368eb`). All three paths queue action 9. With no map
  the port supplies an empty list.

### Light group attack targets

The AI lane reuses the assignment loop for both hex scorers and nearest
enemy selection. Test the weak-objective cap and both empty-list branches
of decision 0xc.

- `4a83da..4a8403` selects action 3 for the whole group when the weak
  objective list is nonempty. `436629` clears counters. `436692..4366d6`
  scores slots used fewer than twice with `00436910` and accepts only a
  strict improvement over −99999. `4366d8..43670a` uses the first slot
  without increment when no score wins. This is the same selection loop
  as friendly positions with a different cap and no own-cell exclusion.
- Only an empty objective list reaches the radius-ten search at
  `4a8418..4a8454`. With no nearby opponents, `4a8462..4a84ad` uses
  `00435c80` for action 6. `435ccb..435cda` sums opposite-side units'
  +0x90 and +0x94 when arrival +0x98 is at most zero. These are column
  and row (43/43 in the BULL1 capture, see combat.md). `435ce4..435d58`
  divides each by the count, rounds each separately with `00475250`,
  then encodes the pair with `00475510`. The port's active vector omits
  pending units and retains deleted slots with zero men. For a synthetic
  turn with no opponents at all, the port keeps the objective to avoid
  dividing by zero.
