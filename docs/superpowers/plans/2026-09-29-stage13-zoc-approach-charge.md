# CWG2 Stage 13 — ZOC and Approach Charge: Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Pin and implement the bounded all-visible ZOC and ordinary attack/approach contract so range, highlighting, Charge, and execution agree without partially committing rejected orders.

**Architecture:** Independently pin the original execution chain, then split movement cost/flow and input/attack orchestration without changing behavior. Put state-dependent movement eligibility below one read-only attack/approach planner; shell input executes its validated result and revalidates pending Charge consent. Preserve existing combat exchange order and the approved port boundaries.

**Tech Stack:** C++20, CMake, Catch2/ctest, Python 3 RE validators, original PE/decompilation and game-data corpus; SDL2 through sdl2-compat.

---

## Approval, evidence boundary, and task dependencies

Read `docs/superpowers/specs/2026-09-29-cwg2-stage13-zoc-approach-charge-design.md`
in full. Andy approved the written spec after `8a16576` and requested execution.
No additional plan approval or execution-choice question is required. The main
thread coordinates only; fresh implementers author every task, with separate
spec-compliance THEN quality review of the exact committed result. Fixes receive
re-review before any dependent work. Available GPT agents are authorized; the
former Fable requirement is retired project-wide.

The integration branch is `stage13`, based on merged Stage 12 `ae046b1`.
1264 passing tests is a reported baseline, not independently rerun during this
planning task. This plan authors no engine changes and launches no application.

**T1 is both a notes-only evidence task and a mandatory plan-refinement gate.**
The raw argument bindings, full-MP source, one-MP interaction, formation timing,
and actual approach debit have not been independently pinned. T1 must commit
complete, pin-specific implementation/test prescriptions to this document and
scope-neutral corrections to the spec, with separate spec and quality approval.
T4–T7 are locked until that amendment passes both reviews. Their task contracts
below define the required work and acceptance; they are not permission to choose
an unverified constant, MP model, or debit-suppression flag during implementation.
T1's reviewed amendment must supply complete code-level steps and literal
hand-derived fixture expectations wherever evidence currently prevents them.

Dependencies: T1 → T2 → T3 → T4 → T5 → T6 → T7 → T8. The independent
`ae046b1` baseline portion of T2 may run alongside notes-only T1. No code task
starts before the T1 gate. Both structural checkpoints T2/T3 must pass before
any behavioral change. All rules/shell implementation tasks serialize.

## Dispatch requirements and environment

Every implementer and reviewer receives the approved spec, this task's complete
text, exact base commit/worktree, allowed files, required commands, review role,
and VERBATIM matching current open rows from
`docs/superpowers/QUALITY-LEDGER.md`. IDs in this plan are an index, not a
substitute for quoting those rows. Re-read the authoritative ledger at dispatch;
include conditional watches. If scope expands, supply the newly matched rows
before touching the new sites. Documentation-only spec/plan authors have no
matching rows unless they also edit a listed implementation file.

Every brief includes these three lines verbatim:

> never delete files you didn't create; Andy's untracked files are inviolate.

> run builds and test suites in the FOREGROUND and wait — never background a run and idle.

> g_UnitDataTable[i].unk_0x4 + N is ABSOLUTE roster offset N+4 (stat7 = +0x74, stat8 = +0x78, stat9 = +0x7c).

Use unique `/private/tmp/cwg2-stage13-*` worktrees, with detached reviewer
worktrees at the reviewed commit. Each implementer/reviewer that runs code has
its OWN `engine/build` and OWN independently fetched libsmacker and Catch2
FetchContent dependencies. Never symlink, copy, clone, or point CMake at another
worktree's build or `build/_deps`. Fetch failures are an environment blocker to
resolve, never grounds to share a dependency cache. Immutable evidence logs may
be shared. Preserve all existing files/worktrees/evidence, including the user's
`engine/.cache/`; never use blanket clean/reset/remove operations.

Asset-only links are allowed. In each new worktree, first inspect `iso` and
`gamefiles`; create the following only when the destination is absent. Never
replace an existing path:

```sh
ln -s /Users/aaymeloglu/git/cwg2/iso iso
ln -s /Users/aaymeloglu/git/cwg2/gamefiles gamefiles
```

Use `/Users/aaymeloglu/git/cwg2/re/export/decomp` read-only for ignored shards.
`CWG2_DATA` points at the **iso directory**, not `iso/CWG2DATA`:
`engine/tests/corpus_util.h` adds the latter component where needed. Both asset
links matter because some original-executable tests also use `gamefiles`.
No asset skips qualify as successful local acceptance.

If an agent appears to idle waiting for a run, inspect that worktree's
`engine/build/Testing/Temporary/LastTest.log` and its process status, then nudge
it with the result. Await foreground completion. Trust compiler/ctest over
clangd. Capture exit status as well as output; do not let a logging pipeline
hide a failed command.

Do not launch live play until Andy says he is ready. Then the coordinator uses
`./build/cwg2 --data iso/CWG2DATA` from the root integration checkout. SDL events
use existing 640×480 logical coordinates directly: never divide by window scale
or use `SDL_GetMouseState`. Live clicks are `screenX = frame.x + lx*2`,
`screenY = frame.y + 31 + ly*2`. `screencapture` works; black may mean asleep.
Headless grind commands below are acceptance runs, not interactive play.

## Exact shared gates and artifacts

From each task/reviewer worktree, run sequentially in the foreground:

```sh
cmake -S engine -B engine/build
cmake --build engine/build -j8
CWG2_DATA=/Users/aaymeloglu/git/cwg2/iso ctest --test-dir engine/build --output-on-failure
python3 re/scripts/LintAnnotations.py re/annotations
python3 re/scripts/CheckCoverage.py re/functions.txt re/annotations --strict
python3 re/scripts/CheckCoverage.py re/functions-promoted.txt re/annotations --strict
python3 -m unittest discover -s re/scripts -p 'test_*.py'
git diff --check
```

Expected: warning-free build, test-discovery-count guard succeeds, full suite
passes with actual count recorded, no corpus skips, all four RE commands pass.
Notes-only T1 runs the four RE commands and whitespace check without building.
Each code-task implementer and independent spec reviewer runs the full code
gates in its own checkout; quality review checks those exact-commit artifacts
and independently inspects the diff/ledger. Any quality reviewer running tests
also builds/fetches independently. Final T8 both auditors run the full gates.

Keep untracked logs under each worker's own `engine/build/stage13-evidence/`,
using commit/scenario/unit/seed in filenames. Baseline notes-only coordination
can record paths before the build exists; never claim a run that has not ended.
Record stdout/stderr separately for these two headless cases:

```sh
./engine/build/cwg2 --data /Users/aaymeloglu/git/cwg2/iso/CWG2DATA --scenario HARDEE1 --grind-unit 2021 --grind-attacks 8 --grind-seed 1
./engine/build/cwg2 --data /Users/aaymeloglu/git/cwg2/iso/CWG2DATA --scenario BULL1 --grind-unit 1000 --grind-attacks 5 --grind-seed 1
```

Verify BULL1 unit 1000 is still Bonham's Bde from the corpus. The separate
HARDEE1 60-attack acceptance case remains in the full suite. Record command,
commit, exit code, warning/skip counts, and actual discovered/executed counts.
Use `diff -u` on baseline and checkpoint stdout/stderr. T2 and T3 require
byte-identical outputs and unchanged RNG consumption. T4 onward requires an
independently pinned explanation for each delta, not equality with old behavior.

New tests use Catch tags `[stage13][zoc]`, `[stage13][approach]`, and
`[stage13][charge-integration]`; original-data additions also use `[corpus]` and
`cwg2::test::corpusDataRoot()`. Register each new `.cpp` in the existing
`add_executable(cwg2_tests ...)` list; source additions go in the corresponding
existing library, retaining `catch_discover_tests` and its guard. Focused runs:

```sh
./engine/build/cwg2_tests '[stage13][zoc]'
./engine/build/cwg2_tests '[stage13][approach]'
./engine/build/cwg2_tests '[stage13][charge-integration]'
CWG2_DATA=/Users/aaymeloglu/git/cwg2/iso ./engine/build/cwg2_tests '[corpus]'
```

A tag command is required only after its tests exist; verify it finds cases.
Red tests must fail the intended assertion, not compilation, missing fixtures,
a bad filter, or unrelated eligibility gates. Preserve red/green/mutation logs.

## File responsibilities and current APIs

| File | Responsibility and task |
|---|---|
| `re/notes/orders.md` | T1 full chain/MP pin; T8 status and limitations |
| `re/notes/combat.md` | T1 only if attack move-up/exchange notes contradict evidence; T8 close-out |
| `re/annotations/functions.d/input.tsv`, `re/annotations/functions.d/combat.tsv` | T1 existing affected function rows only if disproved; inspect ownership before widening annotation scope |
| Approved spec and this plan | T1 reviewed executable amendment; T8 evidence/status |
| `engine/src/rules/movement.cpp` | T2 retain shared geometry/stack primitives; do not delete existing file |
| `engine/src/rules/movement_internal.h` | T2 internal shared hex-ID decoding for geometry and flow |
| `engine/src/rules/movement_cost.cpp` | T2 extract terrain/road/climb resolution, with no state-dependent gates |
| `engine/src/rules/movement_flow.cpp` | T2 extract flow/execution; T4 shared eligibility, flood/path/execution |
| `engine/src/rules/movement.h` | T4 declarations and corrected ZOC/current-origin/MP documentation |
| `engine/src/rules/attack_plan.h`, `engine/src/rules/attack_plan.cpp` | T5 one read-only ordinary attack/approach planner above movement |
| `engine/src/rules/combat.h`, `engine/src/rules/combat.cpp` | T5 minimal existing attack-cost preview/binding changes required by pin; T6/T7 touched guards only if needed |
| `engine/src/rules/orders.h`, `engine/src/rules/orders.cpp` | T5 existing formation preview contract only if necessary; T6 Charge preflight/terms and S11-3 fold when touched |
| `engine/src/shell/screens/battle_screen_input.cpp` | T3 selection/ordinary input remains; T6 highlighting uses shared planner |
| `engine/src/shell/screens/battle_screen_attack.cpp` | T3 attack extraction; T6 stack-choice/Charge/preflight/execution |
| `engine/src/shell/screens/battle_screen_input.h` | T6 plan storage and narrow orchestration declarations |
| `engine/tests/movement_zoc_test.cpp` | T4 new focused ZOC/step/range/execution cases |
| `engine/tests/attack_plan_test.cpp` | T5 new focused feasibility, budget, deterministic candidate cases |
| `engine/tests/charge_screen_test.cpp`, `engine/tests/battle_screen_test.cpp` | T6/T7 existing harnesses, confirmation/highlight/order/AI effects |
| `engine/tests/charge_test.cpp`, `engine/tests/combat_dispatch_test.cpp` | T6/T7 independently discriminating Charge and both HTHCF wrappers |
| `engine/tests/movement_test.cpp`, `engine/tests/ai_turn_test.cpp`, `engine/tests/ai_battle_e2e_test.cpp`, `engine/tests/corpus_battle_test.cpp`, `engine/tests/attack_grind_test.cpp` | T4–T7 only directly invalidated assertions or required integration coverage |
| `engine/CMakeLists.txt` | T2/T3 library source registration; T4/T5 focused test registration |
| `docs/superpowers/QUALITY-LEDGER.md` | T2/T3 fold dispositions; T8 exact commits and remaining watches |

Do not change unrelated AI strategy to force familiar grind outcomes.
`ai_planner.cpp`'s `bestAdjacentAttackHex` is a strategy chooser, whereas the
existing AI execution lane ultimately calls the shell attack order path. Audit
all callers before claiming human/AI parity. If a further execution caller
bypasses the shared planner, T1/T6 must explicitly amend its file scope and
ledger briefing; do not silently grow the AI strategy project.

Existing contracts to compose, not reimplement:

- `moveCost(unit, unitTypes, map, tileInfo, terrFx, transFx, fromHexId, toHexId)`
  returns terrain cost or `kBlockedMoveCost`.
- `legalMoves(state, unitIdx, unitTypes, map, tileInfo, terrFx, transFx)` returns
  `std::unordered_map<int, int>`; `computeMovePath` takes the same arguments
  then `toHexId`, returning a path excluding the origin.
- `executeMove(state, unitIdx, toHexId, unitTypes, map, tileInfo, terrFx,
  transFx, UndoStack*)` returns `OrderResult`.
- `attackEligibilityFrom(state, attackerIdx, fromHexId, mpRemainingAtFrom,
  targetHexId, unitTypes, weapons, map, tileInfo, terrFx, transFx)` is read-only.
- `computeAttackFormationPreview(hexId, formation, mp, unitTypeIdx, weaponIdx,
  unitTypes, weapons, map, tileInfo, terrFx, transFx)` returns
  `AttackFormationPreview{ok, needsReform, reason, cost, resultFormation}`.
- `computeAttackMpCostPreview(targetHexId, formation, mpRemaining, unitTypeIdx,
  unitTypes, map, tileInfo, terrFx, transFx, weaponRange)` currently returns
  `AttackMpPreview{ok, reason}`; do not pretend it already exposes a numeric cost.
- `planCharge` returns `ChargePlan{refusal, needsConfirm, rollsUsed, cost, pool}`;
  its `fromHexId` argument already supports hypothetical approach evaluation.
- `BattleScreenInput::PendingChargeAttack` currently stores unit/target/choice
  and `ChargePlan`; confirmation currently calls `issueAttackOrderExecute`
  with the cached roll count. The amendment must add sufficient accepted-plan
  state to reject changed path/terms, not a second approach selector.

## Task 1: Independently pin the live chain and amend executable prescriptions

**Files:** `re/notes/orders.md`, affected contradictory passages of
`re/notes/combat.md`, existing affected annotation rows listed above, this plan,
and the approved spec. No source changes, new notes hierarchy, build, or oracle.
**Ledger:** no implementation-file matches for notes/spec/plan alone.

- [ ] Enumerate whole shards and all callers for `0045d7c0`, `0045d860`,
  `004b79b0`, `00414e30`, `0045e520`, `00416c10`, `00415420`, `00491760`,
  `0044c130`, `0044bd20`, `0044d4e0`, `0045c1e0`, and `0048a330`. Start with:

```sh
rg -n '0045d7c0|0045d860|004b79b0|00414e30|0045e520|00416c10|00415420|00491760|0044c130|0044bd20|0044d4e0|0045c1e0|0048a330' /Users/aaymeloglu/git/cwg2/re/export/decomp
objdump -d --x86-asm-syntax=intel --start-address=0x414e30 --stop-address=0x415680 /Users/aaymeloglu/git/cwg2/gamefiles/WIN95/Cwg2.exe
objdump -d --x86-asm-syntax=intel --start-address=0x416c10 --stop-address=0x417000 /Users/aaymeloglu/git/cwg2/gamefiles/WIN95/Cwg2.exe
objdump -d --x86-asm-syntax=intel --start-address=0x44d4e0 --stop-address=0x44d780 /Users/aaymeloglu/git/cwg2/gamefiles/WIN95/Cwg2.exe
```

- [ ] Follow raw instruction ranges through complete function ends and callers
  where these starting windows are insufficient. Derive PE virtual-address to
  file-offset mapping from section headers for raw data. Record instruction
  addresses, push/register bindings, comparisons, and stores, rather than
  trusting decompiler parameter names or omitted arguments.
- [ ] Write one caller/operand matrix in `orders.md`: original address, caller,
  argument role, read state, branch order, side/occupant source, original-origin
  operand, full-MP source, movement/form/attack affordability components,
  actual MP writes, port counterpart, and visibility/path limitation.
  Independently settle first-occupant side/visibility versus any-occupant
  projector grouping, ZOC `+0x50`, Form Change `+0x4c`, and map-edge behavior.
- [ ] Trace hypothetical MP subtraction/restoration in flood, path construction,
  ordinary executor, attack approach and formation timing. Derive an explicit
  per-step sequence for the `MP == 1` write and distinguish affordability from
  actual debit. Trace attack command creation at `00416de4` through queue case
  M. Explicitly contrast retreat/displacement's `00498be0 → 0044d710 → 0045c1e0` nonzero
  suppression argument with ordinary `0044d4e0 → 0045c1e0` arguments. A
  suppression parameter alone is not proof of free approaches.
- [ ] Check actual UNITTYPE/TERRFX/WEAPON rows under
  `/Users/aaymeloglu/git/cwg2/iso/CWG2DATA` using their real parsers/header
  identities. Record filenames, row IDs, relevant columns, and observed ranges;
  do not confuse absolute roster offsets with the `unk_0x4` member-relative
  decompiler notation. Verify direct and approach Range 0/1/>1 cases.
- [ ] Replace contradicted STATIC PIN assertions in place and identify every
  stale implementation comment for T4/T5/T6 correction. Leave no simultaneous
  current claim that approach debit is both suppressed and ordinary.
- [ ] Amend this plan's T4–T7 with a self-contained **Verified prescriptions**
  section before requesting review. It must contain: exact predicate grouping
  and ordering; full-MP accessor and invalid-input behavior; ordinary/flee
  boundary; original-origin/hypothetical-MP state transition; numeric vectors
  including the one-MP edge; complete new header types/signatures; per-function
  code steps for movement preflight/execution and planner; cost/formation
  budget-versus-write bindings; accepted-plan equivalence/revalidation fields;
  named Catch cases with complete fixture construction and literal expectations;
  explicit exact-path execution API; mutations and their killing assertions.
  Bind every added field/function in all later tasks to those declarations.
  This is a required T1 deliverable, not work delegated to the behavior coder.
- [ ] If the pin preserves charged approaches, prescribe their verified debit
  and repair the old free-approach hypothesis. If a different bounded answer is
  proven, prescribe that answer with raw evidence. No default chooses either.
  Scope-neutral changes update spec and plan before coding. Full command-engine,
  alternate-path machinery, or another material expansion goes to Andy; stop
  the affected dependent task. An unresolved factual gap must name all attempted
  shards/bytes/corpus checks before suggesting a narrowly targeted oracle.
- [ ] Run RE/diff gates, commit exact changed paths, and obtain independent
  raw-evidence spec review followed by quality review, including the amended
  executable recipes and stale-claim audit. Fixes return through both as needed.

```sh
git add -- re/notes/orders.md docs/superpowers/plans/2026-09-29-stage13-zoc-approach-charge.md docs/superpowers/specs/2026-09-29-cwg2-stage13-zoc-approach-charge-design.md
git commit -m 'docs(re): pin Stage 13 ZOC and approach execution contract'
```

Explicitly add each additional changed notes/annotation path before committing;
never commit binary corpus, decompilation exports, or a glob of unrelated files.

## Task 2: Independent baseline and behavior-neutral movement split

**Files:** retain `engine/src/rules/movement.cpp`; create
`engine/src/rules/movement_cost.cpp`, `engine/src/rules/movement_flow.cpp`,
and `engine/src/rules/movement_internal.h`; modify `engine/CMakeLists.txt` and ledger. Existing header only if a declaration
is necessary for a moved primitive. **Ledger index:** S10-2, S10-3, plus any
matched row from final scope; quote both rows even if S10-2 remains unfired.

- [ ] Create a detached `/private/tmp/cwg2-stage13-baseline` worktree at
  `ae046b1` (use a fresh suffix if occupied). Build/fetch independently,
  supply assets, run full shared gates and both grinds, and record artifacts.
  The baseline worker may run concurrently with T1. Its compiler/ctest evidence
  must complete before the structural checkpoint comparison.
- [ ] After T1 reviews, create a fresh implementation worktree from the reviewed
  integration tip. Record symbol boundaries using:

```sh
rg -n '^(const MapHex\*|std::|int |bool |TerrainEffectSum |OrderResult |StepEval |FloodFillResult |enum class |struct )' engine/src/rules/movement.cpp
```

- [ ] Move whole definitions without arithmetic/branch/comment-contract changes.
  Keep `hexAt`, `hexNeighbors`, `directionToward`, `unitStackOf`,
  `stackPairAllowed` in `movement.cpp`.
  `movement_cost.cpp` owns `resolveUnitClass`, `terrainEffectSum`,
  `terrainAllRowsNonZero`, `roadCodeSideDigit`, `probeTerrFxId`, `moveCost`.
  `movement_flow.cpp` owns `isEnemyOccupied`, `StepAdmission`, `StepEval`,
  `evalStep`, `FloodFillResult`, `floodFillMoveRange`, `legalMoves`,
  `computeMovePath`, `UndoStack::undoLast`, `executeMove`.
  Retain anonymous linkage for other internal helpers. Move the existing
  shared geometry decode into `movement_internal.h` exactly as follows, include
  it from movement.cpp and movement_flow.cpp, and qualify their existing calls
  as `detail::hexColRow`:

```cpp
#pragma once
#include <utility>

namespace cwg2::detail {
inline std::pair<int, int> hexColRow(int hexId) {
    return {hexId / 100, hexId % 100};
}
}  // namespace cwg2::detail
```

  Remove only the old helper definition from movement.cpp. Do not introduce a
  second class-resolution home or include `combat.h` in either new file.
- [ ] Add `src/rules/movement_cost.cpp src/rules/movement_flow.cpp` beside
  `src/rules/movement.cpp` in `add_library(cwg2_rules ...)`. Resolve moved
  includes/linkage only. Do not fix ZOC, MP==1, or comments asserting unpinned
  behavior in this mechanical commit; those belong to the reviewed behavior task.
- [ ] Run full gates and both grinds. Require the same tests/results and
  byte-identical baseline output. Check the diff with moved-code detection:

```sh
git diff --color-moved=plain -- engine/src/rules/movement.cpp engine/src/rules/movement_cost.cpp engine/src/rules/movement_flow.cpp
```

- [ ] Record S10-3's payment with this task reference and then actual commit at
  close-out. No mirrored refactor tests are required; the existing suite,
  unchanged algorithm/RNG sites, and grind equality are the checkpoint.
  Commit explicit paths; spec review then quality review must approve.

```sh
git add -- engine/src/rules/movement.cpp engine/src/rules/movement_cost.cpp engine/src/rules/movement_flow.cpp engine/src/rules/movement_internal.h engine/CMakeLists.txt docs/superpowers/QUALITY-LEDGER.md
git commit -m 'refactor(rules): split movement cost and flow without behavior changes'
```

## Task 3: Behavior-neutral input/attack translation-unit split

**Files:** `engine/src/shell/screens/battle_screen_input.cpp`; create
`engine/src/shell/screens/battle_screen_attack.cpp`; `engine/CMakeLists.txt`;
ledger. **Ledger index:** S11-4 (input portion only).

- [ ] Read the reviewed T2 result. Keep selection, panel/voice, range overlay,
  ordinary movement/orders, and ordinary mouse/key handling in input.cpp.
  Move attack orchestration definitions together: `resolvePendingChargeAttack`,
  `finalizeAttack`, `selectApproachHex`, `attackWouldExecute`, stack-choice
  helpers/resolution, `issueAttackOrder`, `issueAttackOrderWithChoice`, and
  `issueAttackOrderExecute`. Keep `prepareManualRally` and `armCharge` with the
  panel/arming code unless a mechanical shared-helper dependency requires a
  documented adjustment. `handleMapLeftClick` remains the input dispatcher.
- [ ] Copy only required includes into attack.cpp; retain definitions and public
  contracts byte-for-byte. Register `src/shell/screens/battle_screen_attack.cpp`
  in `cwg2_shell`. Do not add a new input abstraction, new modal, new planner,
  or changed callback/RNG ordering in this task.
- [ ] Run shared gates and grinds; require byte-identical T2/baseline output.
  Independently review moved-code diff and source registration. Keep the old
  file, now smaller; never delete it. Record input split paid in S11-4 while
  preserving its other three file-size watches.
- [ ] Commit and pass spec then quality review before T4.

```sh
git add -- engine/src/shell/screens/battle_screen_input.cpp engine/src/shell/screens/battle_screen_attack.cpp engine/CMakeLists.txt docs/superpowers/QUALITY-LEDGER.md
git commit -m 'refactor(shell): split attack orchestration from battle input'
```

## Task 4: Implement the verified shared ZOC and movement-step contract

**Files:** `movement.h`, `movement_flow.cpp`, shared primitives in
`movement.cpp` only if required by T1; `movement_cost.cpp` only for the verified
cost/gate boundary; create `engine/tests/movement_zoc_test.cpp`; directly
invalidated cases in `movement_test.cpp`; `engine/CMakeLists.txt`;
`re/notes/orders.md`. **Ledger index:** S10-2; S10-3 is paid but verify the split
is preserved. **Dispatch gate:** T1's complete verified prescriptions and T3
structural approval must both be present.

- [ ] Add the exact new types/signatures and complete failing cases committed
  by T1. Keep adjacent source, destination, actual original origin, and
  hypothetical remaining MP separate named inputs. One rules-level ZOC
  predicate feeds one ordinary step eligibility operation; no live-state edits
  simulate path steps. No movement translation unit includes `combat.h`.
- [ ] Cover the predicate matrix independently: occupied queried hex versus
  neighbor; friendly/enemy; ZOC on/off; Form Change on/off; formation; mixed
  projector stack and first-occupant ownership; corner/edge hexes. The
  all-visible boundary omits persistent fog state, with an explicit citation
  to the original no-fog visibility result.
- [ ] Cover entering, leaving, traversing; full/spent MP; source/destination
  ZOC combinations; multi-edge paths; destination distance from original
  origin versus adjacent source; equality/boundary MP and the pinned one-MP
  sequence. Every accepted endpoint must have a legal path and executable
  result; blocked endpoints must reject without position/MP/VP/undo changes.
  Preserve ordinary stack cap/pair transit owner rulings, road/climb costs,
  routed refusal, and retreat/displacement exemptions.
- [ ] Use the existing helpers with explicit UNITTYPE projector columns in the
  new local fixture; do not widen global combat fixtures and accidentally
  give every existing enemy a new ZOC. A read-only harness pattern using
  current APIs is:

```cpp
const BattleState before = state;
const auto reachable = legalMoves(state, 0, types, map, tiles, terrain, trans);
for (const auto& [hex, cost] : reachable) {
    INFO("endpoint=" << hex << " flood cost=" << cost);
    if (hex == before.units[0].hexId) continue;
    const auto path = computeMovePath(state, 0, types, map, tiles, terrain, trans, hex);
    REQUIRE_FALSE(path.empty());
    CHECK(path.back() == hex);
    BattleState executed = before;
    UndoStack undo;
    REQUIRE(executeMove(executed, 0, hex, types, map, tiles, terrain, trans, &undo).ok);
    CHECK(executed.units[0].hexId == hex);
    REQUIRE(undo.undoLast(executed));
    CHECK(executed == before);
}
CHECK(state == before);
```

  T1 supplies full setup and **literal** cost/MP assertions around this pattern;
  agreement alone cannot prove two consumers did not share the same bug.
- [ ] Run `[stage13][zoc]` red; implement the pinned per-step transitions; rerun
  green and full gates. Mutate projector grouping, full-MP equality,
  original-origin distance, and one-MP sequencing one at a time. Each must
  fail its named discriminating assertion, with all other eligibility gates
  open. Restore the exact clean candidate after each mutation and rebuild.
- [ ] Correct the old movement header/flow comments about unmodeled ZOC and
  untraced attack-cost branches using T1 evidence. Record grind deltas. Commit
  exact changed paths, pass spec then quality review, and re-review fixes.

```sh
git add -- engine/src/rules/movement.h engine/src/rules/movement_flow.cpp engine/tests/movement_zoc_test.cpp engine/CMakeLists.txt re/notes/orders.md
git commit -m 'feat(rules): apply pinned ZOC eligibility to movement planning and execution'
```

Explicitly add any other permitted path actually changed; no blanket staging.

## Task 5: One read-only ordinary attack and approach planner

**Files:** create `engine/src/rules/attack_plan.h`, `attack_plan.cpp`, and
`engine/tests/attack_plan_test.cpp`; `engine/CMakeLists.txt`; minimal preview
changes in `combat.h/.cpp` or `orders.h/.cpp` only as bound by T1.
**Ledger index:** S10-2, S11-1, S8-7, S11-4 for combat touches; S11-2/S11-3 for
orders touches (S11-3 triggers only if `planCharge` itself is touched).

- [ ] Add T1's exact planner result/signature and complete red tests. The result
  must distinguish concrete ordinary rejection from a direct/approach plan,
  and expose selected path/from hex, movement/form/attack affordability, and
  verified actual execution costs/state. Do not label budget as debit.
  Keep its state parameter `const BattleState&`; do not accept an RNG.
- [ ] Compose `legalMoves`/`computeMovePath`, `attackEligibilityFrom`,
  `computeAttackFormationPreview`, and the existing attack-cost preview in
  verified order. Expose required numeric preview information from its single
  existing owner, not a copied terrain-cost formula. Avoid a third unit-class
  resolver: if the trigger fires, hoist one accessor to the cycle-free movement
  boundary and convert both existing homes.
- [ ] Preserve direct attack behavior and the Range>1 no-approach boundary.
  For Range<=1 approaches, filter candidates by **complete** ordinary attack
  feasibility before choosing lowest path cost then lowest hex ID. Retrieve
  and retain that candidate's exact path. Do not select from a cached shell
  overlay and do not optimize a new original penultimate-path search.
- [ ] Implement T1's fully constructed vectors for direct, one-step, multi-step;
  terrain/road/climb; formation cost/timing; exact/one-short MP; Range 0/1/>1;
  missing/dead/friendly target; unreachable path; fired/supply gates. Include a
  map with two possible approaches where the cheapest reachable endpoint
  cannot afford the complete attack but another can, and equal-cost feasible
  endpoints with deterministic hex-ID tie ordering. Hand-compute all results.
- [ ] Prove repeated planning leaves `BattleState` untouched with
  `BattleState::operator==`. Audit the complete planner/helper call chain for
  RNG access, in addition to its RNG-free API. Serializing an unrelated local
  `StdRng` is not evidence of purity. In T6 integration tests, serialize only
  the actual RNG used by the exercised caller. Compare chosen path and budget
  fields with literal T1 expectations. Do not merely compare two consumers.
- [ ] Run `[stage13][approach]` red/green and full gates. Kill mutations that
  choose before feasibility, omit formation or attack cost, confuse budget
  with execution debit, and reverse the hex-ID tie. Record deliberate bounded
  divergence from original penultimate-path selection. Commit and pass both
  reviews before any shell integration.

```sh
git add -- engine/src/rules/attack_plan.h engine/src/rules/attack_plan.cpp engine/tests/attack_plan_test.cpp engine/CMakeLists.txt
git commit -m 'feat(rules): plan feasible attack approaches without mutation'
```

Explicitly stage changed preview-owner paths if required by the reviewed pin.

## Task 6: Integrate highlighting, human/AI orders, and stale Charge rejection

**Files:** `battle_screen_input.cpp`, `battle_screen_attack.cpp`,
`battle_screen_input.h`, `charge_screen_test.cpp`, `battle_screen_test.cpp`;
T1-bound exact-path executor changes in movement flow/header; `orders.cpp`
if `planCharge` requires a change; focused existing AI tests as needed.
**Ledger index:** S11-4, S11-2/S11-3 for orders, S10-2 for shared accessor changes.
Header-owner and roster-join watches below apply if their sites become necessary.

- [ ] Add complete T1-refined red UI cases using the existing `Harness`,
  `makeChargeableAttackModel`, `enterAndDismissTurnModal`, `clickConfedPanel`,
  `leftClickHex`, and `UiEvent::key(UiKey::Escape)` patterns in
  `charge_screen_test.cpp`. Do not create `battle_screen_input_test.cpp` or
  duplicate the screen fixture. New cases carry `[stage13][charge-integration]`.
- [ ] Route `recomputeMoveRange` attack shading, human attack orders, and
  existing AI attack execution through T5's planner. Remove the duplicated
  approach selection function and candidate loop. Shading means ordinary
  attack feasibility, not affordability or consent for an armed Charge.
- [ ] Evaluate `planCharge` at the selected approach before movement. Retain
  stack-choice-before-Charge order, supply rules, unit-zero pricing/history,
  AI `aiShouldCharge` and auto-answer policy, and transient arm clearing.
  If `planCharge` is touched, hoist its sibling `opponentIdx` declaration once
  (S11-3), and check S11-2 before introducing any new roll loop.
- [ ] Store the accepted ordinary plan and Charge terms in the pending request
  using T1's declared fields. On Yes, recompute ordinary feasibility and Charge
  terms from current state, compare the accepted path/from hex/price/roll and
  relevant state terms, and reject stale consent. Do not silently accept a new
  route or new price even when affordable. An unchanged valid request executes
  the selected exact path through T1's preflight/execution API; do not call a
  fresh candidate selector after consent.
- [ ] Validate the entire move/formation/attack before the first gameplay
  mutation or observable move/log/animation artifact. Remove the current
  move-then-undo compensation as the normal rejection strategy. Keep existing
  `finalizeAttack` combat exchange order and successful attack bookkeeping.
  No generic transaction engine, save field, or new modal is planned.
- [ ] Test direct and approach free/paid Charge, human Yes/No, supply/refusal,
  existing AI Yes/No/fallback behavior, changed MP/formation/target/path,
  changed morale price/pool, and unit-zero pricing/history changes while the
  modal is open. Snapshot immediately before the response after any intentional
  external state change. A stale reply may clear pending UI state, but must not
  change gameplay or RNG beyond that externally prepared snapshot.
- [ ] Assert complete `BattleState` equality plus explicit stack membership,
  position, MP, formation, dug-in, supply, morale pools, history, VP, and undo
  behavior on rejection/decline. Assert no committed MOVE/CHARGE/ATTACK log
  lines or movement animation. On success assert chosen path, pinned costs,
  correct VP captures, stack membership, dug-in clearing, undo clearing and
  expected animation/log behavior. Use current input/screen seams first; if a
  header test seam is genuinely necessary, pay its actual ledger triggers.
- [ ] Run tag red/green, full gates and grinds; kill stale-path, stale-price,
  missing preflight, and wrong debit mutations. Commit explicit paths and pass
  spec then quality review. The reviewer traces existing AI call sites to the
  same planner rather than accepting a human-only test as AI coverage.

```sh
git add -- engine/src/shell/screens/battle_screen_input.cpp engine/src/shell/screens/battle_screen_attack.cpp engine/src/shell/screens/battle_screen_input.h engine/tests/charge_screen_test.cpp engine/tests/battle_screen_test.cpp
git commit -m 'fix(shell): execute validated approaches and revalidate Charge consent'
```

## Task 7: Discriminating integration, corpus, and mutation acceptance

**Files:** focused Stage 13 tests; directly affected existing `movement_test.cpp`,
`charge_test.cpp`, `charge_screen_test.cpp`, `combat_dispatch_test.cpp`,
`battle_screen_test.cpp`, AI/corpus/grind test files in the map. Production fixes
only when a failing named assertion demonstrates a defect; brief their rows
before edits. **Ledger index:** all matches for actual touched files; S8-1 is
already paid, not a new fold. Do not reopen paid S8-6/S8-13 without a new issue.

- [ ] Audit old cases whose title names a ZOC/budget/Charge/HTHCF gate. For each
  such case, make other escape/rejection paths permissive and demonstrate that
  removing the named guard changes the asserted observable. Repair masked
  fixtures rather than weakening assertions or changing names to hide lost
  coverage. Apply this to new cases as well.
- [ ] Preserve both wrapper conjuncts independently: normal `0048aba0` and rear
  `0048c510`, using `orders.md` section "1b. Charge", T4 correction. Construct
  fixtures where each guard matters and other morale/retreat paths do not mask
  it. Keep original exchange reconstruction and `00464330` pre-fire policy
  outside this stage; Stage 12's #22 closure covers existing port callers only.
- [ ] Execute and record the named mutation matrix: ZOC projector boolean;
  full-MP comparison; actual-original-origin distance; one-MP transition;
  movement budget; movement debit; formation/attack budget; candidate feasible
  filter; tie order; stale path; stale Charge price/roll; normal HTHCF; rear
  HTHCF. Each mutation records file/site, one-line semantic change, exact test
  filter, failed named assertion, and restored green result. Rebuild after each
  mutation. A failure at an unrelated gate is not a killed named-gate mutant.
- [ ] Add corpus-backed assertions for T1's data columns and a bounded real
  approach/ZOC scenario using existing corpus loaders. Synthetic tests must
  continue to carry hand-derived expectations; a recorded grind output is not
  an oracle. Exercise terrain/road/climb and stacked-projector cases without
  changing unrelated shared fixture defaults.
- [ ] Run full gates. Repeat Stage 13 seeded tests and corpus tests three times
  in the foreground; record actual cases/assertions/skips and compare stable
  summaries. Repeat both seeded grinds three times, separately capturing
  stdout/stderr and comparing each repeat byte-for-byte. Compare final outputs
  to baseline and explain every behavior delta by T1's pin.

```sh
./engine/build/cwg2_tests '[stage13]' --rng-seed 1
./engine/build/cwg2_tests '[stage13]' --rng-seed 1
./engine/build/cwg2_tests '[stage13]' --rng-seed 1
CWG2_DATA=/Users/aaymeloglu/git/cwg2/iso ./engine/build/cwg2_tests '[corpus]' --rng-seed 1
CWG2_DATA=/Users/aaymeloglu/git/cwg2/iso ./engine/build/cwg2_tests '[corpus]' --rng-seed 1
CWG2_DATA=/Users/aaymeloglu/git/cwg2/iso ./engine/build/cwg2_tests '[corpus]' --rng-seed 1
```

- [ ] Commit the explicit changed test/source paths with message
  `test: prove Stage 13 ZOC approach and Charge integration gates`; pass
  spec-compliance review then quality review on the restored clean commit.
  Any production fix returns to its relevant behavioral tests and both reviews.

## Task 8: Close-out evidence, full audits, and PR

**Files:** affected `re/notes/orders.md`, `re/notes/combat.md`, this plan,
approved spec, and `docs/superpowers/QUALITY-LEDGER.md`; directly stale comments
in previously touched files only, with ledger rows briefed first.

- [ ] Record independently confirmed pin results and actual cost behavior;
  distinguish budgeting, approach movement, attack move-up, and displacement.
  State the all-visible boundary and deterministic feasible-candidate divergence
  from full original path search. Correct affected comments; do not leave
  historical STATIC PIN speculation labeled current implementation behavior.
- [ ] Record all task/review/integration commits, baseline/final actual counts,
  warnings/skips, RE results, mutation assertions, repeat/grind artifact paths,
  and explained output deltas. Do not predict a final test count.
- [ ] Pay S10-3 and the input/attack portion of S11-4 with actual commits.
  Re-measure `battle_screen.cpp`, `battle_hud.cpp`, `combat.cpp`, and both new
  split boundaries; retain the remaining S11-4 watches and record the finding.
  S11-3 is paid only if its code was touched and folded. Record unfired
  conditional watches accurately rather than declaring all listed debt paid.

```sh
wc -l engine/src/rules/movement.cpp engine/src/rules/movement_cost.cpp engine/src/rules/movement_flow.cpp engine/src/rules/combat.cpp engine/src/shell/screens/battle_screen.cpp engine/src/shell/screens/battle_screen_input.cpp engine/src/shell/screens/battle_screen_attack.cpp engine/src/shell/screens/battle_hud.cpp
rg -n 'selectApproachHex|attackEligibilityFrom|planCharge|issueAttackOrderExecute' engine/src
rg -n 'ZOC.*NOT modeled|approach.*free|free.*approach|debit.suppression' engine/src/rules engine/src/shell/screens re/notes/orders.md re/notes/combat.md
```

  Inspect matches in context; historical quoted hypotheses may remain only if
  clearly superseded. Ensure no second approach selector survives.
- [ ] Audit every final touched site against the current ledger. If any S7-6
  roster-join site was touched, use one bounds-checked
  `resolveUnitRecord(const BattleUnit&, const Roster&) -> const UnitRecord*`
  or equivalent and convert **all** listed sites, including unchecked renderer,
  battle restore, and grind joins. Avoiding those sites does not pay the row.
  If `battle_screen.h` changed, apply S7-2/S7-9 and S9-5: pure presentation
  mapping placement, test-seam consolidation, SaveGame/restore cross-reference,
  and corpus continuation `hexOrders` fixture correction. Do not evade needed
  work by hiding state or test access in an unrelated file. A new modal would
  require `ModalKind` ownership and a pixel render test. No save-format field is
  expected; if one is necessary, S9-2's six touch points become mandatory.
- [ ] Commit close-out docs with explicit paths. A fresh full-spec auditor then
  reviews the entire stage diff against the spec and T1 bytes/corpus pin,
  independently builds/fetches and runs full shared/final gates. After its
  approval, a separate fresh full-quality auditor reviews the whole stage,
  independently builds/fetches and runs full gates, and verifies ledger folds,
  layering, mutation validity, warnings, skips and preserved files. Fixes are
  authored by fresh scoped implementers and re-reviewed before approval.
- [ ] Delegate rebuilding the root integration checkout's play binary at the
  exact reviewed integration head, without launching it. Its root `build`
  remains its own build with independently fetched dependencies; never copy a
  worker binary or dependency tree into it. Verify the checkout commit and run
  `cmake --build build -j8` in the foreground, recording warning status and
  completion. If configuration is needed, use `cmake -S engine -B build` first.
- [ ] Push the reviewed integration branch and create the PR using repository
  conventions. Include concrete before/after behavior, actual test/mutation
  evidence, baseline/final grind deltas, accepted visibility/path limitations,
  and ledger dispositions. For `gh`, write multiline prose to a task-owned
  temporary file and use `--body-file`. Verify the published PR head equals
  the reviewed commit; await and report **both actual CI checks** on that final
  head (for example `gh pr checks --watch --interval 10` in the foreground).
  Fix failures through scoped implementation and spec/quality re-review, push,
  and await both checks again on the new final head. Andy squash-merges; do not
  merge it or launch live play on his behalf.

## Self-review and scope boundary

Spec coverage: independent pin → T1; structural splits/baseline → T2/T3;
shared ZOC → T4; complete feasibility/read-only planner → T5; human/AI/Charge,
confirmation and atomic rejection → T6; all validation and named-gate mutations
→ T4–T7; notes, ledger, final separate audits and PR → T8. Every task inherits
foreground execution, isolated builds/dependencies, preservation and brief rules.

API consistency checked against current headers: `AttackMpPreview` has no cost
member; `AttackFormationPreview` does; paths exclude origin; `ChargePlan` has
five listed fields; `BattleState` supports equality and `StdRng` serialization is
available. New pin-sensitive APIs are deliberately a reviewed T1 deliverable,
not fictitious existing declarations. T4–T7 cannot dispatch before their complete
executable amendment passes both reviews. No constants or free-approach debit
have been inferred from decompiler uncertainty.

Excluded: original-save import #28, elevation/LOS #17, replacement-leader
stat sourcing #27, blind fire/scatter #10, counter-battery #11, #15/#18 RE
threads, full fog of war, full path-search/command-engine reproduction, unrelated
AI depth and naval/coast completion. Original melee/rear exchange ordering and
`00464330` pre-fire policy remain future fidelity work. Mandatory triggered
ledger folds still apply; no unrelated implementation expansion is authorized.
