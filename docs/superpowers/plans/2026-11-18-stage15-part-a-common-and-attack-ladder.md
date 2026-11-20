# CWG2 Stage 15 — Attack Rejection Ladder, Retreat Search, Leader Replacement: Implementation Plan (Part A — common section, T2–T5)

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Close #41 (the attack rejection ladders in the original's order, with the original's refusal codes and feedback), #39 (the `00464e50` worthiness gate with both halves), #38 (the fully faithful `0048a490` retreat search, rout collapse and `00498990` attacker relocation) and #27 (the live six-tier leader replacement chain with real mint stats and real leader health).

**Architecture:** Lane A first splits the eligibility ladder out of `combat.cpp` into a new `rules/combat_eligibility.{h,cpp}` and folds the trailing parameters of `attackEligibilityFrom` / `planAttack` into one `AttackEligibilityOptions` struct (T2, behaviour-neutral). It then replaces the port's gate order with two ladders dispatched on weapon Range ≥ 2 (`00416c10`): the ranged ladder `00490430` (T3) with the shared worthiness helper `00464e50` (T4), and the melee ladder `00491260` with the difficulty gate `004651c0`, the Charge rungs and the flank-probe confirm (T5). A rejection carries the original refusal code (`AttackRefusal`), and one pure table in `rules/presentation` mirrors `00490330` for both shell feedback funnels. Lane B (Part B) replaces `findRetreatHex` with a recursive port of `0048a490` mode 0, adds rout collapse and ports `00498990`. Lane C (Part C) adds BRANCH/RANK loaders, per-org leader state and real leader health, then moves leader replacement to `rules/leader_replacement.{h,cpp}` and ports the six live tiers and the mint.

**Tech Stack:** C++20 (`engine/CMakeLists.txt:4`), CMake, Catch2 v3.7.1 / ctest, Python 3 RE validators, the original PE `gamefiles/WIN95/Cwg2.exe` and its decompilation (`re/export/decomp`), the shipped corpus (`iso/CWG2DATA`); SDL2 through sdl2-compat.

**This plan is in three parts.**

| Part | File | Tasks |
|---|---|---|
| A (this file) | `docs/superpowers/plans/2026-11-18-stage15-part-a-common-and-attack-ladder.md` | COMMON section (every brief is cut from it), T2–T5 (Lane A) |
| B | `docs/superpowers/plans/2026-11-18-stage15-part-b-retreat.md` | T6–T7 (Lane B: defender search, rout collapse; attacker relocation) |
| C | `docs/superpowers/plans/2026-11-18-stage15-part-c-leaders-and-closeout.md` | T8–T10 (Lane C data, the chain, close-out) |

**Close-out:** the stage's close-out record (provenance, deviations, numbers, grind table, ledger audit) is part C's section "Stage 15 close-out (T10) — documentation checkpoint".

T0 (baseline) and T1 (notes-only pins) are done. Parts B and C reuse this file's COMMON section verbatim; where they need a type this part introduces, they use the names in "Names this part introduces" below.

---

## Approval, inputs and evidence boundary

Read in full before any task:

- The approved spec, **including its final "T1 amendments" section, which governs where it conflicts with earlier text**: `docs/superpowers/specs/2026-11-18-cwg2-stage15-ladder-retreat-leaders-design.md` (on `stage15` at `9d2dd8a`).
- T1 pins: `re/notes/combat.md` section "Stage 15 T1 pins" (Q1–Q13 and "Decision-affecting findings") and `re/notes/orders.md` section "Stage 15 T1: refusal code → feedback map". These are on branch `stage15-t1` (worktree `/Users/aaymeloglu/git/cwg2/.claude/worktrees/stage15-t1`, head `2e1c9b7`); the coordinator integrates them into `stage15` before T2 dispatches. Every original-behaviour claim below cites its address and Q number from there.
- Reviewer corrections already verified against bytes (they govern over any older wording in the notes): TURNTIME column 2 is 1 at 3:00, 20:00 and 24:00, 2 at 6:00, 3 at 19:00, else 0, and only 1 refuses attacks; `00497760` runs after every rout except a trapped defender's (slot outcome 5); the defender rout site order is formation store → history calls → outcome-code store; the attacker rout at `48cd95` stores a quirk value, not 2 (out of scope).
- Raw evidence (gitignored, durable, read-only): `/Users/aaymeloglu/git/cwg2/re/export/stage15-evidence/` (`t1/`, `t1-review/`, `NOTES.md`, `hist-gate-findings.txt`, `retreat_sim.py`); decomp shards `/Users/aaymeloglu/git/cwg2/re/export/decomp/`; resource strings `/Users/aaymeloglu/git/cwg2/re/export-resources/string_*.txt`.
- Baseline at `51635ef`: `/Users/aaymeloglu/git/cwg2/re/export/stage15-evidence/baseline/INDEX.md` and `commands.txt` — 1357 tests, all seven grinds, hashes.
- House style: `docs/superpowers/plans/2026-09-30-stage14-retreat-los-indirect.md`; ledger `docs/superpowers/QUALITY-LEDGER.md`.

Line numbers in this plan are at `9d2dd8a` (the engine tree is byte-identical to `51635ef`). T2 moves the eligibility code into new files; from T3 on, line numbers in `combat_eligibility.{h,cpp}` refer to the text T2 creates (given in full in T2), and `combat.cpp` lines after T2 are "pre-T2 line − 220" for anything past :446 (T2 deletes exactly lines 236–446, 211 lines, plus the 9-line `attackerIndexValid` block :36–44, and adds none). The plan always also names the function, which is the binding anchor.

## COMMON — environment (every brief carries this section)

Every implementer and reviewer brief includes these lines verbatim:

> never delete files you didn't create; Andy's untracked files are inviolate.

> run builds and test suites in the FOREGROUND and wait — never background a run and idle.

> g_UnitDataTable[i].unk_0x4 + N is ABSOLUTE roster offset N+4 (stat7 = +0x74, stat8 = +0x78, stat9 = +0x7c).

> A fresh `cmake` configure fails on this Mac unless `export SDKROOT=/Library/Developer/CommandLineTools/SDKs/MacOSX26.5.sdk` is set first (the default SDK's libSystem.tbd is malformed). Export it in every shell that configures or builds.

- **Worktrees.** Each implementer and reviewer works in its OWN worktree under `/Users/aaymeloglu/git/cwg2/.claude/worktrees/<name>` with its own `engine/build` and its own network-fetched `_deps` (libsmacker, Catch2). Never symlink, copy or point CMake at another worktree's build or `_deps`. Never use `/private/tmp` for anything that must survive. Implementers branch from the current integrated tip of `stage15`; reviewers use a detached worktree at the reviewed commit:

```sh
git -C /Users/aaymeloglu/git/cwg2 worktree add -b stage15-t3 /Users/aaymeloglu/git/cwg2/.claude/worktrees/stage15-t3 stage15
git -C /Users/aaymeloglu/git/cwg2 worktree add --detach /Users/aaymeloglu/git/cwg2/.claude/worktrees/stage15-t3-spec <reviewed-commit>
```

  Use a fresh suffix if a path is occupied; never remove an existing worktree. In each new worktree inspect `iso` and `gamefiles` and create these untracked asset links only when absent (the baseline did the same):

```sh
ln -s /Users/aaymeloglu/git/cwg2/iso iso
ln -s /Users/aaymeloglu/git/cwg2/gamefiles gamefiles
```

- **Game data.** `CWG2_DATA=/Users/aaymeloglu/git/cwg2/iso` (the iso directory, NOT `iso/CWG2DATA`; `engine/tests/corpus_util.h` appends the latter). No asset skip counts as a pass.
- **Commits.** Explicit-path `git add <paths>` only — never a glob, `-A` or `.`. Commit trailer: `Co-Authored-By: <the model that wrote it> <noreply@anthropic.com>` (for this session's Claude authors: `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`). No push, no issue filing, no PR until T10.
- **Stalls.** If an agent appears to idle waiting for a run, the coordinator reads that worktree's `engine/build/Testing/Temporary/LastTest.log` and the process status, then nudges it with the numbers.
- **No app launch** until Andy says he is ready. Andy owns the squash-merge and any play-test.

## COMMON — build, test and RE-check commands

From the task's worktree root, sequentially, in the foreground (the baseline's exact commands, `INDEX.md` "Commands"):

```sh
export SDKROOT=/Library/Developer/CommandLineTools/SDKs/MacOSX26.5.sdk
cmake -S engine -B engine/build
cmake --build engine/build -j8 2>&1 | tee engine/build/build.log; echo "build exit=${PIPESTATUS[0]}"
grep -c "warning:" engine/build/build.log          # expected 0
export CWG2_DATA=/Users/aaymeloglu/git/cwg2/iso
ctest --test-dir engine/build --output-on-failure            # serial
ctest --test-dir engine/build -j8 --output-on-failure        # parallel
./engine/build/cwg2_tests | tail -3                           # assertion totals
python3 re/scripts/LintAnnotations.py re/annotations
python3 re/scripts/CheckCoverage.py re/functions.txt re/annotations --strict
python3 re/scripts/CheckCoverage.py re/functions-promoted.txt re/annotations --strict
python3 -m unittest discover -s re/scripts -p 'test_*.py'
git diff --check
```

Expected at baseline: build exit 0 with 0 warnings; the POST_BUILD discovery-count guard (`engine/cmake/CheckTestDiscoveryCount.cmake`) passes; **1357/1357** serial and parallel, 0 skipped; LintAnnotations OK; CheckCoverage 2403/2403 and 33/33; Python 36 OK; `git diff --check` clean. Each task states its own expected count as 1357 plus the `TEST_CASE`s it adds minus those it removes; record the actual. Capture exit status as well as output; never let a pipe hide a failure (the `PIPESTATUS` echo above).

Focused runs (verify the filter matches cases before relying on it): `./engine/build/cwg2_tests '[stage15][ladder]'`, `'[stage15][ladder-screen]'`, `'[stage15][worthiness]'`, `'[stage15][melee]'`, `'[stage15][melee-screen]'`.

New tests use the tag `[stage15]` plus a lane tag; original-data tests also carry `[corpus]` and use `cwg2::test::corpusDataRoot()`. Register each new test `.cpp` in `add_executable(cwg2_tests ...)` (`engine/CMakeLists.txt:104`) and each new rules source in `add_library(cwg2_rules ...)` (`engine/CMakeLists.txt:38`).

## COMMON — grind commands and attribution

Seven grinds, exactly the baseline's commands (`commands.txt`) but parametrized so no task overwrites the baseline. `W` is the task worktree, `T` the task id (`t2`, `t3`, …), `C` the commit under test:

```sh
W=/Users/aaymeloglu/git/cwg2/.claude/worktrees/stage15-$T
C=$(git -C $W rev-parse --short HEAD)
B=$W/engine/build/cwg2
D=/Users/aaymeloglu/git/cwg2/iso/CWG2DATA
O=/Users/aaymeloglu/git/cwg2/re/export/stage15-evidence/$T/grinds/$C
mkdir -p $O
$B --data $D --scenario HARDEE1 --grind-unit 2021 --grind-attacks 8 --grind-seed 1 > $O/HARDEE1-unit2021-seed1.stdout 2> $O/HARDEE1-unit2021-seed1.stderr; echo "exit=$?" > $O/HARDEE1-unit2021-seed1.exit
$B --data $D --scenario BULL1 --grind-unit 1000 --grind-attacks 5 --grind-seed 1 > $O/BULL1-unit1000-seed1.stdout 2> $O/BULL1-unit1000-seed1.stderr; echo "exit=$?" > $O/BULL1-unit1000-seed1.exit
$B --data $D --scenario 3VICKS2 --side 0 --ai-side 1 --ai-ticks 400 --combat-log $O/3VICKS2-ai1.log --screenshot $O/3VICKS2-ai1.ppm > $O/3VICKS2-ai1.stdout 2> $O/3VICKS2-ai1.stderr; echo "exit=$?" > $O/3VICKS2-ai1.exit
$B --data $D --scenario BULL1 --side 1 --ai-side 0 --ai-ticks 400 --combat-log $O/BULL1-ai0.log --screenshot $O/BULL1-ai0.ppm > $O/BULL1-ai0.stdout 2> $O/BULL1-ai0.stderr; echo "exit=$?" > $O/BULL1-ai0.exit
$B --data $D --scenario MALVER2 --side 0 --ai-side 1 --end-turn 1 --ai-ticks 400 --combat-log $O/MALVER2-ai1-end1.log --screenshot $O/MALVER2-ai1-end1.ppm > $O/MALVER2-ai1-end1.stdout 2> $O/MALVER2-ai1-end1.stderr; echo "exit=$?" > $O/MALVER2-ai1-end1.exit
$B --data $D --scenario WASH2 --side 0 --ai-side 1 --end-turn 1 --ai-ticks 400 --combat-log $O/WASH2-ai1-end1.log --screenshot $O/WASH2-ai1-end1.ppm > $O/WASH2-ai1-end1.stdout 2> $O/WASH2-ai1-end1.stderr; echo "exit=$?" > $O/WASH2-ai1-end1.exit
$B --data $D --scenario 2VICKS5 --side 1 --ai-side 0 --end-turn 1 --ai-ticks 400 --combat-log $O/2VICKS5-ai0-end1.log --screenshot $O/2VICKS5-ai0-end1.ppm > $O/2VICKS5-ai0-end1.stdout 2> $O/2VICKS5-ai0-end1.stderr; echo "exit=$?" > $O/2VICKS5-ai0-end1.exit
```

The `--screenshot` echo line on stderr contains the output path, so compare stderr after replacing `$O` with a placeholder (`sed "s#$O#OUT#"`). Compare each artifact against the **previous integrated tip** (the task's base), whose outputs the previous task recorded under its own `re/export/stage15-evidence/<prev>/grinds/<base>/`; for T2 the base outputs are the baseline (`re/export/stage15-evidence/baseline/`), since `stage15` at `9d2dd8a` changes no engine file. Use `cmp` for byte identity and `diff -u` for the attribution text; `.ppm` compare by `shasum -a 256`.

**Attribution procedure.** Every differing artifact gets a written explanation in the task's evidence `INDEX.md` naming (a) the first differing line, (b) the rule change that causes it (task, rung, address/Q number), and (c) proof — a temporary, **uncommitted** probe in the task worktree that prints, for the first differing attack or AI pre-filter decision, the attacker, target, and the `AttackRefusal` code the ladder returned at the base vs the head (for the AI grinds: one `fprintf(stderr, "LADDER|t%d|att=%d|tgt=%d|code=%d\n", ...)` in `BattleScreenInput::recomputeMoveRange` after the `planAttack` call; for the seeded grinds: the `GRIND|…|REJECTED:` line already names the reason). Revert the probe (`git checkout -- <file>`), rebuild, and confirm the head outputs reproduce. A difference without such a proof blocks the task. Equality is never forced on intended new behaviour.

**Start hours (for the night rung).** TURNTIME rows (0-based): 0 = 3:00 (night), 1 = 6:00 (dawn), 2 = 7:00 … 25 = 18:30 (day), 26 = 19:00 (dusk), 27 = 20:00 (night), 28 = 24:00 (night). The grind scenarios start at `ftime` MALVER2 10, WASH2 6, 2VICKS5 8, HARDEE1 12, BULL1 8, 3VICKS2 2 — all day rows, and `--end-turn 1` advances one row only. **The night rung therefore cannot change any grind**; a grind delta attributed to night is a bug.

## COMMON — review flow and mutation procedure

- The coordinator coordinates only. Each task: a **fresh implementer** → a **spec-compliance review** of the exact committed head → a **quality review** of the same head. Fix rounds go back to the same author as **new commits** (never amend), then both reviews re-run on the new head. Codex/GPT subagents are authorized ([model-policy]).
- **TDD.** Red step: the new tests fail on the intended assertion, never on compilation, a missing fixture or a filter typo. When a red step needs a declaration to compile, add it with a stub that returns the pre-change behaviour (recorded as the red build in the evidence log), then implement.
- **Mutations.** For each mutant in the task's list: edit exactly one site, rebuild (confirm the edited object recompiled), run the **full suite** serially, record the failing test names and the first failed assertion, restore with `git checkout -- <file>`, rebuild, rerun the full suite green. A mutant killed only by an unrelated gate (for example a test that now fails at an earlier rung) does not count; the task's mutation table names the test expected to kill each mutant. Record everything in `re/export/stage15-evidence/<T>/mutation-matrix.md`.
- **Evidence.** Each implementer writes `re/export/stage15-evidence/<T>/INDEX.md` (commands, exits, counts, assertion totals, grind comparison, attribution, mutation matrix, file sizes). Reviewers write `re/export/stage15-evidence/<T>-spec/REVIEW.md` and `<T>-quality/REVIEW.md`. Evidence is never committed.
- **Size check.** Each task ends by recording `wc -l` for every file on ledger watch that it touched: `engine/src/rules/combat.cpp` (baseline 2880; S11-4/S14-3: must not grow net over the stage, and T2 must shrink it), `engine/src/shell/screens/battle_screen.cpp` (2322), `engine/src/shell/screens/battle_screen_input.cpp` (423), `engine/src/shell/screens/battle_screen_attack.cpp` (405), `engine/src/shell/screens/battle_hud.cpp` (1175), `engine/src/rules/combat.h` (1629), `engine/src/shell/screens/battle_screen.h`.

## COMMON — quality-ledger obligations for this stage

Re-read `docs/superpowers/QUALITY-LEDGER.md` at dispatch and quote each matching row's **full** trigger cell in the brief. The cells below are verbatim at `9d2dd8a`.

| Row | Files (ledger) | Verbatim trigger | Tasks |
|---|---|---|---|
| S14-3 | `engine/src/rules/combat.cpp` (eligibility ladder ~:270-460: `attackGates`, `canAttackHex`, `computeAttackMpCostPreview`, `checkAttackMpCost`, `attackEligibilityFrom`, `indirectTargetEligibility`) | "Suggested seam for the S11-4 combat.cpp watch (2880 lines): move the attack-eligibility ladder into `combat_eligibility.cpp`. It is self-contained (file-local `attackGates` plus the public predicates) and grew this stage. Do it as a behavior-neutral split at the next growth touch of that ladder." | **T2 pays it** (behaviour-neutral, before any ladder change) |
| S14-2 | `engine/src/rules/combat.{h,cpp}` (`attackEligibilityFrom`, 12 params), `engine/src/rules/attack_plan.{h,cpp}` (`planAttack`, 10 params) | "Both gained a trailing defaulted `bool lineOfFire = false` (Stage 14 T4). The next added flag or parameter on either folds the tail into an options struct (S11-1/S7-15 posture; `finalizeAttack`'s fold to `AttackOptions` at `2fede07` is the in-stage precedent). AI-planner callers must keep passing `lineOfFire` explicitly." | **T2 pays it** (`AttackEligibilityOptions`); T3/T5 add fields; shell/AI callers fill every field through one helper |
| S11-1 | `engine/src/rules/combat.{h,cpp}` (`calcAttackNumber`) | "A 3rd trailing defaulted parameter on `calcAttackNumber` (currently `rallyRollBonus = 0`, `ownHexOverride = -1`; 12 params total) folds the tail into a small options struct — same posture as S7-15's `firePowerCore` watch." | T4 (watch: `calcAttackNumber` is not edited; `calcAttackNumberAtHex` gains a required `fromHexId`, no default), T5 |
| S11-4 | `battle_screen.cpp`, `battle_screen_input.cpp`, `battle_hud.cpp`, `combat.cpp` | "None of the four had an existing size watch row before this stage; … `battle_screen.cpp` and `combat.cpp` mix modal/event/order-dispatch and gates/firepower/morale/leader logic respectively closely enough that no clean single seam was identified this pass — recheck at the next stage's close-out audit." (quote the full cell, including the Stage 14 re-measure, from the ledger) | T2 (combat.cpp shrinks), T3/T5 (`battle_screen*.cpp` growth recorded), T9 (leaders move out), T10 re-measure |
| S8-7 | `engine/src/rules/combat.cpp` (`retreatCheck`, `predictBreakOutcome`) | "A 3rd caller of the \"well-supported ratio\" shape extracts a shared helper with a direction flag (the two existing sites are verified genuinely distinct — different original functions — so this is not a fold today)." | T4/T5 watch (worthiness's `strength / sum > 4.0` is a different shape: one ratio, not the two-ratio well-supported test — no fold), T6/T7 (Part B) |
| S9-2 | `engine/src/shell/save_file.{h,cpp}`, `battle_screen.cpp` (`buildSaveGame`), save test fixture + equality helper | "Standing process note, not a one-time fold: every future save-format field addition must touch all SIX non-compiler-enforced points — struct, writer, parser, fixture (at a non-default value), equality helper, and `BattleScreen::buildSaveGame()` population. The sixth was missed once already (T3's hexOrders) and only the fixpoint test catches write-without-parse; everything else fails silently. Stage 9's historystat field and Stage 10's moralePool field both hit all six — keep doing that." | T2–T5: no save field (the pending flank confirm is transient UI state, like `PendingIndirectFire`). **T8 (Part C)**: per-org leader state |
| S10-5 | `engine/src/shell/screens/battle_screen.{h,cpp}` | Status PAID; standing rule: a new modal goes THROUGH the fold (`ModalKind` + `openConfirmModal` + `handleEvent` case + `renderOpenModal` case) and gets a pixel render test. (Quote the full cell.) | **T5** (`ModalKind::kFlankWarning`) |
| S7-2 | `engine/src/shell/screens/battle_screen.h` | "Move `endgameSmkName` (pure (side, BattleGrade) → filename mapping) out of BattleScreen into `rules/presentation.h` beside `BattleGrade`, per the Task 8 precedent that pure presentation mappings live in rules/." | T5 touches `battle_screen.h` (watch: T3's refusal table follows this precedent by living in `rules/presentation`; moving `endgameSmkName` is not required) |
| S9-5 | `save_file.h`, `battle_screen.h` (`BattleScreenRestore`) | "One-line cross-reference comment in either header at next touch, … Also align `corpus_battle_test`'s continuation-equality fixture to set `hexOrders` like its adjacent fixpoint twin does." (comment half DONE; `corpus_battle_test` half WATCH) | Any task that edits `corpus_battle_test.cpp` (T5 census may) must fold the `hexOrders` half |
| S11-3 | `engine/src/rules/orders.cpp` (`planCharge`) | "`const int opponentIdx = occupants[0];` is declared twice in sibling scopes (~:876-897); hoist once above both blocks at the next touch of `planCharge`." | **T5 pays it** (T5 edits `planCharge`) |
| S14-4 | `engine/tests/battle_screen_test.cpp` (:452, :4599 local `countIndex` lambdas) | "Stage 14 T7 hoisted `countIndex`/`leftClickHex` into `battle_screen_test_util.h`, but two pre-existing local `countIndex` lambdas remain in battle_screen_test.cpp. Switch both to the shared helper at the next touch of either test case." | Only if T3/T5 edits the test case containing :452 or :4599 (the plan's edits do not; the census might) |
| S10-2 | `movement_cost.cpp` (`resolveUnitClass`), `combat.h` (`unitClassOf`) | "Unit-class resolution lives twice across the layering seam … If a 3rd home appears, hoist ONE accessor into movement.h …" | T5 (`retreatHexAdmits` in `combat.cpp` reuses `resolveUnitClass` only through `retreatAdmits`; no third resolver) |
| S14-6 | `los.cpp` (:6), `indirect_fire.cpp` (:3) | "Both include the ~1629-line `combat.h` only for `roundHalfAway` (los) / `weaponIntCol` + `weaponIsIndirect` (indirect_fire). At the next touch of either, move those helpers into a small rules header …" | Not triggered (Part A edits neither file); `combat_eligibility.cpp` includes `combat.h` legitimately (it uses `calcAttackNumberAtHex`, `withinWeaponReach`) |
| S7-6 | (several `rosterIndex` join sites) | "Next touch of ANY of these sites: hoist ONE bounds-checked `resolveUnitRecord(...)` …" | Not touched by Part A; T9 must check `battle_hud.cpp:791-794` if it touches leader presentation |
| S14-1 | `movement.h`, `movement_cost.cpp` (`terrainEffectSum`, `moveCost`, `retreatAdmits`), `ai_planner.h` | "TileInfoTable plumbing in rules/ is dead after Stage 14 T2B … The next signature touch of `moveCost`/`terrainEffectSum`/`AiMapContext` sweeps the parameter out of rules/ in one mechanical pass." | Not triggered: T5 adds `retreatHexAdmits` (Part B's exact signature) but does not change those three signatures (it forwards `tileInfo` as `retreatAdmits` does); T6 decides for Part B |

New rows Part A adds at T10 close-out: **S15-A1** (WATCH) — the flank rung's `local_4` analog is a port bound (DRAFTING DECISION 7); **S15-A2** (WATCH) — `canAttackHex` is a terrain-free partial ladder kept for its callers (DRAFTING DECISION 4).

## COMMON — file-structure map for the whole stage

| File | Status | Tasks | Responsibility |
|---|---|---|---|
| `engine/src/rules/combat_eligibility.h` | **new** (T2) | T2–T5 | `AttackEligibilityOptions`, `AttackMpPreview`, `attackerIndexValid`, `canAttackHex`, `checkAttackMpCost`, `computeAttackMpCostPreview`, `attackEligibilityFrom`, `indirectTargetEligibility`; T3 `attackUsesRangedLadder`; T4 `worthinessThreshold`, `worthinessPasses`, `attackWorthy`; T5 `meleeDifficultyGatePasses` |
| `engine/src/rules/combat_eligibility.cpp` | **new** (T2) | T2–T5 | the moved ladder (T2), the two ladders (T3, T5), worthiness (T4), `004651c0` (T5) |
| `engine/src/rules/combat.h` | modify | T2 (decls out, include in), T3 (`AttackResult::refusal`, `AttackOptions::night`), T4 (`calcAttackNumberAtHex` signature), T5 (`AttackOptions` doc), T6/T7 (Part B: `findRetreatHex`, `resolveRetreatOrDestroy`, relocation), T9 (Part C: leader decls out) | |
| `engine/src/rules/combat.cpp` | modify | T2 (−220 lines), T3 (`resolveAttack` preflight :2071-2139), T4 (`calcAttackNumberAtHex` :1507), T5 (charge supply gate :2087-2124 removed; `retreatHexAdmits` added before `findRetreatHex`), T6 (Part B: the retreat family — `retreatHexAdmits`, `findRetreatHex` :1810-1889, `resolveRetreatOrDestroy` :1891-1956, `resolveMoraleOutcome` — moves out to `rules/retreat.cpp`), T7 (Part B: the attacker block :2634-2657 becomes two calls), T9 (Part C: leader block ~:1140-1273 out) | must not grow net over the stage |
| `engine/src/rules/movement.h` | modify | T3 (`AttackRefusal`, `OrderResult::refusal` replaces `beepOnly`) | |
| `engine/src/rules/retreat.cpp` | **new** (T6, Part B) | T6, T7 | `retreatHexAdmits` (moved from `combat.cpp`), the `0048a490` mode-0 core, `00434230`, `findRetreatHex`, `resolveRetreatOrDestroy`, `resolveMoraleOutcome` with rout collapse; T7 `00498990` relocation (declarations stay in `combat.h`) |
| `engine/tests/retreat_search_test.cpp` | **new** (T6, Part B) | T6, T7 | Lane B tests; `combat_test_util.h` gains `fleeTerrain` |
| `engine/src/rules/presentation.h`, `presentation.cpp` | modify | T3 | `RefusalPresentation`, `AttackRefusalFeedback`, `attackRefusalFeedback`, `attackRefusalModalText`, string texts 40/41/42/187 |
| `engine/src/rules/attack_plan.h`, `attack_plan.cpp` | modify | T2 (options), T5 (`AttackPlan::flankWarning`, flank probe, charge input) | |
| `engine/src/rules/orders.h`, `orders.cpp` | modify | T5 (`planCharge`: `kNotEnoughSupply` and step 9' removed — rung 8 owns it; S11-3 hoist) | |
| `engine/src/rules/los.h` | read | T6 (`buildLosLine` for `d`) | |
| `engine/src/rules/indirect_fire.h` | read | T5 (`originalHexOnMap`, the `00475620` entry test of `004dca30`, applied by the flank probe before `retreatHexAdmits`) | |
| `engine/src/shell/attack_grind.cpp` | modify | T3 (explicit `opts.night = false`), T5 (explicit `opts.difficulty = 0`) | headless caller |
| `engine/src/shell/screens/battle_screen_input.h`, `battle_screen_input.cpp` | modify | T3 (`nightForRules`, `eligibilityOptionsForRules`, `presentRefusalCue`, `rejectHint` loses `beepOnly`), T5 (`PendingFlankConfirm`) | |
| `engine/src/shell/screens/battle_screen_attack.cpp` | modify | T2, T3, T5 | |
| `engine/src/shell/screens/battle_screen.h`, `battle_screen.cpp` | modify | T3 (`presentAttackResult` :874 reads the table), T5 (`ModalKind::kFlankWarning`, open/dismiss, charge-notice path removed), T8 (Part C: `buildSaveGame`) | |
| `engine/src/shell/screens/battle_screen_test_api.h` | modify | T5 (`flankWarningModalOpen`/`flankWarningModal`) | |
| `engine/src/rules/leader_replacement.h`, `leader_replacement.cpp` | **new** (T9, Part C) | T9 | casualty roll, band check, six tiers, apply, mint |
| `engine/src/gamedata/branch_rank.h`, `branch_rank.cpp` | **new** (T8, Part C) | T8 | BRANCH.TXT / RANK.TXT loaders; `engine/tests/branch_rank_test.cpp`; `docs/formats/branch-rank.md` (Part C owns the detail) |
| `engine/src/gamedata/roster.{h,cpp}`, `game_set.{h,cpp}` | modify | T8 | `.LDR` fields 3, 10, 14; table loads |
| `engine/src/rules/battle_state.{h,cpp}` | modify | T8 | per-org leader pool state; health from `.LDR` f10 |
| `engine/src/shell/save_file.{h,cpp}` | modify | T8 | S9-2 six points |
| `engine/tests/combat_test_util.h` | modify | T3 (`weaponsWithIndirect` hoisted, third copy), T5 (`kGateReadyStat`); T6 (Part B: `fleeTerrain`) | |
| `engine/tests/attack_ladder_test.cpp` | **new** (T3) | T3, T4 | ranged ladder, dispatch, table, worthiness |
| `engine/tests/attack_ladder_test.cpp` (T5 appends) | modify | T5 | melee ladder, `004651c0`, Charge rungs, flank probe, `retreatHexAdmits` |
| `engine/tests/melee_ladder_screen_test.cpp` | **new** (T5) | T5 | flank modal, render test, code 5/7/6 presentation |
| `engine/tests/indirect_fire_screen_test.cpp` | modify | T3, T4 | ranged feedback shell cases |
| existing tests listed per task | modify | T2–T5 | only the assertions each task names |
| `engine/CMakeLists.txt` | modify | T2 (`combat_eligibility.cpp`), T3/T5 (test files), T8/T9 (Part C sources) | |

## Names this part introduces (binding across tasks and parts)

| Name | Kind | Introduced | Home |
|---|---|---|---|
| `AttackEligibilityOptions{bool lineOfFire; bool night; int difficulty; ChargeIntent charge;}` | struct | T2 (`lineOfFire`), T3 (`night`), T5 (`difficulty`, `charge`) | `combat_eligibility.h` |
| `ChargeIntent{kNone, kArmed, kAccepted}` | `DAT_004f4924` as the melee ladder sees it | T5 | `combat_eligibility.h` |
| `AttackRefusal` | `enum class : int` with the original codes | T3 | `movement.h` (beside `OrderResult`) |
| `OrderResult::refusal`, `AttackResult::refusal` | field, replaces `beepOnly` | T3 | `movement.h`, `combat.h` |
| `attackRefusal(AttackRefusal)` | builds a rejected `OrderResult` from the table | T3 | `combat_eligibility.h` |
| `RefusalPresentation`, `AttackRefusalFeedback`, `attackRefusalFeedback`, `attackRefusalModalText` | the one `00490330` table | T3 | `presentation.h` |
| `attackUsesRangedLadder(const BattleUnit&, const SpreadTable& weapons)` | `00416c10` dispatch | T3 | `combat_eligibility.h` |
| `worthinessThreshold`, `worthinessPasses`, `attackWorthy` | `00464e50` | T4 | `combat_eligibility.h` |
| `meleeDifficultyGatePasses` | `004651c0` | T5 | `combat_eligibility.h` |
| `retreatHexAdmits(const BattleState&, int unitIdx, int hexId, const SpreadTable& unitTypes, const ScenarioMap&, const TileInfoTable&, const TerrFxTable&, const TransFxTable&)` | `004dca30` flag 1 (Part B's exact signature and body, T6 Steps 3.3/4.1) | T5 | `combat.h` / `combat.cpp` immediately before `findRetreatHex`; **T6 moves it to `retreat.cpp`; no second copy** |
| `AttackPlan::flankWarning` | `00491260` rung 9 result (code −1) | T5 | `attack_plan.h` |
| `BattleScreenInput::eligibilityOptionsForRules()` (T2), `nightForRules()`, `presentRefusalCue(...)` (T3) | shell plumbing; the builder fills every field and is called once per entry point (once before `recomputeMoveRange`'s loop, so TURNTIME is read once per recompute) | T2, T3 | `battle_screen_input.h` |
| `eligibilityOptionsOf(const AttackOptions&)` | `resolveAttack`'s preflight options | T3 | `combat.h` decl, `combat_eligibility.cpp` def |

---

## Task 2: Behaviour-neutral ladder split (S14-3) and options-struct fold (S14-2)

**Dispatch gate:** T1 notes integrated into `stage15`. Branch `stage15-t2` from that tip.
**Files:** create `engine/src/rules/combat_eligibility.h`, `engine/src/rules/combat_eligibility.cpp`; modify `engine/src/rules/combat.h` (:250-369 out, include in), `engine/src/rules/combat.cpp` (:36-44 and :236-446 out, :10 comment, resolveAttack eligibility call :2131-2133), `engine/src/rules/attack_plan.h` (:31-33), `engine/src/rules/attack_plan.cpp` (:8-10, :22-23), `engine/src/shell/screens/battle_screen_attack.cpp` (:47-48, :140-141, :264-265, :386-387), `engine/src/shell/screens/battle_screen_input.cpp` (:88, :93-94), `engine/CMakeLists.txt` (:38), and the test call sites listed in Step 4.
**Ledger:** S14-3 (paid here), S14-2 (paid here), S11-4 (combat.cpp shrinks; record the size).
**Contract:** no behaviour change. Test count stays **1357**. All seven grinds byte-identical to the baseline.

### Caller census (grep `attackEligibilityFrom(\|planAttack(` over `engine/src engine/tests`, every match read in full)

`attackEligibilityFrom` (12 params today: `state, attackerIdx, fromHexId, mpRemainingAtFrom, targetHexId, unitTypes, weapons, map, tileInfo, terrFx, transFx, bool lineOfFire = false`):

| # | Site | Today's tail | After T2 |
|---|---|---|---|
| 1 | `engine/src/rules/attack_plan.cpp:22-23` | `…, transFx, lineOfFire)` | `…, transFx, opts)` |
| 2 | `engine/src/rules/combat.cpp:426-427` (moves to `combat_eligibility.cpp`) | `…, transFx, /*lineOfFire=*/false)` | `…, transFx, AttackEligibilityOptions{})` |
| 3 | `engine/src/rules/combat.cpp:2131-2133` (`resolveAttack`) | `…, transFx,\n opts.lineOfFire)` | `…, transFx,\n AttackEligibilityOptions{.lineOfFire = opts.lineOfFire})` |
| 4–9 | `engine/tests/combat_dispatch_test.cpp:628-629, 645-646, 681-682, 686-687, 713-714, 721-722` | `…, terrFx, transFx)` | `…, terrFx, transFx, AttackEligibilityOptions{})` |
| 10 | `engine/tests/line_of_fire_test.cpp:44-45` | `…, f.trans, lineOfFire)` | `…, f.trans, AttackEligibilityOptions{.lineOfFire = lineOfFire})` |
| 11 | `engine/tests/line_of_fire_test.cpp:65-66` | `…, makeUniformTerrFx(), f.trans).ok` | `…, makeUniformTerrFx(), f.trans, AttackEligibilityOptions{}).ok` |
| 12 | `engine/tests/attack_plan_test.cpp:191` | `…, f.terrain, f.trans).ok` | `…, f.terrain, f.trans, AttackEligibilityOptions{}).ok` |
| 13 | `engine/tests/attack_plan_test.cpp:315` | `…,f.terrain,f.trans).ok` | `…,f.terrain,f.trans,AttackEligibilityOptions{}).ok` |

`planAttack` (10 params today: `state, attackerIdx, targetHexId, unitTypes, weapons, map, tileInfo, terrFx, transFx, bool lineOfFire = false`):

| # | Site | Today's tail | After T2 |
|---|---|---|---|
| 1 | `engine/src/shell/screens/battle_screen_attack.cpp:47-48` | `…, transFx_, lineOfFireForRules())` | `…, transFx_, eligibilityOptionsForRules())` |
| 2 | `engine/src/shell/screens/battle_screen_attack.cpp:140-141` | same | same |
| 3 | `engine/src/shell/screens/battle_screen_attack.cpp:264-265` | same | same |
| 4 | `engine/src/shell/screens/battle_screen_attack.cpp:386-387` | same | same |
| 5 | `engine/src/shell/screens/battle_screen_input.cpp:93-94` | `…, transFx_, lineOfFire)` | `…, transFx_, eligibility)` (Step 3) |
| 6 | `engine/tests/battle_screen_test.cpp:4678-4682` | `…, loadTransFx(h.dir / "SPREAD/TRANSFX.TXT"))` | `…, loadTransFx(h.dir / "SPREAD/TRANSFX.TXT"), AttackEligibilityOptions{})` |
| 7 | `engine/tests/battle_screen_test.cpp:4768-4769` | `…, tiles, terrain, trans)` | `…, tiles, terrain, trans, AttackEligibilityOptions{})` |
| 8 | `engine/tests/map_renderer_test.cpp:1429-1430` | `…, rulesTrans, lof)` | `…, rulesTrans, AttackEligibilityOptions{.lineOfFire = lof})` |
| 9 | `engine/tests/stage13_corpus_test.cpp:78` | `…, terrain, trans)` | `…, terrain, trans, AttackEligibilityOptions{})` |
| 10 | `engine/tests/stage13_corpus_test.cpp:103` | same | same |
| 11 | `engine/tests/line_of_fire_test.cpp:67-68` | `…, makeUniformTerrFx(),\n f.trans)` | `…, makeUniformTerrFx(),\n f.trans, AttackEligibilityOptions{})` |
| 12 | `engine/tests/line_of_fire_test.cpp:101-102` | `…, f.trans, /*lineOfFire=*/true)` | `…, f.trans, AttackEligibilityOptions{.lineOfFire = true})` |
| 13 | `engine/tests/attack_plan_test.cpp:83` | `…, terrain, trans)` | `…, terrain, trans, AttackEligibilityOptions{})` |
| 14 | `engine/tests/charge_screen_test.cpp:1147-1150` | `…, loadTransFx(h.dir / "SPREAD/TRANSFX.TXT"))` | `…, loadTransFx(h.dir / "SPREAD/TRANSFX.TXT"), AttackEligibilityOptions{})` |

The options parameter is **required** (no default) on both functions — DRAFTING DECISION 1 — so no caller can silently take the rules defaults; tests that mean "rules defaults" write `AttackEligibilityOptions{}` explicitly. C++20 designated initializers are available (`CMAKE_CXX_STANDARD 20`); the stale "C++17 has no designated initializers" sentence in `combat.h`'s `AttackOptions` comment (:1572-1575 area) is corrected in this task.

- [ ] **Step 1: Record the base.** In the T2 worktree (before any edit) build, run the full suite serial and parallel (expect 1357/1357), and run the seven grinds with `T=t2` into `re/export/stage15-evidence/t2/grinds/<base-short-hash>/`. `cmp` each artifact against `re/export/stage15-evidence/baseline/` (stderr after the path substitution); all must match. This proves the T2 base equals the baseline.

- [ ] **Step 2: Create `combat_eligibility.h`.** Build it from the existing declarations, then edit. From `engine/src/rules`:

```sh
cd engine/src/rules
{
cat <<'EOF'
#pragma once

#include <string>

#include "gamedata/game_set.h"
#include "gamedata/spread.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"
#include "rules/battle_state.h"
#include "rules/movement.h"

namespace cwg2 {

// The attack-eligibility ladder (Stage 15 T2, QUALITY-LEDGER S14-3): moved out
// of combat.{h,cpp} as a behaviour-neutral split. combat.h includes this header,
// so every existing includer of combat.h still sees these declarations.

// Bounds guard shared by every function taking a raw `attackerIdx` into
// `state.units` (moved from combat.cpp's anonymous namespace; unchanged).
inline bool attackerIndexValid(const BattleState& state, int attackerIdx) {
    return attackerIdx >= 0 && size_t(attackerIdx) < state.units.size();
}

// The eligibility inputs that are not unit or table state (S14-2 fold of the
// former trailing `bool lineOfFire = false`). Shell and AI callers fill EVERY
// field through BattleScreenInput::eligibilityOptionsForRules(); rules tests
// that mean "rules defaults" pass `AttackEligibilityOptions{}` explicitly.
struct AttackEligibilityOptions {
    // The Line of Fire preference (prefs.ini; rules default off). Code 0xc.
    bool lineOfFire = false;
};

EOF
sed -n '250,369p' combat.h
cat <<'EOF'

}  // namespace cwg2
EOF
} > combat_eligibility.h
```

  Then edit `combat_eligibility.h` (the moved text is `combat.h:250-369`: `canAttackHex`, `checkAttackMpCost`, `AttackMpPreview`, `computeAttackMpCostPreview`, `attackEligibilityFrom`, `indirectTargetEligibility` and their comment blocks):

  - In the `attackEligibilityFrom` comment, replace the paragraph starting `` // `lineOfFire` (the Line of Fire preference, rules default off): last of all, `` with:

```cpp
// `opts.lineOfFire` (the Line of Fire preference, rules default off): last of all,
// code 0xc (00490430:69-72) rejects a Range > 1, non-indirect attack whose
// target has no terrain LOS from `fromHexId` -- `beepOnly` with an EMPTY
// reason (00490330 default: No_sir.wav only, no message). Indirect weapons
// are never blocked (their no-LOS hex is attackRangeMark's mark 2).
```

  - Replace the declaration's last line `const TransFxTable& transFx, bool lineOfFire = false);` with `const TransFxTable& transFx, const AttackEligibilityOptions& opts);`.
  - In the `indirectTargetEligibility` comment, change "Enemy-occupied aimed hexes use the full attackEligibilityFrom with lineOfFire=false." to "Enemy-occupied aimed hexes use the full attackEligibilityFrom with default options (Line of Fire off)."

- [ ] **Step 3: Create `combat_eligibility.cpp`** from the moved definitions:

```sh
{
cat <<'EOF'
#include "rules/combat_eligibility.h"

#include <vector>

#include "rules/combat.h"  // weaponIntCol, weaponIsIndirect, unitClassOf, withinWeaponReach, calcAttackNumberAtHex
#include "rules/los.h"     // attackRangeMark -- Line of Fire code 0xc
#include "rules/orders.h"  // unitCanChangeFormation, computeAttackFormationPreview

namespace cwg2 {

EOF
sed -n '236,446p' combat.cpp
cat <<'EOF'

}  // namespace cwg2
EOF
} > combat_eligibility.cpp
```

  Then edit `combat_eligibility.cpp`:

  - `attackEligibilityFrom`'s definition header (moved from `combat.cpp:370-373`) becomes:

```cpp
OrderResult attackEligibilityFrom(const BattleState& state, int attackerIdx, int fromHexId, int mpRemainingAtFrom,
                                  int targetHexId, const SpreadTable& unitTypes, const SpreadTable& weapons,
                                  const ScenarioMap& map, const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                  const TransFxTable& transFx, const AttackEligibilityOptions& opts) {
```

  - Its Line of Fire condition (moved from `combat.cpp:408`) `if (lineOfFire && gates.range > 1 &&` becomes `if (opts.lineOfFire && gates.range > 1 &&`.
  - In `indirectTargetEligibility` (moved from `combat.cpp:426-427`) the call becomes:

```cpp
        return attackEligibilityFrom(state, attackerIdx, attacker.hexId, attacker.mp, aimedHexId, unitTypes, weapons,
                                     map, tileInfo, terrFx, transFx, AttackEligibilityOptions{});
```

- [ ] **Step 4: Cut the originals and wire includes.**
  - `combat.h`: delete lines 250-369 (the block now in `combat_eligibility.h`) and add `#include "rules/combat_eligibility.h"` after `#include "rules/battle_state.h"` (:11). In the `AttackOptions` comment (`combat.h` ~:1572-1575 before the cut), replace "C++17 has no designated initializers, so a caller builds this with named-field assignment (a default-constructed `AttackOptions` then per-field `=`) rather than aggregate-initializer syntax;" with "callers build this with named-field assignment or C++20 designated initializers;".
  - `combat.cpp`: delete lines 236-446 first, then lines 36-44 (the `attackerIndexValid` comment and function; line 45 blank and the anonymous namespace close at :46 stay). Change line 10 to `#include "rules/los.h"  // losUnitToHex -- indirect resolution`. Change the resolveAttack call at pre-T2 :2131-2133 to:

```cpp
        const auto eligibility = attackEligibilityFrom(state, attackerIdx, attackerBeforeReform.hexId,
            attackerBeforeReform.mp, targetHexId, unitTypes, weapons, map, tileInfo, terrFx, transFx,
            AttackEligibilityOptions{.lineOfFire = opts.lineOfFire});
```

  - `attack_plan.h:31-33` becomes:

```cpp
AttackPlanResult planAttack(const BattleState&, int attackerIdx, int targetHexId,
    const SpreadTable& unitTypes, const SpreadTable& weapons, const ScenarioMap&,
    const TileInfoTable&, const TerrFxTable&, const TransFxTable&, const AttackEligibilityOptions& opts);
```

  - `attack_plan.cpp:8-10` signature: replace `const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx, bool lineOfFire) {` with `const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx, const AttackEligibilityOptions& opts) {`; at :22-23 replace `targetHexId, unitTypes, weapons, map, tileInfo, terrFx, transFx, lineOfFire);` with `targetHexId, unitTypes, weapons, map, tileInfo, terrFx, transFx, opts);`.
  - `battle_screen_input.h`: beside `lineOfFireForRules()` (:527) add

```cpp
    // Stage 15 T2 (S14-2): the ONE builder of the eligibility options every
    // shell and AI attack path passes to planAttack; it fills every field.
    AttackEligibilityOptions eligibilityOptionsForRules() const {
        AttackEligibilityOptions opts;
        opts.lineOfFire = lineOfFireForRules();
        return opts;
    }
```

  - `battle_screen_attack.cpp` sites 1–4 of the planAttack table: replace `lineOfFireForRules())` with `eligibilityOptionsForRules())`.
  - `battle_screen_input.cpp:88`: replace `const bool lineOfFire = lineOfFireForRules();` with

```cpp
        const AttackEligibilityOptions eligibility = eligibilityOptionsForRules();
        const bool lineOfFire = eligibility.lineOfFire;
```

    and at :93-94 replace `tileInfo_, terrFx_, transFx_, lineOfFire).result.ok)` with `tileInfo_, terrFx_, transFx_, eligibility).result.ok)` (`lineOfFire` stays in use for the `attackRangeMark` call at :97).
  - Every test site in the census tables: apply the "After T2" column exactly.
  - `engine/CMakeLists.txt:38`: add `src/rules/combat_eligibility.cpp` after `src/rules/combat.cpp` in `add_library(cwg2_rules …)`.

- [ ] **Step 5: Build and run.** Full build (0 warnings), full suite serial and parallel: **1357/1357**, 0 skipped; the four RE commands pass; `git diff --check` clean. Expected sizes: `combat.cpp` 2880 → **2660**; `combat.h` 1629 → about 1511 (−120 + 1 include − 0..2 comment lines; record the actual); `combat_eligibility.h` about 160; `combat_eligibility.cpp` about 222.

- [ ] **Step 6: Grinds.** Run the seven grinds with `T=t2` for the head. Every artifact must be byte-identical to Step 1's base (stderr after path substitution). Any difference is a T2 bug — fix it; do not attribute.

- [ ] **Step 7: Mutations** (full suite each; these prove the fold kept the option wired):

| Mutant | Expected killer |
|---|---|
| `attack_plan.cpp` candidate passes `AttackEligibilityOptions{}` instead of `opts` | `line_of_fire_test.cpp` "resolveAttack honours AttackOptions::lineOfFire without mutating state" (its `planAttack(..., {.lineOfFire = true})` check) and `indirect_fire_screen_test.cpp` "Line of Fire preference gates direct-fire shading and clicks" |
| `resolveAttack` passes `AttackEligibilityOptions{}` instead of `{.lineOfFire = opts.lineOfFire}` | `line_of_fire_test.cpp` "resolveAttack honours AttackOptions::lineOfFire without mutating state" |
| `eligibilityOptionsForRules()` leaves `lineOfFire` false | `indirect_fire_screen_test.cpp` "Line of Fire preference gates direct-fire shading and clicks" |

- [ ] **Step 8: Commit.**

```sh
git add engine/src/rules/combat_eligibility.h engine/src/rules/combat_eligibility.cpp engine/src/rules/combat.h \
  engine/src/rules/combat.cpp engine/src/rules/attack_plan.h engine/src/rules/attack_plan.cpp \
  engine/src/shell/screens/battle_screen_input.h engine/src/shell/screens/battle_screen_input.cpp \
  engine/src/shell/screens/battle_screen_attack.cpp engine/CMakeLists.txt \
  engine/tests/combat_dispatch_test.cpp engine/tests/line_of_fire_test.cpp engine/tests/attack_plan_test.cpp \
  engine/tests/battle_screen_test.cpp engine/tests/map_renderer_test.cpp engine/tests/stage13_corpus_test.cpp \
  engine/tests/charge_screen_test.cpp
git commit -m "Stage 15 T2: split the eligibility ladder into combat_eligibility and fold its options (S14-3, S14-2)

Behaviour-neutral: 1357 tests, all seven grinds byte-identical.

Co-Authored-By: <model> <noreply@anthropic.com>"
```

---

## Task 3: Ranged ladder (#41) — dispatch, `00490430` order, one ladder in `resolveAttack`, code-based feedback, night

**Dispatch gate:** T2 approved and integrated. Branch `stage15-t3`.
**Files:** modify `engine/src/rules/movement.h` (`OrderResult` :38-42), `engine/src/rules/presentation.h`, `engine/src/rules/presentation.cpp`, `engine/src/rules/combat_eligibility.h`, `engine/src/rules/combat_eligibility.cpp` (replaced in full below), `engine/src/rules/combat.h` (`AttackResult::beepOnly` → `refusal`; `AttackOptions::night`; `eligibilityOptionsOf`), `engine/src/rules/combat.cpp` (`resolveAttack` preflight), `engine/src/shell/attack_grind.cpp` (:192-193), `engine/src/shell/screens/battle_screen_input.h`, `battle_screen_input.cpp` (`rejectHint` :29-48), `battle_screen_attack.cpp` (`kNoChanceHint` :9, `rejectAttackPlan` :34-40, `finalizeAttack` :74-76 and :124-134, `issueIndirectFireOrder` :209-210), `engine/src/shell/screens/battle_screen.cpp` (`presentAttackResult` :841-880); tests: create `engine/tests/attack_ladder_test.cpp`; modify `engine/tests/combat_test_util.h`, `indirect_fire_screen_test.cpp`, `indirect_fire_test.cpp`, `line_of_fire_test.cpp`, `combat_dispatch_test.cpp`, `attack_plan_test.cpp`, `battle_screen_test.cpp`; `engine/CMakeLists.txt`.
**Ledger:** S14-2 (adds `night` to the struct — the fold's purpose), S11-4 (`combat.cpp` shrinks; record `battle_screen*.cpp`), S7-2 (the table lives in `rules/presentation`, the precedent it names).

### Original behaviour this task ports (cite in code comments)

- **Dispatch `00416c10`** (Q13, raw `416c48..416c52`): `ebx = WEAPON[+0x8c]` (Range); `cmp ebx,2; jl 416d4f` → melee `00491260`, else ranged `00490430`. On weapon Range, not distance.
- **Ranged ladder `00490430`** (Q13, raw `490565..490623`; `t1/raw_490430.txt`), first failing rung wins (each `jmp 4905e2` / `test esi,esi; jne`):

| Rung | Raw | Condition | Code |
|---|---|---|---|
| 1 | `49056d` | TURNTIME column 2 of the current schedule row == 1 (Q11) | 0xd |
| 2 | `490588`, `4905a3` | formation (`+0xb0`) == 0 and UNITTYPE "Form Change" (`+0x4c`) ≠ 0 | 10 |
| 3 | `4905bb` | `mp - TERRFX(target).Attack (+0x18) < 0` (`sub; jns`) | 1 |
| 4 | `4905c7` | `distance(DAT_004f9ed4 = own hex, target) > Range` (`cmp; jle`) | 0xb |
| 5 | `4905d4` | supply ≤ 0 (`cmp 0; jg`) | 3 |
| 6 | `4905f0` | `00464e50(unit, target, own hex) == 0` — **T4**; T3 keeps Stage 14's empty-hex-only copy here | 2 |
| 7 | `490609..49061e` | `00433350(unit, target) == 0` and Line of Fire (`DAT_005f3df9`) on | 0xc |

- **0xc is not final at once (Q13).** `490623 cmp esi,0xc; je 490630` sends 0 and 0xc into the indirect block when `DAT_004f9ef0` (indirect weapon) ≠ 0: target kind `004752d0` 2 (enemy) with spotted `+0xf4` ≠ 0 → `esi = 0` (`4906c1..4906fa`); kind 0 (empty), or 2 unspotted → the `0x77` consent, Yes → 0, No → 10 (`4906a8..4906be`). With a direct weapon 0xc returns through `490796 jne 490bc9` → `4911cf`. The port is all-visible (spotted = true), so **0xc stands exactly when the weapon is not indirect**; for an indirect weapon an enemy target clears it and an empty target goes to the existing consent (`PendingIndirectFire`). Friendly targets never reach the ladder (port-only gate).
- **Feedback `00490330`** (orders.md "Stage 15 T1: refusal code → feedback map"; jump table `4903f4`): message arms 1→40, 2→41, 3→42, 6→44, 7→39, 0xd→187 (`004b55a0`, no sound); 10 → bare `ret`; 0, 5, 0xb, 0xc, −1 and anything else → default arm `audio_PlaySfx(4,1)` (No_sir) unless `ai_IsAutoPlayEnabled()`. Code 5 follows `00464a70`'s own modal. AI-issued refusals show and play nothing (Q12).
- **Night (Q11):** only TURNTIME column 2 == 1; the port's `TurnController::isNight` (`rules/turn.cpp:196-199`) is exactly that test. `BattleModel::night` is the start-of-battle art flag (`main.cpp:723-726`), **not** the per-turn rule; do not use it.

### Behaviour changes (each one is intended; tests below pin them)

1. Ranged attacks are refused in the table order above; supply and the unlimber test move from the port-only gates into the ladders. Port-only gates (index, side, already fired, occupancy) stay first.
2. Melee attacks get the night rung first; their remaining order is unchanged until T5 (supply 3 → reach 1 → reform 1 → Attack MP 1).
3. `resolveAttack` runs the same ladder once (no `canAttackHex` pre-emption), so a ranged reach-plus-supply double failure reports 0xb, and night is refused before supply.
4. Feedback by code. Message codes show the original string as the modal **and** the port's hint strip, with **no No_sir** (DRAFTING DECISION 2); 0xb/0xc play No_sir only; code 10 is silent (no hint, no sound, no modal); port-only gates keep today's hint + No_sir + modal. Strings 40/41/42/187 replace the port's short texts ("Out of supply", "Sir, there is no chance of attacking that enemy at this range.") wherever a ladder code applies (DRAFTING DECISION 3).

### Step 1: Failing rules tests

- [ ] Hoist `weaponsWithIndirect` (its third copy would be this task's test; fold-at-third). Add to `engine/tests/combat_test_util.h` after `makeWeapons()`:

```cpp
// makeWeapons() plus the CanSee/Can't See columns and an indirect 506 row
// (Range `range`, Indirect? 2, CanSee 100, Can't See 60) at idx 3 -- the
// Stage 14 howitzer shape (hoisted, Stage 15 T3: third consumer).
inline SpreadTable weaponsWithIndirect(int range = 5) {
    SpreadTable t = makeWeapons();
    t.header.push_back("CanSee");
    t.header.push_back("Can't See");
    for (auto& r : t.rows) { r.push_back("0"); r.push_back("0"); }
    t.rows.push_back({"506", std::to_string(range), "200", "200", "2", "8", "1", "30", "24", "18", "12", "6", "3",
                      "100", "60"});
    return t;  // idx 3
}
```

  Delete the file-local copies: `engine/tests/indirect_fire_test.cpp:21-29` (`SpreadTable weaponsWithIndirect(int range = 5) {…}`) and `engine/tests/line_of_fire_test.cpp:14-21` (`SpreadTable weaponsWithIndirect() {…}`). Both files already `using namespace cwg2::rules_test;`.

- [ ] Create `engine/tests/attack_ladder_test.cpp`:

```cpp
#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>

#include "combat_test_util.h"
#include "rules/attack_plan.h"
#include "rules/combat.h"
#include "rules/combat_eligibility.h"
#include "rules/orders.h"
#include "rules/presentation.h"

using namespace cwg2;
using namespace cwg2::rules_test;

namespace {
// UNITTYPE idx 0 = 9001 infantry (class 1), 1 = 9007 artillery (class 7, Form Change 1),
// 2 = 9009 heavy artillery (class 9, Form Change 0: no limber toggle), 3 = 9005 cavalry (class 5).
SpreadTable ladderUnitTypes() {
    SpreadTable t;
    t.header = {"ID", "MP", "class", "Stack", "Form Change"};
    t.rows = {{"9001", "5", "1", "1", "1"}, {"9007", "5", "7", "2", "1"}, {"9009", "5", "9", "0", "0"},
              {"9005", "5", "5", "1", "1"}};
    return t;
}
// makeUniformTerrFx()'s class-1 rows plus class-7 rows (both formations) with Attack 4 and
// Morale 0: the ranged MP rung reads a resolved Attack cost, and a class-7 attack number is
// exactly stat9 * 4 * 0.2 * 0.02 = stat9 * 0.016 (no leader, flat map, Morale 0).
TerrFxTable ladderTerrFx() {
    const std::string tsv =
        kTerrFxHeader +
        "1\tGrass\t1\t0\tGrass\t0\t1\t3\t0\t3\t0\t1\t6\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tGrass\r\n"
        "1\tGrass\t1\t1\tGrass\t0\t1\t3\t0\t3\t0\t1\t6\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tGrass\r\n"
        "1\tGrass\t7\t0\tGrass\t0\t1\t3\t4\t3\t0\t1\t6\t2\t0\t0\t0\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tGrass\r\n"
        "1\tGrass\t7\t1\tGrass\t0\t1\t3\t4\t3\t0\t1\t6\t2\t0\t0\t0\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tGrass\r\n";
    return parseTerrFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TERRFX.TXT");
}
struct Ladder {
    ScenarioMap map = makeUniformMap(10, 10);
    TileInfoTable tiles = makeUniformTileInfo();
    TransFxTable trans = treeTransFx();
    TerrFxTable terrFx = ladderTerrFx();
    SpreadTable types = ladderUnitTypes();
    SpreadTable weapons = weaponsWithIndirect();  // idx 0 501 R0, 1 502 R1, 2 505 R5, 3 506 R5 indirect
    BattleState state;
    OrderResult eligible(int targetHexId, AttackEligibilityOptions opts = {}) const {
        const BattleUnit& a = state.units[0];
        return attackEligibilityFrom(state, 0, a.hexId, a.mp, targetHexId, types, weapons, map, tiles, terrFx, trans,
                                     opts);
    }
};
// A deployed artillery piece (idx 0) at 202 with weapon `weaponIdx`, stats 90/90/90
// (attack number 1.44), MP 5, supply 8; an enemy infantry (idx 1) at `targetHex`.
Ladder gunVsInfantry(int weaponIdx = 2, int targetHex = 205) {
    Ladder f;
    BattleUnit gun;
    gun.side = 0; gun.hexId = 202; gun.unitTypeIdx = 1; gun.weaponIdx = weaponIdx;
    gun.men = gun.origMen = 100; gun.supply = 8; gun.mp = 5; gun.formation = 1;
    gun.stat7 = gun.stat8 = gun.stat9 = 90;
    f.state.addUnit(gun);
    BattleUnit foe = gun;
    foe.side = 1; foe.hexId = targetHex; foe.unitTypeIdx = 0; foe.weaponIdx = 0;
    f.state.addUnit(foe);
    return f;
}
// An infantry attacker (idx 0, weapon 501, formation 1) at 202 and an enemy at `targetHex`.
Ladder infantryVsInfantry(int targetHex = 203) {
    Ladder f = gunVsInfantry(0, targetHex);
    f.state.units[0].unitTypeIdx = 0;
    return f;
}
void requireRefusal(const OrderResult& r, AttackRefusal code) {
    CHECK_FALSE(r.ok);
    CHECK(r.refusal == code);
    const AttackRefusalFeedback fb = attackRefusalFeedback(code);
    CHECK(r.reason == std::string(fb.text ? fb.text : ""));
}
}  // namespace

TEST_CASE("Ranged ladder: one literal per 00490430 rung", "[stage15][ladder]") {
    CHECK(gunVsInfantry().eligible(205).ok);
    {
        const auto f = gunVsInfantry();
        requireRefusal(f.eligible(205, {.night = true}), AttackRefusal::kNight);  // 1: 49056d
    }
    {
        auto f = gunVsInfantry();
        f.state.units[0].formation = 0;  // limbered, Form Change 1
        requireRefusal(f.eligible(205), AttackRefusal::kLimbered);  // 2: 490588/4905a3, silent
        f.state.units[0].unitTypeIdx = 2;  // Heavy Artillery: Form Change 0 -- exempt by data
        CHECK(f.eligible(205).ok);
    }
    {
        auto f = gunVsInfantry();
        f.state.units[0].mp = 3;  // Attack 4: 3 - 4 < 0
        requireRefusal(f.eligible(205), AttackRefusal::kNoPath);  // 3: 4905bb
        f.state.units[0].mp = 4;  // 4 - 4 == 0 passes (jns)
        CHECK(f.eligible(205).ok);
    }
    {
        auto f = gunVsInfantry(2, 208);  // distance 6 > Range 5
        requireRefusal(f.eligible(208), AttackRefusal::kOutOfReach);  // 4: 4905c7, No_sir only
        f.state.moveUnit(1, 207);  // distance 5 == Range
        CHECK(f.eligible(207).ok);
    }
    {
        auto f = gunVsInfantry();
        f.state.units[0].supply = 0;
        requireRefusal(f.eligible(205), AttackRefusal::kNoSupply);  // 5: 4905d4
    }
    {
        auto f = gunVsInfantry();
        hexRef(f.map, 203).u2 = 32768;  // TRANSFX Tree between 202 and 205
        CHECK(f.eligible(205).ok);       // Line of Fire off
        requireRefusal(f.eligible(205, {.lineOfFire = true}), AttackRefusal::kLineOfFire);  // 7: 49061e
    }
}

TEST_CASE("Ranged 0xc stands only for a direct weapon (490623 late return, Q13)", "[stage15][ladder]") {
    auto f = gunVsInfantry(/*506 indirect*/ 3);
    hexRef(f.map, 203).u2 = 32768;
    CHECK(f.eligible(205, {.lineOfFire = true}).ok);  // enemy kind 2, spotted: 0xc cleared
    CHECK(indirectTargetEligibility(f.state, 0, 204, f.types, f.weapons, f.map, f.tiles, f.terrFx, f.trans,
                                    {.lineOfFire = true})
              .ok);  // empty aimed hex: the 0x77 consent decides, never 0xc
}

TEST_CASE("Ranged ladder double failures: the earlier rung wins", "[stage15][ladder]") {
    {
        auto f = gunVsInfantry();
        f.state.units[0].formation = 0;
        requireRefusal(f.eligible(205, {.night = true}), AttackRefusal::kNight);  // night + limbered
    }
    {
        auto f = gunVsInfantry();
        f.state.units[0].formation = 0;
        f.state.units[0].mp = 3;
        requireRefusal(f.eligible(205), AttackRefusal::kLimbered);  // limbered + MP
    }
    {
        auto f = gunVsInfantry(2, 208);
        f.state.units[0].mp = 3;
        requireRefusal(f.eligible(208), AttackRefusal::kNoPath);  // MP + reach
    }
    {
        auto f = gunVsInfantry(2, 208);
        f.state.units[0].supply = 0;
        requireRefusal(f.eligible(208), AttackRefusal::kOutOfReach);  // reach + supply
    }
    {
        auto f = gunVsInfantry();
        f.state.units[0].supply = 0;
        hexRef(f.map, 203).u2 = 32768;
        requireRefusal(f.eligible(205, {.lineOfFire = true}), AttackRefusal::kNoSupply);  // supply + Line of Fire
    }
}

TEST_CASE("Dispatch is on weapon Range >= 2, not on distance (00416c10)", "[stage15][ladder]") {
    BattleUnit u;
    const SpreadTable weapons = weaponsWithIndirect();
    u.weaponIdx = 0; CHECK_FALSE(attackUsesRangedLadder(u, weapons));  // Range 0
    u.weaponIdx = 1; CHECK_FALSE(attackUsesRangedLadder(u, weapons));  // Range 1
    u.weaponIdx = 2; CHECK(attackUsesRangedLadder(u, weapons));        // Range 5
    u.weaponIdx = 3; CHECK(attackUsesRangedLadder(u, weapons));        // Range 5, indirect
    // A Range 5 gun attacking an ADJACENT hex takes the ranged ladder: the limber rung,
    // which the melee ladder does not have, refuses it.
    auto f = gunVsInfantry(2, 203);
    f.state.units[0].formation = 0;
    requireRefusal(f.eligible(203), AttackRefusal::kLimbered);
}

TEST_CASE("Melee ladder: night is rung 1 (00491260 4912b1)", "[stage15][ladder]") {
    CHECK(infantryVsInfantry().eligible(203).ok);
    requireRefusal(infantryVsInfantry().eligible(203, {.night = true}), AttackRefusal::kNight);
    auto f = infantryVsInfantry();
    f.state.units[0].supply = 0;
    requireRefusal(f.eligible(203, {.night = true}), AttackRefusal::kNight);  // night + supply
    requireRefusal(f.eligible(203), AttackRefusal::kNoSupply);
}

TEST_CASE("indirectTargetEligibility runs the ranged ladder on empty and occupied hexes", "[stage15][ladder]") {
    const auto check = [](const Ladder& f, int hex, AttackEligibilityOptions opts) {
        return indirectTargetEligibility(f.state, 0, hex, f.types, f.weapons, f.map, f.tiles, f.terrFx, f.trans,
                                         opts);
    };
    const auto f = gunVsInfantry(3);
    requireRefusal(check(f, 205, {.night = true}), AttackRefusal::kNight);  // occupied
    requireRefusal(check(f, 204, {.night = true}), AttackRefusal::kNight);  // empty
    requireRefusal(check(f, 208, {}), AttackRefusal::kOutOfReach);          // empty, distance 6
    CHECK(check(f, 204, {}).ok);
}

TEST_CASE("resolveAttack runs the same ladder once, before any mutation", "[stage15][ladder]") {
    {
        auto f = gunVsInfantry(2, 208);
        f.state.units[0].supply = 0;
        const BattleState before = f.state;
        FixedRng rng(0);
        const AttackResult r = resolveAttack(f.state, 0, 208, f.types, f.weapons, f.terrFx, f.trans, f.tiles, f.map,
                                             rng, nullptr);
        CHECK_FALSE(r.ok);
        CHECK(r.refusal == AttackRefusal::kOutOfReach);  // canAttackHex's supply-first order no longer pre-empts
        CHECK(r.reason.empty());
        CHECK(f.state == before);
    }
    {
        auto f = gunVsInfantry();
        f.state.units[0].supply = 0;
        const BattleState before = f.state;
        FixedRng rng(0);
        AttackOptions opts;
        opts.night = true;
        const AttackResult r = resolveAttack(f.state, 0, 205, f.types, f.weapons, f.terrFx, f.trans, f.tiles, f.map,
                                             rng, nullptr, opts);
        CHECK(r.refusal == AttackRefusal::kNight);  // night before supply
        CHECK(r.reason == kNightText);
        CHECK(f.state == before);
    }
}

TEST_CASE("The 00490330 table: one presentation per refusal code", "[stage15][ladder]") {
    using RP = RefusalPresentation;
    const auto kind = [](AttackRefusal c) { return attackRefusalFeedback(c).kind; };
    const auto text = [](AttackRefusal c) { return std::string(attackRefusalFeedback(c).text); };
    CHECK(kind(AttackRefusal::kNone) == RP::kPortGate);
    CHECK(kind(AttackRefusal::kNoPath) == RP::kMessage);            CHECK(text(AttackRefusal::kNoPath) == kNoPathText);
    CHECK(kind(AttackRefusal::kNotWorthy) == RP::kMessage);         CHECK(text(AttackRefusal::kNotWorthy) == kNotWorthyText);
    CHECK(kind(AttackRefusal::kNoSupply) == RP::kMessage);          CHECK(text(AttackRefusal::kNoSupply) == kNoSupplyText);
    CHECK(kind(AttackRefusal::kChargeRefused) == RP::kReasonThenNoSir);
    CHECK(kind(AttackRefusal::kChargeNoSupply) == RP::kMessage);    CHECK(text(AttackRefusal::kChargeNoSupply) == kChargeNotEnoughSupplyText);
    CHECK(kind(AttackRefusal::kChargeLosingHeart) == RP::kMessage); CHECK(text(AttackRefusal::kChargeLosingHeart) == kChargeLosingHeartText);
    CHECK(kind(AttackRefusal::kLimbered) == RP::kSilent);
    CHECK(kind(AttackRefusal::kOutOfReach) == RP::kNoSir);
    CHECK(kind(AttackRefusal::kLineOfFire) == RP::kNoSir);
    CHECK(kind(AttackRefusal::kNoSafeFallback) == RP::kNoSir);
    CHECK(kind(AttackRefusal::kNight) == RP::kMessage);             CHECK(text(AttackRefusal::kNight) == kNightText);
    CHECK(attackRefusalModalText(AttackRefusal::kNone, "") == std::optional<std::string>(kPortGateFallbackText));
    CHECK(attackRefusalModalText(AttackRefusal::kNone, "This unit has already fired") ==
          std::optional<std::string>("This unit has already fired"));
    CHECK(attackRefusalModalText(AttackRefusal::kNight, "") == std::optional<std::string>(kNightText));
    CHECK(attackRefusalModalText(AttackRefusal::kOutOfReach, "") == std::nullopt);
    CHECK(attackRefusalModalText(AttackRefusal::kLimbered, "") == std::nullopt);
    CHECK(attackRefusalModalText(AttackRefusal::kChargeRefused, "") == std::nullopt);
    CHECK(attackRefusalModalText(AttackRefusal::kChargeRefused, kChargeInsufficientMoraleText) ==
          std::optional<std::string>(kChargeInsufficientMoraleText));
    // string_3.txt 40/42 and string_12.txt 187, verbatim, joined with "\n" (orders.h kCharge*Text convention).
    CHECK(std::string(kNoPathText) == "Sir, there is no chance of attacking that enemy.\nTime is too short, they "
                                      "are too far away,\nand the countryside is unforgiving.");
    CHECK(std::string(kNoSupplyText) == "What shall we do, stone them?\nWe have no cartridges!");
    CHECK(std::string(kNightText) == "Sir, I can scarce see my hand, let alone the enemy.\nNo army can fight by "
                                     "night.\nIf you must move us, then so be it.\nI say let them as can, sleep.");
}

TEST_CASE("canAttackHex is the terrain-free subset of the ladders, in ladder order", "[stage15][ladder]") {
    const auto can = [](const Ladder& f, int hex) {
        return canAttackHex(f.state, 0, hex, f.types, f.weapons, f.map);
    };
    {
        auto f = gunVsInfantry(2, 208);
        f.state.units[0].formation = 0;
        requireRefusal(can(f, 208), AttackRefusal::kLimbered);    // limbered + reach
        f.state.units[0].formation = 1;
        f.state.units[0].supply = 0;
        requireRefusal(can(f, 208), AttackRefusal::kOutOfReach);  // reach + supply
    }
    {
        auto f = infantryVsInfantry(205);
        f.state.units[0].supply = 0;
        requireRefusal(can(f, 205), AttackRefusal::kNoSupply);    // melee interim: supply before reach (T5 flips)
    }
}
```

  Register `tests/attack_ladder_test.cpp` in `add_executable(cwg2_tests …)` (`engine/CMakeLists.txt:104`).

- [ ] **Red build.** Add, as stubs that compile and keep today's behaviour: `AttackRefusal` and `OrderResult::refusal` (keep `beepOnly` beside it for the red build only), the `presentation.h` declarations and string constants with the real texts and a stub `attackRefusalFeedback` returning `{RefusalPresentation::kPortGate, nullptr}` and `attackRefusalModalText` returning `std::nullopt`, `AttackEligibilityOptions::night`, `attackUsesRangedLadder` (real body), `AttackOptions::night`, `indirectTargetEligibility`'s new options parameter (ignored), `AttackResult::refusal`. Run `./engine/build/cwg2_tests '[stage15][ladder]'`: every case except "Dispatch …"'s four `attackUsesRangedLadder` checks fails on its `refusal`/`ok` assertions. Record the output.

### Step 2: Implementation — rules

- [ ] `engine/src/rules/movement.h`: replace `struct OrderResult {…}` (:38-42) with

```cpp
// Stage 15 T3: the original attack refusal code -- the key 00490330 switches on
// (re/notes/combat.md "Stage 15 T1 pins" Q1/Q13; orders.md "Stage 15 T1:
// refusal code -> feedback map"). A rejected attack carries it so ONE table
// (rules/presentation.h attackRefusalFeedback) decides the feedback. kNone: no
// original code -- a port-only gate (invalid index, wrong side, already fired,
// target occupancy) or a non-attack order. Codes 4, 8 and 9 have no live
// producer (Q1) and no enumerator; 11 and 12 none either.
enum class AttackRefusal : int {
    kNone = 0,
    kNoPath = 1,             // string 40: melee no path / 00491760; ranged Attack MP
    kNotWorthy = 2,          // string 41: 00464e50; melee also 004651c0
    kNoSupply = 3,           // string 42: supply <= 0
    kChargeRefused = 5,      // 00464a70's own modal (pool short / confirm declined), then No_sir
    kChargeNoSupply = 6,     // string 44: supply - Charge - 1 < 0
    kChargeLosingHeart = 7,  // string 39
    kLimbered = 10,          // silent (bare ret at 4903f3)
    kOutOfReach = 0xb,       // No_sir only
    kLineOfFire = 0xc,       // No_sir only
    kNight = 0xd,            // string 187
    kNoSafeFallback = -1,    // melee flank probe; WARNING 0x65 not answered Yes, then No_sir
};

struct OrderResult {
    bool ok = false;
    std::string reason;
    AttackRefusal refusal = AttackRefusal::kNone;
};
```

- [ ] `engine/src/rules/presentation.h`: add `#include <optional>` and `#include "rules/movement.h"`, and before the closing namespace:

```cpp
// Stage 15 T3: how the shell presents a rejected attack -- the port's mirror of
// 00490330 (jump table 4903f4; orders.md "Stage 15 T1: refusal code -> feedback
// map"). The ONE table both shell funnels read: BattleScreenInput::
// presentRefusalCue (hint strip and sound) and BattleScreen::presentAttackResult
// (the modal). AI-issued refusals present nothing (Q12); the shell checks that
// before consulting the table.
enum class RefusalPresentation {
    kPortGate,         // no original code: the port's existing hint + No_sir + modal (reason, else the fallback)
    kMessage,          // a message arm (004b55a0): modal `text`, no sound; the port also sets the hint strip
    kNoSir,            // the default arm: audio_PlaySfx(4,1) only
    kReasonThenNoSir,  // code 5: 00464a70 already raised its own modal (the rejection reason, if any), then No_sir
    kSilent,           // code 10: bare ret
};
struct AttackRefusalFeedback {
    RefusalPresentation kind = RefusalPresentation::kPortGate;
    const char* text = nullptr;  // kMessage only
};
AttackRefusalFeedback attackRefusalFeedback(AttackRefusal code);
// The modal BattleScreen::presentAttackResult opens for a rejection, or nullopt:
// kPortGate -> `reason`, else kPortGateFallbackText; kMessage -> the table text;
// kReasonThenNoSir -> `reason` when non-empty; kNoSir and kSilent -> none.
std::optional<std::string> attackRefusalModalText(AttackRefusal code, const std::string& reason);

// The port's own fallback for a port-only gate with an empty reason (unchanged text).
inline constexpr const char* kPortGateFallbackText = "Sir, there is no chance of attacking that enemy at this range.";
// RT_STRING texts (re/export-resources string_3.txt 40-42, string_12.txt 187), joined
// with "\n" per orders.h's kCharge*Text convention. 41 keeps the port's existing
// single-line form (its continuation line starts with a space).
inline constexpr const char* kNoPathText =
    "Sir, there is no chance of attacking that enemy.\nTime is too short, they are too far away,\n"
    "and the countryside is unforgiving.";
inline constexpr const char* kNotWorthyText = "This unit is so beat up, they wouldn't attack a chicken coop.";
inline constexpr const char* kNoSupplyText = "What shall we do, stone them?\nWe have no cartridges!";
inline constexpr const char* kNightText =
    "Sir, I can scarce see my hand, let alone the enemy.\nNo army can fight by night.\n"
    "If you must move us, then so be it.\nI say let them as can, sleep.";
```

- [ ] `engine/src/rules/presentation.cpp`: add `#include "rules/orders.h"` (for `kChargeLosingHeartText`, `kChargeNotEnoughSupplyText`) and

```cpp
AttackRefusalFeedback attackRefusalFeedback(AttackRefusal code) {
    using RP = RefusalPresentation;
    switch (code) {
        case AttackRefusal::kNone: return {RP::kPortGate, nullptr};
        case AttackRefusal::kNoPath: return {RP::kMessage, kNoPathText};                            // 1 -> 40
        case AttackRefusal::kNotWorthy: return {RP::kMessage, kNotWorthyText};                      // 2 -> 41
        case AttackRefusal::kNoSupply: return {RP::kMessage, kNoSupplyText};                        // 3 -> 42
        case AttackRefusal::kChargeRefused: return {RP::kReasonThenNoSir, nullptr};                 // 5 -> default
        case AttackRefusal::kChargeNoSupply: return {RP::kMessage, kChargeNotEnoughSupplyText};     // 6 -> 44
        case AttackRefusal::kChargeLosingHeart: return {RP::kMessage, kChargeLosingHeartText};      // 7 -> 39
        case AttackRefusal::kLimbered: return {RP::kSilent, nullptr};                               // 10 -> ret
        case AttackRefusal::kNight: return {RP::kMessage, kNightText};                              // 0xd -> 187
        case AttackRefusal::kOutOfReach:
        case AttackRefusal::kLineOfFire:
        case AttackRefusal::kNoSafeFallback: return {RP::kNoSir, nullptr};                          // default arm
    }
    return {RP::kNoSir, nullptr};  // 490334..490338: any other code takes the default arm
}

std::optional<std::string> attackRefusalModalText(AttackRefusal code, const std::string& reason) {
    const AttackRefusalFeedback fb = attackRefusalFeedback(code);
    switch (fb.kind) {
        case RefusalPresentation::kPortGate: return reason.empty() ? std::string(kPortGateFallbackText) : reason;
        case RefusalPresentation::kMessage: return std::string(fb.text);
        case RefusalPresentation::kReasonThenNoSir:
            return reason.empty() ? std::nullopt : std::optional<std::string>(reason);
        case RefusalPresentation::kNoSir:
        case RefusalPresentation::kSilent: return std::nullopt;
    }
    return std::nullopt;
}
```

- [ ] `engine/src/rules/combat_eligibility.h` (T2 text): in `AttackEligibilityOptions` add after `lineOfFire`:

```cpp
    // Night: TURNTIME column 2 == 1 at the current schedule row (combat.md Q11).
    // Both ladders refuse code 0xd first. The shell passes TurnController::isNight;
    // headless callers pass false explicitly.
    bool night = false;
```

  and after the struct:

```cpp
// 00416c10 (raw 416c48..416c52, combat.md Q13): weapon Range >= 2 takes the ranged
// ladder 00490430, everything else the melee ladder 00491260 -- on Range, not distance.
bool attackUsesRangedLadder(const BattleUnit& unit, const SpreadTable& weapons);
// A rejected OrderResult carrying `code` and the 00490330 table's message text
// (empty for codes without one) -- the one constructor every ladder rung uses.
OrderResult attackRefusal(AttackRefusal code);
```

  Replace the `canAttackHex` comment block with:

```cpp
// The terrain-free subset of the two ladders, in ladder order, for callers that
// hold no terrain tables (Stage 15 T3; QUALITY-LEDGER S15-A2): port-only gates,
// then -- ranged -- limber (10), reach (0xb), supply (3); melee -- supply (3),
// reach (1). No night, MP, worthiness, difficulty or Line of Fire rung: use
// attackEligibilityFrom for a complete answer. resolveAttack no longer calls it.
```

  Replace the `checkAttackMpCost` comment's last sentence group with a first line `// Refuses with code 1 (attackRefusal(AttackRefusal::kNoPath)) when the Attack cost exceeds the live MP.` (keep the rest). In `AttackMpPreview` delete the `std::string reason;` member. Replace the `attackEligibilityFrom` comment block with:

```cpp
// Complete pure attack eligibility at a hypothetical fromHexId and MP (no
// mutation, RNG or scratch state). Port-only gates first (index, side, already
// fired, target occupancy); then the ladder chosen by attackUsesRangedLadder:
// - ranged, 00490430 (Q13): 0xd night, 10 limbered, 1 Attack MP, 0xb reach,
//   3 supply, 2 worthiness (T4), 0xc Line of Fire (direct weapons only);
// - melee, 00491260 (Q1): 0xd night, then (until T5) 3 supply, 1 reach,
//   1 reform preview, 1 Attack MP. Range 0 and 1 keep the Stage 13 complete
//   move + Form + Attack budget (orders.md Stage 13 T1; Q2).
// The first failing rung wins; the result carries its AttackRefusal and the
// table's text. resolveAttack calls this BEFORE reform so rejection spends no
// fatigue or RNG; planAttack uses it with each exact path's result MP.
```

  Replace the `indirectTargetEligibility` comment and declaration with:

```cpp
// 00490430 for an indirect weapon's AIMED hex: port-only gates with an empty hex
// allowed (004161e0 never attacks a friendly hex), then the ranged ladder above
// for both an empty and an occupied hex. 0xc never stands for an indirect weapon
// (Q13); an empty hex then asks the 0x77 consent in the shell.
OrderResult indirectTargetEligibility(const BattleState& state, int attackerIdx, int aimedHexId,
                                      const SpreadTable& unitTypes, const SpreadTable& weapons,
                                      const ScenarioMap& map, const TileInfoTable& tileInfo,
                                      const TerrFxTable& terrFx, const TransFxTable& transFx,
                                      const AttackEligibilityOptions& opts);
```

- [ ] Replace `engine/src/rules/combat_eligibility.cpp` in full with:

```cpp
#include "rules/combat_eligibility.h"

#include <vector>

#include "rules/combat.h"        // weaponIntCol, weaponIsIndirect, unitClassOf, withinWeaponReach, calcAttackNumberAtHex
#include "rules/los.h"           // attackRangeMark -- Line of Fire code 0xc
#include "rules/orders.h"        // unitCanChangeFormation, computeAttackFormationPreview
#include "rules/presentation.h"  // attackRefusalFeedback

namespace cwg2 {

namespace {

// Port-only gates (spec Lane A: no original code, "stay ahead of the ladder,
// unchanged"): attacker index -> side -> already fired -> target occupancy (empty
// refused unless `allowEmptyTarget`, the Stage 14 indirect aimed hex; a friendly
// hex always refused). Supply and the unlimber test are ladder rungs (T3).
OrderResult portOnlyGates(const BattleState& state, int attackerIdx, int targetHexId, bool allowEmptyTarget) {
    if (!attackerIndexValid(state, attackerIdx)) return {false, ""};
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    if (attacker.side != state.currentSide) return {false, ""};
    if (attacker.fired) return {false, "This unit has already fired"};
    const std::vector<int>& occupants = state.unitsAt(targetHexId);
    if (occupants.empty()) {
        if (!allowEmptyTarget) return {false, ""};
    } else if (state.units[size_t(occupants[0])].side == attacker.side) {
        return {false, ""};
    }
    return {true, ""};
}

// 00490430 rung 2 (raw 490588, 4905a3): formation 0 and UNITTYPE "Form Change"
// (+0x4c) != 0 -- the same column unitCanChangeFormation reads. Heavy Artillery
// (Form Change 0, corpus-verified) is exempt by data.
bool limbered(const BattleUnit& attacker, const SpreadTable& unitTypes) {
    return attacker.formation == 0 && unitCanChangeFormation(attacker, unitTypes);
}

// Stage 14's private 00464e50 copy (attack number only), kept at ranged rung 6 for
// an EMPTY aimed hex until T4 replaces it with the shared helper on every target.
bool stage14EmptyHexWorthy(const BattleState& state, int attackerIdx, int targetHexId, int range,
                           const SpreadTable& unitTypes, const SpreadTable& weapons, const ScenarioMap& map,
                           const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx) {
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    const bool lowerFloor = range > 1 || (unitClassOf(attacker, unitTypes) == 5 && attacker.formation == 0);
    const double attackNumberFloor = lowerFloor ? 1.1 : 1.2;
    return calcAttackNumberAtHex(state, attackerIdx, targetHexId, unitTypes, weapons, terrFx, transFx, tileInfo,
                                 map) > attackNumberFloor;
}

// The ranged ladder 00490430 (raw 490565..490623, combat.md Q13): the first
// failing rung wins. `fromHexId` is the attacker's own hex (DAT_004f9ed4 there;
// a ranged attack never moves) and `mpRemaining` its live MP.
OrderResult rangedLadder(const BattleState& state, int attackerIdx, int fromHexId, int mpRemaining, int targetHexId,
                         const SpreadTable& unitTypes, const SpreadTable& weapons, const ScenarioMap& map,
                         const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx,
                         const AttackEligibilityOptions& opts) {
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    const int range = weaponIntCol(attacker, weapons, "Range", 0);
    if (opts.night) return attackRefusal(AttackRefusal::kNight);                      // 1: 49056d
    if (limbered(attacker, unitTypes)) return attackRefusal(AttackRefusal::kLimbered);  // 2: 490588/4905a3
    const AttackMpPreview mp = computeAttackMpCostPreview(targetHexId, attacker.formation, mpRemaining,
                                                          attacker.unitTypeIdx, unitTypes, map, tileInfo, terrFx,
                                                          transFx, range);
    if (!mp.ok) return attackRefusal(AttackRefusal::kNoPath);                           // 3: 4905bb mp - Attack < 0
    if (!withinWeaponReach(fromHexId, targetHexId, range))
        return attackRefusal(AttackRefusal::kOutOfReach);                               // 4: 4905c7 distance > Range
    if (attacker.supply <= 0) return attackRefusal(AttackRefusal::kNoSupply);           // 5: 4905d4
    // 6: 4905f0 00464e50 (code 2). T4 applies it to every target.
    if (state.unitsAt(targetHexId).empty() &&
        !stage14EmptyHexWorthy(state, attackerIdx, targetHexId, range, unitTypes, weapons, map, tileInfo, terrFx,
                               transFx))
        return attackRefusal(AttackRefusal::kNotWorthy);
    // 7: 490609..49061e -- 0xc when Line of Fire is on and the LOS walk fails. Not
    // final at once (490623 cmp esi,0xc; je 490630): an indirect weapon's block
    // clears it (enemy target kind 2, spotted under the port's all-visible model,
    // 4906c1..4906fa) or replaces it by the 0x77 consent (empty target), so it
    // stands only for a direct weapon (490796 jne 490bc9 -> 4911cf).
    if (opts.lineOfFire && !weaponIsIndirect(attacker, weapons) &&
        attackRangeMark(fromHexId, targetHexId, range, /*weaponIndirect=*/false, /*lineOfFire=*/true, map,
                        transFx) == AttackRangeMark::kNone)
        return attackRefusal(AttackRefusal::kLineOfFire);
    return {true, ""};
}

// The melee ladder 00491260 (combat.md Q1). T3 ports only rung 1 (night, 4912b1);
// T5 replaces the rest with the full pinned order. Until then the pre-Stage-15
// order stands: supply (3), reach (1), reform preview (1), Attack MP (1).
OrderResult meleeLadder(const BattleState& state, int attackerIdx, int fromHexId, int mpRemaining, int targetHexId,
                        const SpreadTable& unitTypes, const SpreadTable& weapons, const ScenarioMap& map,
                        const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx,
                        const AttackEligibilityOptions& opts) {
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    const int range = weaponIntCol(attacker, weapons, "Range", 0);
    if (opts.night) return attackRefusal(AttackRefusal::kNight);  // 1: 4912b1
    if (attacker.supply <= 0) return attackRefusal(AttackRefusal::kNoSupply);
    if (!withinWeaponReach(fromHexId, targetHexId, range)) return attackRefusal(AttackRefusal::kNoPath);
    const AttackFormationPreview form = computeAttackFormationPreview(
        fromHexId, attacker.formation, mpRemaining, attacker.unitTypeIdx, attacker.weaponIdx, unitTypes, weapons, map,
        tileInfo, terrFx, transFx);
    if (form.needsReform && !form.ok) return attackRefusal(AttackRefusal::kNoPath);
    const AttackMpPreview mp = computeAttackMpCostPreview(targetHexId, form.resultFormation, form.resultMp,
                                                          attacker.unitTypeIdx, unitTypes, map, tileInfo, terrFx,
                                                          transFx, range);
    if (!mp.ok) return attackRefusal(AttackRefusal::kNoPath);
    return {true, ""};
}

}  // namespace

bool attackUsesRangedLadder(const BattleUnit& unit, const SpreadTable& weapons) {
    return weaponIntCol(unit, weapons, "Range", 0) >= 2;  // 416c48..416c52: cmp ebx,2; jl melee
}

OrderResult attackRefusal(AttackRefusal code) {
    const AttackRefusalFeedback feedback = attackRefusalFeedback(code);
    return {false, feedback.text ? feedback.text : "", code};
}

OrderResult canAttackHex(const BattleState& state, int attackerIdx, int targetHexId,
                         const SpreadTable& unitTypes, const SpreadTable& weapons, const ScenarioMap& map) {
    (void)map;
    const OrderResult gates = portOnlyGates(state, attackerIdx, targetHexId, /*allowEmptyTarget=*/false);
    if (!gates.ok) return gates;
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    const int range = weaponIntCol(attacker, weapons, "Range", 0);
    if (attackUsesRangedLadder(attacker, weapons)) {
        if (limbered(attacker, unitTypes)) return attackRefusal(AttackRefusal::kLimbered);
        if (!withinWeaponReach(attacker.hexId, targetHexId, range)) return attackRefusal(AttackRefusal::kOutOfReach);
        if (attacker.supply <= 0) return attackRefusal(AttackRefusal::kNoSupply);
        return {true, ""};
    }
    if (attacker.supply <= 0) return attackRefusal(AttackRefusal::kNoSupply);
    if (!withinWeaponReach(attacker.hexId, targetHexId, range)) return attackRefusal(AttackRefusal::kNoPath);
    return {true, ""};
}

// The pure half of checkAttackMpCost, keyed off HYPOTHETICAL fields: a scratch
// unit carries only what terrainEffectSum's class/formation resolution needs; the
// "Attack" column is read at `targetHexId` (the defender's hex).
AttackMpPreview computeAttackMpCostPreview(int targetHexId, int formation, int mpRemaining, int unitTypeIdx,
                                           const SpreadTable& unitTypes, const ScenarioMap& map,
                                           const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                           const TransFxTable& transFx, int weaponRange) {
    BattleUnit scratch;
    scratch.formation = formation;
    scratch.unitTypeIdx = unitTypeIdx;
    const TerrainEffectSum cost = terrainEffectSum(scratch, unitTypes, map, tileInfo, terrFx, transFx, targetHexId,
                                                   &TerrFxRow::attack, TerrainModContext{weaponRange});
    // Unresolved terrain ALLOWS (combat_eligibility.h's checkAttackMpCost citation).
    if (!cost.resolved) return {true, false, 0};
    return {cost.total <= mpRemaining, true, cost.total};
}

OrderResult checkAttackMpCost(const BattleState& state, int attackerIdx, int targetHexId,
                              const SpreadTable& unitTypes, const SpreadTable& weapons,
                              const ScenarioMap& map, const TileInfoTable& tileInfo,
                              const TerrFxTable& terrFx, const TransFxTable& transFx) {
    if (!attackerIndexValid(state, attackerIdx)) return {false, ""};
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    const AttackMpPreview preview = computeAttackMpCostPreview(
        targetHexId, attacker.formation, attacker.mp, attacker.unitTypeIdx, unitTypes, map, tileInfo, terrFx,
        transFx, weaponIntCol(attacker, weapons, "Range", 0));
    return preview.ok ? OrderResult{true, ""} : attackRefusal(AttackRefusal::kNoPath);
}

OrderResult attackEligibilityFrom(const BattleState& state, int attackerIdx, int fromHexId, int mpRemainingAtFrom,
                                  int targetHexId, const SpreadTable& unitTypes, const SpreadTable& weapons,
                                  const ScenarioMap& map, const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                  const TransFxTable& transFx, const AttackEligibilityOptions& opts) {
    const OrderResult gates = portOnlyGates(state, attackerIdx, targetHexId, /*allowEmptyTarget=*/false);
    if (!gates.ok) return gates;
    const auto ladder = attackUsesRangedLadder(state.units[size_t(attackerIdx)], weapons) ? rangedLadder : meleeLadder;
    return ladder(state, attackerIdx, fromHexId, mpRemainingAtFrom, targetHexId, unitTypes, weapons, map, tileInfo,
                  terrFx, transFx, opts);
}

OrderResult indirectTargetEligibility(const BattleState& state, int attackerIdx, int aimedHexId,
                                      const SpreadTable& unitTypes, const SpreadTable& weapons,
                                      const ScenarioMap& map, const TileInfoTable& tileInfo,
                                      const TerrFxTable& terrFx, const TransFxTable& transFx,
                                      const AttackEligibilityOptions& opts) {
    if (!attackerIndexValid(state, attackerIdx) || !hexAt(map, aimedHexId)) return {false, ""};
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    if (!weaponIsIndirect(attacker, weapons)) return {false, ""};
    const OrderResult gates = portOnlyGates(state, attackerIdx, aimedHexId, /*allowEmptyTarget=*/true);
    if (!gates.ok) return gates;
    return rangedLadder(state, attackerIdx, attacker.hexId, attacker.mp, aimedHexId, unitTypes, weapons, map,
                        tileInfo, terrFx, transFx, opts);
}

AttackEligibilityOptions eligibilityOptionsOf(const AttackOptions& opts) {
    AttackEligibilityOptions eligibility;
    eligibility.lineOfFire = opts.lineOfFire;
    eligibility.night = opts.night;
    return eligibility;
}

}  // namespace cwg2
```

  (`AttackMpPreview`'s initializers are now `{ok, resolved, cost}`; `attack_plan.cpp` reads only `.resolved`/`.cost` and compiles unchanged.)

- [ ] `engine/src/rules/combat.h`: in `AttackResult`, replace the `beepOnly` member and its comment (pre-T2 :1329-1333) with

```cpp
    // Stage 15 T3: the ladder's refusal code when `ok == false` (kNone for a
    // port-only gate or a rejection from outside the ladder). The shell's ONE
    // presentation table (rules/presentation.h) reads it; replaces `beepOnly`.
    AttackRefusal refusal = AttackRefusal::kNone;
```

  In `AttackOptions` add after `lineOfFire`:

```cpp
    // Night (TURNTIME column 2 == 1; combat.md Q11): forwarded to the ladder.
    // The shell passes TurnController::isNight; attack_grind passes false.
    bool night = false;
```

  and after the `resolveAttack` declaration:

```cpp
// The ladder inputs resolveAttack's preflight passes (Stage 15 T3).
AttackEligibilityOptions eligibilityOptionsOf(const AttackOptions& opts);
```

- [ ] `engine/src/rules/combat.cpp`, `resolveAttack`: replace the block from `const OrderResult legality =` through the end of the `if (!shot) { … }` preflight block (pre-T2 :2077-2139, keeping the Stage 11 two-supply block between them **after** the new ladder call, unchanged — T5 removes it) so that the function reads, after `if (shot && shot->aimedHexId != targetHexId) return result;`:

```cpp
    if (!attackerIndexValid(state, attackerIdx)) return result;
    // Stage 15 T3: ONE ladder decides legality and precedence, before any mutation
    // (00416c10 runs 00490430 / 00491260 before it builds the command). An indirect
    // order's ladder runs at its AIMED hex; resolution runs at its final hex.
    const AttackEligibilityOptions eligibilityOpts = eligibilityOptionsOf(opts);
    const BattleUnit& attackerBefore = state.units[size_t(attackerIdx)];
    const OrderResult legality =
        shot ? indirectTargetEligibility(state, attackerIdx, shot->aimedHexId, unitTypes, weapons, map, tileInfo,
                                         terrFx, transFx, eligibilityOpts)
             : attackEligibilityFrom(state, attackerIdx, attackerBefore.hexId, attackerBefore.mp, targetHexId,
                                     unitTypes, weapons, map, tileInfo, terrFx, transFx, eligibilityOpts);
    if (!legality.ok) {
        result.reason = legality.reason;
        result.refusal = legality.refusal;
        return result;
    }
```

  followed by the unchanged two-supply block (pre-T2 :2087-2124) and then directly `// The hex the exchange resolves at…` (the old `if (!shot) { … attackEligibilityFrom … }` block is deleted). In the two-supply block's comment, change "this port's existing `canAttackHex`/`attackGates` supply>0 check, just above" to "the ladder's supply rung, just above" and "Placed here, in `canAttackHex`'s own supply/fired gate ordering, before the formation/MP checks below" to "Placed after the ladder (T5 moves it into the melee ladder as rung 8)".

- [ ] `engine/src/shell/attack_grind.cpp:192-193`: pass explicit options (behaviour unchanged):

```cpp
        AttackOptions grindOpts;  // fixed-condition tool: Beginner, day, Line of Fire off -- all explicit
        grindOpts.difficulty = 0;
        grindOpts.night = false;
        grindOpts.lineOfFire = false;
        const AttackResult result = resolveAttack(model.state, *attackerIdx, defUnit.hexId, unitTypes, weapons,
                                                  terrFx, transFx, tileInfo, model.set.map, rng, /*undo=*/nullptr,
                                                  grindOpts);
```

### Step 3: Implementation — shell

- [ ] `battle_screen_input.h`: change the `rejectHint` declaration (:495) to `void rejectHint(const std::string& reason, const std::string& fallback);` and replace its last comment paragraph ("`beepOnly` with an EMPTY reason …") with nothing. Add after it:

```cpp
    // Stage 15 T3: an attack rejection's hint strip and sound, per the ONE 00490330
    // table (rules/presentation.h attackRefusalFeedback). The modal half is
    // BattleScreen::presentAttackResult, reading the same table. A complete no-op
    // while the acting side is AI-controlled (Q12: an AI refusal shows and plays nothing).
    void presentRefusalCue(const std::string& reason, AttackRefusal refusal);
```

  Beside `lineOfFireForRules()` add

```cpp
    // Stage 15 T3: TurnController::isNight for the live turn (TURNTIME column 2 == 1,
    // combat.md Q11) -- the per-turn rule, NOT BattleModel::night (the start-of-battle
    // art flag). false when paths_ is unset.
    bool nightForRules() const {
        return paths_ ? TurnController::isNight(*paths_, model_.set.info, model_.state) : false;
    }
```

  and in `eligibilityOptionsForRules()` add `opts.night = nightForRules();` after the `lineOfFire` line.

- [ ] `battle_screen_input.cpp`, `rejectHint` (:29-48): delete the `bool beepOnly` parameter and replace the line `if (!(beepOnly && reason.empty())) hud_.setMapHint(reason.empty() ? fallback : reason);` with `hud_.setMapHint(reason.empty() ? fallback : reason);`. Add after it (and `#include "rules/presentation.h"`):

```cpp
void BattleScreenInput::presentRefusalCue(const std::string& reason, AttackRefusal refusal) {
    if (model_.aiControlled[size_t(model_.state.currentSide)]) return;  // Q12
    const AttackRefusalFeedback feedback = attackRefusalFeedback(refusal);
    switch (feedback.kind) {
        case RefusalPresentation::kPortGate:
            rejectHint(reason, kPortGateFallbackText);
            return;
        case RefusalPresentation::kMessage:
            hud_.setMapHint(feedback.text);  // port-only strip; 004b55a0 itself plays no sound
            return;
        case RefusalPresentation::kReasonThenNoSir:
            if (!reason.empty()) hud_.setMapHint(reason);
            playRow(kSoundFxNoSirRow);
            return;
        case RefusalPresentation::kNoSir:
            playRow(kSoundFxNoSirRow);  // 490341..49035a audio_PlaySfx(4,1)
            return;
        case RefusalPresentation::kSilent:
            return;  // 4903f3 bare ret
    }
}
```

- [ ] `battle_screen_attack.cpp`: delete `kNoChanceHint` (:9). `rejectAttackPlan` (:34-40) becomes

```cpp
AttackResult BattleScreenInput::rejectAttackPlan(const OrderResult& result) {
    presentRefusalCue(result.reason, result.refusal);
    AttackResult rejected;
    rejected.reason = result.reason;
    rejected.refusal = result.refusal;
    return rejected;
}
```

  In `finalizeAttack` add `opts.night = nightForRules();` after `opts.lineOfFire = …` (:76), and replace `rejectHint(result.reason, kNoChanceHint, result.beepOnly);` (:133) with `presentRefusalCue(result.reason, result.refusal);`. In `issueIndirectFireOrder` (:209-210) pass `eligibilityOptionsForRules()` as the new last argument of `indirectTargetEligibility`.

- [ ] `battle_screen.cpp`, `presentAttackResult` (:841-880): replace the `if (!result.beepOnly && !aiControlsCurrentSide()) { … }` block with

```cpp
        // Stage 15 T3: the modal half of the ONE 00490330 table (rules/presentation.h);
        // the hint/sound half already ran in BattleScreenInput::presentRefusalCue.
        if (!aiControlsCurrentSide()) {
            if (const auto text = attackRefusalModalText(result.refusal, result.reason)) {
                modalQueue_.push_back(*text);
                openNextModal();
            }
        }
```

  and replace the "Wave 5 Task U: `beepOnly` rejections …" paragraph of the comment above it with "Stage 15 T3: codes without a modal (0xb, 0xc, −1 No_sir only; 10 silent) open nothing, which also keeps the AI driver from pausing on a rejection it can route around." Add `#include "rules/presentation.h"` if not already reachable (it is, through `combat.h`).

### Step 4: Existing assertions this task invalidates (edit exactly these)

| File:line | Today | After T3 | Why |
|---|---|---|---|
| `combat_dispatch_test.cpp:285` | `CHECK(r.beepOnly);` | `CHECK(r.refusal == AttackRefusal::kLimbered);` | `beepOnly` replaced by the code; 10 is silent |
| `combat_dispatch_test.cpp:328` (test name) | "…propagates AttackResult::beepOnly=true…" | "…propagates AttackResult::refusal == kLimbered…" | renamed field |
| `combat_dispatch_test.cpp:350` | `CHECK(r.beepOnly);` | `CHECK(r.refusal == AttackRefusal::kLimbered);` | same |
| `combat_dispatch_test.cpp:482` | `CHECK(r.reason == "Sir, there is no chance of attacking that enemy at this range.");` | `CHECK(r.refusal == AttackRefusal::kNoPath); CHECK(r.reason == kNoPathText);` | code 1 → string 40 |
| `combat_dispatch_test.cpp:648` | same text | same replacement | code 1 |
| `combat_dispatch_test.cpp:689` | `CHECK(refused.reason == "Sir, …at this range.");` | `CHECK(refused.refusal == AttackRefusal::kNoPath); CHECK(refused.reason == kNoPathText);` | code 1 |
| `combat_dispatch_test.cpp:716-717` | `CHECK(limbered.reason == "This unit must be deployed before it can fire."); CHECK(limbered.beepOnly);` | `CHECK(limbered.reason.empty()); CHECK(limbered.refusal == AttackRefusal::kLimbered);` | code 10 has no text |
| `attack_plan_test.cpp:267-268` | `CHECK(f.plan(405).result.beepOnly); CHECK(f.plan(405).result.reason == "This unit must be deployed before it can fire.");` | `CHECK(f.plan(405).result.refusal == AttackRefusal::kLimbered); CHECK(f.plan(405).result.reason.empty());` | code 10 |
| `battle_screen_test.cpp:3711-3717` | reason "This unit must be deployed…", hint equals it | add `const std::string hintBefore = s.hud().messageText(); const int noSirBefore = BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow);` before the `devIssueAttack` call; then `CHECK(result.reason.empty()); CHECK(result.refusal == AttackRefusal::kLimbered);` … `CHECK(s.hud().messageText() == hintBefore); CHECK(BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow) == noSirBefore);` (keep `CHECK_FALSE(s.turnModalOpen())`) | code 10 silent |
| `battle_screen_test.cpp:3755` | `CHECK(result.reason == "Sir, …at this range.");` | `CHECK(result.reason == kNoPathText);` (modal still opens) | ranged MP rung, code 1 |
| `battle_screen_test.cpp:3781` | same | `CHECK(result.reason == kNoPathText);` | melee Attack-MP, code 1 |
| `battle_screen_test.cpp:1281` | `CHECK(s.hud().messageText() == "Out of supply");` | `CHECK(s.hud().messageText() == kNoSupplyText);` | code 3 → string 42 (T5 changes it again, see T5) |
| `line_of_fire_test.cpp:55` | `CHECK(r.beepOnly);` | `CHECK(r.refusal == AttackRefusal::kLineOfFire);` | |
| `line_of_fire_test.cpp:72-76` | comment "keeps the reach text"; `CHECK_FALSE(r.beepOnly); CHECK(r.reason == "Sir, …at this range.");` | comment "0xb (rung 4) precedes 0xc (rung 7): No_sir only"; `CHECK(r.refusal == AttackRefusal::kOutOfReach); CHECK(r.reason.empty());` | 0xb has no text |
| `line_of_fire_test.cpp:99` | `CHECK(r.beepOnly);` | `CHECK(r.refusal == AttackRefusal::kLineOfFire);` | |
| `indirect_fire_test.cpp:149` | `CHECK(far.beepOnly);` | `CHECK(far.refusal == AttackRefusal::kOutOfReach);` | |
| `indirect_fire_test.cpp:142-143`, `:162-163` | `indirectTargetEligibility(…, f.trans)` | add `, AttackEligibilityOptions{}` | new parameter |

  `battle_screen_test.cpp`, `combat_dispatch_test.cpp`, `attack_plan_test.cpp`, `line_of_fire_test.cpp` need `#include "rules/presentation.h"` for the text constants if not already reachable through `combat.h` (it is; add the include only if the compiler disagrees).

### Step 5: Failing shell tests

- [ ] Append to `engine/tests/indirect_fire_screen_test.cpp` (it owns `makeArtilleryModel`, `kWeaponTextIndirect`, `installTrees`):

```cpp
TEST_CASE("Code 0xb plays No_sir once with no text, direct and indirect occupied", "[stage15][ladder-screen]") {
    for (int weaponId : {505, 506}) {
        INFO("weapon=" << weaponId);
        Harness h(kWeaponTextIndirect);
        BattleScreen s(makeArtilleryModel(weaponId, /*tree=*/false, /*unionHexes=*/{511}));  // distance 6 > Range 5
        s.enter(h.ctx);
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        REQUIRE(s.devSelectHex(505));
        const std::string hintBefore = s.hud().messageText();
        const int noSirBefore = BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow);
        const BattleState before = s.model().state;
        const AttackResult r = s.devIssueAttack(h.ctx, 5, 11);
        CHECK_FALSE(r.ok);
        CHECK(r.refusal == AttackRefusal::kOutOfReach);
        CHECK(BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow) == noSirBefore + 1);
        CHECK(s.hud().messageText() == hintBefore);
        CHECK_FALSE(s.turnModalOpen());
        CHECK(s.model().state == before);
    }
}

TEST_CASE("Code 10 is silent: a limbered gun's attack shows and plays nothing", "[stage15][ladder-screen]") {
    Harness h(kWeaponTextIndirect);
    BattleModel m = makeArtilleryModel(505, /*tree=*/false);
    m.state.units[0].formation = 0;  // limbered; kUnitTypeText 9003 has Form Change 1
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(s.devSelectHex(505));
    const std::string hintBefore = s.hud().messageText();
    const int noSirBefore = BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow);
    const AttackResult r = s.devIssueAttack(h.ctx, 5, 9);
    CHECK(r.refusal == AttackRefusal::kLimbered);
    CHECK(BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow) == noSirBefore);
    CHECK(s.hud().messageText() == hintBefore);
    CHECK_FALSE(s.turnModalOpen());
}

TEST_CASE("Code 0xd shows string 187 (modal and hint) without No_sir", "[stage15][ladder-screen]") {
    Harness h(kWeaponTextIndirect);
    BattleModel m = makeArtilleryModel(505, /*tree=*/false);
    m.state.turn = 3;  // Harness TURNTIME row 2 (20:00, column 2 == 1); makeBareMap's ftime is row 0
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    while (s.turnModalOpen()) s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(s.devSelectHex(505));
    const int noSirBefore = BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow);
    const AttackResult r = s.devIssueAttack(h.ctx, 5, 9);
    CHECK(r.refusal == AttackRefusal::kNight);
    CHECK(r.reason == kNightText);
    CHECK(s.turnModalOpen());
    CHECK(s.hud().messageText() == kNightText);
    CHECK(BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow) == noSirBefore);
}
```

  (`#include "rules/presentation.h"` at the top of the file.) Run `'[stage15][ladder-screen]'` on the red build: all three fail on `refusal`.

### Step 6: Green

- [ ] Build (0 warnings) and run `'[stage15][ladder]'`, `'[stage15][ladder-screen]'`, then the full suite serial and parallel: expected **1357 + 9 (attack_ladder_test.cpp) + 3 (indirect_fire_screen_test.cpp) = 1369**, 0 skipped. The four RE commands pass.

### Step 7: Mutations (full suite each)

| # | Mutant (one site) | Expected killer |
|---|---|---|
| 1 | `rangedLadder`: swap the night and limbered rungs | "Ranged ladder double failures" (night + limbered) |
| 2 | swap limbered and Attack MP | double failures (limbered + MP) |
| 3 | swap Attack MP and reach | double failures (MP + reach) |
| 4 | swap reach and supply | double failures (reach + supply); "resolveAttack runs the same ladder once" |
| 5 | move supply after Line of Fire | double failures (supply + Line of Fire) |
| 6 | drop `!weaponIsIndirect(...)` from rung 7 | "Ranged 0xc stands only for a direct weapon"; `line_of_fire_test` matrix |
| 7 | `attackUsesRangedLadder`: `>= 2` → `>= 1` | "Dispatch is on weapon Range…" (Range 1 check); `combat_dispatch_test` Range==1 cases |
| 8 | `meleeLadder`: delete the night rung | "Melee ladder: night is rung 1" |
| 9 | `resolveAttack`: call `canAttackHex` before the ladder and return its rejection (the pre-T3 pre-emption) | "resolveAttack runs the same ladder once" (night + supply expects kNight) |
| 10 | table: `kOutOfReach` → `{kMessage, kNoPathText}` (0xb message restored) | "The 00490330 table"; "Code 0xb plays No_sir once with no text" |
| 11 | table: `kLimbered` → `{kNoSir, nullptr}` (code 10 beep restored) | "The 00490330 table"; "Code 10 is silent" |
| 12 | `presentRefusalCue`: `kMessage` also plays No_sir | "Code 0xd shows string 187 … without No_sir" |
| 13 | `finalizeAttack` / `eligibilityOptionsForRules`: night left false | "Code 0xd shows string 187" |

### Step 8: Grinds

- [ ] Run the seven grinds (`T=t3`) and compare with T2's outputs. **Expected: all byte-identical.** Reason: in day turns (every grind, see COMMON "Start hours") the set of accepted attacks is unchanged — T3 only reorders rungs (changing which code a doubly-failing attack reports) and changes presentation, which the AI path never shows; the seeded grinds never reject (`HARDEE1` stops on a defender retreat, `BULL1` runs 5/5). Any difference is attributed with the COMMON probe before the task can pass.

### Step 9: Size check and commit

- [ ] Record `wc -l` for `combat.cpp` (T2 + about −5: the preflight block shrinks), `combat_eligibility.cpp`, `battle_screen.cpp`, `battle_screen_input.cpp`, `battle_screen_attack.cpp`.

```sh
git add engine/src/rules/movement.h engine/src/rules/presentation.h engine/src/rules/presentation.cpp \
  engine/src/rules/combat_eligibility.h engine/src/rules/combat_eligibility.cpp engine/src/rules/combat.h \
  engine/src/rules/combat.cpp engine/src/shell/attack_grind.cpp engine/src/shell/screens/battle_screen_input.h \
  engine/src/shell/screens/battle_screen_input.cpp engine/src/shell/screens/battle_screen_attack.cpp \
  engine/src/shell/screens/battle_screen.cpp engine/CMakeLists.txt engine/tests/attack_ladder_test.cpp \
  engine/tests/combat_test_util.h engine/tests/indirect_fire_screen_test.cpp engine/tests/indirect_fire_test.cpp \
  engine/tests/line_of_fire_test.cpp engine/tests/combat_dispatch_test.cpp engine/tests/attack_plan_test.cpp \
  engine/tests/battle_screen_test.cpp
git commit -m "Stage 15 T3: ranged ladder in 00490430 order with refusal codes and one feedback table (#41)

Co-Authored-By: <model> <noreply@anthropic.com>"
```

---

## Task 4: Worthiness `00464e50` (#39) — one helper with both halves, ranged rung 6 on every target

**Dispatch gate:** T3 approved and integrated. Branch `stage15-t4`.
**Files:** modify `engine/src/rules/combat_eligibility.h`, `combat_eligibility.cpp` (`stage14EmptyHexWorthy` out, rung 6), `engine/src/rules/combat.h` (`calcAttackNumberAtHex` decl, pre-T2 :1088-1092), `engine/src/rules/combat.cpp` (`calcAttackNumberAtHex` def, pre-T2 :1507-1513); tests: `engine/tests/attack_ladder_test.cpp` (append), `indirect_fire_screen_test.cpp` (append), `indirect_fire_test.cpp` (:160, :178), `line_of_fire_test.cpp` (`lofFixture`), `map_renderer_test.cpp` (:1422), plus the census in Step 5.
**Ledger:** S11-1 (`calcAttackNumber` untouched; the sibling `calcAttackNumberAtHex` gains a **required** `fromHexId`, no default — DRAFTING DECISION 5), S8-7 (watch: the single `strength / troops > 4.0` ratio is not the two-ratio well-supported shape; no fold).

### Original behaviour (combat.md Q13, raw `464e50..464f6d`, `t1/raw_464e50.txt`; spec Lane A item 5)

- Threshold 1.2 (`0x3ff3333333333333`), replaced by 1.1 (`0x3ff199999999999a`) when weapon Range > 1 (`464e96 jle`) or UNITTYPE class 5 in formation 0 (`464eb9`, `464ec0`).
- `combat_DrlCalcAttackNumber(unit, target, fromHex, 4, 0)` (`00464f70`): strictly greater than the threshold passes (`fcom; test ah,0x41; jne`).
- Else `combat_DrlSumTroopsInHex(target)` (`004694d0`) == 0 fails.
- Else `combat_DrlEffectiveStrength(unit)` (`00475180`) / sum, compared with 4.0 (`4ea230`), strictly greater passes.
- `fromHex` is `DAT_004f9ed4`: the attacker's own hex on the ranged ladder (Q13, `490559`), the attack-from hex on the melee ladder (Q1, `4913ec..4913f0`). It feeds only the elevation term's "own hex" (`attackNumberCore`'s `ownHexOverride`).
- Applies on the ranged ladder to **every** target (rung 6, `4905f0` runs whenever the code is still 0), so an indirect weapon's occupied aimed hex is gated too. This supersedes the Stage 14 owner ruling "00464e50 applies to indirect empty-hex targets only" (made when P-10 believed the call was empty-hex-only); the approved Stage 15 spec (Lane A design item 2 and 5) applies it to both branches. Reported to the coordinator (Contradiction C2).

### Step 1: Failing tests

- [ ] Append to `engine/tests/attack_ladder_test.cpp` (add `#include <cmath>` at the top):

```cpp
TEST_CASE("00464e50 threshold: 1.1 for Range > 1 or class 5 in formation 0, else 1.2", "[stage15][worthiness]") {
    CHECK(worthinessThreshold(/*range*/ 5, /*class*/ 7, /*formation*/ 1) == 1.1);
    CHECK(worthinessThreshold(2, 1, 1) == 1.1);
    CHECK(worthinessThreshold(1, 5, 0) == 1.1);  // mounted cavalry
    CHECK(worthinessThreshold(1, 5, 1) == 1.2);
    CHECK(worthinessThreshold(0, 1, 0) == 1.2);
    CHECK(worthinessThreshold(1, 1, 1) == 1.2);
}

TEST_CASE("00464e50 decision is strict at the threshold and at 4.0", "[stage15][worthiness]") {
    // fcom; test ah,0x41; jne: equality fails.
    CHECK_FALSE(worthinessPasses(1.1, 1.1, 0, 0));
    CHECK(worthinessPasses(std::nextafter(1.1, 2.0), 1.1, 0, 0));
    CHECK_FALSE(worthinessPasses(1.2, 1.2, 0, 0));
    CHECK(worthinessPasses(std::nextafter(1.2, 2.0), 1.2, 0, 0));
    // 004694d0 == 0: an empty hex fails once the number fails, whatever the strength.
    CHECK_FALSE(worthinessPasses(0.5, 1.2, 1000, 0));
    // 00475180 / sum > 4.0 (4ea230), strict.
    CHECK_FALSE(worthinessPasses(0.5, 1.2, 400, 100));
    CHECK(worthinessPasses(0.5, 1.2, 401, 100));
    CHECK_FALSE(worthinessPasses(0.5, 1.2, 399, 100));
}

TEST_CASE("attackWorthy composes calcAttackNumberAtHex, organizationStrength and sumTroopsInHex",
          "[stage15][worthiness]") {
    const auto worthy = [](const Ladder& f, int hex, int fromHex) {
        return attackWorthy(f.state, 0, hex, fromHex, f.types, f.weapons, f.map, f.tiles, f.terrFx, f.trans);
    };
    {
        auto f = gunVsInfantry();                         // class 7, Range 5: threshold 1.1
        f.state.units[0].stat9 = 69;                       // AN = 69 * 0.016 = 1.104
        CHECK(worthy(f, 205, 202));
        CHECK(worthy(f, 204, 202));                        // the number alone passes an empty hex
        f.state.units[0].stat9 = 68;                       // AN = 1.088
        CHECK_FALSE(worthy(f, 204, 202));                  // empty hex fails
        CHECK_FALSE(worthy(f, 205, 202));                  // 86 / 86 = 1.0
        f.state.units[0].men = 402;                        // strength lround(0.855625 * 402) = 344 = 4.0 * 86
        CHECK_FALSE(worthy(f, 205, 202));
        f.state.units[0].men = 403;                        // 345 / 86 > 4.0
        CHECK(worthy(f, 205, 202));
    }
    {
        // fromHexId is the elevation term's own hex (DAT_004f9ed4): Range >= 2 subtracts the raw
        // signed delta, so standing 10 higher adds 10 * 0.02 = 0.2.
        auto f = gunVsInfantry();
        f.state.units[0].stat9 = 68;                       // 1.088 from 202 (flat)
        hexRef(f.map, 302).elevGrid = 10;
        CHECK_FALSE(worthy(f, 204, 202));
        CHECK(worthy(f, 204, 302));                        // 1.288
    }
    {
        // Class 5 in formation 0 takes 1.1 even at Range 0; formation 1 takes 1.2.
        auto f = infantryVsInfantry();
        f.state.units[0].unitTypeIdx = 3;                  // 9005 cavalry; ladderTerrFx has no class-5 row: Morale 0
        f.state.units[0].stat9 = 70;                       // AN = 1.12
        f.state.units[0].formation = 0;
        CHECK(worthy(f, 204, 202));
        f.state.units[0].formation = 1;
        CHECK_FALSE(worthy(f, 204, 202));
    }
}

TEST_CASE("Ranged rung 6 applies 00464e50 to every target, occupied included", "[stage15][worthiness]") {
    auto f = gunVsInfantry();
    f.state.units[0].stat9 = 60;  // AN 0.96; 86 / 86
    requireRefusal(f.eligible(205), AttackRefusal::kNotWorthy);
    auto ind = gunVsInfantry(3);
    ind.state.units[0].stat9 = 60;
    requireRefusal(indirectTargetEligibility(ind.state, 0, 205, ind.types, ind.weapons, ind.map, ind.tiles,
                                             ind.terrFx, ind.trans, {}),
                   AttackRefusal::kNotWorthy);  // occupied aimed hex (supersedes the Stage 14 empty-only ruling)
}

TEST_CASE("Ranged double failures around rung 6", "[stage15][worthiness]") {
    {
        auto f = gunVsInfantry();
        f.state.units[0].stat9 = 60;
        f.state.units[0].supply = 0;
        requireRefusal(f.eligible(205), AttackRefusal::kNoSupply);  // supply + worthiness
    }
    {
        auto f = gunVsInfantry();
        f.state.units[0].stat9 = 60;
        hexRef(f.map, 203).u2 = 32768;
        requireRefusal(f.eligible(205, {.lineOfFire = true}), AttackRefusal::kNotWorthy);  // worthiness + Line of Fire
    }
}
```

- [ ] Append to `engine/tests/indirect_fire_screen_test.cpp`:

```cpp
TEST_CASE("Code 2 shows string 41 (modal and hint) without No_sir", "[stage15][ladder-screen]") {
    Harness h(kWeaponTextIndirect);
    BattleModel m = makeArtilleryModel(505, /*tree=*/false);
    m.state.units[0].stat9 = 10;  // AN 0.16; strength 22 vs the 509 infantry's 77
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(s.devSelectHex(505));
    const int noSirBefore = BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow);
    const AttackResult r = s.devIssueAttack(h.ctx, 5, 9);
    CHECK(r.refusal == AttackRefusal::kNotWorthy);
    CHECK(r.reason == kNotWorthyText);
    CHECK(s.turnModalOpen());
    CHECK(s.hud().messageText() == kNotWorthyText);
    CHECK(BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow) == noSirBefore);
}
```

- [ ] **Red build:** declare the three helpers in `combat_eligibility.h` (below) with stub bodies `return 1.2;`, `return attackNumber > threshold;`, `return true;`; add `fromHexId` to `calcAttackNumberAtHex` (Step 2) so everything compiles. Run `'[stage15][worthiness]'` and `'[stage15][ladder-screen]'`: the threshold, strictness, `attackWorthy`, rung-6 and code-2 cases fail on their assertions.

### Step 2: Implementation

- [ ] `combat.h`, `calcAttackNumberAtHex` (pre-T2 :1088-1092) becomes:

```cpp
// 00464e50's read: combat_DrlCalcAttackNumber(unit, targetHex, fromHex, 4, 0) -- the same
// formula as calcAttackNumber, keyed by a HEX (no opponent unit needed). `fromHexId` is
// DAT_004f9ed4, the elevation term's own hex: the attacker's hex on the ranged ladder, the
// attack-from hex on the melee ladder (combat.md Q1/Q13). Required, no default (S11-1).
double calcAttackNumberAtHex(const BattleState& state, int unitIdx, int targetHexId, int fromHexId,
                             const SpreadTable& unitTypes, const SpreadTable& weapons, const TerrFxTable& terrFx,
                             const TransFxTable& transFx, const TileInfoTable& tileInfo, const ScenarioMap& map);
```

- [ ] `combat.cpp`, its definition (pre-T2 :1507-1513):

```cpp
double calcAttackNumberAtHex(const BattleState& state, int unitIdx, int targetHexId, int fromHexId,
                             const SpreadTable& unitTypes, const SpreadTable& weapons, const TerrFxTable& terrFx,
                             const TransFxTable& transFx, const TileInfoTable& tileInfo, const ScenarioMap& map) {
    // 00464e50: param_4 = 4 (not the indirect-fire mode 7), param_5 = 0, own hex = fromHexId.
    return attackNumberCore(state, unitIdx, targetHexId, unitTypes, weapons, terrFx, transFx, tileInfo, map,
                            /*indirectFire=*/false, /*rallyRollBonus=*/0, /*ownHexOverride=*/fromHexId);
}
```

- [ ] `combat_eligibility.h`, after `attackRefusal`:

```cpp
// 00464e50 (raw 464e50..464f6d, combat.md Q13), split so the strict comparisons
// are testable with literal doubles.
// Threshold: 1.1 when weapon Range > 1 (464e96) or the unit is class 5 in
// formation 0 (464eb9, 464ec0); otherwise 1.2.
double worthinessThreshold(int weaponRange, int unitClass, int formation);
// The decision: attackNumber > threshold passes (fcom; test ah,0x41; jne, strict);
// else troopsInHex == 0 fails (004694d0); else effectiveStrength / troopsInHex
// > 4.0 passes (4ea230, strict, floating division).
bool worthinessPasses(double attackNumber, double threshold, int effectiveStrength, int troopsInHex);
// 00464e50(unit, targetHex, fromHex): reuses calcAttackNumberAtHex,
// organizationStrength (00475180) and sumTroopsInHex (004694d0). `fromHexId` as
// calcAttackNumberAtHex documents. The ranged ladder's rung 6 and the melee
// ladder's rung 5 (T5) both call this; there is no other copy.
bool attackWorthy(const BattleState& state, int attackerIdx, int targetHexId, int fromHexId,
                  const SpreadTable& unitTypes, const SpreadTable& weapons, const ScenarioMap& map,
                  const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx);
```

  and in the `attackEligibilityFrom` comment change "2 worthiness (T4)" to "2 worthiness (00464e50, every target)".

- [ ] `combat_eligibility.cpp`: add `#include "gamedata/roster.h"  // organizationStrength (00475180)`; delete `stage14EmptyHexWorthy`; replace ranged rung 6 with

```cpp
    // 6: 4905f0 00464e50(unit, target, DAT_004f9ed4 = own hex) (code 2), every target.
    if (!attackWorthy(state, attackerIdx, targetHexId, fromHexId, unitTypes, weapons, map, tileInfo, terrFx,
                      transFx))
        return attackRefusal(AttackRefusal::kNotWorthy);
```

  and add, after `attackRefusal`'s definition:

```cpp
double worthinessThreshold(int weaponRange, int unitClass, int formation) {
    // 0x3ff199999999999a / 0x3ff3333333333333
    return (weaponRange > 1 || (unitClass == 5 && formation == 0)) ? 1.1 : 1.2;
}

bool worthinessPasses(double attackNumber, double threshold, int effectiveStrength, int troopsInHex) {
    if (attackNumber > threshold) return true;  // 464f2a..: strict
    if (troopsInHex == 0) return false;         // 004694d0 == 0
    return double(effectiveStrength) / double(troopsInHex) > 4.0;  // 4ea230, strict
}

bool attackWorthy(const BattleState& state, int attackerIdx, int targetHexId, int fromHexId,
                  const SpreadTable& unitTypes, const SpreadTable& weapons, const ScenarioMap& map,
                  const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx) {
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    const double threshold =
        worthinessThreshold(weaponIntCol(attacker, weapons, "Range", 0), unitClassOf(attacker, unitTypes),
                            attacker.formation);
    const double attackNumber = calcAttackNumberAtHex(state, attackerIdx, targetHexId, fromHexId, unitTypes, weapons,
                                                      terrFx, transFx, tileInfo, map);
    return worthinessPasses(attackNumber, threshold,
                            organizationStrength(attacker.stat7, attacker.stat8, attacker.men),
                            sumTroopsInHex(state, targetHexId));
}
```

### Step 3: Existing assertions this task invalidates

| File:line | Today | After T4 | Why |
|---|---|---|---|
| `indirect_fire_test.cpp:160-161` | `calcAttackNumberAtHex(f.state, 0, 205, makeUnitTypes(), …)` | `calcAttackNumberAtHex(f.state, 0, 205, f.state.units[0].hexId, makeUnitTypes(), …)` | new required parameter |
| `indirect_fire_test.cpp:178` | `CHECK(run(68, true).second.ok);   // occupied target: gate not applied (owner ruling)` | `CHECK(run(68, true).second.refusal == AttackRefusal::kNotWorthy);  // occupied: 00464e50 applies (Stage 15 spec Lane A item 2; AN 1.088, strength 86 vs 86)` | rung 6 on every target |
| `indirect_fire_test.cpp` test name "00464e50 gates an indirect EMPTY target on the attack number (> 1.1), code 2 otherwise" | | "00464e50 gates an indirect target: the attack number (> 1.1), then the 4x strength fallback" | |
| `line_of_fire_test.cpp`, `lofFixture` (the `BattleUnit gun` block) | gun stats 0 | add `gun.stat9 = 90;  // 00464e50 (T4): AN 1.44 > 1.1` after `gun.formation = 1;` | otherwise every ranged case is refused code 2 before Line of Fire |
| `map_renderer_test.cpp:1422-1423` | gun stats 0 | add `gun.stat9 = 90;  // 00464e50: AN 1.44 > 1.1` | same |

### Step 4: Green

- [ ] Build, run the two filters, then the full suite serial and parallel. Expected count **1369 + 5 (attack_ladder_test.cpp) + 1 (indirect_fire_screen_test.cpp) = 1375**.

### Step 5: Census of ranged attack tests (fixture blast radius)

Rung 6 now refuses any ranged attacker whose attack number is ≤ 1.1 and whose strength is ≤ 4× the target hex's troops. `BattleUnit` stats default to 0 (`battle_state.h:23-27`) and `rules_test::makeUnit` sets none, so a ranged attacker built that way is now refused. After Step 4, every newly failing test is in exactly one class; record each in `re/export/stage15-evidence/t4/census.md` with its class:

- **Intended:** the test asserts a ranged attack that the original refuses (none expected; if found, change the assertion to the refusal and cite rung 6).
- **Fixture:** the test is not about worthiness. Set the **attacker's** `stat9 = 90` (attack number 1.44 without a leader or terrain) at the place the fixture builds it, with the comment `// 00464e50 (Stage 15 T4): AN > 1.1`. If any other assertion in that test then changes (stat9 also feeds the attacker's own morale/rout checks), re-derive the new literal from the formula and put the derivation in the commit body. Never weaken an assertion; never raise a defender's stats.

Statically identified candidates (Range 5 attackers at default stats; read each before running): `combat_dispatch_test.cpp` cases built around `weaponId = 505` at :582, :744, :769, :835, :1149, :1395 that call `resolveAttack`/`attackEligibilityFrom`/`planAttack` (the `canAttackHex` cases :191-325 are terrain-free and unaffected); `combat_firepower_test.cpp:100`, `:232`, `:340`, `:548` (only if they call `resolveAttack`); `combat_morale_test.cpp:1752`, `:2371`; `battle_screen_test.cpp` fixtures at :209, :241, :820, :899 (screen paths); `attack_plan_test.cpp:169`; `ai_turn_test.cpp` / `ai_battle_e2e_test.cpp` ranged AI attacks. Fixtures that already set stat9 ≥ 69 (`indirect_fire_test.cpp` `fx()` 90, `indirect_fire_screen_test.cpp` `makeArtilleryModel` 85) need nothing. The final count stays 1375 (the census edits assertions/fixtures, adds no test case).

### Step 6: Mutations (full suite each)

| # | Mutant | Expected killer |
|---|---|---|
| 1 | `worthinessThreshold`: swap 1.1 and 1.2 | "00464e50 threshold…"; "attackWorthy composes…" (stat9 69 case) |
| 2 | `worthinessPasses`: `attackNumber > threshold` → `>=` | "00464e50 decision is strict…" (1.1 == 1.1) |
| 3 | `worthinessPasses`: ratio `> 4.0` → `>= 4.0` | "decision is strict" (400/100); "attackWorthy composes…" (men 402) |
| 4 | delete the `troopsInHex == 0` line | "decision is strict" (empty hex, 1000/0 = inf); "attackWorthy composes…" (empty 204) |
| 5 | drop the `unitClass == 5 && formation == 0` clause | "threshold" (1,5,0); "attackWorthy composes…" (cavalry formation 0) |
| 6 | `attackWorthy` passes `attacker.hexId` instead of `fromHexId` | "attackWorthy composes…" (elevation from 302) |
| 7 | `organizationStrength(...)` → `attacker.men` | "attackWorthy composes…" (men 402 must fail) |
| 8 | rung 6 guarded by `state.unitsAt(targetHexId).empty()` again (the Stage 14 scope) | "Ranged rung 6 applies 00464e50 to every target"; `indirect_fire_test.cpp:178` |
| 9 | rung 6 moved after Line of Fire | "Ranged double failures around rung 6" (worthiness + Line of Fire) |
| 10 | rung 6 moved before supply | "Ranged double failures around rung 6" (supply + worthiness) |

### Step 7: Grinds

- [ ] Run the seven grinds (`T=t4`) and compare with T3's. **Expected:** HARDEE1, BULL1 seeded, 3VICKS2 and BULL1 AI byte-identical (no Range ≥ 2 attack in them: the seeded attackers are melee/Range 1, the two AI logs record no ATK). MALVER2 (12 rangedMutual), WASH2 (5 rangedMutual) and 2VICKS5 (7 rangedMutual) **can** change, only where an AI ranged attacker's attack number at the target is ≤ 1.1 and its strength ≤ 4× the target hex's troops: the AI pre-filter (`devAttackRangePtr`, from `planAttack`) then drops that attack, removing its `ATK|` line and changing what the unit does instead (`MOV|` lines, later VP). The base logs record attacker `stat9` 74–90 on every ranged line (≥ 1.184 before leader and terrain terms), so the expected result is no change; if one appears, the COMMON probe must show code 2 at rung 6 for that attacker and target, with its attack number and strengths printed.

### Step 8: Size check and commit

```sh
git add engine/src/rules/combat_eligibility.h engine/src/rules/combat_eligibility.cpp engine/src/rules/combat.h \
  engine/src/rules/combat.cpp engine/tests/attack_ladder_test.cpp engine/tests/indirect_fire_screen_test.cpp \
  engine/tests/indirect_fire_test.cpp engine/tests/line_of_fire_test.cpp engine/tests/map_renderer_test.cpp \
  <each census file edited, listed explicitly>
git commit -m "Stage 15 T4: 00464e50 worthiness with both halves on every ranged target (#39)

Co-Authored-By: <model> <noreply@anthropic.com>"
```

---

## Task 5: Melee ladder `00491260` — full order, `004651c0` difficulty gate, Charge rungs, supply codes, flank-probe confirm

**Dispatch gate:** T4 approved and integrated. Branch `stage15-t5`. **One commit** (DRAFTING DECISION 11): the rules change (`ChargeRefusal::kNotEnoughSupply` removal) and the shell's Charge flow cannot be split without a red or unbuildable intermediate. Steps are labelled 5a (rules) and 5b (shell) for reading only; build and run the suite only after both are applied.
**Files (rules, 5a):** `engine/src/rules/combat_eligibility.h`, `combat_eligibility.cpp` (`meleeLadder`, `canAttackHex` melee order, `eligibilityOptionsOf`, `meleeDifficultyGatePasses`), `engine/src/rules/combat.h` (`retreatHexAdmits` decl before `findRetreatHex` (pre-T2 :1180); `AttackOptions` comments; `kChargeSupplyMinimum` and its comment pre-T2 :1599-1606 deleted), `engine/src/rules/combat.cpp` (`retreatHexAdmits` def before `findRetreatHex`; `resolveAttack` two-supply block pre-T2 :2087-2124 deleted), `engine/src/rules/attack_plan.h`, `attack_plan.cpp`, `engine/src/rules/orders.h` (`ChargeRefusal::kNotEnoughSupply`, planCharge doc step 9'), `engine/src/rules/orders.cpp` (`planCharge` :859-962), `engine/src/shell/attack_grind.cpp` (already explicit from T3); tests `attack_ladder_test.cpp` (append + one edit), `charge_test.cpp` (delete :418-459), census.
**Files (shell, 5b):** `engine/src/rules/presentation.h` (`kFlankWarningText`), `engine/src/shell/screens/battle_screen_input.h`, `battle_screen_attack.cpp`, `battle_screen.h`, `battle_screen.cpp`, `battle_screen_test_api.h`; tests: create `engine/tests/melee_ladder_screen_test.cpp`; modify `charge_screen_test.cpp`, `battle_screen_test.cpp:1281`; `engine/CMakeLists.txt`.
**Ledger:** S11-3 (**paid**: `planCharge` is edited), S10-5 (new `ModalKind::kFlankWarning` through the fold + render test), S7-2 (`battle_screen.h` touch, watch), S11-1 (watch), S8-7 (watch), S11-4 (record sizes; `combat.cpp` net: −38 two-supply block + ~22 `retreatHexAdmits`), S10-2 (no third class resolver), S9-5 (only if the census edits `corpus_battle_test.cpp`).

### Original behaviour (combat.md Q1, raw `t1/raw_491260.txt`; Q2, Q3, Q4; orders.md §1b and "Stage 15 T1")

`00491260(unit, target, pathLen, path, rollOut)`; the code lives in `esi`; every rung after the first two is skipped once `esi ≠ 0` (`test esi,esi; jne` at `491405`, `491425`, `49144c`, `491481`, `491499`, `4914be`) — first failure wins.

| Rung | Raw | Condition | Code | Port |
|---|---|---|---|---|
| 1 | `4912b1..4912d9` | night (Q11); clears `DAT_004f4924` | 0xd | T3, unchanged |
| 2 | `4912da..491379` | no path to the target (strict-stacking probe, retry relaxed); a relaxed success sets `local_4 = 1` | 1 | reach from the attack-from hex; `planAttack`'s approach search stands in for `state_ComputeMovePath` |
| 3 | `4913e5..491407` | `00491760` (Q2) | 1 | reform preview + Attack MP (**Stage 13 full-budget deviation kept**, orders.md "Stage 13 T4") |
| 4 | `491409..491420` | `004651c0 == 0` (Q3); clears the flag | 2 | `meleeDifficultyGatePasses` |
| 5 | `491429..491447` | `00464e50(unit, target, DAT_004f9ed4)` fails; clears the flag | 2 | `attackWorthy(…, fromHexId)` (T4) |
| 6 | `491450..491477` | only while `DAT_004f4924 ≠ 0`: `00464a70(unit, target, DAT_004f9ed4, 1, rollOut)`; non-zero is the code and clears the flag | 5 / 7 | `planCharge` (Stage 11) |
| 7 | `491485..491494` | `supply - 1 < 0` | 3 | |
| 8 | `49149d..4914b2` | `supply - DAT_004f4924 - 1 < 0` | 6 | the only copy (the `resolveAttack` gate and `planCharge` step 9' go) |
| 9 | `4914b7..4914e7` | only if `local_4 == 1` and code 0: `0048ab80(unit, DAT_004f9ed4, target, 1)` returns −1 (or a hex not adjacent to the target) | −1 | `planAttack` → `AttackPlan::flankWarning`; the shell asks WARNING `0x65` |

- **`004651c0`** (Q3, raw `4651c0..465367`): switch on `DAT_005f3df8` (= `Prefs::difficulty`). 0: `stat7 > 24`, `stat8 > 24`, `stat9 > 24` (`cmp 0x18; jg`, in that order). 1: the same, then `(160 - stat8 - stat9 - stat7) < u8` (`setl`, strict). 2: `t = ((u7 * 4.0 + stat10 + stat11) * (1/6) - 70.0) * (-1/3) + 24.0`; `stat7 > t`, `stat8 > t`, `stat9 > t` (`fcomp; test ah,0x41; je`, equality fails), then `(170 - stat7 - stat9 - stat8) < u8`. Other values refuse (`4651df`). Constants read from the PE this drafting pass: `4ea230` = 4.0 (`0x4010000000000000`), `4ea310` = `0x3fc5555555555555` (exactly the double `1.0/6.0`), `4ea318` = 70.0, `4ea320` = `0xbfd5555555555555` (exactly `-1.0/3.0`), `4ea328` = 24.0. With `u7*4 + stat10 + stat11 = 402`, `t` is exactly 25.0 in double arithmetic. `u7`/`u8` come from `0044aed0` (`+0x6c`/`+0x70`); the port's `leaderInfluenceValue` is the disclosed own-leader approximation. The original evaluates in x87 extended precision; the port in double (the boundary literals below are exact in both).
- **Charge comparison (spec T1 amendment "Charge rungs").** `00464a70` (orders.md §1b; `t1/raw_464a70.txt`, all nine `ret` sites return 0/5/7) is already ported as `planCharge` (Stage 11): `kLosingHeart` ↔ 7, `kInsufficientMorale` ↔ 5 (its own string-36 modal), `kNone` with or without confirm ↔ 0. Its step 9' (`supply < 2` → `kNotEnoughSupply`) is `00491260` rung 8, not part of `00464a70`; `resolveAttack`'s two-supply gate (pre-T2 :2087-2124) is a second copy of the same rung. T5 places `planCharge`'s refusal at rung 6, makes rung 8 the single supply-minus-Charge copy, and deletes the other two. Two places where the Stage 11 port differs from the bytes, both made faithful here and reported (Contradictions C3, C4): (a) the AI path (`battle_screen_attack.cpp:316-318`, `:336`) turned a refused or auto-declined Charge into an ordinary attack, but rung 6 returns the code, so the attack is refused (silently, Q12) — DRAFTING DECISION 8; (b) a human No on the `0x70` confirm was silent, but `00464a70` then returns 5 and `00490330`'s default arm plays No_sir (orders.md "Correction to §1b").
- **Flank probe** (Q4; `win_0048a490.txt` `48a5b4..48a726`): mode 1 from the attack-from hex toward the target: (1) `004dca30(target, unit, 1)` (an enemy-held target never admits); (2) the origin's neighbours `d+1` (`48a5ed`) and `d+5` (`48a636`), `d = 00434230(origin, target)` (exact: adjacent), **no bounds or attacker-hex checks in `0048a490` itself**; the first that admits wins; (3) a same-side lone target recursion (never for an enemy target) → else −1. `00416c10` (`416d7a..416d9f`) raises modal `0x65` (buttons 4, title string 383 "WARNING", body string 10); IDYES clears the code to 0 and the attack proceeds; any other answer passes −1 to `00490330` (No_sir unless autoplay). The AI's `00477660` answers 7 (No). `004dca30` itself begins with the `00475620` on-map test (`4dca49`, `win_004dca30.txt`).

### Step 1 (5a): Failing rules tests

- [ ] Append to `engine/tests/attack_ladder_test.cpp` (it owns the `Ladder` fixture, `gunVsInfantry`, `infantryVsInfantry`, `requireRefusal`). The melee attacker of `infantryVsInfantry()` is class 1 in formation 1 with stats 90/90/90 and no leader: attack number `90 * 0.016 - 3 * 0.02 = 1.38` (class-1 Morale 3 at the target), Charge readiness `stat7 * 0.016 = 1.44`; `planCharge` (threshold 1.4) clears at roll 2 (`1.412`), cost `units[0].men * 2 / 5 = 40`.

```cpp
TEST_CASE("Melee ladder: one literal per 00491260 rung", "[stage15][melee]") {
    using CI = ChargeIntent;
    CHECK(infantryVsInfantry().eligible(203).ok);
    requireRefusal(infantryVsInfantry().eligible(203, {.night = true}), AttackRefusal::kNight);   // 1
    requireRefusal(infantryVsInfantry(205).eligible(205), AttackRefusal::kNoPath);               // 2: not adjacent
    {
        auto f = infantryVsInfantry();
        f.state.units[0].formation = 0;  // needs the Form 3 reform
        f.state.units[0].mp = 2;
        requireRefusal(f.eligible(203), AttackRefusal::kNoPath);                                 // 3: 00491760
    }
    {
        auto f = infantryVsInfantry();
        f.state.units[0].stat7 = 24;
        requireRefusal(f.eligible(203), AttackRefusal::kNotWorthy);                              // 4: 004651c0
    }
    {
        auto f = infantryVsInfantry();
        f.state.units[0].stat9 = 70;  // AN 1.06; strength 86 vs 86
        requireRefusal(f.eligible(203), AttackRefusal::kNotWorthy);                              // 5: 00464e50
    }
    {
        auto f = infantryVsInfantry();  // moralePool[0] == 0 < cost 40
        const OrderResult r = f.eligible(203, {.charge = CI::kArmed});
        CHECK(r.refusal == AttackRefusal::kChargeRefused);                                       // 6: code 5
        CHECK(r.reason == kChargeInsufficientMoraleText);  // 00464a70's own modal (string 36)
    }
    {
        auto f = infantryVsInfantry();
        f.state.units[0].stat7 = 60;  // readiness 0.96 < 1.4 - 0.3
        requireRefusal(f.eligible(203, {.charge = CI::kArmed}), AttackRefusal::kChargeLosingHeart);  // 6: code 7
    }
    {
        auto f = infantryVsInfantry();
        f.state.units[0].supply = 0;
        requireRefusal(f.eligible(203), AttackRefusal::kNoSupply);                               // 7
    }
    {
        auto f = infantryVsInfantry();
        f.state.moralePool[0] = 1000;  // paid Charge clears: the flag stays set
        f.state.units[0].supply = 1;
        CHECK(f.eligible(203).ok);                                                               // ordinary: 1 - 0 - 1 == 0
        requireRefusal(f.eligible(203, {.charge = CI::kArmed}), AttackRefusal::kChargeNoSupply);  // 8: 1 - 1 - 1 < 0
        f.state.units[0].supply = 2;
        CHECK(f.eligible(203, {.charge = CI::kArmed}).ok);
    }
    {
        // kAccepted (resolveAttack replaying an accepted Charge): rung 6 is not re-run, rung 8 still applies.
        auto f = infantryVsInfantry();  // pool 0 would refuse rung 6
        CHECK(f.eligible(203, {.charge = CI::kAccepted}).ok);
        f.state.units[0].supply = 1;
        requireRefusal(f.eligible(203, {.charge = CI::kAccepted}), AttackRefusal::kChargeNoSupply);
    }
}

TEST_CASE("Melee ladder double failures: the earlier rung wins", "[stage15][melee]") {
    using CI = ChargeIntent;
    requireRefusal(infantryVsInfantry(205).eligible(205, {.night = true}), AttackRefusal::kNight);  // 1 + 2
    {
        auto f = infantryVsInfantry(205);
        f.state.units[0].stat7 = 24;
        requireRefusal(f.eligible(205), AttackRefusal::kNoPath);  // 2 + 4
    }
    {
        auto f = infantryVsInfantry();
        f.state.units[0].formation = 0;
        f.state.units[0].mp = 2;
        f.state.units[0].stat7 = 24;
        requireRefusal(f.eligible(203), AttackRefusal::kNoPath);  // 3 + 4
    }
    {
        auto f = infantryVsInfantry();
        f.state.units[0].stat7 = 24;  // also readiness 0.384: rung 6 would say 7
        requireRefusal(f.eligible(203, {.charge = CI::kArmed}), AttackRefusal::kNotWorthy);  // 4 + 6
    }
    {
        auto f = infantryVsInfantry();
        f.state.units[0].stat9 = 70;
        f.state.units[0].stat7 = 60;
        requireRefusal(f.eligible(203, {.charge = CI::kArmed}), AttackRefusal::kNotWorthy);  // 5 + 6
    }
    {
        auto f = infantryVsInfantry();
        f.state.units[0].stat7 = 60;
        f.state.units[0].supply = 0;
        requireRefusal(f.eligible(203, {.charge = CI::kArmed}), AttackRefusal::kChargeLosingHeart);  // 6 + 7
    }
    {
        auto f = infantryVsInfantry();  // pool 0
        f.state.units[0].supply = 0;
        CHECK(f.eligible(203, {.charge = CI::kArmed}).refusal == AttackRefusal::kChargeRefused);  // 6 + 7
    }
    {
        auto f = infantryVsInfantry();
        f.state.moralePool[0] = 1000;
        f.state.units[0].supply = 0;
        requireRefusal(f.eligible(203, {.charge = CI::kArmed}), AttackRefusal::kNoSupply);  // 7 + 8
    }
}

TEST_CASE("004651c0 per difficulty: strict at 24, at t and at u8", "[stage15][melee]") {
    // Beginner: each of stat7, stat8, stat9 > 24.
    CHECK(meleeDifficultyGatePasses(0, 25, 25, 25, 0, 0, 0.0, 0.0));
    CHECK_FALSE(meleeDifficultyGatePasses(0, 24, 25, 25, 0, 0, 0.0, 0.0));
    CHECK_FALSE(meleeDifficultyGatePasses(0, 25, 24, 25, 0, 0, 0.0, 0.0));
    CHECK_FALSE(meleeDifficultyGatePasses(0, 25, 25, 24, 0, 0, 0.0, 0.0));
    // Intermediate: also (160 - sum) < u8, strict (setl).
    CHECK_FALSE(meleeDifficultyGatePasses(1, 50, 50, 50, 0, 0, 0.0, 10.0));  // 10 < 10 fails
    CHECK(meleeDifficultyGatePasses(1, 50, 50, 50, 0, 0, 0.0, 11.0));
    CHECK_FALSE(meleeDifficultyGatePasses(1, 24, 68, 68, 0, 0, 0.0, 99.0));  // the > 24 tests still apply
    // Advanced: u7 75, stat10 51, stat11 51 -> 4*75 + 51 + 51 = 402 -> t = (67 - 70) * (-1/3) + 24 = 25.0 exactly.
    CHECK_FALSE(meleeDifficultyGatePasses(2, 25, 26, 26, 51, 51, 75.0, 99.0));  // 25 > 25 fails
    CHECK_FALSE(meleeDifficultyGatePasses(2, 26, 26, 26, 51, 51, 75.0, 92.0));  // 170 - 78 = 92 < 92 fails
    CHECK(meleeDifficultyGatePasses(2, 26, 26, 26, 51, 51, 75.0, 93.0));
    // Any other difficulty refuses (4651df).
    CHECK_FALSE(meleeDifficultyGatePasses(3, 90, 90, 90, 90, 90, 90.0, 90.0));
    CHECK_FALSE(meleeDifficultyGatePasses(-1, 90, 90, 90, 90, 90, 90.0, 90.0));
}

TEST_CASE("The melee ladder reads the difficulty and the leader block (rung 4 alone)", "[stage15][melee]") {
    auto f = infantryVsInfantry();
    for (BattleUnit* u : {&f.state.units[0]}) { u->stat7 = u->stat8 = u->stat9 = 50; u->men = 1000; }
    // Rung 5 passes on strength: lround(0.390625 * 1000) = 391 > 4 * 86, so a refusal here is rung 4.
    CHECK(f.eligible(203, {.difficulty = 0}).ok);
    requireRefusal(f.eligible(203, {.difficulty = 1}), AttackRefusal::kNotWorthy);  // 160 - 150 = 10 < 0 fails
    LeaderState leader;
    leader.u8 = 11;
    f.state.leaders.push_back(leader);
    f.state.units[0].leaderIdx = 0;
    CHECK(f.eligible(203, {.difficulty = 1}).ok);                                   // 10 < 11
    f.state.leaders[0].u8 = 10;                                                     // 10 < 10 fails again
    const BattleState before = f.state;
    FixedRng rng(0);
    AttackOptions opts;
    opts.difficulty = 1;
    const AttackResult r = resolveAttack(f.state, 0, 203, f.types, f.weapons, f.terrFx, f.trans, f.tiles, f.map, rng,
                                         nullptr, opts);
    CHECK(r.refusal == AttackRefusal::kNotWorthy);  // AttackOptions::difficulty reaches the preflight ladder
    CHECK(f.state == before);
}

TEST_CASE("planAttack reports the cheapest reachable approach's own rung, not 'no path'", "[stage15][melee]") {
    auto f = infantryVsInfantry(205);  // 202 -> 204 costs 2 (Move 1), 204 borders 205
    f.state.units[0].supply = 0;
    const auto planned = planAttack(f.state, 0, 205, f.types, f.weapons, f.map, f.tiles, f.terrFx, f.trans, {});
    CHECK_FALSE(planned.result.ok);
    CHECK(planned.result.refusal == AttackRefusal::kNoSupply);  // rung 7 at the approach
    f.state.units[0].mp = 0;  // no approach reachable at all
    CHECK(planAttack(f.state, 0, 205, f.types, f.weapons, f.map, f.tiles, f.terrFx, f.trans, {}).result.refusal ==
          AttackRefusal::kNoPath);
}

TEST_CASE("The Charge intent can change the chosen approach (re-plans must reuse it)", "[stage15][melee]") {
    // Attacker 202 -> target 204; cheapest approach 203 sits 2 lower. Readiness there:
    // (70*4*0.2 - |2|*2) * 0.02 = 1.04 < 1.1 -> rung 6 code 7; the attack number there
    // ((99*4*0.2 - 3 - 4) * 0.02 = 1.444) still clears rung 5. A flat approach keeps
    // readiness 1.12 and the number 1.524 > 1.4 (a free Charge).
    auto f = infantryVsInfantry(204);
    f.state.units[0].stat7 = 70;
    f.state.units[0].stat9 = 99;
    hexRef(f.map, 203).elevGrid = -2;  // if the port's step cost prices the descent above 2, lower 304/305 instead and note it
    const auto plain = planAttack(f.state, 0, 204, f.types, f.weapons, f.map, f.tiles, f.terrFx, f.trans, {});
    REQUIRE(plain.result.ok);
    CHECK(plain.plan->fromHexId == 203);
    const auto armed = planAttack(f.state, 0, 204, f.types, f.weapons, f.map, f.tiles, f.terrFx, f.trans,
                                  {.charge = ChargeIntent::kArmed});
    REQUIRE(armed.result.ok);
    CHECK(armed.plan->fromHexId != 203);
    CHECK_FALSE(equivalentAttackPlan(*plain.plan, *armed.plan));
}

TEST_CASE("Flank probe (rung 9): an approach through friendly ground with no admissible flank warns",
          "[stage15][melee]") {
    // Attacker 202 -> target 204. The only cost-1 approach is 203, held by a Stack-2 friend
    // (artillery, compatible with the Stack-1 attacker), so the path enters friendly ground
    // (the local_4 analog). From 203, d = S (3): flanks d+1 = SW 104 and d+5 = SE 304,
    // both bordering 204.
    const auto setup = [](std::vector<int> enemyFlanks) {
        auto f = infantryVsInfantry(204);
        BattleUnit friendGun = f.state.units[0];
        friendGun.hexId = 203; friendGun.unitTypeIdx = 1; friendGun.weaponIdx = 2;
        f.state.addUnit(friendGun);
        for (int hex : enemyFlanks) {
            BattleUnit foe = f.state.units[1];
            foe.hexId = hex;
            f.state.addUnit(foe);
        }
        return f;
    };
    {
        const auto f = setup({104, 304});
        const auto planned = planAttack(f.state, 0, 204, f.types, f.weapons, f.map, f.tiles, f.terrFx, f.trans, {});
        REQUIRE(planned.result.ok);
        CHECK(planned.plan->fromHexId == 203);
        CHECK(planned.plan->flankWarning);
    }
    {
        const auto f = setup({304});  // SW 104 open grass (Flee 3) admits
        const auto planned = planAttack(f.state, 0, 204, f.types, f.weapons, f.map, f.tiles, f.terrFx, f.trans, {});
        REQUIRE(planned.result.ok);
        CHECK_FALSE(planned.plan->flankWarning);
    }
    {
        auto f = setup({104, 304});
        f.state.moveUnit(2, 909);  // 203 now empty: the path enters no friendly hex, rung 9 never runs
        const auto planned = planAttack(f.state, 0, 204, f.types, f.weapons, f.map, f.tiles, f.terrFx, f.trans, {});
        REQUIRE(planned.result.ok);
        CHECK_FALSE(planned.plan->flankWarning);
    }
    {
        auto f = setup({104, 304});
        f.state.units[0].supply = 0;  // rung 7 fails first: code 3, no flank result (4914be: code must be 0)
        const auto planned = planAttack(f.state, 0, 204, f.types, f.weapons, f.map, f.tiles, f.terrFx, f.trans, {});
        CHECK(planned.result.refusal == AttackRefusal::kNoSupply);
    }
}

TEST_CASE("retreatHexAdmits ports 004dca30 flag 1 (Part B's helper, introduced by T5)", "[stage15][melee]") {
    auto f = infantryVsInfantry(909);  // attacker 202; the foe parked far away
    const auto admits = [&](int hex) {
        return retreatHexAdmits(f.state, 0, hex, f.types, f.map, f.tiles, f.terrFx, f.trans);
    };
    CHECK(admits(203));                         // empty, class-1 Flee 3
    hexRef(f.map, 203).u2 = 0;
    CHECK_FALSE(admits(203));                   // empty, unresolved terrain (00415680 refuses)
    hexRef(f.map, 202).u2 = 0;
    CHECK(admits(202));                         // 4dcae8..4dcaf4: the mover's own hex, terrain never read
    BattleUnit other = f.state.units[0];
    other.hexId = 302; other.side = 1;
    f.state.addUnit(other);
    CHECK_FALSE(admits(302));                   // 4dcb05: lone enemy
    other.hexId = 201; other.side = 0;
    f.state.addUnit(other);
    CHECK_FALSE(admits(201));                   // same Stack (1, 1)
    other.hexId = 102; other.unitTypeIdx = 1;   // artillery, Stack 2
    f.state.addUnit(other);
    CHECK(admits(102));                         // compatible friend on Flee-3 ground
    other.hexId = 102; other.unitTypeIdx = 0;
    f.state.addUnit(other);
    CHECK_FALSE(admits(102));                   // 4dcaa5: occupancy 2
}
```

  Edit the T3 case "canAttackHex is the terrain-free subset of the ladders, in ladder order": its melee block's last line becomes `requireRefusal(can(f, 205), AttackRefusal::kNoPath);    // melee: reach (rung 2) before supply (rung 7)`.

- [ ] **Red build:** add `ChargeIntent`, `AttackEligibilityOptions::difficulty/charge`, `meleeDifficultyGatePasses` (stub `return true;`), `AttackPlan::flankWarning` (never set) and `retreatHexAdmits` (Part B's red stub from its T6 Step 3.3, copied verbatim below as the red body) so everything compiles. Run `'[stage15][melee]'`: every new case fails on its refusal/flank/admission assertions except the plain-ok checks; the `retreatHexAdmits` case fails on the own-hex and occupancy-2 lines.

```cpp
// RED STUB (Stage 15 T5 red build; Part B T6 step 3.3): today's findRetreatHex gate.
bool retreatHexAdmits(const BattleState& state, int unitIdx, int hexId, const SpreadTable& unitTypes,
                      const ScenarioMap& map, const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                      const TransFxTable& transFx) {
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    const std::vector<int>& occ = state.unitsAt(hexId);
    return retreatAdmits(unit, unitTypes, map, tileInfo, terrFx, transFx, hexId) &&
           (occ.empty() || (occ.size() == 1 && state.units[size_t(occ[0])].side == unit.side &&
                            stackPairAllowed(unitStackOf(unit, unitTypes),
                                             unitStackOf(state.units[size_t(occ[0])], unitTypes))));
}
```

### Step 2 (5a): Implementation — rules

- [ ] `combat.h`: immediately before the `findRetreatHex` declaration (pre-T2 :1180), add Part B's declaration verbatim (Part B T6 Step 3.3):

```cpp
// 004dca30(col, row, unit, 1): may `unitIdx` end a retreat in `hexId` -- or,
// for the melee ladder's mode != 0 flank probe (T5), stand there? Q13 order:
// occupancy 2 refuses (4dcaa5); a lone occupant that IS the unit admits before
// any terrain test (4dcae8..4dcaf4); another lone occupant must share the
// unit's side (4dcb05) and pass stackPairAllowed; then the Flee rule,
// retreatAdmits (00415680 flag 1). No bounds or attacker-hex test here: an
// off-map id holds no units and retreatAdmits refuses it.
bool retreatHexAdmits(const BattleState& state, int unitIdx, int hexId, const SpreadTable& unitTypes,
                      const ScenarioMap& map, const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                      const TransFxTable& transFx);
```

- [ ] `combat.cpp`: immediately before `findRetreatHex` (pre-T2 :1810), replace the red stub with Part B's final body verbatim (Part B T6 Step 4.1; T6 later moves it unchanged to `retreat.cpp`):

```cpp
bool retreatHexAdmits(const BattleState& state, int unitIdx, int hexId, const SpreadTable& unitTypes,
                      const ScenarioMap& map, const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                      const TransFxTable& transFx) {
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    const std::vector<int>& occupants = state.unitsAt(hexId);
    if (occupants.size() >= 2) return false;  // 4dcaa5
    if (occupants.size() == 1) {
        if (occupants[0] == unitIdx) return true;  // 4dcae8..4dcaf4: before any terrain test
        const BattleUnit& occupant = state.units[size_t(occupants[0])];
        if (occupant.side != unit.side) return false;  // 4dcb05
        if (!stackPairAllowed(unitStackOf(unit, unitTypes), unitStackOf(occupant, unitTypes))) return false;
    }
    return retreatAdmits(unit, unitTypes, map, tileInfo, terrFx, transFx, hexId);  // 00415680(..., 1, 0)
}
```

  (`findRetreatHex` itself is not touched in T5; Part B's T6 rewires it.) Delete `kChargeSupplyMinimum` and its comment paragraph (pre-T2 `combat.h` :1599-1606) — its two users go below — and in the `AttackOptions` comment replace "(the two-supply gate, the pool debit + historyStat credit, and the melee/rear-attack "defender still standing" second-exchange skip)" with "(the pool debit + historyStat credit and the melee/rear-attack "defender still standing" second-exchange skip; the extra supply point is the melee ladder's rung 8, run by resolveAttack's preflight through `ChargeIntent::kAccepted`)".

- [ ] `combat.cpp`, `resolveAttack`: delete the Stage 11 two-supply block (its comment and the `attackerRangeForChargeGate` lines; pre-T2 :2087-2124, the block T3 left right after the ladder call).

- [ ] `combat_eligibility.h`: before `AttackEligibilityOptions` add

```cpp
// DAT_004f4924 (the armed Charge) as the melee ladder sees it (Stage 15 T5).
enum class ChargeIntent {
    kNone,      // ordinary attack
    kArmed,     // armed, 00464a70 not yet run: rung 6 runs planCharge (codes 7/5), then rung 8
    kAccepted,  // 00464a70 already returned 0 for this order (resolveAttack replaying an accepted or
                // free Charge): rung 6 is not re-run, rung 8 still demands the extra supply point
};
```

  and in the struct, after `night`:

```cpp
    // Prefs::difficulty (DAT_005f3df8: 0 Beginner, 1 Intermediate, 2 Advanced; other values
    // refuse): the melee ladder's 004651c0 rung (combat.md Q3). The shell passes
    // difficultyForRules(); attack_grind passes 0 explicitly.
    int difficulty = 0;
    // The armed Charge (melee only; 00490430 never reads DAT_004f4924). The shell sets kArmed
    // from the arm gesture or the AI's own decision; shading leaves kNone; resolveAttack
    // passes kAccepted for AttackOptions::charge.
    ChargeIntent charge = ChargeIntent::kNone;
```

  After `attackWorthy` add

```cpp
// 004651c0 "too beat up" (raw 4651c0..465367, combat.md Q3): true = pass. `u7`/`u8`
// are the leader block 0044aed0's +0x6c/+0x70 (port: leaderInfluenceValue, own leader).
// 0 Beginner: stat7, stat8, stat9 each > 24. 1 Intermediate: the same, then
// (160 - stat7 - stat8 - stat9) < u8. 2 Advanced: each stat > t with
// t = ((4 u7 + stat10 + stat11) * (1/6) - 70) * (-1/3) + 24 (equality fails), then
// (170 - sum) < u8. Any other difficulty refuses (4651df).
bool meleeDifficultyGatePasses(int difficulty, int stat7, int stat8, int stat9, int stat10, int stat11, double u7,
                               double u8);
```

  Update the `attackEligibilityFrom` comment's melee bullet to "melee, 00491260 (Q1): 0xd night, 1 reach from the attack-from hex, 1 reform preview + Attack MP (Stage 13 complete budget for Range 0 and 1), 2 004651c0, 2 00464e50, 7/5 00464a70 when a Charge is armed, 3 supply, 6 supply minus Charge. Rung 9 (code −1, the flank probe) needs the approach path and is planAttack's (AttackPlan::flankWarning)." and the `canAttackHex` comment's melee part to "melee — reach (1), supply (3)".

- [ ] `combat_eligibility.cpp`: add `#include "gamedata/roster.h"` is already there (T4); replace `meleeLadder` with

```cpp
// The melee ladder 00491260 (raw 4912b1..4914b2, combat.md Q1): first failing rung
// wins. `fromHexId` is the attack-from hex (DAT_004f9ed4 = path[n-2]: planAttack's
// chosen approach, or the attacker's own hex for an adjacent target) and
// `mpRemaining` the MP left there. Rung 9 (code -1) is planAttack's.
OrderResult meleeLadder(const BattleState& state, int attackerIdx, int fromHexId, int mpRemaining, int targetHexId,
                        const SpreadTable& unitTypes, const SpreadTable& weapons, const ScenarioMap& map,
                        const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx,
                        const AttackEligibilityOptions& opts) {
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    const int range = weaponIntCol(attacker, weapons, "Range", 0);
    if (opts.night) return attackRefusal(AttackRefusal::kNight);  // 1: 4912b1
    // 2: no path (4912da..491379). Reach from the chosen attack-from hex; planAttack's
    // approach search stands in for state_ComputeMovePath.
    if (!withinWeaponReach(fromHexId, targetHexId, range)) return attackRefusal(AttackRefusal::kNoPath);
    // 3: 00491760 (4913e5..491407, Q2), code 1. The port keeps the Stage 13 complete
    // move + Form + Attack budget for Range 0 and 1 (the original's Range 1 exit budgets
    // only the target's Attack cost; orders.md "Stage 13 T4", a standing deviation).
    const AttackFormationPreview form = computeAttackFormationPreview(
        fromHexId, attacker.formation, mpRemaining, attacker.unitTypeIdx, attacker.weaponIdx, unitTypes, weapons, map,
        tileInfo, terrFx, transFx);
    if (form.needsReform && !form.ok) return attackRefusal(AttackRefusal::kNoPath);
    const AttackMpPreview mp = computeAttackMpCostPreview(targetHexId, form.resultFormation, form.resultMp,
                                                          attacker.unitTypeIdx, unitTypes, map, tileInfo, terrFx,
                                                          transFx, range);
    if (!mp.ok) return attackRefusal(AttackRefusal::kNoPath);
    // 4: 004651c0 (491409..491420, Q3), code 2.
    if (!meleeDifficultyGatePasses(opts.difficulty, attacker.stat7, attacker.stat8, attacker.stat9, attacker.stat10,
                                   attacker.stat11,
                                   leaderInfluenceValue(state, attacker, LeaderInfluenceSlot::kSeverityBias),
                                   leaderInfluenceValue(state, attacker, LeaderInfluenceSlot::kBreakpoint)))
        return attackRefusal(AttackRefusal::kNotWorthy);
    // 5: 00464e50(unit, target, DAT_004f9ed4 = attack-from hex) (491429..491447), code 2.
    if (!attackWorthy(state, attackerIdx, targetHexId, fromHexId, unitTypes, weapons, map, tileInfo, terrFx, transFx))
        return attackRefusal(AttackRefusal::kNotWorthy);
    // 6: 00464a70 while a Charge is armed (491450..491477): a non-zero return is the code
    // and clears the flag; 0 (paid or free) keeps it. planCharge is that gate (Stage 11).
    bool chargeStillArmed = opts.charge == ChargeIntent::kAccepted;
    if (opts.charge == ChargeIntent::kArmed) {
        const ChargePlan charge = planCharge(state, attackerIdx, targetHexId, fromHexId, unitTypes, weapons, terrFx,
                                             transFx, tileInfo, map);
        if (charge.refusal == ChargeRefusal::kLosingHeart) return attackRefusal(AttackRefusal::kChargeLosingHeart);
        if (charge.refusal == ChargeRefusal::kInsufficientMorale)  // string 36 is 00464a70's own modal
            return {false, kChargeInsufficientMoraleText, AttackRefusal::kChargeRefused};
        chargeStillArmed = true;
    }
    // 7: supply - 1 < 0 (491485..491494), code 3.
    if (attacker.supply <= 0) return attackRefusal(AttackRefusal::kNoSupply);
    // 8: supply - DAT_004f4924 - 1 < 0 (49149d..4914b2), code 6: rung 7 again for an ordinary
    // attack, supply <= 1 for an armed Charge. The only copy (Stage 15 T5).
    if (attacker.supply - (chargeStillArmed ? 1 : 0) - 1 < 0) return attackRefusal(AttackRefusal::kChargeNoSupply);
    return {true, ""};
}
```

  In `canAttackHex` swap the two melee lines so reach (kNoPath) precedes supply (kNoSupply). In `eligibilityOptionsOf` add

```cpp
    eligibility.difficulty = opts.difficulty;
    eligibility.charge = opts.charge ? ChargeIntent::kAccepted : ChargeIntent::kNone;
```

  and add

```cpp
bool meleeDifficultyGatePasses(int difficulty, int stat7, int stat8, int stat9, int stat10, int stat11, double u7,
                               double u8) {
    switch (difficulty) {
        case 0:  // 4651e8..465234: cmp 0x18; jg, in order stat7, stat8, stat9
            return stat7 > 24 && stat8 > 24 && stat9 > 24;
        case 1:  // 465235..4652aa: then (160 - stat8 - stat9 - stat7) < u8 (0xa0; setl)
            return stat7 > 24 && stat8 > 24 && stat9 > 24 && double(160 - stat8 - stat9 - stat7) < u8;
        case 2: {  // 4652ab..465367: 4ea230 4.0, 4ea310 1/6, 4ea318 70.0, 4ea320 -1/3, 4ea328 24.0
            const double t = ((u7 * 4.0 + stat10 + stat11) * (1.0 / 6.0) - 70.0) * (-1.0 / 3.0) + 24.0;
            return stat7 > t && stat8 > t && stat9 > t && double(170 - stat7 - stat9 - stat8) < u8;  // 0xaa; setl
        }
        default:  // 4651df
            return false;
    }
}
```

- [ ] `attack_plan.h`: in `AttackPlan` add after `finalAttackMp`:

```cpp
    // 00491260 rung 9 (code -1, combat.md Q4): the approach entered friendly-held ground
    // and no flank hex beside the attack-from hex admits the attacker. Not a refusal:
    // the shell asks the WARNING modal 0x65 (Yes proceeds); the AI answers No.
    bool flankWarning = false;
```

  and change the `planAttack` comment to "Read-only complete ordinary feasibility. Range <= 1 may approach; direct attacks never move away to rescue an unaffordable current-hex attack. When no approach is feasible, the cheapest reachable approach's own refusal is reported."

- [ ] `attack_plan.cpp`: replace the file body with

```cpp
#include "rules/attack_plan.h"

#include <optional>
#include <tuple>
#include <utility>

#include "rules/indirect_fire.h"  // originalHexOnMap -- 004dca30's 00475620 entry test

namespace cwg2 {

namespace {

// The port's analog of 00491260's local_4 == 1 (4912da..49137a; DRAFTING DECISION 7):
// the strict-stacking path probe (DAT_004f40f8 = 1 blocks any hex holding a unit of the
// mover's side, orders.md "Stage 7 Task 1 full re-read") failed and the relaxed retry
// succeeded. The port has no strict path search; it asks whether its chosen approach
// path (origin excluded) enters such a hex. QUALITY-LEDGER S15-A1.
bool approachEntersFriendlyHex(const BattleState& state, int side, const std::vector<int>& path) {
    for (int hexId : path) {
        const std::vector<int>& occupants = state.unitsAt(hexId);
        if (!occupants.empty() && state.units[size_t(occupants[0])].side == side) return true;
    }
    return false;
}

// 004dca30 flag 1 as the flank probe calls it: the 00475620 on-map test at its entry
// (4dca49) -- which retreatHexAdmits leaves to its callers -- then retreatHexAdmits.
bool flankHexAdmits(const BattleState& state, int attackerIdx, int col, int row, const SpreadTable& unitTypes,
                    const ScenarioMap& map, const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                    const TransFxTable& transFx) {
    return originalHexOnMap(map, col, row) &&
           retreatHexAdmits(state, attackerIdx, col * 100 + row, unitTypes, map, tileInfo, terrFx, transFx);
}

// 00491260 rung 9 (4914b7..4914e7, combat.md Q4): 0048ab80(unit, DAT_004f9ed4, target, 1),
// 0048a490 mode 1 from the attack-from hex toward the target: the target itself (48a5cf),
// then the origin's neighbours d+1 (48a5ed, +0x38) and d+5 (48a636, +0x50); the first that
// admits is a safe fallback. An enemy-held target never admits and its same-side recursion
// (48a67f) never applies, so none admitting is -1. 004748a0(r, target) holds for any found
// r (both flank hexes border the target).
bool flankFallbackExists(const BattleState& state, int attackerIdx, int fromHexId, int targetHexId,
                         const SpreadTable& unitTypes, const ScenarioMap& map, const TileInfoTable& tileInfo,
                         const TerrFxTable& terrFx, const TransFxTable& transFx) {
    const int col = fromHexId / 100, row = fromHexId % 100;
    const int targetCol = targetHexId / 100, targetRow = targetHexId % 100;
    if (flankHexAdmits(state, attackerIdx, targetCol, targetRow, unitTypes, map, tileInfo, terrFx, transFx))
        return true;
    const int d = hexDirection(col, row, targetCol, targetRow);  // 00434230: exact for an adjacent target
    if (d < 0) return true;  // not adjacent: no probe (the original asserts path[n-1] == target, 4913c6)
    const auto neighbours = hexNeighbors(col, row);
    for (int step : {1, 5}) {
        const auto [c, r] = neighbours[size_t((d + step) % 6)];
        if (flankHexAdmits(state, attackerIdx, c, r, unitTypes, map, tileInfo, terrFx, transFx)) return true;
    }
    return false;
}

}  // namespace

AttackPlanResult planAttack(const BattleState& state, int attackerIdx, int targetHexId,
    const SpreadTable& unitTypes, const SpreadTable& weapons, const ScenarioMap& map,
    const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx,
    const AttackEligibilityOptions& opts) {
    if (attackerIdx < 0 || size_t(attackerIdx) >= state.units.size() || !hexAt(map, targetHexId))
        return {{false, ""}, std::nullopt};
    const auto& attacker = state.units[size_t(attackerIdx)];
    if (!BattleState::occupiesBoard(attacker) || !hexAt(map, attacker.hexId))
        return {{false, ""}, std::nullopt};
    const int range = weaponIntCol(attacker, weapons, "Range", 0);

    // Every candidate uses complete eligibility with its actual post-move MP.
    // Numeric fields come from the same owners as that eligibility check.
    const auto candidate = [&](MovePathPreview movement) -> AttackPlanResult {
        const int from = movement.destinationHexId;
        const auto eligibility = attackEligibilityFrom(state, attackerIdx, from, movement.resultMp,
            targetHexId, unitTypes, weapons, map, tileInfo, terrFx, transFx, opts);
        if (!eligibility.ok) return {eligibility, std::nullopt};
        const auto form = computeAttackFormationPreview(from, attacker.formation, movement.resultMp,
            attacker.unitTypeIdx, attacker.weaponIdx, unitTypes, weapons, map, tileInfo, terrFx, transFx);
        const auto attack = computeAttackMpCostPreview(targetHexId, form.resultFormation, form.resultMp,
            attacker.unitTypeIdx, unitTypes, map, tileInfo, terrFx, transFx, range);
        AttackPlan plan;
        plan.attackerIdx = attackerIdx;
        plan.targetHexId = targetHexId;
        plan.fromHexId = from;
        plan.movement = std::move(movement);
        plan.needsReform = form.needsReform;
        plan.formationCost = form.cost;
        plan.resultFormation = form.resultFormation;
        plan.mpAfterFormation = form.resultMp;
        plan.attackCostResolved = attack.resolved;
        plan.attackCost = attack.cost;
        // 00491760 budgets raw Attack. Successful combat still ends at MP0;
        // neither that final debit nor movement's MP1 collapse belongs here.
        plan.mpAfterAttackBudget = form.resultMp - attack.cost;
        // Rung 9 runs only once every earlier rung passed (4914be test esi,esi).
        plan.flankWarning = !attackUsesRangedLadder(attacker, weapons) &&
            approachEntersFriendlyHex(state, attacker.side, plan.movement.path) &&
            !flankFallbackExists(state, attackerIdx, from, targetHexId, unitTypes, map, tileInfo, terrFx, transFx);
        return {{true, ""}, std::move(plan)};
    };

    MovePathPreview direct;
    direct.result = {true, ""};
    direct.originHexId = direct.destinationHexId = attacker.hexId;
    direct.resultMp = attacker.mp;
    auto result = candidate(std::move(direct));
    // An in-reach attack considers only the current hex, even if another hex
    // could afford reform. Range>1 always remains direct-only.
    if (withinWeaponReach(attacker.hexId, targetHexId, range) || range > 1) return result;

    // Bounded port ordering: cheapest fully feasible endpoint, then hex ID.
    // This replaces original path-to-enemy/penultimate fallback machinery;
    // complete Range1 budgets deliberately fix its target-Attack-only check.
    // When none is feasible, the cheapest reachable endpoint's own refusal is
    // reported (DRAFTING DECISION 6), so its first failing 00491260 rung (codes
    // 1/2/5/7/3/6) surfaces instead of the direct hex's "no path".
    std::optional<std::tuple<int, int, OrderResult>> cheapestRefusal;
    for (const auto& [from, cost] : legalMoves(state, attackerIdx, unitTypes, map, tileInfo, terrFx, transFx)) {
        (void)cost; // rank the exact path preview, not a separate flood label
        if (from == attacker.hexId || !withinWeaponReach(from, targetHexId, range)) continue;
        const auto path = computeMovePath(state, attackerIdx, unitTypes, map, tileInfo, terrFx, transFx, from);
        auto movement = previewMovePath(state, attackerIdx, path, unitTypes, map, tileInfo, terrFx, transFx);
        if (!movement.result.ok) continue;
        const int pathCost = movement.terrainCost;
        auto feasible = candidate(std::move(movement));
        if (!feasible.result.ok) {
            if (!cheapestRefusal ||
                std::make_tuple(pathCost, from) <
                    std::make_tuple(std::get<0>(*cheapestRefusal), std::get<1>(*cheapestRefusal)))
                cheapestRefusal.emplace(pathCost, from, feasible.result);
            continue;
        }
        const auto& p = *feasible.plan;
        if (!result.plan || std::tie(p.movement.terrainCost, p.fromHexId) <
                            std::tie(result.plan->movement.terrainCost, result.plan->fromHexId))
            result = std::move(feasible);
    }
    if (!result.plan && cheapestRefusal) result.result = std::get<2>(*cheapestRefusal);
    return result;
}

bool equivalentAttackPlan(const AttackPlan& a, const AttackPlan& b) {
    const auto fields = [](const AttackPlan& p) {
        return std::tie(p.attackerIdx, p.targetHexId, p.fromHexId,
            p.movement.originHexId, p.movement.destinationHexId, p.movement.path,
            p.movement.terrainCost, p.movement.executionDebit, p.movement.resultMp,
            p.needsReform, p.formationCost, p.resultFormation, p.mpAfterFormation,
            p.attackCostResolved, p.attackCost, p.mpAfterAttackBudget, p.finalAttackMp, p.flankWarning);
    };
    return fields(a) == fields(b);
}

} // namespace cwg2
```

- [ ] `orders.h`: delete the `kNotEnoughSupply` enumerator and its comment from `ChargeRefusal` (:597-598); in the `planCharge` comment delete step "9'." (the `combat_DrlCanWeAttack` supply paragraph) and the words "(but STILL subject to step 9 below)" from step 4; add after step 9: "The supply-minus-Charge rule (00491260 rung 8, code 6) is the melee ladder's (combat_eligibility.cpp), not this gate's." Keep `kChargeNotEnoughSupplyText` (the `00490330` table's string 44).
- [ ] `orders.cpp`, `planCharge`: (S11-3) after `const std::vector<int>& occupants = state.unitsAt(targetHexId);` add `const int opponentIdx = occupants.empty() ? -1 : occupants[0];  // read only while !occupants.empty()` and delete both inner `const int opponentIdx = occupants[0];` lines; delete the final step-9' block (its comment and `if (unit.supply < kChargeSupplyMinimum) { … }`, :947-960).

### Step 3 (5a): Existing tests this commit invalidates

| File:line | Change | Why |
|---|---|---|
| `charge_test.cpp:418-459` | delete the two `TEST_CASE`s "planCharge: supply < 2 refuses kNotEnoughSupply…" and "…ALSO refuses kNotEnoughSupply on the FREE-charge path…" (−2) | the rule is rung 8 (code 6), pinned by "Melee ladder: one literal per 00491260 rung" |
| `charge_test.cpp:665-725` (`resolveAttack` charge supply cases) | keep the `reason == kChargeNotEnoughSupplyText` checks (rung 8 carries the same string 44) and add `CHECK(r.refusal == AttackRefusal::kChargeNoSupply);` to the Range 0 and Range 1 supply==1 cases | rung 8 via `ChargeIntent::kAccepted` |
| `charge_screen_test.cpp:1212` | `CHECK(terms.refusal == ChargeRefusal::kNotEnoughSupply)` → `CHECK(terms.refusal == ChargeRefusal::kNone);  // supply-minus-Charge is ladder rung 8 now` (the purity checks after it are unchanged: the Yes is stale on the attacker snapshot) | `planCharge` no longer owns it |

### Step 4 (5a): Census of melee attack tests (fixture blast radius) — expect many

Rungs 4 and 5 now refuse a melee attacker with any of stat7/stat8/stat9 ≤ 24 (Beginner), or an attack number ≤ 1.2 (≤ 1.1 for mounted cavalry) without a 4× strength edge. `BattleUnit` stats default to 0, `rules_test::makeUnit` sets none, `makeUnitWithStats` defaults to 10/20/30, and the shell fixtures built from `UnitRecord` leave stat9 at 0 unless a raw column is set (`battle_state.cpp:27-29`). **This census is the largest single piece of T5 and is not determinable without a build** (Contradiction C1). After Step 2, run the full suite and classify every newly failing test in `re/export/stage15-evidence/t5/census.md`:

- **Intended:** the test asserts a melee attack the original refuses. Change the assertion to the refusal with its rung.
- **Fixture:** not about these gates. Raise only the **attacker's** stats, at the fixture's construction site: `stat9 = 90` if stat9 ≤ 80; `stat7`/`stat8` to 90 only where they are ≤ 24 (they feed `organizationStrength` and firepower, so raise them only when rung 4 needs it). Comment: `// 004651c0 / 00464e50 (Stage 15 T5): attacker over the melee gates`. Where a raised stat changes another literal (casualties, morale, outcome), re-derive it from the formula and record the derivation in the commit body; never weaken an assertion and never touch a defender's stats.

  Add to `engine/tests/combat_test_util.h` one constant the fixtures use: `inline constexpr int kGateReadyStat = 90;  // Stage 15: clears 004651c0 (> 24) and, as stat9, 00464e50 (90 * 0.016 = 1.44)`.

`line_of_fire_test.cpp`'s Range-0 `lofFixture(0, 302, …)` case (its gun has stat7/stat8 0 — rung 4 refuses it: raise the attacker's stat7/stat8 to `kGateReadyStat`). Files to read first (melee `resolveAttack` / `planAttack` / `attackEligibilityFrom` / shell attack callers whose attackers may sit under the gates): `combat_dispatch_test.cpp` (21 `resolveAttack` calls, `makeUnit` stats 0), `combat_morale_test.cpp` (16), `combat_harness_test.cpp` (6), `combat_severity_test.cpp` (2), `charge_test.cpp` (12), `attrition_test.cpp` (3), `battle_hud_test.cpp` (1), `retreat_admission_test.cpp` (1), `attack_plan_test.cpp` (fixtures), `battle_screen_test.cpp` (24 attack issues; `makeTestModel` units have stat9 0), `ai_turn_test.cpp` (13), `ai_battle_e2e_test.cpp` (4), `charge_screen_test.cpp` (9), `map_renderer_test.cpp`. Corpus-backed tests (`corpus_battle_test.cpp`, `stage13_corpus_test.cpp`) use shipped stats and are expected to pass; if one fails it is **Intended** unless proven otherwise. If the census exceeds about 40 test cases, stop and report to the coordinator with the list before editing (it may split the migration into its own reviewed commit).

### Step 5 (5a): Green, mutations, commit

- [ ] Do not build-and-commit here: continue with Step 6 (the shell half). The rules mutations below run after Step 8's green build.
- [ ] Mutations (full suite each, after Step 8):

| # | Mutant | Expected killer |
|---|---|---|
| 1 | swap rungs 4 (`004651c0`) and 6 (Charge) | "Melee ladder double failures" (4 + 6) |
| 2 | swap rungs 5 and 6 | double failures (5 + 6) |
| 3 | swap rungs 6 and 7 (the Stage 11 supply-first order) | double failures (6 + 7, both cases) |
| 4 | swap rungs 7 and 8 | double failures (7 + 8) |
| 5 | rung 8 without the Charge term (`supply - 1 < 0`) | "one literal per rung" (rung 8 cases) |
| 6 | `kAccepted` re-runs `planCharge` | "one literal per rung" (kAccepted with pool 0 must pass) |
| 7 | `004651c0` Beginner `> 24` → `>= 24` | "004651c0 per difficulty" |
| 8 | Intermediate `< u8` → `<= u8` | "004651c0 per difficulty" (10 < 10) |
| 9 | Advanced `stat > t` → `>= t` | "004651c0 per difficulty" (25 > 25) |
| 10 | Advanced `-1/3` → `+1/3` | "004651c0 per difficulty" |
| 11 | default difficulty returns true | "004651c0 per difficulty" (3, −1) |
| 12 | `eligibilityOptionsOf` drops `difficulty` | "The melee ladder reads the difficulty…" (resolveAttack case) |
| 13 | rung 5 passes `attacker.hexId` instead of `fromHexId` | "planAttack reports the cheapest…" is not enough; killer: `charge_screen_test` "[RE 00464a70:16,45] move-and-attack threads the approach hex…" if elevation differs, else **record as equivalent on flat fixtures** and add the elevation case below |
| 14 | flank: probe `d+2`/`d+4` instead of `d+1`/`d+5` | "Flank probe (rung 9)" (first case) |
| 15 | flank: drop `approachEntersFriendlyHex` | "Flank probe (rung 9)" (third case: 203 emptied) |
| 16 | `retreatHexAdmits`: remove the own-occupant admit | "retreatHexAdmits ports 004dca30" (own hex) |
| 17 | `retreatHexAdmits`: `>= 2` → `> 2` | "retreatHexAdmits ports 004dca30" (occupancy 2) |
| 18 | `planAttack`: drop the `cheapestRefusal` assignment | "planAttack reports the cheapest reachable approach's own rung" |
| 19 | `canAttackHex` melee: supply before reach | "canAttackHex is the terrain-free subset…" |
| 19b | `executeAttackPlan` re-plans with `ChargeIntent::kNone` | **equivalent on the shipped shell fixtures** (flat maps); the rules-level guard is "The Charge intent can change the chosen approach" — record the mutant as surviving at shell level with that justification |

  For mutant 13, add this case to the "Melee ladder: one literal per 00491260 rung" test before running mutations (it is part of the 7 counted cases' body, not a new case):

```cpp
    {
        // Rung 5 reads the elevation at the attack-from hex (DAT_004f9ed4). 202 is not adjacent
        // to 204, so planAttack approaches (cheapest: 203).
        auto f = infantryVsInfantry(204);
        f.state.units[0].stat9 = 79;        // AN at a flat approach: 79 * 0.016 - 0.06 = 1.204 > 1.2
        CHECK(planAttack(f.state, 0, 204, f.types, f.weapons, f.map, f.tiles, f.terrFx, f.trans, {}).result.ok);
        for (int hex : {203, 104, 304, 105, 205, 305}) hexRef(f.map, hex).elevGrid = -1;  // every approach 1 lower
        CHECK(planAttack(f.state, 0, 204, f.types, f.weapons, f.map, f.tiles, f.terrFx, f.trans, {}).result.refusal ==
              AttackRefusal::kNotWorthy);  // 1.204 - 0.02 = 1.184: elevation read at the attack-from hex
    }
```

  (Range 0: `elevationDelta = |opp - own| * (opp - own) = |0 - (-1)| * 1 = 1`, subtracted: `-0.02`. With `attacker.hexId` (202, elevation 0) the delta would be 0 and the attack would pass, killing mutant 13.)


### Step 6 (5b): Failing shell tests

- [ ] Create `engine/tests/melee_ladder_screen_test.cpp`:

```cpp
#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "battle_screen_test_util.h"
#include "rules/battle_state.h"
#include "rules/presentation.h"
#include "shell/prefs.h"
#include "shell/screens/battle_screen.h"
#include "shell/screens/battle_screen_test_api.h"
#include "shell_test_util.h"

using namespace cwg2;
using cwg2::test::countIndex;
using cwg2::test::Harness;
using cwg2::test::makeBareMap;

namespace {
// Confederate infantry A (9002, class 1, weapon 501, formation 1, stat9 85) at 505; a
// Confederate artillery F (9003, Stack 2 -- A may stack with it) at 506, A's only cost-1
// approach to the Union target T (9001) at 507; Union units at each of `flankHexes`.
// From 506, d = S: the flank hexes are SW 406 and SE 606, both bordering 507.
BattleModel makeFlankModel(std::vector<int> flankHexes) {
    ScenarioSet set = makeBareMap();
    const auto unit = [](int id, int side, int hex, int type, int weapon) {
        UnitRecord u;
        u.id = id; u.side = side; u.hexId = hex; u.movePoints = 5; u.unitTypeId = type; u.weaponId = weapon;
        u.origMen = u.men = 100; u.u7 = 82; u.u8 = 85;
        return u;
    };
    std::vector<UnitRecord> units{unit(1, 0, 505, 9002, 501), unit(2, 0, 506, 9003, 505), unit(3, 1, 507, 9001, 501)};
    for (int hex : flankHexes) units.push_back(unit(int(units.size()) + 1, 1, hex, 9001, 501));
    set.roster = cwg2::test::resolveTestRoster(std::move(units), {});
    BattleModel m = cwg2::test::buildFixtureModel(std::move(set), /*playerSide=*/0, /*supply=*/8);
    m.state.units[0].formation = 1;  // no reform cost
    m.state.units[0].stat9 = 85;     // 004651c0 (> 24) and 00464e50 (85 * 0.016 = 1.36 > 1.2)
    return m;
}

void enterSelectingA(BattleScreen& s, Harness& h) {
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(s.devSelectHex(505));
}
}  // namespace

TEST_CASE("An approach through friendly ground with no safe flank asks WARNING (string 10)",
          "[stage15][melee-screen]") {
    Harness h;
    BattleScreen s(makeFlankModel({406, 606}));
    enterSelectingA(s, h);
    const BattleState before = s.model().state;
    const auto saved = s.buildSaveGame();
    s.devIssueAttack(h.ctx, 5, 7);
    REQUIRE(BattleScreenTestApi::flankWarningModalOpen(s));
    CHECK(BattleScreenTestApi::flankWarningModal(s)->message() == kFlankWarningText);
    CHECK(BattleScreenTestApi::flankWarningModal(s)->leftLabel() == "No");
    CHECK(BattleScreenTestApi::flankWarningModal(s)->rightLabel() == "Yes");
    CHECK(s.model().state == before);                      // nothing moved or fired yet
    CHECK(s.buildSaveGame().rngState == saved.rngState);
}

TEST_CASE("Yes on WARNING proceeds with the attack (IDYES clears -1 to 0)", "[stage15][melee-screen]") {
    Harness h;
    BattleScreen s(makeFlankModel({406, 606}));
    enterSelectingA(s, h);
    s.devIssueAttack(h.ctx, 5, 7);
    REQUIRE(BattleScreenTestApi::flankWarningModalOpen(s));
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // Yes
    CHECK_FALSE(BattleScreenTestApi::flankWarningModalOpen(s));
    CHECK(s.model().state.units[0].hexId != 505);  // moved to 506 (it may advance further if 507 empties)
    CHECK(s.model().state.units[0].fired);
}

TEST_CASE("No on WARNING cancels with No_sir (code -1, 00490330 default)", "[stage15][melee-screen]") {
    Harness h;
    BattleScreen s(makeFlankModel({406, 606}));
    enterSelectingA(s, h);
    s.devIssueAttack(h.ctx, 5, 7);
    REQUIRE(BattleScreenTestApi::flankWarningModalOpen(s));
    const BattleState before = s.model().state;
    const int noSirBefore = BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));  // No
    CHECK_FALSE(BattleScreenTestApi::flankWarningModalOpen(s));
    CHECK(s.model().state == before);
    CHECK(BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow) == noSirBefore + 1);
    CHECK_FALSE(s.turnModalOpen());
}

TEST_CASE("One admissible flank hex means no WARNING", "[stage15][melee-screen]") {
    Harness h;
    BattleScreen s(makeFlankModel({606}));  // SW 406 open
    enterSelectingA(s, h);
    const AttackResult r = s.devIssueAttack(h.ctx, 5, 7);
    CHECK_FALSE(BattleScreenTestApi::flankWarningModalOpen(s));
    CHECK(r.ok);
    CHECK(s.model().state.units[0].fired);
}

TEST_CASE("The AI answers WARNING No: the attack is refused silently", "[stage15][melee-screen]") {
    Harness h;
    BattleModel m = makeFlankModel({406, 606});
    m.aiControlled[0] = true;
    m.state.units[0].supply = 3;  // aiShouldCharge's supply < 4 gate: an ordinary attack, so rung 9 decides
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    REQUIRE(s.aiSelectUnit(0));
    const BattleState before = s.model().state;
    const int noSirBefore = BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow);
    const AttackResult r = s.devIssueAttack(h.ctx, 5, 7);
    CHECK_FALSE(r.ok);
    CHECK(r.refusal == AttackRefusal::kNoSafeFallback);  // 00477660 case 0x65 -> 7
    CHECK_FALSE(BattleScreenTestApi::flankWarningModalOpen(s));
    CHECK(BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow) == noSirBefore);
    CHECK(s.model().state == before);
}

TEST_CASE("Prefs::difficulty reaches the melee ladder (Intermediate refuses 50/50/50)", "[stage15][melee-screen]") {
    for (bool intermediate : {false, true}) {
        INFO("intermediate=" << intermediate);
        Harness h;
        Prefs prefs;
        prefs.difficulty = intermediate ? Difficulty::Intermediate : Difficulty::Beginner;
        h.ctx.prefs = &prefs;
        BattleModel m = makeFlankModel({606});  // 406 open: no WARNING
        BattleUnit& a = m.state.units[0];
        a.stat7 = a.stat8 = a.stat9 = 50;  // no leader: Intermediate needs 160 - 150 = 10 < u8 = 0 -> refused
        a.men = 1000;                      // 00464e50 passes on strength: 391 > 4 * 77
        BattleScreen s(std::move(m));
        enterSelectingA(s, h);
        const AttackResult r = s.devIssueAttack(h.ctx, 5, 7);
        CHECK(r.ok == !intermediate);
        if (intermediate) CHECK(r.refusal == AttackRefusal::kNotWorthy);
    }
}

TEST_CASE("render() draws the open WARNING modal (S10-5 rule)", "[stage15][melee-screen]") {
    Harness h;
    cwg2::test::installMenuFont(h.ctx);
    BattleScreen s(makeFlankModel({406, 606}));
    enterSelectingA(s, h);
    IndexedFramebuffer before;
    s.render(h.ctx, before);
    REQUIRE(countIndex(before, 63) == 0);
    s.devIssueAttack(h.ctx, 5, 7);
    REQUIRE(BattleScreenTestApi::flankWarningModalOpen(s));
    IndexedFramebuffer open;
    s.render(h.ctx, open);
    CHECK(countIndex(open, 63) > 100);  // the modal's wood frame
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));
    IndexedFramebuffer closed;
    s.render(h.ctx, closed);
    CHECK(countIndex(closed, 63) == 0);
}
```

  Register it in `add_executable(cwg2_tests …)`.

- [ ] Edit `charge_screen_test.cpp` (Charge refusals now present through the attack table — DRAFTING DECISION 10):

| Test (line) | Today | After 5b |
|---|---|---|
| "a refused Charge plan clears the armed flag" (:491-492) | `REQUIRE(rec.noticeShown); CHECK(rec.noticeText == kChargeLosingHeartText);` | `CHECK_FALSE(rec.noticeShown); CHECK(s.turnModalOpen()); CHECK(s.hud().messageText() == kChargeLosingHeartText);` (code 7 message, no sound) |
| "[RE 00464a70] refusal kInsufficientMorale…" (:533-534) | notice string 36 | `CHECK_FALSE(rec.noticeShown); CHECK(s.turnModalOpen()); CHECK(s.hud().messageText() == kChargeInsufficientMoraleText);` plus a No_sir count +1 around the click (code 5: 00464a70's modal, then No_sir) |
| "[RE 00464a70] refusal kNotEnoughSupply overrides even the FREE-charge path" (:538-552) | notice string 44 | rename "a free Charge at supply 1 is refused by ladder rung 8 (code 6)"; `CHECK_FALSE(rec.noticeShown); CHECK(s.turnModalOpen()); CHECK(s.hud().messageText() == kChargeNotEnoughSupplyText);` |
| "[INV] No on the charge confirm leaves state byte-unchanged and logs nothing" (:648) | state/log unchanged | additionally capture `BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow)` before the No and `CHECK` it is +1 after (code 5 → No_sir) |
| "[RE 00477660 case 0x70] the AI auto-answer reads moralePool[0]…" (:964, :968) | `CHECK(r.ok); … CHECK_FALSE(r.charged);` | `CHECK_FALSE(r.ok); CHECK(r.refusal == AttackRefusal::kChargeRefused); CHECK_FALSE(r.charged);` (auto-No → `00464a70` returns 5 → refused; DRAFTING DECISION 8) |
| "Ordinary shading is not Charge consent" (:1508-1509) | `REQUIRE(manager.noticeShown); CHECK(manager.noticeText == …);` | `CHECK_FALSE(manager.noticeShown); CHECK(s.turnModalOpen()); CHECK(s.hud().messageText() == (supplyRefusal ? kChargeNotEnoughSupplyText : kChargeInsufficientMoraleText));` |

  And `battle_screen_test.cpp:1281` (T3 set it to `kNoSupplyText`): the melee unit at 505 cannot reach any hex beside 1010 with 5 MP, so rung 2 (no path) now precedes supply: `CHECK(s.hud().messageText() == kNoPathText);`.

- [ ] **Red build:** add `ModalKind::kFlankWarning`, the test-API accessors, `kFlankWarningText`, `pendingFlankConfirm()` returning nullopt. Run `'[stage15][melee-screen]'`: the five modal cases fail (no modal opens; the attack executes), the AI case fails on `refusal`; the difficulty case passes already (5a wired the ladder) only if `eligibilityOptionsForRules` sets `difficulty` — on the red build it fails its Intermediate half.

### Step 7 (5b): Implementation — shell

- [ ] `presentation.h`: add

```cpp
// string_1.txt id 10 -- the body of WARNING modal 0x65 (title string 383 "WARNING", not
// rendered: ConfirmModal has no title field, the kChargeConfirmFormat precedent).
inline constexpr const char* kFlankWarningText =
    "Sir, if we do not capture the enemy position,\nthe brigade has no safe place to fall back,\n"
    "and will surely break and run.\nAre you sure you want the boys to\ncarry out this attack?";
```

- [ ] `battle_screen_input.h`: in `eligibilityOptionsForRules()` add `opts.difficulty = difficultyForRules();` (and leave `charge` at kNone — shading and plain feasibility are not Charge consent). Delete `consumeChargeRefusalNotice()` and its comment (:310-324) and the member `chargeRefusalNotice_` (:586). Replace the comment above `resolvePendingChargeAttack` with "Yes rechecks ordinary feasibility, route equivalence and all Charge terms/snapshots, then proceeds (a flank WARNING may follow). Stale consent rejects. No is 00464a70's code 5: No_sir, no gameplay change." Add after it:

```cpp
    // Stage 15 T5: 00491260 rung 9 (code -1) for a human attacker -- the accepted plan
    // and its order decisions, held while the WARNING modal 0x65 (string 10) is open.
    struct PendingFlankConfirm {
        AttackPlan plan;
        StackTargetChoice choice = StackTargetChoice::kNone;
        bool charge = false;
        int chargeRolls = 0;
        BattleUnit attackerAtRequest;
        std::vector<std::pair<int, BattleUnit>> targetsAtRequest;
        int currentSideAtRequest = 0;
    };
    const std::optional<PendingFlankConfirm>& pendingFlankConfirm() const { return pendingFlankConfirm_; }
    // 00416c10 416d7a..416d9f: Yes clears the code to 0 and the attack proceeds (after a
    // staleness check); No passes -1 to 00490330 (No_sir).
    AttackResult resolvePendingFlankConfirm(bool yes);
```

  In the private section, after `executeAttackPlan`:

```cpp
    // Executes `plan` unless it carries the rung-9 flank warning: then a human gets the
    // WARNING modal (pendingFlankConfirm_) and the AI's 00477660 answer 7 refuses, silently.
    AttackResult proceedWithPlan(const AttackPlan& plan, StackTargetChoice choice, bool charge, int chargeRolls);
```

  and the member `std::optional<PendingFlankConfirm> pendingFlankConfirm_;` beside `pendingChargeAttack_`.

- [ ] `battle_screen_attack.cpp`: `resolvePendingChargeAttack` — replace `if (!yes) return {};` with

```cpp
    // 00464a70: a declined confirm returns 5 -> 00490330's default arm (No_sir).
    if (!yes) return rejectAttackPlan({false, "", AttackRefusal::kChargeRefused});
```

  and its last line with `return proceedWithPlan(pending.attackPlan, pending.choice, true, charge.rollsUsed);`. Replace `issueAttackOrderWithChoice` (:263-382) with

```cpp
AttackResult BattleScreenInput::issueAttackOrderWithChoice(int unitIdx, int toHexId, StackTargetChoice choice) {
    if (unitIdx < 0 || size_t(unitIdx) >= model_.state.units.size()) return rejectAttackPlan({false, ""});
    const BattleUnit& sel = model_.state.units[size_t(unitIdx)];
    const int side = sel.side;
    if (side != model_.state.currentSide) return {};
    const int range = weaponIntCol(sel, weapons_, "Range", 0);

    // Stage 11 Task 5 (orders.md "1b. Charge"): read the arm BEFORE clearing -- "any
    // attack by the unit clears", even an unrelated or Range>1 one.
    const bool wasArmed = chargeArmed(side);
    clearChargeArmed(side);
    // Stage 11 Task 6 (orders.md "AI verdict"): ai_DrlShouldCharge (004373d0) sets
    // DAT_004f4924 before 00416c10 -- the AI's analog of the arm gesture. Melee only.
    const bool aiWantsCharge = !wasArmed && model_.aiControlled[size_t(side)] && range <= 1 &&
        aiShouldCharge(model_.state, unitIdx, toHexId, unitTypes_, weapons_);
    const bool charge = (wasArmed || aiWantsCharge) && range <= 1;

    // Stage 15 T5: the armed Charge is a ladder input. Rung 6 (00464a70, codes 7/5) and
    // rung 8 (code 6) sit at their 00491260 positions, so a Charge refusal refuses the
    // attack -- for the AI too (Q1 rung 6 returns the code; Q12 keeps it silent).
    AttackEligibilityOptions eligibility = eligibilityOptionsForRules();
    eligibility.charge = charge ? ChargeIntent::kArmed : ChargeIntent::kNone;
    const auto planned = planAttack(model_.state, unitIdx, toHexId, unitTypes_, weapons_, model_.set.map,
                                    tileInfo_, terrFx_, transFx_, eligibility);
    if (!planned.result.ok) return rejectAttackPlan(planned.result);
    const AttackPlan& attackPlan = *planned.plan;
    if (!charge) return proceedWithPlan(attackPlan, choice, /*charge=*/false, /*chargeRolls=*/0);

    // 00464a70 returned 0 inside the ladder: free (no confirm) or paid (confirm 0x70).
    const ChargePlan plan = planCharge(model_.state, unitIdx, toHexId, attackPlan.fromHexId, unitTypes_, weapons_,
                                       terrFx_, transFx_, tileInfo_, model_.set.map);
    if (!plan.needsConfirm) return proceedWithPlan(attackPlan, choice, /*charge=*/true, /*chargeRolls=*/0);
    if (aiWantsCharge) {
        // 00477660 case 0x70 (orders.md "Auto-answer verdict"): cost < moralePool[0] >> 2 --
        // the Confederate slot for either side, with the charge's own cost (not the stale
        // DAT_004fd4cc). A No makes 00464a70 return 5: refused, silently (DRAFTING DECISION 8).
        if (plan.cost < (model_.state.moralePool[0] >> 2))
            return proceedWithPlan(attackPlan, choice, /*charge=*/true, plan.rollsUsed);
        return rejectAttackPlan({false, "", AttackRefusal::kChargeRefused});
    }
    // A human armed it (the AI branch returned above): the 0x70 confirm, format 37.
    pendingChargeAttack_ = PendingChargeAttack{unitIdx, toHexId, choice, plan, attackPlan, sel,
        targetSnapshots(model_.state, toHexId), model_.state.units[0], model_.state.currentSide};
    return {};  // synthetic placeholder -- caller checks pendingChargeAttack() first
}

AttackResult BattleScreenInput::proceedWithPlan(const AttackPlan& plan, StackTargetChoice choice, bool charge,
                                                int chargeRolls) {
    if (!plan.flankWarning) return executeAttackPlan(plan, choice, charge, chargeRolls);
    if (model_.aiControlled[size_t(model_.state.currentSide)])
        return rejectAttackPlan({false, "", AttackRefusal::kNoSafeFallback});  // 00477660 case 0x65 -> 7
    pendingFlankConfirm_ = PendingFlankConfirm{plan, choice, charge, chargeRolls,
        model_.state.units[size_t(plan.attackerIdx)], targetSnapshots(model_.state, plan.targetHexId),
        model_.state.currentSide};
    return {};  // synthetic placeholder -- caller checks pendingFlankConfirm() first
}

AttackResult BattleScreenInput::resolvePendingFlankConfirm(bool yes) {
    if (!pendingFlankConfirm_) return {};
    const PendingFlankConfirm pending = std::move(*pendingFlankConfirm_);
    pendingFlankConfirm_.reset();
    if (!yes) return rejectAttackPlan({false, "", AttackRefusal::kNoSafeFallback});  // 416d9f -> 00490330 default
    // Port-only defensive path, the Charge/indirect precedent: nothing can intervene while
    // the modal is open, but stale consent never executes.
    if (model_.state.currentSide != pending.currentSideAtRequest ||
        model_.state.units[size_t(pending.plan.attackerIdx)] != pending.attackerAtRequest ||
        targetSnapshots(model_.state, pending.plan.targetHexId) != pending.targetsAtRequest)
        return rejectAttackPlan({false, kAttackChangedReason});
    return executeAttackPlan(pending.plan, pending.choice, pending.charge, pending.chargeRolls);
}
```

  Re-plans carry the order's Charge intent (DRAFTING DECISION 13). In `executeAttackPlan` (:384-388) replace the `planAttack(…, eligibilityOptionsForRules())` call with

```cpp
    AttackEligibilityOptions eligibility = eligibilityOptionsForRules();
    eligibility.charge = charge ? ChargeIntent::kArmed : ChargeIntent::kNone;  // the intent the plan was chosen with
    const auto fresh = planAttack(model_.state, plan.attackerIdx, plan.targetHexId, unitTypes_, weapons_,
                                  model_.set.map, tileInfo_, terrFx_, transFx_, eligibility);
```

  and in `resolvePendingChargeAttack` (:47-48) build the same `eligibility` with `ChargeIntent::kArmed` for its `planAttack` call. `equivalentAttackPlan` now includes `flankWarning`, so a resumed plan still carries its warning and passes; `executeAttackPlan` itself never asks.

- [ ] `battle_screen.h`: `enum class ModalKind { kNone, kTurn, kResupply, kConfirm, kStackChoice, kRally, kCharge, kIndirectFire, kFlankWarning };` and, after `onIndirectFireModalDismissed`:

```cpp
    // Stage 15 T5: the melee flank-probe consent -- FUN_00483e50(0x65, 3, 4, title string 383
    // "WARNING", string 10), opened when input_.pendingFlankConfirm() is set. Yes resumes the
    // accepted plan through dispatchAttackOutcome; No is code -1 (No_sir, already played).
    void openFlankWarningModal();
    void onFlankWarningModalDismissed(AppContext& ctx);
```

  Update the `dispatchAttackOutcome` comment's list to "a flank WARNING, an indirect-fire consent, a stack choice, then a Charge confirm".
- [ ] `battle_screen.cpp`: `closeModal` and `renderOpenModal` gain `case ModalKind::kFlankWarning:` in the `confirmModal_` group; `handleEvent`'s modal switch gains

```cpp
        case ModalKind::kFlankWarning:
            confirmModal_->handleEvent(ctx, e);
            if (confirmModal_->dismissed()) onFlankWarningModalDismissed(ctx);
            return;
```

  `dispatchAttackOutcome` (:1490-1502) becomes

```cpp
void BattleScreen::dispatchAttackOutcome(AppContext& ctx, const std::optional<AttackResult>& result) {
    if (input_.pendingFlankConfirm()) {
        openFlankWarningModal();
    } else if (input_.pendingIndirectFire()) {
        openIndirectFireModal();
    } else if (input_.pendingStackChoiceAttack()) {
        openStackChoiceModal();
    } else if (input_.pendingChargeAttack()) {
        openChargeModal();
    } else if (result) {
        presentAttackResult(ctx, *result);
    }
}

void BattleScreen::openFlankWarningModal() {
    if (!input_.pendingFlankConfirm()) return;
    openConfirmModal(ModalKind::kFlankWarning, std::make_unique<ConfirmModal>(kFlankWarningText));
}

void BattleScreen::onFlankWarningModalDismissed(AppContext& ctx) {
    const bool yes = confirmModal_->confirmed();
    closeModal();
    const AttackResult r = input_.resolvePendingFlankConfirm(yes);
    if (!yes) return;  // code -1: No_sir already played (presentRefusalCue); no modal
    dispatchAttackOutcome(ctx, r);
}
```

  In `onChargeModalDismissed` (:1518) replace the final `presentAttackResult(ctx, r);` with `dispatchAttackOutcome(ctx, r);` (a WARNING may follow a Yes, the original's order: `0x70` at rung 6, `0x65` after the ladder).
- [ ] `battle_screen_test_api.h`, after the indirect-fire pair:

```cpp
    // Stage 15 T5: the melee flank-probe WARNING (0x65, string 10, Yes/No).
    static bool flankWarningModalOpen(const BattleScreen& s) { return isOpen(s, BattleScreen::ModalKind::kFlankWarning); }
    static const ConfirmModal* flankWarningModal(const BattleScreen& s) {
        return confirmSlot(s, BattleScreen::ModalKind::kFlankWarning);
    }
```

### Step 8 (5b): Green, mutations, grinds, commit

- [ ] Build; `'[stage15][melee-screen]'`, the Charge tests (`./engine/build/cwg2_tests '[stage13][charge-integration]'` and the `charge_screen_test.cpp` names above), then the full suite serial and parallel. Expected **1375 + 8 (attack_ladder_test.cpp) − 2 (charge_test.cpp) + 7 (melee_ladder_screen_test.cpp) = 1388**. Then run the Step 5 census (it needs this green-except-census build) and the mutation tables of Steps 5 and 8.
- [ ] Mutations (full suite each):

| # | Mutant | Expected killer |
|---|---|---|
| 20 | `proceedWithPlan`: AI also gets the pending modal | "The AI answers WARNING No…" |
| 21 | `resolvePendingFlankConfirm(false)` returns `{}` without `rejectAttackPlan` | "No on WARNING cancels with No_sir" |
| 22 | `dispatchAttackOutcome` drops the `pendingFlankConfirm` branch | "An approach through friendly ground … asks WARNING"; render test |
| 23 | `renderOpenModal` drops `kFlankWarning` | "render() draws the open WARNING modal" |
| 24 | `resolvePendingChargeAttack(false)` back to `return {};` | `charge_screen_test` "[INV] No on the charge confirm…" (No_sir +1) |
| 25 | AI auto-No falls through to an ordinary attack (Stage 11 shape) | `charge_screen_test` "…reads moralePool[0]…" |
| 26 | `eligibilityOptionsForRules` leaves `difficulty` at 0 | "Prefs::difficulty reaches the melee ladder (Intermediate refuses 50/50/50)" |

- [ ] **Grinds** (`T=t5`, compare with T4):
  - **HARDEE1 seeded** (attacker Vaughn's Bde, stats 78/65/72 at i=1, decaying to 74/60/67): rungs 4 and 5 can stop the grind early with `GRIND|…|REJECTED: This unit is so beat up…` if Vaughn's attack number (72 × 0.016 + its leader's u8 × 0.004 − terrain Morale × 0.02) falls to ≤ 1.2 while its strength stays ≤ 4× Hall's. Expected unchanged (a typical leader adds ≥ 0.2); if it changes, the REJECTED line and the probe's code identify the rung.
  - **BULL1 seeded** (Boone's Sharpshooters, Range 1 → melee ladder, stats 82/85/90): expected byte-identical.
  - **3VICKS2 AI, BULL1 AI:** no ATK lines at the base and T5 adds only refusals (the flank warning keeps a plan feasible), so expected byte-identical.
  - **MALVER2:** only rangedMutual attacks → expected byte-identical. **WASH2:** its one `shortNoReturn` (Range 1, melee ladder) can change.
  - **2VICKS5: expected to change.** It has 7 melee ATK, 1 shortNoReturn and 2 CHARGE lines; the logged melee attacker stat9 values are 62–72 (attack number 0.99–1.15 before the leader and terrain terms), so rung 5 can now refuse some of them; an AI Charge refusal or auto-No now refuses the attack instead of attacking ordinarily (DRAFTING DECISION 8); an AI approach through friendly ground with no safe flank is refused (rung 9, AI answers No). Each removed `ATK|`/`CHARGE|` line and each downstream `MOV|`/`TURN|` difference must be attributed with the COMMON probe (one `LADDER|` line per refused order, with its code, plus the attacker's stats and attack number).
- [ ] Size check (`combat.cpp`, `battle_screen.cpp`, `battle_screen_attack.cpp`, `battle_screen_input.h`), then commit:

```sh
git add engine/src/rules/combat_eligibility.h engine/src/rules/combat_eligibility.cpp engine/src/rules/combat.h \
  engine/src/rules/combat.cpp engine/src/rules/attack_plan.h engine/src/rules/attack_plan.cpp \
  engine/src/rules/orders.h engine/src/rules/orders.cpp engine/tests/attack_ladder_test.cpp \
  engine/tests/combat_test_util.h engine/tests/charge_test.cpp <each census file edited, listed explicitly> \
  engine/src/rules/presentation.h engine/src/shell/screens/battle_screen_input.h \
  engine/src/shell/screens/battle_screen_attack.cpp engine/src/shell/screens/battle_screen.h \
  engine/src/shell/screens/battle_screen.cpp engine/src/shell/screens/battle_screen_test_api.h \
  engine/tests/melee_ladder_screen_test.cpp engine/tests/charge_screen_test.cpp engine/tests/battle_screen_test.cpp \
  engine/CMakeLists.txt
git commit -m "Stage 15 T5: melee ladder in 00491260 order (004651c0, Charge rungs, supply codes, flank WARNING)

Co-Authored-By: <model> <noreply@anthropic.com>"
```

---

## DRAFTING DECISIONS (for the coordinator)

1. **Options parameter is required.** `attackEligibilityFrom` and `planAttack` take `const AttackEligibilityOptions&` with no default (T2). Every test call site writes `AttackEligibilityOptions{}` (or a designated initializer). Alternative: `= {}` default, fewer edits but silent defaults.
2. **Message codes keep the port's hint strip but drop No_sir.** `00490330`'s message arms play no sound; the hint strip is port-only and kept for continuity. Alternative: modal only.
3. **Original strings replace the port's short texts** for every ladder code (40, 41, 42, 187; 39/44/36 already verbatim). Port-only gates keep their texts ("This unit has already fired", the fallback).
4. **`canAttackHex` is kept as the terrain-free partial ladder** (no night, MP, worthiness, difficulty, Charge, Line of Fire), as the spec says "keeps its public shape … delegates"; after T3 it has no `src` caller. Alternative: delete it and move its tests onto `attackEligibilityFrom`. Ledger WATCH S15-A2 at close-out.
5. **`calcAttackNumberAtHex` gains a required `fromHexId`** (T4) so the melee ladder can pass the attack-from hex (`DAT_004f9ed4`); `calcAttackNumber` is untouched (S11-1).
6. **When no approach is feasible, `planAttack` reports the cheapest reachable approach's own refusal** (terrain cost, then hex id), so codes 2/5/7/3/6 surface at the approach instead of "no path"; the original has one path and reports its rung.
7. **`local_4` analog:** rung 9 runs when the port's chosen approach path enters a hex holding a unit of the attacker's side. The original runs it when no strict-stacking path exists at all; the port has no strict path search and picks its own approach (Stage 13 deviation). Ledger WATCH S15-A1.
8. **AI Charge refusals and auto-No refuse the attack** (faithful to Q1 rung 6 + `00477660`), replacing Stage 11's fall-through to an ordinary attack. Expected to change 2VICKS5.
9. **Charge confirm vs rung 8 order:** the port evaluates rung 8 (supply − Charge) inside `planAttack` before the `0x70` confirm; the original asks `0x70` inside rung 6 and only then evaluates rung 8. Edge case: an armed paid Charge at supply 1 — the original shows the confirm then string 44; the port shows string 44 only. Port bound; ledger WATCH at close-out if accepted.
10. **Charge refusals present through the attack table** (modal + hint via `presentAttackResult`/`presentRefusalCue`) instead of the Stage 11 ScreenManager notice; `chargeRefusalNotice_` is deleted. One channel for every `00490330` message arm.
11. **T5 is one commit.** Removing `ChargeRefusal::kNotEnoughSupply` and moving the Charge rungs into the ladder breaks the old shell Charge flow (`battle_screen_attack.cpp:356`, approach Charges refused after moving), so rules and shell land together. If the Step 4 census exceeds its stop threshold, the coordinator may split the census migration into a follow-up commit on the same branch, reviewed separately.
13. **Re-plans carry the Charge intent.** `executeAttackPlan` and `resolvePendingChargeAttack` re-plan with the same `ChargeIntent::kArmed` as the accepted plan, because rung 6 (readiness reads elevation at the attack-from hex) can make `kArmed` and `kNone` choose different approaches; a test pins it.
12. **`retreatHexAdmits` replaces this draft's earlier `fleeHexAdmits`** (coordinator note): T5 adds Part B's exact declaration and body in `combat.h`/`combat.cpp` immediately before `findRetreatHex`, with its own test in `attack_ladder_test.cpp` ("retreatHexAdmits ports 004dca30 flag 1"). The flank probe calls it through a local `flankHexAdmits` that first applies `originalHexOnMap` (`004dca30`'s `00475620` entry test, `4dca49`), because Part B's helper deliberately has no bounds check. Part B's T6 then moves the helper unchanged and should skip its Step 3.3 stub; whether T6 keeps its own "004dca30 order" test case (same helper, different fixture) is the coordinator's call (Part B's count note at its line ~1045 assumes it moves to T5).

## Contradictions found in the spec or notes

- **C1 — fixture blast radius not in the spec.** T4 and especially T5 put gates in front of every attack. `BattleUnit` stats default to 0 and most rules and shell fixtures never set them, so many existing tests that assert successful melee attacks will be refused at rung 4 or 5. The spec's success criteria and task sizing do not account for this. The plan prescribes a census with a strict migration rule (T4 Step 5, T5 Step 4) and a stop-and-report threshold (~40 cases); the exact list needs a build.
- **C2 — Stage 14 owner ruling vs Stage 15 spec.** Stage 14 recorded Andy's ruling "00464e50 applies to indirect empty-hex targets only" (`indirect_fire_test.cpp:178`). Q13 shows `00490430` calls `00464e50` at rung 6 for every target, and the approved Stage 15 spec (Lane A design items 2 and 5) applies it to both branches. T4 follows the spec and flips that assertion; Andy should know his earlier ruling is superseded.
- **C3 — AI Charge path.** The Stage 11 port turns a refused or auto-declined AI Charge into an ordinary attack (`battle_screen_attack.cpp:316-318`, `:336`); Q1 rung 6 returns the code, so the original refuses the attack. The spec amendment says "adds nothing the Charge port already enforces elsewhere" but does not address this divergence. T5 makes it faithful (DRAFTING DECISION 8).
- **C4 — code 5 after a declined Charge confirm.** orders.md §1b (old text) said code 5 is silent; the T1 "Correction to §1b" says No_sir. The port's No is silent today. T5 follows the correction.
- **C5 — `004dca30`'s on-map test.** `004dca30` begins with `00475620` (`4dca49`); Part B's `retreatHexAdmits` omits it ("an off-map id holds no units and retreatAdmits refuses it"). That holds for ids outside `[0, xsize) × [0, ysize)`, but not for the original's stricter playable bound (column W−1, row H−1, odd column row 0), where `retreatAdmits` can admit. T5's flank probe adds the check at its call site; Part B's mode-0 search should confirm whether its own `[0,xsize)×[0,ysize)` skip plus this omission matches the bytes at those edge hexes.
- **C6 — T3's `canAttackHex` delegation.** The spec says `canAttackHex` "delegates", but it has no terrain tables or night input, so it cannot run the ladder; the plan keeps a documented terrain-free subset (DRAFTING DECISION 4).
- **C7 — `BattleModel::night` is not the night rule.** The shell already has a `night` flag (`battle_model.h:29`) set once from the start hour for art selection; the per-turn TURNTIME rule is `TurnController::isNight`. The plan uses the latter; a reader of the spec's "the shell already resolves it" could pick the wrong one.


## Coordinator rulings on the drafting decisions (2026-11-18, binding)

These rulings are binding on every task brief. Where one conflicts with task
text in any part, the ruling governs and the implementer records the
difference as a plan deviation.

**Part A.** Decisions 1–13 are accepted as drafted. On the contradictions:

- **C1 (fixture blast radius).** Accepted as the main execution risk of T4 and
  T5. The migration rule stands: raise only the attacker's stats through one
  shared fixture helper (not per-test literals), re-derive any literal that
  changes, and stop and report to the coordinator if more than about 40 test
  cases need a changed *expected value* (as opposed to a fixture stat).
- **C2.** Andy's Stage 14 ruling ("`00464e50` applies to indirect empty-hex
  targets only") is superseded by his Stage 15 choice to close #39. T4 flips
  `indirect_fire_test.cpp:178` accordingly.
- **C3 / decision 8.** The AI Charge refusal follows the bytes (Q1 rung 6):
  a refused or auto-declined AI Charge refuses the attack. Recorded in the
  close-out as a change to Stage 11 behaviour.
- **C4.** Follow T1's correction: code 5 after a declined confirm plays No_sir.
- **C5 (binding on T5 and T6).** `004dca30` runs the original on-map test
  `00475620` first. Every caller of `retreatHexAdmits` — the T5 flank probe
  and every probe of the T6 recursive search, including fallback roots —
  applies `originalHexOnMap` before the helper, and T6 adds an edge test
  (last column, last row, odd-column row 0) proving a hex the port's map
  holds but the original's test rejects is neither a destination nor a root.
  T6 keeps a single "`004dca30` order" test; if T5 already added one in
  `attack_ladder_test.cpp`, T6 moves it to `retreat_search_test.cpp` rather
  than duplicating it.
- **Decision 7 (flank-probe precondition).** The stand-in for the original's
  `local_4 == 1` (strict-stacking path failed, relaxed retry succeeded) is an
  APPROXIMATION and must be labelled so in the code comment and in WATCH
  S15-A1. T5's implementer first checks whether the port's path search can
  be run with strict stacking to compute the original condition directly; if
  it can at small cost, do that instead and report it as a plan deviation.
- **C6.** `canAttackHex` stays a terrain-free subset (WATCH S15-A2).
- **C7.** Night comes from `TurnController::isNight`, never
  `BattleModel::night`.

**Part B.** Decisions 1–7 and 9–16 are accepted. Decision 8 was reversed:
the withdrawing attacker's string 29 and supply −2 are in T7 (`d75f466`).
The spec's "six defender sites" means four wired sites (two are
second-exchange sites with no port pass), and the trapped branch ends with
outcome code 5, not 2.

**Part C.** Decisions 1–14 are accepted. The unported mid-resolution
leader-casualty prompt (`0x67`, and the 41–60 Yes/No) is added to T10's
new-issue drafts. The `spread.md` error about UNITTYPE `+0x48` (it holds the
BRANCH row index, written by `004a11e0`) is corrected in T8a's docs step.

**Cross-part notes added after the consistency revisions (binding).**

- **T4 fixture census — one named exception.** The kRangedMutual attacker
  rout test in `engine/tests/combat_morale_test.cpp` (~:1250-1320) is refused
  by T4's worthiness rung and is not in the T4 census. Give its attacker
  `stat9 = kGateReadyStat` only; stat7 and stat8 must stay 0, because the
  test relies on `retreatCheck`'s `stat7 < 2` floor to rout the attacker.
  In general, a fixture migration raises the smallest set of attacker stats
  that passes the new rung and must not change what the test is about.
- **Test-count chain.** T5 ends at 1388, T6 at 1402, T7 at 1408. Part C's
  absolute totals assumed 1407, so each is one higher: T8a 1417, T8b 1424,
  T8c 1426, T9a 1426, T9b 1435, T9c 1435. Each task's "previous tip + N" is
  the binding figure; absolute totals follow whatever the previous task
  actually landed.
- **T6 grind prediction.** "Byte-identical" was checked against the baseline
  logs (no routed unit at any half start). Re-check it against the T5-tip
  logs, since T5 is expected to change 2VICKS5.

**Rulings from the T3 reviews (2026-11-19, binding; they override task text).**

- **Drafting decision 2 is reversed.** A refusal whose feedback is a message
  (strings 40, 41, 42, 44, 39, 187) shows the **modal only**. It does not
  write the hint strip and plays no sound. The original's `00490330` message
  arms call `004b55a0`, which opens a dialog and never writes the message
  bar; the strip is one centred line 257 px wide and strings 40 and 187
  measure 719 and 809 px. "Behaviour changes" item 4 in Task 3 is read
  accordingly. T4 and T5 follow the same rule for every code they add.
- **T4.** Hoist the duplicated "Form Change" unit-type fixture
  (`ladderUnitTypes()` in `attack_ladder_test.cpp`, `makeUnlimberUnitTypes()`
  in `combat_dispatch_test.cpp`) into `combat_test_util.h` when extending
  `attack_ladder_test.cpp`.
- **T5 — options (pays planned WATCH S15-Q1 instead of recording it).**
  `AttackOptions` gains an `AttackEligibilityOptions eligibility` member;
  `finalizeAttack` sets it from `eligibilityOptionsForRules()`;
  `eligibilityOptionsOf` and the per-field copies are removed. Difficulty and
  Charge intent are added to `AttackEligibilityOptions` only.
- **T5 — `canAttackHex` and `checkAttackMpCost`** are hand-written parallel
  copies with no `src` caller. T5 reorders `canAttackHex`'s melee half in the
  same commit as the melee ladder. WATCH S15-A2 is sharpened: at T10, if
  either is still test-only, delete it and move its tests onto
  `attackEligibilityFrom`.
- **T5 — refusal funnel.** The cue takes its text from one rules helper (the
  empty-reason fallback and the non-empty test are each decided once);
  `kReasonThenNoSir` does not write the strip; `orders.cpp` uses
  `kPortGateFallbackText` instead of repeating the literal.
- **T5 — overflowing port-only strip texts.** The port-gate cue must not
  write a text wider than the strip: either skip `setMapHint` when the text
  is wider than the message bar or drop the strip write and keep No_sir plus
  the modal. Add a width assertion to the T5 screen test. Covers the 356 px
  fallback, the 281 px "attack has changed" text and the 610 px Charge supply
  text (whose gate T5 moves into the ladder as code 6).
- **T5 — grind log.** `attack_grind` appends the numeric refusal code to its
  "REJECTED:" line, since codes 10, 0xb and 0xc now carry no reason text and
  T5 expects 2VICKS5 to change.
- **T5 or WATCH — TURNTIME parsing.** `nightForRules()` re-parses TURNTIME on
  every call (about eight parses per human attack click). If T5 adds builder
  calls, cache night per half-turn; otherwise record WATCH S15-Q4.

**Rulings from the T4 quality review (2026-11-19, binding).**

- **T5, first step — fixture helpers.** Add two narrow helpers in
  `engine/tests/combat_test_util.h`, `passWorthiness(BattleUnit&)` (stat9)
  and `passDifficultyGate(BattleUnit&)` (stat7, stat8), each carrying its
  rationale once. Convert T4's 15 `stat9 = kGateReadyStat` sites to
  `passWorthiness` in the same pass and remove their per-site comments,
  keeping the note in `combat_morale_test.cpp` (~:1301) on why stat7/stat8
  stay 0. T5's own census then adds one-word calls. Tidy the
  `kGateReadyStat` comment (it states the same 1.44 twice).
- **T5 — `planCharge`.** Switch `planCharge`'s attack-number call
  (`orders.cpp` ~:890) to `calcAttackNumberAtHex(state, unit, targetHex,
  fromHex, …)` and delete the now-stale explanation above it.
- **T5 — strength unpack.** Hoist one `effectiveStrength(const BattleUnit&)`
  beside `sumTroopsInHex` in `combat.h` and use it in `attackWorthy` and
  `orders.cpp`; other copies (`battle_hud.cpp`, `fire_estimate.cpp`,
  `map_renderer.cpp`) become WATCH S15-Q5 unless T5 touches them.
- **T5 — fixtures.** Switch the local "Form Change" table at
  `combat_dispatch_test.cpp` (~:1451) to `formChangeUnitTypes()`.
- **T5 — comments.** `combat_eligibility.h` (~:55) and `combat.h` (~:970)
  describe the melee rung in the present tense with a "(T5)" tag; T5 makes
  them true and drops the tag.
- **T10.** Correct in place the `re/notes/combat.md` passages that still say
  the port applies `00464e50` only to indirect empty-hex targets (~:6527,
  :6530, :6583-6585), in addition to appending the close-out section.
