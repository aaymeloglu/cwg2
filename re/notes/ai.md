# AI lane — structure and entry points

Maps `Cwg2.exe`'s computer-player machinery: the idle-tick entry, the per-turn
order planner, the order queue + interpreter, the global strategy layer, and
the `aiprefs.txt` tuning knobs. This lane is a **structure pass**, not a
heuristics pass: the plumbing (who plans, who executes, where orders live, how
the AI hands off to combat) is mapped; the decision heuristics inside the
planners are deliberately left opaque and flagged for Stage 7.

Addresses/paraphrase only; no decompiled bodies. Rows in
`functions.d/ai.tsv` (277 functions, 44 named), `globals.d/ai.tsv` (15),
plate comments in `comments.d/ai.tsv`.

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
| `005b0880` | `g_AiOrderQueue` | order array base, **0x24-byte (9-dword) records**; action code at +0x04, unit_num at +0x14 |
| `005df2b0` | `g_AiNumOrders` | num_of_ai_orders; assert <= MAX_AI_ORDERS (0x1450) |
| `005e01a8` | `g_AiCurrentOrderNum` | current_ai_order_num; reset by ai_SetupTurnOrders, bumped by ai_AdvanceOrderIndex |
| `00505270` | `g_AiCurrentOrder` | global_current_ai_order pointer, set by ai_CommitOrder/ai_TraceOrder |
| `004fd4dc` | `g_AiProcessing` | reentrancy guard around the brain+apply |
| `004fd4d8` | `g_AiOrderResult` | execution result code; initialized -1 by ai_ExecuteOrder/ai_DrlExecuteOrder/FUN_00436230; tested against 0x71/0x72/0x75 to drive follow-up moves; only observed non-(-1) writer is FUN_00477660 (drlai.c), which stores its parameter. |

`ai_GetNextOrder` (004c0ab0) returns `&g_AiOrderQueue + g_AiCurrentOrderNum*0x24`
(asserts index in [0, num_of_ai_orders)). `ai_ExecuteOrder` (004c0be0) is the
interpreter — a `switch` on the action code; **action codes observed: 2, 3, 4,
5, 6, 7, 0x47, 0x48, 0x49, 0x4b, 0x4c** (0x49 doubles as the queue terminator
appended by the planner). `ai_CommitOrder`'s switch additionally handles 1,
0x46, and 0x4a, which were not observed in built queues. The meanings of
individual codes are *not* pinned to labels — an executor-arm-by-arm read is
Stage 7 work.

Order lifecycle is traced to `logs\ai.log` by `ai_TraceOrder` (004c27c0) /
`ai_DebugLog` (004c28f0) with phase codes 0x47 (committed) / 0x48 / 0x49
(fetched) / 0x4a (advanced) — these leaked trace strings ('AI Trace:',
'AI Processing Order:') drove most of the naming in this lane. **Caution:**
the order *action* codes and the ai_TraceOrder *phase* codes are two different
enums that happen to share values (0x47/0x48/0x49/0x4a appear in both) — do
not conflate them.

## Strategy layer (newai.c)

`ai_CalculateGlobalStrategy` (0043af20) picks **Attack(1) vs Defend(0) per
side** into `g_AiGlobalStrategy` (005df2b8, int[2]; 99999 = NAI_GLOBAL_NONE,
asserted never left there). Inputs: `vp_ratio`, `vp_hex_ratio`
(ai_CalcVpHexRatio 0043b2f0), `men_ratio` (ai_CalcMenRatio 0043b250) compared
against `g_AiGlobalAttackThreshold`; a `_rand()%100 < g_AiGlobalChangeChance`
gate (rng_RandCrt `004df000` — see [rng.md](rng.md)) randomly flips the
standing strategy per turn (`g_AiStrategyThisTurn`
005df2a8 holds the pre-gate recompute). `ai_AssignGroupOrders` (0043b420) then
propagates the global strategy down to each group's order through the HQ/group
change-chance gates; `ai_AssignDefensiveGroupOrder` (0043bbb0) is the
defend-and-fall-back vs defend-in-place arm.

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

## Module / cluster structure

Eight source modules make up the reachable AI cluster (placed by `__FILE__`
asserts and leaked strings); ~277 functions total, 44 named:

| module | span | fns | named | role |
|---|---|---|---|---|
| pattern.c | `0040c920`–`004128b0` | 42 | 0 | pattern/board analysis — **fully opaque** (below) |
| newai.c | `00435660`–`0043c6d0` | 78 | 6 | global strategy + group orders + aiprefs |
| drlai.c | `00475740`–`00478560` | 24 | 6 | DRL twin of the Ai.c executor |
| AUTOMOVE.C | `004820f0`–`004835d0` | 14 | 3 | unit auto-move pathing (move area, move steps) |
| Aibrain.c | `00486fb0`–`0048a110` | 45 | 9 | per-turn planner, groups, unit-for-order picking |
| pattsupp.c | `00499d50`–`0049a3d0` | 7 | 0 | pattern.c support — opaque |
| drlaibrn.c | `004a6e70`–`004aa610` | 32 | 2 | DRL twin of the Aibrain.c planner (3 rows reclaimed by Task 18 — see campaign.md) |
| Ai.c | `004c0a10`–`004c4bb0` | 32 | 18 | order queue executor, tracing, combat-line build |

AUTOMOVE.C's named trio — `ai_AutoMoveFindPath` (004821e0),
`ai_AddMoveAreaHex` (00482ae0), `ai_BuildMoveSteps` (00482d30) — is a
flood-fill move-area builder plus ordered step-path extractor (asserts on
MAX_X_SIZE*MAX_Y_SIZE and MAXMOVESTEPS bound them); its cost function
interiors are unread.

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
   (Aibrain.c).** The four-step sequence ai_SetupTurnOrders runs to actually
   fill the order queue. Their outputs (orders appended, groups formed) are
   visible; their decision logic is not. **Opaque from here — Stage 7.**
3. **`ai_AssignGroupOrders` (0043b420) / `ai_UpdateSupportGroups` (00488df0)
   interiors.** The entry conditions and leaked order-change strings are
   mapped; the scoring heuristics inside (what makes a group flip order, when
   an artillery support group forms) are not. `ai_UpdateSupportGroups`'s only
   leaked string is the dissolution message. **Opaque from here — Stage 7.**
4. **Order action-code semantics.** Codes 2–7/0x47–0x4c are enumerated from
   the switch, not labeled; each executor arm needs an individual read.
5. **drlaibrn.c (32 fns, 2 named; 3 rows reclaimed by Task 18 — see campaign.md).** The DRL planner twin is placed but
   essentially unread; assume it mirrors Aibrain.c only loosely until proven.
   **ANSWERED (Stage 6 Task 4.6 dyntrace, 2026-07-11) — the primary-path
   question this item raised is resolved: yes, `g_ScenarioLoaded` IS set in
   ordinary single-player play (before the player ever reaches the
   turn-order UI), so this under-read twin (plus drlai.c) IS the code that
   actually runs** — see combat.md's "Dyntrace 2026-07-11" section for the
   full dispatch trace (traced via `ai_ProcessTurn`'s own gate and
   `ai_DrlProcessOrderMessage`'s call into `input_HandleAttackClick`, the
   same entry human clicks use). **Still open, unchanged**: the DRL
   planner's own DECISION heuristics (drlaibrn.c's 32 functions, mostly
   unread) — resolving the primary-path question tells you WHICH code runs,
   not what it decides; Stage 7 still has that reading to do, now with
   confidence it's reading the right module.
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
- Whether `g_AiAutoPlay` (005f4e58) encodes more than on/off (e.g. which sides
  are computer) is unconfirmed; only its non-zero gate is observed.
- `ai_WriteBattleStats` (004aa610) writes a tab-separated stats report —
  purpose (balancing telemetry?) unknown, tentative.
- The 0x24-byte order record has 9 dwords; only +0x04 (action) and +0x14
  (unit_num) are pinned. The other seven fields need the executor-arm read.
