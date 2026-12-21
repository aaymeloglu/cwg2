# CWG2

A native macOS port (C++20, SDL2) of Civil War Generals 2 (1997), with the
game logic recovered from the original binary. Andy owns the game; Ghidra
decompilation of it is the sanctioned method. Keep `README.md` focused on
installing and playing the game.

This file is the process of record. Older stage specs, plans and progress
notes are history: where they disagree with this file, this file wins.

## Where things are

- `engine/` contains the port. CMake links the six runtime directories in
  `engine/data/CWG2DATA/` and the HD movies in `engine/data/video_hd/` beside
  the executable. It copies `Civilwar.ini` and `aiprefs.txt` there too.
- `tools/cwg2tool.cpp` builds as `./build/cwg2tool`. Use `view` for images,
  `play` for WAV, `video` for SMK and `info` for asset and game data summaries.
- `iso/` (raw CD) and `gamefiles/` (installed Windows files) are gitignored
  references. For the Wine oracle see `docs/oracle/setup.md` and `./oracle.sh`.
- `re/notes/`: what is known about the original, with addresses. Start at
  `implementation.md`. Stage pins live here too.
- `re/notes/deviations.md`: every original bug the port fixes instead of
  reproducing.
- `re/export/`: stage evidence (pins drafts, sweep logs). It is
  gitignored, so commit from it with `git add -f`.
- `docs/formats/`: the game's file formats.
- `docs/superpowers/QUALITY-LEDGER.md`: refactors deferred by reviewers.

## Fix shape

This is the default. Working through open issues is a series of fixes, not a
stage.

- One agent per fix and one issue per PR. Combine issues only when they need
  the same code change.
- Pin only what the fix rests on, in the note that already covers it. No
  written plan.
- One review, by someone who did not write the fix. No separate audit.
- Verify once, before the PR: ctest and the annotation checks, plus the sweep
  and mutation checks where "Verifying fidelity" calls for them.
- After a rebase without conflicts, rerun only ctest. After conflicts, also
  rerun the checks that cover the conflicting code.
- If the fix grows past this, stop and offer Andy the smaller options or a
  stage.

## Stage shape

Use this only for work Andy has agreed is a stage. A stage has a fixed scope,
agreed with Andy before work starts.

1. **Pins.** One pass over the disassembly per function, written to
   `re/notes/`. Each pin cites the addresses it rests on.
2. **Plan.** A task list, the pinned facts each task depends on, and the lane
   each task belongs to. A few hundred lines at most. No pre-written code, no
   expected test counts, no line-number references into source.
3. **Implement by lane.** Tasks that do not share files form separate lanes
   and run at the same time, each in its own worktree. Tasks inside a lane run
   in order.
4. **Review per lane.** One reviewer per lane, once the lane is complete,
   covering both fidelity and code quality.
5. **Whole-stage audit.** One fidelity audit of the finished stage against the
   binary. Per-lane reviews miss unported branches that this catches.
6. **PR.** Squash-merge after the required checks pass.

## Scope and rulings

- A finding outside the agreed scope becomes an issue. It is ported in the
  current stage only when the stage cannot be correct without it.
- When research shows the scope is larger than agreed, stop and give Andy the
  smaller options. Do not absorb the growth.
- File issues, push topic branches, and open PRs for agreed work without
  asking. Squash-merge after local verification, review and required CI
  checks pass, unless Andy asks to review or merge the PR himself.
- A genuine bug in the original (broken play, or a contradiction of the game's
  intent) is not ported once Andy rules on it: port the intended behaviour, put
  a `DEVIATION (#issue)` comment at the site, and add a row to
  `re/notes/deviations.md`. Harmless quirks are ported faithfully.
- A deviation's issue is a record, not open work. Close it once the deviation
  is ported and its row is recorded (`Closes #n` in the PR body). An issue
  stays open only for work still owed; the goal is no open issues when the
  port is done.
- When asking Andy for a ruling, explain the behaviour in player terms with a
  worked example, not only addresses.
- Committing artifacts derived from oracle dumps is always fine.

## Verifying fidelity

- A claim about the original's behaviour is derived from bytes once, then
  checked once by someone who did not write it. Not more.
- Prefer executable evidence over a second reading. The recorded oracle dumps
  in `re/dumps/` and the replay fixture in `engine/tests/` settle questions
  that repeated reading does not; use them first when they cover the case.
- Where a differential test against the original covers a behaviour, that test
  is the fidelity review for it. The reviewer checks the test, not the bytes.
- Andy's oracle sessions are for what code inspection cannot settle. Exhaust
  the decompilation, raw bytes and corpus first, and say what was tried.
- Mutation checks are for the gate a change introduces: at most five per fix or
  stage task, run by a script, in parallel (pattern:
  `re/export/a1-evidence/mutate_a1.py`). Give the result in the PR body;
  do not commit the script or its log.
- Sweep the campaigns once per PR, just before opening it, and only when rules
  or computer-player code changed. Commit the log only when outcomes changed:
  it is the next baseline.

## Checking behaviour without the GUI

Andy uses this machine while agents work. Do not open the game window or inject
mouse and keyboard input unless he agrees. These cover the same ground:

- `./build/cwg2 --campaign <CMP stem> --side <0|1> --max-battles 64`
  plays a campaign headless, both seats AI, one line per battle. Run it for
  every `.CMP` and both sides and diff against the latest
  `re/export/*-evidence/headless_sweep_*.log`: an unintended outcome
  change shows up there. `re/export/s58-baseline/sweep.sh <out.log>` runs them
  all; the newest committed `headless_sweep_*.log` is the baseline. When one
  commit added several, use the one whose header says outcomes changed.
- `--play-to-end --scenario <stem>` plays one battle; `--screenshot` renders a
  frame. The other dev flags are documented beside their resolvers in
  `engine/src/main.cpp`.
- `engine/tests/menu_flow_e2e_test.cpp` drives the real screens through
  `ScreenManager`. The hidden `[.soak]` test (`campaign_soak_test.cpp`) runs
  whole campaigns through them with saves, reloads and Armory purchases; its
  environment variables are documented at the top of the file.

## Code quality

- Reuse before adding. Name the sibling helper in the brief and use it.
- A refactor a reviewer defers goes in `docs/superpowers/QUALITY-LEDGER.md` and
  is folded in at the next touch of that file.
- No line-count budgets for files. Split a file when it has two jobs.
- Comments state current behaviour, the original's addresses, and the
  evidence; delete superseded explanations.

## Running agents

- The coordinator may make small edits itself (comments, renames, a fix of a
  few lines) instead of sending them back for a fix round.
- One fix round per review. If a second is needed, the coordinator reads the
  disagreement and rules.
- Briefs point at files; they do not restate them. That includes open rows in
  the quality ledger: name the row ids.
- Builds and tests run in the foreground. Never background a run and wait for a
  notification: subagents that do so stall. If a run is too long for one
  foreground call, wait on a PID or a file with a timeout, never on `pgrep -f`.
- Keep progress notes short: current state, open rulings, next step. Git
  history holds the rest.

## Environment

- Configure with
  `SDKROOT=/Library/Developer/CommandLineTools/SDKs/MacOSX26.5.sdk cmake -S engine -B build -G Ninja`
  (the 27.0 SDK breaks the link). The default build type is `RelWithDebInfo`.
- Run `cmake --build build` for the game, asset toolkit and tests. Keep the
  same SDKROOT exported for the build.
- Leave `CWG2_DATA` unset to exercise the bundled data. For full CD corpus
  tests, set it on the test command to the absolute path of `iso/` or
  `iso/CWG2DATA`. Link the root checkout's `gamefiles` into a worktree for
  checks against the Windows install. These external checks skip if absent.
- `--data <CWG2DATA directory>` overrides `CWG2_DATA` and replaces the entire
  runtime data root. `--exec-dir` overrides `CWG2_EXEC_DIR` for settings only.
  A directory without `aiprefs.txt` gives the AI's no-file defaults.
- A worktree checks out the HD videos (`engine/data/video_hd`, Git LFS, 1.1 GB)
  from the local LFS cache. Create it with `GIT_LFS_SKIP_SMUDGE=1` to leave
  them as pointers when the lane doesn't touch video: movies are then skipped
  in a window and the `[hdvideo]` tests skip.
- Each worktree has its own build directory. Do not copy another worktree's
  `_deps`.
- Run `ctest --test-dir build -j8` (about 10 s).
- Before opening the PR, also run CI's annotation checks, which ctest does not
  cover:
  `python3 -m unittest discover -s re/scripts`,
  `python3 re/scripts/LintAnnotations.py re/annotations`, and
  `python3 re/scripts/CheckCoverage.py <re/functions.txt | re/functions-promoted.txt> re/annotations --strict`.
- The Mac sleeps with the lid closed, and runs then slow about 16 times. Hold
  it awake for any long run, and tell Andy if the hold drops.
- Remove a stage's worktrees and merged branches after its PR merges.
