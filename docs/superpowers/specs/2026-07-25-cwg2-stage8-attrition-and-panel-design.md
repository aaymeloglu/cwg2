# CWG2 Stage 8 — Attrition, Its Window, and Mobility: Design

**Date:** 2026-07-25
**Status:** Approved pending user review
**Parent spec:** `2026-07-04-cwg2-mac-port-design.md`
**Branch:** `stage8-attrition-and-panel` (cut from main @ 28e36ee, Stage 7 =
PR #19 squash-merged)

## Goal

A Medium-sized stage (owner decision, brainstorm 2026-07-25): one anchor
pillar plus ride-alongs, delivered as three sequential playtestable
milestones.

1. **Attrition core** — the morale refresh (GH #16, the one gameplay-visible
   parked mechanic: units never rout under attrition without it), plus the
   retreat-lane and on-map-visibility items that make attrition real
   (#9 retreat-into-stack, #13 retreated pose, #14 tier numerator).
2. **The window** — the unit detail panel (#8, morale row landing live) and
   the nameplate font readability fix (#7): the two things Andy hits every
   session.
3. **Mobility** — the movement-cost model gap (#12, real MP 10 vs port 24 on
   a pinned corpus path), as a bounded dig that cannot stall the anchor.

End state: a unit ground down by repeated attacks suddenly breaks and routs
(the original's stand-firm-then-collapse shape), visibly flees on the map,
can retreat into a stack-compatible friendly hex; the detail panel shows
morale and the other missing fields; movement costs match the original or
the gap is documented to a genuine dead end.

## Decisions (brainstorm, 2026-07-25)

1. **Stage size: Medium.** One anchor pillar + ride-alongs, ~11 tasks before
   playtest waves. AI deep-fidelity tier (#17) and save/load are DEFERRED to
   a later stage (save/load recon done: `LoadSaveShellScreen` is a complete
   UI shell — list, name field, buttons — but Load/Delete fire a boundary
   notice; zero serialization, zero .SAV format RE, no in-battle Save entry
   point. The native-format-vs-.SAV-compat fork stays open for that stage.)
2. **Ride-alongs: #13+#14, #9, #12 in; #10 blind-fire out** (stays a GH
   issue with its full pin). #7 nameplate and the ledger hygiene debt
   (items 19/20/23) are in.
3. **Shape: Approach A, attrition-first.** Mechanic lands before its display
   (one panel touch, morale row lands live); the unknown-size dig (#12) goes
   last so it cannot stall the anchor. Serial milestones, one implementer at
   a time, Andy playtests at each milestone boundary.
4. **Elevation stays parked.** #16's `FUN_00467860` has an unresolved
   elevation term. If the RE-verify leg finds it genuinely requires the
   parked elevation grid, the task STOPs and proposes an honestly-labeled
   approximation; Andy rules. We do not silently pull the elevation model in.
5. **Hygiene opener goes first.** The combat_test split (ledger 19) happens
   BEFORE the morale work so new morale tests land in the split files, not
   on top of a 3,168-line monolith.

## Milestone 1 — Attrition core

- **Task 1: hygiene opener** (behavior-neutral, no production code).
  Ledger 19: split `engine/tests/combat_test.cpp` (3,168 lines / 76 cases)
  by topic (firepower / severity / morale / dispatch — final grouping per
  the file's own banners). Ledger 20: extract the battle_screen_test
  org/roster/placement/supply fixture boilerplate (~12 copies) into a shared
  builder. Ledger 23: unify the corpus-root helpers (`iso/CWG2DATA` vs
  `iso` defaults across ai_turn_test / ai_battle_e2e vs the corpus_* files).
  Tests are MOVED, not weakened: every mutation tooth must still fire
  (spot-verify a sample per split file).
- **Task 2: #16 RE-verify leg** (notes-only). The investigator's chain is
  high-confidence but two links were never raw-read. Verify: (a) CR-0x1c/
  0x1d's exact stat9 write-back in `00492130_combat_DrlDoCombatRule.c`
  (~line 242 per combat.md:3258-3264) and the attacker/defender
  unitIdx-selection semantics; (b) unpack `FUN_00467860`'s unresolved terms
  (elevation, weapon-table read, strength ratio) — its relationship to the
  ported `fireEstimateForOwnUnit` (FUN_00465b50) is pinned at orders.md:1273
  but the terms must be resolved before claiming exactness. STOP-and-report
  on walls; the elevation term follows Decision 4.
- **Task 3: #16 build leg.** Dispatch the morale refresh for BOTH roles
  after `applyCasualtySeverity`, before `resolveMoraleOutcome`, in the
  per-defender loop (combat.cpp ~:1510); clamp(1,99) per FUN_00467860:61-64;
  write stat9. The stat9<2 escape-hatch gate in `retreatCheck` becomes the
  live attrition→rout channel. Faithful to stand-firm-then-sudden-collapse —
  no invented gradual slide. Known non-goals: the result modal's VP half
  stays legitimately 0 (CR 0x1a is dead code in the original,
  combat.md:3245-3270); `routCheck`'s documented denominator no-op (Stage 6
  bug 8a) is adjacent but SEPARATE — touch only if the Task 2 dig settles
  its denominator for free. KNOWN INTERACTION (flag in PR notes): the Wave 7
  closing clamp (group avg stat9 < 0x32 → Defend) finally gains bite —
  battered AI groups will start going defensive. That is the original's
  design (linkage documented at Stage 7 Task K), but it is a visible AI
  behavior change.
- **Task 4: #9 retreat-into-stack.** `findRetreatHex` accepts occupied
  candidates that pass the Stack-pair rule, per the original's
  `combat_DrlFindRetreatHexSearch` (0048a490) calling FUN_004dca30. Reuse
  the port's existing uniform gate (`stackPairAllowed`, movement.cpp) — do
  not re-derive the predicate. Cap-2 still holds. Done in this milestone
  because live routs make trapped-destroys frequent enough for the
  divergence to matter.
- **Task 5: #13 retreated pose + #14 tier numerator.** Mirror the roster
  +0xac outcome code (0 active / 2 retreated / 3 killed / 5 destroyed,
  raw-disasm pin combat.cpp:493-500) onto BattleUnit and wire the sprite
  cell formula's facing==2 override (facing==3 broken-gun = dead content,
  document-only). Swap `strengthTier`'s numerator to the already-ported
  `gamedata::organizationStrength` composite against the existing class-wide
  threshold (closes map_renderer.cpp's scope-decision comment from W5
  Task G).
- **ANDY CHECKPOINT 1:** attrition playtest — repeated attacks eventually
  break a unit (sudden, not gradual); routed units show the fleeing pose;
  retreats can land on stack-compatible friendly hexes; tier art tracks
  quality-adjusted strength; AI goes defensive when its groups are battered.

## Milestone 2 — The window

- **Task 6: #8 RE-prep leg** (notes-only). Enumerate the original detail
  panel's full field set (battlefield.md pins the panel lanes;
  FUN_0049aa30 draws leader/org names) and diff against the port's panel
  (battle_hud unit panel). Pin how morale is presented (raw stat9? band?
  string?) and any field that needs state the port doesn't track yet
  (each such field: bounded dig, then STOP-and-report).
- **Task 7: #8 build leg.** Implement the missing rows; the morale row
  displays the now-live stat9. Layout matches the original's panel pins.
- **Task 8: #7 nameplate recolor.** Rows 0x7d/0xac are pixel-identical
  recolor twins (ink-mask verified 0/95 glyph diffs) — determine whether the
  original recolors per draw surface or the port carved the wrong-color
  twin; carve/recolor so the plaque title is readable. The ~10-site
  DAT_005e0618 font-identity audit stays DEFERRED unless this dig settles it
  for free.
- **ANDY CHECKPOINT 2:** panel + nameplate playtest.

## Milestone 3 — Mobility + close

- **Task 9: #12 bounded dig** (notes-only). Chase the original's
  step-cost modifiers beyond TERRFX move — `state_MoveStepLegalCost`'s
  callers, road/column-movement handling — against the hard anchor:
  Radford's 7-hex col-69 path 6938→6931 = 10 MP dyntrace-verified vs the
  port's 24. Bounded: if it walls, STOP-and-report; issue #12 stays open
  with the dead-end trail appended.
- **Task 10: #12 fix (if Task 9 pins it).** Port the cost model; remove the
  two compensating MP overrides in corpus_battle_test — they become teeth
  (the Radford path must re-derive to 10). If Task 9 walled, this task is
  descoped to the trail write-up.
- **Task 11: close-out.** Self-audit (marker sweep, ledger check, seeded
  determinism 3×), full gates, PR body with deviations + the closing-clamp
  behavior note, final `./build` rebuild.

## Out of scope (stay as GH issues)

AI deep-fidelity tier #17; save/load (recon recorded in Decision 1);
indirect blind-fire/scatter #10; counter-battery duel block #11; the
human-path stacking RE thread #15; str-656/665 triggers #18; the elevation
model (Decision 4); ledger 22 (trigger-only: fires if work adds a 4th
nearest-enemy loop copy — watch for it in Task 3/4 reviews). New deferrals
discovered mid-stage go straight to GH issues.

## Testing house rules (binding, unchanged from Stage 7)

Tests assert only [INV] invariants or [RE file:line] cited facts — never
recorded outputs; every test mutation-verified before trusted. Raw-PE-byte
verification for .data/.rdata constants (section-table RVA→file-offset).
Decompiler hazards are real (FPU mangling, dropped args, bit-tests as
division) — raw disasm settles disputes. Repo-root data readers get the
[corpus]/SKIP guard from day one (Stage 7 CI lesson). STOP-and-report beats
fabricating; implementers who catch investigator errors are doing it right.

## Workflow & gates (binding, unchanged)

Brainstorming → this spec → writing-plans → subagent-driven development.
Main thread (Fable) coordinates only; sonnet subagents; fresh implementer
per task; ONE implementer at a time on the shared worktree. TWO-STAGE review
per task: spec reviewer independently re-derives every RE/data claim from
primary sources (finding an error is success), then quality review per the
DRY/simple/reused directive; polish until APPROVE. Commit per task, explicit
`git add <paths>`. Gates green at every commit: plain ctest (NO CWG2_DATA),
LintAnnotations, CheckCoverage --strict (2403/2403) ×2, re/scripts
unittests (36), zero-warning build, clean tree. Rebuild `./build` (Andy's
play binary) after every wave. Oracle asks only for what code inspection
cannot settle, with the dead-end trail shown. Live progress memory:
stage8-progress.md, updated at every task closure. PR at the end for
Andy's merge.
