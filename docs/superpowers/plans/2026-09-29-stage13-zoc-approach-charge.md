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
The independent baseline worker completed ae046b1 with its own fetched
dependencies: zero compiler warnings, 1264/1264 tests, zero skips; RE coverage
2403/2403 and promoted33/33, lint clean, 36 Python tests. HARDEE1/unit2021/seed1
stopped3/8 on defender retreat; BULL1/unit1000/seed1 completed5/5; both exit0
and empty stderr. Bonham corpus identity verified. Immutable evidence index:
`/private/tmp/cwg2-stage13-baseline/engine/build/stage13-evidence/INDEX.md`.
Those runs belong to the independent baseline worker, not notes-only T1.
The close-out below records completed implementation and the remaining final gates.

T1 author validation: annotation lint passed; strict coverage2403/2403 and
promoted33/33; Python unittest36/36; git diff --check clean. Own artifacts:
`/private/tmp/cwg2-stage13-t1-evidence/gates.json`, `corpus-check.log`,
`fixture-arithmetic.txt`. No C++ build/test run belongs to notes-only T1.
This was the notes-only T1 author checkpoint; final `26c5409` subsequently
received both reviews and integrated at `9521806` (full mapping below).

**T1 is both a notes-only evidence task and a mandatory plan-refinement gate.**
The raw argument bindings, full-MP source, one-MP interaction, formation timing,
and actual approach debit are independently pinned in T1’s amendment below. T1 must commit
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
| `re/annotations/functions.d/state.tsv`, `re/annotations/functions.d/sweep.tsv` | T1 authorized existing 00414e30/0045d7c0/0045d950/0045e900 corrections; accurate av.tsv handler rows unchanged |
| Approved spec and this plan | T1 reviewed executable amendment; T8 evidence/status |
| `engine/src/rules/movement.cpp` | T2 retain shared geometry/stack primitives; do not delete existing file |
| `engine/src/rules/movement_internal.h` | T2 internal shared hex-ID decoding for geometry and flow |
| `engine/src/rules/movement_cost.cpp` | T2 extract terrain/road/climb resolution, with no state-dependent gates |
| `engine/src/rules/movement_flow.cpp` | T2 extract flow/execution; T4 shared eligibility, flood/path/execution |
| `engine/src/rules/movement.h` | T4 declarations and corrected ZOC/current-origin/MP documentation |
| `engine/src/rules/attack_plan.h`, `engine/src/rules/attack_plan.cpp` | T5 one read-only ordinary attack/approach planner above movement |
| `engine/src/rules/combat.h`, `engine/src/rules/combat.cpp` | T4 unchanged hexDistance hoist; T5 minimal existing attack-cost preview/binding changes required by pin; T6/T7 touched guards only if needed |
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

- [x] Enumerate whole shards and all callers for `0045d7c0`, `0045d860`,
  `004b79b0`, `00414e30`, `0045e520`, `00416c10`, `00415420`, `00491760`,
  `0044c130`, `0044bd20`, `0044d4e0`, `0045c1e0`, and `0048a330`. Start with:

```sh
rg -n '0045d7c0|0045d860|004b79b0|00414e30|0045e520|00416c10|00415420|00491760|0044c130|0044bd20|0044d4e0|0045c1e0|0048a330' /Users/aaymeloglu/git/cwg2/re/export/decomp
objdump -d --x86-asm-syntax=intel --start-address=0x414e30 --stop-address=0x415680 /Users/aaymeloglu/git/cwg2/gamefiles/WIN95/Cwg2.exe
objdump -d --x86-asm-syntax=intel --start-address=0x416c10 --stop-address=0x417000 /Users/aaymeloglu/git/cwg2/gamefiles/WIN95/Cwg2.exe
objdump -d --x86-asm-syntax=intel --start-address=0x44d4e0 --stop-address=0x44d780 /Users/aaymeloglu/git/cwg2/gamefiles/WIN95/Cwg2.exe
```

- [x] Follow raw instruction ranges through complete function ends and callers
  where these starting windows are insufficient. Derive PE virtual-address to
  file-offset mapping from section headers for raw data. Record instruction
  addresses, push/register bindings, comparisons, and stores, rather than
  trusting decompiler parameter names or omitted arguments.
- [x] Write one caller/operand matrix in `orders.md`: original address, caller,
  argument role, read state, branch order, side/occupant source, original-origin
  operand, full-MP source, movement/form/attack affordability components,
  actual MP writes, port counterpart, and visibility/path limitation.
  Independently settle first-occupant side/visibility versus any-occupant
  projector grouping, ZOC `+0x50`, Form Change `+0x4c`, and map-edge behavior.
- [x] Trace hypothetical MP subtraction/restoration in flood, path construction,
  ordinary executor, attack approach and formation timing. Derive an explicit
  per-step sequence for the `MP == 1` write and distinguish affordability from
  actual debit. Trace attack command creation at `00416de4` through queue case
  M. Explicitly contrast retreat/displacement's `00498be0 → 0044d710 → 0045c1e0` nonzero
  suppression argument with ordinary `0044d4e0 → 0045c1e0` arguments. A
  suppression parameter alone is not proof of free approaches.
- [x] Check actual UNITTYPE/TERRFX/WEAPON rows under
  `/Users/aaymeloglu/git/cwg2/iso/CWG2DATA` using their real parsers/header
  identities. Record filenames, row IDs, relevant columns, and observed ranges;
  do not confuse absolute roster offsets with the `unk_0x4` member-relative
  decompiler notation. Verify direct and approach Range 0/1/>1 cases.
- [x] Replace contradicted STATIC PIN assertions in place and identify every
  stale implementation comment for T4/T5/T6 correction. Leave no simultaneous
  current claim that approach debit is both suppressed and ordinary.
- [x] Amend this plan's T4–T7 with a self-contained **Verified prescriptions**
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
- [x] If the pin preserves charged approaches, prescribe their verified debit
  and repair the old free-approach hypothesis. If a different bounded answer is
  proven, prescribe that answer with raw evidence. No default chooses either.
  Scope-neutral changes update spec and plan before coding. Full command-engine,
  alternate-path machinery, or another material expansion goes to Andy; stop
  the affected dependent task. An unresolved factual gap must name all attempted
  shards/bytes/corpus checks before suggesting a narrowly targeted oracle.
- [x] Run RE/diff gates, commit exact changed paths, and obtain independent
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

- [x] Create a detached `/private/tmp/cwg2-stage13-baseline` worktree at
  `ae046b1` (use a fresh suffix if occupied). Build/fetch independently,
  supply assets, run full shared gates and both grinds, and record artifacts.
  The baseline worker may run concurrently with T1. Its compiler/ctest evidence
  must complete before the structural checkpoint comparison.
- [x] After T1 reviews, create a fresh implementation worktree from the reviewed
  integration tip. Record symbol boundaries using:

```sh
rg -n '^(const MapHex\*|std::|int |bool |TerrainEffectSum |OrderResult |StepEval |FloodFillResult |enum class |struct )' engine/src/rules/movement.cpp
```

- [x] Move whole definitions without arithmetic/branch/comment-contract changes.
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
- [x] Add `src/rules/movement_cost.cpp src/rules/movement_flow.cpp` beside
  `src/rules/movement.cpp` in `add_library(cwg2_rules ...)`. Resolve moved
  includes/linkage only. Do not fix ZOC, MP==1, or comments asserting unpinned
  behavior in this mechanical commit; those belong to the reviewed behavior task.
- [x] Run full gates and both grinds. Require the same tests/results and
  byte-identical baseline output. Check the diff with moved-code detection:

```sh
git diff --color-moved=plain -- engine/src/rules/movement.cpp engine/src/rules/movement_cost.cpp engine/src/rules/movement_flow.cpp
```

- [x] Record S10-3's payment with this task reference and then actual commit at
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

- [x] Read the reviewed T2 result. Keep selection, panel/voice, range overlay,
  ordinary movement/orders, and ordinary mouse/key handling in input.cpp.
  Move attack orchestration definitions together: `resolvePendingChargeAttack`,
  `finalizeAttack`, `selectApproachHex`, `attackWouldExecute`, stack-choice
  helpers/resolution, `issueAttackOrder`, `issueAttackOrderWithChoice`, and
  `issueAttackOrderExecute`. Keep `prepareManualRally` and `armCharge` with the
  panel/arming code unless a mechanical shared-helper dependency requires a
  documented adjustment. `handleMapLeftClick` remains the input dispatcher.
- [x] Copy only required includes into attack.cpp; retain definitions and public
  contracts byte-for-byte. Register `src/shell/screens/battle_screen_attack.cpp`
  in `cwg2_shell`. Do not add a new input abstraction, new modal, new planner,
  or changed callback/RNG ordering in this task.
- [x] Run shared gates and grinds; require byte-identical T2/baseline output.
  Independently review moved-code diff and source registration. Keep the old
  file, now smaller; never delete it. Record input split paid in S11-4 while
  preserving its other three file-size watches.
- [x] Commit and pass spec then quality review before T4.

```sh
git add -- engine/src/shell/screens/battle_screen_input.cpp engine/src/shell/screens/battle_screen_attack.cpp engine/CMakeLists.txt docs/superpowers/QUALITY-LEDGER.md
git commit -m 'refactor(shell): split attack orchestration from battle input'
```

## Verified prescriptions — T1 binding amendment for T4–T7

Evidence: `re/notes/orders.md`, “Stage 13 T1 verified ZOC / approach execution
pin.” These prescriptions supersede the earlier pin-pending language. They
are implementation requirements, not a claim of implemented or tested code.
T4–T7 stay locked until this amendment passes independent spec then quality
review. The shared gates above remain mandatory.

### T4: declarations, state transitions, and exact-path execution

Add these public declarations in `movement.h` (normal project namespace and
existing includes; add `<span>`). None accepts combat types or RNG:

```cpp
std::optional<int> configuredUnitFullMp(const BattleUnit&, const SpreadTable&);
bool isZocHex(const BattleState&, int side, int hexId,
              const SpreadTable&, const ScenarioMap&);
int mpAfterDebit(int mp, int cost); // precondition 0 <= cost <= mp; 1 -> 0
// Move hexDistance from combat.h/.cpp to movement.h/.cpp with unchanged
// arithmetic; replace private colOf/rowOf with existing hexColRow decode.
// Combat clients see the declaration through movement.h.
int hexDistance(int fromHexId, int toHexId);
enum class MoveAdmission { blocked, transitOnly, open };
struct MoveStepContext {
    int fromHexId = -1;
    int toHexId = -1;
    int originalOriginHexId = -1;
    int remainingMp = 0;
};
struct MoveStepPreview {
    MoveAdmission admission = MoveAdmission::blocked;
    int terrainCost = kBlockedMoveCost;
    int resultMp = 0;
};
MoveStepPreview evaluateMoveStep(const BattleState&, int unitIdx,
    const SpreadTable&, const ScenarioMap&, const TileInfoTable&,
    const TerrFxTable&, const TransFxTable&, const MoveStepContext&);
struct MovePathPreview {
    OrderResult result;
    int originHexId = -1;
    int destinationHexId = -1;
    std::vector<int> path; // excludes origin; exact supplied order
    int terrainCost = 0; // sum of raw Move costs; ranking/budget component
    int executionDebit = 0; // initial MP - final MP, includes one-MP loss
    int resultMp = 0;
};
MovePathPreview previewMovePath(const BattleState&, int unitIdx,
    std::span<const int> path, const SpreadTable&, const ScenarioMap&,
    const TileInfoTable&, const TerrFxTable&, const TransFxTable&);
OrderResult executeMovePath(BattleState&, int unitIdx, std::span<const int> path,
    const SpreadTable&, const ScenarioMap&, const TileInfoTable&,
    const TerrFxTable&, const TransFxTable&, UndoStack*);
```

`configuredUnitFullMp` reads named UNITTYPE `MP`, indexed by `unitTypeIdx`, never live
MP and never a hardcoded class allotment. Missing column, invalid row/index,
noninteger or nonpositive allotment returns nullopt. This is a distinct new
strict movement accessor: retain the existing `int unitFullMp(const BattleUnit&,
const SpreadTable&)` in battle_state.h/.cpp, including its current-MP fallback,
unchanged. Do not migrate its existing callers. Shared step evaluation and the
missing/invalid-MP fixture below use configuredUnitFullMp.
`isZocHex` returns false
for invalid query/side; skip invalid map neighbors. Invalid first occupant index makes that stack
non-projecting; skip invalid later occupant indices without changing the
first-occupant ownership rule. For an occupied queried hex, first occupant enemy means true (no
projector/type/formation requirement). For each valid neighbor: reject empty;
reject if first occupant friendly; visibility is true under approved all-visible
model; scan occupants in stored order for `ZOC!=0 && (formation==1 ||
FormChange==0)`. Missing projector ZOC column/row does not project; if ZOC is
nonzero but Form Change is missing, formation1 still projects, otherwise do
not invent FormChange==0. No second occupant side or visibility filtering.

`evaluateMoveStep` steps, in order:

1. Validate unit index/alive on-board origin and both map endpoints, original
   origin, nonnegative remaining MP and actual adjacency. Refuse routed ordinary
   movers; this API is **ordinary movement only**, with no public bypass flag.
2. Existing admission: enemy destination and cap-two block; one friendly
   incompatible Stack is transitOnly. Ignore the mover itself when examining
   its occupied command-origin, which remains in the immutable state index.
3. Resolve pure terrain/road/climb `moveCost` with an unchanged formation copy.
   Block unresolved/blocked costs. Keeping climb inside this pure function is
   equivalent: the subsequent ZOC refusal discards the whole positive result;
   no climb can revive a blocked step.
4. If source and destination are ZOC, resolve configuredUnitFullMp and require
   a resolved fullMP and
   `remainingMp >= fullMP && hexDistance(to, originalOrigin) <= 1`.
   Unknown fullMP fails this gate only when both hexes are ZOC. Never turn
   absent `MP` columns into an unlimited permit in a both-ZOC case.
5. Require `terrainCost <= remainingMp`. Compute resultMp with mpAfterDebit;
   return admission, raw terrainCost, actual resultMp. No live state writes.

`mpAfterDebit` is `r=mp-cost; return r==1 ? 0 : r`, without unrelated clamps.
It is used only after affordability was proven; it does not make cost1
payable from MP0. Its declaration describes the validated-input precondition.

`floodFillMoveRange`: validate index before dereference; keep origin fixed,
raw `reached` costs and priority `(rawCost,hexId)`. Carry the actual remaining
MP with each accepted label (or derive it from startMP−rawCost and normalize
1 to0, because zero cannot expand). Pass source/current label, fixed origin,
actual MP to evaluateMoveStep. Do not expand a zero-MP label. Preserve origin
cost0, transit-only endpoint filtering and existing strictly-cheaper relaxation.
Do not add one-MP loss to returned raw path costs. `computeMovePath` uses the
same predecessors and continues excluding origin. A longer route cannot gain
MP over a cheaper one; no new alternate-path search state is required here.

`previewMovePath`: validate index, routed state, map origin, nonempty path,
no repeated hex or origin revisit; loop exact supplied adjacent edges through
shared evaluator with fixed command origin and evolving MP. TransitOnly is
legal in an interior step, never at final endpoint. Return rejection without
mutating anything on any failure. Success contains exact path, raw sum, actual
remainder and actual debit. Empty path is rejected here; the attack planner's
direct case constructs its no-movement result explicitly.

`executeMovePath`: run preview **before** creating any observable artifact or
mutating state/VP/undo. On success use that exact path and result MP; retain
executeMove's existing per-entered-hex VP owner/points bookkeeping, final stack
relocation, movedThisHalf/dugIn updates and single UndoEntry. No pathfinding
inside this function. `executeMove` computes one path then delegates. No
ordinary eligibility calls are inserted into findRetreatHex or
resolveRetreatOrDestroy: those keep their existing displacement rules and
pure terrain reader. No Flee column or generic transaction is added.

Original flood sums raw costs and can overpromise across remainder1; executor
collapses1 after every debit. Port deliberately makes range/path/preflight
execution-consistent while retaining raw-cost values. Fixed command-origin
also prevents original executor relocation from loosening a later ZOC gate
in above-full-MP synthetic states. These are explicit bounded differences.
T4 additionally permits moving hexDistance from `combat.h/.cpp` with unchanged
axial arithmetic and movement_internal.h’s existing hexColRow decode;
brief its matching ledger rows before that edit. There is one definition.

### T5: complete planner API and preview ownership

In `attack_plan.h`, include movement/combat/orders headers above movement's
boundary; implement in `attack_plan.cpp` in cwg2_rules:

```cpp
struct AttackPlan {
    int attackerIdx = -1;
    int targetHexId = -1;
    int fromHexId = -1;
    MovePathPreview movement;
    bool needsReform = false;
    int formationCost = 0;
    int resultFormation = 0;
    int mpAfterFormation = 0;
    bool attackCostResolved = false;
    int attackCost = 0; // raw affordability; NOT port final MP debit
    int mpAfterAttackBudget = 0;
    int finalAttackMp = 0; // existing successful attack policy, always zero
};
struct AttackPlanResult {
    OrderResult result;
    std::optional<AttackPlan> plan; // iff result.ok
};
AttackPlanResult planAttack(const BattleState&, int attackerIdx, int targetHexId,
    const SpreadTable& unitTypes, const SpreadTable& weapons, const ScenarioMap&,
    const TileInfoTable&, const TerrFxTable&, const TransFxTable&);
bool equivalentAttackPlan(const AttackPlan&, const AttackPlan&);
```

Extend existing `AttackFormationPreview` with `int resultMp=0`; initialize it
from supplied mp before exemptions, set it with mpAfterDebit when required
reform is affordable. Keep its signature/other fields. Add the identical
collapse immediately after applyFormationToggle's subtraction, before fatigue.
This **also corrects manual formation changes**, since manual and attack
reform share that owner; test both. Preserve successful fatigue once, current
flip order and RNG call order. T5 permits `orders.cpp/.h` for this exact change.

Extend existing `AttackMpPreview` with `bool resolved=false; int cost=0`;
keep its signature and existing unresolved-terrain allow behavior. Fill both
from its existing terrainEffectSum owner; no copied Attack formula. A missing
row records unresolved/0, never a guessed numeric terrain cost. Existing
resolved negative/zero Attack semantics are retained; planner's
mpAfterAttackBudget is `mpAfterFormation - attackCost`, no one-MP collapse
in this **budget** field. Do not implement 415420's terminal battle relocation
or alter successful combat's final MP0/exchange order in this stage.

`attackEligibilityFrom` must feed formPreview.resultMp into Attack preview,
not subtract raw Form independently. In `resolveAttack`, after the existing
ordinary/Charge supply gates and **before prepareAttackFormation**, call the
same complete attackEligibilityFrom at the current hex/MP and return its
rejection. Existing post-formation check becomes an invariant check or is
removed in favor of the validated preview; never leave a normal rejection
after consuming formation fatigue/RNG. Successful prepareAttackFormation
still executes once through the existing owner, then existing exchange code.
This fixes direct as well as approach rejection without a rollback framework.

`planAttack` per-function steps:

1. Validate unit and target map addresses before indexing. Preserve complete
   attackEligibilityFrom whole-set gate behavior (side, fired, supply, enemy
   target, ranged deployment). Dead targets are absent from unitsAt. Use
   weaponIntCol for Range; no third class resolver.
2. If current hex is within reach, test that direct candidate only (preserves
   direct behavior, no moving away to rescue an unaffordable direct attack).
   Direct movement has ok=true, path empty, origin=destination=current hex,
   raw cost/debit0, resultMp=attacker.mp. Range>1 has no approach fallback.
3. For out-of-reach Range<=1 enumerate legalMoves, excluding origin and
   nonadjacent-to-target endpoints. For EACH endpoint get computeMovePath,
   preview that exact path, then attackEligibilityFrom with actual resultMp.
   Discard any failure before ranking. Resolve numeric Form and Attack using
   the same preview owners and post-form MP. Select minimum
   `(movement.terrainCost, fromHexId)` over **fully feasible** candidates.
4. Store exact path, every cost/state field above. Repeated calls consume no
   RNG and do not mutate state. Audit complete chain: movement terrain/geometry/
   flood/preflight, attack gates, formation preview and terrainEffectSum; none
   calls RNG or successful mutators. Do not snapshot an unrelated RNG as proof.
5. `equivalentAttackPlan` compares attacker/target/from, movement origin/dest/
   ordered path/rawCost/executionDebit/resultMp, needsReform/Form cost/result
   formation/post-form MP, attack resolved/cost/budget remainder/final MP.
   Only successful plans are compared; presentation reason text is irrelevant.

Range0 original composite budget and Range1 original target-only budget are
recorded distinctly in orders.md. Complete Range1 feasibility is intentional
and already approved. Cheapest feasible endpoint/hex-ID ordering is the port's
bounded alternative to original path-to-enemy/penultimate and fallback search.

### T4/T5: fully constructed Catch fixtures and literal vectors

New tests remain local to movement_zoc_test.cpp / attack_plan_test.cpp; do not
change shared fixture defaults. Reuse rules_test::makeUniformMap for a 5×6
map (column-major `c*6+r`). Build SpreadTable directly with header
`ID,Class,MP,Stack,Form Change,ZOC,Charge?` and rows:
`9001,1,4,1,1,0,1`; `9002,1,4,1,1,1,1`;
`9003,3,4,1,0,1,0`; `9004,5,4,1,1,0,1`.
Weapons header `ID,Range,Full Supply,Power,HandtoHand`:
`501,0,8,0,0`; `502,1,8,0,0`; `503,5,8,0,0`.
TileInfo TSV header `ID<TAB>TerrFx ID<TAB>Description<TAB>Page<TAB>X<TAB>Y<TAB>Overlay`,
rows `1,1,Grass,0,0,0,0`, `2,2,Other,0,0,0,0`,
`3,4,Third,0,0,0,0` (tabs, newline; all required named parser columns present). TRANSFX TSV header
`TerrFX ID<TAB>Index<TAB>Graphic id<TAB>LOS Block?<TAB>Name`, rows
`1,1,0,0,Grass`; `2,2,0,0,Other`; `4,3,0,0,Third`.
Use parseTileInfo/parseTransFx/parseTerrFx, not public rows-only table writes
(the parsers populate private lookup indices). TERRFX TSV uses actual full
header from movement_test.cpp; emit rows as **29 strings**, default "0",
with col0 terrain ID,1 name,2 class,3 formation,4 description,5 Contig,
6 Move,7 Form,8 Attack,9 Flee=3,10 DigIn=1,11 Rest=1,27/28 labels.
Emit both formations for classes1,3,5 and IDs1,2,3. Base values Move1,
Form1, Attack2, Contig0; all fatigue/morale/cover fields0. Per-case overrides
below are applied to TSV fields **before parsing**. A per-hex cost override
uses tile2 (terrain2), then tile3 (terrain3) for a second distinct tuple;
hexes sharing a tuple share that tile. Unchanged hexes use tile1. Explicit
candidate202/203 assignments below take priority. Road fixture adds tile4
with mask256 and TERRFX ID4. Thus an "at hex" override never changes an
unrelated same-tile hex accidentally. Block all map tiles by
tileId999 (unresolved); enable only named corridor/candidate hexes with
tileId1/2/3. No road/rail/elevation unless stated.

Construct BattleState directly: currentSide0; attacker at101 with
rosterIndex0, side0, unitTypeIdx0, weaponIdx0, formation1, mp4, men=origMen100,
stat7=stat8=stat9=stat10=stat11=90, supply8, alive arrivalTurn0, all other
BattleUnit defaults; addUnit (or rebuildUnitIndex after complete setup).
Each extra unit copies those safe stats, has a unique rosterIndex, side/type/
hex/form as specified; defender side1 at target, ZOC0 by default. Snapshot
BattleState before probes and rejected execution; use UndoStack for moves.

| Named Catch case (tags as above) | Complete overrides and literal assertions |
|---|---|
| `ZOC first occupant owns side; any occupant projects` | Open all 5×6 tiles. Query102 side0; neighbor201. Place first occupant type0 side1 form0 (ZOC0), second type1 side1 form1: true. Second form0: false. Second type2 (FormChange0) form0: true. First side0 with second still enemy: false. Query201 itself with first side1/type0: true even no projector. Friendly queried hex without enemy neighboring projectors: false. Store explicit stack order with addUnit, do not rely on sorted type order. |
| `ZOC boundary has no wrapped neighbor` | Only enemy type1/form1 at400; query0 false; put it at100 query0 true; query−1 and500 false. Full-map fixtures, no fake padded neighbor. |
| `ZOC full allotment and original origin` | Open101,102,103,201,202. Projector side1/type1/form1 at201 makes101/102 ZOC. F4, context101→102/O101: MP4 cost1 result3 open, MP3 blocked, MP5 result4 open. Move projector to202: context102→103/O101/MP4 blocked (distance2); same context O102 open/result3. With only projector202, context101→102/O101 enters ZOC at MP3/result2; reverse102→101/O102 leaves ZOC at MP3/result2. |
| `ZOC one MP checks precede debit` | Same both-ZOC101→102, Move3: MP4→0 allowed raw3/debit4; MP1 blocked. Remove projector: MP1 with Move1→0 allowed. F4 boundary tests never hide behind cost>MP. Missing/invalid MP column with both-ZOC rejects; same missing MP and no ZOC allows affordable Move1. |
| `Range path and exact execution stop at collapsed one` | Corridor101,102,103 only; Move at102=3 (tile2),103=1. MP4: legalMoves[102]==3, no103, path102=={102}; preview raw3/debit4/result0; execute ends102/MP0. Supplied {102,103} rejects with state/undo unchanged. MP5: path{102,103}, raw4/debit5/result0, execute103. Undo restores exact before snapshot including VP. Set103 list8={7,0}, vpOwner[103]=1: successful capture adds7 to both own VP accumulators; rejected MP4 adds0. |
| `Ordinary ZOC does not gate retreat displacement` | Open101,102,201 only; attacker101 MP3/F4, enemy projector201 type1/form1. Ordinary preview{102} rejects (both ZOC, spent MP). findRetreatHex(state,0,201,...) returns102; resolveRetreatOrDestroy(...,MoraleOutcome::kRetreat,...) moves there with MP3 unchanged and cleared facing history. No other passable empty neighbor; target201 is enemy-blocked. This tests the existing displacement lane, not a new ordinary bypass mode. |
| `Approach movement formation attack components` | Corridor101→102→103(target); attacker form0 MP6; Move102=1, Form102=2; target Attack in form1=3 and form0=0. Plan from102/path{102}, raw/debit1, moveMP5, Form2, form1/postForm3, Attack3/budget0, finalAttackMp0. MP5 fails because after move4/form2 leaves2<3. Direct target102: MP5, Form at101=2, Attack102 form1=3 gives no path/cost0, postForm3, budget0. Change weaponIdx1 (Range1): same expected outcomes. |
| `Approach multi-step and cavalry exemption` | Corridor101,102,103,104(target); attacker type3/class5/form0 MP8; Move102=2,Move103=2; Attack104=4. Path{102,103}, raw/debit4, result4; Form0/resultFormation0/postForm4, Attack4/budget0. MP7 fails (3<4). Independent Range5 sections reset MP8 and set weaponIdx2, formation1 (Form Change remains1, so deployed state is required). Set class5/formation1 Attack104=4: target104 at distance3 succeeds directly with empty path, raw0/debit0, movement.resultMp8, Form0/resultFormation1/postForm8, Attack4/budget4. In a fresh copy of that deployed MP8 setup, move target104→405 (distance6), open405 with class5/formation1 Attack4 and rebuild occupancy: rejects for range, never approaches; state remains unchanged. Formation0 is tested separately by the deployment-refusal case. |
| `Planner rejects post-move and post-form one MP` | Corridor101→102→103(target), form0; Move102=3, Form102=1, Attack103=1. MP4 reaches102 at0 and rejects before reform. Direct adjacent target102 with Form101=3, Attack102=1, MP4: raw form leaves1 but actual result0, so planner and attackEligibilityFrom reject. applyFormationToggle alone on identical start succeeds form1/MP0; prepareAttackFormation alone same. resolveAttack direct rejects BEFORE either mutation/RNG. |
| `Planner skips cheaper infeasible endpoint` | Open101,102,103,201,202,203,303(target), enemy at303, attacker form0 MP6. All Move1. Set202 tile2/Form4;203 tile3/Form1; target Attack(form1)=2. Cheapest candidate202 raw2 is unaffordable (4−4=0<2); candidate203 raw3 path{102,103,203} is feasible (3−1=2). Assert selected203, raw3/debit3, Form1, Attack2/budget0. |
| `Planner feasible ties use hex ID` | Previous fixture, change202 Move2/Form1. Both endpoints raw3; select202/path{102,202}; moveMP3, postForm2, Attack2/budget0. Reverse candidate enumeration must not change202. |
| `Planner terrain road climb prices remain distinct` | Corridor101→102→103(target), cavalry MP10; destination102 mask road only0x100, road code1100000 (direction0 from102 back101), TRANSFX extra256→id4, both-form class5 id4 Move3/Contig2/Form1/Attack2; elev101=0,102=2. Raw Move cost4 (2+2 climb), moveMP6, target Attack2, budget4; no Form. Road code0 makes cost5 (3+2), budget3. Keep target103 Grass Attack2. |
| `Planner whole-set refusals are pure` | Start feasible approach fixture; separately invalid attacker index, missing target, target side0, target men0+rebuild index, fired=true, supply0, blocked corridor tile999, routed attacker for approach. Each result false/no plan/state unchanged. For ranged weapon5/form0/FormChange1 expect deployed refusal/beepOnly before range. Repeat valid planning three times: same explicit fields and state unchanged. |

No test passes solely because planner and executor agree. All cost/MP/path
literals above are hand-derived. For formation fatigue use a second copy of
the direct-form fixture with formFatigue7=2/formFatigue8=1, stats90 and
FixedRng(0): successful manual and automatic standalone reform each decrement
stat7 by2/stat8 by1 exactly once under existing owner ordering; rejected
resolveAttack keeps90/90 and consumes zero draws. Use an actual counting RNG
passed to the function (existing Rng test pattern), not an unrelated local RNG.

### T6: accepted consent and shell execution

Keep the existing PendingChargeAttack unit/target/choice/ChargePlan fields;
add `AttackPlan attackPlan; BattleUnit attackerAtRequest;
std::vector<std::pair<int,BattleUnit>> targetsAtRequest;
BattleUnit pricingUnitAtRequest; int currentSideAtRequest=0;`.
The pricing snapshot is state.units[0] (existing quirk); ordered target
snapshots come from unitsAt(target), including indices. No persistent/save
fields. Full BattleUnit values intentionally reject stale strength/stats,
formation/MP, position, supply, facing/history, arrival and type/weapon changes.

Add a private executor declaration (and matching definition/callers):
`AttackResult executeAttackPlan(const AttackPlan&, StackTargetChoice, bool charge,
int chargeRolls);`. Replace old issueAttackOrderExecute calls with plans;
remove selectApproachHex declaration/definition and duplicate highlight loop.
No new public test seam is needed: buildSaveGame exposes the screen's real RNG
state, existing model/dev access covers UI assertions.

Retain these existing private declarations in `battle_screen_input.h`, updating
their contracts and matching definitions in T3's `battle_screen_attack.cpp`:

```cpp
bool attackWouldExecute(int attackerIdx, int targetHexId) const;
std::optional<StackTargetChoice> resolveOrDeferStackChoice(int unitIdx, int toHexId);
AttackResult issueAttackOrderWithChoice(int unitIdx, int toHexId, StackTargetChoice choice);
```

`attackWouldExecute` returns `planAttack(model_.state, attackerIdx, targetHexId,
unitTypes_, weapons_, model_.set.map, tileInfo_, terrFx_, transFx_).result.ok`.
Do not dereference the attacker before this validating call. Its header and
definition must describe complete direct/approach ordinary feasibility; replace
the obsolete current-hex-only/attackEligibilityFrom-only contract. This pure
probe runs **before** the existing stack-choice dispatch, not only after it.

`issueAttackOrder` retains its side/selection checks, then calls
`resolveOrDeferStackChoice`. That function first calls the updated probe;
infeasibility returns kNone and proceeds to the ordinary rejection path.
Success consults the existing stackChoiceRequired: a human two-unit Specialist
target defers with the existing PendingStackChoiceAttack, even when movement
is needed; AI retains kJustCombat (or kBothUnits for FishInBarrel). No movement,
formation, Charge evaluation, gameplay mutation or RNG precedes this picker.
Preserve the existing deliberate suppression of infeasible Specialist pickers.
Correct resolveOrDeferStackChoice's header: its caller is issueAttackOrder,
and rejected feasibility is surfaced by issueAttackOrderWithChoice's planner.

`resolvePendingStackChoiceAttack` keeps its existing signature, reset and replay
through issueAttackOrderWithChoice with the answered choice; no new pending
fields or modal owner. The picker chooses a defender, not a route/price consent.
Recompute the complete plan after that asynchronous boundary; if now infeasible,
reject without movement or RNG and without reopening the picker. Only a later
paid Charge confirmation stores and binds an accepted route/price as below.

`issueAttackOrderWithChoice`: compute planAttack on each entry, including a
resumed stack answer, before dereferencing the attacker for Charge evaluation;
reject ordinary infeasibility before any gameplay work. Preserve the existing
arm-clearing policy on valid-side attack attempts, including rejection. Use
plan.fromHexId for planCharge. Update its header to describe this fresh shared
plan and the already-resolved choice. Preserve free/paid and AI policy.
Free Charge and ordinary/AI paths call executeAttackPlan with the chosen plan.
Paid human Charge stores the plan and snapshots above, without movement.

`resolvePendingChargeAttack`: move out/reset request as today; No returns
without gameplay/RNG change. Yes recomputes planAttack and planCharge against
current state. Require equivalentAttackPlan, exact stored unit/ordered target/
pricing-unit snapshots, same currentSide and **all five ChargePlan fields**
(refusal,needsConfirm,rollsUsed,cost,pool). Reject any mismatch as stale using
existing rejection presentation; require fresh user command, no new modal,
no silently renewed consent. An equal-cost alternative route is still stale.

`executeAttackPlan`: revalidate plan equivalence immediately, Charge supply
and current selected terms already checked by caller; no async boundary in
commit. For nonempty path call executeMovePath with accepted vector directly,
then create exactly the current move animation/log using that vector and its
origin/destination. Retain current issueMoveOrder success bookkeeping without
calling its path-recomputing wrapper. For direct case skip movement entirely.
Call finalizeAttack once; its resolveAttack preflight cannot reject for
movement/form/attack affordability after these checks. Remove normal
move-then-undo rejection compensation. Do not call RNG previews or consume
formation fatigue before commit. Finalize successful attack retains existing
VP/undo/log/supply/combat exchange ordering.

**Task 6 bounded price correction (independent raw pin, spec amendment):**
`resolveAttack` currently rereads pricing-unit strength after return fire,
turning the consented100×3/5=60 into99×3/5=59 in the seed42 stand-fast
fixture. Original `0044d35e/365/36a/36c` reads/multiplies/divides/debits before
wrapper call `0044d3c2`; history is written at `0044d383`. Quote sites are
`00464bf9/00464c09`. Add only a local applicable Charge cost snapshot after
complete rejection preflight and before the exchange, reuse it at the current
successful pool debit and `AttackResult::chargeCost` assignment, and correct
the false timing-equivalence comment. Keep existing history timing, supply,
applicability, HTHCF and exchange behavior; no combat.h/options/signature or
persistent changes. S11-4 combat size watch, conditional S8-7/S11-1/S10-2
remain binding; this scalar snapshot triggers none of their folds.

The paid approach and AI autoYes must explicitly observe attacker100→99
while quote, returned/logged cost and debit remain60; account ordinary combat
morale separately. Preserve nonzero-attacker payer97 price58, free0 and all
stale external-term tests. Mutate the debit/result back to the post-exchange
strength reread and retain its named literal60 failure and restored green.

### T6/T7: integrated fixtures, purity, and mutation killers

In `battle_screen_test.cpp`, add named case `Specialist approach offers choice
before exact movement` with `[stage13][charge-integration]`, reusing
makeSpecialistStackTestModel and Harness. Construct fresh sections for BOTH
Range0 and Range1, and for each of the two answers:

- Pass Harness a local kWeaponText variant whose existing row501 (index0)
  has Range0 or1 respectively; retain row505/index1 unchanged. Pass a local
  kUnitTypeTextWithMp variant appending a `ZOC` column with value0 in every row. Row9004
  remains index3/class3/Stack1/FormChange1/MP5; do not use the misleading
  class1 row9002 named Cavalry. Existing roster resolution stays valid because
  IDs and row order are unchanged. Attacker0 has typeIdx3/weaponIdx0; both
  defenders1/2 have typeIdx0 (9001/class4/Stack1), weaponIdx0. These are the
  existing fixture's two ordered targets: kJustCombat selects index1 and
  kJustArtillery index2 even though both synthetic defenders have type9001;
  fixupDefenderSet's class3 branch selects by ordered slot, not weapon/type.
- Move attacker0 from505 to504 with state.moveUnit before screen construction;
  synchronize its roster hex504. Keep both enemies at506 and assert
  unitsAt(506)=={1,2}. Set attacker formation1, MP5, supply8, men/origMen100,
  fired=false/outcomeCode0; all three units' stat7/8/9/10/11=90, men100/arrivalTurn0,
  attackedFromDir allfalse. Both sides human, currentSide0, Charge unarmed.
  Set every map tile999, then open504/505/506 with tile1 using column-major
  indices154/155/156 on the existing 30x30 map; keep road/rail/elevation0.
  Modify only this Harness's TERRFX text before enter: class3/formation1/
  terrain1 has Move1, Form3, Attack0. Existing class3 row already supplies
  these costs; keep its other fields and the class4 rows unchanged. ZOC0
  prevents projector gates; tile1/TRANSFX mask1 resolves Grass terrain1.
- Construct screen with gameplay seed42 and AI seed43; enter, dismiss opening
  turn modal, devSelectHex(504), then snapshot BattleState and BOTH actual
  buildSaveGame RNG strings. Attach an existing CombatLog to h.ctx before
  enter. Call the planner using locally parsed copies of these exact tables
  and the screen's state/map: literal from505/path{505}, origin504/dest505,
  terrainCost1/executionDebit1/resultMp4, needsReform=false, formationCost0,
  resultFormation1/mpAfterFormation4, Attack resolved=true/cost0/budget4,
  finalAttackMp0. Distances504→506=2 and505→506=1; form1 avoids reform and
  deployment refusals. There is only one reachable target-adjacent endpoint.
- First issue devIssueAttack(ctx,5,6), the existing map-order dispatch seam:
  require stackChoiceModalOpen(), labels Just Combat/Just Artillery, complete
  gameplay equality, unchanged actual RNG strings, no move animation, and
  zero `MOV|`, `ATK|`, `CHARGE|` log lines. This assertion independently kills
  a current-hex-only probe: at distance2 the old probe skips the picker and
  executes the feasible approach immediately with its default defender.
- Answer Escape for kJustCombat or Enter for kJustArtillery (Escape is the
  existing forced choice's left answer, not cancellation). Require picker
  closed, exactly one `MOV|` with `from=504 to=505|mp=4`, followed by exactly
  one `ATK|` with `att=0(` and `def=1(` or `def=2(` respectively; no Charge
  log. Forced corridor plus the literal planner vector proves exact {505}
  approach. Assert fired=true/finalMP0/supply7 and undo cleared. Do not assume
  the final combat position or unchanged other-defender stats: existing
  break/morale consequences remain active. The log captures movement before
  any later combat advance, with no new public test seam.

Add `Infeasible Specialist approach suppresses choice` from the same local
setup for each Range0/1, changing only class3/form1/terrain1 Attack0→5 in
TERRFX before enter. Movement alone still yields505/raw1/resultMP4, but
post-form4<Attack5, so planAttack rejects/no plan. Initial click must reject,
open no stack picker, and leave gameplay, actual RNG, undo, animation and all
three log prefixes unchanged (ordinary rejection presentation may open).
This independently kills deleting the pre-modal feasibility gate. Also add
a section that opens the feasible picker, externally blocks505, snapshots
after that edit, then answers either button: fresh planning must reject with
the same no-commit assertions and no reopened picker. This is an end-to-end
replay safety regression, not proof that an isolated redundant check ran:
executeAttackPlan revalidation and executeMovePath preflight also reject505.

Use the existing charge_screen_test.cpp Harness and makeChargeableAttackModel,
gameplay seed42 and AI seed43, enterAndDismissTurnModal, clickConfedPanel and leftClickHex. No new
screen fixture. Base: MP10, stat9=85, supply8, moralePool1000, stat7=100;
existing unit0 strength100 makes paid Charge rolls3/cost60; free variant
stat9=90 makes rolls0/cost0. Default direct target506; approach variant moves
attacker to504 using state.moveUnit before screen construction, defender506;
its selected adjacent endpoint is505 (raw1), starting formation0 then
Form3, Attack0. For a forced route, leave only504/505/506 passable locally;
apply map changes before screen.enter, and rebuild occupancy after bulk edits.
For forced505 path: postMove9, postForm6, successful finalMP0; verify
MOVE origin504/destination505 then ATTACK; successful supply7 and dug-in false.
Target defenders use existing high-stat stand-fast case when asserting final
position, to prevent unrelated retreat outcome from masking approach effects.
**Task 6 verified fixture correction (coordinator approved):** the screen's
9001/class4 defender is HQ: `calcAttackNumberThresholds` gives retreatConstant
2.15 against a short-range attacker, above the leaderless maximum 1.584.
High stats alone therefore retreat (or die in the forced corridor), as the
seed42 diagnostic confirms. Success-position cases use local defender
`unitTypeIdx1`/roster `unitTypeId9002` (class1), stat7/8=90 and stat9/10/11=99;
all prescribed strengths, movement, prices and seeds remain unchanged.
The AI variant below instead appends a local defender-only9005/class1 row,
index4, since its required9002 row is changed to class5.

Named `[stage13][charge-integration]` cases:

- `Approach paid consent Yes and No`: forced505, base paid parameters, snapshot
  before answering. No via Escape preserves complete gameplay and both
  buildSaveGame().rngState/aiRngState; no MOVE/CHARGE/ATTACK lines or animation.
  Yes emits selected MOVE, CHARGE rolls3/cost60, ATTACK; Charge pool contribution−60 (pool940 before the separately existing combat
  morale delta), pricing-unit Charge history contribution+3, supply7,
  finalMP0, dug-in false and undo cleared. Charge is priced before form fatigue.
- `Direct and approach free Charge`: stat9=90, both geometries; no confirm;
  Charge pool contribution0, rolls0/cost0, supply7; approach still emits charged ordinary MOVE.
- `Stale accepted route is not replaced`: use attacker505/target705; their
  two common adjacent hexes604 and605 both cost1. Capture chosen604, then
  block604 in live map while modal is open with605 still feasible at raw1. Reply Yes: reject, no MOVE, snapshot unchanged. Separate
  sections alter MP10→9, formation0→1, target move506→507, target death+evict,
  or insert friendly cap-two occupants at the accepted endpoint. Snapshot
  **after** external mutation; Yes must not add gameplay or RNG changes.
- `Stale accepted price roll and payer are rejected`: base paid direct and
  approach; separately unit0.men100→105 (price60→63), stat9=85→86
  (roll3→2, price40), moralePool1000→999 (still affordable), supply8→1,
  historyStat+1. Same rejection/purity assertions. For unit-zero quirk with
  attacker index!=0, construct a local extension of makeChargeableAttackModel: insert a payer
  at index0/hex0, side0, type9001/class4, men=origMen97, arrival0, using a
  copied and renamed roster UnitRecord id3; original attacker/defender become
  indices1/2 and rosterIndex values1/2. Insert that record at the front of
  model.set.roster.units too, set payer.rosterIndex0, and rebuildUnitIndex.
  Select the actual attacker via devSelectHex(505) after the opening modal.
  Dispatch this case through existing devIssueAttack(ctx,5,6): initial payer
  selection at hex0 leaves the camera there, and devSelectHex does not pan;
  the corresponding pixel click506 lands on the HUD. This changes only the
  test gesture, preserving the actual order-dispatch path.
  Leave attacker100/stat9=85, defender506 and all other base fields unchanged.
  Paid rolls3 means58; changing only payer97→100 invalidates accepted58,
  while attacker and ordinary plan remain unchanged.
- `Ordinary shading is not Charge consent`: paid base with pool10; ordinary
  plan/highlight true, armed click gets insufficient-morale notice, no move.
  Supply1/free stat90 similarly gets Charge supply refusal; ordinary attack
  stays feasible. Preserve stack selection before Charge and arm clearing.
- `AI approach uses the shared plan and policy`: use current AI execution
  entry (`devIssueAttack`, the driver’s actual seam), class5/form0
  (aiShouldCharge true), supply8 and stat9=73 (threshold1.2: roll2 gives
  exactly1.2 and fails strict greater-than, roll3 gives1.216). In a local
  Harness variant change row9002’s Class1 to5 and append class5 copies of
  the two existing class1 TERRFX rows before enter; all other existing rows
  unchanged. Append defender-only9005/class1 as row index4 (the same fields
  as9002 except ID, description and Charge?0); set defender typeIdx4 and
  roster type9005, retaining the existing class1 TERRFX effects. This is the
  approved stand-fast correction above, not a production table change.
  Use model.aiControlled[0]=true and the same forced504→505 approach. Paid price60,
  pool1000 gives autoYes (60<250), pool240 gives autoNo (60<60 false),
  pool10 refuses then ordinary fallback. No modal, same chosen forced path
  and one MOVE in each executed case; autoYes Charge pool contribution−60/charged true,
  autoNo contribution0/charged false, refusal fallback contribution0/charged false.
  Assert final pool against initial plus independently accounted existing
  comboMoraleAndVp attackerPoolDelta minus literal60 or0; the combat morale
  writer remains active, so final pool is not blindly asserted940/240/10.
  Keep class5 fixture's actual unitTypes row and kWeaponText weapon0; do not
  mislabel the existing screen fixture's class1 row as actual cavalry.

Use `s.buildSaveGame().rngState` AND `.aiRngState`, i.e. the exercised screen's
actual streams, plus BattleState equality. Explicitly inspect unitsAt old/new
hex, formation/MP/dugIn/supply/morale/history, VP owner/accumulators, undoEmpty
or observable undo result, moveAnimating and log prefixes. For successful
Charge, assert literal chargeCost60/0 (58 in the nonzero-attacker payer case)
from returned result or CHARGE log; independently account combat morale/history
contributions when asserting final pools/history, rather than treating these
as Charge-only fields. Use current AttackResult/combat-log fields and the
existing comboMoraleAndVp accounting fixture, with no new screen seam. Pure planner
has no RNG argument; audit its call graph instead. Successful form fatigue
is not rolled twice by preflight and commit.

T7 corpus case `Real UNITTYPE projector and Grass approach contract`: existing
corpus loaders, lookup IDs1001/1002/1003/1004/1008 and assert exact tuples in
orders.md, WEAPON Range1 IDs200/201/202/600/601/602/603, TERRFX Grass tuples
(3,3,0), (4,4,7), class3 (3,0,8), class5 (3,5,10). Construct corridor on
synthetic geometry with real loaded tables and resolved class1 type1001,
form0, MP13, Range0 weapon101: one Grass approach costs3, leaves10, Form3
leaves7, Attack7 fits exactly; two Grass approach steps cost6, leave7,
Form3 leaves4 and Attack7 refuses. Enemy type1002 (ZOC0) keeps this budget
case independent from ZOC; separate neighbor1001/form1 projects, form0 does
not;1003/form0 projects. No corpus skips; no asset mutation.

Preserve existing independent normal/rear HTHCF stand-fast fixtures in
charge_test.cpp: normal makeAttackChargeSet(97,2000,2000), rear
(97,3000,2000), defender stats90/90/99/99, supply8, FixedRng(0), rear
attackedFromDir alltrue. Require dispatch normal/rear respectively and
outcome kNone/no retreat/no destruction; charged versus plain yields strictly
higher defender stat7 AND stat8, price58, payer history+3. These existing
inequality assertions discriminate the exchange gate without treating
combat-output numbers as new evidence. Do not alter exchange formulas.

| Mutant (one at a time) | Named assertion that must kill it |
|---|---|
| ZOC `zoc && (form1 || !change)`→`(zoc && form1) || !change` | first-occupant case: give type0 FormChange0 but ZOC0 and expect false |
| Filter each occupant side instead of first-owned stack | first friendly/second enemy projector case stays false; inverse first enemy ZOC0/second friendly projector stays true under exact grouping |
| Full-MP `<`→`<=` | F4/M4 step open, result3 |
| Original-origin distance replaced by adjacent source | context102→103/O101/MP4 must block |
| Drop MP1 collapse in movement | MP4/Move3 preview result0/debit4 and no second endpoint |
| Apply collapse before gate as a free-step exemption | both-ZOC MP1/Move1 must reject |
| Do not debit approach | approach component case movement.resultMp5/executionDebit1 |
| Omit formation cost or Attack from complete budget | component MP5 case rejects, MP6 exact case accepts |
| Omit formation MP1 collapse | direct MP4/Form3/Attack1 rejects before RNG; standalone toggle ends0 |
| Choose cheapest before full feasibility | candidate selected203, not202/rejection |
| Reverse hex-ID tie | feasible tie selects202 |
| Restore attackWouldExecute's current-hex-only attackEligibilityFrom probe | `Specialist approach offers choice before exact movement`: Range0 AND Range1 first click opens picker, no MOV/ATK and unchanged actual RNG |
| Remove resolveOrDeferStackChoice's feasibility gate | `Infeasible Specialist approach suppresses choice`: Attack5 against postMove4 opens no picker |
| Reuse pre-picker feasibility after answer (isolated redundant-check mutation) | Explicit exemption: executeAttackPlan revalidation and executeMovePath preflight still reject blocked505, so no observable defect distinguishes this isolated mutation. Keep the blocked505 replay/purity regression; do not claim it kills this mutant or add instrumentation/test seams. |
| Recompute route on accepted Yes | stale604→605 case unchanged/noMOVE |
| Ignore price/roll/pool/payer changes | each stale-terms section unchanged/noCHARGE |
| Defer validation until after movement/form | failed approach/direct states, actual RNG, VP, undo and logs equal pre-response |
| Remove normal or rear HTHCF conjunct | corresponding stand-fast charged-versus-plain strict stat7/stat8 assertions |

For every nonexempt mutant retain file/site, exact semantic edit, tag/test-name filter,
failed assertion, restored green result. Do not accept an unrelated gate's
failure as evidence. Required full/RE/grind/repeat commands remain those above.


## Task 4: Implement the verified shared ZOC and movement-step contract

**Files:** `movement.h`, `movement_flow.cpp`, shared primitives in
`movement.cpp` only if required by T1; `movement_cost.cpp` only for the verified
cost/gate boundary; create `engine/tests/movement_zoc_test.cpp`; directly
invalidated cases in `movement_test.cpp`; `engine/CMakeLists.txt`;
`re/notes/orders.md`; `combat.h/.cpp` solely for the unchanged hexDistance
hoist. **Ledger index:** S10-2, S8-7, S11-1, S11-4 for the combat touches;
S10-3 is paid but verify the split
is preserved. **Dispatch gate:** T1's complete verified prescriptions and T3
structural approval must both be present.

- [x] Add the exact new types/signatures and complete failing cases committed
  by T1. Keep adjacent source, destination, actual original origin, and
  hypothetical remaining MP separate named inputs. One rules-level ZOC
  predicate feeds one ordinary step eligibility operation; no live-state edits
  simulate path steps. No movement translation unit includes `combat.h`.
- [x] Cover the predicate matrix independently: occupied queried hex versus
  neighbor; friendly/enemy; ZOC on/off; Form Change on/off; formation; mixed
  projector stack and first-occupant ownership; corner/edge hexes. The
  all-visible boundary omits persistent fog state, with an explicit citation
  to the original no-fog visibility result.
- [x] Cover entering, leaving, traversing; full/spent MP; source/destination
  ZOC combinations; multi-edge paths; destination distance from original
  origin versus adjacent source; equality/boundary MP and the pinned one-MP
  sequence. Every accepted endpoint must have a legal path and executable
  result; blocked endpoints must reject without position/MP/VP/undo changes.
  Preserve ordinary stack cap/pair transit owner rulings, road/climb costs,
  routed refusal, and retreat/displacement exemptions.
- [x] Use the existing helpers with explicit UNITTYPE projector columns in the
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
- [x] Run `[stage13][zoc]` red; implement the pinned per-step transitions; rerun
  green and full gates. Mutate projector grouping, full-MP equality,
  original-origin distance, and one-MP sequencing one at a time. Each must
  fail its named discriminating assertion, with all other eligibility gates
  open. Restore the exact clean candidate after each mutation and rebuild.
- [x] Correct the old movement header/flow comments about unmodeled ZOC and
  untraced attack-cost branches using T1 evidence. Record grind deltas. Commit
  exact changed paths, pass spec then quality review, and re-review fixes.

```sh
git add -- engine/src/rules/movement.h engine/src/rules/movement_flow.cpp engine/tests/movement_zoc_test.cpp engine/CMakeLists.txt re/notes/orders.md
git commit -m 'feat(rules): apply pinned ZOC eligibility to movement planning and execution'
```

Explicitly add any other permitted path actually changed; no blanket staging.

## Task 5: One read-only ordinary attack and approach planner

**Files:** create `engine/src/rules/attack_plan.h`, `attack_plan.cpp`, and
`engine/tests/attack_plan_test.cpp`; `engine/CMakeLists.txt`; minimal preview/preflight
changes in `combat.h/.cpp` and `orders.h/.cpp` only as bound by T1;
`engine/src/gamedata/terrfx.h` comment-only correction of stale Flee uncertainty.
**Ledger index:** S10-2, S11-1, S8-7, S11-4 for combat touches; S11-2/S11-3 for
orders touches (S11-3 triggers only if `planCharge` itself is touched).

- [x] Add T1's exact planner result/signature and complete red tests. The result
  must distinguish concrete ordinary rejection from a direct/approach plan,
  and expose selected path/from hex, movement/form/attack affordability, and
  verified actual execution costs/state. Do not label budget as debit.
  Keep its state parameter `const BattleState&`; do not accept an RNG.
- [x] Compose `legalMoves`/`computeMovePath`, `attackEligibilityFrom`,
  `computeAttackFormationPreview`, and the existing attack-cost preview in
  verified order. Expose required numeric preview information from its single
  existing owner, not a copied terrain-cost formula. Avoid a third unit-class
  resolver: if the trigger fires, hoist one accessor to the cycle-free movement
  boundary and convert both existing homes.
- [x] Preserve direct attack behavior and the Range>1 no-approach boundary.
  For Range<=1 approaches, filter candidates by **complete** ordinary attack
  feasibility before choosing lowest path cost then lowest hex ID. Retrieve
  and retain that candidate's exact path. Do not select from a cached shell
  overlay and do not optimize a new original penultimate-path search.
- [x] Implement T1's fully constructed vectors for direct, one-step, multi-step;
  terrain/road/climb; formation cost/timing; exact/one-short MP; Range 0/1/>1;
  missing/dead/friendly target; unreachable path; fired/supply gates. Include a
  map with two possible approaches where the cheapest reachable endpoint
  cannot afford the complete attack but another can, and equal-cost feasible
  endpoints with deterministic hex-ID tie ordering. Hand-compute all results.
- [x] Prove repeated planning leaves `BattleState` untouched with
  `BattleState::operator==`. Audit the complete planner/helper call chain for
  RNG access, in addition to its RNG-free API. Serializing an unrelated local
  `StdRng` is not evidence of purity. In T6 integration tests, serialize only
  the actual RNG used by the exercised caller. Compare chosen path and budget
  fields with literal T1 expectations. Do not merely compare two consumers.
- [x] Run `[stage13][approach]` red/green and full gates. Kill mutations that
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
`combat.cpp` only for the verified pre-exchange Charge price snapshot above;
T1-bound exact-path executor changes in movement flow/header; `orders.cpp`
if `planCharge` requires a change; focused existing AI tests as needed.
**Ledger index:** S11-4, S11-2/S11-3 for orders, S10-2 for shared accessor changes.
Header-owner and roster-join watches below apply if their sites become necessary.

- [x] Add complete T1-refined red UI cases using the existing `Harness`,
  `makeChargeableAttackModel`, `enterAndDismissTurnModal`, `clickConfedPanel`,
  `leftClickHex`, and `UiEvent::key(UiKey::Escape)` patterns in
  `charge_screen_test.cpp`. Do not create `battle_screen_input_test.cpp` or
  duplicate the screen fixture. New cases carry `[stage13][charge-integration]`.
- [x] In existing `battle_screen_test.cpp`, add the T1-defined Range0/1
  Specialist stacked-approach picker, both answer, Attack5 refusal, and
  blocked-after-picker cases using makeSpecialistStackTestModel/Harness.
  Assert literal budgets, chosen defender indices, pre-move picker purity,
  actual screen RNG and exact forced-path MOV log independently.
- [x] Route `recomputeMoveRange` attack shading, pre-modal attackWouldExecute,
  human attack orders, and
  existing AI attack execution through T5's planner. Remove the duplicated
  approach selection function and candidate loop. Shading means ordinary
  attack feasibility, not affordability or consent for an armed Charge.
  Replace the obsolete current-hex-only header/definition comments. Preserve
  resolveOrDeferStackChoice's existing pending owner/AI answers, and recompute
  in issueAttackOrderWithChoice after resolvePendingStackChoiceAttack resumes;
  do not move or evaluate Charge before the human's existing picker resolves.
- [x] Evaluate `planCharge` at the selected approach before movement. Retain
  stack-choice-before-Charge order, supply rules, unit-zero pricing/history,
  AI `aiShouldCharge` and auto-answer policy, and transient arm clearing.
  If `planCharge` is touched, hoist its sibling `opponentIdx` declaration once
  (S11-3), and check S11-2 before introducing any new roll loop.
- [x] Store the accepted ordinary plan and Charge terms in the pending request
  using T1's declared fields. On Yes, recompute ordinary feasibility and Charge
  terms from current state, compare the accepted path/from hex/price/roll and
  relevant state terms, and reject stale consent. Do not silently accept a new
  route or new price even when affordable. An unchanged valid request executes
  the selected exact path through T1's preflight/execution API; do not call a
  fresh candidate selector after consent.
- [x] Validate the entire move/formation/attack before the first gameplay
  mutation or observable move/log/animation artifact. Remove the current
  move-then-undo compensation as the normal rejection strategy. Keep existing
  `finalizeAttack` combat exchange order and successful attack bookkeeping.
  No generic transaction engine, save field, or new modal is planned.
- [x] Test direct and approach free/paid Charge, human Yes/No, supply/refusal,
  existing AI Yes/No/fallback behavior, changed MP/formation/target/path,
  changed morale price/pool, and unit-zero pricing/history changes while the
  modal is open. Snapshot immediately before the response after any intentional
  external state change. A stale reply may clear pending UI state, but must not
  change gameplay or RNG beyond that externally prepared snapshot.
- [x] Assert complete `BattleState` equality plus explicit stack membership,
  position, MP, formation, dug-in, supply, morale pools, history, VP, and undo
  behavior on rejection/decline. Assert no committed MOVE/CHARGE/ATTACK log
  lines or movement animation. On success assert chosen path, pinned costs,
  correct VP captures, stack membership, dug-in clearing, undo clearing and
  expected animation/log behavior. Use current input/screen seams first; if a
  header test seam is genuinely necessary, pay its actual ledger triggers.
- [x] Preserve the quoted unit-zero cost through exchange using the verified
  local scalar snapshot in combat.cpp; keep existing history write timing.
  Retain the literal60/58/free0 regressions and post-exchange-reread mutant.
- [x] Run tag red/green, full gates and grinds; kill stale-path, stale-price,
  current-hex-only picker probe, missing picker feasibility, authoritative
  execution-validation and wrong debit mutations from the matrix. Record the
  isolated post-picker redundant-check exemption; retain its functional replay
  safety test. Commit explicit paths and pass
  spec then quality review. The reviewer traces existing AI call sites to the
  same planner rather than accepting a human-only test as AI coverage.

```sh
git add -- engine/src/shell/screens/battle_screen_input.cpp engine/src/shell/screens/battle_screen_attack.cpp engine/src/shell/screens/battle_screen_input.h engine/tests/charge_screen_test.cpp engine/tests/battle_screen_test.cpp engine/src/rules/combat.cpp
git commit -m 'fix(shell): execute validated approaches and revalidate Charge consent'
```

## Task 7: Discriminating integration, corpus, and mutation acceptance

**Files:** focused Stage 13 tests; directly affected existing `movement_test.cpp`,
`charge_test.cpp`, `charge_screen_test.cpp`, `combat_dispatch_test.cpp`,
`battle_screen_test.cpp`, AI/corpus/grind test files in the map. Production fixes
only when a failing named assertion demonstrates a defect; brief their rows
before edits. **Ledger index:** all matches for actual touched files; S8-1 is
already paid, not a new fold. Do not reopen paid S8-6/S8-13 without a new issue.

- [x] Audit old cases whose title names a ZOC/budget/Charge/HTHCF gate. For each
  such case, make other escape/rejection paths permissive and demonstrate that
  removing the named guard changes the asserted observable. Repair masked
  fixtures rather than weakening assertions or changing names to hide lost
  coverage. Apply this to new cases as well.
- [x] Preserve both wrapper conjuncts independently: normal `0048aba0` and rear
  `0048c510`, using `orders.md` section "1b. Charge", T4 correction. Construct
  fixtures where each guard matters and other morale/retreat paths do not mask
  it. Keep original exchange reconstruction and `00464330` pre-fire policy
  outside this stage; Stage 12's #22 closure covers existing port callers only.
- [x] Execute and record the named mutation matrix: ZOC projector boolean;
  full-MP comparison; actual-original-origin distance; one-MP transition;
  movement budget; movement debit; formation/attack budget; candidate feasible
  filter; tie order; current-hex-only picker probe; missing picker feasibility;
  authoritative execution-validation; stale path; stale Charge price/roll; normal HTHCF; rear
  HTHCF. Each mutation records file/site, one-line semantic change, exact test
  filter, failed named assertion, and restored green result. Rebuild after each
  mutation. A failure at an unrelated gate is not a killed named-gate mutant.
  Record the matrix's justified isolated post-picker redundant-check exemption
  instead of requiring a killed mutant; the blocked505 functional test remains.
- [x] Add corpus-backed assertions for T1's data columns and a bounded real
  approach/ZOC scenario using existing corpus loaders. Synthetic tests must
  continue to carry hand-derived expectations; a recorded grind output is not
  an oracle. Exercise terrain/road/climb and stacked-projector cases without
  changing unrelated shared fixture defaults.
- [x] Run full gates. Repeat Stage 13 seeded tests and corpus tests three times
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

- [x] Commit the explicit changed test/source paths with message
  `test: prove Stage 13 ZOC approach and Charge integration gates`; pass
  spec-compliance review then quality review on the restored clean commit.
  Any production fix returns to its relevant behavioral tests and both reviews.

## Task 8: Close-out evidence, full audits, and PR

**Files:** affected `re/notes/orders.md`, `re/notes/combat.md`, this plan,
approved spec, and `docs/superpowers/QUALITY-LEDGER.md`; directly stale comments
in previously touched files only, with ledger rows briefed first.

- [x] Record independently confirmed pin results and actual cost behavior;
  distinguish budgeting, approach movement, attack move-up, and displacement.
  State the all-visible boundary and deterministic feasible-candidate divergence
  from full original path search. Correct affected comments; do not leave
  historical STATIC PIN speculation labeled current implementation behavior.
- [x] Record all task/review/integration commits, baseline/final actual counts,
  warnings/skips, RE results, mutation assertions, repeat/grind artifact paths,
  and explained output deltas. Do not predict a final test count.
- [x] Pay S10-3 and the input/attack portion of S11-4 with actual commits.
  Re-measure `battle_screen.cpp`, `battle_hud.cpp`, `combat.cpp`, and both new
  split boundaries; retain the remaining S11-4 watches and record the finding.
  S11-3 is paid only if its code was touched and folded. Record unfired
  conditional watches accurately rather than declaring all listed debt paid.

```sh
wc -l engine/src/rules/movement.cpp engine/src/rules/movement_cost.cpp engine/src/rules/movement_flow.cpp engine/src/rules/combat.cpp engine/src/shell/screens/battle_screen.cpp engine/src/shell/screens/battle_screen_input.cpp engine/src/shell/screens/battle_screen_attack.cpp engine/src/shell/screens/battle_hud.cpp
rg -n 'selectApproachHex|attackEligibilityFrom|attackWouldExecute|resolveOrDeferStackChoice|planAttack|planCharge|issueAttackOrderExecute' engine/src
rg -n 'ZOC.*NOT modeled|approach.*free|free.*approach|debit.suppression' engine/src/rules engine/src/shell/screens re/notes/orders.md re/notes/combat.md
```

  Inspect matches in context; historical quoted hypotheses may remain only if
  clearly superseded. Ensure no second approach selector survives.
- [x] Audit every final touched site against the current ledger. If any S7-6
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

API consistency: at the task base `AttackMpPreview` has no cost member;
T5 explicitly adds cost/resolved and extends `AttackFormationPreview` with
resultMp; paths exclude origin; `ChargePlan` has
five listed fields; `BattleState` supports equality and `StdRng` serialization is
available. New APIs above are explicit T4/T5 declarations to implement, not existing declarations. T4–T7 cannot dispatch before their complete
executable amendment passes both reviews. No constants or free-approach debit
have been inferred from decompiler uncertainty.

Excluded: original-save import #28, elevation/LOS #17, replacement-leader
stat sourcing #27, blind fire/scatter #10, counter-battery #11, #15/#18 RE
threads, full fog of war, full path-search/command-engine reproduction, unrelated
AI depth and naval/coast completion. Original melee/rear exchange ordering and
`00464330` pre-fire policy remain future fidelity work. Mandatory triggered
ledger folds still apply; no unrelated implementation expansion is authorized.


## Task 8 documentation checkpoint and evidence (2026-09-30)

Code checkpoint: `5fb36b8`, based on independently validated `ae046b1`.
T1–T7 final candidates each received spec-compliance THEN quality approval;
fixes were re-reviewed before integration. This records completed work and
known hashes only. Task 8's later whole-stage spec audit, separate quality
audit, root play build, push/PR and both actual CI checks remain pending.
The coordinator/PR will record their exact final head and actual results
when available; no self-referential documentation commit hash is invented.

### Task and review provenance

The review columns identify the exact approved author head; read-only reviewers
did not create separate review commits. Paths are local immutable evidence,
not a claim that these reports are committed repository files.

| Task | Author commits → integration commits | Final reviewed head / outcome |
|---|---|---|
| Design/plan | design `1856f17`, launch correction `8a16576`, plan `7a60557` | Andy approved the corrected written design and execution |
| T1 pin/amendment | `97574cc`→`fbfee6f`; `460f04e`→`41ce426`; `bc8b7e8`→`22e5cb0`; `26c5409`→`9521806` | `26c5409` spec and quality approved after refinements |
| T2 movement split | `2fd66d8`→`f847331` | `2fd66d8` spec and quality approved |
| T3 input/attack split | `4b00492`→`c750b20` | `4b00492` spec and quality approved |
| T4 ZOC/exact movement | `e2bfcde`→`547ce77` | `e2bfcde` spec and quality approved |
| T5 planner/form preflight | `8cb2c03`→`f29c15a` | `8cb2c03` spec and quality approved |
| T6 price amendments/integration | spec `3972573`→`8393c70`; plan `fb3eb22`→`2426c89`; code `4e59c40`→`6f47f03` | amended candidate `4e59c40` spec and quality approved |
| T7 acceptance/repair | `b4419bc`→`89664c0`; `f49cc96`→`5fb36b8` | initial spec found two masked guards and an inaccurate E2E filter claim; repaired `f49cc96` spec re-approved, then quality approved |

Baseline: `/private/tmp/cwg2-stage13-baseline/engine/build/stage13-evidence/INDEX.md`.
T1 raw/corpus and own gates: `/private/tmp/cwg2-stage13-t1-evidence/`;
exact final reviews: `/private/tmp/cwg2-stage13-t1-spec-evidence/rereview-26c5409.txt`
and `/private/tmp/cwg2-stage13-t1-quality-evidence/rereview-26c5409.txt`.

For each N=2,3,4,5,6, implementer and independent spec acceptance indexes are
`/private/tmp/cwg2-stage13-tN/engine/build/stage13-evidence/INDEX.md` and
`/private/tmp/cwg2-stage13-tN-spec/engine/build/stage13-evidence/INDEX.md`.
Quality reports, using their actual names:

- T2: `/private/tmp/cwg2-stage13-t2-quality-evidence/INDEX.md`.
- T3: `/private/tmp/cwg2-stage13-t3-quality-evidence/REVIEW.txt`.
- T4: `/private/tmp/cwg2-stage13-t4-quality-evidence/INDEX.md`.
- T5: `/private/tmp/cwg2-stage13-t5-quality-evidence/REVIEW.txt`.
- T6: `/private/tmp/cwg2-stage13-t6-quality-evidence/QUALITY-REVIEW.txt`.

T7 implementer: `/private/tmp/cwg2-stage13-t7/engine/build/stage13-evidence/INDEX.md`,
with `mutation-matrix.md` and `review-fix1/INDEX.md` beside it.
Spec: `/private/tmp/cwg2-stage13-t7-spec/engine/build/stage13-evidence/INDEX.md`
and its `review-fix1/INDEX.md` (the latter supersedes the initial findings).
Quality: `/private/tmp/cwg2-stage13-t7-quality-evidence/QUALITY-REPORT.txt`
and `audit.json`. Quality independently matched all 283 source-manifest entries
with candidate Git blobs and implementer/spec/reviewer files. Quality reviews
T2–T7 used the authorized evidence-audit route; they did not claim an extra
independent build. Implementer and spec builds fetched their own dependencies.
The two final whole-stage auditors must still each build/fetch independently.

### Actual acceptance, repeats and output comparison

| Checkpoint | Observed full suite | Focused/corpus evidence |
|---|---|---|
| Baseline `ae046b1`; structural T2/T3 | 1264/1264 each | unchanged seeded stdout/stderr at both neutral splits |
| T4 | 1274/1274 | ZOC 10/367; corpus 89/1,271,106 |
| T5 | 1286/1286 | approach 12/571; ZOC 10/367; corpus 89/1,271,106 |
| T6 | 1296/1296 | integration 10/1924; approach 12/571; ZOC 10/367; corpus 89/1,271,106 |
| Reviewed T7 (`f49cc96` / integrated `5fb36b8`) | **1297/1297, 1,370,575 assertions** | Stage13 seed1 ×3: **33/2943 each**; corpus seed1 ×3: **90/1,271,186 each** |

Case/assertion pairs in the last column are actual observed counts. T7's
original pre-repair 1,370,570-assertion result is historical; the repaired
1,370,575 result supersedes it. Both final implementer and independent spec
full logs contain 1297 passed Catch summaries with that assertion total.
Final/restored builds have **zero warnings**, and full/corpus tests have
**zero skips**. Expected missing-audio negative-fixture diagnostics and a
passing title containing SKIPPED are not skipped tests. All four RE gates
pass: lint OK, strict 2403/2403, promoted 33/33, Python 36/36; whitespace clean.
Initial sandbox DNS configure failures and successful own-network retries
are preserved in each index, not counted as acceptance successes themselves.

The final repeat evidence root is
`/private/tmp/cwg2-stage13-t7/engine/build/stage13-evidence/review-fix1/final/`:
`commands.json`, `ctest-LastTest.log`, `stable-summaries.json` and
`grind-comparisons.json` retain exact commands, exits, summaries and streams.
Both grinds ran three times with separate stdout/stderr, all six exits 0:
HARDEE1/unit2021/seed1 requested 8, actual 3/8 on defender retreat;
BULL1/unit1000/seed1 requested 5, actual 5/5. Corpus row 21 identifies unit 1000
as Bonham's Bde. All20 comparisons (repeat2/3 to repeat1 and all runs to
baseline, both streams) are byte-identical. Baseline inputs are
`ae046b1-HARDEE1-unit2021-seed1.stdout/.stderr` and
`ae046b1-BULL1-unit1000-seed1.stdout/.stderr` in its evidence directory.

There are zero grind deltas: attack_grind directly invokes resolveAttack with
MP 99 and Charge false, so it does not exercise shell approach/picker/consent
or the changed Charge price. Affordable reform in these scenarios does not
end at MP1; existing combat/displacement and RNG order remain unchanged.
Equality was observed, not imposed after fidelity changes, and is not an
oracle for the literal movement/corpus expectations. No oracle session was
used; complete shards, raw instructions and original tables settled the pin.

### Named mutation evidence and repaired masks

The T7 `mutation-matrix.md` is the complete 61-row index: source/site, semantic
edit, exact filter/section, failed named assertion, raw failure and restored
green record. `reviewed-mutation-summary.json` and quality `audit.json`
bind all 61 distinct semantic mutations to actual object recompilation in
both builds, mutant build 0/test 42 and restored build 0/test 0, with original
source SHA256 restored. The corrected supply row replaces its old row;
it is not a 62nd mutation. Representative named contract rows:

| Contract / exact mutant names | Intended observable |
|---|---|
| `projector-grouping`, `projector-each-occupant-side` | boolean projection and first-occupant ownership, including FormChange0/ZOC0 counterexample |
| `full-mp-equality`, `full-mp-above`, `original-origin` | full 4/above 5 admitted; distant destination from fixed origin blocked |
| `one-mp-free-step`, `movement-collapse`, `movement-budget` | ZOC checked before debit; no exhausted expansion; MP1/cost2 first-edge refusal |
| `movement-debit`, `raw-move-debit`, `approach-preview-free`, `shell-approach-debit` | literal movement MP/debit distinct from raw cost; MOV504→505 mp4 |
| `formation-budget`, `attack-budget`, `attack-budget-collapse` | one-short refusal and raw Attack remainder1 |
| `formation-preview-collapse`, `formation-commit-collapse` | manual/automatic post-form MP0 |
| `feasibility-before-selection`, `tie-order` | feasible 203 instead of cheaper infeasible 202; tied feasible 202 and exact path |
| `current-hex-picker`, `missing-picker-feasibility` | feasible Specialist picker opens; Attack5 refusal does not open it |
| `authoritative-execution`, `validation-after-move-form` | complete state/actual RNG unchanged before any committed move/form |
| `stale-route`, `stale-price`, `stale-roll`, `stale-pool`, `stale-payer` | reject changed consent without state/RNG/log effects |
| `hthcf-normal`, `hthcf-rear` | independent strict charged-vs-plain stat7 AND stat8 after verified stand-fast dispatch |
| `pre-exchange-price` | accepted 60 remains60 after payer 100→99 casualty, with independently accounted pool delta |
| `old-stack-transit`, `old-stack-cap`, `old-path-order` | preserved transit/cap and literal ordered path with sufficient MP |
| `old-charge-outcome` | surviving attacker fatigue exposes removed guard despite routed/dead/clamped defender |
| `old-ai-supply`, `old-ai-ratio-boundary`, `ai-def-zero`, `hud-charge-column` | isolated supply, exact124/31=4, own0/def0 guard, and Charge? gate |

Old movement MP2 fixtures now use MP3 so transit/cap/path gates remain open
past the first debit. Normal HTHCF also asserts price58/history+3; both wrappers
retain their prescribed no-retreat/no-destroy premises. The routed/destroyed
fixtures inspect surviving attacker stats above the clamp; permissive outcome
mutants expose 86 vs 82 and 83 vs 76. AI supply has a supply4 positive control;
ratio asserts literal estimates 124/31. The repaired def<1 fixture uses 0/0,
so IEEE positive infinity cannot mask removal. The HQ HUD fixture deploys to
open the independent formation gate and toggles only Charge? for its positive
control. Names and meaningful outcomes were retained, not weakened.

The original supply filter executed two cases; its E2E clause was unmatched.
The corrected exact filter in `review-fix1` executes **three** actual cases
(AI unit, ai_battle_e2e, shell),13 assertions/5 intended failures, then 13/3
green. No E2E coverage is attributed to the old two-case run. Invalid early
fast timestamp loops, setup/compile errors and unmatched-filter attempts are
preserved and excluded; `excluded-attempts.json` and the review-fix1 filter
audit explain them. Valid runners wait across timestamp granularity and
verify changed-object compilation, not merely a build exit.

Two temporary mutants generate one unused-local warning each:
`charge-free-an` leaves `an` unused, and `pre-exchange-price` leaves
`chargeCost` unused. They compile and fail intended assertions; warnings
are not counted as kills. Approved/restored source builds remain warning-free.
The structural T2/T3 checkpoints have an approved no-mirrored-test/no-mutation
exemption supported by byte-preserving splits and existing full/grind gates.
The isolated redundant post-picker plan-reuse mutation is also exempt:
executeAttackPlan and executeMovePath already reject blocked505. Functional
blocked505 replay/purity remains tested; no fake kill or new test seam is claimed.

### Close-out source, size and ledger audit

The actual stage diff preserves the cost/flow and input/attack split owners.
Measured final lines: movement 205/cost 221/flow 328; input 395/attack 325;
battle_screen 2286, battle_hud 1175, combat 2780. S10-3 is PAID at `f847331`,
S11-4 input/attack portion PAID at `c750b20`. The other three size watches
remain: HUD has a loose render/input-geometry seam; modal/event/report dispatch
and combat gates/firepower/morale/exchange still offer no single forcing seam.
The authoritative ledger records the recheck and exact remaining triggers.

No S7-6 roster-join site changed; battle_screen.cpp has only its modal comment
change, and AI/HUD mutations restored. BattleScreen's owner header is untouched,
so S7-2/S7-9/S9-5 did not fire. There is no new modal/save field. S10-2 still
has two class-resolution homes, S8-7 no third ratio caller, S11-1 no new tail
parameter and S11-2 no third roll loop. Formation-only orders.cpp edits leave
planCharge untouched; S11-3 is **unpaid**. Stage 12 already paid S7-15, S8-1
and S8-6/S8-13; none is proposed again. All other open rows' sites are unchanged.

The required selector/caller and stale-claim scans were inspected in context:
no second selector or obsolete rollback contract remains in touched code.
STATIC PIN (c)/(d) now records completed implementation and explicitly
supersedes the free-approach hypothesis. T8 separately received coordinator
authorization for ai_turn_driver.cpp's comment only, naming shared planAttack
and battle_screen_attack.cpp; executable tokens are unchanged, and no ledger
row matches that file. The owner-header accepted-plan comment remains true
after fresh validation, so it required no edit or owner-header fold.

Task 8 own evidence: `/private/tmp/cwg2-stage13-t8-evidence/INDEX.md`, including
required scans, size/ledger mapping, runtime-source preservation proof and
four foreground RE commands plus whitespace checks. Documentation authoring
and that comment do not require another code build before the two mandatory
independent whole-stage auditors. The pending Task8 checklist above remains
the required audit/root-build/publication workflow; no app was launched and
no PR/CI result is claimed by this checkpoint.
