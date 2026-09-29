# CWG2 Stage 12 — Firepower Context and Morale Ratios: Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Close #22 by implementing the verified firepower cover modes in existing combat callers and correcting both morale-ratio consumers, including the predictor's reversed aggregate direction.

**Architecture:** First fold the existing firepower argument tail into `FirePowerContext` without behavior changes. Keep the shared core and its live/deterministic wrappers; then add explicit cover modes and a narrowly scoped occupant-to-target aggregate. Preserve the distinct morale algorithms and Stage 11 Charge contracts.

**Tech Stack:** C++17, CMake, Catch2/ctest, Python 3 RE validators, original PE/decompilation corpus; SDL2 via sdl2-compat for the existing application.

---

## Approved contract and dispatch gate

Read `docs/superpowers/specs/2026-09-29-cwg2-stage12-firepower-context-design.md`
first. Andy approved approach A, Medium, all design sections, and the written
spec (`16fee55`). Branch `stage12` starts at `main @ 60d9e25`.
1247 green is the reported Stage 11 baseline, not a run performed while
writing this plan.

The required execution is fresh implementer per task, followed by separate
spec-compliance and quality reviewers. The coordinator does not implement.
All tasks touching `combat.cpp` serialize. Do not start a dependent task
until both reviews approve the preceding task's final commit. Fixes return
to the relevant review stage; changes after spec approval that affect
behavior require spec re-review before quality approval.

**Model policy, Andy's explicit decision on 2026-09-29:** use Codex
coordination and available GPT subagents, retaining every other process rule.
The Fable model requirement is retired for the project, not just this stage.
Use a capable implementation model for RE/code and a strong independent
review model; fresh implementers and separate reviews remain mandatory.

## Brief requirements (repeat in every dispatch)

Every brief contains the task's full text, approved spec, base commit, exact
worktree path, permitted file scope, validation commands, and review role.
Every implementer brief quotes VERBATIM all open QUALITY-LEDGER rows for
the files it touches; do not replace the row with its ID or this plan's
summary. Reviewers receive those rows too and check their dispositions.

Every brief includes:

> never delete files you didn't create; Andy's untracked files are inviolate.

> run builds and test suites in the FOREGROUND and wait — never background a run and idle.

Every brief that reads roster offsets additionally includes:

> g_UnitDataTable[i].unk_0x4 + N is ABSOLUTE roster offset N+4 (stat7 = +0x74, stat8 = +0x78, stat9 = +0x7c).

Worktrees build in their OWN build directory with their OWN `_deps`.
Never symlink or reuse another checkout's `engine/build`, `build`, or `_deps`.
A read-only asset path is not a build dependency cache. Preserve all existing
files, including `engine/.cache/`. Do not clean unrelated untracked paths.
When an agent idles "waiting for the run", read its own
`engine/build/Testing/Temporary/LastTest.log` and check the running process;
if complete, nudge it with the result and tell it to continue.

Every code task reports: red/green evidence, actual full-suite count,
mutation result or justified exemption, warning status, grind deltas,
ledger dispositions, and exact commit. Spec reviewers independently check
RE claims against shards/bytes rather than accepting implementer prose.
Quality reviewers check duplication, boundaries, and all triggered folds.

## Workspace, validation, and evidence

Use unique worktrees created from the reviewed integration tip, and detached
reviewer worktrees at the exact commit under review. A task-local
`engine/build` is the standard build path. Set `CWG2_DATA` to the original
checkout's **iso directory**, not its `CWG2DATA` child, when corpus tests
run in a worktree without local assets. `corpus_util.h` defines that contract.
Do not present corpus skips as full local validation.

From the task worktree, run each command in the foreground and await it:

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

Expected: zero build warnings, no failing tests, successful discovery-count
guard and all RE validators green. Notes-only tasks run the RE validators
and diff check; they do not need a new engine build. Trust compiler/ctest,
not the editor's unreliable clangd index. New original-data tests use
`[corpus]` with the existing `corpusDataRoot()`/SKIP convention.

Record baseline and after-change output for these exact CLI cases, using
the task's executable and absolute shared data path:

```sh
./engine/build/cwg2 --data /Users/aaymeloglu/git/cwg2/iso/CWG2DATA --scenario HARDEE1 --grind-unit 2021 --grind-attacks 8 --grind-seed 1
./engine/build/cwg2 --data /Users/aaymeloglu/git/cwg2/iso/CWG2DATA --scenario BULL1 --grind-unit 1000 --grind-attacks 5 --grind-seed 1
```

`1000` is Bonham's Bde, the first on-board Confederate unit chosen by the
BULL1 acceptance test's roster scan in the current corpus. Verify that
identity in Task 2 before recording the baseline. The separate HARDEE1
60-attack acceptance test remains covered by ctest. Grind mode is headless;
do not start interactive play while collecting these artifacts.

Create an isolated baseline worktree at `60d9e25` with its own fresh build
and `_deps`. Baseline evidence may be shared as immutable logs, never as a
reused build. Name artifacts with the commit, scenario, unit, and seed.
Use `diff -u` for before/after output. The fold requires equality; behavior
tasks require a pin-based explanation of every delta.

## File responsibilities and dependency order

| File | Responsibility / tasks |
|---|---|
| `re/notes/combat.md` | T1 caller/constant pin; T3/T4 implementation-status corrections; T6 close-out |
| `re/annotations/functions.d/combat.tsv` | T1 corrections to existing affected rows, if the pin disproves them |
| `re/annotations/globals.d/combat.tsv` | T1 affected constant/global evidence, if correction is needed |
| `engine/src/rules/combat.h` | T2 context/API; T3 cover mode; T4 ratio contract; stale cap-note fix |
| `engine/src/rules/combat.cpp` | T2 mechanical fold; T3 cover/core/live wiring; T4 aggregate/ratio repair |
| `engine/tests/combat_firepower_test.cpp` | T2 caller migration; T3 hand-computed vectors and RNG contract |
| `engine/tests/combat_firepower_context_test.cpp` | T3 focused mode/operand-ownership matrix |
| `engine/tests/combat_ratio_test.cpp` | T4 focused ratio tests |
| `engine/tests/combat_morale_test.cpp` | T3/T4 correction of directly invalidated expectations/comments; measure size |
| `engine/tests/combat_dispatch_test.cpp` | T5 integration coverage and S8-1 fold when touched |
| `engine/tests/charge_test.cpp` | T5 preservation checks and affected fixture corrections |
| `engine/tests/combat_harness_test.cpp`, `engine/tests/corpus_battle_test.cpp`, `engine/tests/attack_grind_test.cpp` | T3–T5 only if pinned behavior invalidates existing expectations; retain unrelated assertions |
| `engine/CMakeLists.txt` | Register new focused test files in the existing cwg2_tests source list |
| `docs/superpowers/QUALITY-LEDGER.md` | T2 S7-15 payment; T6 actual dispositions/new findings |
| This plan and the approved spec | Task status/evidence and narrowly required pin corrections |

T1 → T2 → T3 → T4 → T5 → T6. No independent coding lane is planned.
Do not change `orders.cpp`, movement, AI planning, rendering, or shell input
to compensate for changed combat results. A demonstrated necessary change
outside the table is a scope decision, with its ledger rows supplied before
the implementer touches it.

## Binding API names

Task 2 introduces this exact initial context, preserving old defaults:

```cpp
struct FirePowerContext {
    bool rearAttack = false;
    bool isReturnFire = false;  // selects the 00465830 formula family
    bool twoDefenderStack = false;
    StackTargetChoice stackChoice = StackTargetChoice::kNone;
};
```

Keep existing state/unit/table/map parameters. Replace their current trailing
arguments as follows, using a required context argument rather than a second
positional overload:

```cpp
// attackFirePowerTotal: after `const ScenarioMap& map`
Rng& rng, const FirePowerContext& context
// firePowerDeterministic: after `const ScenarioMap& map`
const FirePowerContext& context
// internal firePowerCore: after `const ScenarioMap& map`
double rngTerm, const FirePowerContext& context
```

Task 3 adds `FirePowerCoverMode` and two trailing context members:

```cpp
enum class FirePowerCoverMode {
    kPreparedOrNatural,  // original mode 0
    kNaturalForMelee,   // original mode 1: Range < 1 and class != 3; otherwise 1.0
};
// Inside FirePowerContext, after stackChoice:
FirePowerCoverMode coverMode = FirePowerCoverMode::kNaturalForMelee;
bool coverRearState = false;  // attack-wide DAT_004ee810, distinct from per-shot rearAttack
```

Production callers set mode explicitly. The default keeps construction
concise in tests of unrelated forward behavior; it is not a caller audit.
Retain the existing name `isReturnFire` during this stage to keep the initial
fold mechanical, with the formula-family comment preventing role confusion.

Task 4's internal helper is named `hexFirePowerAgainst`; its arguments are
the existing state, `int shooterHexId`, `int targetIdx`, then the same
unitTypes/weapons/terrFx/transFx/tileInfo/map inputs and `bool coverRearState`.
It returns an integer
sum. It is not a new public general-purpose fire-estimate API.

T4 adds a final `bool coverRearState = false` to the public declarations of
`retreatCheck`, `predictBreakOutcome`, and `resolveMoraleOutcome`; definitions
receive the same parameter without a default. `resolveMoraleOutcome` forwards
it to `retreatCheck`. `resolveAttack` supplies
`result.dispatch == CombatDispatch::kRearAttack` to its predictor and both
morale calls. Existing standalone callers retain the normal non-rear default.
No `calcAttackNumber` parameter or persistent state changes are needed.

## Task 1: Pin the complete affected cover family (notes only)

**Files:** Modify `re/notes/combat.md`; correct affected existing rows in
`re/annotations/functions.d/combat.tsv` and
`re/annotations/globals.d/combat.tsv` only where evidence warrants it.
Read the approved spec and `re/notes/orders.md` "1b. Charge".

- [ ] Read whole shards for `004654d0`, `00465830`, `00466220`, `00465420`,
  `00464760`, `00463f20`, and `00427900`; read their callers in `0048aba0`,
  `0048c510`, `0048e740`, and `0048dee0`. Enumerate all call sites with `rg`
  across `re/export/decomp`, not just the sites already mentioned here.
- [ ] Add a "Stage 12: firepower cover context (#22)" section containing a
  matrix of address, live/dead status, family, shooter, target, mode, rear
  source, and port counterpart. For the deferred duel block, record the
  boundary but do not implement #11. Verify elided stack arguments from bytes.
  Start with:

```sh
rg -n 'FUN_004654d0|FUN_00465830|FUN_00465420|FUN_00466220|DAT_004ee810' re/export/decomp
objdump -d --x86-asm-syntax=intel --start-address=0x465420 --stop-address=0x4654d0 /Users/aaymeloglu/git/cwg2/gamefiles/WIN95/Cwg2.exe
objdump -d --x86-asm-syntax=intel --start-address=0x466220 --stop-address=0x466350 /Users/aaymeloglu/git/cwg2/gamefiles/WIN95/Cwg2.exe
```

- [ ] Independently verify constant addresses and values. Planning reads
  found: `0x4ea308=0.02`, `0x4ea208=1.0`, `0x4ea1c8=0.1`,
  `0x4ea2f8=1.2`, `0x4ea358=50.0`, `0x4ea330=0.7`, `0x4ea360=1.3`.
  The cover helper multiplies by `0x4ea308` at `0x4662b7/0x466308/0x466326`,
  not `0x4ea1c8`. Derive PE section mapping rather than trusting a fixed
  file offset. Preserve the existing 0.1 in other terms that actually read it.
- [ ] Trace `00427900`'s `DAT_004ee810` writers and lifetime. Establish how
  its value maps to existing port rear state for each affected context;
  do not equate similarly named globals without checking. Verify the
  shooter's terrain and opponent's dug-in operand in the cavalry block.
- [ ] Verify the aggregate's argument order and rounding-before-sum, both
  caller ratios, and zero-denominator branch polarity in raw floating-point
  comparisons. Explicitly correct the older "identical summand" diagnosis.
- [ ] Record confirmed bindings for T3/T4, with address citations. If a
  binding differs from this plan, update the affected code/test prescription
  before dispatching that task; substantive scope changes go to Andy. If a
  required value remains unresolved after shards/bytes/corpus, report that
  exact gap and do not dispatch behavior implementation using a guess.
- [ ] Run the four RE validators and diff check. Obtain independent spec
  review, then quality review of evidence organization and stale claims.
  Commit the actual changed files with explicit adds:

```sh
git add -- re/notes/combat.md
git commit -m 'docs(re): pin firepower cover modes and morale ratio operands (Stage 12 T1)'
```

If annotation rows changed, explicitly add each changed TSV before committing.
No glob adds. No source or binary corpus files are committed.

## Task 2: Fold FirePowerContext without changing behavior

**Files:** Modify `engine/src/rules/combat.h`, `engine/src/rules/combat.cpp`,
`engine/tests/combat_firepower_test.cpp`, and
`docs/superpowers/QUALITY-LEDGER.md`. Ledger rows to quote include S7-15,
S8-7, S10-2, S11-1, and S11-4; inspect the current ledger for all matches.

- [ ] Build/test the isolated `60d9e25` baseline and record both grind outputs.
  Verify BULL1's scanned defender is roster 1000. Build this task's own
  checkout before editing and confirm its starting behavior matches baseline.
- [ ] Add the initial four-field struct above and change all three function
  signatures. Migrate every call returned by:

```sh
rg -n 'attackFirePowerTotal\(|firePowerDeterministic\(|firePowerCore\(' engine/src engine/tests
```

  Replace the live forward call's tail with:

```cpp
map, rng, FirePowerContext{result.rearAttack, false, twoDefenderStack, choice}
```

  Replace the return call's tail with:

```cpp
map, rng, FirePowerContext{false, useReturnFireFormula, false, StackTargetChoice::kNone}
```

  Each deterministic call uses `FirePowerContext{false, false, false,
  StackTargetChoice::kNone}`. In the core bind the old local names from the
  context; leave all arithmetic and branches untouched. Wrappers forward
  `rngTerm`/`1.0` and the context to the same core.
- [ ] Correct only the stale `FUN_00466640` deferred-cap comment at this
  touch of `combat.h`; point to `applyRestDigInCap`. Do not repair formula
  comments or arithmetic prematurely in this structural commit.
- [ ] Compile and run the firepower tests, then the complete suite and both
  grinds. Require unchanged results and counts, with byte-identical grind
  output. No newly invented tests merely mirroring the struct are needed.
  Inspect that the RNG draw is still at the same statement and add a counted
  draw assertion in T3, where numerical behavior actually changes.
- [ ] Mark S7-15 paid with task/commit evidence. If the same commit cannot
  contain its own hash, use the task reference first and record the actual
  hash in T6. Other watch rows remain open unless their triggers fired.
- [ ] Run all gates, commit, then obtain spec-compliance and quality approval
  on the exact commit. This is structural checkpoint A.

```sh
git add -- engine/src/rules/combat.h engine/src/rules/combat.cpp engine/tests/combat_firepower_test.cpp docs/superpowers/QUALITY-LEDGER.md
git commit -m 'refactor(rules): fold FirePowerContext without behavior changes (Stage 12 T2)'
```

## Task 3: Implement cover modes and wire existing combat calls

**Files:** Modify `engine/src/rules/combat.{h,cpp}`,
`engine/tests/combat_firepower_test.cpp`, `engine/CMakeLists.txt`,
`re/notes/combat.md`; create
`engine/tests/combat_firepower_context_test.cpp`. Correct directly affected
existing tests only in the mapped files above, with their ledger rows briefed
first. Quote S7-15's paid status plus open S8-7/S10-2/S11-1/S11-4; quote
S8-6/S8-13 if touching `combat_morale_test.cpp`.

- [ ] Verify T1's bindings and T2 checkpoint approval. Add the mode enum/member
  exactly as above. Register the new test file in the existing
  `add_executable(cwg2_tests ...)` list. Build tests from the established
  `makeUnitTypes`, `makeWeapons`, `makeSet`, `makeUniformMap`,
  `makeUniformTileInfo`, `makeUniformTerrFx`, and `makeUniformTransFx` helpers.
  Start with this complete discriminating test (normal includes from
  `combat_firepower_test.cpp`):

```cpp
TEST_CASE("[RE 00466220] cover modes select prepared versus natural for melee",
          "[stage12][firepower-context]") {
    const auto types = makeUnitTypes();
    const auto weapons = makeWeapons();
    auto a = makeUnit(1000, 0, 0, 0, 9001, 5, 100, 100);
    auto d = makeUnit(2000, 1, 1, 0, 9002, 5, 100, 100);
    a.weaponId = d.weaponId = 501;
    const auto set = makeSet({a, d}, types, weapons);
    auto state = buildBattleState(set);
    state.units[0].supply = 8;
    state.units[0].dugIn = true;
    const auto map = makeUniformMap(3, 3);
    const auto tiles = makeUniformTileInfo();
    const auto terrain = makeUniformTerrFx();
    const auto trans = makeUniformTransFx();
    FirePowerContext context;
    context.coverMode = FirePowerCoverMode::kPreparedOrNatural;
    const double prepared = firePowerDeterministic(
        state, 0, 1, types, weapons, terrain, trans, tiles, map, context);
    context.coverMode = FirePowerCoverMode::kNaturalForMelee;
    const double natural = firePowerDeterministic(
        state, 0, 1, types, weapons, terrain, trans, tiles, map, context);
    // strength=6, base=2.1, weapon=0.5; cover is 1+6*.02 or 1+2*.02.
    CHECK(prepared == Catch::Approx(7.056));
    CHECK(natural == Catch::Approx(6.552));
}
```

- [ ] Run `ctest --test-dir engine/build -R 'cover modes' --output-on-failure`.
  Expect the new numerical checks to fail against the old core. Add cases
  with `coverRearState=true` while `rearAttack=false` (mode 0 becomes natural
  without enabling forward-only effects), Range 1 and >1 (mode 1 becomes
  1.0), class 3/Range 0 (mode 1 becomes 1.0), and unresolved terrain.
  For non-class-1 tests author local TERRFX rows; never widen the shared
  class-1-only fixture and invalidate other tests' intentional missing rows.
- [ ] Add cavalry cases with prepared/natural values that yield different
  clamped multipliers (e.g. prepared=2 and natural=0 give 0.7 versus 1.3).
  Toggle the opponent's dug-in flag separately from the shooter's; test
  mode 0 skips the adjustment, formation 1 skips it, and the HandtoHand
  family omits it. Expected values are handwritten from T1's equation.
- [ ] Implement the main term using the existing terrain resolver, with
  these decisions in the core after class and weapon range are available:

```cpp
const bool modeZero = context.coverMode == FirePowerCoverMode::kPreparedOrNatural;
const bool usePrepared = modeZero && !context.coverRearState && attacker.dugIn;
const bool useCoverTerm = modeZero || (attackerWeaponRange < 1 && attackerClass != 3);
const auto coverSum = terrainEffectSum(
    attacker, unitTypes, map, tileInfo, terrFx, transFx, attacker.hexId,
    usePrepared ? &TerrFxRow::coverPrepared : &TerrFxRow::coverNatural);
const double coverValue = coverSum.resolved ? coverSum.total : 0.0;
const double term2 = useCoverTerm ? 1.0 + coverValue * 0.02 : 1.0;
```

  Move the existing class/range declarations earlier, rather than duplicating
  lookups. Keep multiplication order unchanged. For the separate cavalry
  block, require `!context.isReturnFire`, mode 1, class 5 and formation 0;
  resolve the shooter's terrain using the verified opponent dug-in/rear
  selector, then apply `clamp(1.2 - (cover*50.0 - 50.0)*0.1, 0.7, 1.3)`.
  Reuse terrain lookups where their keys actually match; do not reuse a value
  chosen using the wrong unit's dug-in flag. T1's rear-source verdict controls
  mapping to `context.coverRearState`; do not substitute the existing
  per-shot `rearAttack`. T1 traced CR1 reset and the rear-wrapper write.
- [ ] Wire live forward calls with mode 1; ranged ordinary defender shots
  use mode 0 in the forward formula family; the existing HandtoHand family
  uses fixed mode 1 with no cavalry block. Verify every mapping against T1.
  For BOTH firing directions set `coverRearState` from
  `result.dispatch == CombatDispatch::kRearAttack`; preserve the existing
  return shot's `rearAttack=false` for unrelated effects. Preserve all
  pre-existing non-cover flags and exchange gates. The two
  deterministic ratio call sites explicitly keep mode 1 in this commit;
  their aggregate mode/direction correction is T4, not claimed closed here.
  After rounding the live result, apply the original upper cap with
  `std::min(firePower, 0x26ac)`, not an invented lower clamp. Document the
  valid-data behavior and include a focused cap-boundary test; do not alter
  unrelated input validation to manufacture negative values.
- [ ] Add a counted RNG test proving one live firepower draw in `[0,39]`:

```cpp
class FirePowerCountingRng final : public Rng {
public:
    int calls = 0;
    int roll(int lo, int hi) override {
        CHECK(lo == 0);
        CHECK(hi == 39);
        ++calls;
        return 20;
    }
};
```

  In the same fixture, mode 1 with `rngTerm=1.0` yields rounded firepower 7;
  assert `calls==1`. The deterministic function has no RNG access by API;
  do not claim that serializing an unrelated RNG would test this guarantee.
- [ ] Re-derive affected existing numerical expectations, preserving other
  assertions. Replace false cover coefficient/ownership comments with T1
  citations. Keep predictor-diagnosis correction for T4. Mutate mode selection,
  coefficient, dug-in operand, and cavalry gate individually; each must fail
  its specific test. Restore changes and run affected tests, all gates, and
  both grinds. Explain deltas; do not demand unchanged post-fix grinds.
- [ ] Commit with explicit adds of the listed changed paths, then separate
  spec and quality reviews. Suggested subject:
  `fix(rules): implement pinned firepower cover contexts (Stage 12 T3)`.

## Task 4: Correct hex firepower aggregation and both morale consumers

**Files:** Modify `engine/src/rules/combat.{h,cpp}`,
`engine/tests/combat_morale_test.cpp`, `engine/CMakeLists.txt`,
`re/notes/combat.md`; create `engine/tests/combat_ratio_test.cpp`.
Quote S8-7, S8-6/S8-13, S10-2, S11-1, S11-4 and any newly opened matching rows.

- [ ] Measure `combat_morale_test.cpp` before touching it. Move the existing
  contiguous ratio/predictor test section into the new focused file if needed
  to meet its watch; preserve every assertion and local helper it uses.
  Do not delete a user-owned file. Register the new file in CMake.
- [ ] Add a failing supported-attacker case using the same fixture builders
  as T3: attacker class 1 at hex 0, defender class 1 at hex 1, weapon 501 for
  both, supply 8, no leader, equal elevation; attacker men/origMen=1000,
  stat7/stat8=100, stat9=30; defender men/origMen=50, stat7/stat8=10,
  stat9=30. Check `calcAttackNumber` is below 0.9 before asserting the escape:

```cpp
CHECK(predictBreakOutcome(state, 0, 1, types, weapons, terrain, trans, tiles, map)
      == MoraleOutcome::kStandFast);
```

  Derive both firepower and strength ratios numerically in the test comment
  from `organizationStrength` and T1's formula; do not derive expected ratios
  by calling the new aggregate. The old same-attacker sum gives ratio 1 and
  fails this check. Raise defender strength sufficiently to defeat support
  and assert the original rout-band result; repeat in the retreat band with
  attacker stat9=70. Preserve the low-stat escape and specialist override.
- [ ] Add a two-occupant asymmetric defender hex and an unrelated third hex
  to prove aggregation uses exactly `unitsAt(shooterHexId)`. Include rounded
  contributions near half-integers that distinguish per-unit rounding from
  rounding the total. Exercise mode 0 versus 1 with prepared cover and a
  cavalry occupant; equal infantry fixtures alone cannot catch a lost mode.
- [ ] Add cases at and immediately across firepower ratio 0.5 and support
  ratio 0.75 for both consumers. Choose integer strengths/powers and local
  terrain rows to achieve the exact ratios; document the arithmetic before
  running the implementation. Include positive/zero and zero/zero firepower
  and follow T1's actual x87 branch verdict, not an invented epsilon rule.
  The pin finds `test ah,0x41` admits unordered comparison results: use
  `!(ratio1 > 0.5) && !(ratio2 > 0.75)` for the support predicate, so 0/0
  passes that ratio while positive/0 fails it. Test the other ratio independently
  so it does not mask this behavior. Independent spec review verifies the
  byte-derived predicate before implementation.
- [ ] Introduce the internal helper with this body and the binding signature:

```cpp
int total = 0;
FirePowerContext context;
context.coverMode = FirePowerCoverMode::kPreparedOrNatural;
context.coverRearState = coverRearState;
for (int shooterIdx : state.unitsAt(shooterHexId)) {
    const double fp = firePowerDeterministic(
        state, shooterIdx, targetIdx, unitTypes, weapons,
        terrFx, transFx, tileInfo, map, context);
    total += std::min(roundHalfAway(fp), 0x26ac);
}
return total;
```

  Retain the direct term's mode 1, set its `coverRearState` from the new
  parameter, and use the same upper-only cap on its rounded result.
  Thread that parameter through the three public functions defined in
  "Binding API names" and into the aggregate helper. In `retreatCheck`, aggregate
  `unit.hexId` against `unitIdx` and keep direct/aggregate. In
  `predictBreakOutcome`, aggregate `defender.hexId` against `attackerIdx`
  and keep aggregate/direct. Preserve the distinct threshold policies and
  strength ratios. Do not introduce the S8-7 generic policy fold.
- [ ] Replace the old "ratio structurally >=1" test labels/comments and
  header/notes diagnosis with the verified direction and mode distinctions.
  Re-derive invalidated expectations, retaining low-stat, threshold, override,
  and outcome-consumer assertions. Mutation-check swapped shooter/target,
  mode 1 in aggregate, omitted occupant, and sum-before-round; each must fail
  a targeted test. Restore and rerun affected tests plus all gates/grinds.
- [ ] Commit explicit changed paths, then separate spec and quality reviews.
  Suggested subject: `fix(rules): restore directed morale firepower ratios (Stage 12 T4)`.

## Task 5: Verify combat integration and Charge preservation

**Files:** Modify `engine/tests/combat_dispatch_test.cpp` and
`engine/tests/charge_test.cpp` only where additional coverage or corrected
fixture derivations are needed; use existing focused T3/T4 files for formula
tests. Any affected harness/corpus expectation changes use the mapped files
above. Quote S8-1 and every other matching open ledger row before dispatch.

- [ ] Run the existing dispatch, firepower, ratio, Charge, harness, grind,
  save/load continuation, and AI battle tests before adding cases. Map each
  spec integration requirement to a surviving assertion. Reuse adequate
  coverage rather than adding implementation-mirroring tests.
- [ ] Pay S8-1 on the first touch of `combat_dispatch_test.cpp`: insert a
  "resolveAttack orchestration" sub-banner at the actual transition from
  eligibility cases, or move that block to a focused file while preserving
  assertions and CMake registration. Do not rely on historical line numbers.
- [ ] Fill any uncovered matrix cells using existing `resolveAttack` fixtures:
  ordinary melee forward; ranged ordinary defender shot in mode 0; rear
  forward; HandtoHand-family return; Charge melee/rear. Use different
  Prepared/Natural values so the live wiring, not just the core, is tested.
  Keep existing `AttackOptions` construction and explicit deterministic seeds.
- [ ] For Charge, retain these observable assertions in the applicable cases:

```cpp
CHECK(result.charged);
CHECK(result.chargeCost == expectedCost);
CHECK(state.moralePool[side] == poolBefore - expectedCost);
CHECK(state.units[0].historyStat == historyBefore + rollsUsed);
```

  Bind `expectedCost` to `units[0].men * rollsUsed / 5` before dispatch,
  `poolBefore`/`historyBefore` to the pre-dispatch values, and `side`/`rollsUsed`
  to that fixture. Verify the existing two-supply rejection and both HTHCF
  skip/force cases still have discriminating assertions. Do not replace
  exchange tests with an exact casualty snapshot merely because the math changed.
- [ ] Mutate a live caller's cover mode and the rear HTHCF conjunct separately
  in the task's own worktree, and show the relevant tests fail. Revert only
  those edits, rebuild, and run the affected tests and full suite. Record the
  explicit exemption for purely documentary banners or test-file moves.
- [ ] Compare both grinds and run seeded corpus determinism three times.
  Describe the first changed formula/ratio in each changed trajectory;
  downstream RNG/control-flow divergence is not a reason to loosen checks.
  A formula change requiring a fix goes back to its implementer/reviews.
- [ ] Commit only actual changed paths, then separate spec and quality reviews.
  Suggested subject: `test(rules): verify cover integration and Charge invariants (Stage 12 T5)`.
  If existing tests already prove a requirement, report the exact test instead
  of manufacturing a no-op source change to create a commit.

## Task 6: Final audit, integration evidence, and PR

**Files:** Modify `docs/superpowers/QUALITY-LEDGER.md`, this plan's status
section, and affected Stage 12 status text in `re/notes/combat.md`.
Any code fix found here is a separately reviewed batch with its own brief.

- [ ] A fresh audit agent reviews the full `60d9e25..HEAD` diff against the
  spec and T1 matrix. Check preserved non-cover formulas, multiplication and
  rounding boundaries, mode wiring, direction, zero denominators, Charge
  contracts, no unintended RNG calls, and no weakened unrelated tests.
- [x] Run a zero-warning integration build, full ctest, all four RE gates,
  and both grinds. Record actual counts and corpus availability. Run the
  following foreground determinism loop and compare the six summaries:

```sh
for run in 1 2 3; do
  CWG2_DATA=/Users/aaymeloglu/git/cwg2/iso ./engine/build/cwg2_tests '[corpus]' -r compact || break
done
for run in 1 2 3; do
  CWG2_DATA=/Users/aaymeloglu/git/cwg2/iso ctest --test-dir engine/build -j8 --output-on-failure || break
done
```

  Any failure stops close-out. Catch summaries must have identical assertion
  and case counts; ctest must have identical discovery/pass/skip counts.
  Byte equality of timings is not expected.
- [x] Sweep affected stale explanations (`param_6`, cover coefficient,
  predictor ratio, deferred cap, missing elevation source), verifying each
  marker against current scope before editing. Remeasure the S11-4 files
  and touched morale tests. Record S7-15's actual fold commit, S8-1 if paid,
  and new review findings with evidence; leave unfired watches open.
- [ ] Commit audit documentation with explicit adds and review it. Rebuild
  the top-level play binary in the integration checkout after all reviewed
  changes (`cmake --build build -j8`), without launching the app. If the
  coordinator is still coordination-only, assign this build to the integration
  worker; it owns that checkout/build and never lends it to reviewer worktrees.
- [ ] Present final evidence and any requested play checklist. Launch only
  after Andy says ready, using `./build/cwg2 --data iso/CWG2DATA`. Use the
  calibrated Quartz mapping from the spec. This stage adds no modal; any
  unexpected new modal requires a scope decision, ModalKind routing and a
  pixel render test. Do not invent a mandatory oracle session.
- [ ] Push the reviewed stage branch and create the PR against `main`.
  Write the PR body to a temporary file and use `gh pr create --body-file`.
  Lead with corrected cover behavior and the aggregate direction; include
  validation, grind deltas, limitations, and `Closes #22` only when all
  acceptance criteria are met. No standalone issue comment is authorized
  by this plan. Andy squash-merges; do not merge on his behalf.

## Execution status

- [x] Brainstorm: #22, approach A, Medium.
- [x] Written spec approved after `16fee55`.
- [x] Model arrangement resolved: Codex coordination and available GPT agents;
  project-wide Fable requirement retired by Andy on 2026-09-29.
- [x] T1 pin, spec review, quality review (integrated `90f7ea2`, `6514ab0`,
  `fa65108`; both reviewers approved the final citation/consistency fixes).
- [x] T2 context fold, checkpoint A, both reviews (integrated `444935a`).
- [x] T3 cover modes/live callers, both reviews (integrated `1c96c2d`,
  `005914e`, `df8691b`).
- [x] T4 ratio consumers, both reviews (integrated `63bea15`, `1155b8e`).
- [x] T5 integration/Charge evidence, both reviews (integrated `533d1ee`;
  reviewed task commit `7b9a40c`).
- [x] T6 audit, full validation, final spec/quality reviews, integration
  build, and [PR #34](https://github.com/aaymeloglu/cwg2/pull/34).
  Andy squash-merges; the game has not been launched.

### Evidence recorded during execution

- T6 audit worker reviewed `60d9e25..533d1ee` against the spec and T1
  matrix. The changed core retains the non-cover multiplication chain,
  stack-choice factor before the final round, live one-draw RNG term, and
  deterministic no-draw term; the cover selectors, caller modes, directed
  per-occupant round/upper-cap, rear state, and x87 unordered ratio gates
  match the pin. Charge debit, supply, history, and HTHCF assertions remain
  active; numerical fixture changes retain unrelated checks. The audit
  surfaced an existing melee/rear exchange limitation: the original first
  defender F-mode-0 shot and second attacker H shot are not separate port
  calls. The existing melee/rear port return uses H mode 1. The T1 notes
  matrix now states those boundaries; this stage did not expand exchange
  sequencing. Independent final spec and quality reviewers approved
  `800f865`, including the separate comment-only `6e23475` rear-state
  clarification; integrated as `d21e5d6`/`1039d8f`/`037aeaf`.
- The root integration worker rebuilt `build/cwg2` at `037aeaf` using
  `cmake --build build -j8`: exit 0, no warnings/errors, discovery guard
  1264/1264. Repository status was unchanged, preserving the pre-existing
  untracked `engine/.cache/`. No interactive app launch occurred. The
  reviewed branch was published in PR #34; subsequent plan bookkeeping
  changes no code or tests.
- T6 fresh, isolated network-fetched build: compiler/discovery guard found
  1264 tests and zero warnings. Serial full ctest passed 1264/1264 in
  115.04s, with zero skips. Three serial `[corpus]` runs each passed 89
  cases and 1,271,106 assertions, with assets available and no skips.
  Three foreground `ctest -j8` runs each discovered and passed 1264/1264,
  zero skips (40.78s, 41.38s, 41.20s). RE lint passed, strict coverage
  2403/2403 and promoted coverage 33/33, 36 Python tests passed, and
  `git diff --check` passed. All logs and an index are in this worker's
  `engine/build/stage12-evidence/` directory.
- T6 seeded grinds exit 0 and match T3/T4/T5: HARDEE1 retreats at attack 3,
  first casualties attacker/defender 23/51 versus isolated `60d9e25`
  baseline 26/54; BULL1 completes 5 attacks, first defender casualties
  111 versus baseline 131. The first deltas follow T3's pinned mode-1 cover
  change (melee Natural 1.2 → 1.04; ranged mode 1 factor 1.0); later
  casualty, organization, and RNG-state values consequently diverge. T4's
  ratio correction did not change either fixed-seed grind trace.
- T6 quality sweep: S7-15 paid by `444935a`; S8-6/S8-13 paid by the
  `63bea15` split with `1155b8e` fixture follow-up (morale 2628 → 2433
  lines, ratio file 418); S8-1 paid by the `533d1ee` banner. S11-4 now
  measures battle_screen.cpp 2290, battle_screen_input.cpp 856,
  battle_hud.cpp 1175, combat.cpp 2836 lines. Only combat.cpp changed
  this stage; the input-file arm/attack seam remains the clearest eventual
  split and was not touched. S8-7, S10-2, S11-1, and S11-4 watches remain
  open because their triggers did not fire. No new quality-ledger row was
  warranted by the documentation correction.
- T5 `7b9a40c` passed separate spec and quality reviews and integrated as
  `533d1ee`. Its independent full suite passed 1264/1264, zero skips and
  warnings; three corpus runs matched 89 cases/1,271,106 assertions; RE
  coverage remained 2403/2403 and 33/33, with 36 Python tests. Live
  integration tests cover forward mode 1, ranged defender mode 0, rear
  HandtoHand HTHCF, and rear cover threading. Targeted mutations killed
  regressions in the ranged defender mode, rear HTHCF, and rear cover.
  The original `00464330` pre-fire policy,
  nested counter-battery GH #11, and distinct firepower elevation/support
  terms remain outside Stage 12.
- T4 final `768ee98` passed both reviews; integrated implementation/fix
  as `63bea15`/`1155b8e`. Full suite 1261/1261, no skips/warnings; all RE
  gates pass. Four aggregate mutants were killed. Spec review found two
  old predictor fixtures masked by the now-faithful support escape;
  strengthened fixtures now kill removal of their early-return/override
  gates. Independent review also mutation-checked low-stat/class exclusions.
  Both grinds remain byte-identical to T3. The morale-test split pays
  S8-6/S8-13 (2628 -> 2433 lines; focused ratio file 418); `combat.cpp`
  is 2836 lines. T5 later integrated as `533d1ee`.
- T3 implementation `561e0c5` and review fixes `9286832`/`78bc642` passed
  both reviews at final `78bc642`; integrated as `1c96c2d`/`005914e`/`df8691b`.
  Independent spec validation: 1257/1257, zero skips/warnings, all RE gates
  and matching grinds. The missing independent shooter-dug-in test cell was
  added and mutation-checked; a stale artillery comment was corrected.
  Four planned mutations plus the added shooter-condition mutant failed
  their targeted tests. HARDEE still retreats on attack 3 (first losses
  26/54 -> 23/51); BULL1 completes 5 (first defender loss 131 -> 111).
  The first deltas follow mode-1 cover: melee 1.2 -> 1.04, ranged factor 1.0.
  Charge's rear fixture now uses 3000 attacker men, preserving all 19
  existing assertions. `combat.cpp` is 2860 lines; morale tests untouched.
  T4 is active in `.claude/worktrees/stage12-t4` from `df8691b`.
- T2 context fold `f6baea7` passed independent spec and quality review and
  was integrated as `444935a`. Implementer and spec reviewer each used fresh,
  isolated builds/dependencies: 12/12 focused and 1247/1247 full tests,
  no skips or compiler warnings. Both seeded grinds' stdout/stderr match
  the baseline byte-for-byte. RE lint, strict coverage (2403/2403 and 33/33),
  36 Python tests, and whitespace checks passed. Quality review independently
  checked the mechanical diff and artifacts. S7-15 is paid; other watches
  remain unfired. T3 is active in `.claude/worktrees/stage12-t3` from `444935a`.
- Baseline worker built detached `60d9e25` in
  `.claude/worktrees/stage12-baseline`, with its own build and dependencies.
  Full rerun: 1247/1247 passed, no skips, 103.12 seconds; no warnings in
  configure/build logs. The first run skipped an asset-dependent case;
  read-only `iso`/`gamefiles` links resolved that before the recorded rerun.
- Baseline artifacts live under that worktree's
  `engine/build/stage12-evidence/`: `ctest-complete.log`, `build.log`,
  `configure.log`, and `grind-HARDEE1-unit2021.stdout.log` /
  `grind-BULL1-unit1000.stdout.log` with separate stderr logs. HARDEE1
  retreats at attack 3; BULL1 completes 5 attacks. Both CLI exits were 0.
- T1 pin `06bd230` passed independent spec review: complete caller matrix,
  constants, rear lifetime, aggregate direction, upper-only cap, and x87
  unordered comparisons independently verified. After the nonblocking
  instruction-range citation correction, quality review caught two
  older contradictory passages, corrected in `261ef3f`; spec re-review and
  quality re-review both approved. Integrated as `90f7ea2`/`6514ab0`/`fa65108`.
  The T3/T4 prescriptions above include the independently confirmed corrections.

## Plan self-review

Coverage: spec architecture 1→T2; architecture 2/4→T1/T3;
architecture 3→T4; error behavior→T1/T4; validation→T2–T6;
quality folds→T2/T4/T5/T6; process and environment→brief requirements and T6.
The planned API names are defined above and used consistently. T1 is an
explicit RE gate with concrete artifacts and a correction procedure, not
permission to invent missing values. Its independently reviewed pin controls
behavior tasks. No implementation or tests have been run during plan writing.
