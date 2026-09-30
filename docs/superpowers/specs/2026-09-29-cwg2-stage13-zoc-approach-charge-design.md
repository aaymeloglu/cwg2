# CWG2 Stage 13 — ZOC and Approach Charge: Design

**Date:** 2026-09-29
**Status:** Andy approved the Medium anchor, approach A, architecture,
validation, and all-visible ZOC boundary during brainstorming. Andy approved
the written spec after `8a16576` and requested execution ("Proceed").
**Parent spec:** `2026-07-04-cwg2-mac-port-design.md`
**Previous stage:** Stage 12, PR #34, merged at `ae046b1`; reported baseline
1264/1264 tests green and both CI checks passed. The independent Stage 13
baseline reran 1264/1264 with zero warnings/skips; see the plan close-out.
**Integration branch:** `stage13`, cut from fetched `main @ ae046b1`.

## Goal and approved scope

Complete the bounded ZOC full-MP and move-and-attack approach/Charge slice
identified by `re/notes/orders.md` STATIC PIN follow-ups (c)/(d). Pin the
original eligibility, affordability, and actual MP writes independently,
then make movement range, attack highlighting, Charge evaluation, and
execution agree within the port's existing battlefield model.

Andy selected approach A: the complete bounded slice, with the S10-3 movement
split and S11-4 input/attack split included in Medium. The rejected alternatives
were minimal corrections retaining duplicated approach selection (B), and
full original movement-command/path-search reproduction at Large (C).

Success does **not** require a change to approach debit. The claim that
attack approaches are free is unproven; if the original charges those steps,
retain correct debit and correct the old notes. The stage must resolve the
evidence and implement the resulting bounded contract, not manufacture an
asymmetry to match the historical hypothesis.

## Evidence and the independent pin gate

The brainstorming reads establish a candidate boundary, not a completed
raw-byte execution pin. Before any behavior change, a notes-only task must
independently verify these findings and receive spec-compliance review,
then quality review:

| Area | Evidence to verify and record |
|---|---|
| ZOC source | `state_IsZocHex` (`0045d7c0`) tests enemy occupation of the queried hex or a neighbor through `FUN_0045d860`. The neighbor helper checks its first occupant's side and `FUN_004b79b0` visibility, then whether any occupant's type has `ZOC` (`+0x50`) and either formation 1 or no `Form Change` (`+0x4c`). Verify boolean grouping, occupant iteration, side ownership, field identities, and edge cases. |
| Movement restriction | `00414e30` tests source and destination ZOC with `(MP < fullMP OR distance(destination, actual unit origin) > 1)`. Verify raw arguments, the full-MP source, origin operand, flee bypass, and ordering relative to terrain legality, enemy occupation, and climb. Do not replace original-origin distance with distance across one adjacent edge. |
| Hypothetical path state | `0045e520` temporarily substitutes current MP minus cumulative cost before evaluating a further edge, then restores it. Pin the original-origin and MP state carried through flood, path construction, and execution, including the exact `MP == 1` interaction. |
| Approach selection and budget | Trace `input_HandleAttackClick` (`00416c10`), its path/penultimate-hex handling, terminal attack-cost edge `00415420`, and affordability routine `00491760`. Identify movement, formation, and attack components, the state each reads, and direct versus approach cases for Range 0, 1, and greater than 1. |
| Execution and debit | Follow the move command built at `00416de4` through `input_BuildMoveCommand` (`0044c130`), queue `0044bd20` case M, and `input_ApplyMoveCommand` (`0044d4e0`) to `state_ExecuteMoveOrder` (`0045c1e0`). Check metadata, flags, formation timing, every relevant MP write, and `combat_MoveUnitUpIntoBattleHex` (`0048a330`). |

The debit-suppression parameter of `0045c1e0` is not evidence that attack
approaches are free. The nonzero caller found during brainstorming,
`0044d710` via `00498be0`, belongs to retreat/displacement. The ordinary
move-command handler passes `0, 0, 0` to the executor. Trace the complete
live attack chain before assigning any special cost or suppression mode.

The pin records caller addresses and operands, raw instructions for dropped
arguments/ambiguous reads, and corpus checks for relevant UNITTYPE/terrain
columns. It explicitly distinguishes budgeting from actual debit and attack
move-up from retreat/displacement. Correct contradicted STATIC PIN text and
affected implementation comments; do not leave old assertions standing as
current contracts.

Scope-neutral corrections from this pin are reflected in the spec and plan
before implementation. If fidelity inside this boundary requires full
command-engine recreation, alternate-path machinery, or another material
expansion, report the conflict to Andy before coding it. Oracle sessions are
only for a specific gap that shards, raw binary inspection, and corpus
evidence cannot settle; state what was tried first. No oracle is requested.

## T1 scope-neutral verified corrections (2026-09-29)

The notes-only raw/corpus pin in orders.md establishes that ordinary approach
steps are charged: attack M uses executor flags0,0,0; debit suppression0,1,1
belongs to retreat. UNITTYPE.MP is +0x30, ZOC +0x50, Form Change +0x4c;
neighbor projection checks first occupant ownership/visibility, then any
occupant with ZOC and (formation1 or no Form Change). Movement compares the
destination with roster currentHex +0x8c, not the adjacent source.

Original flood/validation use raw cumulative costs without collapsing MP1;
execution collapses1→0 after each movement debit. The port keeps raw path
costs for ranking/reporting and carries actual hypothetical remaining MP for
eligibility, preventing range/plans that cannot execute. Its fixed command
origin also remains fixed for above-full-MP cases where the original executor
has already relocated its live origin. Invalid map neighbors are skipped;
the original ZOC helper ignores the neighbor function’s invalid return.
These bounded execution-consistency/safety differences are disclosed.

Formation also subtracts Form then collapses MP1→0. The shared formation
owner must apply that write for both manual and attack auto-reform, and its
preview must expose resulting MP. Rejected direct/approach preflight consumes
no formation fatigue or RNG; success applies the existing fatigue exactly
once, retaining its current ordering. This explicitly includes the shared
manual formation caller, with separate regression coverage.

Range1’s original affordability helper early-exits on target Attack alone,
even though its command lane still charges approach and formation. The
approved complete-feasibility contract intentionally includes all those
costs for Range0 and1. Range>1 remains direct only. Original terminal battle
move-up and the port’s existing final attack MP0 policy stay distinct;
no combat exchange/order change is authorized by this pin. The plan’s T1
Verified prescriptions bind exact APIs, step order, fixtures and mutations.

## Architecture and behavior

### 1. Behavior-preserving structural checkpoint

Split movement into `movement_cost.cpp` for terrain/road-cost resolution and
`movement_flow.cpp` for step evaluation, range flood, legal moves, paths, and
execution. Retain appropriate shared primitives in the existing `movement.cpp`
if useful; do not delete files not created by this stage. Keep pure terrain
cost separate from state-dependent movement/ZOC eligibility.

Split `battle_screen_input.cpp` at the documented seam: selection, arming,
panel/voice, and ordinary input handling remain there; attack orchestration
goes into `battle_screen_attack.cpp`. This is a translation-unit split, not
a new general input framework. Register source files and preserve behavior,
public contracts, RNG consumption, and fixed-seed output. Both splits pass
their structural checkpoint before any rule change.

### 2. Shared movement/ZOC eligibility

Provide one rules-level ZOC predicate and a shared step-eligibility operation
used by path/range evaluation and execution. Its inputs must distinguish
the adjacent source, candidate destination, original origin, and hypothetical
remaining MP. Do not mutate live state to simulate path steps. Implement the
verified order and MP semantics; do not silently make planning more permissive
than execution or invent how the one-MP quirk interacts with the gate.

The approved visibility boundary is **all visible**, matching the port's
current battlefield model. The original visibility helper returns true when
fog of war is disabled. Reproduce the other verified projector/type/formation
and occupancy rules without introducing persistent visibility state or fog
of war. Document that this is not full original visibility fidelity.

Preserve the current stacking owner rulings, transit behavior, terrain and
road/climb costs, and ordinary movement semantics except where the verified
ZOC rule requires a change. Existing fleeing/displacement behavior is not
silently subjected to an ordinary-movement gate.

### 3. One read-only attack/approach planner

Place the planner at a cycle-free rules boundary above movement. It may
compose movement and existing combat previews; movement costs/flow must not
include `combat.h`. Shell input orchestrates the result. Do not introduce a
second approach selector for Charge or let execution recompute a different
candidate from a cached movement overlay.

For an attacker and target, return either a concrete rejection or a plan
containing the selected path and approach hex (or direct-attack case), the
affordability breakdown, and independently verified execution-cost
information. Use existing formation/attack-cost previews and complete
ordinary attack eligibility. Planning is read-only and consumes no RNG.

At the pre-stage baseline, `selectApproachHex` chose the cheapest reachable in-range hex,
breaking ties by hex ID, while highlighting probed full attack eligibility
at every candidate. That could select an unaffordable attack even when another
candidate was feasible. The shared planner must consider complete feasibility
before choosing a candidate. Retain deterministic cost/hex-ID ordering among
feasible candidates unless the pin establishes a bounded necessary change;
record any deliberate divergence from the original penultimate-path ordering.
Exact original path-search/fallback machinery is outside the approved scope.

Highlighting, human attack orders, and existing AI attack callers consume the
same ordinary attack/approach feasibility. Preserve direct attack behavior
and the current Range-greater-than-1 no-approach boundary unless the pin
demonstrates that a scope decision is needed. Charge evaluates against the
chosen approach hex before any move. Ordinary attack shading is not a promise
that an armed Charge can afford its morale price or obtain human consent.

### 4. Confirmation, execution, and rejection

Use the plan to validate the complete move/formation/attack before mutation.
Preserve Charge's supply and confirmation rules, unit-zero pricing/history
credit, existing AI auto-answer policy, and both wrappers' corrected HTHCF
conjuncts (`0048aba0` and `0048c510`, orders.md section "1b. Charge", T4
correction). Do not change combat exchange order.

When confirmation resolves, revalidate both approach/attack feasibility and
Charge terms against current state. Stale confirmation must not silently
authorize a different path or price. Rejecting the stale accepted plan and
requiring a fresh command is sufficient; no new confirmation modal is needed.
Keep existing stack-choice/Charge sequencing, rejection notices, and transient
arm/pending-state transitions unless the approved behavior requires a change.

Declining or failing validation leaves gameplay state and RNG unchanged.
That guarantee is separate from clearing pending UI requests or consuming an
armed flag under existing rules. Test observable position/stack membership,
MP, formation, dug-in, supply, morale pools, history, VP, and undo state;
rejection must not leave a movement animation or committed move/log artifact.
Successful execution keeps those effects consistent with the chosen path and
verified costs. Use focused preflight/execution responsibilities, not a
speculative generic transaction framework.

### Task 6 verified Charge price timing correction

The integrated stand-fast fixture exposed an existing port defect: accepted
unit-zero strength100/rolls3 quotes60, but a return-fire casualty reduces unit
zero to99 before `resolveAttack` rereads its strength and debits59. The original
apply handler prices before the combat wrapper: raw `0044d35e` reads roster
unit0 `+0xbc`, `0044d365` multiplies by rolls, `0044d36a` divides by−5,
`0044d36c` debits the pool and `0044d383` writes history, before `0044d3c2`
calls `0048aba0`. The quotation similarly reads `+0xbc` at `00464bf9` and
divides by5 at `00464c09`. An independent read-only Task6 raw-byte pin
confirmed these sites after the fixture failure; this is a correction needed
to honor the approved consent price and unit-zero pricing rule.

Capture the applicable unit-zero Charge cost in `resolveAttack` after all
rejection preflight succeeds and before the exchange. Reuse that scalar at
the existing successful pool debit/result write. Preserve current Charge
applicability, exchange order, supply, and the existing history write timing;
no new public options field, signature, persistent field or generic snapshot
mechanism is needed. Correct the old comment claiming that a post-casualty
strength reread is timing-equivalent. Regression must retain quoted and
committed60 despite the return casualty, free0, nonzero-attacker payer58,
and unchanged stale-consent rejection. A post-exchange strength-reread mutant
must fail the named price assertions. This bounded correction does not model
the original's unported exchange rounds or move history earlier.

No new save field or BattleScreen modal is expected. Any new modal must go
through the `ModalKind` owner list and receive a pixel render test.

## Validation and acceptance

The implementation plan will name exact commands, fixtures, and registrations.
Acceptance requires the following evidence, not a predicted test count:

1. **Independent baseline and structural checkpoint:** build isolated
   `ae046b1` with independently fetched dependencies and available assets;
   record the full suite and existing fixed-seed grind cases. After the
   behavior-preserving splits, require a warning-free build, full suite, and
   identical grind outputs/RNG behavior before proceeding.
2. **ZOC vectors:** distinguish occupied source from neighboring projector,
   enemy/friendly side, ZOC and Form Change columns, formation, stacked
   projectors, and map boundaries. Cover full/spent MP, entering, leaving,
   traversing, multi-edge paths, and distance from the original origin.
   Exercise equality/boundary conditions and the independently pinned
   one-MP interaction. Range/path results and execution must agree.
3. **Approach and budget vectors:** direct and multi-step attacks; terrain,
   road/climb, formation, exact and insufficient MP; Range 0/1/>1; missing
   target/path, fired state, and supply rejection. Include multiple possible
   approaches where the cheapest reachable candidate cannot afford the
   attack but another can, plus deterministic ties. Compare planner,
   highlighting, and executed path/costs with hand-derived expectations.
4. **Charge integration:** human and existing AI callers, free/paid Charge,
   decline, refusals, and confirmation after state changes. Check the chosen
   approach hex, unit-zero price/history, supply, and AI decision policy.
   Preserve normal/rear HTHCF gates with independent discriminating fixtures.
   Assert no gameplay/RNG changes on rejected or declined orders and correct
   VP, stack, dug-in, undo, logging, and animation effects on success/failure.
5. **Mutation evidence:** targeted mutations of ZOC predicates, original-origin
   distance, MP budget/debit, candidate feasibility, stale confirmation, and
   HTHCF guards must fail the intended assertions. Repair old tests whose
   named gate is masked by another escape/rejection path; do not weaken
   meaningful regression coverage to accommodate changed outcomes.
6. **Final checkpoint:** warning-free build, full suite with actual count,
   corpus tests with no asset skips, RE validators, repeated seeded
   determinism, and baseline grind comparisons. Explain changed outcomes
   using the pin; post-fidelity output equality is not required. No mandatory
   interactive play session is implied by these checks.

## Quality folds and close-out

`docs/superpowers/QUALITY-LEDGER.md` remains the single open-items ledger;
this section describes dispositions, not a replacement ledger. Every
implementer brief quotes matching current open rows verbatim, including
conditional watches. Reviewers check the final touched sites and triggers.

- Pay **S10-3** and the input/attack portion of **S11-4** at the structural
  checkpoint; record actual commits. Reassess S11-4's other file-size watches
  at close-out without claiming the input split pays the entire row.
- Fold **S11-3**'s duplicate `opponentIdx` declaration if `planCharge` is
  touched. Evaluate **S11-2**, **S10-2**, and **S11-1** if their third-copy or
  parameter triggers occur; do not grow duplicate class-resolution homes.
- **S7-6** applies if any listed roster-join site is touched: convert all
  listed sites to one bounds-checked accessor, including the unchecked
  renderer. It is not silently waived or paid by avoiding those sites.
- Header/test/other touched-file watches still apply, including **S7-2**,
  **S7-9**, and **S9-5** if `battle_screen.h` is changed. Do not evade a
  required fold by hiding a necessary change elsewhere.
- **S7-15**, **S8-1**, and **S8-6/S8-13** were paid in Stage 12. The stale
  `combat.h` deferred-cap note is already fixed; none is new Stage 13 work.

Close-out updates affected movement/Charge notes and comments, records pin
conclusions and remaining path/visibility limitations, and reports actual
ledger dispositions. The PR summarizes behavior, tests/mutations, and grind
deltas. Andy squash-merges.

## Binding work sequence and process

Commit and review this spec; obtain written-spec approval; then commit the
detailed plan. Execution independently pins the affected chain, establishes
the baseline, lands the behavior-preserving structural checkpoint, implements
the verified rules/planner and integrations, and completes acceptance. This
was the design sequence before Andy approved execution; the completed task
record and remaining final gates are below.

The main thread coordinates only. Use a fresh implementer per task and
separate spec-compliance THEN quality review for every code batch, with fixes
re-reviewed. The notes-only pin also receives both reviews in that order.
Commit per task with explicit file adds. Codex coordination and available GPT
subagents are authorized; the Fable requirement is removed project-wide.
All other process rules remain binding.

Every subagent brief includes:

> never delete files you didn't create; Andy's untracked files are inviolate.

> run builds and test suites in the FOREGROUND and wait — never background a run and idle.

Every brief reading roster offsets also states:

> g_UnitDataTable[i].unk_0x4 + N is ABSOLUTE roster offset N+4 (stat7 = +0x74, stat8 = +0x78, stat9 = +0x7c).

Every implementer/reviewer worktree uses its OWN build directory and OWN
independently fetched dependencies. Never symlink, copy, or clone dependencies
from another worktree's `build/_deps`. Asset-only `iso`/`gamefiles` links are
allowed; supply assets so local corpus validation has no skips. Preserve all
existing worktrees, evidence, and untracked files, including `engine/.cache/`.
If an agent idles waiting for a run, inspect its own
`engine/build/Testing/Temporary/LastTest.log` (or its actual build equivalent)
and nudge it with the result. Trust compiler/ctest over clangd.

Launch the interactive app only when Andy says he is ready, using
`./build/cwg2 --data iso/CWG2DATA` from the root integration checkout. SDL2 is sdl2-compat over
SDL3: use the existing 640x480 logical event coordinates directly, never
divide by window scale or use `SDL_GetMouseState`. Live clicks use
`screenX = frame.x + lx*2`, `screenY = frame.y + 31 + ly*2`.
`screencapture` works; a black capture may mean the display is asleep.

## Out of scope and preserved Stage 12 boundary

Original-save import (#28), elevation/LOS (#17), faithful replacement-leader
stat sourcing (#27), blind fire/scatter (#10), counter-battery (#11), #15/#18
RE threads, full fog of war, and full original path-search/command-engine
reproduction are outside this stage. Unrelated AI depth and naval/coast-rule
completion are not part of the movement slice. Mandatory ledger triggers
still apply if their sites are touched.

Original melee/rear exchange reconstruction and `00464330` pre-fire policy
remain separate future fidelity work. #22 is closed for existing port
callers only: the first defender forward-family shot and second attacker
HandtoHand shot are not separately modeled, and the existing HandtoHand
return has different timing. Stage 13 neither changes that ordering nor
claims complete original exchange fidelity.


## Close-out checkpoint (2026-09-30)

T1–T7 are integrated through `5fb36b8`, with independent spec-compliance
review followed by quality approval for each task's final author commit.
The plan's close-out records author/integration mappings, exact review
reports and local evidence. This documentation checkpoint does not declare
the later whole-stage audits, root play build, PR or final CI checks complete.

Implemented contracts match the T1 corrections: all-visible first-occupant
ZOC ownership, valid-map edges, fixed command origin, execution-consistent
hypothetical MP1 collapse, charged ordinary approaches, shared manual/auto
formation collapse and complete Range0/1 affordability. One read-only planner
selects minimum (raw path cost, hex ID) among fully feasible endpoints; direct
in-reach and Range>1 behavior stay direct. Human/AI/shading/picker consumers
share it, and stale Charge consent rejects before mutation. Raw budgeting,
actual movement debit, original terminal attack move-up and displacement
remain distinct; final attack MP=0 remains unchanged. The original raw flood,
relocating executor origin, penultimate-path/fallback engine and Range1
underbudgeting are expressly not reproduced. Full fog of war, original edge
memory behavior and original melee exchange/`00464330` fidelity remain outside
scope as stated above.

The T6 local pre-exchange price scalar preserves accepted 60 despite unit-zero
100→99 casualties (old debit 59). Pool/result reuse occurs at the existing
bookkeeping site; history stays late because `refreshUnitMorale` reads it.
This corrects price sampling without claiming original write/exchange timing.
Raw evidence and exact addresses appear in the T6 amendment and orders.md.

The independent baseline is 1264/1264 at `ae046b1`; final T7 code acceptance
is 1297/1297 with 1,370,575 assertions. Final/restored builds have zero warnings
and no corpus/test skips. Three seed1 Stage 13 repeats each pass 33/2943;
three corpus repeats each pass 90/1,271,186. All 61 distinct rebuilt mutations
fail their intended assertions and restore green; two temporary mutants alone
produce unused-local warnings. Invalid attempts remain preserved/excluded,
and isolated redundant post-picker plan reuse has its approved exemption.
Both requested grinds repeat three times with all 20 stream comparisons to
baseline/repeats identical; the direct MP 99/non-Charge harness does not invoke
the new shell approach/consent path. RE lint, coverage 2403/2403 and 33/33,
and Python 36/36 pass. No new oracle session was needed.

S10-3 is paid at `f847331`; S11-4's input/attack split is paid at `c750b20`.
Current lines: movement 205/cost 221/flow 328, input 395/attack 325,
battle_screen 2286, battle_hud 1175, combat 2780. The latter three size watches
remain. `planCharge` and S7-6 joins were not touched; S11-3 remains unpaid.
No owner-header/modal/save-field or third-copy/tail trigger fired; Stage 12's
S7-15, S8-1 and S8-6/S8-13 payments remain historical, not new Stage 13 work.
The Task 8 coordinator separately authorized an AI driver comment correction
to name the shared planner; no runtime tokens or header owner changed.
