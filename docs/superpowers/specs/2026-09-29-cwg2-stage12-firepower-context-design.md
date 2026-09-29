# CWG2 Stage 12 — Firepower Cover Context and Morale Ratios: Design

**Date:** 2026-09-29
**Status:** Brainstorm scope, architecture, validation, and written spec
approved by Andy on 2026-09-29 (spec approval after commit `16fee55`).
**Parent spec:** `2026-07-04-cwg2-mac-port-design.md`
**Previous stage:** Stage 11, PR #33, merged at `60d9e25`; reported baseline
1247/1247 tests green. This documentation pass has not rerun that suite.
**Branch:** `stage12`, cut from `main @ 60d9e25`.

## Goal and approved scope

A Medium stage anchored on GH #22: faithfully thread the original firepower
cover context through the existing combat and deterministic-estimate paths,
and repair the two affected morale-ratio consumers. First fold the existing
firepower arguments into `FirePowerContext` in a behavior-preserving commit.
Then implement the pinned behavior with tests that distinguish the cover
modes and shooter/target roles.

Andy selected approach A, the complete #22 behavior boundary. The other
approaches considered were a Small deterministic-ratio-only fix, leaving
live combat cover behavior deferred, and a Large firepower-fidelity stage
also adding elevation and other omitted terms. Neither was selected.

The end state is one shared firepower calculation with explicit context at
its callers; correct per-occupant firepower aggregation; a reachable,
evidence-backed well-supported escape in `predictBreakOutcome`; and faithful
ratio magnitudes in `retreatCheck`. Changed combat outcomes must be explained
by the pin, not hidden by weakening regression assertions.

## Evidence found during brainstorming

These findings establish the work boundary. The execution pin independently
verifies them and produces the complete caller matrix before behavior changes.

- `004654d0_FUN_004654d0.c` forwards its sixth parameter to `FUN_00466220`
  and separately gates the class-5, formation-0 cavalry adjustment with it.
  Therefore #22 is not solely a missing gate on the cavalry multiplier.
- `00466220_FUN_00466220.c` has distinct zero/nonzero modes. Zero selects
  prepared or natural cover using the rear getter and the shooter's dug-in
  state. Nonzero uses natural cover for Range < 1 and class != 3; otherwise
  it returns 1.0. The source reads `g_FormulaAttackNumberFinalScale`, whereas
  the port currently multiplies cover by 0.1. The pin must verify the actual
  constant and correct this discrepancy if confirmed.
- The cavalry block in `004654d0` builds terrain effects for the shooter but
  tests the opponent's dug-in flag when selecting prepared versus natural
  cover. The port currently reuses a cover value selected using the shooter's
  dug-in flag. Verify the operand ownership and rear getter from bytes;
  sharing terrain lookup does not justify conflating distinct selectors.
- `00465830_FUN_00465830.c`, the separate HandtoHand formula family, calls
  `00466220` with mode 1 and has no counterpart of `004654d0`'s cavalry
  adjustment block. Its existing weapon, strength, and supply distinctions
  must survive this stage.
- `00465420_FUN_00465420.c` sums each occupant of the supplied hex as the
  SHOOTER against its first parameter as TARGET, with `param_6=0`.
  This direction was independently checked in raw disassembly at
  `0x465420..0x4654cf`: the occupant is loaded into EDX and pushed at
  `0x46549b` as argument 1; EBX carries the helper's first parameter and
  is pushed at `0x465493` as argument 2; the sixth argument is zero.
- `00464760_FUN_00464760.c` obtains the single term with
  `004654d0(attacker, defender, 0, 0, 0, 1)` and the aggregate with
  `00465420(attacker, defenderHex, 0, 0, 0)`. The port instead sums the
  attacker's shots against each defender. That is an additional defect in
  the affected consumer, not merely a consequence of the missing toggle.
- `00463f20_combat_DrlRetreatCheck.c:74-75` uses a direct opponent-to-unit
  estimate with mode 1 and a unit-hex aggregate against the unit with mode 0.
  Retain this consumer's distinct direction and ratio ordering.
- `orders.md` section "1b. Charge" includes the Stage 11 T4 correction:
  `0048c510:330` carries the HTHCF conjunct, like `0048aba0:329`.
  Both melee and rear-attack exchange-skip behavior remain binding.

The current #22 diagnosis and `combat.h` explanation attribute the impossible
predictor ratio to identical toggle-less terms. They must be rewritten to
include the aggregate-direction defect. The implementation must not construct
a test around the assumption that toggling the cavalry factor alone restores
the escape.

## Architecture and data flow

### 1. Behavior-preserving context fold

Define `FirePowerContext` in the rules API alongside the firepower functions.
Initially collect the existing rear-attack, return-formula, two-defender-stack,
and stack-choice arguments without changing their meaning. Migrate
`firePowerCore`, `attackFirePowerTotal`, `firePowerDeterministic`, and all
production/test callers. Do not retain a second positional overload as a
permanent compatibility layer.

Keep RNG ownership explicit: the live wrapper consumes the existing draw;
the deterministic wrapper supplies a multiplier of 1.0 without an RNG
dependency. Preserve multiplication order, per-wrapper rounding/clamping,
early-return behavior, and all existing stack-choice semantics in this commit.
This structural checkpoint must pass before any formula correction lands.

### 2. Explicit cover semantics

After the RE pin, extend the context with a named cover mode corresponding
to the original zero/nonzero semantics. Use explicit modes at production
callers rather than inferring the mode from rear attack or from who fires.
The rear flag and formula-family selector retain their separate meanings.

The T1 pin further distinguishes attack-wide `coverRearState` from the
existing per-shot `rearAttack` flag. The original CR1 setup clears
`DAT_004ee810`; the rear wrapper sets it for the entire resolution. Carry
this transient value through live firepower and both morale consumers.
Keep the existing per-shot flag for its non-cover effects, so a return shot
does not accidentally acquire a forward-only multiplier. No persistent
BattleState field is introduced.

Implement the cover term and the separate cavalry adjustment in the shared
core according to the verified matrix, including their own constants,
unit/hex inputs, class/weapon/formation gates, and dug-in ownership. Preserve
the difference between the `004654d0` and `00465830` formula families.
Reuse existing terrain, weapon, unit-class, strength, and rounding helpers.

Cover is part of firepower, not the separate casualty-severity cover gate.
Do not rewrite `attackSeverity`'s independently pinned prepared-cover rules
as a consequence of this new context.

### 3. One narrowly scoped aggregate

Introduce one internal helper for `00465420`'s operation: for each occupant
of a supplied hex, evaluate that occupant's deterministic forward-family
firepower against the supplied target with mode 0, round and clamp the
individual result, then sum. Round-before-sum is part of the contract.

The two morale consumers retain their distinct threshold/control-flow logic:

| Consumer | Direct term, mode 1 | Aggregate term, mode 0 | Firepower ratio |
|---|---|---|---|
| `retreatCheck(unit, opponent)` | opponent fires against unit | each occupant of unit's hex fires against unit | direct / aggregate |
| `predictBreakOutcome(attacker, defender)` | attacker fires against defender | each occupant of defender's hex fires against attacker | aggregate / direct |

Preserve the existing strength-ratio operands unless the affected caller pin
disproves them. The helper implements a shared original operation; it does
not combine the two different morale algorithms into a generic policy engine.

### 4. Existing combat integration

Build an explicit mapping from the original wrapper call sites to the port's
existing forward and return calls for melee, rear attack, ranged mutual, and
short/no-return dispatch. A defender firing with `004654d0` is not automatically
the `00465830` formula family. Audit actual arguments rather than using the
word "return" as a mode selector.

This stage changes firepower and consequent outcomes where the verified
cover behavior requires it. It preserves attack/exchange ordering, RNG draw
placement within the formula, stack targeting, and Charge's eligibility,
pool debit, unit-zero pricing/history credit, supply rule, and HTHCF gates.
Outcome changes can legitimately alter later control flow and total RNG
consumption; do not promise identical whole-battle draws after fidelity fixes.

## RE gate and unresolved evidence

The pin records each relevant call address, formula family, shooter, target,
`param_6` or fixed cover mode, rear-state source, and the port caller it maps
to. Verify dropped arguments with raw instructions. Verify constants from
the PE and cross-check corpus column identities. Cover-related discrepancies
inside this boundary, including the coefficient and dug-in ownership above,
are part of #22 rather than silently deferred side findings.

Until verified, the decompiled caller matrix is evidence to test, not a
completed implementation contract. No behavior task may guess an unresolved
argument. If code, bytes, and corpus cannot settle a required operand, report
the precise unresolved point and what was tried; bring a proposed bounded
resolution to Andy before implementing it. An oracle session is only a last
resort for that concrete gap. No oracle session is currently requested.

## Boundary and error behavior

This is an internal rules change with the existing valid-unit/map contracts.
Reuse established unresolved-terrain handling; do not invent fallback cover
values or add a new global validation layer. Empty aggregate behavior and
zero-firepower ratios must be tested against the verified original branch
semantics. Do not silently replace IEEE division with an epsilon or change
comparison polarity: infinities and NaNs can distinguish branch shapes.

T1 records an upper-only 9900 cap after rounding, rather than an original
lower clamp at zero, and x87 unordered comparisons that let a `0/0` ratio
pass the support check. Independently reviewed byte evidence governs these
cases. Preserve the old clamp during the context-only fold, then implement
the original cap and comparisons in the fidelity tasks.

No save fields, UI controls, modals, or persistent state are added.

## Validation and acceptance

1. **Structural checkpoint:** a zero-warning build, full ctest suite, and the
   existing fixed-seed grind cases match an isolated `60d9e25` baseline.
   Outputs are byte-identical through the context-only fold; RNG consumption
   is unchanged. Use the compiler and ctest, not clangd, as authority.
2. **Formula vectors:** hand-computed expected values distinguish both cover
   modes, prepared/natural cover, rear state, weapon/class exceptions, and
   cavalry adjustment gates. Vary shooter/opponent dug-in flags independently.
   Include the two formula families and rounding/clamping boundaries. Verify
   deterministic estimates consume no RNG and live evaluation retains its
   local draw contract.
3. **Ratio regressions:** use unequal strengths, weapons, cover, and asymmetric
   stacks so swapping shooter/target fails. Distinguish mode 0 from mode 1,
   round-before-sum from sum-before-round, both ratio thresholds and their
   adjacent cases, and zero-firepower inputs. Demonstrate a supported attacker
   standing fast below its normal retreat threshold. Targeted mutations that
   restore the old direction or omit mode selection must fail relevant tests.
4. **Combat integration:** exercise ordinary melee, rear attack, ranged, and
   Charge paths through their existing dispatch. Preserve the tested Charge
   debit/supply/exchange rules, including the rear-wrapper HTHCF conjunct.
   Retain unrelated assertions when changing a formula-derived expectation;
   annotate each changed expected value with its derivation.
5. **Final checkpoint:** full suite and repeated seeded determinism runs pass.
   Compare both existing grind cases to baseline and explain every changed
   outcome against the pin. Historical output equality is not required after
   the behavior fixes. Record actual test counts rather than a predicted total.

Reuse `combat_test_util.h` and `rules_test_util.h`. Extend focused firepower
coverage and put new ratio coverage in a focused file rather than growing
`combat_morale_test.cpp` indiscriminately. Existing inaccurate tests are fixed
where they live; avoiding a file-size watch is not a reason to preserve them.
The plan will specify exact commands, fixtures, and test-file registration.

## Quality folds and close-out

`docs/superpowers/QUALITY-LEDGER.md` remains the only open-items ledger.
Every implementer brief quotes the exact current open rows for files it
touches, including conditional watches, and evaluates their triggers.

- **S7-15:** paid by the context fold, with its actual commit recorded.
- **S8-7:** the two morale algorithms stay distinct. The aggregate helper
  does not create a third morale-policy consumer or automatically pay this watch.
- **S11-1 / S10-2:** no new positional `calcAttackNumber` tail or third
  unit-class resolver; evaluate the rows if scope changes.
- **S11-4:** remeasure `combat.cpp` at close-out and reassess a focused seam.
  Its size watch does not require an unrelated BattleScreen split.
- **S8-6 / S8-13:** remeasure and apply the documented split threshold if
  `combat_morale_test.cpp` is touched. **S8-1:** pay its banner/split fold on
  any touch of `combat_dispatch_test.cpp`.
- Correct `combat.h`'s stale statement that the `FUN_00466640` cap remains
  deferred; reference the already-ported `applyRestDigInCap` behavior.
- Rewrite affected firepower and ratio notes/comments, including stale
  explanations of the predictor escape. Mark unrelated elevation work as
  unported rather than claiming `MapHex::elevGrid` does not exist.

The final PR summarizes the verified behavior changes, test/mutation evidence,
grind deltas, remaining limitations, and ledger dispositions. Claim closure
of #22 only when both ratio consumers and affected existing combat callers
satisfy this spec. Andy squash-merges.

## Work sequence and binding process

This is the design sequence, not the implementation plan: commit and review
this spec; commit the detailed plan; independently pin the affected family;
land the behavior-preserving context fold; implement the verified cover modes
and caller wiring; repair/test the ratio consumers; complete integration and
close-out. The context fold precedes every behavior change.

Execution is subagent-driven: the main thread coordinates only, a fresh
implementer handles each task, and every code batch receives spec-compliance
review followed by quality review, with fixes re-reviewed. Commit per task
using explicit file adds. Preserve accurate attribution; do not copy Claude
model/session trailers onto work performed by a different tool or model.

**Model policy updated by Andy on 2026-09-29:** the project's Fable requirement
is retired. Codex coordinates and available GPT subagents implement/review;
all other process rules remain binding. Select available models appropriate
to each task, with fresh implementers and separate two-stage reviewers.
Historical Fable/Sonnet prescriptions do not impose a current model lock.

Every subagent brief carries these exact instructions:

> never delete files you didn't create; Andy's untracked files are inviolate.

> run builds and test suites in the FOREGROUND and wait — never background a run and idle.

Every implementer/reviewer worktree uses its OWN build directory and its OWN
`_deps`; never symlink or reuse `engine/build`. If an agent idles waiting for
a run, inspect its actual build directory's `Testing/Temporary/LastTest.log`
(normally `engine/build/Testing/Temporary/LastTest.log` in that worktree),
check the process, and nudge it with the completion evidence.

Every brief reading roster offsets states: `g_UnitDataTable[i].unk_0x4 + N`
is ABSOLUTE roster offset `N+4`; stat7 = `+0x74`, stat8 = `+0x78`, stat9 =
`+0x7c`. This convention is mandatory even when the task changes only notes.

Live app launch waits for Andy to say he is ready:
`./build/cwg2 --data iso/CWG2DATA`. Live clicks use the calibrated Quartz
mapping `screenX = frame.x + lx*2`, `screenY = frame.y + 31 + ly*2` on the
640x480 logical space. SDL2 is sdl2-compat over SDL3: consume logical event
coordinates directly, never divide by window scale or use `SDL_GetMouseState`.
`screencapture` works; a black capture can mean the display is asleep.
If scope ever adds a BattleScreen modal, it must use the `ModalKind` owner
list and receive a pixel render test. This design requires no new modal.

## Out of scope

Elevation/LOS and other #17 AI depth; defense-count fatigue; #28 original-save
import; ZOC and approach-step MP rules; S10-3 movement split; #27 faithful
replacement sourcing; the S7-6 full roster-accessor hoist; S11-4 input/attack
split; #10 blind-fire/scatter; #11 counter-battery duel; #15/#18 RE threads;
and changes to combat/exchange ordering. Mandatory ledger triggers still
apply if implementation unexpectedly touches their listed sites.
