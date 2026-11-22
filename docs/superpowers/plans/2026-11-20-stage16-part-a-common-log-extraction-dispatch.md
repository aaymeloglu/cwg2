# CWG2 Stage 16 — Melee Resolution: Implementation Plan (Part A — common section, T2, T2a, T2b, T2c, T2d, T3, T4)

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Resolve a melee attack as the original's two melee wrappers do, `0048aba0` (ordinary) and `0048c510` (rear or surprise), closing #44, #46, #47 and the melee halves of #50 and #52. Part A builds the measuring instruments (T2), commits the owner's oracle as a fixture with a staged replay test (T2a), ports the fixed stat-damage roller for every caller (T2b, owner ruling 7) and the two firepower terms — term1 reads stat9 (T2c) and the defenses-this-turn discount with its new per-unit state (T2d, owner ruling 8) — extracts melee resolution into its own translation unit without changing behaviour (T3), and ports the `00463840` dispatch with its surprise case and the order-time notices 20/21/48 (T4).

**Architecture:** T2 adds diagnostic `AttackResult` fields, a `MELEE|` combat-log line and a `GRIND-MELEE|` grind line after each melee line (every existing line unchanged), the pure `00463840` predicate as a diagnostic, and `--grind-charge`; it records the Stage 16 grind baseline. It also records every stat-decrement call (`DEC|` / `GRIND-DEC|` lines) so later stat predictions are exact. T2a commits the oracle fixture, a passing f(N) check and a staged replay test behind a null-default firepower/leader test seam. T2b replaces the mt19937 stat rolls with one pure `rules/stat_roller.{h,cpp}` (the original's `srand(0)`-per-call `00466b80`) used by every caller and removes the dead `Rng` plumbing. T2c makes `00466190` read stat9. T2d adds `BattleUnit::defensesThisTurn` (`+0xcc`), its increment and reset, `00466590`'s term5 and save format version 3. T3 splits `FirePowerContext::isReturnFire` into `formula` and `scaleDownFlag`, moves the retreat declarations to `rules/retreat.h`, splits `resolveMoraleOutcome`, gives the relocation functions an explicit attacker hex and an int slot outcome, factors the per-shot steps both bodies share into `rules/attack_steps.{h,cpp}`, and moves the melee path of `resolveAttack` into `rules/melee_resolution.{h,cpp}` as `resolveMeleeAttack(MeleeContext&)`, parameterised by `MeleeWrapperSpec` — byte-identical on every grind. T4 replaces `checkRearAttack` with `classifyMeleeDispatch` (all three results), routes result 2 to the `0048c510` wrapper, and adds the order-time notice (rules predicate in the ladders, shell `NoticeBox` before resolution, ranged ladder included per owner ruling 5). Part B (T5–T8, written after T3 lands against the real extracted file) and Part C (T9 close-out) follow.

**Tech Stack:** C++20 (`engine/CMakeLists.txt:4`), CMake, Catch2 v3.7.1 / ctest, Python 3 RE validators, the original PE `gamefiles/WIN95/Cwg2.exe` and its decompilation (`re/export/decomp`), the shipped corpus (`iso/CWG2DATA`); SDL2 through sdl2-compat.

**This plan is in parts.**

| Part | File | Tasks |
|---|---|---|
| A (this file) | `docs/superpowers/plans/2026-11-20-stage16-part-a-common-log-extraction-dispatch.md` | COMMON section (every brief is cut from it), T2, T2a, T2b, T2c, T2d, T3, T4 |
| B | written after T3 lands | T5–T8 (exchange-1 fire, defender resolution, attacker outcome / relocation / capture / gate, exchange 2) |
| C | written with B | T9 close-out |

T0 (baseline) and T1 (notes-only pins) are done. Parts B and C reuse this file's COMMON section verbatim; where they need a name this part introduces, they use "Names this part introduces" and T3's "Interface handed to part B".

---

## Approval, inputs and evidence boundary

Read in full before any task:

- The approved spec, binding: `docs/superpowers/specs/2026-11-20-cwg2-stage16-melee-resolution-design.md` (on `stage16` at `e630606`; amendments 1 and 2 included — amendment 2 adds owner rulings 7 (fixed roller) and 8 (the two fire terms), tasks T2b–T2d, the revised T2a, the (c2) test table and engineering decisions 18–22). Owner rulings 1–8 are binding; "Engineering decisions" 1–22 are the spec author's and stand unless the coordinator overrules them.
- T1 pins: `re/notes/combat.md` section "Stage 16 T1 pins — melee and ranged wrapper resolution (2026-11-20)" (lines 7617–8499 at `88c4b9d`; Q1–Q18, "Disagreements adjudicated", "Decision-affecting findings", "Open after T1"). **It governs over the four lane files.** `re/notes/orders.md` "Success-path notices (Stage 16 T1 pins, 2026-11-20; combat.md Q2)" (lines 3065–3077) holds the notice table. Every original-behaviour claim below cites its address and Q number from there.
- Wrong code comments to correct, by task: `re/export/stage16-evidence/t1/notes/wrong-code-comments.md` (15 rows, lines at `05f5f1e` = `88c4b9d` for the engine tree) and the spec table "Wrong code comments, by task".
- Raw evidence (gitignored, durable, read-only): `/Users/aaymeloglu/git/cwg2/re/export/stage16-evidence/` (`t1/A`, `t1/B`, `t1/V-melee`, `t1/V-ranged`, `t1/notes`, `oracle-fit/INDEX.md` — the exact oracle fit of a2–a5 (F1 dump decode, F2 the fixed roller and `rng0-table.txt`, F3 the fire terms, F4 men/order/supply, F5 the replay; `f2-table.md` is the per-call decrement table, `morale_check.py` the stat9 calibration) — binding input for T2a–T2d); decomp shards `/Users/aaymeloglu/git/cwg2/re/export/decomp/` (`00463840_combat_DrlCheckRearAttack.c`, `00490430_FUN_00490430.c`, `00491260_combat_DrlCanWeAttack.c`, `00483e50_FUN_00483e50.c`); resource strings `/Users/aaymeloglu/git/cwg2/re/export-resources/string_*.txt`; the owner's 2026-07-31 dumps `/Users/aaymeloglu/git/cwg2/re/extracted/dyntrace-oracle-w3/`.
- Baseline at `05f5f1e` (engine tree identical at `88c4b9d`): `/Users/aaymeloglu/git/cwg2/re/export/stage16-evidence/baseline/INDEX.md` and `commands.txt` — 1474 tests, the seven grinds, hashes.
- Model and house style: `docs/superpowers/plans/2026-11-18-stage15-part-a-common-and-attack-ladder.md` (its COMMON section and its "Coordinator rulings" are the precedent this plan follows); ledger `docs/superpowers/QUALITY-LEDGER.md`.

Line numbers in this plan are at `88c4b9d` (the engine tree is identical at `e630606`). T2–T2d edit `combat.cpp`/`combat.h` before T3, so T3's and T4's line numbers are "at `88c4b9d`" and shift by those tasks' insertions; the function named beside each is the binding anchor. T3 moves code into new files; from T4 on, line numbers in `combat.cpp` are "the T3 tip's" and the plan names the function, which is the binding anchor. Measurements quoted as "measured at `88c4b9d`" were taken by the plan author in worktree `.claude/worktrees/stage16-plan-a` with a temporary, uncommitted probe (the `00463840` predicate printed per melee attack, and a Charge switch in the grind); the probe was reverted before this file was committed.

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

New tests use the tag `[stage16]` plus a lane tag (`[log]`, `[dispatch-reason]`, `[oracle]`, `[roller]`, `[fire-terms]`, `[extraction]`, `[dispatch]`, `[notice]`, `[notice-screen]`; the staged replay tests `[.][oracle-replay-t5]`, `[.][oracle-replay-t6]`, `[.][oracle-replay]`); original-data tests also carry `[corpus]` and use `cwg2::test::corpusDataRoot()`. Register each new test `.cpp` in `add_executable(cwg2_tests ...)` (`engine/CMakeLists.txt:104`) and each new rules source in `add_library(cwg2_rules ...)` (`engine/CMakeLists.txt:38`). Focused runs (verify the filter matches cases before relying on it): `./engine/build/cwg2_tests '[stage16]'`, `'[stage16][log]'`, `'[stage16][extraction]'`, `'[stage16][dispatch]'`, `'[stage16][notice-screen]'`.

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
- **New-lines-only (T2 alone; coordinator ruling C2):** an artifact passes when, after deleting every line that **starts with** one of the four new prefixes `MELEE|`, `DEC|`, `GRIND-MELEE|`, `GRIND-DEC|`, the remaining file is byte-identical (`cmp`) to the base artifact — same lines, same order, same bytes, same trailing newline. Command: `grep -v -E '^(MELEE|DEC|GRIND-MELEE|GRIND-DEC)\|' <artifact> | cmp - <base artifact>`. No other line may be added, removed, reordered or changed. At `88c4b9d` this applies to every artifact that holds an attack: the HARDEE1 and BULL1 grind stdouts and the MALVER2-ai1-end1, WASH2-ai1-end1 and 2VICKS5-ai0-end1 logs (and every new run); 3VICKS2-ai1 and BULL1-ai0 hold no attack and stay strict, as do every `.ppm`, `.exit` and substituted `.stderr`.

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
- **Size check.** Each task ends by recording `wc -l` for every touched file on ledger watch: `engine/src/rules/combat.cpp` (2267 at `88c4b9d`; S11-4: must not grow net over the stage, T3 must shrink it), `engine/src/rules/combat.h` (1410), `engine/src/shell/screens/battle_screen.cpp` (2303), `engine/src/shell/screens/battle_screen_attack.cpp` (376), `engine/src/shell/screens/battle_screen_input.cpp` (413), `engine/src/shell/screens/battle_hud.cpp` (1175), `engine/src/rules/orders.cpp`, `engine/src/shell/save_file.cpp`, plus the files the task creates.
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
| S9-2 | save format | six points per field | **T2d** (`defensesThisTurn`, format v3): all six points |
| S15-B16 | `retreat.cpp` (`rollFoundBranchStats`) | found-branch roll draw order; difficulty-2 +15 term | T2b makes the draw-order half moot (no stream draws); the +15 term stays WATCH |

## COMMON — file-structure map (part A)

| File | Status | Tasks | Responsibility |
|---|---|---|---|
| `engine/src/rules/stat_roller.h`, `stat_roller.cpp` | **new** (T2b) | T2b; every later stat decrement | `StatDamageMode`, `statDamageSuccessProbability`, `statRollValue`, `statRollSuccesses`, `rollStatDamage` |
| `engine/src/rules/fire_estimate.{h,cpp}`, `ai_planner.cpp`, `battle_hud.cpp` | modify | T2c (term1; difficulty if pinned), T2d (term5 in the enemy estimate) | |
| `engine/src/rules/turn.cpp`, `battle_state.h` | modify | T2d (`defensesThisTurn`, the reset; DD 18 attacked-from clear) | |
| `engine/src/shell/save_file.{h,cpp}`, `battle_screen.cpp` (`buildSaveGame`), save fixture/equality helper | modify | T2d (v3) | |
| `engine/src/rules/orders.{h,cpp}` | modify | T2 (log parameter), T2b (roller callers, `Rng` removal, fatigue flag) | |
| `engine/src/shell/notice.{h,cpp}` | modify | T4 (`setTitle`) | |
| `engine/tests/stat_roller_test.cpp` | **new** (T2b) | T2b | roller and oracle per-call tests |
| `engine/src/rules/combat.h` | modify | T2 (`MeleeDispatchReason`, `DecrementRecord`, `meleeDispatchReasonFor`, `AttackResult` fields), T3 (`FirePowerFormula`, `FirePowerContext` split, `scaleDownFlagFor`; retreat declarations out), T4 (`classifyMeleeDispatch` replaces `checkRearAttack`) | |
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
| `DecrementSource`, `DecrementRecord`, `DecrementLog`, `AttackResult::decrementLog`, `decrementLogFields` | the per-call decrement record and its `DEC|`/`GRIND-DEC|` formatter | T2 | `combat.h`, `combat_log.h` |
| `AttackTestSeam`, `AttackOptions::testSeam` | the oracle replay's injection (firepower per shot, no-leader-hit) | T2a | `combat.h` |
| `statRollValue`, `statRollSuccesses`, `rollStatDamage(current, n, p, mode)` | the fixed roller | T2b | `stat_roller.h` |
| `BattleUnit::defensesThisTurn` | roster `+0xcc` | T2d | `battle_state.h` |
| `NoticeBox::setTitle`, `NoticeBox::title` | optional title | T4 | `notice.h` |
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
**Files:** modify `engine/src/rules/combat.h` (after `checkRearAttack` :290: the enum and predicate; `AttackResult` :1145-1329: the new block before `};` :1329), `engine/src/rules/combat.cpp` (after `checkRearAttack` :249: the predicate; `resolveAttack` :1589-1605, :1619, :1660, :1831, :2263: the fields), `engine/src/rules/presentation.h` (after `CombatDispatch` :37-42: `isMeleeDispatch`), `engine/src/shell/combat_log.h` (after `outcomeKindStr` :61), `engine/src/shell/combat_log.cpp` (`logAttack` :77-110), `engine/src/shell/attack_grind.h` (:15-86), `engine/src/shell/attack_grind.cpp` (:83-119, :192-239), `engine/src/main.cpp` (:301-310 area, :831-834), `engine/tests/attack_grind_test.cpp` (the seven call sites :150, :183, :216, :255, :283, :322, :373), `engine/CMakeLists.txt` (:104); for the decrement record also `combat.h` (:91-175, the decrement package declarations), `combat.cpp` (`applyTerrainStatDamage` :88-112, `applyHotLeadStatDamage` :114-147, `resolveAttack`'s `applyDecrement` lambda :1698-1702 and the hot-lead call :1954, the `prepareAttackFormation` call :1553), `retreat.cpp` (`rollFoundBranchStats` :207-221; `RetreatRollInputs` in `combat.h` :1081-1085), `orders.h`/`orders.cpp` (`prepareAttackFormation`, `applyFormationChange`'s fatigue call :466-469); create `engine/tests/melee_log_test.cpp`.
**Ledger:** none paid. S15-Q7 not triggered (a grind input, not a rules Charge spelling).
**Contract:** no behaviour change. Every T0 artifact without an attack is strict; every artifact with an attack passes "new-lines-only" (COMMON). Test count **1474 + 12 = 1486**.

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

The decrement record (spec "Verification design" (a), engineering decision 22): one `DEC|` line per stat-decrement **call** of the attack, every dispatch, in call order, and one `GRIND-DEC|` line per call in the grind:

```
DEC|t<turn>h<half>|unit=<idx>|src=<terrain|hotlead|found|form>|kind=<3|4|5|2>|stat=<7|8>|n=<N>|p=<p>|<before>-><after>
GRIND-DEC|i=<i>|unit=<idx>|src=<…>|kind=<…>|stat=<7|8>|n=<N>|p=<p>|<before>-><after>
```

| Field | Meaning |
|---|---|
| `src` | `terrain` = `00466870` (health, stat 8) / `00466730` (org, stat 7), `applyTerrainStatDamage` kinds 3/4; `hotlead` = `004674e0` (health) / `00467640` (org), `applyHotLeadStatDamage`; `found` = `004671a0` (stat 8) / `00467340` (stat 7), `rollFoundBranchStats` (kind 5); `form` = the attack-time reform's formation fatigue (`applyTerrainStatDamage` `kFormFatigue`, kind 2, via `prepareAttackFormation`) |
| `n` | the trial count passed to the roller **including** the day-phase boost; a call the port skips because N ≤ 0 or the terrain does not resolve is still recorded, with `n=0` and `before == after` (the original calls `00466b80` even with N = 0, spec "The fixed roller") |
| `p` | `statDamageSuccessProbability`'s value for that call |
| `before->after` | the stat before and after the call |

Order of lines after a resolved attack: `ATK|`, then (melee only) `MELEE|`, then every `DEC|`, then the `BRK|` lines. In the grind: `GRIND|`, `GRIND-MELEE|` (melee only), every `GRIND-DEC|`. At T2 the terrain pair still logs org then health (today's order, `combat.cpp:100`); T2b flips it to the bytes' health-then-org.

The `MELEE|` line follows its `ATK|` line immediately (before any `DEC|` or `BRK|`); it is written only for `kMelee`/`kRearAttack`. The `GRIND-MELEE|` line follows its `GRIND|` line immediately, only for a melee dispatch, never after a `REJECTED` line. Fields `n` and `charge` are appended after the spec's example (DRAFTING DECISION 1). The `# grind-unit` header gains ` charge=1` only when `--grind-charge` is given (so every existing header is unchanged).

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
10. `TEST_CASE("The decrement helpers append one record per call, an N = 0 call included", "[stage16][log]")` — `applyTerrainStatDamage` (kind 3) on a hex whose O-Defend column is 0 and H-Defend 8: two records, the org one `n=0` and unchanged, the health one `n=4` (8 × 0.5) with `after == before − <roll count>`; `applyHotLeadStatDamage` with severity 0: two `n=0` records; `rollFoundBranchStats` through `resolveMoraleOutcome` on a free retreat: two `src=found` records (stat 8 then stat 7, `RetreatRollInputs::log`); a null log pointer records nothing and changes nothing else (the same seed gives the same stats).
11. `TEST_CASE("resolveAttack's decrementLog lists every stat-decrement call in call order, for every dispatch", "[stage16][log]")` — a melee (defender terrain pair + hot-lead pair, attacker hot-lead, attacker terrain pair, today's exchange-2 re-rolls on the defender and the attacker: 16 records for one defender, in today's order) and a `kRangedMutual` attack (defender pair ×2, attacker terrain pair: 6 records); a melee whose attacker reforms first: `src=form` records lead; every record's `after` equals the unit's stat when read back in order.
12. `TEST_CASE("CombatLog and the grind print DEC| and GRIND-DEC| lines field for field, after MELEE| and before BRK|", "[stage16][log]")` — a hand-built result with two records gives exactly `DEC|t3h1|unit=1|src=terrain|kind=3|stat=8|n=4|p=65|62->58` and a second literal line in place; `runAttackGrind` on the melee fixture prints `GRIND-DEC|i=1|…` lines after `GRIND-MELEE|i=1|…` and before `GRIND|i=2|…`; their count equals `result.decrementLog.size()`.
9. `TEST_CASE("--grind-charge reaches resolveAttack as a Charge", "[stage16][log]")` — `GrindRequest{.defenderRosterId = 38, .attackerRosterId = 9, .attacks = 2, .seed = 1, .charge = true}` on the melee fixture: header ends with ` charge=1`; every `GRIND-MELEE|` line ends with `|charge=1` and, while the defender stands, has `exch=1`; the same request with `.charge = false` gives `exch=2` and `charge=0`.

Red: tests 1–4 and 10–11 fail to compile without the declarations — add `MeleeDispatchReason`, `meleeDispatchReasonFor` (stub returning `kOrdinary`), `DecrementRecord`/`DecrementLog`, the defaulted log parameters (recording nothing) and the result fields first (record the red build), then they fail on their assertions; 5–9 and 12 fail on their assertions.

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

- [ ] **The decrement record.** `combat.h`, beside `StatDamageMode` (:91):

```cpp
// One stat-decrement call (Stage 16 T2; engineering decision 22): what the original's 00466b80
// was asked to do and what it did. `n` includes the day-phase boost; a call the port skips
// (N <= 0, unresolved terrain) is recorded with n = 0 (the original calls 00466b80 with N = 0).
enum class DecrementSource { kTerrain, kHotLead, kFoundBranch, kFormFatigue };
struct DecrementRecord {
    int unitIdx = -1;
    DecrementSource source = DecrementSource::kTerrain;
    int kind = 0;   // 3 defender / 4 attacker (terrain, hot-lead), 5 found branch, 2 formation fatigue
    int stat = 7;   // 7 (org, +0x74) or 8 (health, +0x78)
    int n = 0;
    int p = 0;
    int before = 0;
    int after = 0;
    bool operator==(const DecrementRecord&) const = default;
};
using DecrementLog = std::vector<DecrementRecord>;
```

  `applyTerrainStatDamage` and `applyHotLeadStatDamage` gain a trailing `DecrementLog* log = nullptr` (defaulted so the 33 `attrition_test.cpp` sites stay untouched until T2b rewrites them; T2b removes the `Rng&` before it). Each pushes one record per pair member it reaches, before its `continue` for an unresolved or non-positive N (`n = 0`, `before == after`). `RetreatRollInputs` (`combat.h` :1081) gains `DecrementLog* log = nullptr;` and `rollFoundBranchStats` records its two calls (kind 5). `prepareAttackFormation` and `applyFormationChange` (`orders.h`) gain a trailing `DecrementLog* log = nullptr` forwarded to the `kFormFatigue` call (kind 2). `AttackResult` gains `DecrementLog decrementLog;` (in the Stage 16 block); `resolveAttack` passes `&result.decrementLog` to its `prepareAttackFormation` call (:1553), its `applyDecrement` lambda (:1698-1702), the melee attacker hot-lead (:1954) and its `RetreatRollInputs` (:1787). Everything is a log; no value or draw changes.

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
    for (const DecrementRecord& d : result.decrementLog) writeLine("DEC|" + stamp + "|" + decrementLogFields(d));
```

  with `decrementLogFields` declared beside `meleeLogFields` (`combat_log.h`) and defined in `combat_log.cpp`:

```cpp
std::string decrementLogFields(const DecrementRecord& d) {
    static constexpr const char* kSrc[] = {"terrain", "hotlead", "found", "form"};
    return "unit=" + std::to_string(d.unitIdx) + "|src=" + kSrc[static_cast<int>(d.source)] +
           "|kind=" + std::to_string(d.kind) + "|stat=" + std::to_string(d.stat) + "|n=" + std::to_string(d.n) +
           "|p=" + std::to_string(d.p) + "|" + std::to_string(d.before) + "->" + std::to_string(d.after);
}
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
        for (const DecrementRecord& d : result.decrementLog)
            out.lines.push_back("GRIND-DEC|i=" + std::to_string(i) + "|" + decrementLogFields(d));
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

- [ ] Build 0 warnings; full suite serial and parallel **1486/1486**, 0 skipped; RE checks; `git diff --check`.

### Step 6: Grinds and the Stage 16 baseline

- [ ] Run all **21** commands for the head into `re/export/stage16-evidence/t2/grinds/<head>/`.
- [ ] Seven T0 runs: strict for 3VICKS2-ai1 and BULL1-ai0 (no attack); new-lines-only (COMMON definition) for the HARDEE1 and BULL1 grind stdouts and the MALVER2, WASH2 and 2VICKS5 logs. Every `.ppm`, `.stderr` (after substitution) and `.exit` is strict. Also check, per artifact, that the number of `DEC|`/`GRIND-DEC|` lines per attack matches the call count the port makes for that dispatch (melee today: 4 per defender, plus 2 attacker hot-lead when the return shot ran, 2 attacker terrain, and the exchange-2 re-rolls' 4 + 4; `kRangedMutual` and `kShortNoReturn`: 4 per defender plus 2 attacker terrain; plus 2 per found branch and 2 per reform; `n=0` entries included).
- [ ] Twelve non-Charge new runs: the same comparison against Step 1's pre-T2 reference of the same run (new-lines-only for stdout/log, strict for everything else).
- [ ] Count check against the table "What each run contains" (COMMON): per run, the number of `GRIND-MELEE|` / `MELEE|` lines, their `reasonOriginal`, `n` and `charge` values, and the `CHARGE|` count. Expected `exch`: 2 on every non-Charge melee line; on a Charge line 1 while the defender stood (outcome none) and 2 on the line where it retreated (today's `chargeStandFastSkip`). Expected `attHex`: H0 = H1 on every line (HARDEE1 6855, KENNES1 509, 2VICKS1 3200, 2FRED1 1410, 3VICKS3H 4114, ANTI5 3108). Any mismatch with the table is a finding for the coordinator before T2 closes (the table was measured with a probe, not with T2's code).
- [ ] Write `re/export/stage16-evidence/t2/INDEX.md` as **the Stage 16 baseline index**: per run, sha256 of the stdout/log, `DEC|` line count, melee line count, `kind=` per melee line, `reason`/`reasonOriginal`/`n`/`ao`/`exch`/`charge` per melee line (a table per run), the `CHARGE|` count, attacks run and the stop reason; and `commands.txt` (21 lines) plus `grinds.sh`. From T3 on, "the base" for every run is the previous task's `grinds/<commit>/`.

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
| `applyTerrainStatDamage`: no record for an `n=0` member | test 10 |
| `rollFoundBranchStats`: records stat 7 before stat 8 | test 10 |
| `logAttack`: `DEC|` lines after the `BRK|` lines | test 12 |
| `resolveAttack`: `prepareAttackFormation` called without the log | test 11 (reform section) |

### Step 8: Size check and commit

Budget: `combat.h` ≤ 1465 (1410 + ~50), `combat.cpp` ≤ 2320 (2267 + ~50; T3 removes far more), `combat_log.cpp` ≤ 180, `attack_grind.cpp` ≤ 325, `main.cpp` ≤ 1222, `melee_log_test.cpp` ≤ 560. Record actuals.

Three commits (all neutral):

```sh
git add engine/src/rules/combat.h engine/src/rules/combat.cpp engine/src/rules/presentation.h \
  engine/tests/melee_log_test.cpp engine/tests/combat_test_util.h engine/CMakeLists.txt
git commit   # "Stage 16 T2: melee diagnostics in AttackResult and the 00463840 predicate (neutral)"
git add engine/src/rules/combat.h engine/src/rules/combat.cpp engine/src/rules/retreat.cpp engine/src/rules/orders.h \
  engine/src/rules/orders.cpp engine/tests/melee_log_test.cpp
git commit   # "Stage 16 T2: the per-call stat-decrement record (neutral)"
git add engine/src/shell/combat_log.h engine/src/shell/combat_log.cpp engine/src/shell/attack_grind.h \
  engine/src/shell/attack_grind.cpp engine/src/main.cpp engine/tests/attack_grind_test.cpp engine/tests/melee_log_test.cpp
git commit   # "Stage 16 T2: MELEE|, DEC|, GRIND-MELEE| and GRIND-DEC| lines, GrindRequest and --grind-charge (neutral)"
```

(Commit 1 carries tests 1–5, commit 2 tests 10–11, commit 3 tests 6–9 and 12. Each commit builds and passes on its own: 1479, 1481, 1486.)

### Reviewer checklists

**Spec reviewer (bytes to re-derive):** `00463840` steps 2, 4, 5, 6 from `t1/A/raw-463840.txt` or a fresh disassembly (`4638b2`, `46398e`, `4639b1`, `4639c1`, `4639ca..4639e6`, `4639e8`, `4639f5`), in particular the class set {1, 2, 7, 8, 9, 10} and that the formation test is `== 0`; `48ac73` (the dispatch unit is the cell's first occupant, read before CR 1's sort). Confirm every field in "Exact line formats" carries today's value as stated, and that no existing line changed (re-run the comparison levels).
**Quality reviewer:** one formatter per record type shared by the log and the grind (`meleeLogFields`, `decrementLogFields`; no second copy of a field list); the record is pushed in exactly one place per helper; `isMeleeDispatch` used in all new code; the `GrindRequest` fold leaves no positional four-tuple anywhere; the predicate has no state parameter; the test helpers are not a third copy of `buildGrindModel` without a reason (DRAFTING DECISION 2).

---

## Task 2a: The oracle fixture, the f(N) check and the staged replay test

**Dispatch gate:** T2 merged into `stage16`. Branch `stage16-t2a`.
**Inputs:** spec "Task T2a — the oracle fixture and replay (revised by amendment 2)" items 1–5; `oracle-fit/INDEX.md` (F1 dump decode and combo blocks, F2 `f2-table.md` per-call table and `rng0-table.txt`, F4 men/order/supply, F5 replay consequences).
**Files:** create `engine/tests/melee_oracle_fixture.h` (literal fixture), `engine/tests/melee_oracle_test.cpp`; modify `engine/src/rules/combat.h` (`AttackTestSeam`, `AttackOptions::testSeam`), `engine/src/rules/combat.cpp` (`resolveAttack`'s two `attackFirePowerTotal` calls and the two `applyCasualtySeverity` calls consult the seam), `engine/CMakeLists.txt` (:104); append to `re/notes/combat.md` "Stage 16 T2a — per-exchange decrement call sites and the oracle fixture".
**Contract:** neutral (tests, a null-default test seam, notes). All 21 grinds strict-identical to T2's. Test count **T2 tip + 1** (the f(N) check); the three staged replay tests are hidden (`[.]`) and not counted.

### Step 1: Pins (implementer first; the spec reviewer re-derives)

- [ ] Re-derive from bytes the per-exchange decrement call sites in both wrappers (which unit, which kind, which fraction, in what order), saving the windows under `re/export/stage16-evidence/t2a/pins/`: `0048aba0` — defenders' volley hot-lead on A0 per defender shot (`48ae31..48af5e`), defender terrain pair `00466870` (health) **then** `00466730` (org), kind 3 (`48afb4/48afc1`), attacker's volley hot-lead on D[i] (`48b0ff..48b267`), attacker terrain pair kind 4 (`48b2c6/48b2d6`); `0048c510` — the same rows by the same method (`48c879..48c9ce`, `48ca2d..48ca65`, `48cab4..48cbe1`, `48cc32..48cc7f`). Confirm against the oracle-fit call list for `0048aba0`.
- [ ] Confirm the constants (`004674e0` N = round(3·pct), `00467640` N = round(1.5·pct), `00466870`/`00466730` N = |round(col × 0.5)| + boost when N > 0, `00466b80`'s reseed `srand(0)` at `466cb3` and the LCG `seed·0x343fd + 0x269ec3`, `(seed >> 16) & 0x7fff`), and the session facts F1 pins: Beginner (p = 65), day phase both turns (boost 0), the turn boundary between the a2 and a3 dumps.
- [ ] Carry the +5/+5 T-pin (spec item 5) into the notes as **open for T2b**.

### Step 2: The committed fixture (`engine/tests/melee_oracle_fixture.h`)

Owner's standing permission: artifacts derived from his dumps may be committed.

- [ ] Literal tables, data only: `struct OracleUnitRow { const char* dump; int rosterId; int men, stat7, stat8, stat9, stat10, stat11, supply, formation; bool dugIn; int hexId, outcomeCode, leaderIdx; std::array<bool, 6> attackedFrom; int defensesThisTurn; };` for every participant of a2–a5 and its hex mates, before and after each attack (dump names in a comment per row); `struct OracleComboRow { const char* dump; int defender[2], attacker[2], slotOutcome[4], menLost[4], firePower[3], defenderHex, attackerHex, defenderCount, attackerCount; };` (F1 "Combo block per dump"); `struct OracleDecrementRow { int attack; int rosterId; DecrementSource source; int kind, stat, n, before, after; };` (`f2-table.md`, every call including `n = 0` ones); and `kOracleF65[31]` = f(N, 65) for N = 0…30 from `rng0-table.txt` (`0 1 2 3 4 5 5 5 5 6 7 8 9 10 10 11 12 13 13 13 13 13 13 14 15 16 17 17 18 19 19`).
- [ ] a3's start: a separate row `kA3InferredStart` for 2021 = stat7 72, stat8 60, men 896 (stat9 unknown), commented **NOT ESTABLISHED** (the unique exact solution of `fit-a3-search.txt`; mechanism open, T2b T-pin).
- [ ] Injected amounts (F5): stored DF a2 1015, a3 960, a4 398, a5 135; stored AF a2 2612, a3 2656, a4 2320, a5 2016 (`0x519e60`, `0x519e68` per dump); "no leader was hit in a2–a5".
- [ ] The extraction script stays in `re/export/stage16-evidence/t2a/` (not committed); the header names it and the dumps (`re/extracted/dyntrace-oracle-w3/20260731T1054..T1101*`).

### Step 3: The test seam (null default, neutral)

- [ ] `combat.h`, before `AttackOptions`:

```cpp
// Test-only injection for the oracle replay (spec T2a item 3): the amounts that depend on the
// original's unknown CRT stream state. `firePower` overrides attackFirePowerTotal's result shot by
// shot, in the order the sequence fires (consumed front to back; an exhausted list falls back to the
// computed value); `noLeaderHit` makes every leader-casualty roll a miss without drawing. Never set
// outside tests (null in every shell and AI call).
struct AttackTestSeam {
    std::vector<int> firePower;
    bool noLeaderHit = false;
    mutable size_t nextShot = 0;
};
```

  `AttackOptions` gains `const AttackTestSeam* testSeam = nullptr;`. In `resolveAttack` the forward and return `attackFirePowerTotal` calls go through one file-local `firePowerFor(seam, …)` that still makes the call (so the RNG stream is unchanged when the seam is null) and returns the override when present; `applyCasualtySeverity`'s leader roll is skipped when `noLeaderHit`. T3 moves this into `fireShot` (one site); part B's volleys inherit it.

### Step 4: Tests (`engine/tests/melee_oracle_test.cpp`)

1. Visible, passes at T2a: `TEST_CASE("[corpus] Stage 16 T2a: f(N, 65) and the oracle table's N reproduce every observed stat delta of a2-a5", "[stage16][oracle][corpus]")` — for every `OracleDecrementRow`: `after == max(1, before − kOracleF65[n])`; and per attack and unit, the chained rows take the dump's before value to the dump's after value (a3's defender from `kA3InferredStart`). It also asserts the call count per attack equals one exchange's (the two-exchange alternative would double every row; a comment states the drafting numbers). **If it fails, T2a stops and reports; nothing is tuned.**
2. Hidden, enabled by **T5**: `TEST_CASE("[corpus] Stage 16 replay: exchange 1's decrement calls of a2-a5 (N, p, before, after)", "[.][stage16][oracle-replay-t5][corpus]")` — each attack built from its pre-attack rows on the HARDEE1 corpus map, the attacker on its attack hex, `AttackOptions{.testSeam = &seam}` with that attack's DF and AF and `noLeaderHit`; asserts `result.decrementLog` equals the attack's `OracleDecrementRow`s in order (exchange-1 rows), men of both sides (67/48/24/2 attacker, 81/75/53/31 defender), supply −1 per side, and the slot outcomes in `MELEE|` terms (`defenderPreFireOutcome[0]` = 1 in a5, `attackerSlotOutcome` 0).
3. Hidden, enabled by **T6**: `TEST_CASE("[corpus] Stage 16 replay: a5's defender resolution", "[.][stage16][oracle-replay-t6][corpus]")` — a5 only: the defender's pre-fire 1 reaches the found branch: supply 5 → 2, stat8 floor at 1, the two `src=found` records as in the table, defender 6959 → 6958.
4. Hidden, enabled by **T7** (and green in T7's commit that deletes `secondExchangeFires`): `TEST_CASE("[corpus] Stage 16 replay: a2-a5 reproduce the dumps exactly under the faithful sequence", "[.][stage16][oracle-replay][corpus]")` — every attack, both sides: men, stat7/stat8, supply, hexes (a5 attacker 6859 → 6959, the capture), `outcomeCode` 0 throughout, the slot outcomes, the whole `decrementLog`, a single exchange (`exchanges == 1`).

Each enabling task removes the `[.]` from its test in its own behaviour commit and counts it (+1 each at T5, T6, T7). If a sub-assertion cannot be met by the faithful sequence, the task in hand stops and reports.

- [ ] Before T2b the roller is mt19937, so tests 2–4 are expected red when run explicitly (`./engine/build/cwg2_tests '[oracle-replay-t5]'`, etc.); record the red output. After T2b the per-call rows are checked in isolation by T2b's own test 3 (not by these).

### Step 5: Notes, green, grinds, mutation, commits

- [ ] Append the call-site table (both wrappers), the constants, the session facts, the fixture's provenance and the a3 inference to `re/notes/combat.md` "Stage 16 T2a — per-exchange decrement call sites and the oracle fixture"; mark the Stage 8 W3 two-exchange decomposition superseded (Q7 "Oracle check", oracle-fit headline).
- [ ] Full suite: T2 tip + 1; 21 grinds strict.
- [ ] Mutants: in test 1, a row's `n` read off by one (`kOracleF65[n + 1]`) — fails on a6/… rows where f(N+1) ≠ f(N) (record which); in `firePowerFor`, the override ignored — test 2 still red after T5 (recorded at T5).
- [ ] Commits (the fixture and the f(N) check first, as the coordinator asked):

```sh
git add engine/tests/melee_oracle_fixture.h engine/tests/melee_oracle_test.cpp engine/CMakeLists.txt re/notes/combat.md
git commit   # "Stage 16 T2a: oracle fixture from the owner's dumps and the f(N) check (tests and notes)"
git add engine/src/rules/combat.h engine/src/rules/combat.cpp engine/tests/melee_oracle_test.cpp
git commit   # "Stage 16 T2a: null-default attack test seam and the staged replay tests (neutral)"
```

**Spec reviewer:** re-derive Step 1 from bytes (both wrappers, health-then-org); check every fixture row against the dumps by re-running the extraction; check `kOracleF65` against an independent LCG computation; check DF/AF against F1's combo blocks. **Quality reviewer:** the fixture is data only; `kOracleF65` is the one f table in the tests (T2b's roller test compares against it, no second copy); the seam is consumed in one function and is null everywhere outside tests.

---

## Task 2b: The fixed stat-damage roller for every caller (owner ruling 7)

> Andy: "Make sure the code is clean and maximally reused as you're doing this."

**Dispatch gate:** T2a merged. Branch `stage16-t2b`.
**Original** (oracle-fit F2, PINNED; spec "The fixed roller"): `00466b80` calls `srand(0)` at `466cb3` before its loop on every call and difficulty path, draws N values from the MSVC LCG and counts `rand % 100 < p`; each decrement is a fixed f(N, p). The callers call it even with N = 0.
**Files:** create `engine/src/rules/stat_roller.h`, `engine/src/rules/stat_roller.cpp`, `engine/tests/stat_roller_test.cpp`; modify `engine/src/rules/combat.h`/`.cpp` (`StatDamageMode` :91-94, `statDamageSuccessProbability` :44-59 and `rollStatDamage` :61-70 move out; `applyTerrainStatDamage` :88-112, `applyHotLeadStatDamage` :114-147 lose `Rng&`; terrain order), `engine/src/rules/retreat.cpp` (`rollFoundBranchStats`), `combat.h` `RetreatRollInputs` (`rng` goes if nothing else draws), `engine/src/rules/orders.h`/`.cpp` (`statFieldRecovery` :194, `applyRestDigInStatBuff` :285-311, the settle sweep :665-680, `applyFormationChange`'s `Rng* rng` fatigue flag :466-469, `prepareAttackFormation`, every rest/dig-in/resupply entry point that threads `Rng&` only for the roller: `orders.h` :83, :140, :288, :310, :390, :423), their shell callers (`battle_screen*.cpp`, `ai_turn_driver.cpp`), `re/notes/rng.md`, and every test in the spec's (c2) table plus any the re-grep finds; `engine/CMakeLists.txt` (:38, :104).
**Ledger:** S15-B16's draw-order half becomes moot (record); new WATCH for the reseed's knock-on (port bound 7). S9-2 not triggered (no save field).
**Contract:** behaviour change: every stat value moves; prediction below. Test count **T2a tip + 3**.

### Step 1: Pins

- [ ] Spec reviewer re-checks `466cb3` (`srand(0)`, reached on every difficulty path), the LCG constants and the success test (`rand % 100 < p`, strict); the implementer reproduces `rng0-table.txt` from the constants before coding.
- [ ] **+5/+5 T-pin (T2a item 5):** which original mechanism gives a resting unit +5/+5 = f(7) at the turn boundary without resupply — the auto-Rest sweep (`004c00b0` via `004c0070`, orders.md §5d; port `sweepIdleUnitsForAutoRest`) or the settling pair. Check with the fixture: does the port's sweep, under the fixed roller, give 2021 (full MP, active, on board, hex 6959 O-Rest/H-Rest) +5/+5, and does it also resupply it (the dumps say no)? Record the answer in the notes; the replay keeps the inferred a3 start either way.

### Step 2: Failing tests (`engine/tests/stat_roller_test.cpp`, new; `[stage16][roller]`)

1. `TEST_CASE("statRollSuccesses reproduces 00466b80's reseeded sequence: f(N, 65) for N = 0..30", "[stage16][roller]")` — equals `kOracleF65` (from `melee_oracle_fixture.h`) for every N; plus the first fourteen values mod 100 (38 19 38 37 55 97 65 85 50 12 53 0 42 81) through a test-visible `statRollValue(i)`; f(N, 50) for N = 0..12 against an independent expectation written out in the test (computed from the same listed values: count < 50).
2. `TEST_CASE("rollStatDamage applies f(N, p) with the floor at 1 for subtract and no ceiling for add", "[stage16][roller]")` — subtract 10 by f(6, 65) = 5 → 5; subtract 3 by f(6, 65) → 1 (floor); add 50 by f(7, 65) → 55; N = 0 → unchanged; no `Rng` in the signature (compile-time: the test calls it with four arguments).
3. `TEST_CASE("[corpus] The decrement helpers reproduce the oracle table call by call", "[stage16][roller][corpus]")` — for every `OracleDecrementRow` of a terrain or hot-lead call: place the unit from the fixture (HARDEE1 map, its dump hex) and call `applyTerrainStatDamage` / `applyHotLeadStatDamage` with the row's kind (and, for hot-lead, the severity that gives the row's N — the fixture stores it); assert the record's `n`, `before`, `after` equal the row (health before org). This is the spec's "after T2b the per-call check over the oracle table passes".

Red: the roller test needs the header (stub `statRollSuccesses` returning n); 1–3 fail on their assertions.

### Step 3: Implementation

- [ ] `stat_roller.h` — the one roller (spec engineering decision 20):

```cpp
#pragma once
// 00466b80 (combat_DrlRollStatDamage), Stage 16 T2b, owner ruling 7: srand(0) at 466cb3 before the
// loop on EVERY call, then N draws of the MSVC LCG (seed*0x343fd + 0x269ec3, (seed >> 16) & 0x7fff),
// counting rand % 100 < p. A pure function of (N, p): the decrement is f(N, p). The callers' p is
// statDamageSuccessProbability. The reseed's effect on the rest of the CRT stream is NOT ported
// (port bound, spec "Not in this stage").
namespace cwg2 {
enum class StatDamageMode { kSubtract, kAdd };  // moved from combat.h
int statDamageSuccessProbability(int difficulty, StatDamageMode mode, bool rearAttackEligible, int stat10,
                                 int stat11, int leaderU7);  // moved from combat.h/.cpp, unchanged
int statRollValue(int i);                 // the i-th value (0-based) after srand(0), mod-free
int statRollSuccesses(int n, int p);      // f(n, p)
int rollStatDamage(int currentValue, int n, int p, StatDamageMode mode);  // floor 1 for kSubtract
}
```

  `stat_roller.cpp`: the LCG loop (no table, no static state; N is small) and the moved bodies. `combat.h` includes `stat_roller.h` (so existing includers keep compiling) and drops the moved declarations and their comments (the comments move with them).
- [ ] Every caller of `rollStatDamage` passes no `Rng`: `applyTerrainStatDamage` (also **health first**, then org: iterate `{true, false}` and record in that order — the bytes' order `48afb4/48afc1`), `applyHotLeadStatDamage`, `rollFoundBranchStats`, `statFieldRecovery`. Then remove every `Rng`/`Rng*` parameter whose only remaining use was the roller, transitively (spec: "the dead `Rng` plumbing removed"): `applyTerrainStatDamage`, `applyHotLeadStatDamage`, `RetreatRollInputs::rng` (the found branch draws nothing else — confirm), `statFieldRecovery`, `applyRestDigInStatBuff`, the settle sweep, the rest/dig-in/resupply entry points, `prepareAttackFormation`'s `Rng*`. `applyFormationChange`'s `Rng* rng` doubles today as the "apply the formation fatigue" flag (`if (rng)`, orders.cpp:466): replace it by an explicit `std::optional<StatRollInputs>` (or a `bool applyFatigue` with the difficulty/boost it already receives) so no pointer is used as a flag. `resolveAttack` keeps its `Rng&` (firepower and leader rolls). The evidence lists every parameter removed and every one kept with the draw that keeps it.
- [ ] `re/notes/rng.md`: rewrite the deviation entry — the roller is exact; what remains a deviation is the reseed's knock-on on the rest of the CRT stream (port bound 7, e.g. the melee AF factor fixed at 1.18 after an O-Defend N of 2).

### Step 4: Existing tests (spec table (c2)) — rewrite exactly, keep intent

Re-grep `engine/tests` for `rollStatDamage`, `applyTerrainStatDamage`, `applyHotLeadStatDamage`, `statDamageSuccessProbability`, `statFieldRecovery`, `applyRest`, `applyDigIn`, `sweepIdleUnitsForAutoRest`, `sweepRoutedUnitsForRally`, `applyFormationChange`, `prepareAttackFormation`, `FixedRng`/`ScriptedRng` near a stat assertion, and the seed-loop harnesses; account for every hit in the evidence (rewritten / unchanged with reason). The spec's list, with the rewrite rule:

| Test | Rewrite |
|---|---|
| `attrition_test.cpp:56-79` (`rollStatDamage`) | exact f(N, p) cases (N ≤ 5 → N; N = 6 → 5 at p 65; p 50 values), floor at 1, `kAdd` |
| `attrition_test.cpp:80-120` (`statDamageSuccessProbability`) | unchanged (moved function, same values) |
| `attrition_test.cpp:121-300` (terrain kinds, columns, ×0.5, boost; hot-lead multipliers, zero severity) | assert f(N, p) and, through `DecrementLog`, N itself; health-before-org order |
| `attrition_test.cpp:376-580` (auto-rest, routed-rally sweeps, settle bonus with the `00466640` cap) | exact gains f(N, p) then the cap |
| `attrition_test.cpp:581` (second exchange "UNCONDITIONALLY") | exact values under today's two passes (T7 rewrites to one) |
| `attrition_test.cpp:695` (no attacker hot-lead in short/ranged) | exact attacker stats |
| `retreat_search_test.cpp:879, :953, :979, :1017` (found branch) | exact f(N, p) for both calls |
| `orders_test.cpp` rest / dig-in / formation fatigue (`:356-640` and any other) | exact values; drop the `Rng` argument |
| `battle_screen_test.cpp:2542, :2612` (difficulty into rest / dig-in) | exact gain at p 65 / 50 |
| `attack_grind_test.cpp:292` (`[corpus]` BULL1 stat9 moves), `:338` (`[corpus]` HARDEE1 breaks within 10) | re-baselined as exact trajectories at the T2b tip; `:338` keeps its "breaks in a handful" bound and is re-checked at T5–T7 (report, never tune) |
| T2's `melee_log_test.cpp` tests 10–12 | their stat values become exact; the org-then-health record order flips to health-then-org |

Stop and report if a test's **intent** cannot be kept with an exact assertion.

### Step 5: Grind prediction (written before running, exact where the stream allows)

The roller no longer draws from the gameplay stream, so: (a) every stat value is a pure function of its logged N and p; (b) every gameplay draw after the first decrement call with N > 0 shifts (the old roller consumed N draws per call). The written prediction, produced by a script `t2b/predict.py` (evidence, not committed) from T2's base `DEC|`/`GRIND-DEC|` lines:

1. **Invariant (every head line, all 21 runs):** each head `DEC|`/`GRIND-DEC|` record satisfies `after == max(1, before − f(n, p))` (subtract kinds) and is in health-then-org order within each pair. The script checks all of them; any violation blocks.
2. **Exact pre-shift lines:** in every run, the decrement calls up to the first gameplay draw that follows a base decrement call with n > 0 keep their N (N depends on terrain, boost and the shot's severity, all computed before that draw): their head `after` = `max(1, before − f(n, p))` from the base record's `before` and `n`. Concretely, per melee attack 1 of each seeded grind: the defender's terrain and hot-lead records (the forward shot's fire and leader draws precede them), its found-branch records if it retreats, and — because today's exchange-2 re-roll reuses the forward severity and the same terrain N — the defender's exchange-2 records too. So **the defender's stat7/stat8 on every `GRIND|i=1|` line are predicted exactly** (unless its morale outcome changes with the new stats; then the line is attributed to that change). The `ATK|`/`GRIND|` defender casualties of attack 1 are unchanged (drawn before any decrement); the attacker's casualties are stream-shifted.
3. **AI runs:** Rest/Dig In/settle sweeps (not logged) change stats before the first attack, and the first attack's draws shift; the prediction states "stream shift from the first roller call" for every line after the first `DEC|` and lists the exact pre-shift records as in 2. Stat values in `TURN|` lines are not logged per unit; attribute them to the sweeps.
4. **Ranged runs (MALVER2, WASH2, BULL1 grind):** same rules; a `kRangedMutual` attack's defender records are exact pre-shift, the attacker terrain pair too (its N depends only on terrain).

After running: every changed artifact attributed (invariant passes everywhere; the exact pre-shift values match; every other change named as "stream shift after the first roller call at line L" or "morale outcome changed by the new stats at line L").

### Step 6: Mutations (full suite each)

| Mutant (spec (d) T2b row) | Expected killer |
|---|---|
| roller seeded 1 instead of 0 | T2b test 1 |
| `<=` for `<` against p | T2b test 1 (an N where a value mod 100 equals 65 — value 65 at index 6) |
| one caller left on an old `Rng` roller (e.g. `rollFoundBranchStats` keeps drawing) | the found-branch tests in `retreat_search_test.cpp` (exact values) and T2b test 3 |
| terrain order org-then-health in the call record | T2b test 3, T2 test 10 |
| floor at 0 | T2b test 2 |
| `applyFormationChange` applies fatigue when its fatigue input is absent | the rewritten `orders_test.cpp` formation tests |

### Step 7: Sizes and commits

Budget: `stat_roller.cpp` ≤ 90, `.h` ≤ 50; `combat.cpp` shrinks by the moved bodies; `orders.cpp`/`orders.h` must not grow. Commits:

```sh
git add engine/src/rules/stat_roller.h engine/src/rules/stat_roller.cpp engine/tests/stat_roller_test.cpp engine/CMakeLists.txt \
  engine/src/rules/combat.h engine/src/rules/combat.cpp
git commit   # "Stage 16 T2b: rules/stat_roller -- 00466b80's reseeded roller as one pure function (moves only)"
git add <every caller, shell call site and rewritten test> re/notes/rng.md
git commit   # "Stage 16 T2b: every stat decrement and recovery uses the fixed roller; Rng plumbing removed"
```

(The first commit may keep a temporary forwarding `rollStatDamage(…, Rng&)` overload only if the tree must build between the two commits; the second deletes it. The quality reviewer checks it is gone.)

**Spec reviewer:** `466cb3`, the LCG, the strict comparison, every caller of `00466b80` the port has (terrain, hot-lead, found branch, rest/dig-in/settle, formation fatigue; and the kind-6 roll when T6 lands), the health-then-org order; the +5/+5 answer. **Quality reviewer (enforces the owner's words):** exactly one roller implementation (`grep -rn "roll(0, 99)\|% 100" engine/src/rules` finds nothing outside `stat_roller.cpp`); no per-caller variant or wrapper that re-implements counting; no `Rng`/`Rng*` parameter left whose only purpose was the roller (list each surviving `Rng` parameter with the draw that justifies it); no pointer used as a flag; the moved comments travel with the code; every (c2) test asserts an exact value.

---

## Task 2c: `00466190` — firepower term1 reads stat9 (owner ruling 8a)

**Dispatch gate:** T2b merged. Branch `stage16-t2c`.
**Original** (oracle-fit F3; spec "The two fire terms"): term1 at difficulty 0 is (stat9 + 210) × 0.01 (`+0x7c` read at `4661ae`), not stat8 (`fireEstimateBaseTerm`, `combat.cpp:149`). At difficulty ≠ 0 the fit saw (leader `+0x68` + stat10 + stat11 + stat9) × 0.01 (not re-derived).
**Files:** `engine/src/rules/combat.h`/`.cpp` (`fireEstimateBaseTerm` :149 and its declaration :176; `firePowerCore` :305; `FirePowerContext` gains `int difficulty = 0` only if the difficulty ≠ 0 arm is pinned), `engine/src/rules/fire_estimate.{h,cpp}` (:68, :133 and the comments at :17, :74), `ai_planner.cpp` (:553, :557 only if a difficulty argument is needed), `battle_hud.cpp:922` (same), `engine/tests/` (new cases in `combat_firepower_test.cpp`; the fire-estimate and HUD tests whose literals move); possibly `orders.cpp`/`combat.cpp` `refreshUnitMorale` (the T-pin below, own commit).
**Contract:** behaviour change, every attack's firepower (ranged included), the HUD estimates, possibly AI Charge decisions. Test count **T2b tip + 2** (+1 if the stat9 refresh fix lands).

### T-pins (spec reviewer, from bytes, before code)

- P-a: `00466190` both arms: the difficulty-0 read at `4661ae` and the difficulty ≠ 0 formula; the leader field `+0x68` (which `LeaderState` member). Any arm left unpinned keeps today's term (stat8) and becomes a port bound (spec port bound 8).
- **P-b (coordinator ruling): `refreshUnitMorale` (CR 0x1c/0x1d, `00467860`) reproduces the dumped stat9 only within 1–2 points** (`oracle-fit/morale_check.py`: 2021 62/58/49/38 vs 63/59/50/39; 1009 71 vs 73; 1013 76 vs 75). Stat9 feeds firepower from this task on, so the reviewer finds the cause from `00467860`'s bytes and the dumps (re-run `morale_check.py` with candidate fixes). Outcomes: (i) a missing term or a rounding difference → T2c fixes it in its own commit (attributed separately in the grinds, with a test that reproduces the dumped stat9 for the fixture's units exactly); (ii) anything larger than a term or a rounding (a missing input the port does not model, a different formula) → T2c stops and reports to the coordinator before landing the term1 change.

### Steps

- [ ] Tests first (`combat_firepower_test.cpp`, `[stage16][fire-terms]`): (1) `TEST_CASE("firePowerCore term1 reads stat9 at difficulty 0 (00466190 4661ae)", …)` — two units identical but stat8 differ: equal firepower; stat9 differ by 10: firepower ratio (stat9a + 210)/(stat9b + 210) before rounding (use `firePowerDeterministic`); the fire estimate (`unitFireEstimate`) moves the same way. (2) `TEST_CASE("the difficulty != 0 arm of 00466190", …)` — the pinned formula, or (if unpinned) stat8 kept at difficulty 1/2 and stat9 at 0, documented as the bound. (3, conditional on P-b (i)) `TEST_CASE("[corpus] refreshUnitMorale reproduces the dumped stat9 of the oracle units", …)` from the fixture.
- [ ] Implement: `fireEstimateBaseTerm` reads `u.stat9` at difficulty 0 (comment cites `4661ae`, Q/F3, owner ruling 8a); if the second arm is pinned, it takes `(const BattleState&, const BattleUnit&, int difficulty)` and every caller passes the attack's/estimate's difficulty (shell estimates: `eligibilityOptionsForRules().difficulty`; grind: 0); otherwise the signature stays and the bound is recorded.
- [ ] Prediction (written first): every `ATK|` and `GRIND|` line's casualties move where the firer's stat9 ≠ stat8 (nearly always): firepower × (stat9 + 210)/(stat8 + 210) before rounding, per shot, logged in the probe; severities and therefore hot-lead N move (visible in `DEC|` n); morale/VP deltas move; AI runs: `aiShouldCharge` inputs move → list each `CHARGE|` change; no draw count changes inside firepower itself (one draw per shot as before), so stream shifts come only through changed leader-roll outcomes and changed AI decisions. The HUD estimate tests' literals move by the same ratio.
- [ ] Mutants: term1 back to stat8 (test 1); difficulty ≠ 0 arm swapped with difficulty 0 (test 2).
- [ ] Commits: (optional, first) `"Stage 16 T2c: refreshUnitMorale matches 00467860 (<cause>)"`; then `"Stage 16 T2c: 00466190 term1 reads stat9"`. Each with its own grind attribution.

**Quality reviewer:** one base-term function shared by `firePowerCore` and `fire_estimate.cpp` (no second stat9 read); difficulty threaded once per entry point, not re-read per call.

---

## Task 2d: `+0xcc` defenses this turn and `00466590`'s term5 (owner ruling 8b; save format v3)

**Dispatch gate:** T2c merged. Branch `stage16-t2d`.
**Original** (oracle-fit F3, F1 roster diffs; spec "The two fire terms"): term5 = 1 − 0.25 × min(`+0xcc`, 3) at difficulty 0 (`4665ed..4665fb`), `+0xcc` counting the melee attacks the unit received this turn (2021: 0 → 1 → 2 → 3 across a2, a4, a5; not moved by a1's artillery fire; cleared at the turn boundary). Difficulty ≠ 0: −0.125 per defense when `004756e0(unit)` ≠ 0 (not re-derived).
**Files:** `engine/src/rules/battle_state.h` (`BattleUnit::defensesThisTurn`), `engine/src/rules/combat.cpp` (`firePowerCore` term5 :383-387; the increment in `resolveAttack`'s shared epilogue), `engine/src/rules/turn.cpp` (`resetUnitsForNewTurn` :22-50, the reset), `engine/src/rules/fire_estimate.cpp` (the enemy variant, :121 comment), `engine/src/shell/save_file.{h,cpp}` (`kSaveFormatVersion` 2 → 3, `supportedSaveVersion`, writer, parser, validator), `BattleScreen::buildSaveGame`/restore, the save fixture and equality helper (S9-2's six points), tests.
**Contract:** behaviour change; save format v3. Test count **T2c tip + 4**.

### T-pins (spec reviewer, from bytes, before code)

- P-a: `00466590` both arms (`4665ed..4665fb`; `004756e0`).
- **P-b (coordinator): what `00461fd0(def, att)` tests before the `+0xcc` increment** — the wrapper tails increment it when `00461fd0` returns non-zero (`0048aba0`/`0048c510` tails and their exchange-2 tails, `0048dee0` `48e599..`, `0048e740` `48f565..`; Q18); the a1 artillery capture did **not** increment it, so the test excludes that case (Range? adjacency? attacker class?). Pin the test and port it exactly.
- **P-c: the reset point.** Expected in the turn-start reset `004c0970` (orders.md §5b), which the port mirrors as `resetUnitsForNewTurn` (`turn.cpp:22`) for the new current side's units; confirm the scope (current side only, as the port's reset already assumes) and that nothing else writes `+0xcc`.

### Steps

- [ ] Tests first (`[stage16][fire-terms]`): (1) term5 values: `defensesThisTurn` 0/1/2/3/5 → ×1, 0.75, 0.5, 0.25, 0.25 at difficulty 0 (`firePowerDeterministic` ratio), and the difficulty ≠ 0 arm or its bound; (2) the increment: a melee on a defender increments it once per attack per 00461fd0's rule; the a1-shaped case (per P-b) does not; (3) the reset: `TurnController::endHalf` → the new side's units have 0, the other side's keep theirs; (4) save: v3 round-trip with `defensesthisturn=2`; a v2 file loads it as 0 (port bound 9); a v4 file is refused.
- [ ] Implement: field `int defensesThisTurn = 0;  // roster +0xcc: melee attacks received this turn (00461fd0-gated tail increment; 004c0970 reset)`; the increment in the shared epilogue of `resolveAttack` per defender per P-b (T3 keeps it in the epilogue); the reset in `resetUnitsForNewTurn` (replace the stale "+0xcc … not modeled" sentence, :46-49); `firePowerCore` term5 reads the **firer's** count (`attacker` in `firePowerCore`'s naming) — comment cites `4665ed..4665fb`; the enemy fire estimate applies the same term (its "missing `00466590`" comment goes); save v3 at all six S9-2 points.
- [ ] Prediction (written first): seeded grinds — the defender's own fire (today: the return shot) on attack i is × (1 − 0.25 × min(i − 1, 3)) relative to T2c (attacks 2, 3, 4… within one turn: −25 %, −50 %, −75 %); the attacker is never a defender in a grind, so its fire is unchanged; attacker casualties fall accordingly, later lines shift through severities (DEC n) and leader outcomes. AI runs: only units assaulted twice or more in the same half change; list them from the T2c logs (count `ATK|` lines with the same `def=` per half). Ranged attacks: a defender with `defensesThisTurn > 0` fires back weaker in `kRangedMutual`. HUD/AI estimates of assaulted units drop.
- [ ] Mutants (spec (d) T2d row): `min(+0xcc, 3)` without the cap (test 1, count 5); counter not reset at the turn (test 3); counter incremented by ranged fire (test 2, a1 shape); save drops the field (test 4).
- [ ] Commit: `"Stage 16 T2d: defenses this turn (+0xcc), 00466590 term5, save format v3"` (one commit: state, save and term together, spec decision 21).

**Quality reviewer:** S9-2's six points all touched (the fixture at a non-default value); one term5 helper shared by `firePowerCore` and the estimate; the increment in one place.

**Found while planning (DRAFTING DECISION 18):** `resetUnitsForNewTurn`'s comment says `004c0970` also zeroes `+0xa4..+0xa9` and that "no BattleUnit mirror exists" — but `BattleUnit::attackedFromDir` has mirrored them since Stage 7, and nothing in the port ever clears them at the turn start (the only clears are the retreat found branch and the attacker rout stand-in, `retreat.cpp:251`, `:379`). The oracle shows the clear (2021's byte 3 cleared across the a2/a3 turn boundary, F1). A stale byte makes `00463840` return 1 (rear) on a later turn where the original returns 0 or 2, so it changes T4's dispatch. Proposed: T2d's reset commit also clears `attackedFromDir` at the same site, as a separate commit `"Stage 16 T2d: 004c0970 also clears the attacked-from bytes"` with its own test (+1) and grind attribution (only runs that cross a half boundary with marked units can change: the `--end-turn 1` AI runs). The coordinator may move it elsewhere or defer it.

---

## Task 3: Neutral extraction of melee resolution (`rules/melee_resolution.{h,cpp}`) and the neutral splits

**Dispatch gate:** T2d merged into `stage16`. Branch `stage16-t3`. T2–T2d have edited `combat.cpp` (the decrement record and test seam in `resolveAttack`, the roller moved out, term1, term5, the `+0xcc` increment in the epilogue); every ":line" below is at `88c4b9d` and the implementer re-locates it by the function and the quoted code. The prologue/epilogue split is unchanged by them: the `+0xcc` increment (T2d) and the decrement record belong to the shared epilogue and to the shot steps respectively.
**Files:** create `engine/src/rules/retreat.h`, `engine/src/rules/attack_steps.h`, `engine/src/rules/attack_steps.cpp`, `engine/src/rules/melee_resolution.h`, `engine/src/rules/melee_resolution.cpp`, `engine/tests/melee_extraction_test.cpp`; modify `engine/src/rules/combat.h` (:313-350 `FirePowerContext`; :980-1118 out; :1378-1384 left for T7), `engine/src/rules/combat.cpp` (`firePowerCore` :267-574; `retreatCheck`/`predictBreakOutcome` contexts :1357, :1403; `hexFirePowerAgainst` :1318; `resolveAttack` :1496-2265), `engine/src/rules/retreat.cpp`, `engine/src/rules/leader_replacement.{h,cpp}`, `engine/src/rules/battle_state.h` (:206), `engine/src/shell/save_file.cpp` (:327), `engine/src/rules/attack_plan.cpp` and every `src`/`tests` file that uses a moved retreat declaration (add `#include "rules/retreat.h"`), the `FirePowerContext` test sites (census below), `engine/tests/{retreat_search_test,retreat_admission_test,leader_replacement_test,save_file_test,combat_morale_test}.cpp` (D34 and signature sites), `engine/CMakeLists.txt` (:38, :104).
**Ledger:** S15-B7 **paid**; S15-D34 **paid** (commit T3e); S11-4 (combat.cpp shrinks; record); S15-B3/S15-B14/S15-B1 carried verbatim. Wrong-comment rows owned by T3 (spec table): `combat.cpp:1833-1837`, `:1897-1911`, `:1940-1945`, `:1963-1969` — all four sit in the return-fire block and are corrected in the copy that stays with the ranged path.
**Contract:** byte-identical. Every one of the 21 grinds strict-identical to T2d's tip; every existing test unchanged in meaning (the `FirePowerContext` sites migrate mechanically, census below). Test count **T2d tip + 9 − 1 = T2d tip + 8**.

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
2. `TEST_CASE("resolveAttack: a rear melee rolls the defender leader's casualty with the rear bonus (interim; T5 T-pin on 00462a60's fifth argument)", "[stage16][extraction]")` — defender with a leader; `ScriptedRng` (after T2b the stat decrements draw nothing, so the script holds only firepower and leader draws) whose firepower draw is fixed and whose leader-roll draw sits in the band that `rollLeaderCasualty`'s `+0.05` (`leader_replacement.cpp:335`) moves across; asserts the rear run records the leader casualty (`leadersCasualty == 1`) and the ordinary run does not (`== 0`). Kills M3.
3. `TEST_CASE("resolveAttack: the melee predictor uses the wrapper's cover rear state (00464760 with DAT_004ee810)", "[stage16][extraction]")` — a dug-in defender on a hex whose TERRFX Prepared and Natural cover differ, chosen so that `predictBreakOutcome(pre, att, def, …, true) != predictBreakOutcome(pre, att, def, …, false)` (the test REQUIREs that the fixture separates them); asserts `rear.attackerSlotOutcome == static_cast<int>(predictBreakOutcome(pre, …, true))` (the T2 field). Kills M6.
4. `TEST_CASE("resolveAttack: a rear melee's defender morale check uses the cover rear state", "[stage16][extraction]")` — a dug-in defender whose post-fire `retreatCheck` margin is crossed only when Prepared cover is excluded. Separation proof (one method): on a copy of the pre-attack state, apply the forward shot by hand in `resolveAttack`'s order — `attackFirePowerTotal` with `StdRng(seed)` and the rear context, `attackSeverity`, `applyCasualtySeverity`, `applyTerrainStatDamage(kDefend)`, `applyHotLeadStatDamage`, `refreshUnitMorale` — then REQUIRE `retreatCheck(copy, def, att, …, true) == kRetreat` and `retreatCheck(copy, def, att, …, false) == kStandFast`. Then assert the real rear run's `defenderOutcomeKind == kRetreat`. Kills M8.
5. `TEST_CASE("resolveAttack: a melee attacker takes the hot-lead pair from the return shot, twice with today's exchange-2 re-roll", "[stage16][extraction]")` — asserts the attacker's `src=hotlead` records in `result.decrementLog`: two pairs (the return shot's at `:1952-1955` and the exchange-2 re-roll at `:2011-2014`), each with `n` = round(3·pct) / round(1.5·pct) of the return severity and `after == max(1, before − statRollSuccesses(n, p))` (T2b's fixed roller; exact). Kills M9; T7 rewrites it to one pair.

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
| — | any `difficulty` field T2c added to `FirePowerContext` | kept as is, listed after `coverRearState` | unchanged |

  For each `<…>` the implementer records the fixture's actual Range and the resulting literal in the evidence census table; where the result is a constant, the test may pass the literal with a one-line comment (`// scaleDownFlagFor(0, true, false)`). The tests' comments about "the gate" (`:187-196`, `:462`, `:528`) are reworded to say the caller computes the flag.
- [ ] Add test 6 (same file): `TEST_CASE("scaleDownFlagFor reproduces the pre-Stage-16 gate's truth table", "[stage16][extraction]")` — all 8 combinations of (Range 0 / Range 2, defenderShot, rearForwardShot) plus Range 1: true exactly for Range 0 with either flag.
- [ ] Build; full suite (T2d tip + 6); 21 grinds strict. Commit T3b:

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
- [ ] Build; full suite (T2d tip + 8); 21 grinds strict. Commit T3c:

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
    Rng& rng;                // firepower (00466490) and leader rolls only; stat decrements draw nothing (T2b)
    int difficulty = 0;      // AttackOptions::eligibility.difficulty (the decrement package's p)
    int timeOfDayBonus = 0;  // 00466610
    DecrementLog* decrements = nullptr;           // &AttackResult::decrementLog (T2)
    const AttackTestSeam* testSeam = nullptr;    // AttackOptions::testSeam (T2a), null outside tests
};

// One shot, in the original's order: firepower (004654d0 / 00465830, one draw), severity
// (00462700, no draw), casualties with the leader roll (00462a60 -> 00462b80). `leaderArg` is
// 00462a60's arrival/sentinel argument (0 or 99999 roll, anything else does not);
// `leaderRearBonus` the +0.05 (rollLeaderCasualty). The men lost add to *casualtyAccumulator. The T2a
// test seam's firepower override and leader stub are honoured here, the one consumption site.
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

  `attack_steps.cpp` defines them by moving today's code (as it stands at the T2d tip — `applyRoleDecrement` takes no `Rng` and passes `in.decrements`; `fireShot` absorbs T2a's `firePowerFor` seam helper and the `noLeaderHit` skip): `fireShot` from :1713-1725 / :1917-1929; `tallyLeaderCasualty` from :1727-1731 / :1930-1934; `applyRoleDecrement` from the lambda :1698-1702 (with the lambda's comment :1684-1697, minus its now-obsolete "NOT used for the attacker's hot-lead…" sentence, which moves to the melee return shot); `returnShotInReach` from :1869-1870 (with :1840-1849 and :1863-1868); `resolveDefenderMorale` from :1776-1802 (with :1749-1775's refresh comment staying at the call sites and the "Intentional deviation" paragraph :1760-1770 moving here).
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
            applyHotLeadStatDamage(state, att, shot.severity, in.difficulty, in.timeOfDayBonus, in.decrements);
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
    AttackStepInputs in{state, unitTypes, weapons, terrFx, transFx, tileInfo, map, rng, difficulty, timeOfDayBonus,
                        &result.decrementLog, opts.testSeam};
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
- [ ] Build; full suite (T2d tip + 9); 21 grinds strict. Commit T3d:

```sh
git add engine/src/rules/attack_steps.h engine/src/rules/attack_steps.cpp engine/src/rules/melee_resolution.h \
  engine/src/rules/melee_resolution.cpp engine/src/rules/combat.cpp engine/CMakeLists.txt engine/tests/melee_extraction_test.cpp
git commit   # "Stage 16 T3d: resolveMeleeAttack in rules/melee_resolution, shared shot steps in rules/attack_steps (neutral)"
```

### Step 5 (commit T3e): S15-D34 — the pending-removal list leaves `BattleState`

- [ ] Replace the transient `BattleState::removalsPendingThisAttack` (`battle_state.h:206`) with a per-attack value: `struct PendingRemovals { std::vector<int> units; };` declared in `retreat.h`. `resolveAttack` owns one (`AttackStepInputs` gains `PendingRemovals& removals`), passes it to `resolveDefenderSlotOutcome` (new last parameter `PendingRemovals* removals`, null for no wrapper tail) and, as `std::span<const int>`, through `applyCasualtySeverity` (new parameter after `rearAttack`) → `rollLeaderCasualty` → the chain → `orgHasUnit`/`removedFromRoster` (`leader_replacement.cpp:68-104`), which compare indices, not addresses. Delete the member, the `validateSaveState` guard (`save_file.cpp:327`) and its test (`save_file_test.cpp:589` "the transient removalsPendingThisAttack is never saved, and a state holding one is refused"; −1 test). `resolveAttack`'s `state.removalsPendingThisAttack.clear()` (:2262) goes (the list dies with the attack); its comment ("the wrapper tail's 0046c670 deletions") moves to the `PendingRemovals` declaration.
- [ ] "Pass the wrapper inputs explicitly": `retreat.cpp`'s `WrapperPath*`-as-flag goes. Split `retreatOrDestroy` into `std::optional<int> retreatDestination(state, unitIdx, attackFromHex, t)` (nullopt = trapped: no hex, or the unit's own hex, 498c99..498cad) and `void removeTrappedUnit(state, unitIdx)` (498e1f, `losses.eliminated`, outcome 5, evict); `resolveRetreatOrDestroy` (the half-start stand-in) moves and clears facing or removes; `resolveDefenderSlotOutcome` runs `applyFoundBranch(state, unitIdx, t, weapons, rolls)` before the move, or removes and appends to `*removals`.
- [ ] Sites to update (from `grep -rn "removalsPendingThisAttack\|applyCasualtySeverity(\|rollLeaderCasualty(" engine/src engine/tests`): `retreat_admission_test.cpp:224`, `retreat_search_test.cpp:507, :519`, `leader_replacement_test.cpp:699, :709, :760` (pending lists become `PendingRemovals` passed to the call), the eight `applyCasualtySeverity` and ten `rollLeaderCasualty` call sites (an empty span where no attack is in progress).
- [ ] Build; full suite (**T2d tip + 8**); 21 grinds strict. Commit T3e:

```sh
git add engine/src/rules/battle_state.h engine/src/rules/retreat.h engine/src/rules/retreat.cpp engine/src/rules/attack_steps.h \
  engine/src/rules/attack_steps.cpp engine/src/rules/melee_resolution.cpp engine/src/rules/combat.h engine/src/rules/combat.cpp \
  engine/src/rules/leader_replacement.h engine/src/rules/leader_replacement.cpp engine/src/shell/save_file.cpp \
  engine/tests/save_file_test.cpp engine/tests/retreat_admission_test.cpp engine/tests/retreat_search_test.cpp \
  engine/tests/leader_replacement_test.cpp <the applyCasualtySeverity / rollLeaderCasualty test sites>
git commit   # "Stage 16 T3e: pending removals travel with the attack, wrapper inputs explicit (S15-D34, neutral)"
```

  If the coordinator prefers to defer S15-D34 (DRAFTING DECISION 7), drop this step; the count is then T2d tip + 9.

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

Budget (record actuals): `combat.cpp` ≤ 2080 **and** at least 200 lines below the T2d tip; `combat.h` ≤ 1310; `retreat.h` ≤ 175; `retreat.cpp` ≤ 410; `attack_steps.h` ≤ 90, `attack_steps.cpp` ≤ 230; `melee_resolution.h` ≤ 90, `melee_resolution.cpp` ≤ 200; `melee_extraction_test.cpp` ≤ 600. Five commits T3a–T3e, all neutral, each green on its own with 21 strict-identical grinds (record per commit).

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
**Files:** modify `engine/src/rules/combat.h` (`checkRearAttack` :280-290 → `classifyMeleeDispatch`), `engine/src/rules/combat.cpp` (`checkRearAttack` :224-249; `resolveAttack` dispatch :1589-1605 and T2's `reasonOriginal` block), `engine/src/rules/retreat.h`/`retreat.cpp` (`retreatFacingDirection` :59-75 → public `hexFacingDirection`), `engine/src/rules/combat_eligibility.h`/`.cpp` (`LadderKind`, `LadderNotice`, `orderLadderNotice`), `engine/src/rules/attack_plan.h`/`.cpp` (`AttackPlan::ladderNotice`, `planAttack`'s two returns, `equivalentAttackPlan`), `engine/src/rules/presentation.h`/`.cpp` (notice texts; the `kRearAttack` comments :28-34, :65), `engine/src/shell/screens/battle_screen_input.h`, `battle_screen_attack.cpp` (`proceedWithPlan` :328-337, `finishIndirect` :260-281, new `resolvePendingOrderNotice`), `engine/src/shell/screens/battle_screen.h`/`.cpp` (`ModalQueuePurpose` :910, `onTurnModalDismissed` :1227 and its caller :1809, `dispatchAttackOutcome` :1462-1475, `presentAttackResult` only under the P2 fallback), `engine/src/shell/screens/battle_screen_test_api.h` (`orderNoticeOpen`, `orderNoticeText`, `orderNoticeTitle`), `engine/src/shell/notice.h`/`notice.cpp` (`NoticeBox::setTitle`, coordinator ruling on decision 13), `engine/tests/notice_test.cpp`, `engine/tests/combat_test_util.h` (`standInLine`), the existing tests in Step 6, `engine/CMakeLists.txt` (:104); create `engine/tests/melee_dispatch_test.cpp`, `engine/tests/order_notice_screen_test.cpp`.
**Ledger:** S10-5 (render test for the notice modal, which reuses `ModalKind::kTurn`'s `NoticeBox`), S11-4 (record `battle_screen*.cpp` growth). Wrong-comment row owned by T4: `presentation.cpp:65` and `presentation.h:28-34` (`0048c510` is also the surprise attack, Q2).
**Contract:** behaviour change; commits split rules-dispatch / notice-rules / notice-shell. Test count **T3 tip + 20** (19 if T-pin P6 shows the indirect branch never reaches `490817`; record which).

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
// Both title and body are shown: the title through NoticeBox::setTitle (coordinator ruling on
// drafting decision 13: the player must see "SURPRISE ATTACK !!!" as the original shows it).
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

12. `TEST_CASE("A human melee order on a surprise target shows SURPRISE ATTACK body 21 before resolving; OK resolves it", "[stage16][notice-screen]")` — after `devIssueAttack`: `BattleScreenTestApi::orderNoticeOpen(s)`, `orderNoticeTitle(s) == kSurpriseAttackTitleText`, `orderNoticeText(s) == kCaughtBritchesDownText`, state and `rngState` unchanged, attacker not fired; Enter → the attack resolves (`units[0].fired`), the result modal sequence opens (`turnModalOpen()`, last entry the result table).
13. `TEST_CASE("No notice on an ordinary target, after a flank WARNING Yes, or on a refused order", "[stage16][notice-screen]")` — ordinary (standInLine) target: the result modal directly; the flank fixture with a surprise target: WARNING, Yes → resolves with no order notice; a refused order (no supply): the refusal modal only.
14. `TEST_CASE("The notice follows the Charge confirm and the Specialist picker", "[stage16][notice-screen]")` — an armed paid Charge on a surprise target: the Charge confirm first; Yes → the order notice; OK → resolution; a Specialist attacker on a two-unit surprise hex: the `0x68` picker first, then the notice.
15. `TEST_CASE("An AI attack on a surprise target shows no order notice (00483e50 audience 3 under autoplay)", "[stage16][notice-screen]")` — AI-controlled current side, `devIssueAttack`: no order notice, the attack resolved, `result.meleeReason == kSurprise`. **Under the P2 fallback** this test instead asserts the notice text is the first entry of the result modal queue and the attack resolved before it (Step 5b).
16. `TEST_CASE("render() draws the open order notice with its title (S10-5 rule)", "[stage16][notice-screen]")` — `installMenuFont`; before: `countIndex(before, 63) == 0`; with the notice open: `countIndex(open, 63) > 100` (the wood frame) and body-ink pixels present in the title band above the body (the band `NoticeBox` reports for its title, below); after Enter and draining the result modals: `== 0`.
20. `TEST_CASE("NoticeBox draws an optional title above the body and keeps its untitled layout unchanged", "[stage16][notice-screen]")` (in `notice_test.cpp`) — an untitled box renders byte-identically to today (framebuffer hash before/after the change, captured first); a titled box's panel is taller by one line height, the title is centred and drawn in the body ink, the OK button and dismiss keys behave as before; `title()` returns the literal.
17. `TEST_CASE("A ranged order on a hostile hex whose first occupant was attacked from behind shows NOTICE body 20 before resolving", "[stage16][notice-screen]")` — a Range 5 attacker; the target's opposite byte set for the direction from the attacker (P7); notice `kAttackFromBehindText`; OK resolves.
18. `TEST_CASE("An indirect order shows the notice for its final hex", "[stage16][notice-screen]")` — only if P6 shows `490817` is reached for indirect orders: a forced hit (`FixedRng` as `indirect_fire_screen_test.cpp` does) on a surprise-qualifying hostile hex → `{385, 21}` before resolution; a scatter onto a friendly hex → no notice. Otherwise omitted (count + 18) and the omission recorded with P6's evidence.
19. `TEST_CASE("A real map left-click on a surprise target opens the order notice; OK resolves the attack", "[stage16][notice-screen]")` — the click path (`BattleScreen::handleEvent` → `BattleScreenInput::handleMapLeftClick` → `dispatchAttackOutcome`, `battle_screen.cpp:2043-2053`), using `cwg2::test::leftClickHex` from `battle_screen_test_util.h`: the notice opens, nothing resolved; Enter → resolved and the result modals follow.

### Step 5 (shell): implementation

- [ ] `notice.h`/`notice.cpp` — the optional title (one field, one draw call, reusable by any titled notice):

```cpp
    // An optional title line drawn centred above the body (the original's 00483e50 title
    // argument, e.g. 382 "NOTICE", 385 "SURPRISE ATTACK !!!"). Empty = today's untitled layout,
    // byte-identical. Set before the first render.
    void setTitle(std::string title) { title_ = std::move(title); }
    const std::string& title() const { return title_; }
```

  `layout` adds one line height above the body when `title_` is non-empty; `render` draws it with one `drawText` call in the body ink, centred in the panel. No other widget changes. **The WARNING title (383, `kFlankWarningText`)** is shown by `ConfirmModal`, not `NoticeBox`, so it cannot use this field; the same one-field change on `ConfirmModal` would serve it, the Charge confirm's 387 and the indirect question's empty title. Out of T4's scope: recorded as a WATCH row for T9 (DRAFTING DECISION 13). The result-queue NOTICE boxes (strings 28, 29, 31/33: title 382 in the original) could also use `setTitle`; also listed for T9, not changed here (it would alter every attack-result screen and its render tests).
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
    auto box = std::make_unique<NoticeBox>(ladderNoticeBody(pending->notice.bodyId));
    box->setTitle(ladderNoticeTitle(pending->notice.titleId));  // 382 "NOTICE" / 385 "SURPRISE ATTACK !!!"
    openTurnModal(std::move(box));  // the same wood-styled kTurn modal; the queue stays empty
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

  and its caller (:1809) passes `ctx`. `battle_screen_test_api.h`: `orderNoticeOpen(s)` (= a kTurn modal open with purpose kOrderNotice), `orderNoticeText(s)` and `orderNoticeTitle(s)`.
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

- [ ] Full suite serial and parallel: **T3 tip + 20** (or 19), 0 skipped.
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
| `openOrderNotice` omits `setTitle` | T4 tests 12, 16 |
| `NoticeBox::layout` reserves the title line even when the title is empty | T4 test 20 (untitled hash) |

- [ ] **Written prediction (before running the grinds), in `t4/INDEX.md`:**
  - Byte-identical (strict): BULL1 grind, 3VICKS2-ai1, BULL1-ai0, MALVER2-ai1-end1, WASH2-ai1-end1 (no melee); HARDEE1 grind and its Charge run, ANTI5 and its Charge run, 2FRED1, 3VICKS3H, 2VICKS5, HARDEE2, VICKS1, MCDL1, GETTY1 (every melee line has reasonOriginal 0, so the dispatch, the RNG stream and every value stay; the notice predicate draws nothing). AI runs: the screenshots stay identical if P2 holds (no modal for the AI); under the P2 fallback a run whose last attack was a surprise ends with a modal open — none of the strict runs has one.
  - Changed: KENNES1 2012, KENNES1 2013, 2VICKS1 (seeded), 2VICKS2-ai0-end1 and SHILOH1-ai0-end1 (AI). On each line whose `reasonOriginal` is 2: `ATK|…|kind=melee` → `kind=rearAttack`; `MELEE|…|reason=0` → `reason=2`; forward firepower gets the scale-down (attackers class 1 or 2: ×1/3 before rounding; record each attacker's class), so defender casualties drop to roughly a third (severity is close to linear below the 0.5 cap); the defender leader roll gets +0.05 (DRAFTING DECISION 3); `coverRearState` = 1 on the predictor and the morale check (record `ao` and the outcome), no CR 0x18 (only matters when `ao` = 2). Stat decrements draw nothing after T2b, so their changes are exact from the `DEC|` n values (smaller severities → smaller hot-lead N → f(N, p)); later lines shift through the RNG stream only where a leader-roll outcome changes the draw count (a hit draws damage and replacement draws) and, in the AI runs, through changed AI decisions; attribute each by the first earlier line whose draw count changed. With T2d in, a surprise switch also changes nothing about `defensesThisTurn` (the increment does not depend on the wrapper unless P-b of T2d says so — check). The seeded grinds may run more attacks before the defender retreats (smaller casualties).
- [ ] Run the 21 commands; compare against T3's `grinds/<tip>/`; attribute every difference per the procedure (probe: print `reason`, the forward `scaleDownFlag`, `fp` and the leader-roll threshold for the first differing attack at base and head).

### Step 8: Size check and commits

Budget: `combat.cpp` ≤ T3 tip + 10; `combat_eligibility.cpp` ≤ 260 (230 + ~25); `attack_plan.cpp` ≤ 165; `presentation.h` ≤ 260; `battle_screen_attack.cpp` ≤ 420; `battle_screen.cpp` ≤ T3 tip + 30; `battle_screen_input.h` + ~25. Record actuals.

Commits (rules first; the shell commit builds on it):

```sh
# T4a -- see Step 3 (rules dispatch + predicate + census)
git add engine/src/shell/screens/battle_screen_input.h engine/src/shell/screens/battle_screen_attack.cpp \
  engine/src/shell/screens/battle_screen.h engine/src/shell/screens/battle_screen.cpp \
  engine/src/shell/screens/battle_screen_test_api.h engine/src/shell/notice.h engine/src/shell/notice.cpp \
  engine/tests/notice_test.cpp engine/tests/order_notice_screen_test.cpp \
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
7. **S15-D34 in T3 (commit T3e).** The ledger trigger fires on T3's split of `resolveMoraleOutcome`, so T3 pays it, touching `applyCasualtySeverity`'s and `rollLeaderCasualty`'s signatures (18 call sites) and deleting one save test. It is neutral and separately committed; the coordinator may defer it to a later touch (the count is then T2d tip + 9).
8. **`attack_steps.{h,cpp}`** is a new translation unit holding the per-shot primitives both bodies share, so T3 does not leave the forward loop and the return shot written twice. Alternative: keep the ranged body untouched in `combat.cpp` and copy the shared parts into `melee_resolution.cpp` (shorter T3, duplicated code until T5).
9. **The CR 0x18 site stays in the epilogue in T3**, reading `result.attackerSlotOutcome`, because it must follow the Charge's `units[0].historyStat` credit to stay byte-identical when the attacker is `units[0]`; T7 deletes it, T8 re-adds it inside exchange 2.
10. **`orderLadderNotice`, not `meleeLadderNotice`.** The spec names the predicate `meleeLadderNotice`; owner ruling 5 extends it to the ranged ladder, so the plan names it `orderLadderNotice` with a `LadderKind` parameter. Alternative: keep the spec's name.
11. **The notice is computed by `planAttack`** (`AttackPlan::ladderNotice`), at plan time, so it is evaluated in the pre-move state exactly where the original's ladder runs, for human and AI alike, and the flank-WARNING exclusion falls out of the plan. Alternative: compute it in the shell's `proceedWithPlan`.
12. **The notice is shown before resolution for a human** (spec B1 "immediately before `finalizeAttack`", engineering decision 16 "shown before resolution; no new modal kind"): a pending state like the flank confirm, displayed through the existing `ModalKind::kTurn` `NoticeBox` with a new `ModalQueuePurpose::kOrderNotice`, and the attack executes on OK. This reuses the modal kind (no S10-5 fold entry) but still gets a render test. Alternative: queue the notice as the first entry of the attack-result modals (after the clips) — simpler, but shows it after the combat instead of before.
13. **(Overruled by the coordinator; now:) titles are rendered.** `NoticeBox` gains one optional title field (`setTitle`), drawn centred above the body; the order notice uses it for 382/385, pinned by literal and render tests. `kFlankWarningText`'s WARNING (383) is a `ConfirmModal`, which this field does not reach; adding the same field to `ConfirmModal` (WARNING 383, Charge 387) and using `setTitle` on the result-queue NOTICE boxes (28, 29, 31/33) is listed as a T9 WATCH row, not done in T4.
14. **The ranged notice vs the `0x69` picker order** (T-pin P6): if the original shows the notice before the picker, the port keeps its order (picker first, then the notice) and records a port bound rather than restructuring `resolveOrDeferStackChoice`.
15. **T4's census migrates fixtures with `standInLine` (formation 1)** rather than changing expected values, with a stop-and-report threshold of 5 changed expected values (21 tests measured — 19 from the rules switch, 2 more from the pending notice — all fixture-only by inspection of their subjects, plus T2's own test 4(a), rewritten deliberately).
16. **T2a's replay tests are hidden (`[.]`)** and staged: one visible f(N) check at T2a; three hidden tests enabled by T5 (exchange-1 decrement calls), T6 (a5's resolution) and T7 (everything). The injection is a null-default `AttackTestSeam` in `AttackOptions` (firepower per shot, a no-leader-hit stub), consumed in one place (`resolveAttack` until T3, then `fireShot`), not a scripted `Rng`.
17. **The decrement record's plumbing** is a defaulted trailing `DecrementLog* log = nullptr` on the three decrement helpers, `RetreatRollInputs` and `prepareAttackFormation`/`applyFormationChange`, so T2 leaves the 33 `attrition_test.cpp` call sites alone (T2b rewrites them anyway); T3 carries it in `AttackStepInputs`. Alternative: a required parameter in T2 (more churn twice).
18. **T2d also clears `attackedFromDir` at the turn start** (errata 2), as its own commit with a test, because `004c0970` zeroes `+0xcc` and `+0xa4..+0xa9` at the same site and a stale byte changes T4's dispatch on later turns. Alternative: leave it for a later stage with a ledger row.
19. **T2b moves `statDamageSuccessProbability` and `StatDamageMode` into `stat_roller.h`** with the roller, so the decrement's p and its count live in one header. Alternative: keep p in `combat.cpp`.
20. **T2b's `kOracleF65` is the one f table in the tests**, introduced by T2a's fixture (T2a must check observed deltas before the roller exists) and reused by T2b's roller test; no second hand-written table.
21. **T2c's difficulty ≠ 0 arm**: if pinned, `fireEstimateBaseTerm` takes the difficulty and every caller threads it from one entry point per path; if not pinned, the signature stays and difficulty 1/2 keep stat8 (port bound 8). The stat9-refresh discrepancy (coordinator T-pin) is fixed in its own commit before the term1 commit, or T2c stops.
22. **T2d's `+0xcc` increment lives in `resolveAttack`'s shared epilogue** (all four dispatches, per `00461fd0`'s pinned test), so T3's extraction does not move it and part B's melee sequence need not repeat it.

## Contradictions found in the spec or notes

- **C1** — moved to "Spec errata found while planning" (coordinator ruling).
- **C2 — "every existing line byte-identical" (spec (a)).** True for the lines themselves, but the HARDEE1 grind stdout and the 2VICKS5 log are not byte-identical files after T2 (they gain the new lines); the plan defines the "new-lines-only" comparison level for exactly those two artifacts.
- **C3 — unpinned melee behaviours.** At `88c4b9d` no test kills four mutants of today's melee path (rear forward scale-down, leader-roll rear bonus, predictor and morale `coverRearState`) nor the melee attacker's hot-lead from the return shot (survivors table in T3). The spec's T3 says "all 1474 tests" prove neutrality; they do not cover these, so T3 adds characterization tests first.
- **C4 — engineering decision 16 vs "shown before resolution".** "No new modal kind" and "shown before resolution" are both satisfiable only by deferring the attack behind the existing `NoticeBox` (DRAFTING DECISION 12); the spec's "queues it with the existing NoticeBox immediately before `finalizeAttack`" reads as that.
- **C5 — fixture blast radius of the surprise case.** The spec does not mention that `BattleUnit::formation` defaults to 0, which makes most synthetic melee defenders surprise targets after T4; 19 existing tests fail (Step 6).
- **C6 — the ranged notice's target hex.** The spec (B1) speaks of the ranged path's attack-from hex as the open question; the decomp also shows the ranged call takes the post-scatter `*param_2` as its target, so an indirect order's notice follows its final hex (T-pin P3/P6, test 18).

- **C7 — resolved by amendment 2.** The oracle fit's two findings (the reseeding roller; a3's inferred start) are built into the amended T2a (real roller, injected DF/AF/leader, a3 from 72/60/896 marked NOT ESTABLISHED) and T2b.

## Spec errata found while planning

Recorded for the coordinator; the spec is not reopened for them.

1. **T4's expected surprise lines are incomplete.** The spec's task table (T4 row) names the KENNES1 and 2VICKS1 grinds and says 2FRED1 does not switch. Measured at `88c4b9d`, the AI runs **2VICKS2-ai0-end1** (both melee lines, hex 4315: a battery in formation 0 listed first; one line a Charge) and **SHILOH1-ai0-end1** (its single Charged melee line, a class-1 defender in formation 0) also have `reasonOriginal` 2 and switch at T4. T4's prediction lists all five runs.
2. **The port never clears the attacked-from bytes at the turn start.** `004c0970` zeroes `+0xa4..+0xa9` (orders.md §5b; oracle F1: 2021's byte 3 cleared across the a2/a3 boundary), but `resetUnitsForNewTurn` (`turn.cpp:46-49`) still says "no BattleUnit mirror exists" although `attackedFromDir` has mirrored them since Stage 7. Not in the spec's scope list; it changes `00463840`'s rear result on later turns. Proposed fix inside T2d's reset commit (DRAFTING DECISION 18).
3. **`applyFormationChange` uses its `Rng*` as the "apply formation fatigue" flag** (`orders.cpp:466`); the spec's T2b list says "the formation fatigue (`kFormFatigue`)" without noting that removing the `Rng` removes the flag. T2b replaces it with an explicit input.
4. **The decrement record's N = 0 calls.** The spec says the callers call `00466b80` even with N = 0; the port's helpers skip such calls before reaching the roller. T2 records them with `n=0` so the `DEC|` call list matches the original's call list; no value is affected.

## Test-count chain (previous tip + N is binding)

| Task | + | Total if every earlier task lands as planned |
|---|---|---|
| base `e630606` | — | 1474 |
| T2 | +12 | 1486 |
| T2a | +1 (3 hidden) | 1487 |
| T2b | +3 | 1490 |
| T2c | +2 (+1 if the stat9 refresh fix lands) | 1492 (1493) |
| T2d | +4 (+1 for DRAFTING DECISION 18) | 1496 (1498) |
| T3 | +8 (T3e deletes one save test; +9 if S15-D34 is deferred) | 1504 (1506) |
| T4 | +20 (19 if the indirect notice test is omitted per P6) | 1524 (1526) |

Part B adds +1 each when T5, T6 and T7 enable the staged replay tests.

## Coordinator rulings on part A (2026-11-20, binding)

Accepted as drafted: decisions 1–12 and 14–16 (decision 4: the wrapper switch stays in T4; decision 7: S15-D34 in T3e; decision 12: the notice before resolution through a pending state, `kOrderNotice`, render test). The T3a characterization tests stay. **Decision 13 overruled:** the titles are rendered (now decision 13 as written). C1 moved to the errata; C2's "new-lines-only" level accepted and defined in COMMON. T2 gains the `DEC|` record; T2a is planned per amendment 2 with staged greens; T2b, T2c, T2d added; T2c carries the stat9-refresh T-pin and T2d the `00461fd0`/reset T-pins. Decisions 17–22 are new in this revision and await the coordinator.

## Questions for the owner

None.


## Coordinator rulings (binding; added 2026-11-20 after drafting)

1. Drafting decisions 1–12, 14–16, 19, 20 and 22 are accepted as drafted. Decision 13 was
   overruled before the follow-up commit (titles are rendered; see T4).
2. Decision 17 (the decrement log as a defaulted trailing pointer) is accepted for T2 only. T2b
   removes the `Rng` parameters from the same helpers; at that touch the T2b author decides,
   and the T2b quality reviewer rules, whether the log pointer becomes a required member of an
   inputs struct. No helper may end the stage with more than one defaulted trailing parameter
   (ledger S11-1).
3. Decision 18 is accepted: T2d clears `attackedFromDir` at the turn start in its own commit,
   after the T2d spec reviewer re-derives `004c0970`'s clear of `+0xa4..+0xa9` from bytes. Its
   grind effect is predicted and attributed separately from the `+0xcc` term.
4. Decision 21 is accepted: the difficulty ≠ 0 arm of `00466190` is ported only if pinned from
   bytes; otherwise it is a recorded port bound and a close-out issue draft.
5. Owner's standing permission (2026-11-20): artifacts derived from his dumps of the original
   game may be committed without asking. The T2a fixture is a checked-in file.
6. Owner's words for T2b (ruling 7 of the spec): "Make sure the code is clean and maximally
   reused as you're doing this." The T2b quality review does not approve while a second roller,
   a per-caller variant or a parameter that carries nothing survives.
7. Every fresh worktree needs, before the first test run: `export
   SDKROOT=/Library/Developer/CommandLineTools/SDKs/MacOSX26.5.sdk`, an untracked symlink
   `gamefiles -> /Users/aaymeloglu/git/cwg2/gamefiles`, and `CWG2_DATA=/Users/aaymeloglu/git/cwg2/iso`.
   Builds and test runs are run in the foreground.
