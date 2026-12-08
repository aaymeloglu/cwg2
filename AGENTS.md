# CWG2: how work is done here

A native macOS port of Civil War Generals 2 (1997), with game logic recovered
from the original binary. Layout and build basics are in `README.md`.

This file is the process of record. Where it disagrees with an older stage
spec, plan, or progress note, this file wins. The older documents are history,
not instructions.

Claude Code reads this file directly (v2.1.277 or later, with no `CLAUDE.md`
in the tree). Do not add a `CLAUDE.md` or `CLAUDE.local.md`: either one stops
it reading this file. Plans and notes from before the rename call it `CLAUDE.md`.

## Why this file exists

Stage 15 took 46.5 hours of wall time to land 2,699 lines of engine source.
Measured from the session transcripts, the time went to a strictly serial
task chain (about 4.3 hours per task, eight tasks), re-reading the same
disassembly three to five times per fact, a 7,605-line plan that pre-wrote
4,814 lines of code, and about 13 hours in which no agent was producing
anything. The rules below target those costs. Builds and the test suite were
not the problem and need no special handling.

## Stage shape

A stage has a fixed scope, agreed with Andy before work starts.

1. **Pins.** One pass over the disassembly per function, written to
   `re/notes/`. Each pin cites the addresses it rests on.
2. **Plan.** A task list, the pinned facts each task depends on, and the
   lane each task belongs to. A few hundred lines at most. No pre-written
   code, no expected test counts, no line-number references into source.
3. **Implement by lane.** Tasks that do not share files form separate lanes
   and run at the same time, each in its own worktree. Tasks inside a lane
   run in order.
4. **Review per lane.** One reviewer per lane, once the lane is complete,
   covering both fidelity and code quality.
5. **Whole-stage audit.** One fidelity audit of the finished stage against
   the binary. This stays: it found a real unported branch in Stage 15 that
   every per-task review had missed.
6. **PR.** Andy squash-merges.

## Scope

- A finding outside the agreed scope becomes an issue draft. It is ported in
  the current stage only when the stage cannot be correct without it.
- When research shows the scope is larger than agreed, stop and give Andy the
  smaller options before continuing. Do not absorb the growth.
- File issues without asking. Ask Andy before pushing or opening a PR.
- A genuine bug in the original (broken play, or a contradiction of the game's intent) is not ported once
  Andy rules on it: port the intended behaviour, put a `DEVIATION (#issue)` comment at the site, and add a
  row to `re/notes/deviations.md`. Harmless quirks are ported faithfully.
- A deviation's issue is a record, not open work. Once the deviation is ported and its row is in
  `deviations.md`, close the issue, citing the row and the PR (put `Closes #n` in the PR body so the
  merge does it). An issue stays open only for work still owed. The goal is no open issues when the
  port is done.
- Committing artifacts derived from oracle dumps is always fine.

## Verifying fidelity

- A claim about the original's behavior is derived from bytes once, then
  checked once by someone who did not write it. Not more.
- Prefer executable evidence over a second reading. The recorded oracle dumps
  in `re/dumps/` and the replay fixture in `engine/tests/` settle questions
  that repeated reading does not; use them first when they cover the case.
- Where a differential test against the original covers a behavior, that test
  is the fidelity review for it. The reviewer checks the test, not the bytes.
- Andy's oracle sessions are for what code inspection cannot settle. Exhaust
  the decompilation, raw bytes, and corpus first, and say what was tried.
- Mutation checks are for the gate a change introduces: a handful per task,
  run by a script, in parallel. Not a hand-run batch per commit.

## Code quality

- Reuse before adding. Name the sibling helper in the brief and use it.
- A refactor a reviewer defers goes in `docs/superpowers/QUALITY-LEDGER.md`
  and is folded in at the next touch of that file.
- No line-count budgets for files. Split a file when it has two jobs.

## Running agents

- The coordinator may make small edits itself (comments, renames, a fix of a
  few lines) instead of sending them back for a fix round.
- One fix round per review. If a second is needed, the coordinator reads the
  disagreement and rules.
- Briefs point at files; they do not restate them.
- Builds and tests run in the foreground. Never background a run and wait for
  a notification. Wait on a PID or a file with a timeout, never on `pgrep -f`.
- Keep progress notes short: current state, open rulings, next step. Git
  history holds the rest.

## Environment

- Every fresh configure needs
  `export SDKROOT=/Library/Developer/CommandLineTools/SDKs/MacOSX26.5.sdk`.
- A fresh worktree needs an untracked `gamefiles` symlink to the root
  checkout's `gamefiles`, and `CWG2_DATA` pointing at the root's `iso`, or
  corpus tests skip.
- Each worktree has its own build directory. Do not copy another worktree's
  `_deps`.
- Run `ctest -j8`. The suite is about 155 seconds of test time run serially.
- The Mac sleeps with the lid closed, and tests then run about 16 times
  slower. Hold it awake for any long run, and tell Andy if the hold drops.
- Remove a stage's worktrees and merged branches after its PR merges.
