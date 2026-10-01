# CWG2 Stage 14 — Retreat Admission, Terrain LOS and Indirect Fire: Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Close #37 (retreat candidates admitted by the original Flee rule `00415680`, not ordinary Move) and #10 (indirect fire: empty-hex targeting, Yes/No consent, CanSee/Can't See hit roll, scatter, indirect firepower multipliers), and give the port a faithful, reusable terrain line-of-sight module that drives the human Line of Fire option and the AI's LOS sites.

**Architecture:** Lane A adds one pure retreat-admission accessor beside the movement-cost code and swaps only `findRetreatHex`'s admission test. Lane B adds a pure `rules/los.{h,cpp}` (line builder `004337d0`, walk `00433440`/`00433750`, block lookup `00414750`, wrappers `00433350`/`004333f0`), then consumes it from `attackEligibilityFrom` (code `0xc`, preference-gated), the attack-range mark (`00433150`), and the AI planner/driver sites (unconditional). Lane C adds a pure `rules/indirect_fire.{h,cpp}` (roll, scatter, multipliers), threads an `IndirectShot` through `AttackOptions` into `resolveAttack`, and adds one shell click path plus one `ModalKind` for the empty-hex consent. A notes-only T1 pins every open fact and amends this plan before any code task starts.

**Tech Stack:** C++20, CMake, Catch2/ctest, Python 3 RE validators, original PE/decompilation (`re/export/decomp`), shipped game-data corpus (`iso/CWG2DATA`); SDL2 through sdl2-compat.

---

## Approval, evidence boundary, and task dependencies

Read `docs/superpowers/specs/2026-09-30-cwg2-stage14-retreat-los-indirect-design.md`
in full. Andy approved the anchor, size, scope choices and all three design
sections, approved the written spec, and ruled on two plan-drafting findings
(2026-09-30: `00464e50` applies to indirect empty-hex targets only; the
`00436e90` elevation term is document-only). The current spec, with the
plan-drafting corrections folded in, is `4f89e04` on `stage14-burn-down`
(cut from fetched `main @ c8d0482`). The main thread coordinates only; fresh
implementers author every task, with separate spec-compliance THEN quality
review of the exact committed result. Fixes receive re-review before any
dependent work. Available Codex/GPT agents are authorized ([model-policy]).

Evidence already gathered for #37 (read, never edit):
`/private/tmp/cwg2-hq-retreat-investigation/INDEX.md`, `probe.cpp`,
`probe.stdout`, `scenario.cpp`, `scenario.stdout`, `raw-windows.txt`
(1616 lines of original instruction windows, including the complete
`00415680..004158e0` admission routine), `binary-provenance.json`,
`terrain-divergences.json`; issue draft `/private/tmp/cwg2-flee-retreat-issue.md`.

**T1 is both a notes-only evidence task and a mandatory plan-refinement gate.**
The plan author already read the decompilation for every open question and
wrote the most-likely reading below as **provisional prescriptions P-1..P-17**
(section "Verified prescriptions — T1 binding amendment for T2–T7"). Every
downstream code step cites the P-number it depends on. T1 must mark each
P-entry `CONFIRMED` (with raw-byte/corpus evidence) or `REPLACED` (with the
corrected code-level prescription, literal fixture expectations and the
mutation that discriminates it), commit that amendment to this file, and pass
independent spec then quality review. T2–T7 are locked until that amendment is
approved. A task contract below is not permission to pick an unconfirmed
constant, branch order or column during implementation.

Dependencies:

```text
T0 (baseline, c8d0482) ─┐
T1 (pins + amendment) ──┴─> T2 (#37) ─> T2B (Lane D) ─> T3 (LOS core) ─> T4 (Line of Fire + mark)
                            ─> T5 (AI LOS sites) ─> T6 (#10 rules) ─> T7 (#10 shell) ─> T8 (close-out)
```

**Execution is strictly SEQUENTIAL (coordinator decision, 2026-09-30):**
T2 → T2B → T3 → T4 → T5 → T6 → T7 → T8. T0 runs alongside notes-only T1 and
must finish before T2 dispatches. Each task is dispatched only after the
previous task is approved and integrated, and its implementer worktree
branches from that integrated tip of `stage14-burn-down`; no two code tasks
are in flight at once, so there is no rebase step. Each task's grinds are
compared against the outputs of the previous integrated tip (its base);
T8 additionally compares the final tip against the T0 baseline for the
whole-stage picture, attributing every delta to the task that introduced it.

## Dispatch requirements and environment

Every implementer and reviewer receives the approved spec, this task's complete
text, the approved T1 amendment section, exact base commit/worktree, allowed
files, required commands, review role, and VERBATIM matching current open rows
from `docs/superpowers/QUALITY-LEDGER.md`. IDs in this plan are an index, not a
substitute for quoting those rows. Re-read the authoritative ledger at dispatch;
include conditional watches. If scope expands, supply the newly matched rows
before touching the new sites. Documentation-only authors have no matching rows
unless they also edit a listed implementation file.

Every brief includes these three lines verbatim:

> never delete files you didn't create; Andy's untracked files are inviolate.

> run builds and test suites in the FOREGROUND and wait — never background a run and idle.

> g_UnitDataTable[i].unk_0x4 + N is ABSOLUTE roster offset N+4 (stat7 = +0x74, stat8 = +0x78, stat9 = +0x7c).

Process rules (standing, from the spec's Process section):

- The coordinator coordinates only and never implements. A **fresh
  implementer per task**; separate **spec-compliance review THEN quality
  review** for every code batch, each on the **exact committed head**; any fix
  is authored by a fresh scoped implementer and **re-reviewed** by both
  reviewers before dependent work. Codex/GPT subagents are authorized.
- Each worktree has its own build and **independently network-fetched
  `_deps`** (libsmacker and Catch2 FetchContent). Never symlink, copy, clone,
  or point CMake at another worktree's `build` or `build/_deps`. A fetch
  failure is an environment blocker to resolve, never grounds to share a
  dependency cache. Builds/tests run in the foreground and are awaited.
- Explicit-path `git add` only; never a glob, `-A`, or `.`. Never delete files
  the agent did not create. Andy's untracked files (including
  `engine/.cache/`) and every existing worktree/evidence directory are
  preserved; never use blanket clean/reset/remove operations.
- Meaningful regression checks: full suite serial **and** parallel, corpus
  runs, RE lint/coverage/Python validators, and before/after grinds for any
  AI/combat behavior change. Mutation-check every named gate; a mutant that
  fails at an unrelated gate is not a kill.
- **No app launch until Andy says he is ready.** One optional manual play
  session is recommended at the end (new click path, modal, scatter display);
  Quartz calibration per [env-sdl2-compat]. Andy **squash-merges** the PR.

Worktrees: unique `/private/tmp/cwg2-stage14-*` paths. Implementers branch
from the current reviewed integration tip; reviewers use detached worktrees at
the reviewed commit:

```sh
git -C /private/tmp/cwg2-stage14 worktree add -b stage14-t2 /private/tmp/cwg2-stage14-t2 stage14-burn-down
git -C /private/tmp/cwg2-stage14 worktree add --detach /private/tmp/cwg2-stage14-t2-spec <reviewed-commit>
```

Use a fresh suffix if a path is occupied; never remove an existing worktree.
Asset-only links are allowed. In each new worktree, first inspect `iso` and
`gamefiles`; create these only when the destination is absent:

```sh
ln -s /Users/aaymeloglu/git/cwg2/iso iso
ln -s /Users/aaymeloglu/git/cwg2/gamefiles gamefiles
```

Use `/Users/aaymeloglu/git/cwg2/re/export/decomp` and
`/Users/aaymeloglu/git/cwg2/re/export-resources` read-only for ignored shards.
`CWG2_DATA` points at the **iso directory**, not `iso/CWG2DATA`
(`engine/tests/corpus_util.h` adds the latter where needed). No asset skip
counts as successful local acceptance.

If an agent appears to idle waiting for a run, inspect that worktree's
`engine/build/Testing/Temporary/LastTest.log` and its process status, then nudge
it with the numbers. Await foreground completion. Trust compiler/ctest over
clangd. Capture exit status as well as output; never let a logging pipeline
hide a failed command.

Live play (only when Andy says ready) uses `./build/cwg2 --data iso/CWG2DATA`
from the root integration checkout. SDL events use the 640×480 logical
coordinates directly (never divide by window scale or use
`SDL_GetMouseState`); Quartz clicks are `screenX = frame.x + lx*2`,
`screenY = frame.y + 31 + ly*2`.

## Exact shared gates and artifacts

From each task/reviewer worktree, run sequentially in the foreground:

```sh
cmake -S engine -B engine/build
cmake --build engine/build -j8
CWG2_DATA=/Users/aaymeloglu/git/cwg2/iso ctest --test-dir engine/build --output-on-failure
CWG2_DATA=/Users/aaymeloglu/git/cwg2/iso ctest --test-dir engine/build -j8 --output-on-failure
python3 re/scripts/LintAnnotations.py re/annotations
python3 re/scripts/CheckCoverage.py re/functions.txt re/annotations --strict
python3 re/scripts/CheckCoverage.py re/functions-promoted.txt re/annotations --strict
python3 -m unittest discover -s re/scripts -p 'test_*.py'
git diff --check
```

Expected: warning-free build; the POST_BUILD test-discovery-count guard
(`engine/cmake/CheckTestDiscoveryCount.cmake`) succeeds; serial and parallel
suites both pass with the actual count recorded (baseline **1298/1298** at
`c8d0482`; never predict a later count); zero corpus skips; all four RE
commands pass (Stage 13 close: lint OK, strict 2403/2403, promoted 33/33,
Python 36/36 — record actuals). Notes-only T1 runs the four RE commands and
`git diff --check` without building.

Headless grinds (record command, commit, exit code, stdout and stderr
separately, warning/skip counts):

```sh
mkdir -p engine/build/stage14-evidence
C=$(git rev-parse --short HEAD)
./engine/build/cwg2 --data /Users/aaymeloglu/git/cwg2/iso/CWG2DATA --scenario HARDEE1 --grind-unit 2021 --grind-attacks 8 --grind-seed 1 \
  > engine/build/stage14-evidence/$C-HARDEE1-unit2021-seed1.stdout 2> engine/build/stage14-evidence/$C-HARDEE1-unit2021-seed1.stderr; echo "exit=$?"
./engine/build/cwg2 --data /Users/aaymeloglu/git/cwg2/iso/CWG2DATA --scenario BULL1 --grind-unit 1000 --grind-attacks 5 --grind-seed 1 \
  > engine/build/stage14-evidence/$C-BULL1-unit1000-seed1.stdout 2> engine/build/stage14-evidence/$C-BULL1-unit1000-seed1.stderr; echo "exit=$?"
```

AI/combat-log grinds (headless `--screenshot` mode uses rngSeed 1; the combat
log captures every MOV|/ATK|/CHARGE| line the AI seat issues):

```sh
./engine/build/cwg2 --data /Users/aaymeloglu/git/cwg2/iso/CWG2DATA --scenario 3VICKS2 --side 0 --ai-side 1 --ai-ticks 400 \
  --combat-log engine/build/stage14-evidence/$C-3VICKS2-ai1.log --screenshot engine/build/stage14-evidence/$C-3VICKS2-ai1.ppm \
  > engine/build/stage14-evidence/$C-3VICKS2-ai1.stdout 2> engine/build/stage14-evidence/$C-3VICKS2-ai1.stderr; echo "exit=$?"
./engine/build/cwg2 --data /Users/aaymeloglu/git/cwg2/iso/CWG2DATA --scenario BULL1 --side 1 --ai-side 0 --ai-ticks 400 \
  --combat-log engine/build/stage14-evidence/$C-BULL1-ai0.log --screenshot engine/build/stage14-evidence/$C-BULL1-ai0.ppm \
  > engine/build/stage14-evidence/$C-BULL1-ai0.stdout 2> engine/build/stage14-evidence/$C-BULL1-ai0.stderr; echo "exit=$?"
```

T0 confirms these four commands run (exit 0) at `c8d0482`; if a flag
combination is rejected, T0 records the exact working variant and every later
task uses T0's recorded command verbatim. Verify BULL1 unit 1000 is still
Bonham's Bde from the corpus. Compare each checkpoint to the T0 baseline with
`diff -u` on stdout/stderr/log. T3 requires byte-identical outputs. Every other
task requires an **independently pinned explanation for each delta** (P-number
plus the hunk that causes it), never equality forced on new behavior.

Evidence indexes (untracked, never committed):

| Worker | Index |
|---|---|
| T0 baseline | `/private/tmp/cwg2-stage14-baseline/engine/build/stage14-evidence/INDEX.md` |
| T1 author | `/private/tmp/cwg2-stage14-t1-evidence/INDEX.md` (+ `gates.json`, `corpus-check.log`, `raw-pins.txt`) |
| T1 reviewers | `/private/tmp/cwg2-stage14-t1-spec-evidence/`, `/private/tmp/cwg2-stage14-t1-quality-evidence/` |
| Tn implementer (n=2..7) | `/private/tmp/cwg2-stage14-tN/engine/build/stage14-evidence/INDEX.md` (+ `mutation-matrix.md`) |
| Tn spec reviewer | `/private/tmp/cwg2-stage14-tN-spec/engine/build/stage14-evidence/INDEX.md` |
| Tn quality reviewer | `/private/tmp/cwg2-stage14-tN-quality-evidence/REVIEW.txt` |
| T8 close-out | `/private/tmp/cwg2-stage14-t8-evidence/INDEX.md` (+ `pr-body.md`, `issue-body.md`) |

New tests use Catch tags `[stage14][retreat]`, `[stage14][los]`,
`[stage14][line-of-fire]`, `[stage14][ai-los]`, `[stage14][indirect]`,
`[stage14][indirect-screen]`; original-data additions also carry `[corpus]` and
use `cwg2::test::corpusDataRoot()`. Register each new `.cpp` in the existing
`add_executable(cwg2_tests ...)` list (`engine/CMakeLists.txt:104`); new rules
sources go in `add_library(cwg2_rules ...)` (`engine/CMakeLists.txt:38`),
keeping `catch_discover_tests` and its guard. Focused runs (only after the tag
has cases; verify the filter finds them):

```sh
./engine/build/cwg2_tests '[stage14][retreat]'
./engine/build/cwg2_tests '[stage14][los]'
./engine/build/cwg2_tests '[stage14][line-of-fire]'
./engine/build/cwg2_tests '[stage14][ai-los]'
./engine/build/cwg2_tests '[stage14][indirect]'
./engine/build/cwg2_tests '[stage14][indirect-screen]'
CWG2_DATA=/Users/aaymeloglu/git/cwg2/iso ./engine/build/cwg2_tests '[corpus]'
```

Red tests must fail the intended assertion, not compilation, a missing
fixture, a bad filter, or an unrelated eligibility gate. When a red step needs
a new declaration to compile, add the declaration with a stub body that returns
the pre-change behavior first (recorded in the evidence log as the red build),
then implement. Preserve red/green/mutation logs. Each mutation: edit one
site, rebuild (verify the changed object recompiled), run the named filter,
record the failed named assertion, restore, rebuild, rerun green.

## Quality-ledger rows by task (verbatim triggers)

Re-read the ledger at dispatch; the texts below are the trigger column as of
`214a630` and must be quoted in full in each brief whose files they name.

| Row | Files (ledger) | Verbatim trigger | Tasks that can trigger it |
|---|---|---|---|
| S7-2 | `battle_screen.h` | "Move `endgameSmkName` (pure (side, BattleGrade) → filename mapping) out of BattleScreen into `rules/presentation.h` beside `BattleGrade`, per the Task 8 precedent that pure presentation mappings live in rules/." | T7 (new `ModalKind`, open/dismiss declarations) |
| S7-6 | `battle_state.cpp:61-64`, `ai_planner.cpp:52-55`, `combat_log.cpp:7-11`, `map_renderer.cpp:540-541`, `battle_screen.cpp:664-668`, `battle_hud.cpp:791-794`, `battle_restore.cpp:27-31`, `attack_grind.cpp:21-24`+`:47-50` | "Next touch of ANY of these sites: hoist ONE bounds-checked `resolveUnitRecord(const BattleUnit&, const Roster&) -> const UnitRecord*` (or equivalent) accessor and convert all of them — one of the six originally-claimed sites (`map_renderer.cpp`) still indexes `roster.units[rosterIndex]` with no bounds check whatsoever, which is worse than the duplication the fold was meant to fix." | T5 (only if `groupKey` `ai_planner.cpp:52-55` is edited), T7 (only if the arrival-message site `battle_screen.cpp:664-668` is edited). Plan steers clear of both sites; touching either makes the fold mandatory. |
| S7-9 | `battle_screen.h` | "Extract a `BattleScreenTestApi` (or equivalent) consolidation of the dev/test seam region (~260+ lines / ~40 methods and growing)." | T7 (adds `indirectFireModalOpen()`/`indirectFireModal()` seams) |
| S7-22 | `ai_planner.cpp` | "A 4th \"nearest living opposing unit\" loop copy (the first three: `computeObjectiveHex`, the `bestAdjacentAttackHex` lambda, `scoreFriendlyHex`'s FUN_0043aac0 computation — e.g. a redirect-tree port) folds all of them." | T5 (forbidden to add a 4th loop; the LOS filter edits an existing loop only) |
| S8-7 | `combat.cpp` (`retreatCheck`, `predictBreakOutcome`) | "A 3rd caller of the \"well-supported ratio\" shape extracts a shared helper with a direction flag (the two existing sites are verified genuinely distinct — different original functions — so this is not a fold today)." | T2, T4, T6 (watch; no new ratio caller planned) |
| S9-2 | `save_file.{h,cpp}`, `battle_screen.cpp` (`buildSaveGame`), save test fixture + equality helper | "Standing process note, not a one-time fold: every future save-format field addition must touch all SIX non-compiler-enforced points — struct, writer, parser, fixture (at a non-default value), equality helper, and `BattleScreen::buildSaveGame()` population. The sixth was missed once already (T3's hexOrders) and only the fixpoint test catches write-without-parse; everything else fails silently. Stage 9's historystat field and Stage 10's moralePool field both hit all six — keep doing that." | None planned (no save field: `lineOfFire` lives in `prefs.ini`; RNG state is already serialized). Mandatory if any task adds one. |
| S9-5 | `save_file.h` (`SaveGame`), `battle_screen.h` (`BattleScreenRestore`) | "One-line cross-reference comment in either header at next touch, explaining the SaveGame (full disk image) vs BattleScreenRestore (narrowed ctor bundle) split. Also align `corpus_battle_test`'s continuation-equality fixture to set `hexOrders` like its adjacent fixpoint twin does." | T7 (`battle_screen.h` touch) |
| S10-2 | `movement_cost.cpp` (`resolveUnitClass`), `combat.h` (`unitClassOf`) | "Unit-class resolution lives twice across the layering seam (combat.h includes movement.h, so movement_cost.cpp can't call unitClassOf). If a 3rd home appears, hoist ONE accessor into movement.h (the cycle-free shared home, same story as `unitStackOf`)." | T2 (`retreatAdmits` must reuse `resolveUnitClass`, never a third resolver), T3/T6 (use `unitClassOf`/`weaponIntCol` from `combat.h` only in `.cpp` files) |
| S10-5 | `battle_screen.{h,cpp}` | "A BattleScreen modal owner has FOUR non-compiler-enforced touch points (the unique_ptr member, the anyModalOpen()/tick() gate list, handleEvent routing, render()) — Task 12 missed render() and only the owner's playtest caught the frozen screen. Folded into one owner (`ModalKind openModal_` + three widget-typed slots …) …" (status PAID; standing rule: a new modal goes THROUGH the fold and gets a pixel render test) | T7 (new `ModalKind::kIndirectFire`) |
| S11-1 | `combat.{h,cpp}` (`calcAttackNumber`) | "A 3rd trailing defaulted parameter on `calcAttackNumber` (currently `rallyRollBonus = 0`, `ownHexOverride = -1`; 12 params total) folds the tail into a small options struct — same posture as S7-15's `firePowerCore` watch." | T2, T4, T6 (watch; `calcAttackNumber` is not edited; if P-10 requires a mode-4 read for the empty-hex branch, use the existing signature) |
| S11-3 | `orders.cpp` (`planCharge`) | "`const int opponentIdx = occupants[0];` is declared twice in sibling scopes (~:876-897); hoist once above both blocks at the next touch of `planCharge`." | None planned (no `orders.cpp` edit); mandatory if touched |
| S11-4 | `battle_screen.cpp`, `battle_screen_input.cpp`, `battle_hud.cpp`, `combat.cpp` | "None of the four had an existing size watch row before this stage; all four grew from Stage 11's Charge work … `battle_screen.cpp` and `combat.cpp` mix modal/event/order-dispatch and gates/firepower/morale/leader logic respectively closely enough that no clean single seam was identified this pass — recheck at the next stage's close-out audit." (input/attack portion PAID `c750b20`; three watches remain: battle_screen.cpp 2286, battle_hud.cpp 1175, combat.cpp 2780) | T2/T4/T6 (`combat.cpp` growth: new indirect bookkeeping goes in `indirect_fire.cpp`, not `combat.cpp`), T4/T7 (`battle_screen_input.cpp`, `battle_screen.cpp`), T8 re-measure |

Paid rows not re-opened: S7-15 (`FirePowerContext` fold, `444935a`) — T6 adds
one field to that struct, which is exactly the fold's purpose; S8-1, S8-6/S8-13,
S10-3. Quote the full ledger cell text (the S7-6/S10-5/S11-4 cells are longer
than the excerpts above) in every brief.

## File responsibilities and current APIs

| File | Responsibility and task |
|---|---|
| `re/notes/combat.md` | T1 LOS/indirect/ranged-click pins (P-2, P-4..P-7, P-9..P-15); T8 status |
| `re/notes/orders.md` | T1 retreat-admission pin replacing `:2426-2430` "(Unported; note only)"; T8 status |
| `re/notes/ai.md` | T1 AI LOS sites `00437f10`/`00438030`/`00475980`/`0043ae00`, AI path through `00490430` (P-5, P-8, P-16, P-17) |
| `re/annotations/functions.d/{combat,state,sweep}.tsv` | T1 may rename/refine the EXISTING rows for `00433440`, `004337d0`, `00415680`, `00490430`, `00461ed0`, `00475450` only |
| Approved spec, this plan | T1 binding amendment (scope-neutral spec corrections only); T8 evidence/status |
| `engine/src/gamedata/terrfx.h` (`TerrFxRow` :61-165, `TransFxRow` :241-244), `terrfx.cpp` (`parseTerrFx` :34-102, `parseTransFx` :129-152) | T2 adds `TerrFxRow::flee` (col 9 "Flee"); T3 adds `TransFxRow::losBlock` (col 3 "LOS Block?") |
| `engine/src/rules/movement.h` (moveCost doc :93-153, `TerrainModContext`/`terrainEffectSum` :186-248), `movement_cost.cpp` (`terrainEffectSum` :27-111, `moveCost` :146-219) | T2 Flee TMD overlay, `retreatAdmits`, stale Flee disclosures |
| `engine/src/rules/combat.h` (`canAttackHex` :245-264, `attackEligibilityFrom` :337-349, `FirePowerContext` :452-461, `findRetreatHex` :1180-1201, `resolveRetreatOrDestroy` :1203-1239, `AttackResult` :1290-…, `AttackOptions` :1570-1580), `combat.cpp` (`attackGates` :276-294, `canAttackHex` :298-310, `attackEligibilityFrom` :359-394, stack multiplier :753-762, `attackSeverity` Indirect==1 rule :855-859, `findRetreatHex` :1734-1825 with `moveCost` at :1800, trapped comment :1874-1877, `resolveAttack` :1993-…, `canAttackHex` call :2005, eligibility :2054) | T2 retreat admission swap + stale comments; T4 `lineOfFire` (code 0xc); T6 `FirePowerContext::indirectFireMultiplier`, `AttackOptions::indirect`, `AttackResult` indirect fields, `indirectTargetEligibility`, resolveAttack indirect/empty/friendly path |
| `engine/src/rules/los.h`, `los.cpp` (new) | T3 pure LOS module; T4 `attackRangeMark` |
| `engine/src/rules/attack_plan.h`, `attack_plan.cpp` (`planAttack` :8-72) | T4 trailing `bool lineOfFire = false` forwarded to `attackEligibilityFrom` |
| `engine/src/rules/indirect_fire.h`, `indirect_fire.cpp` (new) | T6 weapon accessors, target kind, on-map test, scatter candidates, roll, multipliers, string 407 |
| `engine/src/rules/ai_planner.h` (`findNearbyEnemyUnits` :392-394), `ai_planner.cpp` (`scoreFriendlyHex` ranged branch :686-741, LOS stub :694-731, `kUnpinnedField8` :733) | T5 LOS in fire richness, stale-comment correction, `00438030`/`0043ae00`/`00475980` comment (P-8, P-17: no pre-check) |
| `engine/src/shell/screens/ai_turn_driver.cpp` | not edited (P-17: `00475980` is dead in the original; Andy acknowledged 2026-09-30) |
| `engine/src/rules/movement_cost.cpp` (`terrainEffectSum` :27-37, road probe :173), `movement.h` docs, `gamedata/terrfx.h` (`effectiveTerrFxMask` doc), `ai_planner.cpp` (:670, :776), test fixture builders and fixture sites | T2B Lane D: rules read `MapHex::u2` |
| `engine/src/battle/map_bits.{h,cpp}`, `engine/src/battle/map_renderer.{h,cpp}` | T4 mark-2 overlay (P-13) |
| `engine/src/rules/presentation.{h,cpp}`, `engine/tests/presentation_test.cpp` | T7 zero-defender presentation (P-4) |
| `engine/tests/terrain_u2_test.cpp` (new) | T2B |
| `engine/src/shell/screens/battle_screen_input.h`, `battle_screen_input.cpp` (`recomputeMoveRange` :73-93, `issueMoveOrder` :95-156, `handleMapLeftClick` :323-364), `battle_screen_attack.cpp` (`rejectAttackPlan` :16-22, `finalizeAttack` :45-123, `attackWouldExecute` :125-129, `issueAttackOrder` :167-185, `issueAttackOrderWithChoice` :187-306, `executeAttackPlan` :308-323) | T4 `lineOfFireForRules()`, silent 0xc feedback; T7 indirect click path, pending indirect fire, AI auto-Yes |
| `engine/src/shell/screens/battle_screen.h` (`ModalKind` :757, `openChargeModal`/`onChargeModalDismissed` :785-793, seams :318-338), `battle_screen.cpp` (`presentAttackResult` :831-…, `closeModal` :1205-1240, Charge modal :1467-1497, `handleEvent` modal switch :1786-1810, left-click dispatch :2016-2040) | T7 `ModalKind::kIndirectFire` through the S10-5 fold, zero-defender presentation (P-4) |
| `engine/tests/retreat_admission_test.cpp` (new) | T2 |
| `engine/tests/los_test.cpp` (new) | T3 |
| `engine/tests/line_of_fire_test.cpp` (new) | T4 rules matrix + `attackRangeMark` |
| `engine/tests/map_renderer_test.cpp` | T4 shading render test (existing helpers) |
| `engine/tests/indirect_fire_test.cpp` (new) | T6 |
| `engine/tests/indirect_fire_screen_test.cpp` (new) | T4 shell LoF cases; T7 modal/click/AI cases |
| `engine/tests/ai_planner_test.cpp` | T5 (no `ai_turn_test.cpp` change, P-17) |
| `engine/tests/combat_morale_test.cpp`, `combat_severity_test.cpp`, `battle_screen_test.cpp`, `ai_battle_e2e_test.cpp`, `corpus_battle_test.cpp` | only directly invalidated assertions, each with its P-number explanation |
| `engine/CMakeLists.txt` | T3 `los.cpp`, T6 `indirect_fire.cpp` in `cwg2_rules`; test registration per task |
| `docs/superpowers/QUALITY-LEDGER.md` | T8 dispositions, Stage 14 audit, any new rows |

Existing contracts to compose, not reimplement (verified at `214a630`; spec text current at `4f89e04`):

- `OrderResult{bool ok; std::string reason; bool beepOnly;}` (`movement.h:38-42`).
- `hexAt(const ScenarioMap&, int hexId) -> const MapHex*`, `hexNeighbors(int col, int row) -> std::array<std::pair<int,int>,6>` (index-faithful to `004747e0`, `movement.cpp:123-130`), `hexDistance(int, int)` (`movement.h:61`).
- `terrainEffectSum(const BattleUnit&, const SpreadTable& unitTypes, const ScenarioMap&, const TileInfoTable&, const TerrFxTable&, const TransFxTable&, int hexId, int TerrFxRow::*field, TerrainModContext ctx = {}) -> TerrainEffectSum{total, resolved, allRowsNonZero}`.
- `moveCost(unit, unitTypes, map, tileInfo, terrFx, transFx, fromHexId, toHexId)` returns cost or `kBlockedMoveCost` (99999).
- `effectiveTerrFxMask(const MapHex&, const TileInfoTable&) -> std::optional<uint32_t>`; `TransFxTable::find(uint32_t) -> const TransFxRow*` (exact match).
- `weaponIntCol(const BattleUnit&, const SpreadTable& weapons, const char* header, int fallback)`, `unitClassOf(const BattleUnit&, const SpreadTable&)`, `roundHalfAway(double)` (`combat.h:49-88`).
- `attackEligibilityFrom(state, attackerIdx, fromHexId, mpRemainingAtFrom, targetHexId, unitTypes, weapons, map, tileInfo, terrFx, transFx)` — read-only.
- `planAttack(state, attackerIdx, targetHexId, unitTypes, weapons, map, tileInfo, terrFx, transFx) -> AttackPlanResult{OrderResult result; std::optional<AttackPlan> plan;}`; Range>1 is direct-only.
- `resolveAttack(state, attackerIdx, targetHexId, unitTypes, weapons, terrFx, transFx, tileInfo, map, Rng&, UndoStack*, const AttackOptions& = {})`; `AttackOptions{choice, difficulty, timeOfDayBonus, charge, chargeRolls}`.
- `findRetreatHex(state, unitIdx, awayFromHex, unitTypes, map, tileInfo, terrFx, transFx) -> std::optional<int>`; `resolveMoraleOutcome(state, unitIdx, opponentIdx, awayFromHex, unitTypes, weapons, terrFx, transFx, tileInfo, map, bool coverRearState=false) -> MoraleOutcomeResult{kind, retreatHexId, retreat}`; `MoraleOutcome{kStandFast=0,kRetreat=1,kRout=2}`.
- `stackChoiceRequired(state, attackerIdx, targetHexId, unitTypes, weapons) -> StackChoiceModal`.
- `Rng::roll(int lo, int hi)` inclusive; the port's established `rand() % 100 < p` idiom is `rng.roll(0, 99) < p` (`combat.cpp:93`, the CRT-stream `00466b80` precedent). **The port has no separate CRT stream**: CRT-stream draws land on the screen's combat `rng_` (`battle_screen.h:907`), whose state is already saved.
- `AiMapContext{const ScenarioMap* map; const TileInfoTable* tileInfo; const TerrFxTable* terrFx; const TransFxTable* transFx;}` (`ai_planner.h:184-189`); `AiTurnDriver` holds `weapons_` and `mapCtx_`.
- Shell: `BattleScreenInput::setPrefs(const Prefs*)`; `Prefs::lineOfFire` defaults `true` (`prefs.h:32`); `rejectHint(reason, fallback)` shows a hint and plays `kSoundFxNoSirRow` (AI-gated, `battle_screen_input.cpp:27-46`); `openConfirmModal(ModalKind, std::unique_ptr<ConfirmModal>)`.
- Test fixtures: `cwg2::rules_test::{makeUnitTypes, makeWeapons, makeUniformMap, makeUniformTileInfo, makeUniformTerrFx, makeUniformTransFx, kTerrFxHeader, kTransFxHeader}` (`combat_test_util.h`); `cwg2::test::{Harness, makeBareMap, buildFixtureModel, resolveTestRoster, kWeaponText, kUnitTypeText, kTileInfoText, kTransFxText}` (`battle_screen_test_util.h`); `loadScenarioSet(paths, findScenarioManifestByStem(paths, stem))`, `buildBattleState(set)` (as used by `/private/tmp/cwg2-hq-retreat-investigation/scenario.cpp`).

## Task 0: Independent baseline at `c8d0482`

**Files:** none tracked. **Ledger:** none. Runs concurrently with T1 by a
separate worker.

- [ ] Create `/private/tmp/cwg2-stage14-baseline` detached at `c8d0482`
  (fresh suffix if occupied), add the asset links, build with its own
  network-fetched `_deps`, and run the full shared gates (serial **and**
  parallel ctest), all four RE commands, both seeded grinds and both AI
  combat-log grinds exactly as listed above.

```sh
git -C /private/tmp/cwg2-stage14 worktree add --detach /private/tmp/cwg2-stage14-baseline c8d0482
```

- [ ] Expected: zero warnings, **1298/1298** serial and parallel, zero skips;
  RE gates pass with actual numbers; grinds exit 0 with empty stderr (Stage 13
  recorded HARDEE1/unit2021/seed1 stopped 3/8 on defender retreat and
  BULL1/unit1000/seed1 5/5 — record what this run actually shows). Record the
  four grind artifacts as the comparison inputs for every later task.
- [ ] Write `/private/tmp/cwg2-stage14-baseline/engine/build/stage14-evidence/INDEX.md`
  with commands, exits, counts, Catch assertion totals and artifact paths. No
  commit. A failing baseline stops the stage and goes to Andy.

## Task 1: Notes-only pins and binding plan amendment

**Files:** `re/notes/combat.md`, `re/notes/orders.md`, `re/notes/ai.md`,
existing rows in `re/annotations/functions.d/{combat,state,sweep}.tsv`, this
plan, and scope-neutral corrections to the approved spec. No source, test,
build, or oracle. **Ledger:** no implementation-file matches.

Starting commands (read-only; extend windows to complete function ends):

```sh
D=/Users/aaymeloglu/git/cwg2/re/export/decomp; X=/Users/aaymeloglu/git/cwg2/gamefiles/WIN95/Cwg2.exe
rg -n '00415680|004dca30|0048a490|00499de0|00413d10|004337d0|00433440|00433750|00433350|004333f0|00414750|00433db0|00433f30|00434050|00434150|00434190|004341e0|00475250|00433150|00490430|00490330|00461ed0|00475620|004752d0|00464e50|0048e740|00477660|004161e0|00475450|00437f10|00436e90|00438030|00475980|00478310|0043ae00|004b7a40|004816f0' $D
objdump -d --x86-asm-syntax=intel --start-address=0x415680 --stop-address=0x4158e0 $X
objdump -d --x86-asm-syntax=intel --start-address=0x4337d0 --stop-address=0x434230 $X
objdump -d --x86-asm-syntax=intel --start-address=0x433440 --stop-address=0x4337d0 $X
objdump -d --x86-asm-syntax=intel --start-address=0x475250 --stop-address=0x4752b0 $X
objdump -d --x86-asm-syntax=intel --start-address=0x490430 --stop-address=0x490fd0 $X
objdump -d --x86-asm-syntax=intel --start-address=0x461ed0 --stop-address=0x461fd0 $X
objdump -d --x86-asm-syntax=intel --start-address=0x48e740 --stop-address=0x48f3a0 $X
objdump -d --x86-asm-syntax=intel --start-address=0x4161e0 --stop-address=0x416c10 $X
```

Derive PE VA→file-offset mapping from section headers for every data constant
read (doubles at `4ea3f0`, `4ea4b0..4ea4c8`; the plan author decoded
`4ea3f0=0.5`, `4ea3f8=0.999999999`, `4ea4b0=0.3`, `4ea4b8=0.7`, `4ea4c0=0.4`,
`4ea4c8=0.55` — T1 re-derives independently). Record instruction addresses,
push/register bindings, comparisons and stores rather than trusting decompiler
parameter names or dropped arguments.

Deliverables — each answers one question, names its addresses, and amends the
named P-entry in "Verified prescriptions" below:

- [ ] **Q1 → P-1 (`00415680` remaining guards).** Confirm or replace: Flee
  (`+0x1c`) read when flag≠0 (`4156cd..4156d7`), Move skipped (`4156e5`); the
  seed comes from `state_BuildTerrainEffects` (`00414c40`) and therefore
  includes TMD col 1 (`00414bc0` writes `0050203c`); the naval early-admit
  (`415712..41573d`: class `0xb` and hex `unk_0x6c+0xc == 0x10f447`); the coast
  code at `unk_0x6c+0xc` is MHX **field 12** (`00413d10` case `0xc`, i.e.
  `MapHex::u12`); `00499de0(out,7,code)` digit order (leading digit = centre,
  then sides 0..5); the side-count and adjacent-pair loop (`415780..4157ce`,
  pair only at index≥1, plus the 5/0 wrap at `4157d0..41580c`); naval classes
  `0xb`/`0xc` (`41581c..415830`); the terrain-mod test reads `g_TerrainMods`
  col 1 (`7d05d4 + idx*20`) with **only** a `!= 99999` guard; both branch
  ladders (`415835..4158e0`, read to the function end). State the port bound
  for a `terrModIdx` outside `map.terrainMods` and for an unresolved terrain
  triple (`00414c40` asserts). Verify on the corpus that every `TERRFX.TXT`
  row's Flee parses from header "Flee", that the 60-row divergence count in
  `terrain-divergences.json` equals the rows where `(1<=Move<=19) != (1<=Flee<=19)`,
  and that `3VICKS2` unit 2012 (hex 4411, formation 1) has empty neighbours
  4410/4511/4512/4412 whose `u12` codes and Flee sums make the full P-1
  predicate admit them (record each u12 value).
- [ ] **Q2 → P-2 (empty-hex click precedence).** The spec's "`00475450`
  move-first precedence" names the wrong function: `00475450` is the
  "check leader levels" helper (trace strings `004f0330`/`004f0310`, modal
  `0x67`). Pin the real dispatcher `004161e0` (decomp :216-330,
  `LAB_00416b7a`): empty hex (`004752d0` = 0) and unseen enemy try
  `00475450` + `state_ValidateMoveOrder` first; only when no move command was
  submitted, and only when the selected unit's weapon `+0x90 != 0`, does it
  call `input_HandleAttackClick`; a friendly hex (`004752d0` = 1) never
  attacks. State whether `state_ValidateMoveOrder` plays No_sir on failure
  before the attack path, and whether the port has (or needs) a counterpart
  of the `00475450` leader-level modal in this path (most likely: it is an
  unported pre-existing move-order gate, documented, not added).
- [ ] **Q3 → P-3 (scatter `n == 0`).** `00461ed0` asserts `num_hexes>0`
  (`drlform.c` line `0x2c`) then evaluates `rand() % 0`. Pin
  `util_AssertFail`'s release behavior and whether `n == 0` is reachable for a
  Range≥2 shot that already passed `00490430`'s distance test given the
  narrower `00475620` on-map test (row≤H−2, col≤W−2, odd column row≥1).
- [ ] **Q4 → P-4 (empty final hex).** Pin `0048e740` with
  `g_ComboDefenderCount == 0`: `combat_DrlDoCombatRule(1,…)`/`(2,…)`,
  `FUN_00490290`, which attacker effects still run (dug-in clear by class,
  `FUN_00466870/00466730(attacker,4)` terrain damage, supply −1, fired/MP),
  whether `g_DefendingUnitNum` changes, and what the player sees (the
  `00490430` LAB_00490875 shell animation with sounds 3 then 7; whether any
  after-combat report modal opens for zero defenders).
- [ ] **Q5 → P-5 (AI path through the roll).** Determine whether AI attack
  execution (`ai_DrlExecuteOrder` `00475b00` → `004816f0` etc.) re-enters
  `004161e0`/`00416c10`/`00490430` (thus: Line of Fire `0xc` applies to the
  AI under the shared `DAT_005f3df9`, the roll/scatter draws happen, and
  `00477660` case `0x77` answers 6 = Yes without a draw), and what sets
  `DAT_004f9ef4` on any AI path that bypasses `00490430`.
- [ ] **Q6 → P-6 (rounding `00475250`).** Confirm `fldz; fcomp [esp+4];
  fnstsw; test ah,0x41; jne +; fsub [4ea3f0]; jmp __ftol` / `fadd [4ea3f0]`
  = round half away from zero (≥0 adds 0.5, <0 subtracts 0.5, then `__ftol`
  at `4df1c8` truncates — confirm its control-word handling), and that
  `00433eb0`/`00433ef0` compute `(i*delta)/N` in x87 extended precision so the
  port's exact integer `roundDivHalfAway` is equivalent for map-sized integers.
- [ ] **Q7 → P-7 (line builder, gcd and `00433f30` tie semantics).** Confirm
  from raw bytes: entry layout (`+0` col, `+4` row, `+8` axial, `+0xc` spine,
  `+0x10` skipped), `00434190`/`004341e0` axial↔row conversions with
  `g_MapInfo` = map columns and C truncating division, `00434150` distance,
  the even-N/non-axis entry condition, `00434050` vertex directions, the
  vertex branch (odd i; first column index i−1 when `|dc|<=|da|`; second entry
  axial `a0 + (da*i)/N` truncating), `00433db0` (true gcd via downward search),
  `00433f30` three early-zero rules, and the crossing branch (step `N/(2g)`,
  odd k, two alternatives with the sign/magnitude selectors). Supply literal
  hand-derived golden lines for: the W=10 and W=9 straight-row case in T3,
  one vertical case, one crossing-branch case, and **one forward/reverse pair
  whose intermediate sets differ** (needed for the unit-wrapper sort mutation);
  show the arithmetic.
- [ ] **Q8 → P-8 (`00438030` and `0043ae00` counterparts).** `00438030`'s
  callers are the `ai_DrlRedirect*` family (`00438780`, `00438aa0`,
  `00438640`, `00439780`, `00439cd0`, `0043a000`, `0043a0e0`, `0043a320`) and
  `0043b910`; the port's `findNearbyEnemyUnits` is `00437e60`, not
  `00438030`. Confirm whether the port has any counterpart (most likely: none,
  the redirect tree is unported per `ai_turn_driver.cpp`'s default branch) and
  whether `0043ae00`'s count has a port consumer.
- [ ] **Q9 → P-9 (`00414750` key).** `00414750` bsearches TRANSFX by hex
  `+0xc`, which `00413d10` loads verbatim from MHX field 2 (`MapHex::u2`).
  Run a corpus check over all 213 scenario MHX files that
  `u2 == *effectiveTerrFxMask(hex, tileInfo)`; record mismatches. Confirm row
  stride `0x10` and that `+0xc` is TRANSFX column 3 "LOS Block?"; record how
  the 3 blank cells load (`atoi("") == 0`) and the count of rows with 1 (34
  expected from the shipped file).
- [ ] **Q10 → P-10 (`00464e50` for an empty hex).** Pin
  `combat_DrlCalcAttackNumber(attacker, emptyHex, attackerHex, 4, 0)` and
  `combat_DrlSumTroopsInHex(emptyHex) == 0`: does an empty hex pass (return
  1) or fail (code 2, string 41 "This unit is so beat up…")? Scope is fixed
  by Andy's ruling: the gate applies **only** to indirect empty-hex targets;
  ordinary ranged attacks are unchanged (T8 files the general-case issue).
- [ ] **Q11 → P-11 (`0048e740` forward LOS argument).** Pin the dropped
  second argument of `FUN_00433350(g_ComboAttackerUnit, ?)` at the forward
  multiplier (most likely the final defender hex). The indirect counter-fire
  multipliers (:245-260) sit inside the `DAT_004f9ee4` counter-battery block
  (#11) and are **out of scope** per the spec; record that, and confirm the
  existing ported forward/return rounds need no change.
- [ ] **Q12 → P-12 (friendly-fire bookkeeping).** `DAT_004f9ef8` is set at
  :50-52 when the first defender is on the attacker's side. Map each
  suppressed site — `FUN_00467c80` credit at :170 and :310, the attacker
  roster `+0xd4` counter increment capped at 40 and `g_DefendingUnitNum`
  selection at :465-506 — to its port counterpart (field and line) or record
  "no port counterpart". State whether morale/VP (`comboMoraleAndVp`) is
  suppressed (it is applied via combat rules, not these sites).
- [ ] **Q13 → P-13 (mark 2 readers).** Confirm `00433150`'s per-hex rule and
  identify every reader of hex `+0x6c+0x24` (`004b7a40` shading reads `== 0`);
  does anything distinguish 2 from 1? Identify the UNITTYPE column at `+0x54`
  used when Range<2 (out of scope unless needed).
- [ ] **Q14 → P-14 (indirect vs fish-in-barrel order).** Confirm that the
  indirect roll/scatter (:90-108) precedes the two-occupant `0x69` modal
  (:139-146) and that the modal therefore asks about the **final** hex.
- [ ] **Q15 → P-15 (string 407).** Record the exact bytes of resource string
  407 (`/Users/aaymeloglu/git/cwg2/re/export-resources/string_26.txt:12-15`),
  that `0041a570` loads it into slot `0x1b4` (`DAT_005e1180`), the empty title
  `DAT_004ed22c`, and button table 4 (Yes/No; Yes = 6).
- [ ] **Q16 → P-16 (`00436e90` elevation term).** `ai_planner.cpp:733`'s
  `kUnpinnedField8` is hex `+0x30+8` = `MapHex::elevGrid` (pinned, mhx.md
  field 6). Pin the exact term for the notes. Andy ruled it document-only:
  T5 corrects the comment to name it as map elevation, no AI scoring change;
  T8 files the issue.
- [ ] **Q17 → P-17 (`00475980` placement).** Pin `ai_DrlExecuteOrder`'s
  branch (decomp :195-236) that calls `00475980` and the `00478310` fallback,
  the condition `1 < local_20`, and the port counterpart in
  `AiTurnDriver::dispatchMoveOrAttack` (most likely: skip the direct ranged
  attack and fall through to the existing `tryAdjacentAttack`/`tryRelocate`/
  dig-in chain). Confirm `DAT_005f3168` has no writer (roster unit 0's hex).
- [ ] Correct contradicted notes in place: `orders.md:2426-2430` (the coast
  rule is not "returns 1 for ordinary land hexes" — it refuses water-coded land
  hexes; and it is now ported for retreat), the `combat.md` drllos.c
  "module-seed tag only" line (`:15`), and any `ai.md` claim that
  `+0x30+8` is unpinned. Identify every stale implementation comment for T2–T7
  (`movement.h:107-121,143-146,231-236`, `movement_cost.cpp:104-107`,
  `combat.cpp:1758-1771,1874-1877`, `combat.h:1214-1222`,
  `combat.cpp:855-857` (+0x90 identity now confirmable from the WEAPON column
  order Range/Indirect?/CanSee/Can't See = +0x8c/+0x90/+0x94/+0x98),
  `ai_planner.cpp:699-735`).
- [ ] Write the amendment: for each P-entry, `CONFIRMED` + evidence, or
  `REPLACED` + complete code-level steps, literal fixture expectations, and the
  discriminating mutation. Bind every field/function used by T2–T7 to the
  declarations in this plan or the replacement. A scope-expanding answer
  (anything beyond Andy's rulings on `00464e50`, the elevation term and the
  #11 counter-fire boundary, or P-8 finding a live `00438030` consumer) goes
  to Andy and stops only the affected task.
- [ ] Run the four RE commands and `git diff --check`; save outputs under
  `/private/tmp/cwg2-stage14-t1-evidence/`. Commit exact paths, then obtain
  independent raw-evidence spec review followed by quality review; fixes return
  through both.

```sh
git add -- re/notes/combat.md re/notes/orders.md re/notes/ai.md docs/superpowers/plans/2026-09-30-stage14-retreat-los-indirect.md docs/superpowers/specs/2026-09-30-cwg2-stage14-retreat-los-indirect-design.md
git commit -m 'docs(re): pin Stage 14 retreat admission, LOS and indirect fire' -m 'Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>
Claude-Session: https://claude.ai/code/session_01BtjkshijTBGC624jFrRBqp'
```

Add any changed annotation TSV by its explicit path; never commit decompilation
exports, corpus files, or evidence.

## Verified prescriptions — T1 binding amendment for T2–T7

**Status: T1 AMENDED 2026-09-30 (branch `stage14-t1`); approved by
independent spec-compliance then quality review and integrated as `bb91c6c`
→ `7ae52a7` → `12269ce` (see "Stage 14 close-out (T8)" at the end of this
file).** Every entry is now `CONFIRMED` or
`REPLACED`. Evidence of record: `re/notes/orders.md` "Stage 14 T1:
retreat-candidate admission" and "…empty-hex left-click precedence",
`re/notes/combat.md` "Stage 14 T1 pins", `re/notes/ai.md` "Stage 14 T1: AI
LOS sites"; raw windows and corpus logs in
`/private/tmp/cwg2-stage14-t1-evidence/` (`INDEX.md`, `raw-pins.txt`,
`corpus-check.log`, `u2-vs-mask.log`, `scatter-n0.log`, `los-symmetry.log`,
`callsite-census.log`, emulator `tools/los_ref.py`). Binary sha256
`fefd2c9a…b161`. **T1 fix round (2026-09-30): every REPLACED prescription
below has also been applied in place to the T2–T7 task bodies** (T3 tests,
header and `los.cpp`; T4 fixtures, `attackRangeMark`, mark-2 renderer step,
Files and `git add`; T5 rewritten without `00475980`; T6 fixtures,
`rollIndirectShot`, P-10 gate and tests, P-12 assertion; T7 P-2 tail, P-4
presentation, Files and `git add`), so the task text and this section agree;
this section remains the evidence record, and if a discrepancy is ever found
the REPLACED entry here is authoritative. Lane D (Andy, 2026-09-30) is
Task 2B.

### Cross-cutting replacement X-1 (from P-9): the LOS API has no `TileInfoTable`

The block lookup keys `MapHex::u2`, so every LOS-family function drops the
`tileInfo` parameter, and every T3–T7 call site simply omits that argument:

```cpp
bool losHexBlocks(const MapHex& hex, const TransFxTable& transFx);
bool losHexToHex(int fromHexId, int toHexId, const ScenarioMap& map, const TransFxTable& transFx);
bool losBetweenSorted(int hexA, int hexB, const ScenarioMap& map, const TransFxTable& transFx);
bool losUnitToHex(const BattleState& state, int unitIdx, int targetHexId, const ScenarioMap& map,
                  const TransFxTable& transFx);
AttackRangeMark attackRangeMark(int fromHexId, int hexId, int weaponRange, bool weaponIndirect, bool lineOfFire,
                                const ScenarioMap& map, const TransFxTable& transFx);
IndirectShot rollIndirectShot(const BattleState& state, int attackerIdx, int targetHexId, const SpreadTable& weapons,
                              const ScenarioMap& map, const TransFxTable& transFx, Rng& rng);
```

**Fixture rule (T3, T4, T5, T6, T7):** a blocking hex in an LOS fixture is
made by setting `.u2 = 32768` (the TRANSFX "Tree" key, LOS 1), never by
`tileId = 2`; the TILEINFO "Tree" row is no longer needed for LOS. Applied in
place: T3 `losFixture` (no TILEINFO, `u2 = 1` baseline, `kTreeU2` uses),
T4 `lofFixture`/`makeArtilleryModel`/render tests, T5's richness fixture,
T6 `fx()`; T4/T7's shell `installTrees` writes only the TRANSFX override.

**Post-T2B consequence (binding for T3–T7 fixtures).** T2B makes terrain
values decompose `u2`, so a `u2 = 32768` hex resolves to TERRFX id 4 (Tree),
and `makeUniformTerrFx()`, the shell Harness `kTerrFxText` and
`ai_planner_test.cpp`'s `makeAiMap` TERRFX have **no id-4 row**: on such a
hex `terrainEffectSum` is unresolved (Move blocked; every terrain term reads
0). Rule: an LOS-blocking (`u2 = 32768`) hex is never a unit's hex, a move
path step or destination, an attack target, or a scatter-final hex; a
fixture that needs any of those on a tree adds an id-4 TERRFX row for the
unit's class/formation. Every literal T3–T7 fixture complies (trees at 402,
507, 104, 404, 203 are only intervening LOS hexes). T3–T7 tests are authored
against post-T2B behaviour; T2B's "fix the fixture, not the expectation"
rule governs only tests that existed before T2B.

### P-1 `retreatAdmits` — CONFIRMED

Raw `415680..415953` read to the function end (orders.md Stage 14 T1 pin):
Flee `+0x1c` read only when the flag ≠ 0 (`4156cd`), `1..19` (`4156d0..d7`),
Move skipped (`4156e5`); seed from `00414c40`, whose `00414bc0` push order
(`414db4..414dd9`) adds TMD **col 1** to Flee (`0050203c`) and Move, only for
`0 <= terrModIdx < 0x48`; naval early admit `415712..41573d` (class `0xb`,
hex `+0x78 == 0x10f447`); hex `+0x78` = MHX field 12 (`00413d10` case
`0xc`) = `MapHex::u12`; `00499de0` digit order leading-first; water/pair
loop `415780..4157ce` (pair only `k >= 2`), wrap `4157d0..41580c`; naval
classes `0xb`/`0xc`; mod = `[idx*20 + 0x7d05d4] > 0` guarded only by
`!= 99999`; both ladders exactly as the provisional text. All ten literal
guard vectors re-derived by hand (orders.md). Port bounds as written: index
outside `map.terrainMods` → no mod (corpus: 12,074 modded hexes, 0 out of
table); unresolved Flee triple → refuse (`00414c40` asserts). Corpus: Flee
parses from header "Flee" (col 9) on all 480 data rows; 60 Move/Flee
admission-divergent rows, set-equal to `terrain-divergences.json`;
`3VICKS2` 4410/4511/4512/4412: `u12 = 0` (centre 0, water 0, pair),
`terrModIdx = 99999`, Flee 3 → admitted. T2's code and tests stand as
written. The seed's decomposition key (`effectiveTerrFxMask` in the port,
`MapHex::u2` in the original) is corrected by Task 2B (Lane D, added by Andy
2026-09-30), which `retreatAdmits` inherits through `terrainEffectSum`; the
difference changes no Flee `[1,19]` outcome on shipped data (2,530,100 hex ×
class/formation cases including TMD col 1, 0 differences,
`laned-impact.log`), so T2's code, tests and corpus vectors are unaffected.

### P-2 empty-hex click precedence — REPLACED

`004161e0` (raw `416886..416c07`) clears `state_ValidateMoveOrder`'s
feedback flag (`esi`, its `param_7`) when the selected unit's
`formation == 1` and its weapon `Indirect? != 0` (`416903..416958`), so a
**deployed** indirect battery's failed move is silent (no No_sir, no `0x66`
deploy modal) before the attack path; an undeployed indirect unit keeps the
normal No_sir rejection, and `00490430` then returns code 10 (`formation 0
&& UNITTYPE "Form Change" != 0`), which `00490330` handles silently.
`00475450` is the unported leader-level gate (orders.md), not added.
Friendly-occupied hexes never reach the attack path (unchanged).

`battle_screen_input.h`: `OrderResult issueMoveOrder(int toHexId, bool
silentRejection = false);` — in `issueMoveOrder`, the `!result.ok` branch
calls `rejectHint(...)` only when `!silentRejection`. T7 replaces the
`handleMapLeftClick` empty-hex tail with:

```cpp
    const BattleUnit* sel =
        model_.selectedUnit ? &model_.state.units[size_t(*model_.selectedUnit)] : nullptr;
    const bool indirect = sel && weaponIsIndirect(*sel, weapons_);
    // 004161e0:416903-416958: a deployed indirect unit validates the move with the
    // feedback flag cleared (no No_sir / 0x66 modal), then falls through to the attack.
    const OrderResult moved = issueMoveOrder(hexId, /*silentRejection=*/indirect && sel->formation == 1);
    if (moved.ok || !indirect) return std::nullopt;
    // 00490430:50-53 code 10 (formation 0 && Form Change): 00490330 case 10 is silent.
    if (sel->formation == 0 && unitCanChangeFormation(*sel, unitTypes_)) return std::nullopt;
    return issueIndirectFireOrder(hexId);
```

(`unitCanChangeFormation` is `rules/orders.h:110`.) Added T7 tests: (a) the
"moves first, then asks" case additionally asserts the HUD hint is unchanged
from its pre-click value (no "No, sir" hint for the deployed gun); (b) an
undeployed (`formation = 0`, `mp = 0` so the move cannot succeed) 506 gun
clicking empty 508 opens no modal, issues no attack and consumes no RNG
draw (the No_sir move rejection is expected). Mutations: `silentRejection`
forced false → (a); code-10 guard removed → (b) (the empty-hex branch's
`attackGates` unlimber rejection would then surface).

### P-3 scatter with no candidate — CONFIRMED

`00461ed0` asserts `num_hexes>0` (`drlform.c` 0x2c); release
`util_AssertFail` → `00483a60` Abort/Retry/Ignore MessageBox; Ignore returns
into `rand() % 0` (divide fault). Unreachable: brute force over all 33
shipped map sizes, every on-map attacker/target pair with 1 ≤ distance ≤ R,
R ∈ {5, 6, 8, 10} (all shipped indirect ranges): minimum candidate count 1,
zero cases 0 (`scatter-n0.log`). The port bound (aimed hex stands, no draw)
stays; T6's `scatter draw on n==0` mutation is a recorded exemption (no
reachable corpus input). All five T6 scatter literals re-checked against
`004747e0`/`00475620` and confirmed: `{204,305,306,206,106,105}`,
`{204,305,105}`, `{305,306,206,106,105}`, `{804,806,706,705}`,
`{400,401,302,201}`.

### P-4 empty final hex — REPLACED (presentation half)

Rules half CONFIRMED (`0048e740` with `g_ComboDefenderCount == 0`,
`combat_DrlSetupCombatVariables` sets `g_ComboDefenderUnits[0] = -1`):
`ok = true`, `defenderIdx = -1`, no defender loop, no return fire, no morale
checks; the existing class-gated dug-in clear (classes 3/7/8/9/10 keep),
`applyTerrainStatDamage` attacker role, supply −1 when > 0, `fired`,
`movedThisHalf`, MP 0 and undo cleared exactly as a populated attack
(`0044d2b0` after the wrapper). `g_DefendingUnitNum` is unchanged; the
attacker `+0xd4` counter (+1, cap 40) and the vacuous `FUN_0040c920`
pattern refresh have no port counterpart (not added).

Presentation REPLACED: the original still queues and plays the
**Attacker-fires clip** (`video_QueueCombatClip(attacker, attackerHex, 0)`,
`0048e740:95`, unconditional) and shows **no** Morale/VPs or after-combat
report modal (`00462190` and `0048f7a0` both require
`g_ComboDefenderCount > 0`). T7 therefore also edits
`engine/src/rules/presentation.{h,cpp}`: `CombatPresentationInput` gains
`bool hasDefender = true;  // false: 0048e740 with zero defenders`;
`buildCombatPresentation` begins:

```cpp
    if (!input.hasDefender) {  // 0048e740:95 only; 00462190/0048f7a0 need a defender
        std::vector<PresentationStep> steps;
        if (input.enabled)
            tryAddClip(steps, video, variantRng, input.attackerSide, input.attackerUnitType,
                       VideoAction::kAttackerFires, input.attackerHexTerrain);
        return steps;
    }
```

`buildCombatPresentationInput` sets `hasDefender = result.defenderIdx >= 0`;
`presentAttackResult` for `result.ok && result.defenderIdx < 0` logs the
ATK line, plays the returned steps (no casualty table, no Morale/VPs modal)
and opens nothing else. `finalizeAttack`'s kAttack + kArtyShellImpact
sounds (the `00490430` shell animation, unit sfx 3 then 7) are unchanged.
Literal test (`presentation_test.cpp` or the T7 screen test): with
`hasDefender = false, enabled = true` and a VIDEO table holding the
attacker's Attacker-fires row, the steps are exactly one clip step for
`VideoAction::kAttackerFires`; with `enabled = false`, the steps are empty
(no `kModal`). Mutation: `hasDefender ignored` → the default-Union defender
counter-fire clip and the trailing `kModal` appear.

### P-5 AI path — CONFIRMED (citation corrected)

AI attacks do not synthesize input through `004816f0` (that function only
ORs an order flag into roster `+0xd4+0x18`): `ai_DrlProcessOrderMessage`
(`00476e60:277`) calls `input_HandleAttackClick` (`00416c10`) directly, and
only for a kind-2 (other-side occupied) hex. `00416c10` sends every Range ≥ 2
weapon through `00490430`, so: 0xc applies to the AI under the shared
`DAT_005f3df9`; AI indirect shots roll and scatter (the only setter of
`DAT_004f9ef4` is `00490430`; it travels in the `'A'` command); `00477660`
case 0x77 answers 6 with no draw, but the AI never aims at an empty hex
under Full Visibility, so the auto-Yes branch is reachable only through the
`devIssueAttack` seam. T4/T7 prescriptions stand (AI uses
`lineOfFireForRules()`; the auto-Yes branch is kept as the faithful 0x77
answer and its T7 seam test stays).

### P-6 rounding — CONFIRMED

Raw `475250..475272`: `fldz; fcomp [esp+4]` → `x >= 0` adds `4ea3f0` (0.5,
`000000000000e03f`), `x < 0` subtracts it, then `__ftol` (`4df1c8`: `or ah,
0x0c` = round-toward-zero control word, `fistp`). `00433eb0`/`00433ef0`
= `a + round(i*d/N)` in x87 extended (stored to a double before rounding);
for map-sized ints the quotient is ≥ 1/(2N) from any half-integer, so
`roundDivHalfAway(num, den)` as written is exact.

### P-7 line builder — CONFIRMED, with the asymmetric-pair request REPLACED

Raw `004337d0..00433dad`, `00433f30`, `00433db0`, `00434050/4150/4190/41e0`
match T3's `buildLosLine`, `crossesVertices`, `gcdLike`,
`vertexDirection`, `axialOf`, `rowOf`, `axialDistance` line for line
(combat.md "Stage 14 T1 pins"); the walk and `proportionalVisible` match
`00433440`/`00433750` (raw `433750..4337c8`). The 202→602 and 201→205
goldens are confirmed (W=10 and W=9). Add to T3's `los_test.cpp`:

```cpp
TEST_CASE("Line builder: crossing branch 202->306 (dc=1, da=3, N=4, g=1)", "[stage14][los]") {
    const std::vector<LosLineEntry> expected = {
        {2, 3, false, false}, {3, 5, false, true}, {3, 5, false, false}, {3, 6, false, false},
        {3, 4, false, false}, {2, 4, false, false}};
    for (int width : {10, 9}) {
        INFO("map width=" << width);
        CHECK(buildLosLine(202, 306, width) == expected);
    }
}
```

(W=10: a0 = 6, a1 = 9; i=1 → col 2+round(.25)=2, axial 6+round(.75)=7,
row 7+trunc(-8/2)=3; i=2 → col 3, axial 8, row 8+trunc(-7/2)=5; i=3 → (3,5);
i=4 → (3,6); `00433f30(1,3,1)` same sign, (1+3)/1 even → 1; step 2, k=1,
i=2: entry 2 skipped, push (col idx 2 → 3, axial idx 1 → 7) = (3,4), push
(col idx 1 → 2, axial idx 2 → 8) = (2,4).) Mutation killed: crossing-branch
`sameSign` inverted (→ different alternatives).

**REPLACED: no forward/reverse pair with different intermediate sets
exists.** Exhaustive comparison of the non-skipped entry structure (singles
plus spine pairs, endpoints excluded) for every pair at distance ≤ 20 on
49×64, 90×86 and 25×20 maps (5,488,225 pairs) found 0 differences, no spine
entry ever coincides with an endpoint, and 990,000 random elevation/blocking
walks gave walk(A,B) == walk(B,A) every time (`los-symmetry.log`). Hence:
T3 keeps `losBetweenSorted` (faithful to `00433350`) and the "Unit wrapper"
test's equality check, deletes the "T1 (P-7) adds the literal asymmetric
pair" comment, and records `sort removed from losBetweenSorted` as an
**equivalent mutant** citing this entry; T5's `hex wrapper order swapped`
mutation is likewise a recorded equivalent mutant. T3 also adds the X-1
test that the key is `u2` (see P-9).

### P-8 AI counterparts — CONFIRMED

`00438030` has nine direct call sites, all in the unported `ai_DrlRedirect*`
tree and `0043b910`; `findNearbyEnemyUnits` is `00437e60`. `0043ae00`'s sole
caller `004a7460` (from `004a6f20`) sorts an AI group's member list by
distance to the group destination with LOS-capable ranged units first; the
port's `formGroups` keeps roster order and has no member sort. No live
consumer for either; T5's `ai_planner.h` comment stands (amended per P-17).
No stop-and-ask.

### P-9 block lookup key — REPLACED

`00414750` bsearches TRANSFX (stride 0x10, `+0xc` = col 3 "LOS Block?",
strtok-parsed cols 0..3) by hex `+0xc` (raw `433595..4335a4`), which
`00413d10` case 2 loads verbatim from MHX field 2 = `MapHex::u2`. Corpus:
`u2 != effectiveTerrFxMask` on **126,505 of 615,462** hexes (208 of 213
files): `u2 = 32769` vs port 32768 (126,475 hexes, same LOS value 1) and
`u2 = 33281` (blocks) vs port 33280 (no TRANSFX row → would not block, 30
hexes). TRANSFX: 309 keyed rows, 34 with LOS 1, 0 blank cells (the three
blank lines carry no key); duplicate keys 137/1027 agree. T3 implements:

```cpp
// 00414750(hex+0xc): exact TRANSFX match of MapHex::u2 (MHX field 2, verbatim) --
// NOT effectiveTerrFxMask, which drops the Grass bit on tree hexes (P-9). Unmatched never blocks.
bool losHexBlocks(const MapHex& hex, const TransFxTable& transFx) {
    const TransFxRow* row = transFx.find(uint32_t(hex.u2));
    return row && row->losBlock;
}
```

T3's "Unmatched effective mask does not block" test is replaced in place by
"LOS keys MapHex::u2 (MHX field 2), never the tile-derived mask" (an
unmatched `u2 = 32769` never blocks; a tree overlay tile with `u2` still
Grass does not block; `u2 = 32768` blocks). Because the LOS API takes no
`TileInfoTable`, a tile-derived key cannot be expressed; the remaining
mutation is `unmatched key blocks` → that test's first block. The corpus
"34" and 32768/1 assertions stand.

### P-10 `00464e50` for an empty hex — REPLACED

`00464e50` (raw `464e50..464f6c`) passes iff `combat_DrlCalcAttackNumber(
att, target, attHex, 4, 0) > threshold` (strict: `fcom; test ah,0x41;
jne` fail); threshold 1.2, **1.1** when Range > 1 (`0x3ff199999999999a`) or
class 5 formation 0. On failure `combat_DrlSumTroopsInHex(target) == 0`
returns 0 → `00490430` code 2 → string 41. The attack number ignores the
hex's occupants, so an empty aimed hex passes or fails **on the number**,
not unconditionally. Scope unchanged (Andy): only the indirect empty-hex
branch applies it.

T6 adds to `combat.h` (beside `calcAttackNumber`, whose signature is NOT
changed — S11-1 not triggered):

```cpp
// 00464e50's own read: combat_DrlCalcAttackNumber(unit, targetHex, unit's hex, 4, 0) --
// the same formula as calcAttackNumber, keyed by a HEX (no opponent unit needed).
double calcAttackNumberAtHex(const BattleState& state, int unitIdx, int targetHexId, const SpreadTable& unitTypes,
                             const SpreadTable& weapons, const TerrFxTable& terrFx, const TransFxTable& transFx,
                             const TileInfoTable& tileInfo, const ScenarioMap& map);
```

implemented by moving `calcAttackNumber`'s body into a file-local
`attackNumberCore(state, unitIdx, targetHexId, …, indirectFire,
rallyRollBonus, ownHexOverride)`; `calcAttackNumber` forwards
`state.units[opponentIdx].hexId` and `calcAttackNumberAtHex` forwards
`(targetHexId, false, 0, -1)` — byte-identical results for every existing
caller. `indirectTargetEligibility`'s empty branch replaces its final
`return {true, ""};` with:

```cpp
    // 00490430:64-68 -> 00464e50 (P-10; owner ruling: indirect empty-hex targets only).
    // Range > 1 -> threshold 1.1; an empty hex has no troops, so failing the number is code 2.
    constexpr double kRangedAttackNumberFloor = 1.1;  // 0x3ff199999999999a
    if (!(calcAttackNumberAtHex(state, attackerIdx, aimedHexId, unitTypes, weapons, terrFx, transFx, tileInfo,
                                map) > kRangedAttackNumberFloor))
        return {false, "This unit is so beat up, they wouldn't attack a chicken coop."};  // string 41
    return {true, ""};
```

and the same branch's reach failure becomes `return {false, "",
/*beepOnly=*/true};` (code 0xb → `00490330` default: No_sir only, no
message). T6 test vectors (T6 `fx()`, gun on flat ground, no leader; the
fixture's terrain Morale term for the gun at the target must be 0 — true
for `fx()`: unit type idx 4 is class 7 and `makeUniformTerrFx()` has class-1
rows only, so the term is unresolved → 0; assert the number first with
`Catch::Approx` (`<catch2/catch_approx.hpp>`) so a non-zero term fails as a
precondition):
`gun.stat9 = 69` → `calcAttackNumberAtHex == Approx(1.104)` and empty 205
is eligible; `gun.stat9 = 68` → `Approx(1.088)`, `ok == false`,
`reason == "This unit is so beat up, they wouldn't attack a chicken coop."`;
`gun.stat9 = 68` against an **enemy-occupied** 205 → still eligible (gate
not applied, owner ruling); `gun.stat9 = 74` (1.184) → eligible (kills a
1.2 threshold mutant); empty 208 (distance 6 > Range 5) → `ok == false`,
`beepOnly`, empty reason. Mutations: gate dropped → stat9 68 empty case;
threshold 1.2 → stat9 74 case; gate applied to occupied targets → occupied
case; `>=` for `>` → recorded equivalent (no integer stat9 reaches exactly
1.1 with a zero Morale term).

### P-11 forward multiplier LOS — CONFIRMED

Raw `48eb74..48eb81`: `push [0x519e70]` (`g_ComboDefenderHex`, the final hex
copied from `g_HexBeingAttacked`), `push [0x519e38]` (`g_ComboAttackerUnit`),
`call 00433350` → `losUnitToHex(attacker, finalHex)`; table
`48eb98..48ebed` and constants `4ea4b0/b8/c0/c8` = 0.3/0.7/0.4/0.55
re-derived. The only other LOS call (`48ef70`, defender → attacker hex) is in
the `DAT_004f9ee4` counter-battery block (#11): out of scope; the
return-fire context gets no multiplier.

### P-12 friendly fire — CONFIRMED

`DAT_004f9ef8` (= `g_ComboDefenderUnits[0].side == attacker side`,
`0048e740:50-52`) gates `FUN_00467c80` credit (:170-172), rout credit
(:310-312), rout/retreat attribution (:364-366, :370-372), the attacker
`+0xd4` counter (:482-484), an extra defender `FUN_00467c80` (:465-467) and
the `g_DefendingUnitNum` selection (:506-508). **No port counterpart exists
for any of them** (`00467c80` → `00467a60` org-blended `historyStat` writer
is unported for every attack; roster `+0xd4` is unported; the port has no
persistent designated target), so nothing is skipped. The one ported
consumer is `00462190`'s `param_1`: `comboMoraleAndVp(…,
attackerDefenderSameSide)` already receives `attacker.side ==
primaryDefender.side`, which becomes **true** on friendly fire —
suppressing the attacker pool/VP write unless the attacker delta is
negative. T6's friendly-fire test adds (replacing the "T1 (P-12) adds one
literal assertion" comment): capture `const int poolBefore =
f.state.moralePool[0];` before resolving, then `CHECK(r.friendlyFire);
CHECK(f.state.moralePool[0] - poolBefore == r.defenderMoraleChange +
std::min(r.attackerMoraleChange, 0));` (both units are side 0). T6 also
corrects the now-stale "always false / an attack only ever targets an
enemy-occupied hex" text at `combat.h:621-640` and `combat.cpp:2750-2757`.
Mutation: same-side flag forced false → the pool assertion (whenever the
fixture's attacker delta is positive; T6 records the literal deltas).

### P-13 mark 2 — REPLACED

`00433150` (callers `input_SelectUnit` ×2, menu command) marks within-range
hexes: Line of Fire off → 1; on → `00433350(unit, hex)`; a 0 with weapon
`Indirect? != 0` becomes 2. Only `004b7a40` reads it, and it **does**
distinguish 2: on its artillery/naval branch mark 0 draws the shade tile,
mark 1 draws nothing, mark 2 draws `DAT_005a8da0` — MAPBITS.LBM rect
(70, 420, 70, 60) (`00443dd0:232`), the cell right of
`g_MoveRangeUnreachableTile` (0, 420). The rules-level `attackRangeMark` and
T4's 0xc gate stand. T4 adds the distinct overlay within the port's existing
planner-accepted posture:

- `battle/map_bits.{h,cpp}`: `std::optional<CellRef>
  attackRangeIndirectBlind() const;` returning `gridCell(sheet_.get(), 1, 7,
  HexGeometry::kCellW, HexGeometry::kCellH)` (cite `00443dd0:232`).
- `battle/map_renderer.{h,cpp}`: `renderUnits` gains a LAST defaulted
  parameter (existing defaulted parameters keep their order):
  `const std::unordered_set<int>* indirectBlindHexes = nullptr`. A
  hex in `attackableHexes` that is also in `indirectBlindHexes` draws
  `attackRangeIndirectBlind()` where it would otherwise be left unshaded.
- `BattleScreenInput::recomputeMoveRange`: alongside the attackable set,
  collect `indirectBlind_` = planner-accepted targets for which the selected
  unit's weapon is indirect and `attackRangeMark(unitHex, target, range,
  true, lineOfFireForRules(), map, transFx) == AttackRangeMark::kIndirectBlind`;
  `BattleScreen` passes it to `renderUnits`.
- `map_renderer_test.cpp` second case: same layout as T4 Step 5 with weapon
  506 (indirect; copy `line_of_fire_test.cpp`'s `weaponsWithIndirect()` row
  locally, gun `weaponIdx = 3`), the tree (`u2 = 32768`) at 104, the
  renderer fed `attackable` plus the `indirectBlind` set computed the same way
  as `recomputeMoveRange`, sheet pixel
  `mapBitsSheet.pixels[424 * 640 + 74] = 11` (inside cell (1,7)); with
  `lineOfFire = true` the target hex pixel `(p.x + 4, p.y + 4)` reads 11;
  with `lineOfFire = false` (mark 1) it reads 0. Mutation: mark 2 treated as
  mark 1 → reads 0 with LoF on.

`map_renderer.cpp` is touched at the shade-draw site only (S7-6's
`:540-541` resolveUnitRecord site must not be touched).

### P-14 roll before fish-in-barrel — CONFIRMED

`00490430` roll/scatter (`4906fc..490789`, decompile :90-108) precedes the
`0x69` modal (:139-146, `LAB_00490bc9`), which tests `unitOccupancy == 2`
on the post-scatter `local_1c/local_20`. T7's "fish-in-barrel on aimed hex"
mutation is killed with: aimed 205 holding one enemy, 106 holding two enemy
units, blocking tree `u2 = 32768` at 203, first draw a miss (≥ 60, Can't
See) and second draw index 4 → final 106 (candidates from 202:
`{204,305,306,206,106,105}`); assert the pending stack choice targets 106
and that answering it resolves against 106 without a third draw. T7 may
inject the shot at the input layer (`PendingStackChoiceAttack::indirectShot`)
rather than search for a seed.

### P-15 string 407 — CONFIRMED

RT_STRING block 26, lang 1033, id 407, 151 UTF-16 code units, LF line
breaks, fourth line with one leading space — byte-identical to the provisional
text; `0041a570:471` `FUN_0041cb10(0x197, 0x1b4)` →
`g_ResourceStringCache[0x1b4]` = `DAT_005e1180`; modal
`FUN_00483e50(0x77, 3, 4, DAT_004ed22c = "", text)`, Yes = 6.

### P-16 elevation term — CONFIRMED (owner ruling, document-only)

`00436e90` score `= ((elevGrid(candidateHex) + richness*5)*2 +
Prepared)*5 + Morale*defensiveMoraleWeight + Natural*6 + 5/(dist+1)`
(+ `100/nearest` for 2 < nearest < 7); the "unpinned" term is the candidate
hex's `MapHex::elevGrid` (hex `+0x38`, mhx.md field 6). T5's
`kElevationTermUnported = 0` rename and comment stand; no scoring change.

### P-17 `00475980` — REPLACED: dead code, nothing to port

`00475980`'s two call sites (`0x475ef0` in `ai_DrlExecuteOrder`, `0x478475`
in `00478310`, itself called only from `0x475f04`) both sit in
`ai_DrlExecuteOrder`'s `local_4c == 6 || == 7` branch (`475e36..475f52`),
but `local_4c` is the action copied at `475c4c..475c50`, after the entry test
`475b6f..475ba0` has already sent actions 6/7/9/10 to `ai_DrlRedirectOrder`
and returned (`476730..476740`); nothing between writes 6 or 7. The
pre-check (and its unit-0 quirk — `DAT_005f3168` is BSS and never stored) is
unreachable. T5 therefore **does not** add `aiRangedOrderPrecheck`, does not
change `ai_turn_driver.cpp`, and drops the "00475980 pre-check…" test and the
`ai_turn_test.cpp` case; T5's files shrink to `ai_planner.h`,
`ai_planner.cpp`, `ai_planner_test.cpp`. The `ai_planner.h` comment beside
`findNearbyEnemyUnits` becomes:

```cpp
// 00438030 (ranged target list) and 0043ae00 (group-ordering count): no port
// counterpart -- their callers (the ai_DrlRedirect* tree; 004a7460's group member
// sort) are unported (P-8). 00475980/00478310 are dead in the original: their only
// call sites sit in ai_DrlExecuteOrder's action 6/7 branch, which its own entry test
// already diverts to ai_DrlRedirectOrder (P-17, re/notes/ai.md Stage 14 T1).
```

T5 mutations drop the three pre-check rows (applied in place). **Andy
acknowledged 2026-09-30: dead in the original; not ported**; the spec's AI
table row says so.

### Stale implementation comments T2–T7 must correct (identified by T1)

| Site | Stale claim | Owner task |
|---|---|---|
| `movement.h:107-121` | `00415680` coast/water gate "DISCLOSED, not ported … digit semantics were not traced" | T2 (now traced; ported for retreat only, movement still unported) |
| `movement.h:143-146` | "findRetreatHex uses ordinary Move" Flee disclosure | T2 |
| `movement.h:231-236` | TMD col 1 → Flee "NOT ported: TerrFxRow has no flee member" | T2 |
| `movement_cost.cpp:104-107` | same Flee overlay disclosure | T2 |
| `combat.cpp:1758-1771` | `fromHex`/moveCost rationale in `findRetreatHex` | T2 (deleted with the swap) |
| `combat.cpp:1874-1877`, `combat.h:1214-1222` | destroyed-vs-surrendered selector "OPEN"/always "destroyed" (resolved Stage 8, combat.tsv `00498be0`) | T2 |
| `combat.cpp:855-857` | `+0x90` "plausible but NOT independently confirmed" | T6 (confirmed: `00406960` case 0x12) |
| `combat.h:621-640`, `combat.cpp:2750-2757` | same-side flag "always false" | T6 (P-12) |
| `ai_planner.cpp:699-735` | LOS "always-true" approximation and "UNPINNED" `+0x30+8` | T5 (P-16) |
| `battle_screen_input.cpp:131-146` (`issueMoveOrder`) | ranged formation-1 modal "DEFERRED" note | T7 may add one line: the indirect empty-hex path suppresses it (P-2); the modal itself stays unported |

### Decision-affecting findings for the coordinator (not decided by T1)

1. **Terrain-mask divergence — RESOLVED by owner ruling 2026-09-30: added
   to Stage 14 as Task 2B (Lane D).** The original's terrain seed
   (`00414c40`) decomposes `MapHex::u2`; the port decomposes
   `effectiveTerrFxMask`, which drops the Grass row on 126,505 corpus hexes.
2. **P-17 — RESOLVED: Andy acknowledged 2026-09-30** (dead in the original;
   not ported).
3. **P-13 adds a renderer overlay to T4** (the spec's "distinct mark 2").
4. **New issue candidates for T8:** the unported `00467c80`/`00467a60`
   org-blended `historyStat` writer (every attack); the original shows
   No_sir only (no message) for ranged code 0xb, unlike the port's existing
   "no chance … at this range" modal for ordinary ranged attacks (only the
   new empty-hex path is made faithful here).

## Task 2: Lane A — #37 Flee retreat-candidate admission

**Dispatch gate:** T1 approved (P-1) and T0 complete. Worktree
`/private/tmp/cwg2-stage14-t2`, branched from the integrated `stage14-burn-down`
tip (first code task of the sequential chain). **Files:** modify `engine/src/gamedata/terrfx.h`
(`TerrFxRow` :80-88 region), `engine/src/gamedata/terrfx.cpp` (:43-44,
:78-80), `engine/src/rules/movement.h` (moveCost doc :107-121 and :143-146,
`TerrainModContext` doc :231-236, new declaration after `terrainEffectSum`
:245-248), `engine/src/rules/movement_cost.cpp` (:89-109 overlay, new
function after `terrainAllRowsNonZero` :113), `engine/src/rules/combat.cpp`
(`findRetreatHex` :1758-1801, trapped comment :1874-1877),
`engine/src/rules/combat.h` (:1214-1222 comment only); create
`engine/tests/retreat_admission_test.cpp`; `engine/CMakeLists.txt` (test
list). Directly invalidated cases only in `combat_morale_test.cpp`,
`combat_severity_test.cpp`, `combat_harness_test.cpp`, `movement_zoc_test.cpp`.
**Ledger:** S10-2, S11-4 (combat.cpp size), S8-7 and S11-1 (combat.{h,cpp}
watches; not triggered unless those functions change).

- [ ] **Step 1: Write the failing tests.** Create
  `engine/tests/retreat_admission_test.cpp`:

```cpp
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <filesystem>
#include <string>
#include <vector>

#include "combat_test_util.h"
#include "corpus_util.h"
#include "gamedata/gamedata_paths.h"
#include "rules/combat.h"
#include "rules/movement.h"

using namespace cwg2;
using namespace cwg2::rules_test;

namespace {
// {id, class, formation, Move, Flee}; every other numeric column 0, Rest 1.
TerrFxTable fleeTerrain(const std::vector<std::array<int, 5>>& rows) {
    std::string tsv = kTerrFxHeader;
    for (const auto& r : rows) {
        std::vector<std::string> cells(29, "0");
        cells[0] = std::to_string(r[0]);
        cells[1] = "T";
        cells[2] = std::to_string(r[1]);
        cells[3] = std::to_string(r[2]);
        cells[4] = "T";
        cells[6] = std::to_string(r[3]);  // Move
        cells[9] = std::to_string(r[4]);  // Flee
        cells[11] = "1";                  // Rest
        cells[27] = "T";
        cells[28] = "T";
        for (size_t i = 0; i < cells.size(); ++i) tsv += (i ? "\t" : "") + cells[i];
        tsv += "\r\n";
    }
    return parseTerrFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TERRFX.TXT");
}

MapHex& hexRef(ScenarioMap& m, int id) {
    return m.hexes[size_t(id / 100) * size_t(m.info.ysize) + size_t(id % 100)];
}

SpreadTable typesWithNaval() {
    SpreadTable t = makeUnitTypes();           // idx 2 = 9003 class 4 (HQ)
    t.rows.push_back({"9011", "5", "11", "0"}); // idx 6 = naval class 11
    return t;
}

BattleUnit unitOf(int typeIdx, int formation, int hexId, int side) {
    BattleUnit u;
    u.rosterIndex = side;
    u.side = side;
    u.hexId = hexId;
    u.unitTypeIdx = typeIdx;
    u.formation = formation;
    u.men = u.origMen = 100;
    u.supply = 6;
    return u;
}
}  // namespace

TEST_CASE("Deployed HQ on Move0/Flee3 Grass retreats instead of being trapped", "[stage14][retreat]") {
    const SpreadTable types = makeUnitTypes();
    const ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tiles = makeUniformTileInfo();
    const TransFxTable trans = makeUniformTransFx();
    const TerrFxTable terrain = fleeTerrain({{1, 4, 0, 3, 3}, {1, 4, 1, 0, 3}, {1, 1, 0, 3, 3}, {1, 1, 1, 3, 3}});
    for (int formation : {0, 1}) {
        INFO("HQ formation=" << formation);
        BattleState state;
        state.addUnit(unitOf(/*HQ*/ 2, formation, 202, 1));
        state.addUnit(unitOf(/*infantry*/ 0, 1, 302, 0));
        CHECK(findRetreatHex(state, 0, 302, types, map, tiles, terrain, trans) == std::optional<int>{203});
    }
}

TEST_CASE("Flee admission ignores Move in both directions", "[stage14][retreat]") {
    const SpreadTable types = makeUnitTypes();
    const ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tiles = makeUniformTileInfo();
    const TransFxTable trans = makeUniformTransFx();
    const BattleUnit hq = unitOf(2, 1, 202, 1);
    CHECK(retreatAdmits(hq, types, map, tiles, fleeTerrain({{1, 4, 1, 0, 3}}), trans, 203));
    CHECK_FALSE(retreatAdmits(hq, types, map, tiles, fleeTerrain({{1, 4, 1, 5, 0}}), trans, 203));
}

TEST_CASE("Flee thresholds 0/1/19/20 with and without TMD column 1", "[stage14][retreat]") {
    const SpreadTable types = makeUnitTypes();
    const TileInfoTable tiles = makeUniformTileInfo();
    const TransFxTable trans = makeUniformTransFx();
    const BattleUnit hq = unitOf(2, 1, 202, 1);
    for (const auto& [flee, tmd, admit] : std::vector<std::tuple<int, int, bool>>{
             {0, 0, false}, {1, 0, true}, {19, 0, true}, {20, 0, false},
             {0, 1, true}, {19, 1, false}, {20, -1, true}, {1, -1, false}}) {
        INFO("Flee=" << flee << " TMD col1=" << tmd);
        ScenarioMap map = makeUniformMap(5, 5);
        map.terrainMods = {TerrainMod{{0, tmd, 0, 0, 0}}};
        hexRef(map, 203).terrModIdx = 0;
        CHECK(retreatAdmits(hq, types, map, tiles, fleeTerrain({{1, 4, 1, 0, flee}}), trans, 203) == admit);
    }
}

TEST_CASE("00415680 coast-code and terrain-mod guards, land and naval", "[stage14][retreat]") {
    const SpreadTable types = typesWithNaval();
    const TileInfoTable tiles = makeUniformTileInfo();
    const TransFxTable trans = makeUniformTransFx();
    const TerrFxTable terrain = fleeTerrain({{1, 4, 1, 0, 3}, {1, 11, 0, 0, 3}});
    const BattleUnit land = unitOf(2, 1, 202, 1);
    const BattleUnit naval = unitOf(6, 0, 202, 1);
    for (const auto& [code, admit] : std::vector<std::pair<int, bool>>{
             {0, true}, {1111111, false}, {101011, true}, {111100, false},
             {11110, false}, {1101010, false}, {1000000, true}}) {
        INFO("land u12=" << code);
        ScenarioMap map = makeUniformMap(5, 5);
        hexRef(map, 203).u12 = code;
        CHECK(retreatAdmits(land, types, map, tiles, terrain, trans, 203) == admit);
    }
    {
        ScenarioMap map = makeUniformMap(5, 5);
        hexRef(map, 203).u12 = 1111111;
        map.terrainMods = {TerrainMod{{0, 2, 0, 0, 0}}};
        hexRef(map, 203).terrModIdx = 0;  // Flee 3+2 = 5, land mod overrides water
        CHECK(retreatAdmits(land, types, map, tiles, terrain, trans, 203));
        CHECK_FALSE(retreatAdmits(naval, types, map, tiles, terrain, trans, 203));
    }
    for (const auto& [code, admit] : std::vector<std::pair<int, bool>>{{1111111, true}, {0, false}}) {
        INFO("naval u12=" << code);
        ScenarioMap map = makeUniformMap(5, 5);
        hexRef(map, 203).u12 = code;
        CHECK(retreatAdmits(naval, types, map, tiles, terrain, trans, 203) == admit);
    }
}

TEST_CASE("A genuinely surrounded unit is still destroyed", "[stage14][retreat]") {
    const SpreadTable types = makeUnitTypes();
    ScenarioMap map = makeUniformMap(5, 5);
    for (auto& hex : map.hexes) hex.tileId = -1;  // unresolved terrain: refused
    hexRef(map, 202).tileId = 1;
    hexRef(map, 302).tileId = 1;
    const TileInfoTable tiles = makeUniformTileInfo();
    const TransFxTable trans = makeUniformTransFx();
    const TerrFxTable terrain = fleeTerrain({{1, 4, 1, 0, 3}, {1, 1, 1, 3, 3}});
    BattleState state;
    state.addUnit(unitOf(2, 1, 202, 1));
    state.addUnit(unitOf(0, 1, 302, 0));
    const RetreatResolution r = resolveRetreatOrDestroy(state, 0, 302, MoraleOutcome::kRetreat, types, map,
                                                        tiles, terrain, trans);
    CHECK(r.destroyed);
    CHECK_FALSE(r.retreated);
    CHECK(state.units[0].men == 0);
}

TEST_CASE("Shipped HQ 2001/550 deployed on open Grass retreats, not surrenders",
          "[corpus][stage14][retreat]") {
    const auto root = test::corpusDataRoot();
    if (!std::filesystem::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const auto types = loadSpreadTable(paths.spreadDir() / "UNITTYPE.TXT");
    const auto weapons = loadSpreadTable(paths.spreadDir() / "WEAPON.TXT");
    const auto terrain = loadTerrFx(paths.spreadDir() / "TERRFX.TXT");
    const auto trans = makeUniformTransFx();
    const auto tiles = makeUniformTileInfo();
    const auto map = makeUniformMap(5, 5);
    const auto row = [](const SpreadTable& t, int id) {
        for (size_t i = 0; i < t.rows.size(); ++i)
            if (cellIntAt(t, int(i), 0, -1) == id) return int(i);
        return -1;
    };
    REQUIRE(terrain.find(1, 4, 1));
    CHECK(terrain.find(1, 4, 1)->move == 0);
    CHECK(terrain.find(1, 4, 1)->flee == 3);
    for (int formation : {0, 1}) {
        INFO("formation=" << formation);
        BattleState state;
        BattleUnit hq;
        hq.rosterIndex = 0; hq.hexId = 202; hq.side = 1;
        hq.unitTypeIdx = row(types, 2001); hq.weaponIdx = row(weapons, 550);
        hq.men = hq.origMen = 100; hq.stat7 = hq.stat8 = hq.stat9 = 90; hq.supply = 6; hq.formation = formation;
        REQUIRE(hq.unitTypeIdx >= 0); REQUIRE(hq.weaponIdx >= 0);
        state.addUnit(hq);
        BattleUnit a = hq;
        a.rosterIndex = 1; a.hexId = 302; a.side = 0;
        a.unitTypeIdx = row(types, 1001); a.weaponIdx = row(weapons, 101);
        a.men = a.origMen = 1000; a.formation = 1;
        state.addUnit(a);
        CHECK(retreatCheck(state, 0, 1, types, weapons, terrain, trans, tiles, map) == MoraleOutcome::kRetreat);
        const MoraleOutcomeResult out = resolveMoraleOutcome(state, 0, 1, 302, types, weapons, terrain, trans, tiles, map);
        CHECK(out.retreat.retreated);
        CHECK_FALSE(out.retreat.destroyed);
        CHECK(out.retreat.destinationHexId == 203);
        CHECK(state.units[0].men == 100);
    }
}

TEST_CASE("3VICKS2 McPherson 2012 empty neighbours admit retreat", "[corpus][stage14][retreat]") {
    const auto root = test::corpusDataRoot();
    if (!std::filesystem::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const auto types = loadSpreadTable(paths.spreadDir() / "UNITTYPE.TXT");
    const auto tiles = loadTileInfo(paths.spreadDir() / "TILEINFO.TXT");
    const auto terrain = loadTerrFx(paths.spreadDir() / "TERRFX.TXT");
    const auto trans = loadTransFx(paths.spreadDir() / "TRANSFX.TXT");
    const ScenarioSet set = loadScenarioSet(paths, findScenarioManifestByStem(paths, "3VICKS2"));
    const BattleState state = buildBattleState(set);
    int idx = -1;
    for (size_t i = 0; i < state.units.size(); ++i)
        if (set.roster.units[size_t(state.units[i].rosterIndex)].id == 2012) idx = int(i);
    REQUIRE(idx >= 0);
    const BattleUnit& hq = state.units[size_t(idx)];
    REQUIRE(hq.hexId == 4411);
    REQUIRE(hq.formation == 1);
    for (int hex : {4410, 4511, 4512, 4412}) {
        INFO("neighbour=" << hex);
        CHECK(state.unitsAt(hex).empty());
        CHECK(moveCost(hq, types, set.map, tiles, terrain, trans, hq.hexId, hex) == kBlockedMoveCost);
        CHECK(retreatAdmits(hq, types, set.map, tiles, terrain, trans, hex));
    }
}

TEST_CASE("Every shipped TERRFX row: admission follows Flee, 60 rows diverge from Move",
          "[corpus][stage14][retreat]") {
    const auto root = test::corpusDataRoot();
    if (!std::filesystem::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const auto terrain = loadTerrFx(paths.spreadDir() / "TERRFX.TXT");
    const auto trans = loadTransFx(paths.spreadDir() / "TRANSFX.TXT");
    // One synthetic tile per TERRFX id: its TerrFx mask is the first TRANSFX value whose Index is that id.
    std::string tileTsv = "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
                          "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n";
    std::map<int, int> tileForId;
    for (const TransFxRow& t : trans.rows) {
        if (t.index <= 0 || tileForId.count(t.index)) continue;
        tileForId[t.index] = 100 + t.index;
        tileTsv += std::to_string(100 + t.index) + "\t" + std::to_string(t.rawValue) +
                   "\tT\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n";
    }
    const auto tiles = parseTileInfo(reinterpret_cast<const uint8_t*>(tileTsv.data()), tileTsv.size(), "TILEINFO.TXT");
    SpreadTable types;
    types.header = {"ID", "class"};
    for (int c = 0; c <= 12; ++c) types.rows.push_back({std::to_string(9100 + c), std::to_string(c)});
    int divergent = 0;
    for (const TerrFxRow& r : terrain.rows) {
        if (!tileForId.count(r.id) || terrain.find(r.id, r.unitClass, r.formation) != &r) continue;
        ScenarioMap map = makeUniformMap(3, 3);
        for (auto& h : map.hexes) { h.tileId = tileForId[r.id]; h.terrModIdx = 99999; }
        BattleUnit u;
        u.unitTypeIdx = r.unitClass;  // row index == class in the synthetic table
        u.formation = r.formation;
        INFO("id=" << r.id << " class=" << r.unitClass << " formation=" << r.formation << " Flee=" << r.flee);
        const bool fleeOk = r.flee >= 1 && r.flee <= 19;
        if (fleeOk != (r.move >= 1 && r.move <= 19)) ++divergent;
        if (r.unitClass == 11 || r.unitClass == 12) continue;  // naval rows need a water coast code (P-1)
        CHECK(retreatAdmits(u, types, map, tiles, terrain, trans, 101) == fleeOk);
    }
    CHECK(divergent == 60);  // terrain-divergences.json, T1-confirmed predicate (P-1)
}
```

  Add `#include <map>` and `#include <tuple>`. Add the declaration (stub
  returning the old answer so the red build compiles) to `movement.h` and the
  `flee` member to `TerrFxRow`, register the file, build and run:

```sh
cmake --build engine/build -j8
./engine/build/cwg2_tests '[stage14][retreat]'
```

  Expected red: the HQ formation-1 case reports `findRetreatHex == nullopt`
  (not 203); "ignores Move" fails both directions; the threshold rows with TMD
  fail; the corpus HQ formation-1 case reports `retreated == false`,
  `destroyed == true`, `men == 0` (the probe's exact output).

- [ ] **Step 2: Implement.** `terrfx.h` after `int attack = 0;`:

```cpp
    // col 9 "Flee" (+0x1c). 00415680 reads this slot instead of Move when the
    // retreat search calls it with flag 1 (0048a490 -> 004dca30 -> 00415680,
    // raw 004156cd..004156e5; Stage 14 #37).
    int flee = 0;
```

  `terrfx.cpp`: `const int fleeCol = findColumn(t, "Flee");` beside
  `attackCol`, and `row.flee = cellIntAt(t, int(r), fleeCol, 0);` beside
  `row.attack`. `movement_cost.cpp` overlay (replacing the `:104-107`
  disclosure):

```cpp
            } else if (field == &TerrFxRow::flee) {
                out.total += row[1];  // 00414bc0: _DAT_0050203c += col1, unconditional
```

  `movement.h`, after `terrainEffectSum`:

```cpp
// Retreat-candidate terrain admission, FUN_00415680 called with flag 1 by the
// live retreat search (0048a490 -> 004dca30). Pure: Flee (+0x1c, plus .TMD
// col 1) must lie in [1,19]; Move is never read. Then the routine's naval and
// coast-code guards on MapHex::u12 (MHX field 12, hex +0x6c+0xc) and the .TMD
// land override, in original order (re/notes/orders.md Stage 14 pin, P-1).
// Unresolved terrain refuses. Occupancy/stacking stay findRetreatHex's job.
bool retreatAdmits(const BattleUnit& unit, const SpreadTable& unitTypes, const ScenarioMap& map,
                   const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx,
                   int hexId);
```

  `movement_cost.cpp` (add `#include <array>`), after `terrainAllRowsNonZero`:

```cpp
namespace {
// FUN_00499de0(out, 7, code): seven decimal digits, most significant first.
std::array<int, 7> coastDigits(int code) {
    static constexpr int kPow10[7] = {1000000, 100000, 10000, 1000, 100, 10, 1};
    std::array<int, 7> d{};
    for (size_t i = 0; i < d.size(); ++i) d[i] = (code / kPow10[i]) % 10;
    return d;
}
}  // namespace

bool retreatAdmits(const BattleUnit& unit, const SpreadTable& unitTypes, const ScenarioMap& map,
                   const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx,
                   int hexId) {
    const MapHex* hex = hexAt(map, hexId);
    if (!hex) return false;
    const TerrainEffectSum flee =
        terrainEffectSum(unit, unitTypes, map, tileInfo, terrFx, transFx, hexId, &TerrFxRow::flee);
    if (!flee.resolved || flee.total < 1 || flee.total > 19) return false;  // 004156cd..004156d7

    const int unitClass = resolveUnitClass(unit, unitTypes);
    constexpr int kAllWaterCode = 1111111;  // 0x10f447, 415730
    if (unitClass == 11 && hex->u12 == kAllWaterCode) return true;

    const std::array<int, 7> d = coastDigits(hex->u12);
    const int centre = d[0];
    const bool binaryCentre = centre == 0 || centre == 1;
    int water = 0;
    bool pair = false;
    for (size_t k = 1; k < d.size(); ++k) {
        if (d[k] == 1) ++water;
        if (k > 1 && binaryCentre && d[k] == centre && d[k - 1] == centre) pair = true;
    }
    if (!pair && binaryCentre && d[6] == centre && d[1] == centre) pair = true;  // 4157d0..41580c wrap

    const bool mod = hex->terrModIdx != 99999 && hex->terrModIdx >= 0 &&
                     size_t(hex->terrModIdx) < map.terrainMods.size() &&
                     map.terrainMods[size_t(hex->terrModIdx)].raw.size() > 1 &&
                     map.terrainMods[size_t(hex->terrModIdx)].raw[1] > 0;
    if (unitClass == 11 || unitClass == 12) {
        if (mod) return false;
        if (centre == 0 && water < 5 && !pair) return false;
        if (centre == 1 && water > 2) return true;
        if (centre == 1 && water > 1 && !pair) return true;
        return water > 3;
    }
    if (mod) return true;
    if (centre == 1 && water > 1 && !pair) return false;
    if (centre == 0 && water < 4) return true;
    if (centre == 0 && water < 5 && !pair) return true;
    return water < 3;
}
```

  `combat.cpp` `findRetreatHex`: delete `const int fromHex = …` and its
  Stage 10 comment block (`:1758-1771`) and replace `:1800-1801` with:

```cpp
            // #37: [RE 0048a490 -> 004dca30 -> 00415680(flag 1)] candidate terrain
            // admission is the Flee rule, never ordinary Move/road/climb cost.
            const bool passable = retreatAdmits(unit, unitTypes, map, tileInfo, terrFx, transFx, nhex);
```

  Search order, rings, facing skip, visited set, occupancy/stacking gate and
  fallback stay byte-identical. Rewrite the trapped comment (`:1874-1877`) and
  `combat.h:1214-1222`: the destroyed-vs-surrendered presentation selector is
  resolved (adjacency `004748a0`, `battle_screen.cpp` trapped-notice block);
  this rules layer tallies `losses.eliminated`. Rewrite `movement.h:107-121`
  (coast gate now ported for retreat admission only; `moveCost` still does not
  apply it — bounded, documented), `:143-146` (retreat admission reads Flee via
  `retreatAdmits`; the Flee road/Contig treatment of movement **execution**,
  `00414e30`/`0045c1e0` useFlee, stays unported) and `:231-236` (TMD Flee
  overlay ported).

- [ ] **Step 3: Green.** Rerun `[stage14][retreat]`, then the corpus filter
  and full gates. Update only directly invalidated existing assertions (a case
  that relied on Move 0 trapping a retreating unit) with a P-1 comment; never
  weaken an assertion to pass.
- [ ] **Step 4: Mutations** (each must fail the named test):
  `Move substituted for Flee` (`&TerrFxRow::move` in `retreatAdmits`) →
  "Flee admission ignores Move in both directions"; `TMD Flee term dropped` →
  "Flee thresholds…" row `{0,1,true}`; `lower bound <=0` (`flee.total < 0`) →
  row `{0,0,false}`; `upper bound <=20` (`flee.total > 20`) → row
  `{20,0,false}`; `wrap pair dropped` → coast row `11110`; `naval early-admit
  dropped` → naval `1111111`; `land mod ignored` → TMD override case;
  `fromHex moveCost restored in findRetreatHex` → HQ formation-1 case.
- [ ] **Step 5: Grinds and evidence.** Run all grinds; explain every delta by
  P-1 (expected: retreat destinations can change where Move and Flee differ;
  HARDEE1 "stopped on defender retreat" lines must be re-explained, not
  assumed). Commit:

```sh
git add -- engine/src/gamedata/terrfx.h engine/src/gamedata/terrfx.cpp engine/src/rules/movement.h engine/src/rules/movement_cost.cpp engine/src/rules/combat.cpp engine/src/rules/combat.h engine/tests/retreat_admission_test.cpp engine/CMakeLists.txt
git commit -m 'fix(rules): admit retreat candidates by the original Flee rule (#37)' -m 'Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>
Claude-Session: https://claude.ai/code/session_01BtjkshijTBGC624jFrRBqp'
```

  Stage any directly invalidated test file by its explicit path. Spec review
  then quality review on that exact commit.

## Task 2B: Lane D — terrain-value decomposition from `MapHex::u2`

**Added to Stage 14 by Andy, 2026-09-30** (T1 decision item 1). **Dispatch
gate:** T1 fix round approved (Lane D pin) and T2 approved and integrated.
Worktree `/private/tmp/cwg2-stage14-t2b`, branched from the integrated T2 tip
of `stage14-burn-down`. T3 dispatches only after T2B is integrated. Grinds
compare against the integrated T2 tip's outputs.

**Defect (pin: `re/notes/orders.md` "Stage 14 T1 fix round: terrain-value
decomposition from u2 (Lane D)", evidence
`/private/tmp/cwg2-stage14-t1-evidence/laned-impact.log`).** The original's
seed builder `state_BuildTerrainEffects` (`00414c40`) decomposes hex `+0xc`
= `MapHex::u2` (raw `414cc6 mov eax,[edx+0xc]` → `call 004147a0`); every
other original terrain-word reader also reads `+0xc` (road-following
`00415200` `param_1[3]`, AI `00437190`, `00436c90`, `00437750`, `00437a70`,
LOS `00414750`). The port's `terrainEffectSum` decomposes
`effectiveTerrFxMask(hex, tileInfo)` instead, which on the shipped corpus
drops the Grass bit on **126,505 of 615,462 hexes in 208 of 213 maps**
(`u2 = 32769` Grass|Tree vs port 32768 Tree, 126,475 hexes; `u2 = 33281`
Grass|Major Road|Tree vs port 33280, 30 hexes). The original sums the Grass
row into every such tree hex, e.g. class 1 formation 0: Move 3 → 6, Form
1 → 4, Flee 2 → 5, Natural 2 → 1, O-Defend 0 → 8, H-Defend −2 → 12; class
10 formation 0 Move 0 → 5 (admits ordinary movement on 126,465 tree hexes
the port blocks); class 9 formation 0 Move 0 → 99 (still blocked).
Retreat admission (T2) is unchanged on shipped data: 2,530,100 hex ×
class/formation cases including each hex's own TMD col 1, 0 differences.

**Files:** modify `engine/src/rules/movement_cost.cpp` (`terrainEffectSum`
:27-37 mask source; `moveCost` road probe :173), `engine/src/rules/movement.h`
(`terrainEffectSum` doc :204-210 "effectiveTerrFxMask ->" wording; moveCost
doc step 3 :114-121 "first bit present in D's effectiveTerrFxMask"),
`engine/src/gamedata/terrfx.h` (`effectiveTerrFxMask` doc :205-219: no longer
the rules owner — HUD thumbnail proxy only), `engine/src/rules/ai_planner.cpp`
(`hexHasNeighborStructure` :670, `scoreEngineerHex` :776), test fixture
builders `engine/tests/combat_test_util.h` (`makeUniformMap` :78-93),
`engine/tests/battle_screen_test_util.h` (`makeBareMap` :139-150),
`engine/tests/rules_test_util.h` (:171), T2's
`engine/tests/retreat_admission_test.cpp`, and every existing test fixture
site that assigns `tileId`/`list3` (listed in Step 2); create
`engine/tests/terrain_u2_test.cpp`; `engine/CMakeLists.txt` (test list).
`battle_hud.cpp`'s terrain thumbnail keeps `effectiveTerrFxMask` (presentation
proxy; the Grass bit has the lowest priority there, so no visible change).
**Ledger (verbatim, `docs/superpowers/QUALITY-LEDGER.md`):**

- S10-2 (`movement_cost.cpp` (`resolveUnitClass`), `combat.h`
  (`unitClassOf`)): "Unit-class resolution lives twice across the layering
  seam (combat.h includes movement.h, so movement_cost.cpp can't call
  unitClassOf). If a 3rd home appears, hoist ONE accessor into movement.h
  (the cycle-free shared home, same story as `unitStackOf`)." — watch: T2B
  adds no class resolver.
- S7-22 (`ai_planner.cpp`): "A 4th "nearest living opposing unit" loop copy
  (the first three: `computeObjectiveHex`, the `bestAdjacentAttackHex`
  lambda, `scoreFriendlyHex`'s FUN_0043aac0 computation — e.g. a
  redirect-tree port) folds all of them." — watch: T2B edits two mask reads
  only.
- S7-6 only if `ai_planner.cpp:52-55` (`groupKey`) is touched — it must not
  be.

No save field (hexes are reloaded from `.MHX`; `u2` is already parsed by
`map.cpp:19`), no rendering change, no new data.

- [ ] **Step 1: Failing tests.** Create `engine/tests/terrain_u2_test.cpp`:

```cpp
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>

#include "combat_test_util.h"
#include "corpus_util.h"
#include "gamedata/gamedata_paths.h"
#include "rules/ai_planner.h"
#include "rules/movement.h"

using namespace cwg2;
using namespace cwg2::rules_test;

namespace {
// Grass (id 1) Move 2 / Flee 3, Tree (id 4) Move 3 / Flee 2, class 1 both formations.
TerrFxTable grassTreeTerrFx() {
    std::string tsv = kTerrFxHeader;
    for (const auto& [id, move, flee] : {std::tuple{1, 2, 3}, std::tuple{4, 3, 2}}) {
        for (int formation : {0, 1}) {
            std::vector<std::string> c(29, "0");
            c[0] = std::to_string(id); c[1] = "T"; c[2] = "1"; c[3] = std::to_string(formation); c[4] = "T";
            c[6] = std::to_string(move); c[9] = std::to_string(flee); c[11] = "1"; c[27] = "T"; c[28] = "T";
            for (size_t i = 0; i < c.size(); ++i) tsv += (i ? "\t" : "") + c[i];
            tsv += "\r\n";
        }
    }
    return parseTerrFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TERRFX.TXT");
}
// Shipped TRANSFX shape: 1 -> Index 1, 32768 -> Index 4, 32769 (Grass/Tree) -> Index 0 (decompose).
TransFxTable grassTreeTransFx() {
    const std::string tsv = kTransFxHeader + "1\t1\t0\t0\tGrass\t\t\r\n" + "32768\t4\t1\t1\tTree\t\t\r\n" +
                            "32769\t0\t1\t1\tGrass/Tree\t\t\r\n";
    return parseTransFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TRANSFX.TXT");
}
// TILEINFO: tile 1 = Grass (1), tile 2 = Tree (32768) -- the tile-derived mask the port used to read.
TileInfoTable grassTreeTiles() {
    const std::string tsv =
        "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
        "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n"
        "1\t1\tGrass\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n"
        "2\t32768\tTree\t0\t1\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n";
    return parseTileInfo(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TILEINFO.TXT");
}
BattleUnit infantry(int hexId) {
    BattleUnit u;
    u.hexId = hexId; u.unitTypeIdx = 0; u.formation = 0;  // makeUnitTypes row 0: 9001, class 1
    return u;
}
MapHex& hexRef(ScenarioMap& m, int id) {
    return m.hexes[size_t(id / 100) * size_t(m.info.ysize) + size_t(id % 100)];
}
}  // namespace

TEST_CASE("terrainEffectSum decomposes MapHex::u2, not the tile-derived mask (Lane D)", "[stage14][terrain-u2]") {
    const SpreadTable types = makeUnitTypes();
    const TerrFxTable terrain = grassTreeTerrFx();
    const TransFxTable trans = grassTreeTransFx();
    const TileInfoTable tiles = grassTreeTiles();
    ScenarioMap map = makeUniformMap(5, 5);
    hexRef(map, 203).tileId = 2;      // tree tile: effectiveTerrFxMask = 32768 (Tree only)
    hexRef(map, 203).u2 = 32769;      // the original's word: Grass|Tree -> TRANSFX Index 0 -> Grass + Tree
    const BattleUnit u = infantry(202);
    const TerrainEffectSum move = terrainEffectSum(u, types, map, tiles, terrain, trans, 203, &TerrFxRow::move);
    REQUIRE(move.resolved);
    CHECK(move.total == 5);  // Grass 2 + Tree 3 (the port read 3)
    CHECK(terrainEffectSum(u, types, map, tiles, terrain, trans, 203, &TerrFxRow::flee).total == 5);  // 3 + 2
    CHECK(moveCost(u, types, map, tiles, terrain, trans, 202, 203) == 5);
    hexRef(map, 204).u2 = 32768;      // grass TILE but the word says Tree -> Tree only
    CHECK(terrainEffectSum(u, types, map, tiles, terrain, trans, 204, &TerrFxRow::move).total == 3);  // port read 2
    hexRef(map, 204).u2 = 0;          // no word -> nothing resolves (original: all-zero seed, blocked)
    CHECK_FALSE(terrainEffectSum(u, types, map, tiles, terrain, trans, 204, &TerrFxRow::move).resolved);
    CHECK(moveCost(u, types, map, tiles, terrain, trans, 203, 204) == kBlockedMoveCost);
}

TEST_CASE("Retreat admission is unchanged by the u2 decomposition on a tree hex", "[stage14][terrain-u2]") {
    const SpreadTable types = makeUnitTypes();
    ScenarioMap map = makeUniformMap(5, 5);
    hexRef(map, 203).tileId = 2;
    hexRef(map, 203).u2 = 32769;  // Flee Grass 3 + Tree 2 = 5: still in [1,19]
    CHECK(retreatAdmits(infantry(202), types, map, grassTreeTiles(), grassTreeTerrFx(), grassTreeTransFx(), 203));
}

TEST_CASE("AI structure tests read MapHex::u2 (00437190)", "[stage14][terrain-u2]") {
    // FUN_00437190: a neighbour with a gate bit (0x20|0x40) AND a structure bit.
    ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tiles = grassTreeTiles();
    AiMapContext ctx{&map, &tiles, nullptr, nullptr};
    CHECK_FALSE(hexHasNeighborStructure(ctx, 202));
    hexRef(map, 203).u2 = 0x20 | 0x100;  // the word alone carries the bits; no tile does
    CHECK(hexHasNeighborStructure(ctx, 202));
}

TEST_CASE("moveCost's road probe reads MapHex::u2 (00415200 param_1[3])", "[stage14][terrain-u2]") {
    // 1x2 map: hex 1 = (col 0, row 1), hex 0 its side-0 neighbour (directionToward(1, 0) == 0).
    ScenarioMap map = makeUniformMap(1, 2);
    hexRef(map, 0).u2 = 1;
    hexRef(map, 1).u2 = 1 | 0x100;           // the WORD has Grass + Road ...
    hexRef(map, 1).tileId = 1;               // ... the TILE is plain Grass (tile mask 1, no road bit)
    hexRef(map, 1).roadCode = 2100000;       // side 0 digit 1: road toward hex 0
    std::string terrTsv = kTerrFxHeader;
    // Grass id 1: Contig 0, Move 4; Road id 6: Contig 2, Move 0 (class 1, formation 0).
    terrTsv += "1\tGrass\t1\t0\tGrass\t0\t4\t3\t0\t3\t0\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tGrass\r\n";
    terrTsv += "6\tRoad\t1\t0\tRoad\t2\t0\t3\t0\t3\t0\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tRoad\tRoad\r\n";
    const TerrFxTable terrain = parseTerrFx(reinterpret_cast<const uint8_t*>(terrTsv.data()), terrTsv.size(), "TERRFX.TXT");
    const std::string transTsv = kTransFxHeader + "1\t1\t0\t0\tGrass\t\t\r\n" + "256\t6\t2\t0\tRoad\t\t\r\n" +
                                 "257\t0\t2\t0\tGrass/Road\t\t\r\n";
    const TransFxTable trans = parseTransFx(reinterpret_cast<const uint8_t*>(transTsv.data()), transTsv.size(), "TRANSFX.TXT");
    // Seed at hex 1 = Grass 4 + Road 0 = 4 (in [1,19]); road bit present in u2 -> Road id 6 -> Contig 2 replaces it.
    // Red (tile-mask probe, or tile-mask seed): no road bit -> the seed 4 stands.
    CHECK(moveCost(infantry(0), makeUnitTypes(), map, grassTreeTiles(), terrain, trans, 0, 1) == 2);
}

TEST_CASE("scoreEngineerHex reads MapHex::u2 (00436c90:15)", "[stage14][terrain-u2]") {
    // Defend strategy: distance 2 -> 10/(2+1) = 3; a direct-structure bit (0x100) without 0x80000 on an
    // empty hex adds 0x96 = 150 (ai_planner.cpp:791-794). The tile mask (Grass) carries no such bit.
    ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tiles = grassTreeTiles();
    const AiMapContext ctx{&map, &tiles, nullptr, nullptr};
    BattleState state;
    BattleUnit eng = infantry(202);
    state.addUnit(eng);
    CHECK(scoreEngineerHex(state, 0, 204, /*globalStrategy=*/1, ctx) == 3);
    hexRef(map, 204).u2 = 0x100;
    CHECK(scoreEngineerHex(state, 0, 204, /*globalStrategy=*/1, ctx) == 153);
}

TEST_CASE("Shipped BULL1 tree hex 10 sums Grass + Trees (class 1 column)", "[corpus][stage14][terrain-u2]") {
    const auto root = test::corpusDataRoot();
    if (!std::filesystem::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const ScenarioSet set = loadScenarioSet(paths, paths.scenarioDir() / "BULL1.NSC");
    const SpreadTable types = loadSpreadTable(paths.spreadDir() / "UNITTYPE.TXT");
    const TileInfoTable tiles = loadTileInfo(paths.spreadDir() / "TILEINFO.TXT");
    const TerrFxTable terrain = loadTerrFx(paths.spreadDir() / "TERRFX.TXT");
    const TransFxTable trans = loadTransFx(paths.spreadDir() / "TRANSFX.TXT");
    const MapHex* hex = hexAt(set.map, 10);
    REQUIRE(hex);
    REQUIRE(hex->u2 == 32769);                              // T1 corpus pin (laned-impact.log)
    REQUIRE(effectiveTerrFxMask(*hex, tiles) == 32768u);    // the port's former key
    REQUIRE(hex->terrModIdx == 99999);
    BattleUnit u;
    const int idCol = findColumn(types, "ID");
    for (size_t i = 0; i < types.rows.size(); ++i)
        if (cellIntAt(types, int(i), idCol, -1) == 1001) u.unitTypeIdx = int(i);  // class 1 (stage13 pin)
    REQUIRE(u.unitTypeIdx >= 0);
    u.formation = 0;
    CHECK(terrainEffectSum(u, types, set.map, tiles, terrain, trans, 10, &TerrFxRow::move).total == 6);  // 3 + 3
    CHECK(terrainEffectSum(u, types, set.map, tiles, terrain, trans, 10, &TerrFxRow::flee).total == 5);  // 3 + 2
    CHECK(terrainEffectSum(u, types, set.map, tiles, terrain, trans, 10, &TerrFxRow::coverNatural).total == 1);  // 2 -> 1
}
```

  (`BattleUnit::unitTypeIdx` defaults to −1; add `#include <tuple>`,
  `<vector>`, `gamedata/game_set.h`.) Red: the first case reads 3/2/3 and
  2; the BULL1 case reads 3/2/2; the AI case returns false; the road-probe
  case reads 4 (seed, no Contig); the engineer case reads 3 then 3.

- [ ] **Step 2: Implement.** `movement_cost.cpp` `terrainEffectSum`:

```cpp
    const MapHex* hex = hexAt(map, hexId);
    if (!hex) return {};
    // Lane D [RE 00414c40 -> 004147a0(hex+0xc)]: the original decomposes the hex's own
    // MHX field-2 word (MapHex::u2, loaded verbatim by 00413d10 case 2), NOT the
    // tile-derived effectiveTerrFxMask -- which drops the Grass bit on every shipped
    // tree hex (re/notes/orders.md Stage 14 Lane D pin). An empty/unresolvable word
    // resolves nothing (the original folds an all-zero seed; Move 0 blocks either way).
    const std::vector<int> terrainIds = terrFxIdsForMask(uint32_t(hex->u2), transFx);
    if (terrainIds.empty()) return {};
```

  (`tileInfo` stays in the public signature, now read only by callers that
  forward it; `(void)tileInfo;` with a one-line comment. A signature sweep
  removing it from ~20 call sites is out of scope — record it for T8's ledger
  audit as a new WATCH row.) `moveCost` road probe (:173): `const
  std::optional<uint32_t> mask = uint32_t(toHex->u2);` with the citation
  `00415200 reads D's param_1[3] = hex+0xc` (keep `probeTerrFxId`'s
  `std::optional` parameter). `ai_planner.cpp`: `hexHasNeighborStructure`
  uses `const uint32_t mask = uint32_t(nh->u2);` (cite `00437190:10`) and no
  longer needs `mapCtx.tileInfo` for this test; `scoreEngineerHex` uses
  `uint32_t(hex->u2)` (cite `00436c90:15`). Rewrite the `terrainEffectSum`,
  moveCost step 3 and `effectiveTerrFxMask` doc comments accordingly
  (effectiveTerrFxMask: "presentation proxy for the HUD terrain thumbnail;
  rules read `MapHex::u2`").

  Fixture migration (behaviour-preserving): `makeUniformMap` and
  `makeBareMap` set `u2 = 1` (Grass, matching `tileId = 1`). Every existing
  fixture site that assigns `tileId`/`list3` additionally assigns `u2` to the
  mask that fixture's OWN TILEINFO yields (OR of base tile and overlays), or
  `u2 = 0` where the tile is deliberately unresolvable (`999`, `99999`, `-1`):
  `ai_battle_e2e_test.cpp:191,232,279`; `ai_planner_test.cpp:161-162,1145,
  1276,1291,1308,1331,1453`; `ai_turn_test.cpp:149`; `attack_plan_test.cpp:
  71-72,123,134,153,164,174,181,188,198,239,263,311,331,338`;
  `charge_screen_test.cpp:1139-1140,1419`; `battle_screen_test.cpp:4654-4655,
  4756`; `combat_dispatch_test.cpp:442-443`; `combat_morale_test.cpp:720-724`;
  `menu_flow_e2e_test.cpp:328`; `movement_test.cpp:233,279,1258-1262`;
  `movement_zoc_test.cpp:59-60,95,245,261,432,436`; `orders_test.cpp:63-64`;
  `stage13_corpus_test.cpp:60-61`; `rules_test_util.h:171`;
  `combat_test_util.h:87-88`; `battle_screen_test_util.h:148`; and T2's own
  `retreat_admission_test.cpp`: (i) "A genuinely surrounded unit is still
  destroyed" — the loop `for (auto& hex : map.hexes) hex.tileId = -1;` becomes
  `{ hex.tileId = -1; hex.u2 = 0; }` and the two `tileId = 1` hexes (202, 302)
  also set `u2 = 1`; (ii) "Every shipped TERRFX row" — keep a
  `std::map<int, uint32_t> maskForId` filled beside `tileForId`
  (`maskForId[t.index] = t.rawValue`) and set `h.u2 = int(maskForId[r.id]);`
  next to `h.tileId = tileForId[r.id];`
  (re-run `rg -n "tileId\s*=|list3\s*=" engine/tests` and cover any new site).
  `battle_hud_test.cpp:714,958-959` (HUD thumbnail), `map_renderer_test.cpp`
  (renderer) and `gamedata_test.cpp`/`terrfx_test.cpp` (they test
  `effectiveTerrFxMask` itself) are left unchanged. Record the full
  site → tileId/list3 → u2 table in the evidence index. No expected value of
  a test that existed before T2B may change; if one does, the fixture's `u2`
  is wrong — fix the fixture, not the expectation. (This rule governs only
  pre-T2B tests; T3–T7 tests are written against post-T2B behaviour under the
  amendment's "Post-T2B consequence" fixture rule.)

- [ ] **Step 3: Green, mutations, corpus, grinds.** Run `[stage14][terrain-u2]`,
  `[corpus]`, the full suite serial and parallel, the RE commands.
  Mutations (each must fail a named assertion in `terrain_u2_test.cpp`):
  `terrainEffectSum keyed by effectiveTerrFxMask` → first case `move.total ==
  5` and the BULL1 case; `u2 == 0 treated as Grass` → first case's
  `resolved`/`kBlockedMoveCost` checks; `AI structure keyed by the tile mask`
  → AI case; `road probe keyed by the tile mask` → road-probe case (`== 2`
  reads 4); `scoreEngineerHex keyed by the tile mask` → engineer case (153
  reads 3). Existing corpus tests whose numbers
  move (e.g. `stage13_corpus_test.cpp`, `corpus_battle_test.cpp`) are
  updated only with an independently pinned explanation naming the tree hex
  (`u2` 32769/33281) the path crosses.

  **Grinds — this WILL change outputs broadly** (BULL1 967, HARDEE1 1,174,
  3VICKS2 624 affected hexes). Every delta is explained by this procedure:
  (1) **revert check:** a scratch build that restores only the
  `terrainEffectSum` key to `effectiveTerrFxMask` (road/AI reads also
  reverted) must reproduce the base-commit outputs byte-identically — this
  proves the decomposition is the sole cause; (2) for each grind, the first
  differing line is attributed to a named hex whose `u2 != effectiveTerrFxMask`
  (the per-scenario lists come from re-running
  `/private/tmp/cwg2-stage14-t1-evidence/tools/laned.py`-style enumeration
  for HARDEE1/BULL1/3VICKS2) and to the field that changed there (Move for
  MOV lines, Natural/Prepared/O-/H-Defend for ATK casualty lines, Morale for
  morale lines); (3) later differences are recorded as cascade from that
  first divergence. The headless attack grinds (`--grind-unit`) change only
  if the attacker's or defender's hex is a tree hex — state which.

- [ ] **Step 4: Commit**, then spec and quality review:

```sh
git add -- engine/src/rules/movement_cost.cpp engine/src/rules/movement.h engine/src/gamedata/terrfx.h engine/src/rules/ai_planner.cpp engine/tests/terrain_u2_test.cpp engine/tests/combat_test_util.h engine/tests/battle_screen_test_util.h engine/tests/rules_test_util.h engine/tests/ai_battle_e2e_test.cpp engine/tests/ai_planner_test.cpp engine/tests/ai_turn_test.cpp engine/tests/attack_plan_test.cpp engine/tests/charge_screen_test.cpp engine/tests/battle_screen_test.cpp engine/tests/combat_dispatch_test.cpp engine/tests/combat_morale_test.cpp engine/tests/menu_flow_e2e_test.cpp engine/tests/movement_test.cpp engine/tests/movement_zoc_test.cpp engine/tests/orders_test.cpp engine/tests/stage13_corpus_test.cpp engine/tests/retreat_admission_test.cpp engine/CMakeLists.txt
git commit -m 'fix(rules): build terrain values from the hex terrain word u2 (Lane D)' -m 'Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>
Claude-Session: https://claude.ai/code/session_01BtjkshijTBGC624jFrRBqp'
```

  (Add any further explicitly-named file the migration touches; never a glob.)

## Task 3: Terrain LOS core (`rules/los.{h,cpp}`)

**Dispatch gate:** T2B approved and integrated (P-6, P-7, P-9 approved);
branch from that tip. **Files:** create
`engine/src/rules/los.h`, `engine/src/rules/los.cpp`,
`engine/tests/los_test.cpp`; modify `engine/src/gamedata/terrfx.h`
(`TransFxRow` :241-244), `engine/src/gamedata/terrfx.cpp` (`parseTransFx`
:133-146), `engine/CMakeLists.txt` (`cwg2_rules` :38 and test list :104).
**Ledger:** none of the listed files. Behavior-neutral for every existing
caller (the module is unused until T4/T5/T6): grinds must be byte-identical.

- [ ] **Step 1: Failing tests.** Create `engine/tests/los_test.cpp`:

```cpp
#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "combat_test_util.h"
#include "corpus_util.h"
#include "gamedata/gamedata_paths.h"
#include "rules/los.h"
#include "rules/movement.h"

using namespace cwg2;
using namespace cwg2::rules_test;

namespace {
// P-9/X-1: LOS keys MapHex::u2 (MHX field 2), so no TILEINFO is involved; a
// blocking hex is made by setting u2 = 32768 (TRANSFX "Tree", LOS Block? 1).
constexpr int kTreeU2 = 32768;
struct LosFixture {
    ScenarioMap map;
    TransFxTable trans;
};
LosFixture losFixture(int cols, int rows) {
    LosFixture f;
    f.map = makeUniformMap(cols, rows);  // post-T2B: every hex already carries u2 = 1 (Grass)
    const std::string transTsv = kTransFxHeader + "1\t1\t0\t0\tGrass\t\t\r\n" + "32768\t4\t1\t1\tTree\t\t\r\n";
    f.trans = parseTransFx(reinterpret_cast<const uint8_t*>(transTsv.data()), transTsv.size(), "TRANSFX.TXT");
    return f;
}
MapHex& hexRef(ScenarioMap& m, int id) {
    return m.hexes[size_t(id / 100) * size_t(m.info.ysize) + size_t(id % 100)];
}
bool sees(const LosFixture& f, int from, int to) { return losHexToHex(from, to, f.map, f.trans); }
}  // namespace

TEST_CASE("Line builder: straight row 202->602 adds spine pairs at odd steps (W=10 and W=9)", "[stage14][los]") {
    const std::vector<LosLineEntry> expected = {
        {3, 2, false, true}, {4, 2, false, false}, {5, 2, false, true}, {6, 2, false, false},
        {3, 2, true, false}, {3, 3, true, false},  {5, 2, true, false}, {5, 3, true, false}};
    for (int width : {10, 9}) {
        INFO("map width=" << width);
        CHECK(buildLosLine(202, 602, width) == expected);
    }
}

TEST_CASE("Line builder: vertical line has no extra entries", "[stage14][los]") {
    const std::vector<LosLineEntry> expected = {
        {2, 2, false, false}, {2, 3, false, false}, {2, 4, false, false}, {2, 5, false, false}};
    CHECK(buildLosLine(201, 205, 10) == expected);
}

TEST_CASE("Line builder: crossing branch 202->306 (dc=1, da=3, N=4, g=1)", "[stage14][los]") {
    // P-7 hand derivation: main entries (2,3) (3,5) (3,5) (3,6); k=1, i=2 skips entry 2 and
    // adds (col idx 2, axial idx 1) = (3,4) and (col idx 1, axial idx 2) = (2,4).
    const std::vector<LosLineEntry> expected = {
        {2, 3, false, false}, {3, 5, false, true}, {3, 5, false, false}, {3, 6, false, false},
        {3, 4, false, false}, {2, 4, false, false}};
    for (int width : {10, 9}) {
        INFO("map width=" << width);
        CHECK(buildLosLine(202, 306, width) == expected);
    }
}

TEST_CASE("Axial distance helper equals hexDistance on even and odd widths", "[stage14][los]") {
    for (int width : {9, 10})
        for (int a = 0; a < width * 100; a += 100)
            for (int ar = 0; ar < 9; ++ar)
                for (int b = 0; b < width * 100; b += 100)
                    for (int br = 0; br < 9; ++br) {
                        INFO("width=" << width << " a=" << a + ar << " b=" << b + br);
                        CHECK(losHexDistance(a + ar, b + br, width) == hexDistance(a + ar, b + br));
                    }
}

TEST_CASE("Flat ground: only blocking terrain blocks; a spine pair blocks only if both block", "[stage14][los]") {
    auto f = losFixture(10, 10);
    CHECK(sees(f, 202, 602));
    hexRef(f.map, 302).u2 = kTreeU2;  // one side of the 302/303 spine pair
    CHECK(sees(f, 202, 602));
    hexRef(f.map, 303).u2 = kTreeU2;  // both sides
    CHECK_FALSE(sees(f, 202, 602));
    auto g = losFixture(10, 10);
    hexRef(g.map, 402).u2 = kTreeU2;  // ordinary interior entry
    CHECK_FALSE(sees(g, 202, 602));
    auto h = losFixture(10, 10);
    hexRef(h.map, 602).u2 = kTreeU2;  // the target itself never blocks
    CHECK(sees(h, 202, 602));
    CHECK(sees(h, 202, 203));        // distance < 2 always visible
}

TEST_CASE("Elevation block-rule matrix on a vertical line 201->205", "[stage14][los]") {
    // {elev(201)=H, elev(205)=L, hex, elev(hex), visible}; all other hexes at L.
    for (const auto& [H, L, hex, e, visible] : std::vector<std::tuple<int, int, int, int, bool>>{
             {5, 1, 203, 6, false},  // B > H
             {2, 1, 202, 2, true},   // B == H: d2=3 > (H-L)*d1=1
             {4, 1, 202, 4, false},  // B == H: d2=3 <= (H-L)*d1=3
             {5, 1, 204, 2, true},   // interior: (B-L)*d1=3 == (H-B)*d2=3 -> visible
             {5, 1, 204, 3, false},  // interior: 6 > 2
             {5, 1, 202, 4, true}}) {// interior: 3 == 3 -> visible
        INFO("H=" << H << " L=" << L << " hex=" << hex << " elev=" << e);
        auto f = losFixture(10, 10);
        for (auto& x : f.map.hexes) x.elevGrid = L;
        hexRef(f.map, 201).elevGrid = H;
        hexRef(f.map, hex).elevGrid = e;
        CHECK(sees(f, 201, 205) == visible);
        CHECK(sees(f, 205, 201) == visible);  // endpoint order by elevation, not argument order
    }
}

TEST_CASE("Unit wrapper sorts hex ids low-first", "[stage14][los]") {
    auto f = losFixture(10, 10);
    hexRef(f.map, 402).u2 = kTreeU2;
    BattleState state;
    BattleUnit u;
    u.hexId = 602;
    state.addUnit(u);
    CHECK(losUnitToHex(state, 0, 202, f.map, f.trans) == losHexToHex(202, 602, f.map, f.trans));
    // P-7: no forward/reverse pair differs (5.49M pairs checked), so the 00433350 sort is
    // observationally neutral -- kept for fidelity; its mutation is a recorded equivalent mutant.
}

TEST_CASE("TRANSFX LOS Block? parses for every shipped row", "[corpus][stage14][los]") {
    const auto root = test::corpusDataRoot();
    if (!std::filesystem::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const auto trans = loadTransFx(paths.spreadDir() / "TRANSFX.TXT");
    int blocking = 0;
    for (const TransFxRow& r : trans.rows) blocking += r.losBlock ? 1 : 0;
    CHECK(blocking == 34);  // P-9 corpus count
    REQUIRE(trans.find(32768));
    CHECK(trans.find(32768)->losBlock);
    REQUIRE(trans.find(1));
    CHECK_FALSE(trans.find(1)->losBlock);
}

TEST_CASE("LOS keys MapHex::u2 (MHX field 2), never the tile-derived mask", "[stage14][los]") {
    auto f = losFixture(10, 10);
    hexRef(f.map, 402).u2 = 32769;  // Grass|Tree: absent from this fixture's TRANSFX -> never blocks
    CHECK(sees(f, 202, 602));
    auto g = losFixture(10, 10);
    hexRef(g.map, 402).list3 = {2, 99999, 99999, 99999};  // a tree overlay tile id; u2 stays Grass
    CHECK(sees(g, 202, 602));
    hexRef(g.map, 402).u2 = kTreeU2;
    CHECK_FALSE(sees(g, 202, 602));
}
```

  Add `#include <tuple>` and `<filesystem>`. Red: compile the header with
  stub bodies (`buildLosLine` returns `{}`, LOS functions return `true`,
  `losHexDistance` returns `hexDistance`); expected failures are the golden
  lines, the blocking cases and the corpus count (`losBlock` not yet parsed).

- [ ] **Step 2: Implement.** `terrfx.h` `TransFxRow`:

```cpp
    bool losBlock = false;  // col 3 "LOS Block?" -- 00414750 returns row+0xc != 0 (blank cell -> 0)
```

  `terrfx.cpp`: `const int losCol = findColumn(t, "LOS Block?");` and
  `row.losBlock = cellIntAt(t, int(r), losCol, 0) != 0;`. Create `los.h`:

```cpp
#pragma once

#include <vector>

#include "gamedata/game_set.h"
#include "gamedata/terrfx.h"
#include "rules/battle_state.h"

namespace cwg2 {

// One drllos.c line entry (004337d0): +0 col, +4 row, +0xc spine, +0x10 skipped.
struct LosLineEntry {
    int col = 0;
    int row = 0;
    bool spine = false;
    bool skipped = false;
    bool operator==(const LosLineEntry&) const = default;
};

// 00434150 over 00434190 axial coordinates; equals hexDistance (tested).
int losHexDistance(int fromHexId, int toHexId, int mapCols);
// 004337d0 (debug visualizer, DAT_004f1264 path dropped). mapCols = g_MapInfo.
std::vector<LosLineEntry> buildLosLine(int fromHexId, int toHexId, int mapCols);
// 00414750(hex+0xc): exact TRANSFX match of MapHex::u2 (MHX field 2, verbatim) -- NOT
// effectiveTerrFxMask (P-9); unmatched never blocks.
bool losHexBlocks(const MapHex& hex, const TransFxTable& transFx);
// 004333f0 -> 00433440: caller order preserved ('c' save early-out dropped).
bool losHexToHex(int fromHexId, int toHexId, const ScenarioMap& map, const TransFxTable& transFx);
// 00433350's sort: lower hex id first, then losHexToHex (observationally neutral, P-7).
bool losBetweenSorted(int hexA, int hexB, const ScenarioMap& map, const TransFxTable& transFx);
// 00433350: from the unit's current hex.
bool losUnitToHex(const BattleState& state, int unitIdx, int targetHexId, const ScenarioMap& map,
                  const TransFxTable& transFx);

}  // namespace cwg2
```

  Create `los.cpp`:

```cpp
#include "rules/los.h"

#include <algorithm>
#include <cstdlib>

#include "rules/movement.h"

namespace cwg2 {
namespace {
int axialOf(int col, int row, int mapCols) {  // 00434190
    return (mapCols % 2 != 0) ? (mapCols - col - 1) / 2 + row : (mapCols - col) / 2 + row;
}
int rowOf(int col, int axial, int mapCols) {  // 004341e0 (C truncating division)
    return (mapCols % 2 != 0) ? (col - mapCols + 1) / 2 + axial : (col - mapCols) / 2 + axial;
}
int axialDistance(int dc, int da) {  // 00434150
    if ((dc >= 0 || da >= 0) && (dc < 1 || da < 1)) return std::max(std::abs(dc), std::abs(da));
    return std::abs(dc + da);
}
int roundDivHalfAway(int num, int den) {  // 00475250 over (i*delta)/N, den > 0 (P-6)
    return num >= 0 ? (2 * num + den) / (2 * den) : -((2 * -num + den) / (2 * den));
}
int signOf(int v) { return v == 0 ? 1 : (v > 0 ? 1 : -1); }  // 004752b0
int gcdLike(int dc, int da) {  // 00433db0
    if (dc == 0 || da == 0) return 0;
    const int a = std::abs(dc), b = std::abs(da);
    if (a % b == 0) return b;
    if (b % a == 0) return a;
    for (int c = std::max(a, b) / 2; c >= 2; --c)
        if (a % c == 0 && b % c == 0) return c;
    return 1;
}
bool crossesVertices(int dc, int da, int g) {  // 00433f30
    if (g < 1) return false;
    const int a = std::abs(dc), b = std::abs(da);
    if (signOf(da) == signOf(dc) && ((a + b) / g) % 2 == 1) return false;
    if (signOf(da) != signOf(dc) && a % 2 == 0 && (b / g) % 2 == 1 && a < b) return false;
    if (signOf(da) != signOf(dc) && b % 2 == 0 && (a / g) % 2 == 1 && b < a) return false;
    return true;
}
bool vertexDirection(int dc, int da) { return 2 * dc + da == 0 || da == dc || dc + 2 * da == 0; }  // 00434050
// 00433750 (unused sixth parameter dropped): true = visible.
bool proportionalVisible(int high, int b, int low, int d1, int d2) {
    if (d2 == 0 || d1 == 0) return true;
    if (high == b) return !(d2 <= (b - low) * d1);
    const int p5 = (high - b) * d2;
    const int p4 = (b - low) * d1;
    return !(p4 - p5 != 0 && p5 <= p4);
}
}  // namespace

int losHexDistance(int fromHexId, int toHexId, int mapCols) {
    const int c0 = fromHexId / 100, c1 = toHexId / 100;
    return axialDistance(c1 - c0, axialOf(c1, toHexId % 100, mapCols) - axialOf(c0, fromHexId % 100, mapCols));
}

std::vector<LosLineEntry> buildLosLine(int fromHexId, int toHexId, int mapCols) {
    std::vector<LosLineEntry> line;
    const int c0 = fromHexId / 100, r0 = fromHexId % 100;
    const int a0 = axialOf(c0, r0, mapCols);
    const int dc = toHexId / 100 - c0;
    const int da = axialOf(toHexId / 100, toHexId % 100, mapCols) - a0;
    const int n = axialDistance(dc, da);
    const auto push = [&](int colIdx, int axial, bool spine) {  // 00433e30
        const int col = c0 + roundDivHalfAway(dc * colIdx, n);
        line.push_back({col, rowOf(col, axial, mapCols), spine, false});
    };
    const auto axialAt = [&](int i) { return a0 + roundDivHalfAway(da * i, n); };
    for (int i = 1; i <= n; ++i) push(i, axialAt(i), false);
    if (n % 2 == 1 || dc == 0 || da == 0 || dc + da == 0) return line;
    if (vertexDirection(dc, da)) {
        for (int i = 1; i <= n; i += 2) {
            line[size_t(i - 1)].skipped = true;
            push(std::abs(dc) <= std::abs(da) ? i - 1 : i, axialAt(i), true);
            if (std::abs(dc) < std::abs(da))
                push(i, axialAt(i), true);
            else
                push(i, a0 + (da * i) / n, true);  // truncating, 004337d0 local_14 / N
        }
        return line;
    }
    const int g = gcdLike(dc, da);
    if (!crossesVertices(dc, da, g)) return line;
    const int step = n / (2 * g);
    for (int k = 1, i = step; k <= 2 * g; ++k, i += step) {
        if (k % 2 == 0) continue;
        line[size_t(i - 1)].skipped = true;
        const bool sameSign = signOf(da) == signOf(dc);
        push(i, axialAt(sameSign ? i - 1 : i), false);
        if (sameSign || std::abs(dc) <= std::abs(da))
            push(i - 1, axialAt(i), false);
        else
            push(i, axialAt(i - 1), false);
    }
    return line;
}

bool losHexBlocks(const MapHex& hex, const TransFxTable& transFx) {
    // 00414750(hex+0xc): MapHex::u2 verbatim, NOT effectiveTerrFxMask (P-9).
    const TransFxRow* row = transFx.find(uint32_t(hex.u2));
    return row && row->losBlock;
}

bool losHexToHex(int fromHexId, int toHexId, const ScenarioMap& map, const TransFxTable& transFx) {
    const int mapCols = map.info.xsize;
    const int n = losHexDistance(fromHexId, toHexId, mapCols);
    if (n < 2) return true;
    const MapHex* from = hexAt(map, fromHexId);
    const MapHex* to = hexAt(map, toHexId);
    if (!from || !to) return true;  // port bound: no data, never invent a block
    const int high = std::max(from->elevGrid, to->elevGrid);
    const int low = std::min(from->elevGrid, to->elevGrid);
    const int hiHex = high == from->elevGrid ? fromHexId : toHexId;
    const int loHex = hiHex == fromHexId ? toHexId : fromHexId;
    const std::vector<LosLineEntry> line = buildLosLine(fromHexId, toHexId, mapCols);
    const auto height = [&](const LosLineEntry& e, bool& known) {
        const MapHex* h = hexAt(map, e.col * 100 + e.row);
        known = h != nullptr;
        return h ? h->elevGrid + (losHexBlocks(*h, transFx) ? 1 : 0) : 0;
    };
    for (size_t i = 0; i < line.size(); ++i) {
        const LosLineEntry& e = line[i];
        if (e.skipped) continue;
        const int id = e.col * 100 + e.row;
        const int d1 = losHexDistance(hiHex, id, mapCols), d2 = losHexDistance(loHex, id, mapCols);
        if (d1 == 0 || d2 == 0) continue;
        bool known = false;
        const int b = height(e, known);
        if (!known) continue;
        if (!e.spine) {
            if (high < b) return false;
            if (low < b && !proportionalVisible(high, b, low, d1, d2)) return false;
            continue;
        }
        const bool visible = !(high < b) && !(low < b && !proportionalVisible(high, b, low, d1, d2));
        ++i;  // the spine partner (assert gLosHex[i].spine == true, 00433440:0x9f)
        if (visible || i >= line.size()) continue;
        const LosLineEntry& p = line[i];
        const int b2 = height(p, known);
        if (!known) continue;
        const int pid = p.col * 100 + p.row;
        if (high < b2) return false;
        if (low < b2 && !proportionalVisible(high, b2, low, losHexDistance(hiHex, pid, mapCols),
                                             losHexDistance(loHex, pid, mapCols)))
            return false;
    }
    return true;
}

bool losBetweenSorted(int hexA, int hexB, const ScenarioMap& map, const TransFxTable& transFx) {
    return losHexToHex(std::min(hexA, hexB), std::max(hexA, hexB), map, transFx);
}

bool losUnitToHex(const BattleState& state, int unitIdx, int targetHexId, const ScenarioMap& map,
                  const TransFxTable& transFx) {
    if (unitIdx < 0 || size_t(unitIdx) >= state.units.size()) return true;
    return losBetweenSorted(state.units[size_t(unitIdx)].hexId, targetHexId, map, transFx);
}

}  // namespace cwg2
```

  Add `src/rules/los.cpp` to `cwg2_rules` and `tests/los_test.cpp` to
  `cwg2_tests`. (T1 amendment applied in place: P-9/X-1 `u2` key and no
  `TileInfoTable` parameter; P-7 crossing golden and symmetry note.)

- [ ] **Step 3: Green** `[stage14][los]` and full gates; grinds byte-identical
  to the outputs of the integrated T2B tip (T3's base).
- [ ] **Step 4: Mutations:** `B==H rule < instead of <=` (`d2 < (b-low)*d1`) →
  elevation row `{4,1,202,4,false}`; `interior equality admitted as block`
  (drop `p4 - p5 != 0`) → rows `{5,1,204,2,true}` and `{5,1,202,4,true}`;
  `spine AND→OR` (return false when the first of a pair blocks) → "Flat
  ground…" single-tree-at-302 check; `sort removed from losBetweenSorted` →
  recorded EQUIVALENT mutant (P-7: the line and walk are reversal-symmetric,
  `los-symmetry.log`); crossing `sameSign` inverted → "crossing branch
  202->306" golden; `rounding half-to-even/truncate`
  (`roundDivHalfAway` → `num / den`) → straight-row golden line;
  `parity formula swapped` (odd branch for even width) → W=10 golden line;
  `unmatched key blocks` → "LOS keys MapHex::u2…" first block; `key read
  from the overlay tile instead of u2` (any TILEINFO-derived key) → its
  second block.
- [ ] **Step 5: Commit**, then spec and quality review:

```sh
git add -- engine/src/rules/los.h engine/src/rules/los.cpp engine/src/gamedata/terrfx.h engine/src/gamedata/terrfx.cpp engine/tests/los_test.cpp engine/CMakeLists.txt
git commit -m 'feat(rules): port the original terrain line-of-sight routine' -m 'Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>
Claude-Session: https://claude.ai/code/session_01BtjkshijTBGC624jFrRBqp'
```

## Task 4: Line of Fire for human direct fire, attack-range mark and shading

**Dispatch gate:** T3 approved and integrated; P-2, P-5, P-13 approved;
branch from that tip. **Files:** modify
`engine/src/rules/los.h`/`los.cpp` (add `attackRangeMark`),
`engine/src/rules/combat.h` (`attackEligibilityFrom` decl :345-349,
`AttackOptions` :1570-1576), `engine/src/rules/combat.cpp`
(`attackEligibilityFrom` :359-394, `resolveAttack` eligibility call :2054),
`engine/src/rules/attack_plan.h`/`.cpp` (`planAttack` :31-33 / :8-23),
`engine/src/shell/screens/battle_screen_input.h` (beside
`difficultyForRules()` :477), `battle_screen_input.cpp` (`recomputeMoveRange`
:84-85), `battle_screen_attack.cpp` (`rejectAttackPlan` :16-22,
`finalizeAttack` :58-65 and :111-121, `attackWouldExecute` :127, planAttack
calls :29, :188, :310); create `engine/tests/line_of_fire_test.cpp`,
`engine/tests/indirect_fire_screen_test.cpp`; modify
`engine/tests/map_renderer_test.cpp` (append two cases); P-13 (mark 2):
`engine/src/battle/map_bits.h`/`.cpp` (new `attackRangeIndirectBlind()` beside
`moveRangeUnreachable()` :95 / :46-49), `engine/src/battle/map_renderer.h`/`.cpp`
(`renderUnits` decl :157-160, shade site :467-470 only — never the S7-6
`:540-541` site), `engine/src/shell/screens/battle_screen.h`/`.cpp`
(`renderUnits` call :2260, optional `devIndirectBlindPtr()` seam beside
`devAttackRangePtr()` :258); `engine/CMakeLists.txt`.
**Ledger:** S11-1, S8-7, S11-4 (combat.cpp, battle_screen_input.cpp,
battle_screen.cpp); the `battle_screen.{h,cpp}` touch also brings S7-2, S7-9,
S9-5 and S10-5 (quote their full cells from the ledger in the brief; T4 adds
no modal and no save field, so S10-5/S9-2 stay watches); S7-6 only if
`map_renderer.cpp:540-541` is touched (it must not be).

- [ ] **Step 1: Failing rules tests.** Create
  `engine/tests/line_of_fire_test.cpp`:

```cpp
#include <catch2/catch_test_macros.hpp>

#include <string>

#include "combat_test_util.h"
#include "rules/attack_plan.h"
#include "rules/combat.h"
#include "rules/los.h"

using namespace cwg2;
using namespace cwg2::rules_test;

namespace {
SpreadTable weaponsWithIndirect() {
    SpreadTable t = makeWeapons();  // 501 Range0, 502 Range1, 505 Range5 Indirect 0
    t.header.push_back("CanSee");
    t.header.push_back("Can't See");
    for (auto& r : t.rows) { r.push_back("0"); r.push_back("0"); }
    t.rows.push_back({"506", "5", "200", "200", "2", "8", "1", "30", "24", "18", "12", "6", "3", "100", "60"});
    return t;  // idx 3 = 506 howitzer-shaped
}
struct LofFixture {
    ScenarioMap map = makeUniformMap(10, 10);
    TileInfoTable tiles;
    TransFxTable trans;
    BattleState state;
};
LofFixture lofFixture(int weaponIdx, int targetHex, bool tree) {
    LofFixture f;
    const std::string tileTsv =
        "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
        "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n"
        "1\t1\tGrass\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n";
    // X-1: no TILEINFO Tree row -- LOS keys MapHex::u2; this TILEINFO only feeds terrain lookups.
    f.tiles = parseTileInfo(reinterpret_cast<const uint8_t*>(tileTsv.data()), tileTsv.size(), "TILEINFO.TXT");
    const std::string transTsv = kTransFxHeader + "1\t1\t0\t0\tGrass\t\t\r\n" + "32768\t4\t1\t1\tTree\t\t\r\n";
    f.trans = parseTransFx(reinterpret_cast<const uint8_t*>(transTsv.data()), transTsv.size(), "TRANSFX.TXT");
    if (tree) f.map.hexes[size_t(4 * 10 + 2)].u2 = 32768;  // hex 402: TRANSFX Tree key (P-9/X-1)
    BattleUnit gun;
    gun.side = 0; gun.hexId = 202; gun.unitTypeIdx = 4; gun.weaponIdx = weaponIdx;
    gun.men = gun.origMen = 100; gun.supply = 8; gun.mp = 5; gun.formation = 1;
    f.state.addUnit(gun);
    BattleUnit enemy = gun;
    enemy.side = 1; enemy.hexId = targetHex; enemy.unitTypeIdx = 0; enemy.weaponIdx = 0;
    f.state.addUnit(enemy);
    return f;
}
OrderResult eligible(const LofFixture& f, bool lineOfFire) {
    return attackEligibilityFrom(f.state, 0, 202, 5, f.state.units[1].hexId, makeUnitTypes(), weaponsWithIndirect(),
                                 f.map, f.tiles, makeUniformTerrFx(), f.trans, lineOfFire);
}
}  // namespace

TEST_CASE("Line of Fire matrix: preference x direct/indirect x adjacent/ranged", "[stage14][line-of-fire]") {
    {
        const auto f = lofFixture(/*505 direct*/ 2, 602, /*tree*/ true);
        CHECK(eligible(f, false).ok);
        const OrderResult r = eligible(f, true);
        CHECK_FALSE(r.ok);
        CHECK(r.beepOnly);           // 0xc: No_sir only (00490330 default)
        CHECK(r.reason.empty());     // and no message
    }
    CHECK(eligible(lofFixture(/*506 indirect*/ 3, 602, true), true).ok);   // never blocks indirect
    CHECK(eligible(lofFixture(2, 302, true), true).ok);                    // adjacent: distance < 2
    CHECK(eligible(lofFixture(2, 602, false), true).ok);                   // clear line
}

TEST_CASE("attackRangeMark ports 00433150's per-hex marks", "[stage14][line-of-fire]") {
    const auto f = lofFixture(2, 602, true);
    CHECK(attackRangeMark(202, 602, 5, false, true, f.map, f.trans) == AttackRangeMark::kNone);
    CHECK(attackRangeMark(202, 602, 5, true, true, f.map, f.trans) == AttackRangeMark::kIndirectBlind);
    CHECK(attackRangeMark(202, 602, 5, false, false, f.map, f.trans) == AttackRangeMark::kVisible);
    CHECK(attackRangeMark(202, 802, 5, false, false, f.map, f.trans) == AttackRangeMark::kNone);  // out of range
    const auto clear = lofFixture(2, 602, false);
    CHECK(attackRangeMark(202, 602, 5, true, true, clear.map, clear.trans) == AttackRangeMark::kVisible);
}

TEST_CASE("resolveAttack honours AttackOptions::lineOfFire without mutating state", "[stage14][line-of-fire]") {
    auto f = lofFixture(2, 602, true);
    const BattleState before = f.state;
    FixedRng rng(0);
    AttackOptions opts;
    opts.lineOfFire = true;
    const AttackResult r = resolveAttack(f.state, 0, 602, makeUnitTypes(), weaponsWithIndirect(), makeUniformTerrFx(),
                                         f.trans, f.tiles, f.map, rng, nullptr, opts);
    CHECK_FALSE(r.ok);
    CHECK(r.beepOnly);
    CHECK(f.state == before);
    const auto plan = planAttack(f.state, 0, 602, makeUnitTypes(), weaponsWithIndirect(), f.map, f.tiles,
                                 makeUniformTerrFx(), f.trans, /*lineOfFire=*/true);
    CHECK_FALSE(plan.result.ok);
}
```

  Red: add the declarations below with stubs (`attackRangeMark` returns
  `kVisible`; the new parameters ignored), register the file, build, run
  `[stage14][line-of-fire]`: the LoF-on direct case and the mark cases fail.

- [ ] **Step 2: Implement rules.** `los.h`:

```cpp
// 00433150's per-hex mark for a Range >= 2 weapon: 0 none, 1 attackable, 2 an
// indirect weapon's no-LOS hex. Line of Fire off marks every in-range hex 1.
enum class AttackRangeMark { kNone = 0, kVisible = 1, kIndirectBlind = 2 };
AttackRangeMark attackRangeMark(int fromHexId, int hexId, int weaponRange, bool weaponIndirect, bool lineOfFire,
                                const ScenarioMap& map, const TransFxTable& transFx);
```

  `los.cpp`:

```cpp
AttackRangeMark attackRangeMark(int fromHexId, int hexId, int weaponRange, bool weaponIndirect, bool lineOfFire,
                                const ScenarioMap& map, const TransFxTable& transFx) {
    if (hexDistance(fromHexId, hexId) > weaponRange) return AttackRangeMark::kNone;
    if (!lineOfFire || losBetweenSorted(fromHexId, hexId, map, transFx)) return AttackRangeMark::kVisible;
    return weaponIndirect ? AttackRangeMark::kIndirectBlind : AttackRangeMark::kNone;
}
```

  `combat.h`: append `, bool lineOfFire = false` to `attackEligibilityFrom`
  and document code 0xc; add `bool lineOfFire = false;` to `AttackOptions`
  (rules default off keeps every existing direct caller and the headless grind
  unchanged; the shell passes the preference). `combat.cpp`
  (`#include "rules/los.h"`), at the end of `attackEligibilityFrom` after the
  Attack-MP check:

```cpp
    // 00490430:69-72: code 0xc only after 0xd/10/1/0xb/3 and 00464e50; the
    // ranged path only (Range > 1). An indirect weapon's no-LOS hex is mark 2
    // and never blocked (00490430:75-89 clears 0xc for it). No message
    // (00490330 default: No_sir.wav only).
    if (lineOfFire && gates.range > 1 &&
        attackRangeMark(fromHexId, targetHexId, gates.range, weaponIntCol(attacker, weapons, "Indirect?", 0) != 0,
                        true, map, transFx) == AttackRangeMark::kNone)
        return {false, "", /*beepOnly=*/true};
```

  `resolveAttack` (:2054) passes `opts.lineOfFire`. `attack_plan.h/.cpp`:
  append `bool lineOfFire = false` to `planAttack` and forward it to the
  `attackEligibilityFrom` call inside `candidate`.

- [ ] **Step 3: Failing shell tests.** Create
  `engine/tests/indirect_fire_screen_test.cpp` (T7 appends to it):

```cpp
#include <catch2/catch_test_macros.hpp>

#include <string>

#include "battle_screen_test_util.h"
#include "rules/battle_state.h"
#include "shell/prefs.h"
#include "shell/screens/battle_screen.h"
#include "shell_test_util.h"

using namespace cwg2;
using cwg2::test::Harness;
using cwg2::test::makeBareMap;

namespace {
const std::string kWeaponTextIndirect =
    "ID\tFull Supply\tSupply Cost\tRange\tIndirect?\tCanSee\tCan't See\r\n"
    "501\t8\t5\t0\t0\t0\t0\r\n505\t8\t5\t5\t0\t0\t0\r\n506\t8\t5\t5\t2\t100\t60\r\n";
// LOS keys MapHex::u2 (P-9/X-1): only the TRANSFX row is needed; the tree hex
// itself is marked in makeArtilleryModel via u2.
const std::string kTransFxTextWithTree = cwg2::test::kTransFxText + "32768\t4\t1\t1\tTree\t\t\r\n";

void installTrees(Harness& h) { writeTextFile(h.dir / "SPREAD" / "TRANSFX.TXT", kTransFxTextWithTree); }

// Confederate artillery (9003, deployed) at 505; Union infantry at 509;
// a tree at 507 when `tree`. Vertical line, no spine pair.
BattleModel makeArtilleryModel(int weaponId, bool tree, int unionHex = 509) {
    ScenarioSet set = makeBareMap();
    if (tree) set.map.hexes[size_t(5 * 30 + 7)].u2 = 32768;  // hex 507: TRANSFX Tree key
    UnitRecord gun;
    gun.id = 1; gun.side = 0; gun.hexId = 505; gun.movePoints = 5; gun.unitTypeId = 9003;
    gun.weaponId = weaponId; gun.origMen = gun.men = 100; gun.u8 = 85;
    UnitRecord foe;
    foe.id = 2; foe.side = 1; foe.hexId = unionHex; foe.movePoints = 5; foe.unitTypeId = 9001;
    foe.weaponId = 501; foe.origMen = foe.men = 100; foe.u7 = 82; foe.u8 = 85;
    set.roster = cwg2::test::resolveTestRosterWithWeapons({gun, foe}, {}, kWeaponTextIndirect);
    set.placement = buildPlacement(set.roster.units);
    BattleModel m = cwg2::test::buildFixtureModel(std::move(set), /*playerSide=*/0, /*supply=*/8);
    m.state.units[0].formation = 1;  // deployed: clears the unlimber gate
    return m;
}
}  // namespace

TEST_CASE("Line of Fire preference gates direct-fire shading and clicks", "[stage14][line-of-fire]") {
    for (bool lineOfFire : {true, false}) {
        INFO("lineOfFire=" << lineOfFire);
        Harness h(kWeaponTextIndirect);
        installTrees(h);
        Prefs prefs;
        prefs.lineOfFire = lineOfFire;
        h.ctx.prefs = &prefs;
        BattleScreen s(makeArtilleryModel(505, /*tree=*/true));
        s.enter(h.ctx);
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        REQUIRE(s.devAttackRangePtr());
        CHECK(s.devAttackRangePtr()->count(509) == (lineOfFire ? 0u : 1u));
        const BattleState before = s.model().state;
        const AttackResult r = s.devIssueAttack(h.ctx, 5, 9);
        CHECK(r.ok == !lineOfFire);
        if (lineOfFire) {
            CHECK(s.model().state == before);
            CHECK_FALSE(s.turnModalOpen());      // no "no chance" modal
            CHECK(s.hud().messageText().empty()); // no hint text, No_sir only
        }
    }
}

TEST_CASE("Line of Fire never blocks an indirect weapon's shading", "[stage14][line-of-fire]") {
    Harness h(kWeaponTextIndirect);
    installTrees(h);
    Prefs prefs;  // lineOfFire defaults on
    h.ctx.prefs = &prefs;
    BattleScreen s(makeArtilleryModel(506, /*tree=*/true));
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(s.devAttackRangePtr());
    CHECK(s.devAttackRangePtr()->count(509) == 1u);
}
```

  If `battle_screen_test_util.h` has no roster resolver taking a weapon text,
  resolve locally exactly as `charge_screen_test.cpp:66-73`
  (`resolveChargeRoster`) does with `kUnitTypeText` and `kWeaponTextIndirect`
  instead of adding a shared helper; `writeTextFile` is the helper the Harness
  constructor itself uses. If the HUD hint is not empty-observable after the
  Enter dismissal, assert the hint is unchanged from its pre-click value. Red:
  the LoF-on case still shades nothing and the click resolves.

- [ ] **Step 4: Implement shell.** `battle_screen_input.h` beside
  `difficultyForRules()`:

```cpp
    // 004d03b0:683-686 new-game default on; prefs.ini persists it (no save field).
    bool lineOfFireForRules() const { return prefs_ ? prefs_->lineOfFire : Prefs{}.lineOfFire; }
```

  Pass `lineOfFireForRules()` to every `planAttack` call
  (`battle_screen_input.cpp:84`, `battle_screen_attack.cpp:29, :127, :188,
  :310`) and set `opts.lineOfFire = lineOfFireForRules();` in
  `finalizeAttack`. AI attacks use the same seam (P-5). In
  `rejectAttackPlan` and `finalizeAttack`'s rejection branch, a `beepOnly`
  result with an empty reason is silent apart from No_sir:

```cpp
AttackResult BattleScreenInput::rejectAttackPlan(const OrderResult& result) {
    if (result.beepOnly && result.reason.empty()) {
        if (!model_.aiControlled[size_t(model_.state.currentSide)]) playRow(kSoundFxNoSirRow);  // 0xc
    } else {
        rejectHint(result.reason, "Sir, there is no chance of attacking that enemy at this range.");
    }
    AttackResult rejected;
    rejected.reason = result.reason;
    rejected.beepOnly = result.beepOnly;
    return rejected;
}
```

  and in `finalizeAttack`'s `else` branch call the same split (a one-line
  private helper `rejectAttackFeedback(reason, beepOnly)` shared by both is
  preferred). `presentAttackResult` already skips the modal for `beepOnly`.

- [ ] **Step 5: Render test.** Append to `engine/tests/map_renderer_test.cpp`,
  reusing that file's existing helpers (`blankSheet`, `MapBitsSet::forTest`,
  `blankChrome`, `blankUnitSprites`, `miniUnitTypes`, `miniTileInfo`,
  `TileSet::forTest`, `ModifierCells::forTest`, `makeRosterSet`):

```cpp
TEST_CASE("renderUnits: a direct-fire target without LOS shades when Line of Fire is on",
          "[stage14][line-of-fire]") {
    // Rules side: artillery at 106 (Range 5), enemy at 102, tree at 104 on a 10x10 map.
    // planAttack's attackable set is what BattleScreenInput feeds the renderer.
    const std::string tileTsv = "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
        "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n"
        "1\t1\tGrass\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n";
    // X-1: no TILEINFO Tree row -- LOS keys MapHex::u2; this TILEINFO only feeds terrain lookups.
    const auto rulesTiles = parseTileInfo(reinterpret_cast<const uint8_t*>(tileTsv.data()), tileTsv.size(), "TILEINFO.TXT");
    const std::string transTsv = rules_test::kTransFxHeader + "1\t1\t0\t0\tGrass\t\t\r\n32768\t4\t1\t1\tTree\t\t\r\n";
    const auto rulesTrans = parseTransFx(reinterpret_cast<const uint8_t*>(transTsv.data()), transTsv.size(), "TRANSFX.TXT");
    ScenarioMap rulesMap = rules_test::makeUniformMap(10, 10);
    rulesMap.hexes[size_t(1 * 10 + 4)].u2 = 32768;  // hex 104: TRANSFX Tree key (P-9/X-1)
    BattleState st;
    BattleUnit gun; gun.side = 0; gun.hexId = 106; gun.unitTypeIdx = 4; gun.weaponIdx = 2;
    gun.men = gun.origMen = 100; gun.supply = 8; gun.mp = 5; gun.formation = 1;
    st.addUnit(gun);
    BattleUnit foe = gun; foe.side = 1; foe.hexId = 102; foe.unitTypeIdx = 0; foe.weaponIdx = 0;
    st.addUnit(foe);
    const auto attackable = [&](bool lof) {
        std::unordered_set<int> s;
        if (planAttack(st, 0, 102, rules_test::makeUnitTypes(), rules_test::makeWeapons(), rulesMap, rulesTiles,
                       rules_test::makeUniformTerrFx(), rulesTrans, lof).result.ok)
            s.insert(102);
        return s;
    };
    // Renderer side: the same shape as the existing attackable-exclusion test above.
    IndexedImage mapBitsSheet = blankSheet(640, 480);
    mapBitsSheet.pixels[424 * 640 + 4] = 9;
    MapBitsSet mapBits = MapBitsSet::forTest(std::move(mapBitsSheet));
    UnitChromeSet chrome = blankChrome();
    UnitSpriteSet sprites = blankUnitSprites();
    SpreadTable unitTypes = miniUnitTypes();
    TileSet tiles = TileSet::forTest(miniTileInfo(), {blankSheet(640, 480)});
    ModifierCells mods = ModifierCells::forTest(blankSheet(70, 60));
    BattleModel model{makeRosterSet({})};
    Camera cam(3, 3);
    cam.scrollTo(0, 0);
    MapRenderer renderer(tiles, mods, sprites, mapBits, chrome, unitTypes);
    const std::unordered_map<int, int> reachable;  // nothing reachable: only the attack set un-shades
    const ScreenXY p = hexToScreen(cam, 1, 2);
    for (bool lof : {true, false}) {
        INFO("lineOfFire=" << lof);
        const auto set = attackable(lof);
        IndexedFramebuffer fb;
        fb.clear(0);
        renderer.renderUnits(fb, cam, model, &reachable, &set);
        CHECK(fb.pixel(p.x + 4, p.y + 4) == (lof ? 9 : 0));
    }
}
```

  Second case (P-13, mark 2 drawn distinctly), same layout, indirect weapon:

```cpp
TEST_CASE("renderUnits: an indirect target without LOS draws the mark-2 cell", "[stage14][line-of-fire]") {
    // 004b7a40 draws DAT_005a8da0 (MAPBITS (70,420,70,60) = cell (1,7)) for mark 2; mark 1 draws nothing.
    const std::string transTsv = rules_test::kTransFxHeader + "1\t1\t0\t0\tGrass\t\t\r\n32768\t4\t1\t1\tTree\t\t\r\n";
    const auto rulesTrans = parseTransFx(reinterpret_cast<const uint8_t*>(transTsv.data()), transTsv.size(), "TRANSFX.TXT");
    ScenarioMap rulesMap = rules_test::makeUniformMap(10, 10);
    rulesMap.hexes[size_t(1 * 10 + 4)].u2 = 32768;  // tree on 106 -> 102
    IndexedImage mapBitsSheet = blankSheet(640, 480);
    mapBitsSheet.pixels[424 * 640 + 4] = 9;    // cell (0,7): the shade tile
    mapBitsSheet.pixels[424 * 640 + 74] = 11;  // cell (1,7): the mark-2 tile
    MapBitsSet mapBits = MapBitsSet::forTest(std::move(mapBitsSheet));
    UnitChromeSet chrome = blankChrome();
    UnitSpriteSet sprites = blankUnitSprites();
    SpreadTable unitTypes = miniUnitTypes();
    TileSet tiles = TileSet::forTest(miniTileInfo(), {blankSheet(640, 480)});
    ModifierCells mods = ModifierCells::forTest(blankSheet(70, 60));
    BattleModel model{makeRosterSet({})};
    Camera cam(3, 3);
    cam.scrollTo(0, 0);
    MapRenderer renderer(tiles, mods, sprites, mapBits, chrome, unitTypes);
    const std::unordered_map<int, int> reachable;
    const std::unordered_set<int> attackable{102};  // an indirect weapon is never blocked (0xc cleared)
    const ScreenXY p = hexToScreen(cam, 1, 2);
    for (bool lof : {true, false}) {
        INFO("lineOfFire=" << lof);
        std::unordered_set<int> blind;
        if (attackRangeMark(106, 102, 5, /*weaponIndirect=*/true, lof, rulesMap, rulesTrans) ==
            AttackRangeMark::kIndirectBlind)
            blind.insert(102);
        IndexedFramebuffer fb;
        fb.clear(0);
        renderer.renderUnits(fb, cam, model, &reachable, &attackable, true, nullptr, &blind);
        CHECK(fb.pixel(p.x + 4, p.y + 4) == (lof ? 11 : 0));
    }
}
```

  Add the includes the cases need (`rules/attack_plan.h`, `rules/los.h`,
  `combat_test_util.h`) at the file top.

- [ ] **Step 5b: Implement mark 2 (P-13).** `map_bits.h`/`.cpp`:

```cpp
    // 004b7a40's mark-2 overlay DAT_005a8da0: render_LoadMapBits (00443dd0:232)
    // registers MAPBITS.LBM rect (70,420,70,60) -- the cell right of the shade tile.
    std::optional<CellRef> attackRangeIndirectBlind() const;

std::optional<CellRef> MapBitsSet::attackRangeIndirectBlind() const {
    if (!sheet_) return std::nullopt;
    return gridCell(sheet_.get(), 1, 7, HexGeometry::kCellW, HexGeometry::kCellH);
}
```

  `map_renderer.h`: append a LAST defaulted parameter to `renderUnits`
  (existing defaulted parameters keep their order):
  `const std::unordered_set<int>* indirectBlindHexes = nullptr`, documented as
  "00433150 mark 2 (an indirect weapon's in-range no-LOS target, Line of Fire
  on): drawn with `attackRangeIndirectBlind()` instead of being left
  unshaded". `map_renderer.cpp` shade site (:467-470):

```cpp
            if (reachableHexes && reachableHexes->find(hexId) == reachableHexes->end()) {
                const bool attackable = attackableHexes && attackableHexes->count(hexId);
                if (!attackable) {
                    if (const auto shade = mapBits_->moveRangeUnreachable()) blit(fb, *shade, pos.x, pos.y);
                } else if (indirectBlindHexes && indirectBlindHexes->count(hexId)) {
                    // 004b7a40 LAB_004b7be7: mark 2 -> DAT_005a8da0 (P-13).
                    if (const auto blind = mapBits_->attackRangeIndirectBlind()) blit(fb, *blind, pos.x, pos.y);
                }
            }
```

  `BattleScreenInput`: a member `std::optional<std::unordered_set<int>>
  indirectBlind_` and accessor `indirectBlindPtr()` mirroring
  `attackRangePtr()`; `recomputeMoveRange` fills it beside `atk`: for each
  accepted target, when `weaponIntCol(sel, weapons_, "Indirect?", 0) != 0` and
  `attackRangeMark(sel.hexId, u.hexId, weaponIntCol(sel, weapons_, "Range", 0),
  true, lineOfFireForRules(), model_.set.map, transFx_) ==
  AttackRangeMark::kIndirectBlind`, insert it; reset it wherever
  `attackRange_` resets. `BattleScreen::render` (:2260) keeps its existing
  arguments (spelling out the current `showVpFlags`/`animSprite` values) and
  appends `input_.indirectBlindPtr()` as the new last argument. Shell check:
  the T4 "never blocks an indirect weapon's shading" case additionally asserts
  `s.devIndirectBlindPtr()->count(509) == 1u` (add that one-line seam beside
  `devAttackRangePtr()`). Mutations: mark 2 drawn as mark 1 (skip the blit) →
  the second render case; `indirectBlind_` not filled → the shell assertion.

- [ ] **Step 6: Green, mutations, grinds, commit.** Run
  `[stage14][line-of-fire]`, full gates, grinds. Mutations: `0xc applied to
  indirect weapons` (pass `false` for weaponIndirect) → "never blocks
  indirect" rules and shell cases; `0xc before reach` (move the block above
  `withinWeaponReach`) → document as order-only if unobservable, otherwise
  kill with an out-of-range-and-blocked case whose expected reason is the
  0xb text; `preference ignored` (always on) → `lineOfFire=false` shell case;
  `message shown` (reason "Sir, …") → `reason.empty()` and hint checks;
  `range>1 guard removed` → equivalent for Range≤1 (adjacent is always
  visible), recorded as a justified exemption; `rules default on` → grinds
  diff (HARDEE1/BULL1 unchanged expected). Expected grind deltas: none for the
  attack grinds (default `lineOfFire=false`); AI combat-log grinds may change
  where an AI direct-fire battery lacks LOS (P-5) — explain each.

```sh
git add -- engine/src/rules/los.h engine/src/rules/los.cpp engine/src/rules/combat.h engine/src/rules/combat.cpp engine/src/rules/attack_plan.h engine/src/rules/attack_plan.cpp engine/src/shell/screens/battle_screen_input.h engine/src/shell/screens/battle_screen_input.cpp engine/src/shell/screens/battle_screen_attack.cpp engine/src/shell/screens/battle_screen.h engine/src/shell/screens/battle_screen.cpp engine/src/battle/map_bits.h engine/src/battle/map_bits.cpp engine/src/battle/map_renderer.h engine/src/battle/map_renderer.cpp engine/tests/line_of_fire_test.cpp engine/tests/indirect_fire_screen_test.cpp engine/tests/map_renderer_test.cpp engine/CMakeLists.txt
git commit -m 'feat: gate direct fire on terrain line of sight when Line of Fire is on' -m 'Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>
Claude-Session: https://claude.ai/code/session_01BtjkshijTBGC624jFrRBqp'
```

## Task 5: AI LOS sites

**Dispatch gate:** T3 approved; P-8, P-16, P-17 approved (P-17 REPLACED:
`00475980` is dead in the original — Andy acknowledged 2026-09-30, not
ported). Dispatched only after T4 is approved and integrated; branch from
that tip (grinds compare against it).
**Files:** modify `engine/src/rules/ai_planner.h` (comment beside
`findNearbyEnemyUnits` :392-394), `engine/src/rules/ai_planner.cpp`
(`scoreFriendlyHex` ranged branch :694-741); tests in
`engine/tests/ai_planner_test.cpp`. No `ai_turn_driver.cpp` or
`ai_turn_test.cpp` change. **Ledger:** S7-22 (no 4th nearest-opposing loop:
the LOS filter edits the existing richness loop only); S7-6 only if
`groupKey` (`ai_planner.cpp:52-55`) is touched — do not touch it.

- [ ] **Step 1: Failing test** (append to `ai_planner_test.cpp`, using that
  file's `makeAiMap`, its TERRFX/TRANSFX builders (`kAiTerrFxHeader`,
  `kAiTransFxHeader`) and `neutralPrefs()`; add one TRANSFX row
  `32768\t4\t1\t1\tTree` to a local copy of the context; the tree hex is
  marked with `u2 = 32768` (P-9/X-1), no TILEINFO row is needed):

```cpp
TEST_CASE("Ranged fire richness counts only enemies the candidate hex can see", "[stage14][ai-los]") {
    // Ranged unit (weapon 505, Range 5) at 101; candidate hex 402; enemy at 406
    // (distance 4, vertical line through 403/404/405). Tree (u2 = 32768) at 404 blocks.
    auto fixture = makeRangedLosFixture(/*tree=*/false);  // local helper: makeAiMap(9) + unit/enemy as above
    const int clear = scoreFriendlyHex(fixture.state, 0, 402, makeUnitTypes(), makeWeapons(), neutralPrefs(), fixture.ctx);
    auto blocked = makeRangedLosFixture(/*tree=*/true);
    const int dark = scoreFriendlyHex(blocked.state, 0, 402, makeUnitTypes(), makeWeapons(), neutralPrefs(), blocked.ctx);
    CHECK(clear - dark == 50);  // one enemy x (5 * 2 * 5), 00437f10 via 004333f0(candidate, enemy)
}
```

  Write the local fixture helper in the test file's anonymous namespace from
  the file's existing builders (unit type 9007 artillery for the gun, 9001
  infantry for the target; sides 0/1 so the richness loop counts the enemy).
  Red: richness difference 0.

- [ ] **Step 2: Implement.** In `scoreFriendlyHex`'s richness loop, replace
  the stale `:699-718` comment and add the LOS filter (unconditional; not
  gated by the preference):

```cpp
            if (hexDistance(hexId, v.hexId) <= range) {
                // 00437f10 -> 004333f0(candidate, enemy): caller order preserved; the
                // AI's LOS is unconditional (not the Line of Fire preference).
                if (mapCtx.map && mapCtx.transFx && !losHexToHex(hexId, v.hexId, *mapCtx.map, *mapCtx.transFx))
                    continue;
                ++firingRichness;
            }
```

  Replace `kUnpinnedField8` and its `:720-732` comment per P-16:
  `constexpr int kElevationTermUnported = 0;` with a comment that the term
  reads the candidate hex's `MapHex::elevGrid` (mhx.md field 6, `00436e90`:
  `((elev + richness*5)*2 + Prepared)*5 + …`), is map elevation rather than
  LOS, and stays unported by Andy's ruling pending the T8 issue; value and
  scoring unchanged. Add to `ai_planner.h` beside `findNearbyEnemyUnits`:

```cpp
// 00438030 (ranged target list) and 0043ae00 (group-ordering count): no port
// counterpart -- their callers (the ai_DrlRedirect* tree; 004a7460's group member
// sort) are unported (P-8). 00475980/00478310 are dead in the original: their only
// call sites sit in ai_DrlExecuteOrder's action 6/7 branch, which its own entry test
// already diverts to ai_DrlRedirectOrder (P-17, re/notes/ai.md Stage 14 T1).
```

- [ ] **Step 3: Green, mutations, grinds.** Mutations: `LOS filter removed` →
  richness `== 50`; `hex wrapper order swapped` (`losHexToHex(v.hexId,
  hexId)`) → recorded EQUIVALENT mutant (P-7: the LOS line and walk are
  reversal-symmetric, `los-symmetry.log`). AI combat-log grinds: record and
  explain every ATK/MOV delta (richness now LOS-filtered; P-5 deltas from T4
  if integrated). Commit:

```sh
git add -- engine/src/rules/ai_planner.h engine/src/rules/ai_planner.cpp engine/tests/ai_planner_test.cpp
git commit -m 'feat(ai): apply terrain line of sight at the original AI LOS sites' -m 'Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>
Claude-Session: https://claude.ai/code/session_01BtjkshijTBGC624jFrRBqp'
```

## Task 6: #10 rules — roll, scatter, multipliers, empty and friendly hexes

**Dispatch gate:** T5 approved and integrated; branch from that tip;
P-3, P-4, P-10, P-11, P-12, P-15 approved. **Files:** create
`engine/src/rules/indirect_fire.h`, `engine/src/rules/indirect_fire.cpp`,
`engine/tests/indirect_fire_test.cpp`; modify `engine/src/rules/combat.h`
(`FirePowerContext` :452-461, `AttackResult` fields, `AttackOptions`
:1570-1576, new `indirectTargetEligibility` declaration after
`attackEligibilityFrom`, new `calcAttackNumberAtHex` declaration beside
`calcAttackNumber` :1060-1063 whose own signature is NOT changed),
`engine/src/rules/combat.cpp` (`attackGates` :276-294, after the stack
multiplier :753-762, `attackSeverity` comment :855-857 only,
`calcAttackNumber` body :1335-1438 moved into a file-local core (P-10),
same-side comments :2750-2757 (P-12), `resolveAttack` legality/eligibility
:2005-2060 and the forward-loop context construction), `combat.h` same-side
comment :621-640 (P-12), `engine/CMakeLists.txt`.
**Ledger:** S11-1, S8-7, S11-4 (keep new logic in `indirect_fire.cpp`; the
`combat.cpp` delta is wiring), S7-15 PAID (adding one `FirePowerContext`
field is the fold's intended use), S10-2 (no new class resolver).

- [ ] **Step 1: Failing tests.** Create `engine/tests/indirect_fire_test.cpp`:

```cpp
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "combat_test_util.h"
#include "corpus_util.h"
#include "gamedata/gamedata_paths.h"
#include "rules/combat.h"
#include "rules/indirect_fire.h"

using namespace cwg2;
using namespace cwg2::rules_test;

namespace {
class SequenceRng final : public Rng {
public:
    explicit SequenceRng(std::vector<int> values) : values_(std::move(values)) {}
    int roll(int lo, int hi) override {
        calls.emplace_back(lo, hi);
        REQUIRE(next_ < values_.size());
        return values_[next_++];
    }
    std::vector<std::pair<int, int>> calls;
private:
    std::vector<int> values_;
    size_t next_ = 0;
};
SpreadTable weaponsWithIndirect(int range = 5) {
    SpreadTable t = makeWeapons();
    t.header.push_back("CanSee");
    t.header.push_back("Can't See");
    for (auto& r : t.rows) { r.push_back("0"); r.push_back("0"); }
    t.rows.push_back({"506", std::to_string(range), "200", "200", "2", "8", "1", "30", "24", "18", "12", "6", "3",
                      "100", "60"});
    return t;  // idx 3
}
struct Fx {
    ScenarioMap map = makeUniformMap(10, 10);
    TileInfoTable tiles;
    TransFxTable trans;
    BattleState state;
};
Fx fx(int gunHex, std::vector<std::pair<int, int>> others, std::vector<int> trees = {}) {
    Fx f;
    const std::string tileTsv =
        "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
        "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n"
        "1\t1\tGrass\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n";
    // X-1: no TILEINFO Tree row -- LOS keys MapHex::u2; this TILEINFO only feeds terrain lookups.
    f.tiles = parseTileInfo(reinterpret_cast<const uint8_t*>(tileTsv.data()), tileTsv.size(), "TILEINFO.TXT");
    const std::string transTsv = kTransFxHeader + "1\t1\t0\t0\tGrass\t\t\r\n" + "32768\t4\t1\t1\tTree\t\t\r\n";
    f.trans = parseTransFx(reinterpret_cast<const uint8_t*>(transTsv.data()), transTsv.size(), "TRANSFX.TXT");
    for (int t : trees) f.map.hexes[size_t(t / 100 * 10 + t % 100)].u2 = 32768;  // TRANSFX Tree key (P-9/X-1)
    BattleUnit gun;
    gun.side = 0; gun.hexId = gunHex; gun.unitTypeIdx = 4; gun.weaponIdx = 3;
    gun.men = gun.origMen = 100; gun.supply = 8; gun.mp = 5; gun.formation = 1;
    gun.stat7 = gun.stat8 = gun.stat9 = 90;
    f.state.addUnit(gun);
    for (const auto& [hex, side] : others) {
        BattleUnit u = gun;
        u.hexId = hex; u.side = side; u.unitTypeIdx = 0; u.weaponIdx = 0;
        f.state.addUnit(u);
    }
    return f;
}
}  // namespace

TEST_CASE("Scatter candidates: direction order, range limit, attacker hex, original on-map test",
          "[stage14][indirect]") {
    auto open = fx(202, {});
    CHECK(indirectScatterCandidates(open.state, 0, 205, weaponsWithIndirect(5), open.map) ==
          std::vector<int>{204, 305, 306, 206, 106, 105});
    CHECK(indirectScatterCandidates(open.state, 0, 205, weaponsWithIndirect(3), open.map) ==
          std::vector<int>{204, 305, 105});
    auto adjacent = fx(204, {});
    CHECK(indirectScatterCandidates(adjacent.state, 0, 205, weaponsWithIndirect(5), adjacent.map) ==
          std::vector<int>{305, 306, 206, 106, 105});
    auto edge = fx(505, {});
    CHECK(indirectScatterCandidates(edge.state, 0, 805, weaponsWithIndirect(5), edge.map) ==
          std::vector<int>{804, 806, 706, 705});  // col 9 > W-2 is off the original map
    auto oddTop = fx(505, {});
    // Target 301 (odd column, row 1): d0 (3,0) is dropped only by 00475620's odd-column
    // row>=1 rule; d5 (2,0) is distance 6 > Range 5.
    CHECK(indirectScatterCandidates(oddTop.state, 0, 301, weaponsWithIndirect(5), oddTop.map) ==
          std::vector<int>{400, 401, 302, 201});
}

TEST_CASE("Hit roll uses CanSee with LOS and Can't See without; a miss scatters with one more draw",
          "[stage14][indirect]") {
    {
        auto f = fx(202, {{205, 1}});
        SequenceRng rng({99});
        const IndirectShot s = rollIndirectShot(f.state, 0, 205, weaponsWithIndirect(), f.map, f.trans, rng);
        CHECK(s.los);
        CHECK(s.hit);             // 99 < CanSee 100
        CHECK(s.finalHexId == 205);
        CHECK(rng.calls == std::vector<std::pair<int, int>>{{0, 99}});
    }
    {
        auto f = fx(202, {{205, 1}}, {203});
        SequenceRng rng({60, 4});
        const IndirectShot s = rollIndirectShot(f.state, 0, 205, weaponsWithIndirect(), f.map, f.trans, rng);
        CHECK_FALSE(s.los);
        CHECK_FALSE(s.hit);       // 60 is not < Can't See 60
        CHECK(s.finalHexId == 106);  // candidates[4]
        CHECK(rng.calls == std::vector<std::pair<int, int>>{{0, 99}, {0, 5}});
    }
    {
        auto f = fx(202, {{205, 1}}, {203});
        SequenceRng rng({59});
        CHECK(rollIndirectShot(f.state, 0, 205, weaponsWithIndirect(), f.map, f.trans, rng).hit);
    }
}

TEST_CASE("Indirect multiplier table 0048e740:136-155", "[stage14][indirect]") {
    CHECK(indirectFireMultiplier(false, true, true) == 0.3);
    CHECK(indirectFireMultiplier(false, false, false) == 0.3);
    CHECK(indirectFireMultiplier(true, true, true) == 1.0);
    CHECK(indirectFireMultiplier(true, true, false) == 0.7);
    CHECK(indirectFireMultiplier(true, false, true) == 0.55);
    CHECK(indirectFireMultiplier(true, false, false) == 0.4);
}

TEST_CASE("FirePowerContext multiplier scales the deterministic firepower exactly", "[stage14][indirect]") {
    auto f = fx(202, {{205, 1}});
    FirePowerContext base;
    FirePowerContext scaled;
    scaled.indirectFireMultiplier = 0.7;
    const double a = firePowerDeterministic(f.state, 0, 1, makeUnitTypes(), weaponsWithIndirect(), makeUniformTerrFx(),
                                            f.trans, f.tiles, f.map, base);
    const double b = firePowerDeterministic(f.state, 0, 1, makeUnitTypes(), weaponsWithIndirect(), makeUniformTerrFx(),
                                            f.trans, f.tiles, f.map, scaled);
    CHECK(b == a * 0.7);
}

TEST_CASE("Indirect target eligibility: empty allowed, friendly refused, Line of Fire ignored",
          "[stage14][indirect]") {
    auto f = fx(202, {{206, 0}}, {203});
    const auto check = [&](int hex) {
        return indirectTargetEligibility(f.state, 0, hex, makeUnitTypes(), weaponsWithIndirect(), f.map, f.tiles,
                                         makeUniformTerrFx(), f.trans);
    };
    CHECK(check(205).ok);           // empty, no LOS (tree at 203); stat9 90 -> attack number 1.44 > 1.1
    CHECK_FALSE(check(206).ok);     // friendly-occupied
    const OrderResult far = check(208);  // distance 6 > Range 5 (0xb)
    CHECK_FALSE(far.ok);
    CHECK(far.beepOnly);            // 00490330 default: No_sir only
    CHECK(far.reason.empty());
}

TEST_CASE("00464e50 gates an indirect EMPTY target on the attack number (> 1.1), code 2 otherwise",
          "[stage14][indirect]") {
    // P-10: fx()'s gun is unit type idx 4 = class 7 and makeUniformTerrFx() has class-1 rows only, so
    // the terrain Morale term is unresolved -> 0; flat map; no leader. AN = stat9 * 0.8 * 0.02.
    const auto run = [](int stat9, bool occupied) {
        auto f = occupied ? fx(202, {{205, 1}}) : fx(202, {});
        f.state.units[0].stat9 = stat9;
        const double an = calcAttackNumberAtHex(f.state, 0, 205, makeUnitTypes(), weaponsWithIndirect(),
                                                makeUniformTerrFx(), f.trans, f.tiles, f.map);
        const OrderResult r = indirectTargetEligibility(f.state, 0, 205, makeUnitTypes(), weaponsWithIndirect(),
                                                        f.map, f.tiles, makeUniformTerrFx(), f.trans);
        return std::make_pair(an, r);
    };
    {
        const auto [an, r] = run(69, false);
        CHECK(an == Catch::Approx(1.104));
        CHECK(r.ok);
    }
    {
        const auto [an, r] = run(68, false);
        CHECK(an == Catch::Approx(1.088));
        CHECK_FALSE(r.ok);
        CHECK(r.reason == "This unit is so beat up, they wouldn't attack a chicken coop.");  // string 41
    }
    CHECK(run(74, false).second.ok);  // 1.184: passes 1.1 (a 1.2 threshold would refuse)
    CHECK(run(68, true).second.ok);   // occupied target: gate not applied (owner ruling)
}

TEST_CASE("Empty final hex: attack resolves with zero defenders", "[stage14][indirect]") {
    auto f = fx(202, {});
    const BattleState before = f.state;
    SequenceRng rng(std::vector<int>(64, 0));
    AttackOptions opts;
    opts.indirect = IndirectShot{/*aimed*/ 205, /*hit*/ true, /*final*/ 205, /*los*/ true, /*draws*/ 1};
    const AttackResult r = resolveAttack(f.state, 0, 205, makeUnitTypes(), weaponsWithIndirect(), makeUniformTerrFx(),
                                         f.trans, f.tiles, f.map, rng, nullptr, opts);
    CHECK(r.ok);
    CHECK(r.indirect);
    CHECK(r.defenderIdx == -1);
    CHECK(r.finalHexId == 205);
    CHECK(f.state.units[0].fired);
    CHECK(f.state.units[0].supply == before.units[0].supply - 1);
}

TEST_CASE("Scatter onto a friendly hex hits it and flags friendly fire", "[stage14][indirect]") {
    auto f = fx(202, {{205, 1}, {106, 0}});
    const int friendBefore = f.state.units[2].men;
    const int poolBefore = f.state.moralePool[0];
    StdRng rng(1);
    AttackOptions opts;
    opts.indirect = IndirectShot{205, false, 106, true, 2};
    const AttackResult r = resolveAttack(f.state, 0, 205, makeUnitTypes(), weaponsWithIndirect(), makeUniformTerrFx(),
                                         f.trans, f.tiles, f.map, rng, nullptr, opts);
    CHECK(r.ok);
    CHECK(r.friendlyFire);
    CHECK(f.state.units[2].men < friendBefore);
    CHECK(f.state.units[1].men == 100);  // the aimed enemy is untouched
    // P-12: every DAT_004f9ef8-suppressed site (00467c80 credit, roster +0xd4 counter,
    // g_DefendingUnitNum) has no port counterpart; the one ported consumer is
    // 00462190's param_1 = comboMoraleAndVp's attackerDefenderSameSide, now TRUE:
    // the attacker pool/VP write survives only when the attacker delta is negative.
    // Both units are side 0, so side 0's pool receives both writes.
    CHECK(f.state.moralePool[0] - poolBefore == r.defenderMoraleChange + std::min(r.attackerMoraleChange, 0));
}

TEST_CASE("Shipped indirect weapons: Indirect?/CanSee/Can't See columns", "[corpus][stage14][indirect]") {
    const auto root = test::corpusDataRoot();
    if (!std::filesystem::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const auto weapons = loadSpreadTable(paths.spreadDir() / "WEAPON.TXT");
    const auto rowOf = [&](int id) {
        for (size_t i = 0; i < weapons.rows.size(); ++i)
            if (cellIntAt(weapons, int(i), 0, -1) == id) return int(i);
        return -1;
    };
    for (const auto& e : std::vector<std::array<int, 4>>{
             {300, 2, 100, 60}, {301, 2, 100, 75}, {314, 2, 100, 50}, {350, 1, 85, 60}, {351, 1, 90, 70},
             {352, 1, 95, 80}, {451, 2, 100, 75}, {470, 1, 85, 60}, {700, 2, 100, 60}, {752, 1, 95, 80}}) {
        INFO("WEAPON " << e[0]);
        const int r = rowOf(e[0]);
        REQUIRE(r >= 0);
        CHECK(weapons.cellInt(r, "Indirect?") == e[1]);
        CHECK(weapons.cellInt(r, "CanSee") == e[2]);
        CHECK(weapons.cellInt(r, "Can't See") == e[3]);
    }
}
```

  Hand derivation (10x10 map, port axial `r = row - (col + (col&1))/2`):
  from 202, target 205's neighbours in `004747e0` order are 204 (d2), 305 (3),
  306 (4), 206 (4), 106 (4), 105 (3); from 505, 805's on-map neighbours are
  804/806/706/705 (col 9 > W−2 dropped); from 505, 301's are 300 (odd column
  row 0, dropped), 400 (5), 401 (4), 302 (4), 201 (5), 200 (6, dropped). T1
  re-checked all five literals against `004747e0`/`00475620` (P-3): all
  confirmed; the reviewer rejects computed expectations. Add `<array>`,
  `<algorithm>` and `<catch2/catch_approx.hpp>` includes. Red: stubs return the old
  behavior (`indirectTargetEligibility` = `canAttackHex`, no multiplier,
  `AttackOptions::indirect` ignored).

- [ ] **Step 2: Implement `indirect_fire.h`:**

```cpp
#pragma once

#include <vector>

#include "gamedata/game_set.h"
#include "gamedata/spread.h"
#include "gamedata/terrfx.h"
#include "rules/battle_state.h"
#include "rules/rng.h"

namespace cwg2 {

// The outcome of 00490430:90-108 for one indirect order.
struct IndirectShot {
    int aimedHexId = -1;
    bool hit = false;       // DAT_004f9ef4
    int finalHexId = -1;    // aimed hex, or the 00461ed0 scatter hex on a miss
    bool los = false;       // 00433350(attacker, aimed) used for the column choice
    int draws = 0;          // CRT-stream draws consumed (1 or 2)
    bool operator==(const IndirectShot&) const = default;
};

// WEAPON "Indirect?" (+0x90) != 0 -- every #10 gate tests != 0. The separate
// Indirect == 1 mortar cover rule (attackSeverity) is a different original test.
bool weaponIsIndirect(const BattleUnit& unit, const SpreadTable& weapons);
// 00475620: the original's playable test (row <= H-2, col <= W-2, odd column row >= 1).
bool originalHexOnMap(const ScenarioMap& map, int col, int row);
// 00461ed0's candidate list in 004747e0 direction order 0..5.
std::vector<int> indirectScatterCandidates(const BattleState& state, int attackerIdx, int targetHexId,
                                           const SpreadTable& weapons, const ScenarioMap& map);
// One draw rand()%100 < (LOS ? CanSee : Can't See); a miss draws rand()%n.
IndirectShot rollIndirectShot(const BattleState& state, int attackerIdx, int targetHexId, const SpreadTable& weapons,
                              const ScenarioMap& map, const TransFxTable& transFx, Rng& rng);
// 0048e740:136-155 (constants 4ea4b0/b8/c0/c8). Callers pass spotted = true under Full Visibility.
double indirectFireMultiplier(bool hit, bool spotted, bool los);
// String 407 (slot 0x1b4), empty title, button table 4 (P-15).
inline constexpr const char* kIndirectEmptyHexConfirmText =
    "Our fusillade might spook a few birds,\nSir, but we might better save our shells\n"
    "for an enemy as can shoot back!\n Are you sure you want to attack there?";

}  // namespace cwg2
```

  `indirect_fire.cpp` (includes `rules/combat.h`, `rules/los.h`,
  `rules/movement.h`):

```cpp
bool weaponIsIndirect(const BattleUnit& unit, const SpreadTable& weapons) {
    return weaponIntCol(unit, weapons, "Indirect?", 0) != 0;
}

bool originalHexOnMap(const ScenarioMap& map, int col, int row) {
    if (col < 0 || row < 0) return false;
    if (row > map.info.ysize - 2 || col > map.info.xsize - 2) return false;
    return !((col & 1) != 0 && row < 1);
}

std::vector<int> indirectScatterCandidates(const BattleState& state, int attackerIdx, int targetHexId,
                                           const SpreadTable& weapons, const ScenarioMap& map) {
    std::vector<int> out;
    if (attackerIdx < 0 || size_t(attackerIdx) >= state.units.size()) return out;
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    const int range = weaponIntCol(attacker, weapons, "Range", 0);
    for (const auto& [col, row] : hexNeighbors(targetHexId / 100, targetHexId % 100)) {
        if (!originalHexOnMap(map, col, row)) continue;  // 004747e0 -1 / 00475620
        const int hex = col * 100 + row;
        if (hexDistance(attacker.hexId, hex) > range || hex == attacker.hexId) continue;
        out.push_back(hex);
    }
    return out;
}

IndirectShot rollIndirectShot(const BattleState& state, int attackerIdx, int targetHexId, const SpreadTable& weapons,
                              const ScenarioMap& map, const TransFxTable& transFx, Rng& rng) {
    IndirectShot shot;
    shot.aimedHexId = shot.finalHexId = targetHexId;
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    shot.los = losUnitToHex(state, attackerIdx, targetHexId, map, transFx);
    const int pct = weaponIntCol(attacker, weapons, shot.los ? "CanSee" : "Can't See", 0);  // +0x94 / +0x98
    ++shot.draws;
    shot.hit = rng.roll(0, 99) < pct;  // rand() % 100 < pct
    if (shot.hit) return shot;
    const std::vector<int> candidates = indirectScatterCandidates(state, attackerIdx, targetHexId, weapons, map);
    if (candidates.empty()) return shot;  // P-3 bound (unreachable on shipped maps): no draw, aimed hex stands
    ++shot.draws;
    shot.finalHexId = candidates[size_t(rng.roll(0, int(candidates.size()) - 1))];  // rand() % n
    return shot;
}

double indirectFireMultiplier(bool hit, bool spotted, bool los) {
    if (!hit) return 0.3;                  // _DAT_004ea4b0
    if (spotted) return los ? 1.0 : 0.7;   // _DAT_004ea4b8
    return los ? 0.55 : 0.4;               // _DAT_004ea4c8 / _DAT_004ea4c0
}
```

- [ ] **Step 3: Wire `combat.{h,cpp}`.** `combat.h`: `#include
  "rules/indirect_fire.h"`; `FirePowerContext` gains
  `double indirectFireMultiplier = 1.0;  // 0048e740:136-155, forward indirect shots only`;
  `AttackOptions` gains `std::optional<IndirectShot> indirect;`;
  `AttackResult` gains:

```cpp
    // Stage 14 #10: an IndirectShot drove this resolution.
    bool indirect = false;
    bool indirectHit = false;
    int aimedHexId = -1;
    int finalHexId = -1;
    bool friendlyFire = false;  // DAT_004f9ef8: final hex's first occupant is the attacker's side
```

  and the declaration:

```cpp
// 00490430's legality ladder for an indirect weapon's AIMED hex: side/fired/
// supply/unlimber (attackGates with empty targets allowed), not friendly-
// occupied (004161e0 never attacks a friendly hex), reach (0xb), Attack MP
// (1), 00464e50 for an empty hex (P-10). Line of Fire never applies (0xc
// cleared for indirect weapons). Enemy-occupied aimed hexes use the full
// attackEligibilityFrom with lineOfFire=false.
OrderResult indirectTargetEligibility(const BattleState& state, int attackerIdx, int aimedHexId,
                                      const SpreadTable& unitTypes, const SpreadTable& weapons,
                                      const ScenarioMap& map, const TileInfoTable& tileInfo,
                                      const TerrFxTable& terrFx, const TransFxTable& transFx);
```

  `combat.cpp`: `attackGates` gains `bool allowEmptyTarget = false` and
  replaces its two occupancy lines with:

```cpp
    const std::vector<int>& occupants = state.unitsAt(targetHexId);
    if (occupants.empty()) {
        if (!allowEmptyTarget) return {{false, ""}, 0};
    } else if (state.units[size_t(occupants[0])].side == attacker.side) {
        return {{false, ""}, 0};
    }
```

  `indirectTargetEligibility`:

```cpp
OrderResult indirectTargetEligibility(const BattleState& state, int attackerIdx, int aimedHexId,
                                      const SpreadTable& unitTypes, const SpreadTable& weapons,
                                      const ScenarioMap& map, const TileInfoTable& tileInfo,
                                      const TerrFxTable& terrFx, const TransFxTable& transFx) {
    if (!attackerIndexValid(state, attackerIdx) || !hexAt(map, aimedHexId)) return {false, ""};
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    if (!weaponIsIndirect(attacker, weapons)) return {false, ""};
    if (!state.unitsAt(aimedHexId).empty())
        return attackEligibilityFrom(state, attackerIdx, attacker.hexId, attacker.mp, aimedHexId, unitTypes, weapons,
                                     map, tileInfo, terrFx, transFx, /*lineOfFire=*/false);
    const AttackGatesResult gates =
        attackGates(state, attackerIdx, aimedHexId, unitTypes, weapons, /*allowEmptyTarget=*/true);
    if (!gates.result.ok) return gates.result;
    if (!withinWeaponReach(attacker.hexId, aimedHexId, gates.range))
        return {false, "", /*beepOnly=*/true};  // 0xb -> 00490330 default: No_sir only, no message
    const AttackMpPreview mp = computeAttackMpCostPreview(aimedHexId, attacker.formation, attacker.mp,
                                                          attacker.unitTypeIdx, unitTypes, map, tileInfo, terrFx,
                                                          transFx, gates.range);
    if (!mp.ok) return {false, mp.reason};
    // 00490430:64-68 -> 00464e50 (P-10; owner ruling: indirect empty-hex targets only).
    // Range > 1 -> threshold 1.1; an empty hex has no troops, so failing the number is code 2.
    constexpr double kRangedAttackNumberFloor = 1.1;  // 0x3ff199999999999a
    if (!(calcAttackNumberAtHex(state, attackerIdx, aimedHexId, unitTypes, weapons, terrFx, transFx, tileInfo, map) >
          kRangedAttackNumberFloor))
        return {false, "This unit is so beat up, they wouldn't attack a chicken coop."};  // string 41
    return {true, ""};
}
```

  `calcAttackNumberAtHex` (P-10): declare beside `calcAttackNumber` in
  `combat.h`:

```cpp
// 00464e50's own read: combat_DrlCalcAttackNumber(unit, targetHex, unit's hex, 4, 0) --
// the same formula as calcAttackNumber, keyed by a HEX (no opponent unit needed).
double calcAttackNumberAtHex(const BattleState& state, int unitIdx, int targetHexId, const SpreadTable& unitTypes,
                             const SpreadTable& weapons, const TerrFxTable& terrFx, const TransFxTable& transFx,
                             const TileInfoTable& tileInfo, const ScenarioMap& map);
```

  and implement it by moving `calcAttackNumber`'s body into a file-local
  `attackNumberCore(state, unitIdx, targetHexId, unitTypes, weapons, terrFx,
  transFx, tileInfo, map, indirectFire, rallyRollBonus, ownHexOverride)` that
  reads `targetHexId` wherever the body read `opponent.hexId`;
  `calcAttackNumber` forwards `state.units[size_t(opponentIdx)].hexId` with
  its own trailing arguments, and `calcAttackNumberAtHex` forwards
  `(targetHexId, /*indirectFire=*/false, 0, -1)` — byte-identical for every
  existing caller (S11-1: no parameter is added to `calcAttackNumber`).
```

  In `firePowerCore`, after the stack multiplier block (`:753-762`):
  `firePowerD *= context.indirectFireMultiplier;`. In `resolveAttack`:
  (1) legality: when `opts.indirect`, call `indirectTargetEligibility` on
  `opts.indirect->aimedHexId` instead of `canAttackHex`, skip the
  `attackEligibilityFrom` preflight, then set the resolution hex
  `targetHexId = opts.indirect->finalHexId` (shadow the parameter with a local
  `resolveHexId`; never re-run the ordinary gates against the final hex);
  (2) record `result.indirect/indirectHit/aimedHexId/finalHexId`;
  (3) if the final hex has no live occupant, apply exactly the P-4 attacker
  effects through the existing success-tail code (extract a local helper from
  the existing tail rather than copying it) and return `ok = true`,
  `defenderIdx = -1`; (4) otherwise `result.friendlyFire` per P-12; build the
  forward-loop `FirePowerContext` with
  `indirectFireMultiplier = indirectFireMultiplier(shot.hit, true, losUnitToHex(state, attackerIdx, finalHex, map, transFx))`;
  the return-fire context is untouched (counter-fire multipliers are #11, out
  of scope); (5) P-12: no suppression site has a port counterpart, so nothing
  is skipped; correct the stale same-side text at `combat.h:621-640` and
  `combat.cpp:2750-2757` ("always false … an attack only ever targets an
  enemy-occupied hex") — it is true on friendly fire. Correct the `:855-857`
  comment: `+0x90` = "Indirect?" is confirmed (`loader_ReadWeaponTable`
  `00406960` case 0x12, re/notes/combat.md Stage 14 T1).

- [ ] **Step 4: Green, mutations, grinds.** Run `[stage14][indirect]`, the
  corpus filter, full gates. Mutations: `wrong column` (CanSee/Can't See
  swapped) → second and third roll blocks; `miss multiplier 1.0` → table case;
  `spotted/no-LOS 0.55` → table case; `candidate filter: range ignored` →
  Range 3 case; `attacker hex kept` → adjacent case; `on-map uses hexAt bounds`
  → edge and odd-top cases; `declined-shot draws dropped` belongs to T7;
  `scatter draw on n==0` → recorded exemption (P-3: unreachable on every
  shipped map size/range, `scatter-n0.log`); P-10 gate dropped → stat9 68
  empty case; threshold 1.2 → stat9 74 case; gate applied to occupied
  targets → occupied stat9 68 case; `>=` for `>` → recorded equivalent (no
  integer stat9 reaches exactly 1.1 with a zero Morale term); reach failure
  given a message → the `far` beepOnly/empty-reason checks; same-side flag
  forced false → the friendly-fire pool assertion (record the literal deltas);
  `multiplier applied before stack multiplier` → equivalent (commutative),
  recorded; `friendly hex refused` → friendly-fire case;
  `empty final hex rejected` → empty-hex case. Scope check (no mutant): `rg -n
  indirectFireMultiplier engine/src` shows the field set only in the forward
  loop; the return-fire context is untouched (#11). Grinds: attack
  grinds byte-identical (no `IndirectShot` is supplied by `resolveAttack`'s
  direct callers); AI grinds unchanged (shell not yet wired). **RNG
  consequence (record in the evidence index):** the roll and scatter draws use
  `BattleScreen::rng_` per the `00466b80` precedent, so from T7 onward the
  gameplay stream's order changes for indirect attacks only; T6 states this
  and T7's AI grind comparison attributes every resulting delta to it.
  Commit:

```sh
git add -- engine/src/rules/indirect_fire.h engine/src/rules/indirect_fire.cpp engine/src/rules/combat.h engine/src/rules/combat.cpp engine/tests/indirect_fire_test.cpp engine/CMakeLists.txt
git commit -m 'feat(rules): resolve indirect fire roll, scatter and multipliers (#10)' -m 'Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>
Claude-Session: https://claude.ai/code/session_01BtjkshijTBGC624jFrRBqp'
```

## Task 7: #10 shell — empty-hex targeting, consent modal, AI auto-Yes

**Dispatch gate:** T6 approved and integrated (T4 and T6 already in the
tip); P-2, P-4, P-5, P-14, P-15 approved; branch from that tip.
**Files:** modify `engine/src/shell/screens/battle_screen_input.h`
(`PendingStackChoiceAttack` :195-…, new pending struct beside
`PendingChargeAttack` :265-276, declarations near `issueAttackOrder` :210),
`battle_screen_input.cpp` (`issueMoveOrder` :95-156 `silentRejection`
parameter and its `:131-146` deferred-modal comment (P-2); `handleMapLeftClick`
:360-363),
`battle_screen_attack.cpp` (`finalizeAttack` signature :45-65,
`resolvePendingStackChoiceAttack` :160-165, `issueAttackOrder` :167-185, new
functions), `engine/src/shell/screens/battle_screen.h` (`ModalKind` :757,
open/dismiss declarations beside `openChargeModal` :793, seams beside
`chargeModal()` :336-339), `battle_screen.cpp` (`closeModal` switch
:1212-1219, `renderOpenModal` switch, `handleEvent` modal switch :1786-1810,
left-click dispatch :2029-2037, `onStackChoiceModalDismissed` :1305-1311,
`devIssueAttack` three-way dispatch in the header :240-248 and the P-14
seams `devFinishIndirectShot`/`devPendingStackChoiceHex` beside it,
`buildCombatPresentationInput` :764-…, `presentAttackResult` zero-defender
branch per P-4); `engine/src/rules/presentation.h` (`CombatPresentationInput`
:73-…, new `hasDefender` field) and `engine/src/rules/presentation.cpp`
(`buildCombatPresentation` :130-165) (P-4); tests in
`engine/tests/indirect_fire_screen_test.cpp` and
`engine/tests/presentation_test.cpp` (P-4 case). **Ledger:** S7-2, S7-9, S9-5
(battle_screen.h touch), S10-5 (new modal through the fold + pixel render
test), S11-4 (battle_screen.cpp growth), S7-6 only if `battle_screen.cpp:664-668`
is touched (it must not be), S9-2 (no save field — the pending request is
transient UI state like `pendingChargeAttack_`).

- [ ] **Step 1: Failing tests** (append to `indirect_fire_screen_test.cpp`;
  `makeArtilleryModel` from T4 with weapon 506):

```cpp
TEST_CASE("Empty-hex click with an indirect weapon moves first, then asks", "[stage14][indirect-screen]") {
    Harness h(kWeaponTextIndirect);
    installTrees(h);
    BattleScreen s(makeArtilleryModel(506, /*tree=*/false));
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    // 508 is empty and within Range 5; the deployed gun has no legal move there (Move 0 for class 7 rows absent).
    const auto saved = s.buildSaveGame();
    s.handleEvent(h.ctx, leftClickHex(*s.camera(), 5, 8));
    REQUIRE(s.indirectFireModalOpen());
    CHECK(s.indirectFireModal()->message() == kIndirectEmptyHexConfirmText);
    CHECK(s.buildSaveGame().rngState == saved.rngState);  // no draw before the answer
}

TEST_CASE("No on the empty-hex modal returns silently but still consumed the draws", "[stage14][indirect-screen]") {
    Harness h(kWeaponTextIndirect);
    installTrees(h);
    BattleScreen s(makeArtilleryModel(506, false));
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    s.handleEvent(h.ctx, leftClickHex(*s.camera(), 5, 8));
    REQUIRE(s.indirectFireModalOpen());
    const BattleState before = s.model().state;
    const auto saved = s.buildSaveGame();
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));  // No
    CHECK_FALSE(s.indirectFireModalOpen());
    CHECK(s.model().state == before);
    CHECK(s.buildSaveGame().rngState != saved.rngState);  // 00490430:90-108 ran before code 10
    CHECK_FALSE(s.turnModalOpen());
}

TEST_CASE("Yes on the empty-hex modal resolves the shot", "[stage14][indirect-screen]") {
    Harness h(kWeaponTextIndirect);
    installTrees(h);
    BattleScreen s(makeArtilleryModel(506, false));
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    s.handleEvent(h.ctx, leftClickHex(*s.camera(), 5, 8));
    REQUIRE(s.indirectFireModalOpen());
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // Yes
    CHECK_FALSE(s.indirectFireModalOpen());
    CHECK(s.model().state.units[0].fired);
}

TEST_CASE("An AI-controlled indirect battery auto-answers Yes without a modal", "[stage14][indirect-screen]") {
    Harness h(kWeaponTextIndirect);
    installTrees(h);
    BattleModel m = makeArtilleryModel(506, false);
    m.aiControlled[0] = true;
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    const AttackResult r = s.devIssueAttack(h.ctx, 5, 8);
    CHECK_FALSE(s.indirectFireModalOpen());
    CHECK(r.ok);
    CHECK(r.indirect);
    CHECK(s.model().state.units[0].fired);
}

TEST_CASE("An enemy-occupied target fires without the modal and records the shot", "[stage14][indirect-screen]") {
    Harness h(kWeaponTextIndirect);
    installTrees(h);
    BattleScreen s(makeArtilleryModel(506, /*tree=*/true));  // no LOS: Can't See column
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    const AttackResult r = s.devIssueAttack(h.ctx, 5, 9);
    CHECK_FALSE(s.indirectFireModalOpen());
    CHECK(r.ok);
    CHECK(r.indirect);
    CHECK(r.aimedHexId == 509);
}

TEST_CASE("render() draws the open indirect-fire modal (S10-5 rule)", "[stage14][indirect-screen]") {
    Harness h(kWeaponTextIndirect);
    installTrees(h);
    cwg2::test::installMenuFont(h.ctx);
    BattleScreen s(makeArtilleryModel(506, false));
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    const auto countIndex = [](const IndexedFramebuffer& f, uint8_t idx) {
        int n = 0;
        for (int y = 0; y < IndexedFramebuffer::kHeight; ++y)
            for (int x = 0; x < IndexedFramebuffer::kWidth; ++x)
                if (f.pixel(x, y) == idx) ++n;
        return n;
    };
    IndexedFramebuffer before;
    s.render(h.ctx, before);
    REQUIRE(countIndex(before, 63) == 0);
    s.handleEvent(h.ctx, leftClickHex(*s.camera(), 5, 8));
    REQUIRE(s.indirectFireModalOpen());
    IndexedFramebuffer open;
    s.render(h.ctx, open);
    CHECK(countIndex(open, 63) > 100);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));
    IndexedFramebuffer closed;
    s.render(h.ctx, closed);
    CHECK(countIndex(closed, 63) == 0);
}
```

  Copy `leftClickHex` from `charge_screen_test.cpp:155-158` into this file's
  anonymous namespace (a third consumer would justify promoting it to
  `battle_screen_test_util.h`; record that decision). If the 508 move is in
  fact legal under the Harness TERRFX, pick an empty in-range hex the
  deployed gun cannot enter and state why. `ConfirmModal::message()` must be
  the existing accessor name (read `confirm_modal.h`; if it differs, use it).
  Red: no modal opens; the AI/enemy cases have `r.indirect == false`.

- [ ] **Step 2: Implement input.** `battle_screen_input.h`:

```cpp
    struct PendingIndirectFire {
        int unitIdx = -1;
        int aimedHexId = -1;
        BattleUnit attackerAtRequest;
        int currentSideAtRequest = 0;
    };
    const std::optional<PendingIndirectFire>& pendingIndirectFire() const { return pendingIndirectFire_; }
    // 00490430:75-108 for an indirect weapon: legality on the aimed hex, the
    // empty-hex consent (human) or auto-Yes (AI, 00477660 case 0x77), the
    // roll/scatter, the fish-in-barrel choice on the FINAL hex (P-14), resolve.
    AttackResult issueIndirectFireOrder(int toHexId);
    // Both answers draw first (code 10 is returned after the draws); No is silent.
    AttackResult resolvePendingIndirectFire(bool yes);
```

  plus `std::optional<PendingIndirectFire> pendingIndirectFire_;`, a
  `std::optional<IndirectShot> indirectShot;` member on
  `PendingStackChoiceAttack`, and a trailing
  `const std::optional<IndirectShot>& indirect = std::nullopt` parameter on
  `finalizeAttack` that sets `opts.indirect`. `battle_screen_attack.cpp`:

```cpp
AttackResult BattleScreenInput::issueIndirectFireOrder(int toHexId) {
    if (!model_.selectedUnit) return {};
    const int unitIdx = *model_.selectedUnit;
    if (unitIdx < 0 || size_t(unitIdx) >= model_.state.units.size()) return {};
    const BattleUnit& sel = model_.state.units[size_t(unitIdx)];
    if (sel.side != model_.state.currentSide) return {};
    clearChargeArmed(sel.side);  // "any attack by the unit clears"
    const OrderResult legal = indirectTargetEligibility(model_.state, unitIdx, toHexId, unitTypes_, weapons_,
                                                        model_.set.map, tileInfo_, terrFx_, transFx_);
    if (!legal.ok) return rejectAttackPlan(legal);
    const bool ai = model_.aiControlled[size_t(sel.side)];
    if (model_.state.unitsAt(toHexId).empty() && !ai) {
        pendingIndirectFire_ = PendingIndirectFire{unitIdx, toHexId, sel, model_.state.currentSide};
        return {};  // caller checks pendingIndirectFire() first
    }
    return fireIndirect(unitIdx, toHexId);
}

AttackResult BattleScreenInput::resolvePendingIndirectFire(bool yes) {
    if (!pendingIndirectFire_) return {};
    const PendingIndirectFire pending = *pendingIndirectFire_;
    pendingIndirectFire_.reset();
    if (model_.state.currentSide != pending.currentSideAtRequest ||
        model_.state.units[size_t(pending.unitIdx)] != pending.attackerAtRequest)
        return {};  // port-only defensive path: nothing can intervene while the modal is open
    const IndirectShot shot = rollIndirectShot(model_.state, pending.unitIdx, pending.aimedHexId, weapons_,
                                               model_.set.map, transFx_, rng_);
    if (!yes) return {};  // code 10: 00490330 case 10, silent
    return finishIndirect(pending.unitIdx, shot);
}

// private helpers
AttackResult BattleScreenInput::fireIndirect(int unitIdx, int aimedHexId) {
    const IndirectShot shot =
        rollIndirectShot(model_.state, unitIdx, aimedHexId, weapons_, model_.set.map, transFx_, rng_);
    return finishIndirect(unitIdx, shot);
}

AttackResult BattleScreenInput::finishIndirect(int unitIdx, const IndirectShot& shot) {
    const StackChoiceModal which = stackChoiceRequired(model_.state, unitIdx, shot.finalHexId, unitTypes_, weapons_);
    if (which != StackChoiceModal::kNone) {
        if (model_.aiControlled[size_t(model_.state.units[size_t(unitIdx)].side)])
            return finalizeAttack(unitIdx, shot.aimedHexId, StackTargetChoice::kBothUnits, false, 0, shot);
        pendingStackChoiceAttack_ = PendingStackChoiceAttack{unitIdx, shot.finalHexId, which, shot};
        return {};
    }
    return finalizeAttack(unitIdx, shot.aimedHexId, StackTargetChoice::kNone, false, 0, shot);
}
```

  `resolvePendingStackChoiceAttack`: when `pending.indirectShot` is set, call
  `finalizeAttack(pending.unitIdx, pending.indirectShot->aimedHexId, choice,
  false, 0, pending.indirectShot)` instead of re-planning (no re-roll).
  `issueAttackOrder`: after the selection/side checks, `if
  (weaponIsIndirect(sel, weapons_)) return issueIndirectFireOrder(toHexId);`
  before the stack-choice query. P-2: `battle_screen_input.h` declares
  `OrderResult issueMoveOrder(int toHexId, bool silentRejection = false);`;
  in `issueMoveOrder` the `!result.ok` branch calls `rejectHint(result.reason,
  "No, sir")` only when `!silentRejection`, and its `:131-146` comment gains
  one line: the indirect empty-hex path suppresses feedback for a deployed gun
  exactly as `004161e0` clears `param_7` (the `0x66` modal itself stays
  unported). `handleMapLeftClick`'s empty-hex tail:

```cpp
    const BattleUnit* sel =
        model_.selectedUnit ? &model_.state.units[size_t(*model_.selectedUnit)] : nullptr;
    const bool indirect = sel && weaponIsIndirect(*sel, weapons_);
    // 004161e0:416903-416958: a deployed indirect unit validates the move with the
    // feedback flag cleared (no No_sir / 0x66 modal), then falls through to the attack.
    const OrderResult moved = issueMoveOrder(hexId, /*silentRejection=*/indirect && sel->formation == 1);
    if (moved.ok || !indirect) return std::nullopt;
    // 00490430:50-53 code 10 (formation 0 && Form Change): 00490330 case 10 is silent.
    if (sel->formation == 0 && unitCanChangeFormation(*sel, unitTypes_)) return std::nullopt;
    return issueIndirectFireOrder(hexId);
```

  (match the existing `PendingStackChoiceAttack` aggregate field order when
  adding `indirectShot` last; update its two existing initializers.)

- [ ] **Step 3: Implement the modal through the S10-5 fold.**
  `battle_screen.h`: add `kIndirectFire` to `ModalKind`; declare
  `void openIndirectFireModal(); void onIndirectFireModalDismissed(AppContext& ctx);`;
  seams `bool indirectFireModalOpen() const { return openModal_ == ModalKind::kIndirectFire; }`
  and `const ConfirmModal* indirectFireModal() const { return openModal_ == ModalKind::kIndirectFire ? confirmModal_.get() : nullptr; }`;
  place a one-line SaveGame/BattleScreenRestore cross-reference comment if
  S9-5 is paid here, and record S7-2/S7-9 disposition (watch rechecked; not
  folded unless the reviewer finds the seam region grew past its forcing
  point). `battle_screen.cpp`:

```cpp
void BattleScreen::openIndirectFireModal() {
    if (!input_.pendingIndirectFire()) return;
    // FUN_00483e50(0x77, 3, 4, "" /*DAT_004ed22c*/, string 407): empty title, Yes/No.
    openConfirmModal(ModalKind::kIndirectFire, std::make_unique<ConfirmModal>(kIndirectEmptyHexConfirmText));
}

void BattleScreen::onIndirectFireModalDismissed(AppContext& ctx) {
    const bool yes = confirmModal_->confirmed();
    closeModal();
    const AttackResult r = input_.resolvePendingIndirectFire(yes);
    if (!yes) return;  // code 10: silent
    if (input_.pendingStackChoiceAttack()) {
        openStackChoiceModal();
        return;
    }
    presentAttackResult(ctx, r);
}
```

  Add `case ModalKind::kIndirectFire:` beside `kCharge` in `closeModal`
  (resets `confirmModal_`), `renderOpenModal`, and `handleEvent`'s modal
  switch (dispatching to `onIndirectFireModalDismissed`). In the left-click
  dispatch (`:2029-2037`) and `devIssueAttack`'s header dispatch, check
  `input_.pendingIndirectFire()` → `openIndirectFireModal()` before the
  stack-choice/charge checks. P-4 (zero defenders): the original still plays
  the Attacker-fires clip (`0048e740:95`) but shows no Morale/VPs or
  after-combat report (`00462190`, `0048f7a0` need a defender).
  `presentation.h`: `CombatPresentationInput` gains
  `bool hasDefender = true;  // false: 0048e740 with zero defenders`;
  `presentation.cpp` `buildCombatPresentation` begins:

```cpp
    if (!input.hasDefender) {  // 0048e740:95 only; 00462190/0048f7a0 need a defender
        std::vector<PresentationStep> steps;
        if (input.enabled)
            tryAddClip(steps, video, variantRng, input.attackerSide, input.attackerUnitType,
                       VideoAction::kAttackerFires, input.attackerHexTerrain);
        return steps;
    }
```

  `buildCombatPresentationInput` sets `input.hasDefender = result.defenderIdx
  >= 0`; `presentAttackResult` for `result.ok && result.defenderIdx < 0` logs
  the ATK line, plays the returned steps (the clip, if any) and opens no
  casualty table and no Morale/VPs modal; an empty step list must leave no
  modal pending. `finalizeAttack`'s kAttack + kArtyShellImpact sounds are
  unchanged. `onStackChoiceModalDismissed` already routes a resumed attack to
  `presentAttackResult`. Append to `presentation_test.cpp`:

```cpp
TEST_CASE("buildCombatPresentation with zero defenders: Attacker-fires only, no modal [RE 0048e740:95]") {
    const VideoTable video = makeFullVideoTable();
    CombatPresentationInput in = baseInput();
    in.dispatch = CombatDispatch::kRangedMutual;
    in.hasDefender = false;
    FixedVariantRng rng(0);
    const std::vector<PresentationStep> steps = buildCombatPresentation(in, video, rng);
    REQUIRE(steps.size() == 1);
    CHECK(steps[0].kind == PresentationStepKind::kClip);
    CHECK(steps[0].clipFilename == clipName(kAtk, VideoAction::kAttackerFires, VideoTerrain::kWoods));  // e74
    in.enabled = false;
    CHECK(buildCombatPresentation(in, video, rng).empty());  // no trailing kModal (00462190/0048f7a0 gated)
}
```

  P-2 shell cases (append to `indirect_fire_screen_test.cpp`): (a) in "moves
  first, then asks", capture `s.hud().messageText()` before the click and
  assert it is unchanged afterwards (no "No, sir" hint for the deployed gun);
  (b) an undeployed gun (`m.state.units[0].formation = 0;
  m.state.units[0].mp = 0;` so the move cannot succeed) clicking empty 508
  opens no modal, leaves `s.model().state` unchanged and consumes no RNG draw
  (`buildSaveGame().rngState` equal) — the No_sir move rejection is expected.
  P-14 case (fish-in-barrel on the FINAL hex). Change `makeArtilleryModel`'s
  last parameter to `std::vector<int> unionHexes = {509}` (Union ids 2, 3, …
  in order; T4's calls are unchanged) and build
  `makeArtilleryModel(506, /*tree=*/true, {508, 509, 509})`: the 506 gun at
  505 (deployed), one Union unit aimed at 508, two Union units stacked at
  509, the tree (`u2 = 32768`) at 507 so 505→508 has no LOS. From 505 the
  scatter candidates of 508 in `004747e0` order are
  `{507, 607, 608, 509, 408, 407}` (all on the 30×30 map, all within Range 5);
  index 3 = 509. Make `BattleScreenInput::finishIndirect(int unitIdx, const
  IndirectShot&)` public (documented as the shot-injection point) and add two
  one-line dev seams beside `devIssueAttack` (S7-9 watch):
  `AttackResult devFinishIndirectShot(AppContext& ctx, const IndirectShot& shot)`
  — calls `input_.finishIndirect(0, shot)` then the same pending dispatch
  `devIssueAttack` uses (stack choice → `openStackChoiceModal()`, else
  `presentAttackResult`) — and `int devPendingStackChoiceHex() const`
  (`input_.pendingStackChoiceAttack()->toHexId`, or −1). Test:
  `s.devFinishIndirectShot(h.ctx, IndirectShot{508, false, 509, false, 2});`
  `REQUIRE(s.stackChoiceModalOpen()); CHECK(s.devPendingStackChoiceHex() ==
  509);` then answer the modal (Enter) and assert the resolved result has
  `aimedHexId == 508`, `finalHexId == 509`, at least one 509 unit lost men and
  the 508 unit's men are unchanged (no re-roll re-aims at 508).
  `attack before move` case (literal): `makeArtilleryModel(506, false)` with
  `m.state.units[0].formation = 0` (limbered, mobile); after Enter,
  `REQUIRE(s.devMoveRangePtr()->count(506) == 1)` (precondition: 506 is a
  legal move — if the Harness TERRFX lacks the gun's formation-0 row, add it
  to the test's TERRFX override); left-click 506; `CHECK(s.model().state.
  units[0].hexId == 506)` and `CHECK_FALSE(s.indirectFireModalOpen())`.

- [ ] **Step 4: Green, mutations, grinds.** Run `[stage14][indirect-screen]`,
  `[stage14]`, full gates, all grinds. Mutations: `declined-shot draws dropped`
  (return before `rollIndirectShot` on No) → "No … consumed the draws";
  `modal shown to AI` → AI auto-Yes case; `attack before move` (indirect
  branch first in `handleMapLeftClick`) → the literal `attack before move`
  case above (unit stays at 505); `roll before modal` → "moves first, then asks" RNG assertion;
  `fish-in-barrel on aimed hex` → the P-14 case above; `silentRejection`
  forced false → P-2 case (a); code-10 guard removed → P-2 case (b);
  `hasDefender ignored` → the presentation zero-defender case (the default-
  Union counter-fire clip and trailing `kModal` appear); `render case
  missing` → the render test.
  Record AI grind deltas (AI indirect batteries now roll/scatter, P-5).

```sh
git add -- engine/src/shell/screens/battle_screen_input.h engine/src/shell/screens/battle_screen_input.cpp engine/src/shell/screens/battle_screen_attack.cpp engine/src/shell/screens/battle_screen.h engine/src/shell/screens/battle_screen.cpp engine/src/rules/presentation.h engine/src/rules/presentation.cpp engine/tests/indirect_fire_screen_test.cpp engine/tests/presentation_test.cpp
git commit -m 'feat(shell): target empty hexes with indirect fire behind the original consent (#10)' -m 'Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>
Claude-Session: https://claude.ai/code/session_01BtjkshijTBGC624jFrRBqp'
```

## Task 8: Close-out — ledger audit, notes, issues, suites, corpus, grinds, PR

**Files:** `re/notes/{combat,orders,ai}.md`, this plan, the approved spec,
`docs/superpowers/QUALITY-LEDGER.md`; directly stale comments in previously
touched files only, with their ledger rows briefed first.

- [ ] Record confirmed pins and implemented behavior in the notes (retreat
  admission vs movement execution; LOS module; preference-gated human/AI
  execution vs unconditional AI planner LOS; indirect roll/scatter/multipliers;
  CRT-stream draws on the port's single combat stream; Full Visibility
  boundary; unported `00438030`/`0043ae00`, the document-only elevation term, `00464e50`
  for non-indirect ranged attacks, counter-battery #11 incl. its counter-fire
  multipliers).
  Replace historical claims rather than leaving contradictory "OPEN"/"UNPINNED"
  text.
- [ ] Run and inspect in context:

```sh
wc -l engine/src/rules/combat.cpp engine/src/rules/los.cpp engine/src/rules/indirect_fire.cpp engine/src/rules/movement_cost.cpp engine/src/shell/screens/battle_screen.cpp engine/src/shell/screens/battle_screen_input.cpp engine/src/shell/screens/battle_screen_attack.cpp engine/src/shell/screens/battle_hud.cpp
rg -n 'UNPINNED|always-true|APPROXIMATION: always|findRetreatHex uses ordinary Move|has no `flee` member|Flee.*DISCLOSED|OPEN item' engine/src/rules engine/src/shell/screens re/notes
rg -n 'retreatAdmits|losHexToHex|losUnitToHex|losBetweenSorted|attackRangeMark|rollIndirectShot|indirectTargetEligibility|calcAttackNumberAtHex|lineOfFireForRules|effectiveTerrFxMask' engine/src
```

- [ ] Ledger audit of the complete `c8d0482..HEAD` diff (changed hunks, not
  just file names): S7-2/S7-9/S9-5 dispositions for the `battle_screen.h`
  touch; S10-5 rule satisfied (one `ModalKind` + render test); S11-4
  re-measure of the three remaining files plus the new owners; S10-2 still two
  homes; S8-7 no third caller; S11-1 no new `calcAttackNumber` tail; S7-6
  sites untouched (or folded completely); S7-22 no fourth loop; S9-2 no save
  field. Add new Stage 14 rows for any quality item reviewers flagged as
  fold-later. Append a "Stage 14 close-out audit" section.
- [ ] File three new issues, each body written to a task-owned file:
  (1) retreat-search differences (spec Lane A) — five-direction recursive
  search with budget 10, fallback requiring exactly one friendly occupant,
  rout-wrapper formation collapse — citing `0048a490`/`004dca30` and
  `/private/tmp/cwg2-hq-retreat-investigation/INDEX.md`; (2) `00464e50` for
  ordinary ranged attacks (the port applies it only to indirect empty-hex
  targets); (3) the `00436e90` map-elevation AI scoring term (documented, not
  ported):

```sh
gh issue create --title "Retreat search differs from the original 0048a490 recursion" --body-file /private/tmp/cwg2-stage14-t8-evidence/issue-retreat-search.md
gh issue create --title "Port 00464e50 ranged-attack worthiness gate for ordinary ranged attacks" --body-file /private/tmp/cwg2-stage14-t8-evidence/issue-00464e50.md
gh issue create --title "AI ranged hex scoring omits the 00436e90 map-elevation term" --body-file /private/tmp/cwg2-stage14-t8-evidence/issue-00436e90.md
```

  Do **not** close #37 or #10 directly; the PR body carries `Closes #37` and
  `Closes #10`; Andy merges.
- [ ] Commit the close-out docs by explicit path. A fresh **full-spec auditor**
  reviews the whole stage diff against the spec and the T1 amendment,
  independently builds/fetches, and runs the full gates (serial and parallel),
  corpus, RE gates and all grinds with deltas explained against T0. After its
  approval a separate fresh **full-quality auditor** does the same and checks
  ledger folds, layering (`los.h`/`indirect_fire.h` never include `combat.h`;
  `combat.h` includes `indirect_fire.h` only), mutation validity, warnings,
  skips, and preserved files. Fixes go to fresh scoped implementers and back
  through both audits.

```sh
git add -- re/notes/combat.md re/notes/orders.md re/notes/ai.md docs/superpowers/QUALITY-LEDGER.md docs/superpowers/plans/2026-09-30-stage14-retreat-los-indirect.md docs/superpowers/specs/2026-09-30-cwg2-stage14-retreat-los-indirect-design.md
git commit -m 'docs: close out Stage 14 retreat admission, LOS and indirect fire' -m 'Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>
Claude-Session: https://claude.ai/code/session_01BtjkshijTBGC624jFrRBqp'
```

- [ ] Delegate rebuilding the root integration checkout's play binary at the
  exact reviewed head without launching it (`cmake --build build -j8` in the
  foreground in that checkout's own `build`; `cmake -S engine -B build` first
  if needed; never copy a worker binary or `_deps`).
- [ ] Push `stage14-burn-down` and create the PR (body via
  `/private/tmp/cwg2-stage14-t8-evidence/pr-body.md`: before/after behavior,
  test/mutation evidence, T0-vs-final grind deltas with P-number causes,
  accepted boundaries, ledger dispositions, `Closes #37`, `Closes #10`, the new
  issue link, and the attribution footer). Verify the PR head equals the
  reviewed commit; await **both CI checks** in the foreground
  (`gh pr checks --watch --interval 10`). Fix failures through scoped
  implementation and re-review, then await both checks again. Andy
  squash-merges; offer him the optional single play session (empty-hex click
  path, modal, scatter, Line of Fire on/off) only when he says he is ready.

```sh
git push -u origin stage14-burn-down
gh pr create --base main --head stage14-burn-down --title "Stage 14: retreat admission, terrain LOS and indirect fire" --body-file /private/tmp/cwg2-stage14-t8-evidence/pr-body.md
```

## Self-review and scope boundary

Spec coverage: Lane A (Flee + TMD, guards in order, findRetreatHex admission
only, stale comments, new issue) → T1 P-1, T2, T8. LOS core (builder, walk,
block lookup, both wrappers, dropped debug/`'c'`/`__adj_fdiv`/sixth param,
golden/elevation/flat/TRANSFX tests, four named mutations) → T1 P-6/P-7/P-9,
T3. Line of Fire human (order after 0xd/10/1/0xb/3/00464e50, No_sir only,
indirect exempt, preference plumbing, shading render test) → T4. AI LOS
(`00437f10`, `00438030` counterpart ruling, `00475980` dead-code ruling,
`0043ae00` ruling, stale UNPINNED text, grinds) → T1 P-8/P-16/P-17, T5.
Indirect fire (empty-hex targeting with move-first precedence, `00464e50`,
string 407 modal, code 10 silence, AI auto-Yes, CRT draws including the
declined-shot quirk, scatter filters and `n==0`, empty/friendly resolution,
multiplier table, corpus columns, render test; counter-fire out of scope as #11) → T1
P-2/P-3/P-4/P-5/P-10/P-11/P-12/P-14/P-15, T6, T7. Boundaries (Full
Visibility inert, #11, the retreat-search rewrite, #27/#15/#18/#17/#3,
melee/rear sequencing, `00464330`) are untouched; mandatory ledger triggers
are listed per task.

Type/name consistency: `retreatAdmits`, `TerrFxRow::flee`,
`TransFxRow::losBlock`, `LosLineEntry`, `buildLosLine`, `losHexDistance`,
`losHexBlocks`, `losHexToHex`, `losBetweenSorted`, `losUnitToHex`,
`AttackRangeMark`/`attackRangeMark`, `AttackOptions::lineOfFire`,
`planAttack(..., bool lineOfFire)`, `attackEligibilityFrom(..., bool
lineOfFire)`, `lineOfFireForRules`, `calcAttackNumberAtHex`, `IndirectShot`,
`weaponIsIndirect`, `originalHexOnMap`, `indirectScatterCandidates`,
`rollIndirectShot`, `indirectFireMultiplier`,
`FirePowerContext::indirectFireMultiplier`, `AttackOptions::indirect`,
`AttackResult::{indirect, indirectHit, aimedHexId, finalHexId, friendlyFire}`,
`indirectTargetEligibility`, `kIndirectEmptyHexConfirmText`,
`PendingIndirectFire`, `issueIndirectFireOrder`, `resolvePendingIndirectFire`,
`ModalKind::kIndirectFire`, `openIndirectFireModal`,
`onIndirectFireModalDismissed`, `indirectFireModalOpen`/`indirectFireModal`
are used identically in every task. Header layering: `los.h` and
`indirect_fire.h` include only gamedata/`battle_state.h`/`rng.h`; their
`.cpp` files may include `combat.h`; `combat.h` includes `indirect_fire.h`.

Spec alignment (`4f89e04`): precedence pinned at `004161e0` `LAB_00416b7a`
(P-2); Line of Fire lives in `prefs.ini`, no save field; draws on
`BattleScreen::rng_` per `00466b80` with the grind consequence recorded (T6);
scatter uses the ported `00475620` on-map test; fish-in-barrel on the final
hex (P-14); `00464e50` only for indirect empty-hex targets (P-10, Andy);
elevation term document-only (P-16, Andy); counter-fire multipliers out of
scope (#11, P-11); `00438030` documented as unported unless T1 finds a live
consumer (P-8); shading keeps the planner-accepted posture (P-13).

No value above is final until T1's amendment is approved. Placeholders that
remain by design are T1 deliverables with named questions, addresses and the
section to amend — not "TBD"s.

## Stage 14 close-out (T8) — documentation checkpoint and evidence (2026-10-01)

Code checkpoint: `f70410b` (integrated T7 tip of `stage14-burn-down`), cut
from `main @ c8d0482`. Close-out commits: T8a `9b31146` (docs + two stale
`combat.h` comments), T8b `beb66bf` (S7-13 fold) and `56f8f06` (docs);
final head `56f8f06`. T1–T7 each received a spec-compliance review, then a
separate quality review, of the exact committed head. Every fix was
re-reviewed before the next task was dispatched. Execution was strictly
sequential. History is linear, so author commits are the integration
commits. This checkpoint records completed work and known hashes only. T8's
later whole-stage spec audit, separate quality audit, root play build,
issue filing, push/PR and both CI checks are still pending. They will
record their own heads and results. No documentation commit hash is
invented here.

### Task and review provenance

| Task | Commits (in order) | Outcome |
|---|---|---|
| Design/plan | spec `214a630`; plan `c59a84c`; spec corrections + owner rulings `4f89e04`; plan alignment `713afc9` | Andy approved the anchor, scope, design and written spec; rulings: `00464e50` for indirect empty-hex targets only, `00436e90` elevation term document-only |
| T0 baseline | none (detached at `c8d0482`) | 1298/1298; seven grinds recorded (four plan grinds + three stronger AI grinds) |
| T1 pins + amendment | `bb91c6c` → fix round `7ae52a7` → quality fixes `12269ce` | spec then quality approved. Andy added Lane D (Task 2B) and acknowledged dropping the dead `00475980` (P-17) |
| T2 #37 `retreatAdmits` | `3509a5c` → coverage tests `548406a` → quality fold `343752a` | spec then quality approved |
| T2B Lane D (`MapHex::u2`) | `eed7722` → quality minors `50c8e0c` | spec then quality approved; tree hexes regain the Grass row, so grinds diverge from T0 (attributed below) |
| T3 LOS core | `a56748d` → fix round 1 `6fe62a6` | quality I-3 STOP; Andy ruled (Option A, 2026-10-01) that off-map line entries read elevation 5, non-blocking (the `0049a090` reset record); a stale `u2` left by a prior map is not reproduced (port bound); re-review approved |
| T4 Line of Fire + mark 2 + shading | `449e0ce` → spec fix (M5) `4b05ca8` → quality minors `f8df665` | approved; AI attacks also get 0xc through the shell seam (P-5); headless default on |
| T5 AI LOS sites | `9817c6f` → `1cfaef7` (melee comment) → `2b8e29c` (shared TRANSFX fixture) | approved; decision 9 and the other `004369e0` callers still use the existing approximation (pre-existing) |
| T6 #10 rules | `59a9938` → spec fix `8100ee5` → quality fixes `86229bd` | approved; friendly fire keeps return fire/rout; `attackerMoraleChange` gated; occupied aimed hex keeps the port's pre-existing 0xb message |
| T7 #10 shell + S7-9 | `7b03096` (S7-9 `BattleScreenTestApi`) → `775e4b9` → spec fix `b4902ce` → quality I1 `2fede07` → quality M1–M5 `f70410b` | approved; P-14 side check: a friendly final hex gets no modal and Just Artillery; `finalizeAttack` takes `AttackOptions` |
| T8a close-out docs | `9b31146` | notes, plan, spec status, ledger audit; two stale `combat.h` comments |
| T8b S7-13 fold | `beb66bf` (`makePendingBattleScreen`, `shell/screens/battle_handoff.{h,cpp}`) → docs `56f8f06` | behavior-neutral; S7-13 PAID; whole-stage spec audit: code compliant |

Evidence (untracked, local): T0
`/private/tmp/cwg2-stage14-baseline/engine/build/stage14-evidence/INDEX.md`;
T1 `/private/tmp/cwg2-stage14-t1-evidence/INDEX.md` (reviewers:
`/private/tmp/cwg2-stage14-t1-spec-evidence/`,
`/private/tmp/cwg2-stage14-t1-quality-evidence/REVIEW.txt`); for N = 2, 2b,
3, 4, 5, 6, 7 the implementer index and mutation matrix are under
`/private/tmp/cwg2-stage14-tN/engine/build/stage14-evidence/`, the spec
reviewer worktree is `/private/tmp/cwg2-stage14-tN-spec`, and the quality
report is `/private/tmp/cwg2-stage14-tN-quality-evidence/REVIEW.txt`. T8:
`/private/tmp/cwg2-stage14-t8-evidence/INDEX.md`.

### Plan deviations folded in (from each task's "Plan deviations")

- **T2.** The naval TMD literal was corrected by coordinator ruling. The
  plan expected `CHECK_FALSE(retreatAdmits(naval class 11, u12=1111111,
  TMD col1 +2))`. Raw `415712 cmp [UNITTYPE+0x2c], 0xb; 415730 cmp
  [hex+0x78], 0x10f447; 41573d mov eax,1; ret` admits class 0xb on
  all-water **before** the mod read. So (A) class 12 exercises the naval
  ladder's "mod → refuse" and (B) class 11 asserts the early admit; only
  (B) kills the "naval early-admit dropped" mutant (M6). Extra includes
  were added. Coordinator coverage tests (`548406a`): deployed artillery
  on Grass Move 0/Flee 3 retreats, and the trapped flag follows the real
  retreat result.
- **T2B.** The shared `rules_test::hexRef` is reused. The `ai_planner.h`
  doc now cites `u2`. `scoreEngineerHex` also drops its `tileInfo` early
  return; this is observable only for a null `tileInfo`, never in
  production. The rg re-run found extra fixture sites. A fixture-local
  `setTile`, later the shared `setHexTerrain`/`setHarnessHexTerrain`,
  replaces repeated writes.
- **T3.** The shared `hexRef` is reused and includes were added. In fix
  round 1 the public `losHexDistance` was removed: the endpoint test uses
  `hexDistance`, and line-entry distances use a file-local `colRowDistance`
  because a row −1 entry has no `col*100+row` id. Off-map entries follow
  the Option A ruling.
- **T4.** `cwg2::test::writeTextFile` is qualified. The roster is resolved
  locally because `resolveTestRosterWithWeapons` does not exist. Tests add
  `devSelectHex(505)` (the fixture has no org table) and extra
  out-of-range-and-blocked and rules-default-off assertions. **M5 is not an
  equivalent mutant:** the first claim was checked only against the named
  filter. Range-0 melee reaches adjacent hexes, where `attackRangeMark` is
  `kNone`. The Range-0 case kills it, and the full suite fails 39/1332
  under it. Quality fold: `rejectHint(..., beepOnly)` replaces
  `rejectAttackFeedback`, and `weaponIsIndirect` moved to `combat.h` (T6
  reuses it).
- **T5.** No code deviation. `RangedLosFixture` is non-copyable.
- **T6.** Shared fixtures replace inline tables. A scatter-test literal
  (301 from 303) was added so the odd-column rule is discriminated. A test
  was added for the forward-shot multiplier wiring (M17).
  `weaponIsIndirect` is not redeclared. No empty-hex tail helper was needed.
  P-11's LOS is read at the final hex; this is observationally identical to
  the aimed hex. Spec fix: `attackerMoraleChange = attackerPoolDelta`.
  Quality fixes: an aimed/target mismatch is rejected; `AttackResult`
  carries `std::optional<IndirectShot>`; `rollIndirectShot` has a bounds
  guard; the `00464e50` floor is 1.1 or 1.2 by the full predicate; one
  `ScriptedRng` replaces four test RNGs.
- **T7.** Seams live on `BattleScreenTestApi`; `devFinishIndirectShot`
  takes `unitIdx`. Tests use `devSelectHex`/camera scroll, and
  `makeArtilleryModel` gets gun stat9 85 (stat9 0 fails P-10's 1.1 floor).
  Results read `r.indirect->…`. The P-14 case answers Escape and drops the
  aimed/final clause. Extra assertions kill M7/M11. The zero-defender
  predicate is `ok && indirect && defenderIdx < 0`. Both dismissals share
  `dispatchAttackOutcome`. Test names avoid commas. Spec fix `b4902ce`:
  indirect fall-through only for the acting side's battery; a friendly
  final hex gets no question and Just Artillery (`00490430:138-140`).
  Quality: `finalizeAttack(unitIdx, toHexId, AttackOptions)` (`2fede07`);
  left-click goes through `issueAttackOrder`; one `kAttackChangedReason`
  for stale consent; shared `leftClickHex`/`countIndex` test helpers.
- **Name drift from "Self-review and scope boundary":** `losHexDistance` no
  longer exists (T3). `AttackResult::{indirectHit, aimedHexId, finalHexId}`
  became `AttackResult::indirect` (`std::optional<IndirectShot>`), plus
  `friendlyFire` (T6 M1). The shell adds `finishIndirect`. Every other
  listed name exists as written.

### Acceptance numbers

| Checkpoint | Full suite (serial = parallel) | Focused | `[corpus]` |
|---|---|---|---|
| T0 `c8d0482` | 1298/1298 | — | — |
| T2 `343752a` | 1308/1308 | retreat 10 cases / 508 | 94 / 1,273,779 |
| T2B `50c8e0c` | 1314/1314 | terrain-u2 6 / 21 | 95 / 1,273,787 |
| T3 `6fe62a6` | 1325/1325 | los 11 / 43,694 | 97 / 1,273,792 (fix round: 97, 0 skips) |
| T4 `f8df665` | 1332/1332 | line-of-fire 7 / 44 | 97 / 1,273,807 |
| T5 `2b8e29c` | 1333/1333 | ai-los 1 | 97 / 1,273,807 |
| T6 `86229bd` | 1344/1344 | indirect 11 / 103 | 98 / 1,273,847 |
| T7 / final `f70410b` (T8 own build) | **1357/1357** serial (~100 s) and `-j8` (~36 s); Catch 1,417,329 assertions | retreat 10/508, terrain-u2 6/21, los 11/43,694, line-of-fire 7/44, ai-los 1/1, indirect 11/103, indirect-screen 12/257 | **98 / 1,273,847, 0 skips** |

T8's own build fetched its own `_deps` from the network. It is
warning-free, and the discovery guard reports 1357. All four RE gates pass
at every checkpoint: lint OK, strict 2403/2403, promoted 33/33, Python
36/36. `git diff --check` is clean.

### Mutation evidence summary

Every named mutant was run against the full suite (T4's lesson), with a
recompiled-object check, and restored green. Summary by task:

- T2: 13 mutants (M1–M11, M1b, M8b), all killed.
- T2B: 5, all killed.
- T3: 11 in the base round plus the fix-round set; M4 (unit-wrapper sort
  removed) is the recorded **equivalent** mutant (P-7 reversal symmetry).
- T4: 10 plus M11. M5 was reclassified from "equivalent" to killed by the
  Range-0 case. M11 (literal `true` for `indirect` in shading) is
  equivalent. The rules-default mutant M6, which the grinds miss, is pinned
  by assertions.
- T5: M1 killed; M2 (sort) is equivalent per P-7.
- T6: 20 feature mutants plus 15 quality re-runs (incl. M20 friendly-fire
  morale and Q-I2 aimed mismatch). M11 (`>=` vs `>` on the 1.1 floor: no
  integer stat9 gives exactly 1.1) and M14 (commutative product) are
  recorded equivalents.
- T7: 17 mutants over rounds 1–4. M7/M11 survived round 1 and gained
  discriminating assertions, after which they are killed. M15–M17 cover the
  spec fix. Round 4 covers the quality fixes. No equivalence claims.

### T0 vs final grinds (T8 own build at `f70410b`; final head `56f8f06`)

The whole-stage spec audit confirmed all seven grind outputs byte-identical
between `f70410b` and `56f8f06`.

The commands are T0's, verbatim. All seven exit 0, and stderr is empty or
the echoed `wrote <ppm>` path only. Final outputs are byte-identical to
T7's last (`qual-*`) outputs. A comment-only rebuild left HARDEE1 and WASH2
byte-identical again. The per-task chain (`T0 → T2 → T2B → … → T7`, each
step compared byte-for-byte) shows where each artifact changed. Nothing
changed at T2, T3, T5 or T6.

| Grind | T0 → final | Changed at | Cause |
|---|---|---|---|
| HARDEE1 unit 2021 seed 1 | ran 3/8 → 3/8, defender retreat both; i=3 def stat7 56→54, att stat7 73→74 | T2B | Defender retreats to tree hex 6957 (`u2` 32769): O/H-Defend gain the Grass row (0→4, −2→5). The extra roll draws shift the attacker's stat7 |
| BULL1 unit 1000 seed 1 | 5/5 → 5/5 (Bonham's Bde); i=2..5 stats/casualties differ | T2B | Attacker teleported to tree hex 6235: O/H-Attack +1 adds a stat-roll draw at i=1, which cascades through the RNG |
| 3VICKS2 ai1 | log identical (AI issues no orders); ppm differs | T2B (ppm) | Selected HQ's move range loses 18 tree hexes (Move 3→6) |
| BULL1 ai0 | MOV 9 / ATK 0 both; line 2 Bonham's `mp=10→7` | T2B | Destination 6235 is a tree hex (Move 3→6); Holmes' 7432→7334 is a cascade |
| MALVER2 ai1 end-turn 1 | MOV 16→16, ATK 15→12; VP side0 −23→−15, side1 34→20 | T2B, T4, T7 | T2B (first divergence line 4): Palmer's mp 10→7. Berry's and Berdan's moves are shortened over trees, so they no longer attack (−2). T4 (P-5 Line of Fire): West's Res Bn → Deshler's has no LOS and is dropped (−1); Kerns' Bn retargets 63 Griffith's → 84 Fulkerson's. T7 (P-5 CRT roll): Hays' HA indirect roll 80 hits, which shifts the stream |
| WASH2 ai1 end-turn 1 | MOV 22→22, ATK 8→6 | T2B, T4, T7 | T2B (first divergence line 3): rest recovery on tree hex 910 adds draws. T4: Thayer Bn → Alexander's and Wainwright's → McIntosh's have no LOS and are dropped (−2). T7: James' 13" Mortar rolls 98, a miss; scatter `roll(0,5)=3` lands on empty 2208, so the attack has zero defenders (P-3/P-4). Kleiser's no-LOS hit is ×0.7 (P-11) |
| 2VICKS5 ai0 end-turn 1 | MOV/ATK/CHARGE 15/15/2 both; log line 4 Proger's def cas 14→11 | T7 (log), T2B (ppm) | Proger's Coehorn: no LOS, roll 3 hits, ×0.7 (P-5, P-11). Unit 47's 13" Mortar fish-in-barrel is decided on the final hex (P-14). The ppm range loses tree hexes 4721/4722 |

T3, T5 and T6 were byte-identical to their bases. T5's LOS richness term is
live on shipped data (probe: MALVER2 changes 12 picks), but no grind
reaches decision 8/10/0xb. T6's rules have no caller until T7.

### Close-out source, size and ledger audit

The `c8d0482..f70410b` changed hunks were audited.
`docs/superpowers/QUALITY-LEDGER.md` "Stage 14 close-out audit" has the
dispositions and new rows: S7-9 PAID `7b03096`. S10-5's rule is satisfied
(`ModalKind::kIndirectFire` plus a pixel render test). The S9-5 comment
half is done; the `corpus_battle_test` half is still open. The S11-1/S7-15
posture holds: `finalizeAttack` was folded to `AttackOptions`
(`2fede07`). There are five new WATCH rows, plus S14-6 (los.cpp/indirect_fire.cpp include `combat.h` for small helpers) and S14-7 (hand-split hex ids) added from the whole-stage quality audit. S11-4 re-measure:
`battle_screen.cpp` 2322, `battle_hud.cpp` 1175, `combat.cpp` 2880; the new
owners are `battle_screen_input.cpp` 423, `battle_screen_attack.cpp` 405,
`los.cpp` 193 and `indirect_fire.cpp` 54. Header layering holds: `los.h`
and `indirect_fire.h` never include `combat.h`, and `combat.h` includes
`indirect_fire.h`.

S7-13 follow-up (T8b): the T8 audit flagged S7-13 as fired by touch but
not folded. It is now PAID (`beb66bf`): `cwg2::makePendingBattleScreen`
(`shell/screens/battle_handoff.{h,cpp}`) owns the Briefing/Battle
`pendingBattle`/`pendingRestore` handoff, and main.cpp's factory lambda
and `menu_flow_e2e_test.cpp`'s `makeScreen()` both call it. The change is
behavior-neutral: 1357/1357 serial and parallel, corpus green, HARDEE1
and MALVER2 grinds byte-identical to `9b31146`. A mutation in the shared
Battle case failed both menu-walk tests. Evidence is in
`/private/tmp/cwg2-stage14-t8b/engine/build/stage14-evidence/INDEX.md`.

The T8 stale-claim scan and the symbol scan were inspected in context.
Two directly stale source comments changed, both in `combat.h` and both
comment-only:
- The `findRetreatHex` header claimed an "OPEN item" for the tie-break and
  a plain `hexNeighbors` order. It now states the away-sorted search and
  the unported original recursion (follow-up issue).
- The `historyTerm` citation said "ALL THREE … known live writers are now
  ported". It now names the fourth, unported writer `00467c80`→`00467a60`
  that T1 found (follow-up issue).

After the edit: 61 TUs rebuilt warning-free, 1357/1357 serial and parallel,
corpus 98 / 0 skips, and HARDEE1/WASH2/MALVER2 grinds byte-identical. The remaining scan hits (`report_screen.cpp`,
`battle_screen.cpp`/`.h` cursor and edge-scroll cadence, the minted-leader
portrait and the difficulty-2 FPU branch in the notes) are unrelated to
Stage 14 and are still true. Notes: combat.md, orders.md and ai.md each
gain a "Stage 14 close-out" section. Stale claims were struck or
superseded in place: combat.md's retreat tie-break "OPEN item" (two
places), its "only ever targets an enemy-occupied hex" morale-gate
invariant, and the Stage 9 `historyStat` writer list (fourth writer
added); orders.md's "NOT changed by Stage 14 (owner decision pending)"
Lane D sentence and the Lane D "Port divergence" paragraph, now marked
pre-T2B.

Follow-up issue bodies, drafted only and not filed:
`/private/tmp/cwg2-stage14-t8-evidence/issue-retreat-search.md`,
`issue-00464e50.md`, `issue-00436e90.md`,
`issue-attack-rejection-feedback.md`, `issue-attack-history-writer.md`,
and `comment-17.md`, a comment for the existing #17. The PR body is
drafted at `pr-body.md`, with `NEW-ISSUE-LINKS` placeholders.
