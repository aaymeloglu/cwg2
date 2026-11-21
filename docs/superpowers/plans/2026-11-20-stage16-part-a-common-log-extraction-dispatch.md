# CWG2 Stage 16 — Melee Resolution: Implementation Plan (Part A — common section, T2, T2a, T3, T4)

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Resolve a melee attack as the original's two melee wrappers do, `0048aba0` (ordinary) and `0048c510` (rear or surprise), closing #44, #46, #47 and the melee halves of #50 and #52. Part A builds the measuring instruments (T2), re-checks the Stage 8 W3 decrement fit against the owner's oracle (T2a), extracts melee resolution into its own translation unit without changing behaviour (T3), and ports the `00463840` dispatch with its surprise case and the order-time notices 20/21/48 (T4).

**Architecture:** T2 adds diagnostic `AttackResult` fields, a `MELEE|` combat-log line and a `GRIND-MELEE|` grind line after each melee line (every existing line unchanged), the pure `00463840` predicate as a diagnostic, and `--grind-charge`; it records the Stage 16 grind baseline. T2a adds tests only. T3 splits `FirePowerContext::isReturnFire` into `formula` and `scaleDownFlag`, moves the retreat declarations to `rules/retreat.h`, splits `resolveMoraleOutcome`, gives the relocation functions an explicit attacker hex and an int slot outcome, factors the per-shot steps both bodies share into `rules/attack_steps.{h,cpp}`, and moves the melee path of `resolveAttack` into `rules/melee_resolution.{h,cpp}` as `resolveMeleeAttack(MeleeContext&)`, parameterised by `MeleeWrapperSpec` — byte-identical on every grind. T4 replaces `checkRearAttack` with `classifyMeleeDispatch` (all three results), routes result 2 to the `0048c510` wrapper, and adds the order-time notice (rules predicate in the ladders, shell `NoticeBox` before resolution, ranged ladder included per owner ruling 5). Part B (T5–T8, written after T3 lands against the real extracted file) and Part C (T9 close-out) follow.

**Tech Stack:** C++20 (`engine/CMakeLists.txt:4`), CMake, Catch2 v3.7.1 / ctest, Python 3 RE validators, the original PE `gamefiles/WIN95/Cwg2.exe` and its decompilation (`re/export/decomp`), the shipped corpus (`iso/CWG2DATA`); SDL2 through sdl2-compat.

**This plan is in parts.**

| Part | File | Tasks |
|---|---|---|
| A (this file) | `docs/superpowers/plans/2026-11-20-stage16-part-a-common-log-extraction-dispatch.md` | COMMON section (every brief is cut from it), T2, T2a (replay design pending), T3, T4 |
| B | written after T3 lands | T5–T8 (exchange-1 fire, defender resolution, attacker outcome / relocation / capture / gate, exchange 2) |
| C | written with B | T9 close-out |

T0 (baseline) and T1 (notes-only pins) are done. Parts B and C reuse this file's COMMON section verbatim; where they need a name this part introduces, they use "Names this part introduces" and T3's "Interface handed to part B".

---

## Approval, inputs and evidence boundary

Read in full before any task:

- The approved spec, binding: `docs/superpowers/specs/2026-11-20-cwg2-stage16-melee-resolution-design.md` (on `stage16` at `88c4b9d`; amendment 1 included). Owner rulings 1–6 are binding; "Engineering decisions" 1–18 are the spec author's and stand unless the coordinator overrules them.
- T1 pins: `re/notes/combat.md` section "Stage 16 T1 pins — melee and ranged wrapper resolution (2026-11-20)" (lines 7617–8499 at `88c4b9d`; Q1–Q18, "Disagreements adjudicated", "Decision-affecting findings", "Open after T1"). **It governs over the four lane files.** `re/notes/orders.md` "Success-path notices (Stage 16 T1 pins, 2026-11-20; combat.md Q2)" (lines 3065–3077) holds the notice table. Every original-behaviour claim below cites its address and Q number from there.
- Wrong code comments to correct, by task: `re/export/stage16-evidence/t1/notes/wrong-code-comments.md` (15 rows, lines at `05f5f1e` = `88c4b9d` for the engine tree) and the spec table "Wrong code comments, by task".
- Raw evidence (gitignored, durable, read-only): `/Users/aaymeloglu/git/cwg2/re/export/stage16-evidence/` (`t1/A`, `t1/B`, `t1/V-melee`, `t1/V-ranged`, `t1/notes`, `oracle-fit/INDEX.md` — the oracle-fit researcher's output, which appeared just before this plan was committed and is not yet folded in; see Contradictions C7); decomp shards `/Users/aaymeloglu/git/cwg2/re/export/decomp/` (`00463840_combat_DrlCheckRearAttack.c`, `00490430_FUN_00490430.c`, `00491260_combat_DrlCanWeAttack.c`, `00483e50_FUN_00483e50.c`); resource strings `/Users/aaymeloglu/git/cwg2/re/export-resources/string_*.txt`; the owner's 2026-07-31 dumps `/Users/aaymeloglu/git/cwg2/re/extracted/dyntrace-oracle-w3/`.
- Baseline at `05f5f1e` (engine tree identical at `88c4b9d`): `/Users/aaymeloglu/git/cwg2/re/export/stage16-evidence/baseline/INDEX.md` and `commands.txt` — 1474 tests, the seven grinds, hashes.
- Model and house style: `docs/superpowers/plans/2026-11-18-stage15-part-a-common-and-attack-ladder.md` (its COMMON section and its "Coordinator rulings" are the precedent this plan follows); ledger `docs/superpowers/QUALITY-LEDGER.md`.

Line numbers in this plan are at `88c4b9d`. T3 moves code into new files; from T4 on, line numbers in `combat.cpp` are "the T3 tip's" and the plan names the function, which is the binding anchor. Measurements quoted as "measured at `88c4b9d`" were taken by the plan author in worktree `.claude/worktrees/stage16-plan-a` with a temporary, uncommitted probe (the `00463840` predicate printed per melee attack, and a Charge switch in the grind); the probe was reverted before this file was committed.

## COMMON — environment (every brief carries this section)

Every implementer and reviewer brief includes these lines verbatim:

> never delete files you didn't create; Andy's untracked files are inviolate.

> run builds and test suites in the FOREGROUND and wait — never background a run and idle.

> g_UnitDataTable[i].unk_0x4 + N is ABSOLUTE roster offset N+4 (stat7 = +0x74, stat8 = +0x78, stat9 = +0x7c).

> A fresh `cmake` configure fails on this Mac unless `export SDKROOT=/Library/Developer/CommandLineTools/SDKs/MacOSX26.5.sdk` is set first (the default SDK's libSystem.tbd is malformed). Export it in every shell that configures or builds.

- **Worktrees.** Each implementer and reviewer works in its OWN worktree under `/Users/aaymeloglu/git/cwg2/.claude/worktrees/<name>` with its own `engine/build` and its own network-fetched `_deps` (libsmacker, Catch2). Never symlink, copy or point CMake at another worktree's build or `_deps`. Never use `/private/tmp` for anything that must survive. Implementers branch from the current integrated tip of `stage16`; reviewers use a detached worktree at the reviewed commit:

```sh
git -C /Users/aaymeloglu/git/cwg2 worktree add -b stage16-t2 /Users/aaymeloglu/git/cwg2/.claude/worktrees/stage16-t2 stage16
git -C /Users/aaymeloglu/git/cwg2 worktree add --detach /Users/aaymeloglu/git/cwg2/.claude/worktrees/stage16-t2-spec <reviewed-commit>
```

  Use a fresh suffix if a path is occupied; never remove an existing worktree. In each new worktree create the untracked asset link (without it test 1137, the shipped `gamefiles/WIN95/aiprefs.txt` case, SKIPS — baseline INDEX "Deviation"):

```sh
ln -s /Users/aaymeloglu/git/cwg2/gamefiles gamefiles
```

  `iso` is not needed in the worktree (`CWG2_DATA` is absolute). Never `git add` the `gamefiles` link.
- **Game data.** `CWG2_DATA=/Users/aaymeloglu/git/cwg2/iso` (the iso directory, NOT `iso/CWG2DATA`; `engine/tests/corpus_util.h` appends the latter). No asset skip counts as a pass.
- **Commits.** Explicit-path `git add <paths>` only — never a glob, `-A` or `.`. Commit trailer: `Co-Authored-By: <the model that wrote it> <noreply@anthropic.com>` (for this session's Claude authors: `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`). Neutral commits and behaviour commits are separate commits (spec "Neutral commits versus behaviour commits"). No push, no issue filing, no PR until T9.
- **Stalls.** If an agent appears to idle waiting for a run, the coordinator reads that worktree's `engine/build/Testing/Temporary/LastTest.log` and the process status, then nudges it with the numbers.
- **No app launch** until Andy says he is ready. Andy owns the squash-merge and any play-test.

## COMMON — build, test and RE-check commands

From the task's worktree root, sequentially, in the foreground (the baseline's commands, `baseline/INDEX.md`):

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

Expected at baseline: build exit 0 with 0 warnings; the POST_BUILD discovery-count guard (`engine/cmake/CheckTestDiscoveryCount.cmake`) passes; **1474/1474** serial and parallel, 0 skipped; 1429732 assertions; LintAnnotations OK; CheckCoverage 2403/2403 and 33/33; Python 36 OK; `git diff --check` clean. Each task states its expected count as the previous tip plus the `TEST_CASE`s it adds minus those it removes; the "previous tip + N" figure is binding, the absolute total follows what the previous task actually landed. Hidden Catch2 tests (tag `[.]`) are not discovered by ctest and are not counted. Capture exit status as well as output; never let a pipe hide a failure (the `PIPESTATUS` echo above).

New tests use the tag `[stage16]` plus a lane tag (`[log]`, `[dispatch-reason]`, `[oracle]`, `[extraction]`, `[dispatch]`, `[notice]`, `[notice-screen]`); original-data tests also carry `[corpus]` and use `cwg2::test::corpusDataRoot()`. Register each new test `.cpp` in `add_executable(cwg2_tests ...)` (`engine/CMakeLists.txt:104`) and each new rules source in `add_library(cwg2_rules ...)` (`engine/CMakeLists.txt:38`). Focused runs (verify the filter matches cases before relying on it): `./engine/build/cwg2_tests '[stage16]'`, `'[stage16][log]'`, `'[stage16][extraction]'`, `'[stage16][dispatch]'`, `'[stage16][notice-screen]'`.

## COMMON — grind commands and attribution

### Variables

`W` is the task worktree, `T` the task id (`t2`, `t3`, …), `C` the commit under test:

```sh
W=/Users/aaymeloglu/git/cwg2/.claude/worktrees/stage16-$T
C=$(git -C $W rev-parse --short HEAD)
B=$W/engine/build/cwg2
D=/Users/aaymeloglu/git/cwg2/iso/CWG2DATA
O=/Users/aaymeloglu/git/cwg2/re/export/stage16-evidence/$T/grinds/$C
mkdir -p $O
```

### The seven T0 grinds (exactly the baseline's commands, `baseline/commands.txt`, parametrised)

```sh
$B --data $D --scenario HARDEE1 --grind-unit 2021 --grind-attacks 8 --grind-seed 1 > $O/HARDEE1-unit2021-seed1.stdout 2> $O/HARDEE1-unit2021-seed1.stderr; echo "exit=$?" > $O/HARDEE1-unit2021-seed1.exit
$B --data $D --scenario BULL1 --grind-unit 1000 --grind-attacks 5 --grind-seed 1 > $O/BULL1-unit1000-seed1.stdout 2> $O/BULL1-unit1000-seed1.stderr; echo "exit=$?" > $O/BULL1-unit1000-seed1.exit
$B --data $D --scenario 3VICKS2 --side 0 --ai-side 1 --ai-ticks 400 --combat-log $O/3VICKS2-ai1.log --screenshot $O/3VICKS2-ai1.ppm > $O/3VICKS2-ai1.stdout 2> $O/3VICKS2-ai1.stderr; echo "exit=$?" > $O/3VICKS2-ai1.exit
$B --data $D --scenario BULL1 --side 1 --ai-side 0 --ai-ticks 400 --combat-log $O/BULL1-ai0.log --screenshot $O/BULL1-ai0.ppm > $O/BULL1-ai0.stdout 2> $O/BULL1-ai0.stderr; echo "exit=$?" > $O/BULL1-ai0.exit
$B --data $D --scenario MALVER2 --side 0 --ai-side 1 --end-turn 1 --ai-ticks 400 --combat-log $O/MALVER2-ai1-end1.log --screenshot $O/MALVER2-ai1-end1.ppm > $O/MALVER2-ai1-end1.stdout 2> $O/MALVER2-ai1-end1.stderr; echo "exit=$?" > $O/MALVER2-ai1-end1.exit
$B --data $D --scenario WASH2 --side 0 --ai-side 1 --end-turn 1 --ai-ticks 400 --combat-log $O/WASH2-ai1-end1.log --screenshot $O/WASH2-ai1-end1.ppm > $O/WASH2-ai1-end1.stdout 2> $O/WASH2-ai1-end1.stderr; echo "exit=$?" > $O/WASH2-ai1-end1.exit
$B --data $D --scenario 2VICKS5 --side 1 --ai-side 0 --end-turn 1 --ai-ticks 400 --combat-log $O/2VICKS5-ai0-end1.log --screenshot $O/2VICKS5-ai0-end1.ppm > $O/2VICKS5-ai0-end1.stdout 2> $O/2VICKS5-ai0-end1.stderr; echo "exit=$?" > $O/2VICKS5-ai0-end1.exit
```

### The fourteen Stage 16 runs (added by T2; the spec's "Verification design" (b))

Seeded grinds (`--grind-charge` exists from T2 on):

```sh
g(){ n=$1; shift; $B --data $D "$@" > $O/$n.stdout 2> $O/$n.stderr; echo "exit=$?" > $O/$n.exit; }
g KENNES1-unit2012-att1013-seed1   --scenario KENNES1  --grind-unit 2012 --grind-attacker 1013 --grind-attacks 8 --grind-seed 1
g KENNES1-unit2013-att1013-seed1   --scenario KENNES1  --grind-unit 2013 --grind-attacker 1013 --grind-attacks 8 --grind-seed 1
g 2VICKS1-unit2012-att1016-seed1   --scenario 2VICKS1  --grind-unit 2012 --grind-attacker 1016 --grind-attacks 8 --grind-seed 1
g 2FRED1-unit2036-att1010-seed1    --scenario 2FRED1   --grind-unit 2036 --grind-attacker 1010 --grind-attacks 8 --grind-seed 1
g 3VICKS3H-unit1001-att2001-seed1  --scenario 3VICKS3H --grind-unit 1001 --grind-attacker 2001 --grind-attacks 8 --grind-seed 1
g ANTI5-unit2010-att1000-seed1     --scenario ANTI5    --grind-unit 2010 --grind-attacker 1000 --grind-attacks 8 --grind-seed 1
g HARDEE1-unit2021-seed1-charge    --scenario HARDEE1  --grind-unit 2021 --grind-attacks 8 --grind-seed 1 --grind-charge
g ANTI5-unit2010-att1000-seed1-charge --scenario ANTI5 --grind-unit 2010 --grind-attacker 1000 --grind-attacks 8 --grind-seed 1 --grind-charge
```

AI runs:

```sh
a(){ n=$1; shift; $B --data $D "$@" --combat-log $O/$n.log --screenshot $O/$n.ppm > $O/$n.stdout 2> $O/$n.stderr; echo "exit=$?" > $O/$n.exit; }
a 2VICKS2-ai0-end1 --scenario 2VICKS2 --side 1 --ai-side 0 --end-turn 1 --ai-ticks 400
a HARDEE2-ai0-end1 --scenario HARDEE2 --side 1 --ai-side 0 --end-turn 1 --ai-ticks 400
a VICKS1-ai1-end1  --scenario VICKS1  --side 0 --ai-side 1 --end-turn 1 --ai-ticks 400
a SHILOH1-ai0-end1 --scenario SHILOH1 --side 1 --ai-side 0 --end-turn 1 --ai-ticks 400
a MCDL1-ai1-end1   --scenario MCDL1   --side 0 --ai-side 1 --end-turn 1 --ai-ticks 400
a GETTY1-ai0-end1  --scenario GETTY1  --side 1 --ai-side 0 --end-turn 1 --ai-ticks 400
```

From T2 on, every task runs all **21** commands (7 + 14). T2 writes `commands.txt` with the 21 lines exactly as run and a driver script `grinds.sh` (both in the evidence directory, never committed).

### What each run contains at `88c4b9d` (measured; T2 confirms at its tip)

"Reason" is the full `00463840` predicate on the target cell's first occupant before the attack marks (T2's `reasonOriginal`); "n" the defender slots after `fixupDefenderSet`.

| Run | Melee lines | Wrapper today (`kind=`) | reasonOriginal per line | n | Charges | Attacks run / stop |
|---|---|---|---|---|---|---|
| HARDEE1 grind (1015 Vaughn's → 2021 Hall's, 6855 → 6856) | 3 | melee | 0, 0, 0 (class 1, formation 1) | 1 | 0 | 3/8, defender retreat |
| BULL1 grind | 0 (kShortNoReturn) | — | — | — | 0 | 5/5 |
| 3VICKS2-ai1, BULL1-ai0, MALVER2-ai1-end1, WASH2-ai1-end1 | 0 | — | — | — | 0 | as baseline |
| 2VICKS5-ai0-end1 | 7 | melee ×7 | all 0 (first occupants class 1 or artillery in formation 1) | 1,2,2,1,1,2,1 | 2 (atts 59 and 67) | as baseline |
| KENNES1 2012 (1013 Jackson's → 2012 Drury's Bn, 509 → 508) | 2 | melee | 2, 2 (class 7, formation 0, Range 10) | 1 | 0 | 2/8, defender retreat |
| KENNES1 2013 (1013 → 2013 King's Bde, 509 → 608) | 2 | melee | 2, 2 (class 1, formation 0, Range 0) | 1 | 0 | 2/8, defender retreat |
| 2VICKS1 (1016 Cockerell's → 3201, 3200 → 3201) | 3 | melee | 2, 2, 2 (first occupant battery 2009, class 7, formation 0, Range 8; second Woods' Bde class 1, formation 0) | 2 | 0 | 3/8, defender retreat |
| 2FRED1 (1010 13th MS → 1411, 1410 → 1411) | 3 | melee | 0, 0, 0 (first occupant A MD Arty class 7 **formation 1**; slot 0 after the sort 7th MA Reg class 1 formation 0) | 2 | 0 | 3/8, defender retreat |
| 3VICKS3H (2001 Leggett's → 4115, 4114 → 4115) | 3 | melee | 0, 0, 0 (class 1, formation 1; mate class 7, formation 1) | 2 | 0 | 3/8, defender retreat |
| ANTI5 (1000 Hampton's CavBde → 2010 Christian's, 3108 → 3208) | 4 | melee | 0 ×4 (class 1, formation 1) | 1 | 0 | 4/8, defender retreat |
| HARDEE1 `--grind-charge` | 5 | melee | 0 ×5 | 1 | 5 (rolls 0) | 5/8, defender retreat |
| ANTI5 `--grind-charge` | 7 | melee | 0 ×7 | 1 | 7 (rolls 0) | 7/8, defender retreat |
| 2VICKS2-ai0-end1 | 2 | melee | 2, 2 (hex 4315: battery class 7 formation 0 first, infantry class 1 formation 0 second) | 2 | 1 (att 19) | ATK 8 |
| HARDEE2-ai0-end1 | 2 | melee | 0, 0 | 1 | 0 | ATK 3 |
| VICKS1-ai1-end1 | 2 | melee | 0, 0 | 2 | 0 | ATK 2 |
| SHILOH1-ai0-end1 | 1 | melee | 2 (class 1, formation 0) | 1 | 1 | ATK 1 |
| MCDL1-ai1-end1 | 1 | melee | 0 | 1 | 1 | ATK 3 |
| GETTY1-ai0-end1 | 1 | melee | 0 (class 5 first occupant — never a surprise) | 1 | 1 | ATK 1 |

The six new AI runs hold 9 melee lines and 4 Charges, as the spec says. **Measured surprise lines (reasonOriginal 2): KENNES1 ×2 runs, 2VICKS1, 2VICKS2 (both lines, one a Charge) and SHILOH1 (its Charge line)** — the spec's T4 row names only the first two (Contradictions, C1).

### Comparison levels

- **Strict:** `cmp` (stderr after `sed "s#$O#OUT#"`; `.ppm` by `shasum -a 256`). Used for every artifact of a neutral task, and for every artifact a behaviour task predicts unchanged.
- **New-lines-only (T2 alone):** for an artifact T2 extends, `grep -v '^MELEE|' <log>` (logs) or `grep -v '^GRIND-MELEE|' <stdout>` (seeded grinds) must `cmp` equal to the base artifact. At `88c4b9d` this applies to the HARDEE1 grind stdout (3 new lines) and the 2VICKS5 log (7 new lines); every other T0 artifact is strict.

Compare against the **previous integrated tip** (the task's base), whose outputs the previous task recorded under `re/export/stage16-evidence/<prev>/grinds/<base>/`; for T2 the base for the seven T0 runs is `baseline/`, and the fourteen new runs have no base (T2 creates it).

### Attribution procedure (behaviour tasks)

Before running, the implementer writes the **prediction** into the task's `INDEX.md`: for every melee line of every run, the expected change of each field (from the logged `MELEE|`/`GRIND-MELEE|` inputs: reason, reasonOriginal, n, preFire, ao, exch, charge), and which later lines can shift only through the RNG stream. After running, every differing artifact gets a written explanation naming (a) the first differing line, (b) the rule change that causes it (task, address, Q number), and (c) proof — a temporary, **uncommitted** probe that prints the deciding value at base and head for that attack, reverted with `git checkout -- <file>` and rebuilt before the head outputs are re-confirmed. A line that differs only because the RNG stream moved is attributed by naming the first earlier line in the same run whose draw count changed. An unexplained difference blocks the task. Equality is never forced on intended behaviour.

### The HARDEE1 acceptance trajectory

`engine/tests/attack_grind_test.cpp:338` ("[corpus] Stage 8 W3 ACCEPTANCE: HARDEE1's Hall's Bde (2021) breaks in a HANDFUL of attacks", at most 10) must pass at every task. If it fails, the task reports the trajectory; nothing is tuned (spec "Effect on existing tests").

## COMMON — review flow and mutation procedure

- The coordinator coordinates only. Each task: a **fresh implementer** → a **spec-compliance review** of the exact committed head → a **quality review** of the same head. Fix rounds go back to the same author as **new commits** (never amend); both reviews re-run on the new head. Codex/GPT subagents are authorized ([model-policy]).
- **TDD.** Red step: the new tests fail on the intended assertion, never on compilation, a missing fixture or a filter typo. When a red step needs a declaration to compile, add it with a stub that returns the pre-change behaviour (recorded as the red build in the evidence log), then implement. A neutral task's characterization tests pass on the base by design; their red step is the mutant that each one kills (recorded before the move).
- **T-pins.** A task's T-pins are re-derived **from bytes** by its spec reviewer before code is reviewed, and the implementer pins them first (raw windows saved under the task's evidence directory). If a pin cannot be made, the spec's stated fallback applies and a port bound is recorded for T9.
- **Mutations.** For each mutant in the task's list: edit exactly one site, rebuild (confirm the edited object recompiled), run the **full suite** (`ctest -j8`), record the failing test names and the first failed assertion, restore with `git checkout -- <file>`, rebuild, rerun the full suite green. A mutant killed only by an unrelated gate does not count; the task's table names the test expected to kill each one. Record everything in `re/export/stage16-evidence/<T>/mutation-matrix.md`.
- **Evidence layout.** `re/export/stage16-evidence/<T>/`: `INDEX.md` (commands, exits, counts, assertion totals, grind comparison, prediction, attribution, mutation matrix pointer, file sizes, T-pin results), `commands.txt`, `grinds/<commit>/` (the 21 runs), `mutation-matrix.md`, `pins/` (raw windows for this task's T-pins), `probe/` (probe diffs and outputs). Reviewers write `re/export/stage16-evidence/<T>-spec/REVIEW.md` and `<T>-quality/REVIEW.md`. Evidence is never committed; anything a later reader needs goes to `re/notes`.
- **Size check.** Each task ends by recording `wc -l` for every touched file on ledger watch: `engine/src/rules/combat.cpp` (2267 at `88c4b9d`; S11-4: must not grow net over the stage, T3 must shrink it), `engine/src/rules/combat.h` (1410), `engine/src/shell/screens/battle_screen.cpp` (2303), `engine/src/shell/screens/battle_screen_attack.cpp` (376), `engine/src/shell/screens/battle_screen_input.cpp` (413), `engine/src/shell/screens/battle_hud.cpp` (1175), plus the files the task creates.
- **Dense byte-citation comments are policy.** Every ported rule carries its address(es) and Q number in a comment at the code site; a comment the T1 pins contradict is corrected or deleted by the task that touches it (spec table "Wrong code comments, by task").
- **Definition of done (every task).** (1) Every step's checkbox ticked; (2) build 0 warnings, full suite serial and parallel at the stated count, 0 skipped, RE checks and `git diff --check` clean; (3) every grind compared at the stated level, behaviour tasks with a written prediction made before the run and every difference attributed; (4) every mutant killed by its named test; (5) T-pins pinned (or fallback + bound recorded); (6) sizes recorded and within budget; (7) evidence `INDEX.md` complete; (8) commits as listed, explicit paths; (9) spec review and quality review both pass on the final head.

## COMMON — quality-ledger obligations for this stage

Re-read `docs/superpowers/QUALITY-LEDGER.md` at dispatch and quote each matching row's **full** trigger cell in the brief (ledger rule 1). The cells below are summarised; the brief quotes them verbatim.

| Row | Files | Trigger (summary) | Tasks |
|---|---|---|---|
| S11-4 | `combat.cpp`, `battle_screen.cpp`, `battle_hud.cpp` (watch) | size watch; Stage 15 close-out re-measure combat.cpp 2265 | T3 shrinks `combat.cpp`; T4 records `battle_screen*.cpp`; T9 re-measures |
| S15-B7 | `combat.h` (retreat declarations) | "Split `rules/retreat.h` out at the next public retreat addition or when the morale enums move." | **T3 pays it** (T3 adds `resolveDefenderSlotOutcome` and `collapseRoutedUnit` publicly) |
| S15-D34 | `battle_state.h` (`removalsPendingThisAttack`), `retreat.cpp` (`WrapperPath`), `leader_replacement.cpp` (`removedFromRoster`), `save_file.cpp` (`validateSaveState`) | "Trigger: the next touch of the chain's signatures or of `resolveMoraleOutcome`." | **T3 pays it** (T3 splits `resolveMoraleOutcome`) — commit T3e |
| S15-D33 | `combat.h` includes | move `CombatOutcomeKind`, `IndirectShot`, `AttackEligibilityOptions`/`ChargeIntent` to a leaf header "when any of the three is next touched" | T3 (not triggered unless T3 edits those includes; T3's plan does not) |
| S11-1 | `calcAttackNumber` | no 3rd trailing defaulted parameter | T3/T4 watch: neither edits `calcAttackNumber` |
| S8-7 | `retreatCheck`, `predictBreakOutcome` | 3rd ratio caller extracts the helper | not in part A (T5 pays it) |
| S15-B3 | `retreat.cpp`, `resolveAttack` | rout collapse inside the forward loop | T3 keeps it verbatim (comment moves with the code); T5/T6 pay the melee half |
| S15-B14 | `resolveAttack` flat supply | the flat −1's position | T3 rewrites the comment (spec wrong-comment row `combat.cpp:2030-2035`: the ranged sentence reworded with Q11's text); the melee half is T5's |
| S15-B1 | `retreat.cpp` (`chooseAttackerRelocation`) | step 3's −1 result | T3 keeps it (signature change only); T7 extends to melee |
| S15-Q7 | Charge spellings | "Unify at the next Charge touch." | T2 adds `GrindRequest::charge` (a grind input, not a new Charge spelling in rules); not triggered |
| S10-5 | `battle_screen.{h,cpp}` modal fold | a new modal goes through the fold and gets a pixel render test | T4 (the order notice reuses `ModalKind::kTurn`'s `NoticeBox`; a render test is still required — project rule "modals get render tests") |
| S14-4 | `battle_screen_test.cpp` local `countIndex` lambdas | switch to the shared helper at the next touch of either test case | only if T4 edits those cases (its plan does not) |
| S9-2 | save format | six points per field | not triggered (no save field in part A) |

## COMMON — file-structure map (part A)

| File | Status | Tasks | Responsibility |
|---|---|---|---|
| `engine/src/rules/combat.h` | modify | T2 (`MeleeDispatchReason`, `meleeDispatchReasonFor`, `AttackResult` fields), T3 (`FirePowerFormula`, `FirePowerContext` split, `scaleDownFlagFor`; retreat declarations out), T4 (`classifyMeleeDispatch` replaces `checkRearAttack`) | |
| `engine/src/rules/combat.cpp` | modify | T2 (fields filled; predicate), T3 (`firePowerCore` gate; melee path out; shot steps out; epilogue reads `result.attackerSlotOutcome`), T4 (dispatch) | must shrink in T3; must not grow net over the stage |
| `engine/src/rules/retreat.h` | **new** (T3) | T3, T4 | the retreat/relocation declarations moved from `combat.h:980-1118`, `resolveDefenderSlotOutcome`, `collapseRoutedUnit`; T4 `hexFacingDirection` |
| `engine/src/rules/retreat.cpp` | modify | T3 (split, signatures, D34), T4 (`hexFacingDirection` public) | |
| `engine/src/rules/attack_steps.h`, `attack_steps.cpp` | **new** (T3) | T3 (part B reuses) | `AttackStepInputs`, `fireShot`, `applyRoleDecrement`, `resolveDefenderMorale` |
| `engine/src/rules/melee_resolution.h`, `melee_resolution.cpp` | **new** (T3) | T3, T4; part B | `MeleeWrapperSpec`, `meleeWrapperSpecFor`, `MeleeContext`, `resolveMeleeAttack` |
| `engine/src/rules/combat_eligibility.h`, `.cpp` | modify | T4 | `LadderKind`, `LadderNotice`, `orderLadderNotice` |
| `engine/src/rules/attack_plan.h`, `.cpp` | modify | T4 | `AttackPlan::ladderNotice`, set by `planAttack` |
| `engine/src/rules/presentation.h`, `.cpp` | modify | T4 | notice texts 20/21/48 and titles 382/385; `kRearAttack` comment (wrong-comment row) |
| `engine/src/rules/leader_replacement.{h,cpp}`, `battle_state.h`, `shell/save_file.cpp` | modify | T3e | S15-D34 |
| `engine/src/shell/combat_log.{h,cpp}` | modify | T2 | `meleeLogFields`, the `MELEE|` line |
| `engine/src/shell/attack_grind.{h,cpp}` | modify | T2 | `GrindRequest` (fold), `GRIND-MELEE|` line, Charge |
| `engine/src/main.cpp` | modify | T2 | `--grind-charge` |
| `engine/src/shell/screens/battle_screen_input.h`, `battle_screen_attack.cpp` | modify | T4 | `PendingOrderNotice`, `proceedWithPlan`, `finishIndirect`, `resolvePendingOrderNotice` |
| `engine/src/shell/screens/battle_screen.h`, `.cpp`, `battle_screen_test_api.h` | modify | T4 | `ModalQueuePurpose::kOrderNotice`, `onTurnModalDismissed(ctx)`, `dispatchAttackOutcome` |
| `engine/tests/melee_log_test.cpp` | **new** (T2) | T2 | log, grind and predicate tests |
| `engine/tests/melee_oracle_test.cpp`, `engine/tests/melee_oracle_fixture.h` | **new** (T2a) | T2a; T5–T7 enable the replay | oracle fixture, feasibility test, pending replay test |
| `engine/tests/melee_extraction_test.cpp` | **new** (T3) | T3 | characterization tests and new-surface tests |
| `engine/tests/melee_dispatch_test.cpp` | **new** (T4) | T4 | dispatch and notice predicate |
| `engine/tests/order_notice_screen_test.cpp` | **new** (T4) | T4 | shell notice, AI seat, render |
| existing tests named per task | modify | T2–T4 | only the sites each task names |

## Names this part introduces (binding across tasks and parts)

| Name | Kind | Introduced | Home |
|---|---|---|---|
| `MeleeDispatchReason { kOrdinary = 0, kRear = 1, kSurprise = 2 }` | `00463840`'s return value; the log's `reason` | T2 | `combat.h` |
| `meleeDispatchReasonFor(const BattleUnit& occupant, int dir, const SpreadTable& unitTypes)` | `00463840` steps 2, 4, 5, 6 for one occupant, no marking | T2 | `combat.h`/`combat.cpp` |
| `AttackResult::{meleeReason, meleeReasonOriginal, defenderPreFireOutcome, attackerSlotOutcome, captured, attackerFinalHexId, exchanges, defenderSupplyCost, defenderCount}` | result fields | T2 | `combat.h` |
| `meleeLogFields(const AttackResult&)` | the shared `MELEE|`/`GRIND-MELEE|` field formatter | T2 | `combat_log.h` |
| `GrindRequest {int defenderRosterId; std::optional<int> attackerRosterId; int attacks; uint32_t seed; bool charge;}` | `runAttackGrind`'s run parameters (fold) | T2 | `attack_grind.h` |
| `FirePowerFormula { kForward, kHandToHand }`, `FirePowerContext::{formula, scaleDownFlag}`, `scaleDownFlagFor(int overallAttackerRange, bool defenderShot, bool rearForwardShot)` | F/H selector, F arg 4 / H arg 3 | T3 | `combat.h` |
| `rules/retreat.h` | the retreat declarations | T3 | |
| `DefenderSlotResolution`, `resolveDefenderSlotOutcome(...)`, `collapseRoutedUnit(BattleUnit&)` | `resolveMoraleOutcome`'s resolver half; the rout store | T3 | `retreat.h` |
| `chooseAttackerRelocation(state, attackerIdx, attackerHex, defenderHex, …)`, `relocateBrokenAttacker(state, attackerIdx, int slotOutcome, attackerHex, defenderHex, …)` | `00498990` | T3 (signatures) | `retreat.h` |
| `AttackStepInputs`, `ShotResult`, `fireShot`, `applyRoleDecrement`, `resolveDefenderMorale` | per-shot steps shared by both bodies | T3 | `attack_steps.h` |
| `MeleeWrapperSpec`, `kOrdinaryMeleeWrapper`, `kRearMeleeWrapper`, `meleeWrapperSpecFor(CombatDispatch)`, `MeleeContext`, `resolveMeleeAttack(MeleeContext&)` | the melee sequence | T3 | `melee_resolution.h` |
| `classifyMeleeDispatch(state, attackerIdx, targetHexId, unitTypes, weapons, bool mark)` | `00463840` with marking; replaces `checkRearAttack` | T4 | `combat.h` |
| `hexFacingDirection(int originHex, int awayHex, const ScenarioMap&)` | `00434230` (was retreat.cpp's file-local `retreatFacingDirection`) | T4 | `retreat.h` |
| `LadderKind { kRanged, kMelee }`, `LadderNotice {int titleId; int bodyId;}`, `orderLadderNotice(...)` | the ladders' success-path notice (`490817`, `4915be`) | T4 | `combat_eligibility.h` |
| `AttackPlan::ladderNotice` | `std::optional<LadderNotice>` | T4 | `attack_plan.h` |
| `PendingOrderNotice`, `BattleScreenInput::resolvePendingOrderNotice()`, `ModalQueuePurpose::kOrderNotice` | the notice shown before resolution | T4 | shell |

---

## Task 2: Neutral log and grind extension, new grinds and the Stage 16 baseline

**Dispatch gate:** `stage16` at `88c4b9d` (or the coordinator's integrated tip). Branch `stage16-t2`.
**Files:** modify `engine/src/rules/combat.h` (after `checkRearAttack` :290: the enum and predicate; `AttackResult` :1145-1329: the new block before `};` :1329), `engine/src/rules/combat.cpp` (after `checkRearAttack` :249: the predicate; `resolveAttack` :1589-1605, :1619, :1660, :1831, :2263: the fields), `engine/src/rules/presentation.h` (after `CombatDispatch` :37-42: `isMeleeDispatch`), `engine/src/shell/combat_log.h` (after `outcomeKindStr` :61), `engine/src/shell/combat_log.cpp` (`logAttack` :77-110), `engine/src/shell/attack_grind.h` (:15-86), `engine/src/shell/attack_grind.cpp` (:83-119, :192-239), `engine/src/main.cpp` (:301-310 area, :831-834), `engine/tests/attack_grind_test.cpp` (the seven call sites :150, :183, :216, :255, :283, :322, :373), `engine/CMakeLists.txt` (:104); create `engine/tests/melee_log_test.cpp`.
**Ledger:** none paid. S15-Q7 not triggered (a grind input, not a rules Charge spelling).
**Contract:** no behaviour change. Every T0 artifact is byte-identical (strict), except the HARDEE1 grind stdout and the 2VICKS5 log, which are identical after removing the new lines (new-lines-only). Test count **1474 + 9 = 1483**.

### Exact line formats (binding; later predictions cite these fields)

```
MELEE|t<turn>h<half>|reason=<R>|reasonOriginal=<R0>|preFire=d0:<P0>,d1:<P1>|ao=<A>|exch=<E>|captured=<C>|attHex=<H0>-><H1>|defSupply=<S>|n=<N>|charge=<K>
GRIND-MELEE|i=<i>|reason=<R>|reasonOriginal=<R0>|preFire=d0:<P0>,d1:<P1>|ao=<A>|exch=<E>|captured=<C>|attHex=<H0>-><H1>|defSupply=<S>|n=<N>|charge=<K>
```

| Field | Source (`AttackResult`) | Value at T2 | Who changes it |
|---|---|---|---|
| `R` | `meleeReason` (int) | 1 when today's `checkRearAttack` hit, else 0 | T4: `classifyMeleeDispatch` (0/1/2) |
| `R0` | `meleeReasonOriginal` | full `00463840` predicate on the first occupant, before marking | stays diagnostic (equals `R` from T4 on) |
| `P0`, `P1` | `defenderPreFireOutcome[0/1]` | `-` (−1) | T5 head commit (`00464330`); `-` stays for an empty slot |
| `A` | `attackerSlotOutcome` | `predictBreakOutcome`'s value (0/1/2) at today's early call (`combat.cpp:1655`) | T5 (seed + ratchet at the wrapper's time), T7 (final value incl. the quirk) |
| `E` | `exchanges` | 2 when today's `secondExchangeFires` (`:1829`) is true, else 1 | T7 (1), T8 (2 for a held Charge on an occupied hex) |
| `C` | `captured` | 0 | T7 |
| `H0`→`H1` | `attackerHexIdAtStart` → `attackerFinalHexId` | equal | T7 (capture, relocation) |
| `S` | `defenderSupplyCost` | 0 | T5 |
| `N` | `defenderCount` | defender slots after `fixupDefenderSet` (`0x519e78`) | — |
| `K` | `charged` | 1 when the Charge applied | — |

The `MELEE|` line follows its `ATK|` line immediately (before any `BRK|`); it is written only for `kMelee`/`kRearAttack`. The `GRIND-MELEE|` line follows its `GRIND|` line immediately, only for a melee dispatch, never after a `REJECTED` line. Fields `n` and `charge` are appended after the spec's example (DRAFTING DECISION 1). The `# grind-unit` header gains ` charge=1` only when `--grind-charge` is given (so every existing header is unchanged).

### Step 1: Record the base

- [ ] In the T2 worktree, before any edit: build, full suite serial and parallel (expect 1474/1474), and run the **seven** T0 commands with `T=t2` into `re/export/stage16-evidence/t2/grinds/<base>/`. `cmp` each against `baseline/` (stderr after the path substitution); all must match. Also run the fourteen new commands except the two `--grind-charge` lines (the flag does not exist yet) into the same directory; these are the pre-T2 reference for the new runs (no `GRIND-MELEE` lines yet).

### Step 2: Failing tests (`engine/tests/melee_log_test.cpp`, new)

Fixture helper first, in `engine/tests/combat_test_util.h` (used by T2, T3 and T4): `inline void standInLine(BattleUnit& u) { u.formation = 1; }` with the comment "formation 1 (line): not a surprise target (00463840 4639b1). A fixture about an ordinary melee uses it on its defender, so T4's surprise case does not change what the test is about." Every T2/T3 test below that resolves an ordinary melee calls `standInLine` on its defender(s) (T2 tests 5, 8 and 9; the grind fixture's defender); only the tests about the predicate or a surprise (T2 tests 1–4) leave a defender in formation 0. Fixtures: reuse `combat_test_util.h`'s `makeUnitTypes()` (class column rows 9001 class 1 …), `makeWeapons()` (501 melee Range 0, 505 Range 5), `makeUniformMap/TileInfo/TerrFx/TransFx`, and `rules_test_util.h`'s `makeSet/makeUnit`; add one local `unitTypesWithClasses()` table built with `parseSpreadTable` holding one row per class 1..12 (columns `class`, `Stack`) so the predicate test can iterate classes. The grind tests reuse `attack_grind_test.cpp`'s `buildGrindModel`/`Fixture` shape (copy the two helpers into an anonymous namespace here, or hoist them to `combat_test_util.h` if the quality reviewer asks — DRAFTING DECISION 2).

1. `TEST_CASE("meleeDispatchReasonFor: classes 1, 2, 7, 8, 9 and 10 in formation 0 with outcome code 0 are a surprise; every other class is ordinary", "[stage16][dispatch-reason]")` — for each class 1..12 (`DYNAMIC_SECTION`): occupant formation 0, outcome 0, no attacked-from byte, `dir = 2`; expects `kSurprise` for {1, 2, 7, 8, 9, 10} and `kOrdinary` for {3, 4, 5, 6, 11, 12} (`4639ca..4639e6`; Q2 step 5).
2. `TEST_CASE("meleeDispatchReasonFor: formation 1 or a non-zero outcome code is ordinary even for infantry", "[stage16][dispatch-reason]")` — class 1 occupant: formation 1 → `kOrdinary`; formation 0 with outcome codes 1, 2, 5, 37 → `kOrdinary`; formation 0 outcome 0 → `kSurprise` (control) (`4639b1`, `4639c1`).
3. `TEST_CASE("meleeDispatchReasonFor: the opposite attacked-from byte gives rear and beats surprise; the same-side byte and a negative dir do not", "[stage16][dispatch-reason]")` — `dir = 2`: `attackedFromDir[5] = true` on a surprise-qualifying occupant → `kRear` (`4638b2`, precedence `46398e`); `attackedFromDir[2] = true` only → `kSurprise`; `dir = -1` with `attackedFromDir` all true → `kSurprise` (the rear test is skipped).
4. `TEST_CASE("resolveAttack: meleeReasonOriginal is the first occupant's 00463840 value before marking, while meleeReason keeps today's 0/1", "[stage16][dispatch-reason]")` — (a) a lone infantry defender in formation 0: `meleeReasonOriginal == kSurprise`, `meleeReason == kOrdinary`, `dispatch == kMelee`; (b) a two-unit target hex whose cell lists an artillery unit (Stack 2, class 7) in formation 1 first and infantry in formation 0 second (the 2FRED1 1411 shape): `meleeReasonOriginal == kOrdinary`, `defenderCount == 2`, `defenderIdx` is the infantry (slot 0 after the sort); (c) the opposite byte pre-set on the first occupant: `meleeReason == kRear`, `meleeReasonOriginal == kRear`, `dispatch == kRearAttack`; (d) a ranged attack (`weapon 505`): `meleeReason` and `meleeReasonOriginal` stay `kOrdinary` (default) and `exchanges == 0`.
5. `TEST_CASE("resolveAttack fills the Stage 16 melee result fields with today's values", "[stage16][log]")` — ordinary melee with the attacker in formation 1 and a standing defender: `attackerSlotOutcome == static_cast<int>(predictBreakOutcome(<pre-attack copy of state>, attacker, defender, …, false))`; `exchanges == 2`; `captured == false`; `attackerFinalHexId == state.units[att].hexId` after the attack and `== result.attackerHexIdAtStart`; `defenderSupplyCost == 0`; `defenderPreFireOutcome == {-1, -1}`; `defenderCount == 1`. The same fixture with `opts.charge = true` and a defender that stands: `exchanges == 1` (today's `chargeStandFastSkip`, `:1826`), `charged == true`.
6. `TEST_CASE("CombatLog writes one MELEE line right after a melee ATK line, field for field", "[stage16][log]")` — `CombatLog::open` on a temp file; `logAttack` with a hand-built `AttackResult` (`dispatch = kRearAttack`, `meleeReason = kSurprise`, `meleeReasonOriginal = kSurprise`, `defenderPreFireOutcome = {2, -1}`, `attackerSlotOutcome = 1`, `exchanges = 1`, `captured = true`, `attackerHexIdAtStart = 3108`, `attackerFinalHexId = 3208`, `defenderSupplyCost = 1`, `defenderCount = 1`, `charged = true`, `defenderOutcomeKind = kRetreat`); asserts the file's lines are exactly `[header, ATK…, "MELEE|t3h1|reason=2|reasonOriginal=2|preFire=d0:2,d1:-|ao=1|exch=1|captured=1|attHex=3108->3208|defSupply=1|n=1|charge=1", BRK…]` (the ATK and BRK lines checked by prefix only).
7. `TEST_CASE("CombatLog's ATK line keeps its Stage 15 text, and short or ranged attacks get no MELEE line", "[stage16][log]")` — a fixed `AttackResult` (`kRangedMutual`, casualties 4/17, fp −1/+0, morale +3/−2, supply 1, leaders 0/1, outcomes none/retreat, stat9 70/55, labels "A"/"B", turn 2 half 0) logs exactly `ATK|t2h0|att=0(A) def=1(B)|kind=rangedMutual|cas=att:4/def:17|fp=att:-1/def:0|morale=att:+3/def:-2|supply=1|leaders=att:0/def:1|out=att:none/def:retreat|stat9=att:70/def:55` followed by one `BRK|` line and no `MELEE|` line; the same with `kShortNoReturn` — no `MELEE|` line. (The literal is the pre-T2 format; write it from today's `logAttack` before editing it, then keep it.)
8. `TEST_CASE("runAttackGrind prints one GRIND-MELEE line after each melee GRIND line and none for a ranged grind", "[stage16][log]")` — the synthetic melee grind (two class-1 units adjacent, defender 50000 men so it never breaks, 3 attacks): `lines` alternate `GRIND|i=k|…` / `GRIND-MELEE|i=k|reason=0|reasonOriginal=…|…|charge=0` for k = 1..3, then `GRIND-SUMMARY`; the existing ranged synthetic grind (weapon 505) has no `GRIND-MELEE|` line; neither header ends with ` charge=1`; and the melee grind's first `GRIND|` line equals a literal captured from today's `runAttackGrind` before T2's edits (the `GRIND|` format pinned like test 7 pins `ATK|`).
9. `TEST_CASE("--grind-charge reaches resolveAttack as a Charge", "[stage16][log]")` — `GrindRequest{.defenderRosterId = 38, .attackerRosterId = 9, .attacks = 2, .seed = 1, .charge = true}` on the melee fixture: header ends with ` charge=1`; every `GRIND-MELEE|` line ends with `|charge=1` and, while the defender stands, has `exch=1`; the same request with `.charge = false` gives `exch=2` and `charge=0`.

Red: tests 1–4 fail to compile without the declarations — add `MeleeDispatchReason`, `meleeDispatchReasonFor` (stub returning `kOrdinary`) and the result fields first (record the red build), then they fail on their assertions; 5–9 fail on their assertions.

### Step 3: Implementation — rules

- [ ] `presentation.h`, after `enum class CombatDispatch {…};` (:37-42):

```cpp
// The two wrappers 0048aba0 / 0048c510 (Stage 16): the dispatches resolveMeleeAttack owns.
inline bool isMeleeDispatch(CombatDispatch d) {
    return d == CombatDispatch::kMelee || d == CombatDispatch::kRearAttack;
}
```

- [ ] `combat.h`, after the `checkRearAttack` declaration (:290):

```cpp
// 00463840's return value (combat.md "Stage 16 T1 pins" Q2): 0 runs 0048aba0's own body;
// 1 (rear) and 2 (surprise) both run 0048c510 (48ac87 -> 48ac97). Also the log's `reason`.
enum class MeleeDispatchReason { kOrdinary = 0, kRear = 1, kSurprise = 2 };

// 00463840 for ONE target occupant, without its marking (step 3, 4638f3..463963). `dir` is
// 00434230(target hex, attack-from hex) (463892); a negative `dir` (the port's "not adjacent")
// skips the rear test. Rear: byte [occ + 0xa4 + opp(dir)] != 0 (4638b2), tested before any
// marking and taking precedence (46398e). Else surprise when formation +0xb0 == 0 (4639b1),
// outcome code +0xac == 0 (4639c1) and UNITTYPE class in {1, 2, 7, 8, 9, 10} (4639ca..4639e6);
// else ordinary (4639f5). No RNG, no state.
MeleeDispatchReason meleeDispatchReasonFor(const BattleUnit& occupant, int dir, const SpreadTable& unitTypes);
```

- [ ] `combat.cpp`, after `checkRearAttack` (:249):

```cpp
MeleeDispatchReason meleeDispatchReasonFor(const BattleUnit& occupant, int dir, const SpreadTable& unitTypes) {
    if (dir >= 0 && occupant.attackedFromDir[size_t(oppositeHexDirection(dir))]) return MeleeDispatchReason::kRear;
    if (occupant.formation != 0 || occupant.outcomeCode != 0) return MeleeDispatchReason::kOrdinary;
    switch (unitClassOf(occupant, unitTypes)) {
        case 1: case 2: case 7: case 8: case 9: case 10: return MeleeDispatchReason::kSurprise;
        default: return MeleeDispatchReason::kOrdinary;
    }
}
```

- [ ] `combat.h`, `AttackResult`, a new block immediately before the closing `};` (:1329):

```cpp
    // ---- Stage 16 melee diagnostics (spec "Verification design" (a); filled for kMelee /
    // kRearAttack only, defaults otherwise -- except defenderCount, set for every dispatch). Logged by CombatLog's MELEE| line and the grind's
    // GRIND-MELEE| line (shell/combat_log.h meleeLogFields).
    // 00463840 as dispatched (T2: kRear iff rearAttack; T4: all three values).
    MeleeDispatchReason meleeReason = MeleeDispatchReason::kOrdinary;
    // Diagnostic: the full predicate on the cell's first occupant before the attack marks.
    MeleeDispatchReason meleeReasonOriginal = MeleeDispatchReason::kOrdinary;
    // 00464330's pre-fire outcome per defender slot (0x519e40 + 4i); -1 = not computed / empty.
    std::array<int, 2> defenderPreFireOutcome{-1, -1};
    // The attacker's slot outcome (0x519e48). T2: predictBreakOutcome's value at the early call.
    int attackerSlotOutcome = 0;
    bool captured = false;          // B10 row 2 (T7)
    int attackerFinalHexId = -1;    // the attacker's hex when resolveAttack returns
    int exchanges = 0;              // 1 or 2 for melee (T2: 2 when the old decrement re-roll ran)
    int defenderSupplyCost = 0;     // sum of the defenders' -1s (T5)
    int defenderCount = 0;          // defender slots after fixupDefenderSet (0x519e78); every dispatch
```

  Add `#include <array>` to `combat.h` if not already included.
- [ ] `combat.cpp`, `resolveAttack`:
  - Immediately before `result.rearAttack = checkRearAttack(…)` (:1590):

```cpp
    // Stage 16 T2 diagnostic: 00463840 on the cell's FIRST occupant (48ac73 reads [hexrec+0],
    // before CR 1's slot sort), evaluated before checkRearAttack marks (test-before-mark, Q2).
    MeleeDispatchReason reasonOriginal = MeleeDispatchReason::kOrdinary;
    if (const std::vector<int>& occupants = state.unitsAt(resolveHexId); !occupants.empty()) {
        const auto [fromCol, fromRow] = hexColRow(attackerHexAtStart);
        const auto [toCol, toRow] = hexColRow(resolveHexId);
        reasonOriginal = meleeDispatchReasonFor(state.units[size_t(occupants[0])],
                                                hexDirection(toCol, toRow, fromCol, fromRow), unitTypes);
    }
```

  - After the dispatch block (:1605):

```cpp
    if (isMeleeDispatch(result.dispatch)) {
        result.meleeReason = result.rearAttack ? MeleeDispatchReason::kRear : MeleeDispatchReason::kOrdinary;
        result.meleeReasonOriginal = reasonOriginal;
    }
```

  - After `fixupDefenderSet` (:1619): `result.defenderCount = int(defenders.size());`
  - After the `earlyPredictedOutcome` block (:1660): `if (isMeleeDispatch(result.dispatch)) result.attackerSlotOutcome = static_cast<int>(earlyPredictedOutcome);`
  - After `secondExchangeFires` (:1831): `if (isMeleeDispatch(result.dispatch)) result.exchanges = secondExchangeFires ? 2 : 1;`
  - Immediately before `result.ok = true;` (:2263): `if (isMeleeDispatch(result.dispatch)) result.attackerFinalHexId = attacker.hexId;`

  No other line of `resolveAttack` changes in T2 (the repeated `dispatch == kMelee || dispatch == kRearAttack` conditions are T3's to fold).

### Step 4: Implementation — shell and CLI

- [ ] `combat_log.h`, after `outcomeKindStr` (:61):

```cpp
// The Stage 16 melee diagnostics shared by CombatLog's MELEE| line and the grind's
// GRIND-MELEE| line: "reason=R|reasonOriginal=R0|preFire=d0:P0,d1:P1|ao=A|exch=E|captured=C|
// attHex=H0->H1|defSupply=S|n=N|charge=K" (P is "-" for -1). Plan part A, T2 "Exact line formats".
std::string meleeLogFields(const AttackResult& result);
```

- [ ] `combat_log.cpp`: define it after `outcomeKindStr`:

```cpp
std::string meleeLogFields(const AttackResult& r) {
    const auto slot = [](int v) { return v < 0 ? std::string("-") : std::to_string(v); };
    return "reason=" + std::to_string(static_cast<int>(r.meleeReason)) +
           "|reasonOriginal=" + std::to_string(static_cast<int>(r.meleeReasonOriginal)) +
           "|preFire=d0:" + slot(r.defenderPreFireOutcome[0]) + ",d1:" + slot(r.defenderPreFireOutcome[1]) +
           "|ao=" + std::to_string(r.attackerSlotOutcome) + "|exch=" + std::to_string(r.exchanges) +
           "|captured=" + (r.captured ? "1" : "0") + "|attHex=" + std::to_string(r.attackerHexIdAtStart) +
           "->" + std::to_string(r.attackerFinalHexId) + "|defSupply=" + std::to_string(r.defenderSupplyCost) +
           "|n=" + std::to_string(r.defenderCount) + "|charge=" + (r.charged ? "1" : "0");
}
```

  and in `logAttack`, immediately after the `ATK|` `writeLine(…)` (:95):

```cpp
    if (isMeleeDispatch(result.dispatch)) writeLine("MELEE|" + stamp + "|" + meleeLogFields(result));
```

  Extend the `logAttack` header comment (`combat_log.h` :79-87): "One ATK line, then (melee dispatches only) one MELEE line, then 0-2 BRK lines".
- [ ] `attack_grind.h`: replace the four trailing run parameters with the fold:

```cpp
// The run parameters (Stage 16 T2 fold of the former trailing defenderRosterId /
// attackerRosterId / attacks / seed, adding `charge`).
struct GrindRequest {
    int defenderRosterId = 0;
    std::optional<int> attackerRosterId;  // nullopt: the nearest living enemy
    int attacks = 1;
    uint32_t seed = 1;
    // --grind-charge: every attack is a Charge (AttackOptions::charge, chargeRolls 0, so the
    // unit-zero price is 0); the supply bypass covers the melee ladder's rung 8.
    bool charge = false;
};
GrindRunResult runAttackGrind(BattleModel model, const SpreadTable& unitTypes, const SpreadTable& weapons,
                              const TerrFxTable& terrFx, const TransFxTable& transFx, const TileInfoTable& tileInfo,
                              const GrindRequest& request);
```

  and add to the header comment: "After each GRIND| line of a melee dispatch, one GRIND-MELEE| line (meleeLogFields)."
- [ ] `attack_grind.cpp`: the definition takes `request`; replace each use of `defenderRosterId`, `attackerRosterId`, `attacks`, `seed` by `request.<field>`; the header line (:116-119) appends `+ (request.charge ? " charge=1" : "")` at its end; after `grindOpts.eligibility.charge = ChargeIntent::kNone;` (:196) add

```cpp
        grindOpts.charge = request.charge;  // resolveAttack derives ChargeIntent::kAccepted from it
        grindOpts.chargeRolls = 0;
```

  and immediately after the `GRIND|` `push_back` (:225-239):

```cpp
        if (isMeleeDispatch(result.dispatch))
            out.lines.push_back("GRIND-MELEE|i=" + std::to_string(i) + "|" + meleeLogFields(result));
```

- [ ] `main.cpp`: after `resolveGrindSeedArg` (:304-310) add the flag's comment block (`// --grind-charge (Stage 16 T2): …`, same text as `GrindRequest::charge`); at :831-834 build the request:

```cpp
            const GrindRequest request{*grindUnitId, resolveGrindAttackerArg(argc, argv),
                                       resolveGrindAttacksArg(argc, argv), resolveGrindSeedArg(argc, argv),
                                       hasFlag(argc, argv, "--grind-charge")};
            const GrindRunResult gr = runAttackGrind(std::move(*pendingBattle), unitTypes, weapons, terrFx,
                                                     transFx, tileInfo, request);
```

  (`hasFlag` is defined at :390, before `main`.)
- [ ] `attack_grind_test.cpp`: the seven call sites become `runAttackGrind(…, tileInfo, GrindRequest{.defenderRosterId = X, .attackerRosterId = Y, .attacks = N, .seed = S})` with each site's existing literals (no other edit).
- [ ] `engine/CMakeLists.txt:104`: add `tests/melee_log_test.cpp`.

### Step 5: Green

- [ ] Build 0 warnings; full suite serial and parallel **1483/1483**, 0 skipped; RE checks; `git diff --check`.

### Step 6: Grinds and the Stage 16 baseline

- [ ] Run all **21** commands for the head into `re/export/stage16-evidence/t2/grinds/<head>/`.
- [ ] Seven T0 runs: strict against Step 1's base for 3VICKS2-ai1, BULL1-ai0, MALVER2-ai1-end1, WASH2-ai1-end1, BULL1 grind (each byte-identical); new-lines-only for the HARDEE1 grind stdout (`grep -v '^GRIND-MELEE|'`) and the 2VICKS5 log (`grep -v '^MELEE|'`). Their `.ppm`, `.stderr` (after substitution) and `.exit` are strict.
- [ ] Twelve non-Charge new runs: the same comparison against Step 1's pre-T2 reference of the same run (new-lines-only for stdout/log, strict for everything else).
- [ ] Count check against the table "What each run contains" (COMMON): per run, the number of `GRIND-MELEE|` / `MELEE|` lines, their `reasonOriginal`, `n` and `charge` values, and the `CHARGE|` count. Expected `exch`: 2 on every non-Charge melee line; on a Charge line 1 while the defender stood (outcome none) and 2 on the line where it retreated (today's `chargeStandFastSkip`). Expected `attHex`: H0 = H1 on every line (HARDEE1 6855, KENNES1 509, 2VICKS1 3200, 2FRED1 1410, 3VICKS3H 4114, ANTI5 3108). Any mismatch with the table is a finding for the coordinator before T2 closes (the table was measured with a probe, not with T2's code).
- [ ] Write `re/export/stage16-evidence/t2/INDEX.md` as **the Stage 16 baseline index**: per run, sha256 of the stdout/log, melee line count, `kind=` per melee line, `reason`/`reasonOriginal`/`n`/`ao`/`exch`/`charge` per melee line (a table per run), the `CHARGE|` count, attacks run and the stop reason; and `commands.txt` (21 lines) plus `grinds.sh`. From T3 on, "the base" for every run is the previous task's `grinds/<commit>/`.

### Step 7: Mutations (full suite each)

| Mutant | Expected killer |
|---|---|
| `meleeDispatchReasonFor`: drop `case 7:` | test 1 (class 7 section) |
| `meleeDispatchReasonFor`: `occupant.formation != 0` → `occupant.formation == 1` | test 2 only if a formation value other than 0/1 exists in the fixture; otherwise record as equivalent on the port's formation domain (BattleUnit::formation is 0 or 1 — say which) |
| `meleeDispatchReasonFor`: surprise test before the rear test | test 3 |
| `resolveAttack`: compute `reasonOriginal` after `checkRearAttack` instead of before | equivalent (marking writes `dir`, the test reads `opp(dir)`); record as equivalent with that reason |
| `resolveAttack`: `reasonOriginal` from `defenders[0]` (after the sort) instead of `occupants[0]` | test 4 (b) |
| `logAttack`: `MELEE` line written for every dispatch | test 7 |
| `meleeLogFields`: `preFire` prints `-1` instead of `-` | test 6 |
| `attack_grind.cpp`: `grindOpts.charge = false` | test 9 |
| `attack_grind.cpp`: `GRIND-MELEE` pushed before the `GRIND|` line | test 8 |

### Step 8: Size check and commit

Budget: `combat.h` ≤ 1440 (1410 + ~28), `combat.cpp` ≤ 2300 (2267 + ~30; T3 removes far more), `combat_log.cpp` ≤ 165, `attack_grind.cpp` ≤ 320, `main.cpp` ≤ 1222, `melee_log_test.cpp` ≤ 420. Record actuals.

Two commits (both neutral):

```sh
git add engine/src/rules/combat.h engine/src/rules/combat.cpp engine/src/rules/presentation.h \
  engine/tests/melee_log_test.cpp engine/tests/combat_test_util.h engine/CMakeLists.txt
git commit   # "Stage 16 T2: melee diagnostics in AttackResult and the 00463840 predicate (neutral)"
git add engine/src/shell/combat_log.h engine/src/shell/combat_log.cpp engine/src/shell/attack_grind.h \
  engine/src/shell/attack_grind.cpp engine/src/main.cpp engine/tests/attack_grind_test.cpp engine/tests/melee_log_test.cpp
git commit   # "Stage 16 T2: MELEE| and GRIND-MELEE| lines, GrindRequest and --grind-charge (neutral)"
```

(The first commit carries tests 1–5; the second adds 6–9 to the same file. Each commit builds and passes on its own: 1479 after the first, 1483 after the second.)

### Reviewer checklists

**Spec reviewer (bytes to re-derive):** `00463840` steps 2, 4, 5, 6 from `t1/A/raw-463840.txt` or a fresh disassembly (`4638b2`, `46398e`, `4639b1`, `4639c1`, `4639ca..4639e6`, `4639e8`, `4639f5`), in particular the class set {1, 2, 7, 8, 9, 10} and that the formation test is `== 0`; `48ac73` (the dispatch unit is the cell's first occupant, read before CR 1's sort). Confirm every field in "Exact line formats" carries today's value as stated, and that no existing line changed (re-run the comparison levels).
**Quality reviewer:** one formatter shared by both lines (no second copy of the field list); `isMeleeDispatch` used in all new code; the `GrindRequest` fold leaves no positional four-tuple anywhere; the predicate has no state parameter; the test helpers are not a third copy of `buildGrindModel` without a reason (DRAFTING DECISION 2).

---

## Task 2a: Stage 8 W3 decrement re-check against the oracle (tests and notes only)

**Status: replay-test design PENDING the oracle-fit result.** A researcher recomputed the captured attacks a2–a5 from exact dump values; its `/Users/aaymeloglu/git/cwg2/re/export/stage16-evidence/oracle-fit/INDEX.md` appeared as this plan was committed and is not folded in. The coordinator amends Steps 3–4 from it before T2a dispatches; two of its findings already conflict with the spec's replay design (Contradictions C7). Steps 1–3 and 6–8 are as the spec defines them and do not depend on that result.

**Dispatch gate:** T2 merged into `stage16`; `oracle-fit/INDEX.md` exists and the coordinator has amended this section. Branch `stage16-t2a`.
**Files:** create `engine/tests/melee_oracle_fixture.h` (literal fixture), `engine/tests/melee_oracle_test.cpp`; modify `engine/CMakeLists.txt` (:104); append to `re/notes/combat.md` a section "Stage 16 T2a — per-exchange decrement call sites and the oracle re-check".
**Contract:** no engine source changes. Grinds byte-identical (strict, all 21). Test count **T2 tip + 1** (the feasibility test; the replay test is hidden, `[.]`, until T5–T7 enable it).

### Step 1: Pins (implementer first; the spec reviewer re-derives)

- [ ] Re-derive from bytes the decrement package's per-exchange call sites in both wrappers — which unit, which kind (3 defender / 4 attacker), which casualty fraction, in what order — i.e. the decrement rows of the spec's B3 tables: `0048aba0` `48ae31..48af5e` (defenders' volley: `004674e0`/`00467640` on A0 per defender shot), `48afaf..48b001` (`00466870`/`00466730(D, 3)` per defender), `48b0ff..48b267` (attacker's volley: hot-lead on D[i]), `48b2c6..48b2fe` (`00466870`/`00466730(A0, 4)`); `0048c510` `48c879..48c9ce`, `48ca2d..48ca65`, `48cab4..48cbe1`, `48cc32..48cc7f`. Save the windows under `re/export/stage16-evidence/t2a/pins/`.
- [ ] Confirm the Stage 8 constants at `004674e0` (health: N = round(3 × pct)), `00467640` (org: N = round(1.5 × pct)), `00466870`/`00466730` (N = |round(TERRFX column × 0.5)| + day-phase boost when N > 0), `00466b80` (N trials at p, floor 1) against `re/notes/combat.md` "Stage 8 W3 — the per-attack org/health decrement package" and `combat.cpp:88-147`.
- [ ] From the dumps' `meta.json` (or the lldb command logs): the capture session's difficulty (p) and HARDEE1's day phase (the boost), and whether any turn boundary or other order lies between consecutive dumps (a march between dumps adds `0045df00`/`0045e100` fatigue; the spec already excludes a2's attacker for this reason).

### Step 2: The literal fixture (`engine/tests/melee_oracle_fixture.h`)

- [ ] Extract from the gitignored dumps (`re/extracted/dyntrace-oracle-w3/*.roster.bin`, `*.combo.bin`; V-ranged's `w3-roster-extract.txt` and `oracle-fit/` scripts show the offsets) a checked-in literal table: for every unit taking part in a2–a5 and its hex mates, at each dump, `men`, stat7–stat11, `supply`, `formation`, `dugIn`, hex, `outcomeCode`, leader index and the six attacked-from bytes; plus each dump's combo slots (`0x519e30..0x519e8c`, Q1 layout). One `struct OracleUnitRow { int dump; int rosterId; … };` array and one `struct OracleComboRow`, each row commented with its dump file name. The script that produced it is kept in `re/export/stage16-evidence/t2a/` (not committed); the header says so.

### Step 3: Feasibility test (passes at T2a)

- [ ] `TEST_CASE("[corpus] Stage 16 T2a: every oracle stat delta of a2-a5 fits one melee exchange", "[stage16][oracle][corpus]")` — on the HARDEE1 corpus map, for each attack and each side: from the observed men loss, compute the casualty fraction s and, with the port's own helpers (the same arithmetic as `applyTerrainStatDamage`/`applyHotLeadStatDamage`, exposed through a small test-only computation of N, not a reimplementation of the formula), each side's per-exchange N for org and health (terrain pair at the unit's own dump hex, hot-lead pair from s, boost per Step 1). Assert every observed stat7/stat8 drop ≤ one exchange's N (a2's attacker excluded: unported march fatigue). A comment records the two-exchange alternative's expected totals and the spec's drafting numbers (a2–a5 defender org 42 / health 71 observed vs ≈38/76 one-exchange expectation at p = 0.65). **If this test fails with the exact dumped stats, T2a stops and reports to the coordinator; nothing is tuned** (spec risk 7).

### Step 4: Replay test — PENDING the oracle-fit result

Design as the spec states it (item 4), to be made concrete by the coordinator's amendment:

- `TEST_CASE("[corpus] Stage 16 T2a replay: a2-a5 reproduce the dumps under the faithful sequence", "[.][stage16][oracle-replay][corpus]")` — hidden until enabled. For each of a2–a5: build the state from the previous dump (fixture rows), place the attacker on its attack hex, run `resolveAttack` with a scripted roll source — the existing `cwg2::rules_test::ScriptedRng` (`engine/tests/combat_test_util.h:33`, the one recording scripted `Rng`; the test asserts `calls.size()` equals the script length, so a draw-count mismatch fails instead of silently repeating the last value) — whose firepower, stat and leader draws are solved so the men losses and the stat deltas equal the dumps, in the B3 / "RNG draw order" sequence. Assert for both sides: men, supply, stat7/stat8 (a2's attacker excluded), outcome code, hex — including a5's defender 6959 → 6958 and attacker 6859 → 6959.
- Enabled by T5–T7: T7's commit that deletes `secondExchangeFires` must leave it green (spec "Task T2a" item 4; T7 acceptance). Each enabling task removes `[.]` only when its part of the sequence is in.
- **PENDING items for the amendment:** the solved roll script per attack (from `oracle-fit/`), whether every dump is reproducible (if no roll script reproduces a dump under the faithful sequence, T2a stops and reports), the draw count per attack the script must cover, and which T5–T7 sub-step enables which attack.

### Step 5: Notes

- [ ] Append to `re/notes/combat.md` "Stage 16 T2a — per-exchange decrement call sites and the oracle re-check": the per-exchange call-site table from Step 1 (both wrappers, with addresses), the confirmed constants, p and boost for the capture session, the feasibility numbers per attack and side, and a pointer marking the Stage 8 W3 "Validation against the owner's 5-attack oracle" two-exchange decomposition as superseded (Q7 "Oracle check").

### Step 6: Green, grinds, mutation

- [ ] Full suite serial and parallel: T2 tip + 1, 0 skipped. The hidden replay test is run explicitly once (`./engine/build/cwg2_tests '[oracle-replay]'`) and its expected red is recorded (it cannot pass before T5–T7).
- [ ] All 21 grinds strict-identical to T2's.
- [ ] Mutant: in the feasibility test's N computation, use `TerrainDamageClass::kAttack` for the defender (wrong TERRFX column) — the test must fail on at least one defender row (proves the assertion reads the right column); record.

### Step 7: Commit

```sh
git add engine/tests/melee_oracle_fixture.h engine/tests/melee_oracle_test.cpp engine/CMakeLists.txt re/notes/combat.md
git commit   # "Stage 16 T2a: oracle fixture, one-exchange feasibility test, pending replay test (tests and notes only)"
```

### Reviewer checklists

**Spec reviewer:** re-derive Step 1's call-site table from bytes (both wrappers) and the five constants; check every fixture row against the dumps by re-running the extraction script; check p and the boost against `meta.json`.
**Quality reviewer:** the fixture is data only (no logic); the N computation reuses the port's helpers rather than restating the formula; the replay uses `rules_test::ScriptedRng` (no second scripted-RNG helper — grep `class .*Rng` in `engine/tests`).

---

## Task 3: Neutral extraction of melee resolution (`rules/melee_resolution.{h,cpp}`) and the neutral splits

**Dispatch gate:** T2a merged into `stage16`. Branch `stage16-t3`.
**Files:** create `engine/src/rules/retreat.h`, `engine/src/rules/attack_steps.h`, `engine/src/rules/attack_steps.cpp`, `engine/src/rules/melee_resolution.h`, `engine/src/rules/melee_resolution.cpp`, `engine/tests/melee_extraction_test.cpp`; modify `engine/src/rules/combat.h` (:313-350 `FirePowerContext`; :980-1118 out; :1378-1384 left for T7), `engine/src/rules/combat.cpp` (`firePowerCore` :267-574; `retreatCheck`/`predictBreakOutcome` contexts :1357, :1403; `hexFirePowerAgainst` :1318; `resolveAttack` :1496-2265), `engine/src/rules/retreat.cpp`, `engine/src/rules/leader_replacement.{h,cpp}`, `engine/src/rules/battle_state.h` (:206), `engine/src/shell/save_file.cpp` (:327), `engine/src/rules/attack_plan.cpp` and every `src`/`tests` file that uses a moved retreat declaration (add `#include "rules/retreat.h"`), the `FirePowerContext` test sites (census below), `engine/tests/{retreat_search_test,retreat_admission_test,leader_replacement_test,save_file_test,combat_morale_test}.cpp` (D34 and signature sites), `engine/CMakeLists.txt` (:38, :104).
**Ledger:** S15-B7 **paid**; S15-D34 **paid** (commit T3e); S11-4 (combat.cpp shrinks; record); S15-B3/S15-B14/S15-B1 carried verbatim. Wrong-comment rows owned by T3 (spec table): `combat.cpp:1833-1837`, `:1897-1911`, `:1940-1945`, `:1963-1969` — all four sit in the return-fire block and are corrected in the copy that stays with the ranged path.
**Contract:** byte-identical. Every one of the 21 grinds strict-identical to T2a's tip; every existing test unchanged in meaning (the `FirePowerContext` sites migrate mechanically, census below). Test count **T2a tip + 9 − 1 = T2a tip + 8**.

### The port today (what moves)

`resolveAttack` runs one interleaved body for all four wrappers. Every dispatch-conditional site, and which side keeps it after T3:

| Line(s) at `88c4b9d` | What | After T3 |
|---|---|---|
| :1496-1638 | ladder, formation prep, undo clear, dug-in clear, `checkRearAttack`, dispatch, Charge price, `fixupDefenderSet`, firepower snapshots | **shared prologue** (stays in `resolveAttack`) |
| :1640-1660 | `earlyPredictedOutcome = predictBreakOutcome(…, dispatch == kRearAttack)` (melee only) | `resolveMeleeAttack` (stores `result.attackerSlotOutcome`, coverRearState from the spec) |
| :1667 | `twoDefenderStack` (kRangedMutual only) | ranged body |
| :1674 | `defenderCasualtiesByIdx` | prologue-owned vector, passed by reference to both bodies |
| :1681-1682, :1858-1859 | primary-defender / return-fire severities kept for exchange 2 (melee only) | `resolveMeleeAttack` |
| :1684-1702 | `applyDecrement` lambda | `applyRoleDecrement` in `attack_steps.cpp` (both bodies) |
| :1704-1710 | `forwardIndirectMultiplier` | prologue (passed to both; 1.0 for every shipped melee) |
| :1711-1803 | forward per-defender loop: fp (`:1716` context: `result.rearAttack`, `twoDefenderStack`, `coverRearState = dispatch == kRearAttack`), severity, casualties (`:1725` leader roll `result.rearAttack`), leader tallies, defender decrement, refresh, morale (`:1785-1788`, `coverRearState = dispatch == kRearAttack`), primary fields | **both bodies**, each a short loop over `fireShot` / `tallyLeaderCasualty` / `applyRoleDecrement` / `refreshUnitMorale` / `resolveDefenderMorale` (melee: `scaleDownFlag` and `coverRearState` from the spec, leader rear bonus from `spec.coverRearState`; ranged: `twoDefenderStack`, `scaleDownFlag` false) |
| :1805-1831 | `chargeStandFastSkip`, `secondExchangeFires` (melee only) | `resolveMeleeAttack` (comment verbatim; T7 deletes it with the code) |
| :1833-1871 | return-fire wrapper gate and reach (`:1851` `attackerRange != 1`) | reach test → `returnShotInReach` in `attack_steps.cpp`; ranged body gates on `kRangedMutual`, melee on a living primary defender |
| :1875-1981 | return shot (`:1915-1923` H for melee, F mode 0 for ranged; `:1952-1955` attacker hot-lead melee only; `:1971-1972` refresh; `:1979-1980` destroy) | both bodies via `fireShot`; melee adds the hot-lead; the four wrong comments are corrected in the ranged copy |
| :1983-1991 | attacker terrain decrement (all dispatches) | both bodies (`applyRoleDecrement`) |
| :1993-2015 | exchange-2 decrement re-rolls (melee only) | `resolveMeleeAttack` (verbatim; T7 deletes) |
| :2017-2028 | `0048e740` attacker morale (kRangedMutual only) | ranged body |
| :2030-2040 | flat −1 (all dispatches) | both bodies (ranged: comment rewritten with Q11's wording as S15-B14; melee: verbatim, T5 rewrites) |
| :2041-2047 | `relocateBrokenAttacker` (ranged only) | ranged body, new signature, the rout collapse moved to the caller |
| :2049-2128 | fired, moved, MP, Charge debit (melee family) | **shared epilogue** (`isMeleeDispatch`) |
| :2129-2165 | CR 0x18 (`dispatch == kMelee && earlyPredictedOutcome == kRout`) | epilogue, reads `result.attackerSlotOutcome == 2` (T7 deletes, T8 re-adds inside exchange 2) |
| :2166-2260 | firepower deltas, aggregate (`:2200` melee escalate-only input from `earlyPredictedOutcome`) | epilogue, reads `result.attackerSlotOutcome` |
| :2262-2264 | pending removals clear, ok | epilogue (T3e replaces the clear with the context's lifetime) |

The ranged and short exchange becomes a file-local `resolveFireExchange(…)` in `combat.cpp`; the melee exchange becomes `resolveMeleeAttack(MeleeContext&)` in `melee_resolution.cpp`. The CR 0x18 site stays in the epilogue because it must follow the Charge's `units[0].historyStat += chargeRolls` credit (`:2127`) for byte identity when the attacker is `units[0]`.

### Survivors at the base (measured at `88c4b9d`, full suite, plan author)

Mutating today's melee path shows which behaviours no test pins — the move would be unprotected there. Measured with `ctest -j8` on a clean build, one site at a time:

| # | Mutant at `88c4b9d` | Killed by today |
|---|---|---|
| M1 | `:1716` forward context `result.rearAttack` → `false` (rear melee loses the forward scale-down) | **none** |
| M2 | `:1718` forward `coverRearState` → `false` | `combat_dispatch_test.cpp:1034` "resolveAttack: cavalry melee forward uses the opponent's prepared cover, while rear forward uses natural" |
| M3 | `:1725` forward leader roll `result.rearAttack` → `false` | **none** |
| M4 | `:1830` `secondExchangeFires` never | `charge_test.cpp` "…AttackOptions.charge skips melee's second exchange…" and "…charge on a rear-attack dispatch ALSO debits/credits AND skips the second exchange…" (ctest 1300, 1303) |
| M5 | `:2163` CR 0x18 never | the two CR 0x18 tests (ctest 980, 981) |
| M6 | `:1659` predictor `coverRearState` → `false` | **none** |
| M7 | `:1916` melee return shot uses F | `combat_dispatch_test.cpp:1074` "resolveAttack: melee defender's HandtoHand return uses natural cover even when dug in" |
| M8 | `:1788` defender morale `coverRearState` → `false` | **none** |
| M9 | `:1953` melee attacker hot-lead never | **none** |

(The ctest numbers are this build's discovery indices; the implementer records names.) T3's first commit adds characterization tests for M1, M3, M6, M8 and M9 so that every row has a killer before anything moves. M3 and M6/M8 pin behaviour T5 may change (the leader-roll rear argument is a T5 T-pin); the tests say so in a comment and T5 rewrites them with the pin.

### Step 1 (commit T3a): characterization tests — `engine/tests/melee_extraction_test.cpp` (new)

Fixtures: `combat_test_util.h` tables (`makeUnitTypes` 9001 class 1, 9005 class 5; `makeWeapons` 501 Range 0), a uniform map, attacker in formation 1 (no reform draws), **every defender `standInLine` (formation 1)** so the ordinary runs stay `kMelee` after T4, both sides healthy, `StdRng` with a fixed seed unless noted. "Rear" = the defender's `attackedFromDir[opp(dir)]` pre-set so `checkRearAttack` returns true. Each test's comment names the mutant it kills and the original address.

1. `TEST_CASE("resolveAttack: a rear melee's forward shot takes the scale-down, an ordinary melee's does not (0048c510 48c7cd F arg 4 = 1; 0048aba0 48b053 = 0)", "[stage16][extraction]")` — class-1 attacker vs class-1 defender, same seed. Expected casualties are computed in the test from a copy of the pre-attack state: `attackFirePowerTotal(copy, att, def, …, StdRng(seed), <context with the scale-down on / off>)` → `attackSeverity(copy, def, att, fp, …, true)` → `applyCasualtySeverity` on the copy. Asserts `ordinary.defenderCasualties == expected(off)`, `rear.defenderCasualties == expected(on)`, and `expected(on) < expected(off)`. Kills M1.
2. `TEST_CASE("resolveAttack: a rear melee rolls the defender leader's casualty with the rear bonus (interim; T5 T-pin on 00462a60's fifth argument)", "[stage16][extraction]")` — defender with a leader; `ScriptedRng` whose firepower draw is fixed and whose leader-roll draw sits in the band that `rollLeaderCasualty`'s `+0.05` (`leader_replacement.cpp:335`) moves across; asserts the rear run records the leader casualty (`leadersCasualty == 1`) and the ordinary run does not (`== 0`). Kills M3.
3. `TEST_CASE("resolveAttack: the melee predictor uses the wrapper's cover rear state (00464760 with DAT_004ee810)", "[stage16][extraction]")` — a dug-in defender on a hex whose TERRFX Prepared and Natural cover differ, chosen so that `predictBreakOutcome(pre, att, def, …, true) != predictBreakOutcome(pre, att, def, …, false)` (the test REQUIREs that the fixture separates them); asserts `rear.attackerSlotOutcome == static_cast<int>(predictBreakOutcome(pre, …, true))` (the T2 field). Kills M6.
4. `TEST_CASE("resolveAttack: a rear melee's defender morale check uses the cover rear state", "[stage16][extraction]")` — a dug-in defender whose post-fire `retreatCheck` margin is crossed only when Prepared cover is excluded. Separation proof (one method): on a copy of the pre-attack state, apply the forward shot by hand in `resolveAttack`'s order — `attackFirePowerTotal` with `StdRng(seed)` and the rear context, `attackSeverity`, `applyCasualtySeverity`, `applyTerrainStatDamage(kDefend)`, `applyHotLeadStatDamage`, `refreshUnitMorale` — then REQUIRE `retreatCheck(copy, def, att, …, true) == kRetreat` and `retreatCheck(copy, def, att, …, false) == kStandFast`. Then assert the real rear run's `defenderOutcomeKind == kRetreat`. Kills M8.
5. `TEST_CASE("resolveAttack: a melee attacker takes the hot-lead pair from the return shot, twice with today's exchange-2 re-roll", "[stage16][extraction]")` — `ScriptedRng` with every stat-roll draw at 0 (each trial succeeds at any p > 0) after the two firepower draws; asserts the attacker's stat8 drop equals `2 × N_terrain_health(kind 4) + 2 × N_hotlead_health(return severity)` (today's two passes, `:1952-1955`, `:2011-2014`), with N computed from the fixture's TERRFX and `applyHotLeadStatDamage`'s formula (comment shows the arithmetic). Kills M9; T7 rewrites the factor to 1.

- [ ] Run each test green on the base; then apply M1, M3, M6, M8, M9 one at a time (full suite) and record that the new test kills each. Commit T3a (tests only):

```sh
git add engine/tests/melee_extraction_test.cpp engine/CMakeLists.txt
git commit   # "Stage 16 T3a: characterization tests for the melee path before the extraction (neutral)"
```

### Step 2 (commit T3b): split `FirePowerContext::isReturnFire` into `formula` and `scaleDownFlag`

- [ ] `combat.h` :337-350 becomes:

```cpp
// 004654d0 ("F", the forward formula) or 00465830 ("H", HandtoHand): H has no long-range/9
// discount, reads WEAPON "HandtoHand" not "Power", scales an out-of-supply shooter by 1/6
// instead of zeroing it, and fixes cover mode 1 (0046585c..60). Stage 12 matrix.
enum class FirePowerFormula { kForward, kHandToHand };

struct FirePowerContext {
    FirePowerFormula formula = FirePowerFormula::kForward;
    // F's fourth / H's third argument: the scale-down block (004654d0:51-59, 00465830:40-47):
    // x0.1 for a Range > 1 shooter, x1/3 for class 1 or 2. A literal per call site in the original.
    bool scaleDownFlag = false;
    bool twoDefenderStack = false;
    StackTargetChoice stackChoice = StackTargetChoice::kNone;
    FirePowerCoverMode coverMode = FirePowerCoverMode::kNaturalForMelee;
    // DAT_004ee810 lasts for the whole rear-attack resolution, including return shots.
    bool coverRearState = false;
    // 0048e740:136-155 (indirectFireMultiplier, indirect_fire.h): set only on the FORWARD shot
    // of an indirect attack; the return-fire context keeps 1.0 (#11 out of scope).
    double indirectFireMultiplier = 1.0;
};

// The rule the port's call sites used before Stage 16 to derive the scale-down flag (the
// Wave 5 Task R census, combat.cpp firePowerCore): set iff the OVERALL attacking unit's weapon
// Range is 0 and the shot is a defender's return shot or a rear-attack forward shot. Kept for
// the ranged/short body and the tests; part B's melee volleys pass the B3 table's literal.
inline bool scaleDownFlagFor(int overallAttackerRange, bool defenderShot, bool rearForwardShot) {
    return overallAttackerRange == 0 && (defenderShot || rearForwardShot);
}
```

  Rewrite the `isReturnFire` paragraph of the comment block above it (:313-322) to name `formula` (same facts).
- [ ] `combat.cpp` `firePowerCore`: delete `const bool rearAttack = context.rearAttack;` and replace `const bool isReturnFire = context.isReturnFire;` by `const bool handToHand = context.formula == FirePowerFormula::kHandToHand;`; rename every `isReturnFire` read in the function to `handToHand` (:284, :316, :372, :405, :504, :519); replace the gate (:494-499) by

```cpp
    if (context.scaleDownFlag) {
        if (attackerWeaponRange > 1) firePowerD *= 0.1;
        if (attackerClass == 1 || attackerClass == 2) firePowerD *= (1.0 / 3.0);
    }
```

  and shorten the gate's comment (:428-493) to: the twelve-site census stays (it is the evidence for the literals), followed by "The flag is now the caller's (FirePowerContext::scaleDownFlag); scaleDownFlagFor is the census rule." The `overallAttackerRange` local and its comment go (it was read only by the gate).
- [ ] Caller census — every site that sets `rearAttack` or `isReturnFire`, by name or by position (grep `FirePowerContext\{|isReturnFire|\.rearAttack =|context\.rearAttack` over `engine/src engine/tests`; sites that construct `FirePowerContext{}` or set only other fields by name are unchanged). Use designated initializers everywhere.

| # | Site | Today | After T3b |
|---|---|---|---|
| 1 | `combat.cpp:1716` (forward, moves in T3d) | `FirePowerContext{result.rearAttack, false, twoDefenderStack, choice, kNaturalForMelee, dispatch == kRearAttack, forwardIndirectMultiplier}` | `{.formula = kForward, .scaleDownFlag = scaleDownFlagFor(attackerRange, false, result.rearAttack), .twoDefenderStack = twoDefenderStack, .stackChoice = choice, .coverMode = kNaturalForMelee, .coverRearState = dispatch == kRearAttack, .indirectFireMultiplier = forwardIndirectMultiplier}` with `attackerRange` = the attacker's weapon Range read once before the loop |
| 2 | `combat.cpp:1919` (return, moves in T3d) | `FirePowerContext{false, useReturnFireFormula, false, kNone, useReturnFireFormula ? kNaturalForMelee : kPreparedOrNatural, dispatch == kRearAttack}` | `{.formula = useReturnFireFormula ? kHandToHand : kForward, .scaleDownFlag = scaleDownFlagFor(attackerRange, useReturnFireFormula, false), .coverMode = …, .coverRearState = dispatch == kRearAttack}` — note the old gate's `isReturnFire` operand was the formula bool, so the defender-shot operand is `useReturnFireFormula` (true only for melee), not "is a return shot" |
| 3 | `combat_firepower_test.cpp:138` | `FirePowerContext{false, false, twoDefenderStack, choice}` | `{.twoDefenderStack = twoDefenderStack, .stackChoice = choice}` |
| 4–6 | `combat_firepower_test.cpp:206, :261, :296` | `FirePowerContext{false, true, false, kNone}` | `{.formula = kHandToHand, .scaleDownFlag = scaleDownFlagFor(<weapon Range of that call's defenderIdx unit>, true, false)}` |
| 7 | `combat_firepower_test.cpp:501` | `FirePowerContext{true, false, false, kNone}` | `{.scaleDownFlag = scaleDownFlagFor(<weapon Range of that call's attackerIdx unit>, false, true)}` |
| 8–10 | `combat_firepower_test.cpp:534, :570, :609` | `FirePowerContext{false, true, false, kNone}` | as 4–6 |
| 11 | `combat_firepower_context_test.cpp:72` | `context.rearAttack = false;` | delete (default) |
| 12–13 | `combat_firepower_context_test.cpp:130, :136` | `context.isReturnFire = true;` | `context.formula = FirePowerFormula::kHandToHand; context.scaleDownFlag = scaleDownFlagFor(<Range of the call's defenderIdx unit>, true, false);` |
| — | `combat.cpp:1318, :1357, :1403`, `combat_ratio_test.cpp`, `indirect_fire_test.cpp` | set only `coverMode`/`coverRearState`/`indirectFireMultiplier` by name | unchanged (re-read each to confirm) |

  For each `<…>` the implementer records the fixture's actual Range and the resulting literal in the evidence census table; where the result is a constant, the test may pass the literal with a one-line comment (`// scaleDownFlagFor(0, true, false)`). The tests' comments about "the gate" (`:187-196`, `:462`, `:528`) are reworded to say the caller computes the flag.
- [ ] Add test 6 (same file): `TEST_CASE("scaleDownFlagFor reproduces the pre-Stage-16 gate's truth table", "[stage16][extraction]")` — all 8 combinations of (Range 0 / Range 2, defenderShot, rearForwardShot) plus Range 1: true exactly for Range 0 with either flag.
- [ ] Build; full suite (T2a tip + 6); 21 grinds strict. Commit T3b:

```sh
git add engine/src/rules/combat.h engine/src/rules/combat.cpp engine/tests/combat_firepower_test.cpp \
  engine/tests/combat_firepower_context_test.cpp engine/tests/melee_extraction_test.cpp
git commit   # "Stage 16 T3b: FirePowerContext formula and scaleDownFlag replace isReturnFire/rearAttack (neutral)"
```

  (Plus `melee_extraction_test.cpp`'s own contexts from T3a, migrated the same way.)

### Step 3 (commit T3c): `rules/retreat.h`, the `resolveMoraleOutcome` split, the relocation signatures

- [ ] Create `engine/src/rules/retreat.h`: `#pragma once`, `#include "rules/combat.h"`, namespace `cwg2`, then **the block moved verbatim from `combat.h:980-1118`** (`admitsOnOriginalMap` … `relocateBrokenAttacker`, with their comments), then the additions below. Delete that block from `combat.h`. Add `#include "rules/retreat.h"` to `combat.cpp`, `retreat.cpp`, `attack_plan.cpp`, `orders.cpp` and every test the compiler names (expected from the grep: `attack_ladder_test`, `attrition_test`, `combat_morale_test`, `combat_ratio_test`, `combat_severity_test`, `movement_zoc_test`, `retreat_admission_test`, `retreat_search_test`, `combat_invariants.h`, `combat_test_util.h`; mentions in comments need nothing). Header comment: "The 00498be0 / 00498990 / 0048a490 family (moved out of combat.h, QUALITY-LEDGER S15-B7)."
- [ ] Additions in `retreat.h`:

```cpp
// The rout store every wrapper writes before 00498be0 / 00498990 (48b50e, 48ce9d, 48e4a7,
// 48f369 defenders; 48f450/48f46c the 0048e740 attacker; Q6): formation (+0xb0) 0, outcome
// code (+0xac) 2. Moved from retreat.cpp's file scope (part B T7 reuses it for 48b3e2/48b403).
void collapseRoutedUnit(BattleUnit& unit);

// The resolver half of resolveMoraleOutcome (spec "New and changed types"): a defender whose
// slot outcome is non-zero goes through 00498be0's wrapper path (mode 0, flag 1): a rout
// (slot 2) collapses first; then the found branch or the trapped removal. Returns the updated
// slot outcome (5 when trapped, 498e3b) and the presentation kind; slot 0 is a no-op.
struct DefenderSlotResolution {
    int slotOutcome = 0;
    MoraleOutcomeResult morale;
};
DefenderSlotResolution resolveDefenderSlotOutcome(BattleState& state, int unitIdx, int slotOutcome, int awayFromHex,
                                                  const SpreadTable& unitTypes, const SpreadTable& weapons,
                                                  const TerrFxTable& terrFx, const TransFxTable& transFx,
                                                  const TileInfoTable& tileInfo, const ScenarioMap& map,
                                                  const RetreatRollInputs& rolls);
```

- [ ] `retreat.cpp`: move `collapseRoutedUnit` (:148-151) out of the anonymous namespace; implement `resolveDefenderSlotOutcome` from `resolveMoraleOutcome`'s body (:307-325): `if (slotOutcome == 0) return {};` → `if (slotOutcome == 2) collapseRoutedUnit(unit);` → `retreatOrDestroy(… &wrapper)` → kind: destroyed → `kSurrenderDestroy`, slot 5; retreated → `slotOutcome == 2 ? kRout : kRetreat`, slot unchanged. `resolveMoraleOutcome` becomes:

```cpp
MoraleOutcomeResult resolveMoraleOutcome(BattleState& state, int unitIdx, int opponentIdx, int awayFromHex,
                                         const SpreadTable& unitTypes, const SpreadTable& weapons,
                                         const TerrFxTable& terrFx, const TransFxTable& transFx,
                                         const TileInfoTable& tileInfo, const ScenarioMap& map,
                                         const RetreatRollInputs& rolls, bool coverRearState) {
    const MoraleOutcome outcome = moraleCheck(state, unitIdx, opponentIdx, unitTypes, weapons, terrFx, transFx,
                                              tileInfo, map, coverRearState);
    return resolveDefenderSlotOutcome(state, unitIdx, static_cast<int>(outcome), awayFromHex, unitTypes, weapons,
                                      terrFx, transFx, tileInfo, map, rolls).morale;
}
```

  keeping the rout-site comment (:302-306) on `resolveDefenderSlotOutcome`.
- [ ] Relocation signatures (spec "New and changed types", last bullet; B9):

```cpp
AttackerRelocation chooseAttackerRelocation(const BattleState& state, int attackerIdx, int attackerHex,
                                            int defenderHex, const SpreadTable& unitTypes, const ScenarioMap& map,
                                            const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                            const TransFxTable& transFx);
// 00498990 for an attacker slot outcome: steps 1-3 (chooseAttackerRelocation from the attacker
// hex at setup, g_ComboAttackerHex 0x519e74), re-place (00497550), then the tail by the slot
// outcome after step 3 (498a7b forces 2): 1 -> kind kRetreat, string 29 (the shell's) and supply
// -2 / to 0 (498b21, 498b6a..498b9e); 2 -> kind kRout, the 00497760 stand-in (facing history
// cleared, WATCH S15-B5); any other value -> no tail, kind kNone. The caller writes the rout
// store first (collapseRoutedUnit) when its own outcome is 2; 00498990 writes no formation.
MoraleOutcomeResult relocateBrokenAttacker(BattleState& state, int attackerIdx, int slotOutcome, int attackerHex,
                                           int defenderHex, const SpreadTable& unitTypes, const ScenarioMap& map,
                                           const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                           const TransFxTable& transFx);
```

  `chooseAttackerRelocation` drops `const int attackerHex = state.units[…].hexId;` (:333-334) for the parameter (comment: "g_ComboAttackerHex at setup; 0048e740 never lifts, so the ranged caller passes the unit's hex"). `relocateBrokenAttacker` body:

```cpp
    MoraleOutcomeResult out;
    BattleUnit& attacker = state.units[size_t(attackerIdx)];
    const AttackerRelocation where = chooseAttackerRelocation(state, attackerIdx, attackerHex, defenderHex, unitTypes,
                                                              map, tileInfo, terrFx, transFx);
    int slot = slotOutcome;
    if (where.searched) {
        attacker.outcomeCode = kOutcomeRouted;  // 498a70 (+0xac); 498a7b slot <- 2; no formation write
        slot = 2;
    }
    state.moveUnit(attackerIdx, where.hexId);  // 00497550; a no-op on its own hex
    out.retreatHexId = where.hexId;
    if (slot == 2) {
        out.kind = CombatOutcomeKind::kRout;
        attacker.attackedFromDir = {};  // the 00497760 stand-in (497d71), port bound
    } else if (slot == 1) {
        out.kind = CombatOutcomeKind::kRetreat;  // 498b21; string 29 is the shell's
        attacker.supply = attacker.supply >= 2 ? attacker.supply - 2 : 0;  // 498b6a..498b9e
    }
    return out;
```

  (keep the existing comments on 00403650/00494750, WATCH S15-B4). The ranged caller in `resolveAttack` (:2041-2047) becomes:

```cpp
    if (attackerMorale && *attackerMorale != MoraleOutcome::kStandFast) {  // 48f434: slot outcome 0 skips
        if (*attackerMorale == MoraleOutcome::kRout) collapseRoutedUnit(attacker);  // 48f450, 48f46c
        const MoraleOutcomeResult morale = relocateBrokenAttacker(
            state, attackerIdx, static_cast<int>(*attackerMorale), attackerHexAtStart, result.defenderHexIdAtStart,
            unitTypes, map, tileInfo, terrFx, transFx);
        result.attackerOutcomeKind = morale.kind;
        result.attackerRetreatHexId = morale.retreatHexId;
    }
```

  Every test call of the two functions passes the unit's current hex as `attackerHex` and `static_cast<int>(outcome)`; a test that passed `kStandFast` to `relocateBrokenAttacker` expecting a no-op now asserts the guard at the caller instead (record which).
- [ ] Tests 7–8 (same file):
  7. `TEST_CASE("resolveDefenderSlotOutcome: slot 0 is a no-op, slot 2 collapses before the search, a trapped defender returns slot 5", "[stage16][extraction]")` — (a) slot 0: state unchanged, `slotOutcome == 0`, kind `kNone`; (b) slot 2 with a free retreat hex: formation 0, outcome code 2, unit moved, kind `kRout`; (c) slot 1 with every exit closed: unit evicted, `outcomeCode == kOutcomeRemoved`, `slotOutcome == 5`, kind `kSurrenderDestroy`.
  8. `TEST_CASE("relocateBrokenAttacker: the tail follows the slot outcome; any other value runs steps 1-3 without a tail; the attacker hex is the argument", "[stage16][extraction]")` — slot 1: kind `kRetreat`, supply 5 → 3; slot 2: kind `kRout`, facing history cleared, supply unchanged; slot 37 (a quirk value): kind `kNone`, supply and facing unchanged, `retreatHexId` = step 1's hex; and with the unit temporarily moved off its setup hex (to emulate a lift), `chooseAttackerRelocation` searches from the `attackerHex` argument, not the unit's live hex.
- [ ] Build; full suite (T2a tip + 8); 21 grinds strict. Commit T3c:

```sh
git add engine/src/rules/retreat.h engine/src/rules/retreat.cpp engine/src/rules/combat.h engine/src/rules/combat.cpp \
  engine/src/rules/attack_plan.cpp engine/src/rules/orders.cpp engine/tests/melee_extraction_test.cpp <each test file the include or signature change touched>
git commit   # "Stage 16 T3c: rules/retreat.h (S15-B7), resolveDefenderSlotOutcome, explicit relocation hex and slot outcome (neutral)"
```

### Step 4 (commit T3d): `attack_steps` and `melee_resolution` — the move

- [ ] Create `engine/src/rules/attack_steps.h`:

```cpp
#pragma once

#include <optional>
#include <utility>
#include <vector>

#include "rules/combat.h"
#include "rules/retreat.h"

namespace cwg2 {

// The per-shot steps both exchange bodies share (resolveAttack's ranged/short body in combat.cpp
// and resolveMeleeAttack). Pure moves of resolveAttack's former inline code; RNG order unchanged.
struct AttackStepInputs {
    BattleState& state;
    const SpreadTable& unitTypes;
    const SpreadTable& weapons;
    const TerrFxTable& terrFx;
    const TransFxTable& transFx;
    const TileInfoTable& tileInfo;
    const ScenarioMap& map;
    Rng& rng;
    int difficulty = 0;      // AttackOptions::eligibility.difficulty (the decrement package's p)
    int timeOfDayBonus = 0;  // 00466610
};

// One shot, in the original's order: firepower (004654d0 / 00465830, one draw), severity
// (00462700, no draw), casualties with the leader roll (00462a60 -> 00462b80). `leaderArg` is
// 00462a60's arrival/sentinel argument (0 or 99999 roll, anything else does not);
// `leaderRearBonus` the +0.05 (rollLeaderCasualty). The men lost add to *casualtyAccumulator.
struct ShotResult {
    int firePower = 0;
    double severity = 0.0;
    CasualtyResult casualties;
};
ShotResult fireShot(AttackStepInputs& in, int shooterIdx, int victimIdx, const FirePowerContext& fire,
                    bool preparedCoverEligible, int leaderArg, bool leaderRearBonus, int* casualtyAccumulator);

// AttackResult's leader tallies for one shot; `victimIsAttacker` picks which side's
// replacement flag the result modal reads (string_1 14 vs 15).
void tallyLeaderCasualty(AttackResult& result, const CasualtyResult& casualties, bool victimIsAttacker);

// The Stage 8 W3 pair for one unit: terrain (00466870 / 00466730, kind 3 defender / 4 attacker)
// then, when `severity` is given, hot-lead (004674e0 / 00467640). The individual helpers carry the
// RE citations (combat.h).
void applyRoleDecrement(AttackStepInputs& in, int unitIdx, TerrainDamageClass cls, std::optional<double> severity);

// The port's return-shot reach gate (Stage 6 Task 15 Batch C3): the shooter's own weapon reach,
// max(Range, 1), no +1 slack (deferred, combat.md item 1).
bool returnShotInReach(const BattleState& state, const SpreadTable& weapons, int shooterIdx, int targetIdx);

// resolveAttack's per-defender morale step (moraleCheck -> resolveDefenderSlotOutcome) folded
// into the result: the defenderRetreated/defenderDestroyed bools for every defender, the outcome
// kind / retreat hex / trapped flag for the primary one. A dead defender (men 0) is a destroy with
// no morale check. Interim position (inside the forward loop, WATCH S15-B3) until part B T6.
void resolveDefenderMorale(AttackStepInputs& in, AttackResult& result, int defenderIdx, int attackerIdx,
                           int awayFromHex, bool coverRearState, int primaryDefenderIdx);

}  // namespace cwg2
```

  `attack_steps.cpp` defines them by moving today's code: `fireShot` from :1713-1725 / :1917-1929; `tallyLeaderCasualty` from :1727-1731 / :1930-1934; `applyRoleDecrement` from the lambda :1698-1702 (with the lambda's comment :1684-1697, minus its now-obsolete "NOT used for the attacker's hot-lead…" sentence, which moves to the melee return shot); `returnShotInReach` from :1869-1870 (with :1840-1849 and :1863-1868); `resolveDefenderMorale` from :1776-1802 (with :1749-1775's refresh comment staying at the call sites and the "Intentional deviation" paragraph :1760-1770 moving here).
- [ ] Create `engine/src/rules/melee_resolution.h`:

```cpp
#pragma once

#include <utility>
#include <vector>

#include "rules/attack_steps.h"
#include "rules/combat.h"
#include "rules/presentation.h"

namespace cwg2 {

// What differs between 0048aba0 and 0048c510 (spec "Design overview"; combat.md Stage 16 T1
// Q3/Q4). T3 carries the two fields today's port already distinguishes; part B adds the rest
// (T5 defendersFireFirst, secondDefenderReusesFirst; T7 routStoreReadsSlotQuirk; T8
// historyRoutRuleInExchange2).
struct MeleeWrapperSpec {
    bool coverRearState = false;         // DAT_004ee810 <- 1 at 48c65c (0048c510 only)
    bool attackerScaleDownFlag = false;  // F arg 4 on the attacker's shot: 48b053 = 0, 48c7cd = 1
};
inline constexpr MeleeWrapperSpec kOrdinaryMeleeWrapper{.coverRearState = false, .attackerScaleDownFlag = false};
inline constexpr MeleeWrapperSpec kRearMeleeWrapper{.coverRearState = true, .attackerScaleDownFlag = true};
// kMelee -> 0048aba0, kRearAttack -> 0048c510 (rear, and from T4 the surprise attack).
const MeleeWrapperSpec& meleeWrapperSpecFor(CombatDispatch dispatch);

// One melee attack's working state (the original's per-attack slot arrays, CR 1 00495ea0, grow
// here in part B).
struct MeleeContext {
    AttackStepInputs& in;
    const AttackOptions& opts;                 // charge, choice
    const MeleeWrapperSpec& spec;
    int attackerIdx = -1;                      // A0 (0x519e38)
    int attackerHex = -1;                      // g_ComboAttackerHex (0x519e74), at setup
    int targetHex = -1;                        // g_ComboDefenderHex (0x519e70)
    const std::vector<int>& defenders;         // slot order (fixupDefenderSet; 0x519e30/34)
    double forwardIndirectMultiplier = 1.0;    // 1.0 for every shipped melee weapon (none is indirect)
    AttackResult& result;
    std::vector<std::pair<int, int>>& defenderCasualtiesByIdx;  // (defender, men lost) for 00462190
};

// The melee exchange of resolveAttack (between the shared prologue and epilogue). T3: today's
// sequence, moved unchanged; part B replaces it with the wrappers' own sequence.
void resolveMeleeAttack(MeleeContext& ctx);

}  // namespace cwg2
```

- [ ] `melee_resolution.cpp`: `meleeWrapperSpecFor` (`return dispatch == CombatDispatch::kRearAttack ? kRearMeleeWrapper : kOrdinaryMeleeWrapper;`) and `resolveMeleeAttack`, whose body is today's melee path in today's order, with every `dispatch == kRearAttack` / `result.rearAttack` read replaced by the spec field:

```cpp
void resolveMeleeAttack(MeleeContext& ctx) {
    AttackStepInputs& in = ctx.in;
    BattleState& state = in.state;
    AttackResult& result = ctx.result;
    const int att = ctx.attackerIdx;
    const MeleeWrapperSpec& spec = ctx.spec;
    const int primary = ctx.defenders.empty() ? -1 : ctx.defenders[0];
    const int attackerRange = weaponIntCol(state.units[size_t(att)], in.weapons, "Range", 0);

    // [moved: combat.cpp:1640-1653 comment] predictBreakOutcome before the forward loop can evict D0.
    MoraleOutcome predicted = MoraleOutcome::kStandFast;
    if (primary >= 0)
        predicted = predictBreakOutcome(state, att, primary, in.unitTypes, in.weapons, in.terrFx, in.transFx,
                                        in.tileInfo, in.map, spec.coverRearState);
    result.attackerSlotOutcome = static_cast<int>(predicted);

    double primarySeverity = 0.0;  // [moved: :1675-1682 comment]
    bool havePrimarySeverity = false;
    for (int def : ctx.defenders) {
        if (state.units[size_t(def)].men <= 0) continue;
        const FirePowerContext fire{.formula = FirePowerFormula::kForward,
                                    .scaleDownFlag = scaleDownFlagFor(attackerRange, false, spec.attackerScaleDownFlag),
                                    .stackChoice = ctx.opts.choice,
                                    .coverMode = FirePowerCoverMode::kNaturalForMelee,
                                    .coverRearState = spec.coverRearState,
                                    .indirectFireMultiplier = ctx.forwardIndirectMultiplier};
        // Leader rear bonus: keyed on the wrapper (0048c510), today equal to result.rearAttack for melee.
        // Interim; part B T5 pins 00462a60's fifth argument / 00462b80's rear input.
        const ShotResult shot = fireShot(in, att, def, fire, /*preparedCoverEligible=*/true, /*leaderArg=*/0,
                                         /*leaderRearBonus=*/spec.coverRearState, &result.defenderCasualties);
        ctx.defenderCasualtiesByIdx.emplace_back(def, shot.casualties.menKilled);
        tallyLeaderCasualty(result, shot.casualties, /*victimIsAttacker=*/false);
        if (def == primary) {
            primarySeverity = shot.severity;
            havePrimarySeverity = true;
        }
        if (state.units[size_t(def)].men > 0) applyRoleDecrement(in, def, TerrainDamageClass::kDefend, shot.severity);
        if (state.units[size_t(def)].men > 0)  // [moved: :1749-1756 comment]
            refreshUnitMorale(state, def, in.unitTypes, in.weapons, in.terrFx, in.transFx, in.tileInfo, in.map);
        resolveDefenderMorale(in, result, def, att, ctx.attackerHex, spec.coverRearState, primary);
    }

    // [moved verbatim: :1805-1825 comment; wrong (Q7), deleted with the code in T7]
    const bool chargeStandFastSkip = ctx.opts.charge && result.defenderOutcomeKind == CombatOutcomeKind::kNone &&
                                     !result.defenderRetreated && !result.defenderDestroyed &&
                                     !state.unitsAt(ctx.targetHex).empty();
    const bool secondExchangeFires = !chargeStandFastSkip;
    result.exchanges = secondExchangeFires ? 2 : 1;

    double returnSeverity = 0.0;
    bool haveReturnSeverity = false;
    if (primary >= 0 && state.units[size_t(primary)].men > 0 && returnShotInReach(state, in.weapons, primary, att)) {
        // [moved: the melee half of :1877-1895 / :1896-1914 comments, H for the melee wrappers]
        const FirePowerContext fire{.formula = FirePowerFormula::kHandToHand,
                                    .scaleDownFlag = scaleDownFlagFor(attackerRange, true, false),
                                    .coverMode = FirePowerCoverMode::kNaturalForMelee,
                                    .coverRearState = spec.coverRearState};
        const ShotResult shot = fireShot(in, primary, att, fire, /*preparedCoverEligible=*/false, /*leaderArg=*/0,
                                         /*leaderRearBonus=*/false, &result.attackerCasualties);
        tallyLeaderCasualty(result, shot.casualties, /*victimIsAttacker=*/true);
        returnSeverity = shot.severity;
        haveReturnSeverity = true;
        if (state.units[size_t(att)].men > 0)  // [moved: :1938-1951, melee half]
            applyHotLeadStatDamage(state, att, shot.severity, in.difficulty, in.timeOfDayBonus, in.rng);
        if (state.units[size_t(att)].men > 0)  // [moved: :1957-1970]
            refreshUnitMorale(state, att, in.unitTypes, in.weapons, in.terrFx, in.transFx, in.tileInfo, in.map);
        if (state.units[size_t(att)].men <= 0) result.attackerOutcomeKind = CombatOutcomeKind::kSurrenderDestroy;
    }
    if (state.units[size_t(att)].men > 0) applyRoleDecrement(in, att, TerrainDamageClass::kAttack, std::nullopt);

    if (secondExchangeFires) {  // [moved verbatim: :1993-2015, deleted in T7]
        if (primary >= 0 && state.units[size_t(primary)].men > 0)
            applyRoleDecrement(in, primary, TerrainDamageClass::kDefend,
                               havePrimarySeverity ? std::optional<double>(primarySeverity) : std::nullopt);
        if (state.units[size_t(att)].men > 0)
            applyRoleDecrement(in, att, TerrainDamageClass::kAttack,
                               haveReturnSeverity ? std::optional<double>(returnSeverity) : std::nullopt);
    }

    BattleUnit& attacker = state.units[size_t(att)];  // [moved verbatim: :2030-2035 comment; T5 rewrites]
    if (attacker.supply > 0) {
        attacker.supply -= 1;
        result.supplyCost = 1;
    }
}
```

  Check against today, line by line: the return shot's condition (today `returnFireWrapper && defenderInReach`, `:1851-1875`) for melee reduces to "a living primary defender in reach" because `attackerRange != 1` always holds for Range 0; the `attackerOutcomeKind` destroy write keeps today's position inside the return block; the hot-lead precedes the refresh (`:1952-1972`).
- [ ] `combat.cpp` `resolveAttack` after T3d (prologue unchanged through :1638, epilogue from :2049):

```cpp
    AttackStepInputs in{state, unitTypes, weapons, terrFx, transFx, tileInfo, map, rng, difficulty, timeOfDayBonus};
    std::vector<std::pair<int, int>> defenderCasualtiesByIdx;  // [moved: :1668-1673 comment]
    // [moved: :1704-1706 comment] 1.0 for every non-indirect attack.
    const double forwardIndirectMultiplier =
        shot ? indirectFireMultiplier(shot->hit, /*spotted=*/true,
                                      losUnitToHex(state, attackerIdx, resolveHexId, map, transFx))
             : 1.0;
    if (isMeleeDispatch(result.dispatch)) {
        MeleeContext melee{in, opts, meleeWrapperSpecFor(result.dispatch), attackerIdx, attackerHexAtStart,
                           resolveHexId, defenders, forwardIndirectMultiplier, result, defenderCasualtiesByIdx};
        resolveMeleeAttack(melee);
    } else {
        resolveFireExchange(in, opts, attackerIdx, attackerHexAtStart, defenders, forwardIndirectMultiplier, result,
                            defenderCasualtiesByIdx);
    }
    BattleUnit& attacker = state.units[size_t(attackerIdx)];
```

  `resolveFireExchange` is a file-local function in `combat.cpp`'s anonymous namespace holding today's body specialised to `kShortNoReturn`/`kRangedMutual`: `twoDefenderStack` (:1667), the forward loop (contexts `{.scaleDownFlag = false, .twoDefenderStack = …, .stackChoice = opts.choice, .coverMode = kNaturalForMelee, .coverRearState = false, .indirectFireMultiplier = …}` — `scaleDownFlagFor(range ≥ 1, false, rear)` is false for every Range ≥ 1 attacker; leader rear bonus `result.rearAttack`, as today), the `kRangedMutual` return shot (F, `kPreparedOrNatural`, `scaleDownFlag` false, no hot-lead, refresh, destroy), the attacker terrain decrement, the `0048e740` attacker morale (:2017-2028), the flat −1, and the relocation caller from Step 3. The four T3-owned wrong comments are rewritten in this body:
  - `:1833-1837` → "Return shot: the port gives kRangedMutual an ordinary return round. The original `0048e740` has none — attacker casualties come only from the counter-battery block `48eda6..48f131` (combat.md Stage 16 T1 Q16). Kept by owner ruling 4 (spec 'Not in this stage'); kShortNoReturn (`0048dee0`) has none either."
  - `:1897-1911` → "`48e9a3` (the decompiler's 'line 76') is a dead store: its `004654d0(D, A, [0x4f9ee4], 0, 1, 0)` result is never read, but each call draws one `rand()` (`465652`, Q16, ADJ item 6). The only defender fire at the attacker is the nested counter-battery call `48ee24` (`:204`), #11. The port's round uses F (`004654d0`), mode 0 — a port bound under ruling 4."
  - `:1940-1945` → "No attacker hot-lead here: `0048e740` has no ordinary return round (Q16); its only attacker-role hot-lead call is inside the counter-battery block (#11)."
  - `:1963-1969` → "Port bound (#53): `0048e740` refreshes the attacker's stat9 (CR 0x1c at `48f28c`) right before checking it with `00463f20(att, opp)`, which reads the checked unit's stat9 (`463f66`, Q13); the port refreshes it after the return round instead, and its gate and opponent differ (`resolveFireExchange`'s attacker check comment)."
  - The flat −1 comment (:2030-2035) in this body → Q11's wording: "The original charges it after the forward-fire loop (which reads the pre-cost supply: `48ea16`, `48e129`) and before every morale check (`0048e740` `48ed75..48ed95`; `0048dee0` `48e365..48e385`); the port's morale checks above read the pre-cost supply. Differs only for an attacker entering with supply 1. Ledger WATCH S15-B14 (#50, ranged half)."
- [ ] Epilogue edits: CR 0x18 (:2163) becomes `if (result.dispatch == CombatDispatch::kMelee && result.attackerSlotOutcome == static_cast<int>(MoraleOutcome::kRout))` (its comment's last sentence: "reads the attacker slot outcome resolveMeleeAttack stored (`result.attackerSlotOutcome`)"; the rest stays for T7); the aggregate (:2200-2205) reads `const MoraleOutcome predicted = static_cast<MoraleOutcome>(result.attackerSlotOutcome);` inside `if (isMeleeDispatch(result.dispatch))`; the Charge-debit conditions (:1612-1613, :2121-2122) use `isMeleeDispatch`. The T2 lines that set `attackerSlotOutcome` and `exchanges` in `resolveAttack` are deleted (now in `resolveMeleeAttack`); `meleeReason`, `meleeReasonOriginal`, `defenderCount` and `attackerFinalHexId` stay in `resolveAttack`.
- [ ] `engine/CMakeLists.txt:38`: add `src/rules/attack_steps.cpp` and `src/rules/melee_resolution.cpp` after `src/rules/combat_eligibility.cpp`.
- [ ] Test 9 (same file): `TEST_CASE("meleeWrapperSpecFor maps kMelee to 0048aba0's spec and kRearAttack to 0048c510's", "[stage16][extraction]")` — field-literal checks of both constants and the mapping; `meleeWrapperSpecFor(kShortNoReturn)` is not called (document: melee dispatches only).
- [ ] Build; full suite (T2a tip + 9); 21 grinds strict. Commit T3d:

```sh
git add engine/src/rules/attack_steps.h engine/src/rules/attack_steps.cpp engine/src/rules/melee_resolution.h \
  engine/src/rules/melee_resolution.cpp engine/src/rules/combat.cpp engine/CMakeLists.txt engine/tests/melee_extraction_test.cpp
git commit   # "Stage 16 T3d: resolveMeleeAttack in rules/melee_resolution, shared shot steps in rules/attack_steps (neutral)"
```

### Step 5 (commit T3e): S15-D34 — the pending-removal list leaves `BattleState`

- [ ] Replace the transient `BattleState::removalsPendingThisAttack` (`battle_state.h:206`) with a per-attack value: `struct PendingRemovals { std::vector<int> units; };` declared in `retreat.h`. `resolveAttack` owns one (`AttackStepInputs` gains `PendingRemovals& removals`), passes it to `resolveDefenderSlotOutcome` (new last parameter `PendingRemovals* removals`, null for no wrapper tail) and, as `std::span<const int>`, through `applyCasualtySeverity` (new parameter after `rearAttack`) → `rollLeaderCasualty` → the chain → `orgHasUnit`/`removedFromRoster` (`leader_replacement.cpp:68-104`), which compare indices, not addresses. Delete the member, the `validateSaveState` guard (`save_file.cpp:327`) and its test (`save_file_test.cpp:589` "the transient removalsPendingThisAttack is never saved, and a state holding one is refused"; −1 test). `resolveAttack`'s `state.removalsPendingThisAttack.clear()` (:2262) goes (the list dies with the attack); its comment ("the wrapper tail's 0046c670 deletions") moves to the `PendingRemovals` declaration.
- [ ] "Pass the wrapper inputs explicitly": `retreat.cpp`'s `WrapperPath*`-as-flag goes. Split `retreatOrDestroy` into `std::optional<int> retreatDestination(state, unitIdx, attackFromHex, t)` (nullopt = trapped: no hex, or the unit's own hex, 498c99..498cad) and `void removeTrappedUnit(state, unitIdx)` (498e1f, `losses.eliminated`, outcome 5, evict); `resolveRetreatOrDestroy` (the half-start stand-in) moves and clears facing or removes; `resolveDefenderSlotOutcome` runs `applyFoundBranch(state, unitIdx, t, weapons, rolls)` before the move, or removes and appends to `*removals`.
- [ ] Sites to update (from `grep -rn "removalsPendingThisAttack\|applyCasualtySeverity(\|rollLeaderCasualty(" engine/src engine/tests`): `retreat_admission_test.cpp:224`, `retreat_search_test.cpp:507, :519`, `leader_replacement_test.cpp:699, :709, :760` (pending lists become `PendingRemovals` passed to the call), the eight `applyCasualtySeverity` and ten `rollLeaderCasualty` call sites (an empty span where no attack is in progress).
- [ ] Build; full suite (**T2a tip + 8**); 21 grinds strict. Commit T3e:

```sh
git add engine/src/rules/battle_state.h engine/src/rules/retreat.h engine/src/rules/retreat.cpp engine/src/rules/attack_steps.h \
  engine/src/rules/attack_steps.cpp engine/src/rules/melee_resolution.cpp engine/src/rules/combat.h engine/src/rules/combat.cpp \
  engine/src/rules/leader_replacement.h engine/src/rules/leader_replacement.cpp engine/src/shell/save_file.cpp \
  engine/tests/save_file_test.cpp engine/tests/retreat_admission_test.cpp engine/tests/retreat_search_test.cpp \
  engine/tests/leader_replacement_test.cpp <the applyCasualtySeverity / rollLeaderCasualty test sites>
git commit   # "Stage 16 T3e: pending removals travel with the attack, wrapper inputs explicit (S15-D34, neutral)"
```

  If the coordinator prefers to defer S15-D34 (DRAFTING DECISION 7), drop this step; the count is then T2a tip + 9.

### Step 6: Mutations after the move (full suite each; every one must be killed)

| Mutant (site after T3) | Expected killer |
|---|---|
| `resolveMeleeAttack`: forward `.scaleDownFlag = false` | T3 test 1 |
| `resolveMeleeAttack`: forward `.coverRearState = false` | `combat_dispatch_test.cpp:1034` |
| `resolveMeleeAttack`: forward `leaderRearBonus = false` | T3 test 2 |
| `resolveMeleeAttack`: predictor `coverRearState` → `false` | T3 test 3 |
| `resolveMeleeAttack`: `resolveDefenderMorale(…, coverRearState = false, …)` | T3 test 4 |
| `resolveMeleeAttack`: return shot `formula = kForward` | `combat_dispatch_test.cpp:1074` |
| `resolveMeleeAttack`: attacker hot-lead removed | T3 test 5 |
| `resolveMeleeAttack`: `secondExchangeFires = false` | the two `charge_test.cpp` second-exchange tests |
| epilogue: CR 0x18 condition `false` | the two CR 0x18 tests |
| epilogue: aggregate ignores `attackerSlotOutcome` | `combat_morale_test`'s escalate-only aggregate test (name it; if none kills, add one in T3d and record) |
| `scaleDownFlagFor`: drop `defenderShot ||` | T3 test 6 and `combat_firepower_test.cpp`'s return-fire gate tests |
| `resolveDefenderSlotOutcome`: no collapse for slot 2 | T3 test 7 (b) and the existing rout tests |
| `relocateBrokenAttacker`: slot-1 tail for any non-2 slot | T3 test 8 |
| `resolveFireExchange`: return shot `formula = kHandToHand` | a ranged return-round test (name it; if none, add one and record) |
| `removedFromRoster` ignores the pending span (T3e) | `leader_replacement_test.cpp`'s pending-removal tests |

### Step 7: Sizes, commits, evidence

Budget (record actuals): `combat.cpp` ≤ 2080 **and** at least 200 lines below the T2a tip; `combat.h` ≤ 1310; `retreat.h` ≤ 175; `retreat.cpp` ≤ 410; `attack_steps.h` ≤ 90, `attack_steps.cpp` ≤ 230; `melee_resolution.h` ≤ 90, `melee_resolution.cpp` ≤ 200; `melee_extraction_test.cpp` ≤ 600. Five commits T3a–T3e, all neutral, each green on its own with 21 strict-identical grinds (record per commit).

### Ledger rows paid

S15-B7 (`rules/retreat.h`), S15-D34 (T3e), the S11-4 re-measure entry (combat.cpp size), and the four T3-owned wrong comments. S15-B3/B14/B1 stay WATCH with their comments moved (B14's ranged sentence reworded per Q11).

### Interface handed to part B (binding shape for T5–T8)

- **Files.** `rules/melee_resolution.{h,cpp}` owns the melee exchange; `rules/attack_steps.{h,cpp}` owns the shot and decrement primitives both bodies use; `rules/retreat.h` owns the resolver/relocation declarations.
- **Entry point.** `void resolveMeleeAttack(MeleeContext& ctx)`, called by `resolveAttack` between the shared prologue (ladder … `fixupDefenderSet`, firepower snapshots) and the shared epilogue (fired, moved, MP, Charge debit, CR 0x18 (until T7), firepower deltas, aggregate). The epilogue reads only `AttackResult` fields and `defenderCasualtiesByIdx`; part B changes the aggregate's attacker input (T7) through `result.attackerSlotOutcome`.
- **`MeleeWrapperSpec`.** T3 fields: `coverRearState`, `attackerScaleDownFlag`. Added by part B, with the spec's names: `defendersFireFirst` (T5; `0048aba0` true), `secondDefenderReusesFirst` (T5; `48b188`, `0048aba0` only), `routStoreReadsSlotQuirk` (T7; `48cd74`, `0048c510` only), `historyRoutRuleInExchange2` (T8; `48c006`, `0048aba0` only). `meleeWrapperSpecFor(CombatDispatch)` stays the one mapping (T4 routes reason 2 to `kRearAttack`, so it needs no change).
- **`MeleeContext`.** T3 fields as declared above. Part B adds the slot arrays as members (spec B2): `int defenderSlotOutcome[2]`, `int attackerSlotOutcome` (mirrored to the result at the end), `int defenderFirePower[2]`, `int attackerFirePower`, `bool brokeFlag[2]`, `int casualtyAccumulator[3]` (D0, D1, A0; `0x519e50..58`), `int exchange` (1 or 2). `attackerHex` is already the setup hex, so the T6 lift (`kLiftedHexId`) and the T7 relocation read `ctx.attackerHex`, never the unit's live hex.
- **Step functions part B composes** (spec names): `defendersVolley(ctx)`, `attackersVolley(ctx)` (each a loop over `fireShot` with `leaderArg` 0 → set to a non-roll value after the attacker's leader is hit, 99999 for the attacker's volley; `tallyLeaderCasualty`; `applyRoleDecrement` hot-lead half), `predictDefenderPreFire` (T5, pure), the ratchet (`predictBreakOutcome` at the spec's time), `postVolleyRoutPass(ctx)` (T6), `liftAttacker(ctx)` (T6), `resolveDefenders(ctx)` (T6, over `resolveDefenderSlotOutcome`), `applyAttackerOutcome(ctx)` (T7, reusing `collapseRoutedUnit`), `decideAfterExchange(ctx, allowExchange2)` (T7), the exchange-2 pass (T8). Sequence for exchange 1: setup → (`defendersFireFirst` ? `defendersVolley`, ratchet, `attackersVolley` : ratchet, `attackersVolley`, `defendersVolley`) with the B3 tables' refresh/decrement/supply rows → `postVolleyRoutPass` → `applyAttackerOutcome` → `liftAttacker` → `resolveDefenders` → `decideAfterExchange`.
- **Relocation.** `relocateBrokenAttacker(state, attackerIdx, int slotOutcome, attackerHex, defenderHex, …)` already runs steps 1–3 for any slot outcome with no tail for values other than 1/2 (B10 rows 1 and 3 call it with slot 0); the rout store is the caller's (`collapseRoutedUnit`).
- **Interim state left by T3 that part B removes:** the defender morale inside the forward loop (`resolveDefenderMorale`, S15-B3; T6), `secondExchangeFires` and its two decrement re-rolls (T7, after T2a's replay is green), CR 0x18 in the epilogue (T7 deletes, T8 re-adds), the leader rear bonus keyed on `spec.coverRearState` (T5 T-pin), the melee flat −1 position and comment (T5), `scaleDownFlagFor` in the melee shots (T5 passes the B3 literals).
- **Reason 2.** T4 lands the wrapper switch for the surprise case (see T4's determination); part B therefore treats `kRearAttack` as "the `0048c510` wrapper" for reasons 1 and 2 alike and reads `result.meleeReason` only for the log.

### Reviewer checklists

**Spec reviewer:** no behaviour change is the whole contract — re-run the 21 grinds and the full suite at every one of the five commits; re-derive from bytes the two spec fields T3 introduces (`48c65c` `DAT_004ee810 ← 1`; F arg 4 at `48b053` = 0 and `48c7cd` = 1, from `t1/A/raw-48aba0.txt`/`raw-48c510.txt` or a fresh disassembly) and the scale-down census rule against `firePowerCore`'s twelve-site table; confirm the four T3-owned comment rewrites match Q11/Q13/Q16; confirm the ranged body's leader rear bonus and scale-down equal today's.
**Quality reviewer:** no forward-loop or return-shot body exists twice (both bodies call `attack_steps`); `isMeleeDispatch` replaces every `kMelee || kRearAttack` pair in the files T3 touched; `retreat.h` is self-contained (a test TU that includes only it compiles); the `FirePowerContext` sites use designated initializers only; no `WrapperPath*`-style nullable flag survives T3e; sizes within budget; `MeleeContext` holds no field T3 does not read.

---

## Task 4: The `00463840` surprise case and the notices 20/21/48 (ranged orders included, owner ruling 5)

**Dispatch gate:** T3 merged into `stage16`. Branch `stage16-t4`.
**Files:** modify `engine/src/rules/combat.h` (`checkRearAttack` :280-290 → `classifyMeleeDispatch`), `engine/src/rules/combat.cpp` (`checkRearAttack` :224-249; `resolveAttack` dispatch :1589-1605 and T2's `reasonOriginal` block), `engine/src/rules/retreat.h`/`retreat.cpp` (`retreatFacingDirection` :59-75 → public `hexFacingDirection`), `engine/src/rules/combat_eligibility.h`/`.cpp` (`LadderKind`, `LadderNotice`, `orderLadderNotice`), `engine/src/rules/attack_plan.h`/`.cpp` (`AttackPlan::ladderNotice`, `planAttack`'s two returns, `equivalentAttackPlan`), `engine/src/rules/presentation.h`/`.cpp` (notice texts; the `kRearAttack` comments :28-34, :65), `engine/src/shell/screens/battle_screen_input.h`, `battle_screen_attack.cpp` (`proceedWithPlan` :328-337, `finishIndirect` :260-281, new `resolvePendingOrderNotice`), `engine/src/shell/screens/battle_screen.h`/`.cpp` (`ModalQueuePurpose` :910, `onTurnModalDismissed` :1227 and its caller :1809, `dispatchAttackOutcome` :1462-1475, `presentAttackResult` only under the P2 fallback), `engine/src/shell/screens/battle_screen_test_api.h` (`orderNoticeOpen`, `orderNoticeText`), `engine/tests/combat_test_util.h` (`standInLine`), the existing tests in Step 6, `engine/CMakeLists.txt` (:104); create `engine/tests/melee_dispatch_test.cpp`, `engine/tests/order_notice_screen_test.cpp`.
**Ledger:** S10-5 (render test for the notice modal, which reuses `ModalKind::kTurn`'s `NoticeBox`), S11-4 (record `battle_screen*.cpp` growth). Wrong-comment row owned by T4: `presentation.cpp:65` and `presentation.h:28-34` (`0048c510` is also the surprise attack, Q2).
**Contract:** behaviour change; commits split rules-dispatch / notice-rules / notice-shell. Test count **T3 tip + 19** (18 if T-pin P6 shows the indirect branch never reaches `490817`; record which).

### T4 determination: does the wrapper switch for reason 2 belong here or in T5?

**Finding: keep the switch in T4.** Today the port resolves `kRearAttack` differently from `kMelee` at exactly these points (lines at `88c4b9d`; T3 moves them into `resolveMeleeAttack` keyed on `MeleeWrapperSpec`), and for each the question is whether T5 rewrites it into something else:

| # | Difference today (`kRearAttack` vs `kMelee`) | Site | What the original does (spec, pins) | T5 keeps it? |
|---|---|---|---|---|
| 1 | attacker's forward shot gets the scale-down (×1/3 for a class 1/2 attacker) | `:1716` → `firePowerCore` gate `:496` | `0048c510` AF = F(…, scale-down **1**, …) `48c7cd`; `0048aba0` AF scale-down **0** `48b053` (B3 row 5 / row 8) | **yes** — `MeleeWrapperSpec::attackerScaleDownFlag` |
| 2 | `coverRearState` = 1 on the forward shot, the return shot, the predictor and the defender morale check | `:1718`, `:1923`, `:1659`, `:1788` | `DAT_004ee810 ← 1` at `48c65c` for the whole attack (Q1, B3 table 2 row 1, B5) | **yes** — `MeleeWrapperSpec::coverRearState` |
| 3 | the defender leader's casualty roll gets +0.05 | `:1725` → `leader_replacement.cpp:335` | `00462a60`'s fifth argument is a literal 0 at every melee site; whether `00462b80`'s rear input is that argument is a **T5 T-pin** (B3 last bullet) | **undecided** — T5 settles it for reasons 1 and 2 together |
| 4 | no CR 0x18 | `:2163` (`dispatch == kMelee`) | CR 0x18 only at `48c006` in `0048aba0`'s exchange 2 (Q10, B12) | **yes** — T7 deletes the site, T8 re-adds it behind `historyRoutRuleInExchange2` (`0048aba0` only) |
| 5 | clip order `buildRearAttack` | `presentation.cpp` (`0048c510` table) | the `0048c510` table (B13) | **yes** |
| 6 | log `kind=rearAttack` | `combat_log.cpp` `dispatchStr` | — | yes (the `MELEE|` line's `reason` carries 1 vs 2) |

What does not differ today: the volley order (the port fires attacker-first for both dispatches, which is already `0048c510`'s order) and the return formula (H for both). So every effect of routing reason 2 to the `0048c510` wrapper is either an effect T5 keeps unchanged (1, 2, 4, 5, 6) or one T5 decides for the rear case anyway (3). Nothing the switch introduces is throwaway work, the grind change it causes is small and attributable (only the five measured surprise runs), and splitting it into T5 would make T5 attribute a dispatch change on top of a whole fire-sequence rewrite. Measured blast radius of the switch on the existing suite (plan author, a temporary probe at `88c4b9d` routing reason 2 to `kRearAttack` with rows 1–3 keyed on the dispatch): **19 failing tests**, plus 2 more screen tests when a pending notice is also emulated (21 in all), listed in Step 6 — all fixtures whose defender sits in formation 0 by default.

**Interim for row 3 (DRAFTING DECISION 3):** in T4 a surprise attack gets the +0.05 leader-roll bonus exactly as a rear attack does (T3 keyed it on `spec.coverRearState`). If T5's pin shows `00462b80` reads `DAT_004ee810`, that is already right for both; if it reads `00462a60`'s literal 0, T5 removes the bonus for reasons 1 and 2 together.

So T4 lands: `classifyMeleeDispatch` (all three values, evaluated on the cell's first occupant before the slot sort), the wrapper switch for reasons 1 and 2, `meleeReason` in the log, the direction marking (unchanged rule), and the notices. Nothing moves to T5 (stated under T3's "Interface handed to part B").

### Original behaviour this task ports (cite in code comments)

- **Dispatch** (combat.md Q2; spec B1): `0048aba0` calls `00463840(firstOccupant, attackerHex, targetHex, mark = 1, attacker)` at `48ac87` (first occupant = cell `+0x50`, `48ac73`, before CR 1's sort); any non-zero result runs `0048c510` with the same arguments (`48ac97`) and returns. Steps: `dir = 00434230(tgt, att)` (`463892`); rear test `4638b2` before the marking; marking when `mark ≠ 0` and the attacker's weapon Range ≤ 1 (`4638f3`, `4638fb cmp esi,1; jg`), every occupant `byte [occ+0xa4+dir] = 1` (`463963`); return 1 (`46398e`), 2 (`4639e8`: formation 0 `4639b1`, outcome 0 `4639c1`, class ∈ {1, 2, 7, 8, 9, 10} `4639ca..4639e6`), else 0 (`4639f5`). `0048c510` sets `DAT_004ee810 ← 1` (`48c65c`) and calls the CR 3 stub (`48c6c9` → `00495a90`).
- **Melee ladder notice** (`00491260`, decomp `00491260_combat_DrlCanWeAttack.c:99-121`; Q2 table): only when the final code is 0 (`if (iVar1 == 0)`, so never after rung 9's −1, the flank WARNING), after the Specialist picker `0x68` (`:91-98`) and before the no-ammunition notice (strings 49/26, `:122-145`, "Not in this stage"): loop over the target cell's occupants in stack order calling `00463840(occ, DAT_004f9ed4, target, 0, attacker)` (`4915be`), stop at the first non-zero: 1 → `00483e50(0x66, 3, 0, "NOTICE" 382, 20)` (`4915f3`); 2 → title 385 with body 48 when that occupant's weapon Range > 1 (`491644 cmp [..+0x8c],1; jle 491655`), else 21. `DAT_004f9ed4` = `path[n−2]`, the attack-from hex (`00491260:47`).
- **Ranged ladder notice** (`00490430`, decomp `00490430_FUN_00490430.c:110-130`; call `490817`): on the code-0 branch (`490796`), after the indirect `0x77` question and the scatter roll (`:74-108`, which may rewrite `*param_2` to the final hex), when the attacker's side differs from the target hex's owner side (`4907cc`; decomp `:113`) and the hex is occupied: the same loop with `00463840(occ, DAT_004f9ed4, *param_2, 0, attacker)`; 1 → NOTICE/20; 2 → SURPRISE/21 **always**. Notice only: the ranged wrappers' ×1.5 for result 1 or 2 (`48e1ed`/`48ea9c`) stays out (ruling 5, "Not in this stage").
- **Strings** (`re/export-resources`; slots from `0041a570`): 20 `string_2.txt` "The attack is coming from behind.\nDefender: brace yourself for heavy casualties."; 21 `string_2.txt` "We have caught 'em with their britches down boys, have at 'em!"; 48 `string_4.txt` "We have caught them limbered up!\nButcher them, men!"; 382 `string_24.txt` "NOTICE"; 385 `string_25.txt` "SURPRISE ATTACK !!!".

### T-pins the T4 spec reviewer re-derives from bytes (before reviewing code)

| Id | Question | Where to start | Fallback if it cannot be pinned |
|---|---|---|---|
| P1 | `490817` lies inside `00490430` (the ranged ladder), not `00490330` (the refusal presenter, `490330..49035a`): function bounds and the call's enclosing prologue | raw disassembly around `490430..490bd0`; adjudication item 4 (combat.md :8406-8411); spec risk 9 | none needed (already ADJ); a mismatch stops the task |
| P2 | The audience argument 3 of `00483e50(0x66, 3, 0, …)` during an AI half | `00483e50`'s branch at the top (decomp `00483e50_FUN_00483e50.c:21-60`: in an AI game type with autoplay enabled, audience 3 appears to set the "AI answers" flag like audience 0 — Q12, orders.md :3084-3094); raw `t1/V-ranged/raw-483e50.txt` | engineering decision 17 / owner ruling 6: show the notice to the human during an AI attack (Step 5b fallback) |
| P3 | Which hex the ranged ladder passes as `DAT_004f9ed4` at `4907e7..490816` (writers of `0x4f9ed4` reachable from `00416c10` on a Range ≥ 2 order), and that the target argument is the post-scatter hex | xrefs to `0x4f9ed4`; decomp `00490430:112-120` | the attacker's own hex (spec B1 expectation); record a port bound |
| P4 | The marking rule for attacker range class ≤ 1: `esi` at `4638fb` is the attacker's (`param_5`) weapon Range (`+0x8c`), the marked set is the target cell's occupants, and marking needs `mark ≠ 0` | `t1/A/raw-463840.txt`, `t1/V-melee` raw | none (2D) |
| P5 | The melee ladder's notice sits inside `iVar1 == 0` after rung 9 and after the `0x68` picker; the Range > 1 test for body 48 reads the producing occupant's weapon | raw `491500..491670` | none (V-melee only; spec "Claims that rest on one derivation") |
| P6 | Order of the ranged notice against the `0x69` stack picker: does the code-0 branch's `goto LAB_00490875` reach the notice before `00483e50(0x69, …)`? Is `490817` reached for an indirect order (after `0x77` and the scatter)? | decomp `00490430:120-145`; raw | port bound: the port asks the `0x69` picker (`resolveOrDeferStackChoice`) before planning, so on a two-unit ranged target the picker would precede the notice; recorded, not restructured |
| P7 | For a non-adjacent attacker (ranged ladder), `00463840`'s `dir = 00434230(target, attack-from)` takes the line-of-sight branch that `retreat.cpp`'s `retreatFacingDirection` (:59-75) ports | `00434230` raw; Stage 15 combat.md "Stage 15 T1 pins" | port bound: use `hexDirection` (adjacent only) and give no rear notice for a distant attacker |

Also re-derive: every step of the dispatch list above (the class set, `== 0` formation test, rear precedence, test-before-mark), the notice ids per ladder, the five strings, and confirm the V-melee label error noted in spec risk 9 is the only one in the T4 evidence.

### Step 1 (rules): failing tests — `engine/tests/melee_dispatch_test.cpp` (new)

Fixture helper: `standInLine` (added by T2 to `combat_test_util.h`).

1. `TEST_CASE("classifyMeleeDispatch tests the opposite byte before it marks, marks every occupant only for Range <= 1, and returns all three reasons", "[stage16][dispatch]")` — sections: (a) a two-unit target, first occupant infantry in formation 0: returns `kSurprise`, both occupants have `attackedFromDir[dir]` set; (b) then an attacker on the opposite side: `kRear`; (c) the same first attack by a Range 2 attacker: same result, no byte set; (d) `mark = false`: no byte set; (e) a non-adjacent attacker: `kOrdinary`, nothing set (the port's adjacency rule for the attack's own call, unchanged from `checkRearAttack`).
2. `TEST_CASE("resolveAttack routes a surprise attack to the 0048c510 wrapper", "[stage16][dispatch]")` — lone class-1 defender in formation 0: `dispatch == kRearAttack`, `meleeReason == kSurprise`, `meleeReasonOriginal == kSurprise`, `rearAttack == false`; its forward shot takes the scale-down (defender casualties equal the scale-down expectation computed as in T3 test 1); with `standInLine` on the defender: `kMelee`, reason 0.
3. `TEST_CASE("resolveAttack dispatches on the cell's first occupant, before the slot sort (2FRED1 hex 1411 shape)", "[stage16][dispatch]")` — cell order [artillery (Stack 2, class 7) formation 1, infantry formation 0]: `kMelee`, reason 0, `defenderIdx` = the infantry; cell order reversed: `kRearAttack`, reason 2, `defenderIdx` = the infantry.
4. `TEST_CASE("[corpus] 2FRED1 hex 1411 is an ordinary melee; KENNES1 Drury's Bn and 2VICKS1 hex 3201 are surprise attacks", "[stage16][dispatch][corpus]")` — corpus scenarios, attacker placed on the grind's approach hex (1410, 509, 3200): dispatch and reason as the COMMON table says.
5. `TEST_CASE("The order notices use the original strings 20, 21 and 48 and titles 382 and 385", "[stage16][notice]")` — literal comparison of the five constants (strings above) and `ladderNoticeBody(20/21/48)`, `ladderNoticeTitle(382/385)`.
6. `TEST_CASE("orderLadderNotice: rear gives NOTICE/20 in both ladders; surprise gives 21, or 48 in the melee ladder when that occupant's weapon Range > 1; the ranged ladder gives 21 always", "[stage16][notice]")` — four sections over (ladder, occupant weapon Range 0 / 8).
7. `TEST_CASE("orderLadderNotice walks the occupants in cell order and stops at the first non-zero; the second occupant can produce it", "[stage16][notice]")` — [artillery formation 1, infantry formation 0] → `{385, 21}` from the second; [infantry with the opposite byte set, artillery formation 0] → `{382, 20}` from the first.
8. `TEST_CASE("orderLadderNotice uses the attack-from hex of a move-and-attack, not the attacker's current hex", "[stage16][notice]")` — the defender's byte on the side opposite the approach hex is set; from the approach hex → `{382, 20}`; evaluated from the attacker's current (non-adjacent, different direction) hex → no rear notice.
9. `TEST_CASE("orderLadderNotice marks nothing and draws nothing", "[stage16][notice]")` — state equality before/after and a `ScriptedRng` with no calls (the predicate takes no `Rng`; the test asserts the state and that `classifyMeleeDispatch` called afterwards still sees the unmarked bytes).
10. `TEST_CASE("planAttack sets ladderNotice on a code-0 plan, never on a flank-WARNING plan, and for both ladders", "[stage16][notice]")` — melee code 0 on a surprise target → set; the Stage 15 flank fixture shape (`melee_ladder_screen_test.cpp` `makeFlankModel`) with a surprise target → `flankWarning == true`, `ladderNotice == nullopt`; a ranged (Range 5) plan on a rear target → `{382, 20}`; a refused plan → no plan.
11. `TEST_CASE("orderLadderNotice: a distant ranged attacker's direction is 00434230's, not adjacency", "[stage16][notice]")` — the target's byte opposite the line-of-sight direction from a 3-hex-away attacker is set → `{382, 20}` (per P7; if P7 falls back, this test asserts no notice and says so).

Red: compile with stub declarations (`classifyMeleeDispatch` forwarding to the old `checkRearAttack` logic returning 0/1, `orderLadderNotice` returning `nullopt`, `ladderNotice` absent from plans), then the tests fail on their assertions.

### Step 2 (rules): implementation

- [ ] `combat.h`: replace `checkRearAttack` (:280-290) by

```cpp
// combat_DrlCheckRearAttack, 00463840 with its marking (combat.md Stage 16 T1 Q2), evaluated on
// the target cell's FIRST occupant (48ac73, before CR 1's slot sort -- fixupDefenderSet runs
// after). `dir` is the direction from the target hex to the attacker's hex; a non-adjacent
// attacker gets kOrdinary and no marking (the port's rule for the attack's own call; the ranged
// wrappers' own per-defender 00463840 is "Not in this stage"). The rear test (4638b2) runs before
// the marking; when `mark` (48ac87 passes 1) and the attacker's weapon Range <= 1 (4638fb),
// every occupant's attacked-from byte for `dir` is set (463963). kRear and kSurprise both run
// 0048c510 (48ac97); for the ranged/short dispatches only kRear is read (engineering decision 14).
MeleeDispatchReason classifyMeleeDispatch(BattleState& state, int attackerIdx, int targetHexId,
                                          const SpreadTable& unitTypes, const SpreadTable& weapons, bool mark);
```

- [ ] `combat.cpp`: replace `checkRearAttack` (:224-249) by `classifyMeleeDispatch`: occupants empty → `kOrdinary`; `dir = hexDirection(to, from)`; `dir < 0` → `kOrdinary`; `reason = meleeDispatchReasonFor(state.units[occupants[0]], dir, unitTypes)` (T2's predicate); then the marking loop (today's :244-247, gated on `mark`); return `reason`. In `resolveAttack` delete T2's `reasonOriginal` block and write:

```cpp
    // 00463840 at 48ac87 (first occupant, mark = 1). meleeReasonOriginal stays a diagnostic equal
    // to meleeReason (kept for the log's field order).
    const MeleeDispatchReason reason =
        classifyMeleeDispatch(state, attackerIdx, resolveHexId, unitTypes, weapons, /*mark=*/true);
    result.rearAttack = reason == MeleeDispatchReason::kRear;  // the ranged path's rear flag (ED 14)
```

  and in the dispatch block: `if (range <= 0) result.dispatch = reason != MeleeDispatchReason::kOrdinary ? CombatDispatch::kRearAttack : CombatDispatch::kMelee;`, then `if (isMeleeDispatch(result.dispatch)) { result.meleeReason = reason; result.meleeReasonOriginal = reason; }`. Update the `AttackResult::dispatch` comment (`combat.h` :1195-1201) and `rearAttack` (:1152): "kRearAttack = the 0048c510 wrapper: reason 1 (rear) or 2 (surprise); rearAttack = reason 1 only."
- [ ] `retreat.h`/`retreat.cpp`: move `retreatFacingDirection` (:59-75) out of the anonymous namespace as `int hexFacingDirection(int originHex, int awayHex, const ScenarioMap& map)` ("00434230: the hex direction when adjacent; otherwise the first buildLosLine entry that neighbours the origin; origin == away: 0"); its two callers in `retreat.cpp` use the new name.
- [ ] `presentation.h`, after `kAttackersWithdrewText`:

```cpp
// The order ladders' success-path notices (combat.md Stage 16 T1 Q2; orders.md "Success-path
// notices"): 00483e50(0x66, 3, 0, title, body) at 490817 (00490430) and 4915be (00491260).
// Titles are pinned but not rendered (NoticeBox has no title field; the kFlankWarningText precedent).
inline constexpr int kNoticeTitleId = 382;          // string_24.txt
inline constexpr int kSurpriseAttackTitleId = 385;  // string_25.txt
inline constexpr const char* kNoticeTitleText = "NOTICE";
inline constexpr const char* kSurpriseAttackTitleText = "SURPRISE ATTACK !!!";
inline constexpr const char* kAttackFromBehindText =  // string_2.txt 20 (slot 0x13)
    "The attack is coming from behind.\nDefender: brace yourself for heavy casualties.";
inline constexpr const char* kCaughtBritchesDownText =  // string_2.txt 21 (slot 0x14)
    "We have caught 'em with their britches down boys, have at 'em!";
inline constexpr const char* kCaughtLimberedUpText =  // string_4.txt 48 (slot 0x2f)
    "We have caught them limbered up!\nButcher them, men!";
const char* ladderNoticeBody(int stringId);   // 20 / 21 / 48, else nullptr
const char* ladderNoticeTitle(int stringId);  // 382 / 385, else nullptr
```

  and fix the `CombatDispatch` comment (:28-34: "melee range with `rearAttack` true is `kRearAttack`" → "melee range with `00463840` result 1 (rear) or 2 (surprise) is `kRearAttack` (0048c510)") and `presentation.cpp:65` ("`0048c510` -- rear attack" → "rear or surprise attack").
- [ ] `combat_eligibility.h`:

```cpp
// Which order ladder a notice belongs to (00416c10: Range >= 2 -> 00490430, else 00491260).
enum class LadderKind { kRanged, kMelee };
// One success-path notice: title and body string ids (presentation.h ladderNoticeTitle/Body).
struct LadderNotice {
    int titleId = 0;
    int bodyId = 0;
    bool operator==(const LadderNotice&) const = default;
};
// The order ladders' success-path notice (490817 in 00490430, 4915be in 00491260; Q2): over the
// target cell's occupants in stack order, 00463840(occ, fromHexId, targetHexId, mark = 0,
// attacker); the first non-zero result decides: 1 -> {382, 20}; 2 -> {385, 21}, except the melee
// ladder's {385, 48} when that occupant's weapon Range > 1 (491644). `fromHexId` is the ladder's
// DAT_004f9ed4 (the melee ladder's path[n-2], AttackPlan::fromHexId; the ranged ladder's per
// T4 pin P3). The direction is 00434230 (hexFacingDirection), so a distant ranged attacker has
// one. No marking, no RNG. The caller asks only on code 0 (never after the flank WARNING) and,
// for the ranged ladder, only for a hostile target hex (4907cc).
std::optional<LadderNotice> orderLadderNotice(const BattleState& state, int attackerIdx, int fromHexId,
                                              int targetHexId, LadderKind ladder, const SpreadTable& unitTypes,
                                              const SpreadTable& weapons, const ScenarioMap& map);
```

  `combat_eligibility.cpp`: `dir = hexFacingDirection(targetHexId, fromHexId, map)`; for each `occ` in `state.unitsAt(targetHexId)`: `reason = meleeDispatchReasonFor(state.units[occ], dir, unitTypes)`; `kRear` → return `{382, 20}`; `kSurprise` → return `{385, ladder == kMelee && weaponIntCol(occ, weapons, "Range", 0) > 1 ? 48 : 21}`; end → `nullopt`.
- [ ] `attack_plan.h`: `AttackPlan` gains

```cpp
    // 00491260 4915be / 00490430 490817 (Q2): the notice the ladder shows on code 0, evaluated
    // at plan time (before any approach move, as the original's ladder runs before the move).
    // Never set with flankWarning (rung 9's -1 skips the notice block).
    std::optional<LadderNotice> ladderNotice;
```

  `attack_plan.cpp`: a local `const auto withNotice = [&](AttackPlanResult r) { if (r.plan && !r.plan->flankWarning) r.plan->ladderNotice = orderLadderNotice(state, attackerIdx, r.plan->fromHexId, targetHexId, attackUsesRangedLadder(attacker, weapons) ? LadderKind::kRanged : LadderKind::kMelee, unitTypes, weapons, map); return r; };` applied at both returns (`return withNotice(result);` at the early direct return and at the end); for the ranged ladder the hostile-hex condition is the attack's own precondition (the ladder already refused a friendly target). `equivalentAttackPlan` adds `p.ladderNotice` to its tuple.
- [ ] Build; Step 1's tests 1–11 green; full suite red only on Step 6's list.

### Step 3 (rules): commit — after Step 6's census

```sh
git add engine/src/rules/combat.h engine/src/rules/combat.cpp engine/src/rules/retreat.h engine/src/rules/retreat.cpp \
  engine/src/rules/combat_eligibility.h engine/src/rules/combat_eligibility.cpp engine/src/rules/attack_plan.h \
  engine/src/rules/attack_plan.cpp engine/src/rules/presentation.h engine/src/rules/presentation.cpp \
  engine/tests/melee_dispatch_test.cpp engine/tests/combat_test_util.h <the Step 6 test files> engine/CMakeLists.txt
git commit   # "Stage 16 T4a: 00463840 surprise case routes to 0048c510; order-ladder notice predicate"
```

### Step 4 (shell): failing tests — `engine/tests/order_notice_screen_test.cpp` (new)

Fixtures: the `Harness` + `buildFixtureModel` pattern of `melee_ladder_screen_test.cpp` (Confederate infantry at 505 selecting, Union target at 506), the target in formation 0 for a surprise, `standInLine` for an ordinary control; hoist `drainAllModals` from `battle_screen_test.cpp` (:1740-1760 area) into `battle_screen_test_util.h` and use it from both files.

12. `TEST_CASE("A human melee order on a surprise target shows SURPRISE ATTACK body 21 before resolving; OK resolves it", "[stage16][notice-screen]")` — after `devIssueAttack`: `BattleScreenTestApi::orderNoticeOpen(s)`, `orderNoticeText(s) == kCaughtBritchesDownText`, state and `rngState` unchanged, attacker not fired; Enter → the attack resolves (`units[0].fired`), the result modal sequence opens (`turnModalOpen()`, last entry the result table).
13. `TEST_CASE("No notice on an ordinary target, after a flank WARNING Yes, or on a refused order", "[stage16][notice-screen]")` — ordinary (standInLine) target: the result modal directly; the flank fixture with a surprise target: WARNING, Yes → resolves with no order notice; a refused order (no supply): the refusal modal only.
14. `TEST_CASE("The notice follows the Charge confirm and the Specialist picker", "[stage16][notice-screen]")` — an armed paid Charge on a surprise target: the Charge confirm first; Yes → the order notice; OK → resolution; a Specialist attacker on a two-unit surprise hex: the `0x68` picker first, then the notice.
15. `TEST_CASE("An AI attack on a surprise target shows no order notice (00483e50 audience 3 under autoplay)", "[stage16][notice-screen]")` — AI-controlled current side, `devIssueAttack`: no order notice, the attack resolved, `result.meleeReason == kSurprise`. **Under the P2 fallback** this test instead asserts the notice text is the first entry of the result modal queue and the attack resolved before it (Step 5b).
16. `TEST_CASE("render() draws the open order notice (S10-5 rule)", "[stage16][notice-screen]")` — `installMenuFont`; before: `countIndex(before, 63) == 0`; with the notice open: `countIndex(open, 63) > 100` (the wood frame); after Enter and draining the result modals: `== 0`.
17. `TEST_CASE("A ranged order on a hostile hex whose first occupant was attacked from behind shows NOTICE body 20 before resolving", "[stage16][notice-screen]")` — a Range 5 attacker; the target's opposite byte set for the direction from the attacker (P7); notice `kAttackFromBehindText`; OK resolves.
18. `TEST_CASE("An indirect order shows the notice for its final hex", "[stage16][notice-screen]")` — only if P6 shows `490817` is reached for indirect orders: a forced hit (`FixedRng` as `indirect_fire_screen_test.cpp` does) on a surprise-qualifying hostile hex → `{385, 21}` before resolution; a scatter onto a friendly hex → no notice. Otherwise omitted (count + 18) and the omission recorded with P6's evidence.
19. `TEST_CASE("A real map left-click on a surprise target opens the order notice; OK resolves the attack", "[stage16][notice-screen]")` — the click path (`BattleScreen::handleEvent` → `BattleScreenInput::handleMapLeftClick` → `dispatchAttackOutcome`, `battle_screen.cpp:2043-2053`), using `cwg2::test::leftClickHex` from `battle_screen_test_util.h`: the notice opens, nothing resolved; Enter → resolved and the result modals follow.

### Step 5 (shell): implementation

- [ ] `battle_screen_input.h`: beside `PendingFlankConfirm`:

```cpp
    // 00491260 4915be / 00490430 490817: the ladder's NOTICE / SURPRISE box, shown before the
    // attack executes (the original shows it inside the ladder, before the approach move).
    // Nothing can intervene while it is open; resumption re-checks the snapshots anyway (the
    // Charge / flank precedent).
    struct PendingOrderNotice {
        LadderNotice notice;
        int attackerIdx = -1;
        int targetHexId = -1;                  // the order's target (an indirect order's aimed hex)
        AttackPlan plan;                       // the plan to execute (unused for an indirect order)
        StackTargetChoice choice = StackTargetChoice::kNone;
        bool charge = false;
        int chargeRolls = 0;
        std::optional<IndirectShot> indirect;  // an indirect order resumes through finalizeAttack
        BattleUnit attackerAtRequest;
        std::vector<std::pair<int, BattleUnit>> targetsAtRequest;
        int currentSideAtRequest = 0;
    };
    const std::optional<PendingOrderNotice>& pendingOrderNotice() const { return pendingOrderNotice_; }
    AttackResult resolvePendingOrderNotice();
```

  (member `std::optional<PendingOrderNotice> pendingOrderNotice_;`).
- [ ] `battle_screen_attack.cpp` `proceedWithPlan` (:328-337):

```cpp
    if (!plan.flankWarning) {
        // The notice belongs to code 0 only (the flank path never reaches here with one).
        if (plan.ladderNotice && !model_.aiControlled[size_t(model_.state.currentSide)]) {
            pendingOrderNotice_ = PendingOrderNotice{*plan.ladderNotice, plan.attackerIdx, plan.targetHexId, plan,
                choice, charge, chargeRolls, std::nullopt, model_.state.units[size_t(plan.attackerIdx)],
                targetSnapshots(model_.state, plan.targetHexId), model_.state.currentSide};
            return {};  // synthetic placeholder -- caller checks pendingOrderNotice() first
        }
        return executeAttackPlan(plan, choice, charge, chargeRolls);
    }
```

  (the AI gate is P2's expected result; Step 5b changes it under the fallback). `finishIndirect` (:260-281), only if P6 says `490817` is reached for indirect orders: after the friendly-side test and the stack-choice step, `if (const auto notice = orderLadderNotice(model_.state, unitIdx, <P3's hex>, shot.finalHexId, LadderKind::kRanged, unitTypes_, weapons_, model_.set.map); notice && !aiControlled) { pendingOrderNotice_ = PendingOrderNotice{*notice, unitIdx, shot.aimedHexId, {}, choice, false, 0, shot, …}; return {}; }`. `resolvePendingOrderNotice`:

```cpp
AttackResult BattleScreenInput::resolvePendingOrderNotice() {
    if (!pendingOrderNotice_) return {};
    const PendingOrderNotice pending = std::move(*pendingOrderNotice_);
    pendingOrderNotice_.reset();
    // Port-only defensive path (the Charge / flank precedent): nothing can intervene while the
    // notice is open, but stale state never executes.
    if (model_.state.currentSide != pending.currentSideAtRequest ||
        model_.state.units[size_t(pending.attackerIdx)] != pending.attackerAtRequest ||
        targetSnapshots(model_.state, pending.indirect ? pending.indirect->finalHexId : pending.targetHexId) !=
            pending.targetsAtRequest)
        return rejectAttackPlan({false, kAttackChangedReason});
    if (pending.indirect)
        return finalizeAttack(pending.attackerIdx, pending.targetHexId, indirectOptions(*pending.indirect, pending.choice));
    return executeAttackPlan(pending.plan, pending.choice, pending.charge, pending.chargeRolls);
}
```

  (For an indirect order the snapshot is taken of the final hex's occupants.)
- [ ] `battle_screen.h`: `enum class ModalQueuePurpose { kHalfTransition, kAttackResult, kOrderNotice };`; `void openOrderNotice();`; `onTurnModalDismissed` takes `AppContext&`.
- [ ] `battle_screen.cpp`: `dispatchAttackOutcome` (:1462-1475) gains `else if (input_.pendingOrderNotice()) openOrderNotice();` after the Charge branch. Every attack outcome reaches the screen through this one function — the map left-click (:2043-2053), `devIssueAttack` (:1457-1460, also the AI driver's path), the stack-choice resume (:1289), the Charge confirm (:1459, :1513), the flank confirm (:1487) and the indirect confirm (:1501) — so no other call site needs the branch (re-grep `dispatchAttackOutcome(\|presentAttackResult(` at the T3 tip and list the sites in the evidence); `openOrderNotice()`:

```cpp
void BattleScreen::openOrderNotice() {
    const auto& pending = input_.pendingOrderNotice();
    if (!pending) return;
    modalQueue_.clear();
    pendingAttackTable_.reset();
    modalQueuePurpose_ = ModalQueuePurpose::kOrderNotice;
    modalQueue_.push_back(ladderNoticeBody(pending->notice.bodyId));  // title pinned, not rendered
    openNextModal();
}
```

  `onTurnModalDismissed(AppContext& ctx)` (:1227):

```cpp
    closeModal();
    if (modalQueuePurpose_ == ModalQueuePurpose::kOrderNotice && modalQueue_.empty()) {
        modalQueuePurpose_ = ModalQueuePurpose::kAttackResult;
        dispatchAttackOutcome(ctx, input_.resolvePendingOrderNotice());  // the attack runs now
        return;
    }
    openNextModal();
```

  and its caller (:1809) passes `ctx`. `battle_screen_test_api.h`: `orderNoticeOpen(s)` (= a kTurn modal open with purpose kOrderNotice) and `orderNoticeText(s)`.
- [ ] **Step 5b (only under the P2 fallback):** the AI branch does not pend; `executeAttackPlan`'s result for an AI side carries the notice (`AttackResult::orderNotice`, `std::optional<LadderNotice>`, set by `proceedWithPlan` after the call; resolveAttack never sets it) and `presentAttackResult` pushes `ladderNoticeBody(...)` as the first queue entry, before the retreat notices; the AI driver therefore never sees a pending placeholder. Record the ordering difference (notice after the clips) as a port bound.
- [ ] Build; tests 12–18 green.

### Step 6: Existing assertions this task invalidates (census — edit exactly these)

The surprise case catches every melee fixture whose defender is in formation 0 with outcome code 0 and class 1/2/7–10 (the `BattleUnit::formation` default is 0). Measured at `88c4b9d` with two temporary probes (plan author): the rules switch emulated (reason 2 → `kRearAttack`, rows 1–3 of the determination table keyed on the dispatch) fails **19 tests**; a pending notice emulated in `proceedWithPlan` for every human order on a rear/surprise target fails **3 screen tests** (`charge_screen_test.cpp`), one of which is already in the 19 — **21 distinct tests**. Prefer migrating at a shared fixture builder (e.g. `charge_screen_test.cpp`'s `makeChargeableAttackModel`, `combat_harness_test.cpp`'s harness builder) when every user of that builder is about an ordinary melee; otherwise per test. Migration rule (binding): when the test is about an ordinary melee, call `standInLine(defender)` in its fixture (the smallest change that keeps what the test is about) and change no expected value; when the test is about the rear wrapper or now about a surprise, keep the fixture and re-derive the expected value with a comment citing `48c7cd`/`48c65c`. Stop and report to the coordinator if more than 5 tests need a changed **expected value** rather than a fixture line.

| ctest name (at `88c4b9d`) | File | Expected migration |
|---|---|---|
| resolveAttack: attackerOutcomeKind is kSurrenderDestroy when return-fire casualties alone zero the attacker's men (kMelee dispatch …) | `combat_*_test.cpp` (grep the name) | `standInLine` |
| resolveAttack: CR 0x18 fires for a kMelee attacker whose own predictBreakOutcome resolves kRout … | same | `standInLine` |
| resolveAttack: CR 0x18's own clamp only engages at the floor, -20 … | same | `standInLine` |
| resolveAttack: a kMelee attack where predictBreakOutcome fires changes the aggregate deltas … | same | `standInLine` |
| resolveAttack: cavalry melee forward uses the opponent's prepared cover, while rear forward uses natural | `combat_dispatch_test.cpp:1034` | `standInLine` on the ordinary run's defender |
| resolveAttack: melee defender's HandtoHand return uses natural cover even when dug in | `combat_dispatch_test.cpp:1074` | `standInLine` |
| resolveAttack: presentation dispatch matches the attacker's own weapon range class … | `combat_dispatch_test.cpp:1330` | `standInLine` |
| harness T1: adjacent melee infantry inflict MUTUAL casualties | `combat_harness_test.cpp:133` | `standInLine` |
| harness T3: a dug-in defender takes fewer casualties than in the open | `combat_harness_test.cpp` | `standInLine` |
| harness T5: a fresh healthy defender never auto-destroys on a single hit … | `combat_harness_test.cpp` | `standInLine` |
| harness T6: a retreat lands no closer to the attacker than the defender started | `combat_harness_test.cpp` | `standInLine` |
| harness T7: leader health bands and integrated forced replacement (infantry and HQ) | `combat_harness_test.cpp` | `standInLine` |
| [INV] --grind-unit fix round: a defender wiped to 0 by plain CASUALTIES … | `attack_grind_test.cpp:232` | `standInLine` (the `buildGrindModel` spec gains a formation field) |
| resolveAttack: AttackOptions{charge=true, chargeRolls=3} debits moralePool via units[0] … | `charge_test.cpp` | `standInLine` |
| resolveAttack: melee and rear Charge debit the pre-attack pool and credit unit-zero history | `charge_test.cpp` | `standInLine` on the melee run |
| resolveAttack: AttackOptions.charge skips melee's second exchange when the defender stands fast … | `charge_test.cpp` | `standInLine` |
| resolveAttack: AttackOptions.charge does NOT skip the second exchange when the primary defender retreats … | `charge_test.cpp` | `standInLine` |
| resolveAttack: AttackOptions.charge does NOT skip the second exchange when casualties alone destroy the defender … | `charge_test.cpp` | `standInLine` |
| Approach paid consent Yes and No | `charge_screen_test.cpp:1354` | `standInLine` (rules switch and notice wave; prefer the fixture over dismissing the notice so the test keeps its subject) |
| Direct and approach free Charge | `charge_screen_test.cpp` (notice wave only) | `standInLine` |
| Nonzero attacker binds unit zero pricing and history | `charge_screen_test.cpp` (notice wave only) | `standInLine` |
| T2's own test 4(a) "resolveAttack: meleeReasonOriginal is the first occupant's 00463840 value before marking, while meleeReason keeps today's 0/1" | `melee_log_test.cpp` | **deliberate rewrite**: section (a) now asserts `meleeReason == kSurprise`, `dispatch == kRearAttack`; rename the case to "…meleeReason and meleeReasonOriginal agree from T4 on" |

The emulation keyed rows 1–3 of the determination table on the dispatch, as T4 does; the implementer re-runs the census at the T3 tip and records the actual list. T2's and T3's own tests put their ordinary-melee defenders in line (`standInLine`), so only T2 test 4(a) should join the list. Screen tests that open the new notice unexpectedly fail with "modal open" assertions; they belong in the same census.

### Step 7: Green, mutations, grinds

- [ ] Full suite serial and parallel: **T3 tip + 19** (or 18), 0 skipped.
- [ ] Mutations (full suite each):

| Mutant | Expected killer |
|---|---|
| `meleeDispatchReasonFor`: class set without 7 | T2 test 1; T4 test 4 (KENNES1/2VICKS1 corpus) |
| formation test `!= 1` instead of `== 0` | equivalent on the port's {0, 1} domain (record, as T2) |
| surprise checked before rear | T2 test 3; T4 test 1 (b) |
| `classifyMeleeDispatch`: mark before the rear test | T4 test 1 (b) only if `dir == opp(dir)` could hold — it cannot; record as equivalent and show why |
| `classifyMeleeDispatch`: marking ignores `mark` | T4 test 1 (d) |
| `classifyMeleeDispatch` reads the occupant after `fixupDefenderSet` (slot 0) | T4 test 3 |
| dispatch maps only reason 1 to `kRearAttack` | T4 test 2, test 4 |
| `orderLadderNotice`: body 21 where 48 belongs | T4 test 6 |
| `orderLadderNotice`: the ranged ladder shows 48 | T4 test 6 |
| `orderLadderNotice` uses the attacker's hex instead of `fromHexId` | T4 test 8 |
| `planAttack` sets the notice on a flank-WARNING plan | T4 test 10, test 13 |
| `proceedWithPlan` shows the notice for the AI | T4 test 15 |
| `onTurnModalDismissed` resolves the pending notice before the queue drains | T4 test 12 |

- [ ] **Written prediction (before running the grinds), in `t4/INDEX.md`:**
  - Byte-identical (strict): BULL1 grind, 3VICKS2-ai1, BULL1-ai0, MALVER2-ai1-end1, WASH2-ai1-end1 (no melee); HARDEE1 grind and its Charge run, ANTI5 and its Charge run, 2FRED1, 3VICKS3H, 2VICKS5, HARDEE2, VICKS1, MCDL1, GETTY1 (every melee line has reasonOriginal 0, so the dispatch, the RNG stream and every value stay; the notice predicate draws nothing). AI runs: the screenshots stay identical if P2 holds (no modal for the AI); under the P2 fallback a run whose last attack was a surprise ends with a modal open — none of the strict runs has one.
  - Changed: KENNES1 2012, KENNES1 2013, 2VICKS1 (seeded), 2VICKS2-ai0-end1 and SHILOH1-ai0-end1 (AI). On each line whose `reasonOriginal` is 2: `ATK|…|kind=melee` → `kind=rearAttack`; `MELEE|…|reason=0` → `reason=2`; forward firepower gets the scale-down (attackers class 1 or 2: ×1/3 before rounding; record each attacker's class), so defender casualties drop to roughly a third (severity is close to linear below the 0.5 cap); the defender leader roll gets +0.05 (DRAFTING DECISION 3); `coverRearState` = 1 on the predictor and the morale check (record `ao` and the outcome), no CR 0x18 (only matters when `ao` = 2). Every later line of the same run can shift through the RNG stream (fewer casualties → smaller hot-lead N → fewer stat draws) and, in the AI runs, through changed AI decisions; attribute each by the first earlier line whose draw count changed. The seeded grinds may run more attacks before the defender retreats (smaller casualties).
- [ ] Run the 21 commands; compare against T3's `grinds/<tip>/`; attribute every difference per the procedure (probe: print `reason`, the forward `scaleDownFlag`, `fp` and the leader-roll threshold for the first differing attack at base and head).

### Step 8: Size check and commits

Budget: `combat.cpp` ≤ T3 tip + 10; `combat_eligibility.cpp` ≤ 260 (230 + ~25); `attack_plan.cpp` ≤ 165; `presentation.h` ≤ 260; `battle_screen_attack.cpp` ≤ 420; `battle_screen.cpp` ≤ T3 tip + 30; `battle_screen_input.h` + ~25. Record actuals.

Commits (rules first; the shell commit builds on it):

```sh
# T4a -- see Step 3 (rules dispatch + predicate + census)
git add engine/src/shell/screens/battle_screen_input.h engine/src/shell/screens/battle_screen_attack.cpp \
  engine/src/shell/screens/battle_screen.h engine/src/shell/screens/battle_screen.cpp \
  engine/src/shell/screens/battle_screen_test_api.h engine/tests/order_notice_screen_test.cpp \
  engine/tests/battle_screen_test_util.h engine/tests/battle_screen_test.cpp engine/CMakeLists.txt
git commit   # "Stage 16 T4b: the order notice (20/21/48) before resolution, melee and ranged ladders"
```

If the coordinator wants the dispatch and the notices reviewed apart, T4a may itself be split into "dispatch switch" (Step 2's `classifyMeleeDispatch` + `resolveAttack` + census + tests 1–4) and "notice predicate" (`orderLadderNotice`, `ladderNotice`, texts, tests 5–11); both are behaviour commits (the first changes the grinds, the second does not).

### Reviewer checklists

**Spec reviewer (bytes to re-derive before code):** P1–P7 above; the dispatch steps and the class set; the notice ids per ladder; the five strings against `re/export-resources`; that `classifyMeleeDispatch` runs before `fixupDefenderSet` in `resolveAttack`; that the notice is evaluated in the pre-move state with the attack-from hex; the AI-seat behaviour against P2's result; the census rule applied (no expected value changed without a re-derivation).
**Quality reviewer:** one predicate (`meleeDispatchReasonFor`) under both the dispatch and the notice — no second copy of the class set; `orderLadderNotice` has no `BattleState&` (non-const) parameter; the pending-notice path mirrors the flank-confirm path without copying its stale check (factor a shared `snapshotStillCurrent(...)` if the two bodies are identical); `drainAllModals` hoisted, not duplicated; `standInLine` used everywhere the census migrated a fixture (no inline `formation = 1` with a repeated comment); texts live only in `presentation.h`.

---

## DRAFTING DECISIONS (for the coordinator)

1. **Log fields appended.** The `MELEE|`/`GRIND-MELEE|` lines keep the spec's example field order and append `|n=<defender count>|charge=<0|1>` (spec (c) asks predictions to use "hex counts", and a Charge is the exchange-2 trigger). `AttackResult` gains `defenderCount` for it. Alternative: the spec's ten fields only.
2. **Grind test helpers.** T2's grind tests copy `buildGrindModel`/`Fixture` from `attack_grind_test.cpp` into `melee_log_test.cpp`'s anonymous namespace; if the quality reviewer prefers, they are hoisted into `combat_test_util.h` (two consumers). Alternative: put T2's grind tests into `attack_grind_test.cpp` itself.
3. **Leader-roll rear bonus in the interim.** From T3 the +0.05 is keyed on the wrapper (`spec.coverRearState`), so from T4 a surprise attack gets it like a rear attack, until T5 pins `00462a60`/`00462b80`. Alternative: key it on `meleeReason == kRear` (surprise without the bonus) — but that is wrong under either pin outcome for one of the two cases, whereas the wrapper key is right if `00462b80` reads `DAT_004ee810`.
4. **The wrapper switch stays in T4** (determination above). Alternative: T4 lands only the predicate, the log field, the marking and the notices, and T5 switches the dispatch — rejected because no effect of the switch is rewritten by T5.
5. **`meleeReasonOriginal` kept after T4** as a diagnostic equal to `meleeReason`, so the log's field order never changes mid-stage; T9 decides whether to drop it. Alternative: delete it in T4 and print `reasonOriginal=` from `meleeReason`.
6. **`GrindRequest` fold.** T2 folds `runAttackGrind`'s four trailing run parameters plus the new `charge` into `GrindRequest` (the S14-2 posture applied to a fifth parameter). Alternative: a fifth trailing `bool charge` parameter.
7. **S15-D34 in T3 (commit T3e).** The ledger trigger fires on T3's split of `resolveMoraleOutcome`, so T3 pays it, touching `applyCasualtySeverity`'s and `rollLeaderCasualty`'s signatures (18 call sites) and deleting one save test. It is neutral and separately committed; the coordinator may defer it to a later touch (the count is then T2a tip + 9).
8. **`attack_steps.{h,cpp}`** is a new translation unit holding the per-shot primitives both bodies share, so T3 does not leave the forward loop and the return shot written twice. Alternative: keep the ranged body untouched in `combat.cpp` and copy the shared parts into `melee_resolution.cpp` (shorter T3, duplicated code until T5).
9. **The CR 0x18 site stays in the epilogue in T3**, reading `result.attackerSlotOutcome`, because it must follow the Charge's `units[0].historyStat` credit to stay byte-identical when the attacker is `units[0]`; T7 deletes it, T8 re-adds it inside exchange 2.
10. **`orderLadderNotice`, not `meleeLadderNotice`.** The spec names the predicate `meleeLadderNotice`; owner ruling 5 extends it to the ranged ladder, so the plan names it `orderLadderNotice` with a `LadderKind` parameter. Alternative: keep the spec's name.
11. **The notice is computed by `planAttack`** (`AttackPlan::ladderNotice`), at plan time, so it is evaluated in the pre-move state exactly where the original's ladder runs, for human and AI alike, and the flank-WARNING exclusion falls out of the plan. Alternative: compute it in the shell's `proceedWithPlan`.
12. **The notice is shown before resolution for a human** (spec B1 "immediately before `finalizeAttack`", engineering decision 16 "shown before resolution; no new modal kind"): a pending state like the flank confirm, displayed through the existing `ModalKind::kTurn` `NoticeBox` with a new `ModalQueuePurpose::kOrderNotice`, and the attack executes on OK. This reuses the modal kind (no S10-5 fold entry) but still gets a render test. Alternative: queue the notice as the first entry of the attack-result modals (after the clips) — simpler, but shows it after the combat instead of before.
13. **Titles are pinned but not rendered** (382 "NOTICE", 385 "SURPRISE ATTACK !!!"), following the established precedent (`kFlankWarningText`'s title 383, the trapped-unit notice): `NoticeBox` has no title field. Body 21 does not say "surprise", so the player loses that word. Alternative: render the title as the first body line of these two notices only (or add a title field to `NoticeBox` for every modal — a wider change).
14. **The ranged notice vs the `0x69` picker order** (T-pin P6): if the original shows the notice before the picker, the port keeps its order (picker first, then the notice) and records a port bound rather than restructuring `resolveOrDeferStackChoice`.
15. **T4's census migrates fixtures with `standInLine` (formation 1)** rather than changing expected values, with a stop-and-report threshold of 5 changed expected values (21 tests measured — 19 from the rules switch, 2 more from the pending notice — all fixture-only by inspection of their subjects, plus T2's own test 4(a), rewritten deliberately).
16. **T2a's replay test is hidden (`[.]`)** until T5–T7 enable it, so it neither counts nor fails the suite before the faithful sequence exists; it reuses `rules_test::ScriptedRng`.

## Contradictions found in the spec or notes

- **C1 — the surprise lines in the standard runs.** The spec's task table (T4 row) says the lines that switch are "the KENNES1 and 2VICKS1 grinds; 2FRED1 does not switch". Measured at `88c4b9d`, the two new AI runs **2VICKS2-ai0-end1** (both melee lines, hex 4315: a battery in formation 0 listed first; one line is a Charge) and **SHILOH1-ai0-end1** (its single, Charged melee line, a class-1 defender in formation 0) also have `reasonOriginal` 2 and will switch. T4's prediction includes them.
- **C2 — "every existing line byte-identical" (spec (a)).** True for the lines themselves, but the HARDEE1 grind stdout and the 2VICKS5 log are not byte-identical files after T2 (they gain the new lines); the plan defines the "new-lines-only" comparison level for exactly those two artifacts.
- **C3 — unpinned melee behaviours.** At `88c4b9d` no test kills four mutants of today's melee path (rear forward scale-down, leader-roll rear bonus, predictor and morale `coverRearState`) nor the melee attacker's hot-lead from the return shot (survivors table in T3). The spec's T3 says "all 1474 tests" prove neutrality; they do not cover these, so T3 adds characterization tests first.
- **C4 — engineering decision 16 vs "shown before resolution".** "No new modal kind" and "shown before resolution" are both satisfiable only by deferring the attack behind the existing `NoticeBox` (DRAFTING DECISION 12); the spec's "queues it with the existing NoticeBox immediately before `finalizeAttack`" reads as that.
- **C5 — fixture blast radius of the surprise case.** The spec does not mention that `BattleUnit::formation` defaults to 0, which makes most synthetic melee defenders surprise targets after T4; 19 existing tests fail (Step 6).
- **C6 — the ranged notice's target hex.** The spec (B1) speaks of the ranged path's attack-from hex as the open question; the decomp also shows the ranged call takes the post-scatter `*param_2` as its target, so an indirect order's notice follows its final hex (T-pin P3/P6, test 18).

- **C7 — the oracle fit vs the replay design (T2a).** `oracle-fit/INDEX.md` (appeared as this plan was committed) reports that one faithful `0048aba0` exchange reproduces every a2–a5 delta exactly, at Beginner (p = 65) and day phase (boost 0), "with the stat roller's per-call `srand(0)`". If the stat roller reseeds per call, its draws are not free variables to be "solved" (spec T2a item 4 and Step 4 above) — they are fixed by the reseed, and the port's `rollStatDamage` would need the same reseed for the replay to be exact (a fidelity question in its own right, outside part A). It also reports that a3 is exact only from an inferred start state (+5 stat7 / +5 stat8 for 2021 across the turn boundary between the a2 and a3 dumps, mechanism not established), so "build the state from the previous dump" fails for a3 as written. The coordinator's amendment of T2a must settle both before dispatch.

## Questions for the owner

None. (DRAFTING DECISION 13 — whether to render the "SURPRISE ATTACK !!!" title — is the closest to a fidelity choice; the plan follows the existing no-title precedent and leaves it to the coordinator.)

