# Stage 8 — Attrition, Its Window, and Mobility Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Units break and rout under attrition (the original's per-attack morale refresh), attrition is visible on the map (fleeing pose, quality-adjusted strength tiers) and in the unit detail panel (morale row + missing fields), retreats can enter stack-compatible friendly hexes, the nameplate is readable, and the movement-cost gap is pinned or documented to a dead end.

**Architecture:** Three serial milestones per the spec's Approach A. M1: a behavior-neutral test-hygiene opener, then the morale refresh as an RE-verify leg (notes-only) + build leg (a shared `refreshUnitMorale` helper called from both combat roles and the existing rest/dig-in site), then the retreat-lane and visibility ride-alongs. M2: panel field enumeration (notes-only) + panel build + nameplate recolor. M3: the movement-cost bounded dig + conditional fix + close-out. Everything lands in existing homes — no new source files except the test splits.

**Tech Stack:** C++20, SDL2, CMake, Catch2 v3 (existing); Ghidra 12.1.2 via PyGhidra (`re/scripts/ghidra_run.sh`) for the RE lanes.

**Spec:** `docs/superpowers/specs/2026-07-25-cwg2-stage8-attrition-and-panel-design.md` — read it first. Binding decisions: (1) Medium stage, #17/save-load/#10 deferred; (2) attrition-first ordering; (3) elevation stays parked — if `FUN_00467860`'s elevation term needs the grid, STOP + labeled approximation, Andy rules; (4) hygiene opener first; (5) #12 is bounded and cannot stall the stage.

**Key RE inputs:** `re/notes/combat.md` (CR dispatch §3245-3270ish: 0x1c/0x1d morale refresh; the live combat family; 0048a490 retreat search), `re/notes/orders.md` (§stat9 rest/dig-in semantics; movement cost lanes), `re/notes/battlefield.md` (detail-panel lanes; nameplate plaque), `re/notes/fonts.md` (recolor-twin correction note), `re/notes/ai.md` (closing-clamp linkage at Task K; drllos.c elevation suspicion), GH issues #16/#9/#13/#14/#8/#7/#12 (each carries its pickup notes — read your task's issue verbatim).

---

## Context primer (read before any task)

- Build: `cmake -B engine/build -S engine && cmake --build engine/build -j`; test: `ctest --test-dir engine/build --output-on-failure` — **plain ctest, no `CWG2_DATA` env var**. 954 tests green at branch cut (28e36ee). Zero-warning build is a gate. Andy's play binary is the TOP-LEVEL `./build` — rebuild it (`cmake --build build -j`) at every milestone close.
- Annotation gates (run all four at every commit): `python3 re/scripts/LintAnnotations.py re/annotations`; `python3 re/scripts/CheckCoverage.py re/functions.txt re/annotations --strict` (2403/2403); same for `re/functions-promoted.txt`; `python3 -m unittest discover -s re/scripts -p 'test_*.py'` (36 tests, NOT pytest).
- Ghidra cycle: `re/scripts/ghidra_run.sh "$PWD/re/scripts/ApplyAnnotations.py" "$PWD/re/annotations"` then `.../ExportDecomp.py" "$PWD/re/export"`. Never paste decompiled bodies into committed files — addresses, identifiers, constants, paraphrase only.
- **Raw-PE-byte verification** for any `.rdata`/`.data` constant (record BIT PATTERNS). **Distrust RE-note labels; trust comparison directions.** Decompiler hazards are real (FPU mangling, dropped args — objdump recovery, bit-tests as division): raw disasm settles disputes. STOP-and-report beats fabricating; catching an investigator error is success.
- Tests: every assertion is `[INV]` or `[RE file:line]` — **NO recorded-output assertions**. New behavior gets mutation-verified teeth (reintroduce the bug, watch it fail). Repo-root data readers get the `[corpus]` tag + skip-if-data-absent guard FROM DAY ONE (CI never sees the payload — Stage 7 shipped its only CI failure this way).
- Headless self-verify: `./engine/build/cwg2 --data iso/CWG2DATA --scenario BULL1 [--side N] [--select c,r] [--move c,r] [--attack c,r] [--end-turn N] [--screenshot out.png]` — screenshot + EYEBALL every visual/behavioral change.
- Layering: `cwg2_rules` links PUBLIC `cwg2_gamedata` ONLY (no render/SDL/ui). `BattleScreen` stays SDL-free/headless.
- Workflow per task: fresh implementer, TWO-STAGE review (spec reviewer independently re-derives every shard/data claim; then quality review for DRY/simplification), polish until APPROVE, commit per task with **explicit `git add <paths>`, never `git commit -a`**.
- Empirical trajectory check: run `./engine/build/cwg2 --data iso/CWG2DATA --scenario BULL1 --grind-unit <id> --grind-attacks 5` before and after any rules-behavior task and eyeball the printed trajectory — four gameplay-visible bugs this stage were invisible to shard-review and obvious the moment someone printed one. Reviews of rules-behavior tasks include one grind run alongside the two-stage review above.
- Bounded-band test lesson (W3 gate-polarity fix): a bounded band is for genuine, expected VARIANCE (RNG, corpus data drift) — never a way to absorb an unresolved derivation disagreement between two readings of the same bytes. State the band's own justification in its comment every time (what varies, and why the band's width is the right size for that variance), so a reviewer can tell "band because of X" apart from "band because we weren't sure."

## File structure (what Stage 8 creates/modifies)

```
engine/tests/combat_test.cpp                  DEL  Task 1 (split by topic)
engine/tests/combat_firepower_test.cpp        NEW  Task 1 (final grouping per the file's banners)
engine/tests/combat_severity_test.cpp         NEW  Task 1
engine/tests/combat_morale_test.cpp           NEW  Task 1 (Tasks 3/4 add here)
engine/tests/combat_dispatch_test.cpp         NEW  Task 1
engine/tests/shell_test_util.h                MOD  Task 1 (battle fixture builder; corpus-root helper home TBD by Task 1)
engine/tests/battle_screen_test.cpp           MOD  Task 1 (~12 fixture sites -> builder calls)
engine/src/rules/combat.{h,cpp}               MOD  Task 3 (refreshUnitMorale + both role call sites; ledger-16 fixup-block
                                                   extraction), Task 4 (findRetreatHex stack-compatible), Task 5 (outcome mirror)
engine/src/rules/orders.cpp                   MOD  Task 3 (:280 reuses refreshUnitMorale)
engine/src/rules/battle_state.h               MOD  Task 5 (BattleUnit outcome-code field)
engine/src/battle/map_renderer.cpp            MOD  Task 5 (facing==2 override; organizationStrength numerator)
engine/src/shell/screens/battle_hud.{h,cpp}   MOD  Task 7 (panel rows; ledger-6 resolveUnitRecord fold)
engine/src/ui/font_atlas.{h,cpp}              MOD  Task 8 (nameplate recolor)
engine/src/rules/movement.{h,cpp}             MOD  Task 10 (cost model, only if Task 9 pins it)
engine/tests/corpus_battle_test.cpp           MOD  Task 3 (attrition sweep), Task 10 (MP overrides become teeth)
re/notes/combat.md                            MOD  Tasks 2,4;  re/notes/orders.md  MOD Task 9
re/notes/battlefield.md                       MOD  Tasks 6,8;  re/notes/fonts.md   MOD Task 8
re/annotations/*.d/*.tsv                      MOD  Tasks 2,4,6,8,9
```

**Task order & dependencies:** 1→2→3→4→5 (M1, Andy playtest checkpoint) → 6→7→8 (M2, checkpoint) → 9→10→11. Task 3 needs 2; Task 7 needs 6; Task 10 needs 9 (and descopes if 9 walls). If an RE step fails to pin a load-bearing mechanism, the task STOPs and the plan amends — it does not stall.

**Quality fold ledger — carried from Stage 7 (plan doc `2026-07-15-stage7-ai-and-presentation.md`, bottom) with Stage 8 fire points:** item 16 (extract resolveAttack's defender-set-fixup block) FIRES IN TASK 3 — resolveAttack is touched; item 6 (resolveUnitRecord roster join — now SIX sites: W1-C's combat_log.cpp::combatLogUnitLabel joined the family, per the wave-1 quality review) FIRES IN TASK 7 — convert ALL SIX; item 2 (endgameSmkName → rules/presentation.h) + item 9 (BattleScreenTestApi) re-checked at Task 11; items 3/4 (audio players) fire only if audio files are touched (not planned); items 13/14/15/22 remain standing triggers — Task 3/4 reviewers watch 22 (a 4th nearest-enemy loop copy). New fold items append below at wave closes.

---

## Milestone 1 — Attrition core

### Task 1: Hygiene opener (ledger 19/20/23 — behavior-neutral, no production code)

**Files:** split `engine/tests/combat_test.cpp` (3,168 lines / 76 cases); modify `engine/tests/battle_screen_test.cpp`, `engine/tests/shell_test_util.h`, `engine/CMakeLists.txt`, the five corpus-gated test files.

- [ ] **Step 1 (ledger 19): Split combat_test.cpp by topic.** Read its banner comments; the working grouping is firepower / severity / morale / dispatch — adjust to the banners' actual seams, keep shared helpers in `combat_invariants.h`/existing utils (hoist, don't duplicate). Pure MOVES: no assertion edits, no renames beyond file placement. Update CMakeLists.
- [ ] **Step 2: Verify the split is inert.** `ctest --test-dir engine/build --output-on-failure` → same 954, all green. Mutation spot-check ONE known tooth per new file (e.g. revert the rngTerm bias constant for the firepower file; a severity clamp for severity) — each must fail in its NEW home; restore.
- [ ] **Step 3: Commit** `git add engine/tests/combat_*.cpp engine/CMakeLists.txt` → `test(combat): split combat_test.cpp by topic (ledger 19)`.
- [ ] **Step 4 (ledger 20): Fixture builder.** Extract battle_screen_test.cpp's repeated org/roster/buildPlacement/supply-loop shape (~12 sites) into a builder in `shell_test_util.h` (follow that header's existing helper idiom; parameterize only what the sites actually vary). Convert all sites. Same-count green + one mutation spot-check through the builder.
- [ ] **Step 5: Commit** → `test(shell): shared battle fixture builder for battle_screen_test (ledger 20)`.
- [ ] **Step 6 (ledger 23): Corpus-root unification.** The corpus-gated files split into two conventions: `ai_turn_test.cpp`/`ai_battle_e2e_test.cpp` default `iso/CWG2DATA`; `corpus_test.cpp`/`corpus_gamedata_test.cpp`/`corpus_battle_test.cpp` default `iso`. Unify on ONE shared helper (home: `shell_test_util.h` or a small `corpus_util.h` — implementer's call, follow whichever the include graph makes clean): honors `CWG2_DATA` first, one documented default, every caller keeps resolving its actual paths. The `[corpus]`/SKIP guard must keep working with NO data present — verify by hiding `iso/` locally (`mv iso /tmp/iso.hold && ctest ... && mv back`): all corpus tests SKIP, none fail.
- [ ] **Step 7: Full gates + commit** → `test(corpus): unify corpus-root resolution across gated suites (ledger 23)`.

### Task 2: #16 morale refresh — RE-verify leg (notes-only)

Read GH issue #16 verbatim first. The investigator's chain is high-confidence but two links were never raw-read. Deliverable: combat.md updates + tsv only — no engine code.

**Files:** `re/notes/combat.md`, `re/annotations/*.d/*.tsv`.

- [ ] **Step 1: Raw-read CR-0x1c/0x1d.** In the export, `00492130_combat_DrlDoCombatRule.c` case bodies (~line 242; combat.md:3258-3264 is the existing claim). Pin: (a) the exact write-back — target field (expected roster `+0x7c` = stat9), any clamp at the write site vs inside FUN_00467860; (b) the attacker/defender unitIdx-selection semantics — WHICH unit each of 0x1c/0x1d refreshes, derived from the raw args (objdump if the decompile drops them), not from the rule names.
- [ ] **Step 2: Unpack FUN_00467860 in full.** Terms to resolve: the elevation read (cross-ref ai.md's drllos.c `unk_0x30+8 ≈ ELEVATION` suspicion), the weapon-table read (which column, via which indirection — the +0x8c range-class trap from Stage 7 Task 12b is the cautionary precedent), the strength-ratio term. Raw-PE any constants (bit patterns). Confirm the FUN_00465b50/fireEstimateForOwnUnit relationship claim (orders.md:1273) — same fn, wrapper, or twin: state which precisely.
- [ ] **Step 3: Write it down.** combat.md: the verified 0x1c/0x1d story (supersede :3258-3264 if wrong — banner the old text, house style); the full FUN_00467860 term table with citations; an explicit PORT-RULE paragraph for Task 3 (call target, both roles' indices, clamp, ordering vs severity/morale-outcome). tsv renames for anything newly pinned.
- [ ] **STOP conditions:** elevation term needs the parked grid → STOP, report, propose an honestly-labeled approximation (e.g. flat-terrain constant), Andy rules per spec Decision 4. Any term unreadable after a bounded dig → STOP-and-report with the trail.
- [ ] **Free-ride check (do not dig extra for it):** if the unpack incidentally settles `routCheck`'s documented denominator no-op (combat.cpp:1081-1096, Stage 6 bug 8a), record the pin in combat.md for a later stage — Task 3 does NOT wire it (spec: separate but adjacent).
- [ ] **Step 4: Gates + commit** → `docs(re): verify CR-0x1c/0x1d morale write-back + unpack FUN_00467860 terms (issue #16)`.

### Task 3: #16 morale refresh — build leg

**Files:** `engine/src/rules/combat.{h,cpp}`, `engine/src/rules/orders.cpp`, tests in `engine/tests/combat_morale_test.cpp` (+ a `[corpus]` sweep in `corpus_battle_test.cpp`).

- [ ] **Step 1: Failing tests** (exact placement per Task 2's verified PORT-RULE — the sketches below assume it confirms the investigator's chain):

```cpp
TEST_CASE("morale: defender stat9 refreshed after taking casualties [RE combat.md CR-0x1c/0x1d]") {
    // fixture where casualties change fireEstimateForOwnUnit's inputs;
    // post-attack defender stat9 == clamp(fireEstimate..., 1, 99), not the pre-attack value.
}
TEST_CASE("morale: attacker refreshed too; clamp bounds hold [RE FUN_00467860:61-64]") {}
TEST_CASE("morale: attrition drives stat9 below 2 and the retreatCheck escape hatch fires [INV+RE]") {
    // repeated seeded attacks on one defender; eventually stat9 < 2 -> rout outcome.
    // Sudden-collapse shape: assert the unit stood fast on the attack BEFORE the gate tripped.
}
```

Run → FAIL (stat9 never changes on being attacked today; only orders.cpp:280 writes it).
- [ ] **Step 2: Implement.** Extract `refreshUnitMorale(BattleState&, int unitIdx, const SpreadTable& unitTypes, const SpreadTable& weapons)` = the `std::clamp(fireEstimateForOwnUnit(...), 1, 99)` write, home `combat.{h,cpp}`; orders.cpp:280 becomes a caller (DRY — one home for the formula). Call it for the DEFENDER in the per-defender loop after `applyCasualtySeverity` (:1484) before `resolveMoraleOutcome` (:1511), and for the ATTACKER after :1608 before :1648 — adjusted to whatever ordering Task 2 pinned. Dead units (men<=0/evicted): skip, mirroring the loop's existing guards.
- [ ] **Step 3 (ledger 16 FIRES): extract resolveAttack's defender-set-fixup block** (~:1240-1305, the choice-driven collapse region) into a named helper while you are in the function. Behavior-neutral — the existing dispatch/collapse teeth must stay green unmodified.
- [ ] **Step 4: Corpus sweep** (`[corpus]`+SKIP): seeded BULL1 grind — drive repeated attacks; assert at least one rout-by-attrition occurs within a bounded turn count and that no stat9 ever leaves [1,99]. `[INV]`, no recorded outputs.
- [ ] **Step 5: Green + mutation checks**: (a) delete the defender refresh call → tests 1,3 fail; (b) drop the clamp floor → bounds test fails; (c) re-inline the fixup block mutation N/A (behavior-neutral, covered by existing teeth). Restore.
- [ ] **Step 6: Headless verify + eyeball**: scripted repeated `--attack` runs; watch the result modal's Morale row move and a rout happen.
- [ ] **Step 7: Gates + commit** → `feat(rules): per-attack morale refresh (CR-0x1c/0x1d) — attrition can rout (issue #16)`. PR-note (record in the progress memory now): the Wave-7 closing clamp gains bite — battered AI groups go defensive; original's design, visible change.

### Task 4: #9 retreat can enter a stack-compatible friendly hex

**Files:** `engine/src/rules/combat.cpp` (`findRetreatHex` :1159 region) + `combat.h` doc note :553-558; test in `combat_morale_test.cpp`; `re/notes/combat.md` if the shard read adds ordering facts.

- [ ] **Step 1: Re-read 0048a490** (`combat_DrlFindRetreatHexSearch`) for candidate ORDERING: does it prefer empty hexes over stackable-occupied ones, or treat them equally in its search order? The existing pin says it calls the Stack-pair predicate (FUN_004dca30) on occupied candidates; the ordering decides the port's tie-break. Record in combat.md.
- [ ] **Step 2: Failing test**: unit whose only escape hex holds ONE stack-compatible friendly (e.g. infantry retreating onto artillery, Stack 1 vs 2) — today it is destroyed-as-trapped; post-fix it retreats into the stack. Negative twin: same-Stack occupant (inf onto inf) still traps. `[RE combat.h findRetreatHex header + 0048a490]`.
- [ ] **Step 3: Implement** in `findRetreatHex`: occupied candidates admit when occupancy==1 AND `stackPairAllowed(moverStack, occStack)` (movement.cpp:75 — REUSE it and `unitStackOf`; do not re-derive). Preference order per Step 1. Update the combat.h:553-558 KNOWN DISCREPANCY note (it closes) and the combat.cpp:1214 twin.
- [ ] **Step 4: Green + mutation** (revert the admission → new test fails; the negative twin guards over-admission). Blast-radius check: retreat-into-stack must respect cap-2 downstream consumers (unitsByHex bookkeeping via the existing moveUnit path — verify eviction/occupancy stays coherent, the Stage 7 corpse-eviction lesson).
- [ ] **Step 5: Gates + commit** → `fix(rules): retreat may enter a stack-compatible friendly hex (issue #9)`.

### Task 5: #13 retreated pose + #14 tier numerator (visibility ride-alongs)

**Files:** `engine/src/rules/battle_state.h` (BattleUnit), `engine/src/rules/combat.cpp` (outcome writes), `engine/src/battle/map_renderer.cpp` (:574-598 region), tests: renderer/battle_state suites (grep for the existing sprite-cell/tier tests and extend in place).

- [ ] **Step 1 (#13): Reconcile the two field homes.** map_renderer.cpp:574-589's comment pins the facing-OVERRIDE branch on the ON-BOARD struct (`unk_0x9c+0x10` forcing facing=2); combat.cpp ~:844's pin has roster `+0xac` as the outcome code (0 active / 2 retreated / 3 killed / 5 destroyed) feeding severity. Read both shards + the Wave-5 pin (stage7 memory / issue #13): establish which field the RENDER override actually reads and how they relate (mirror? same value copied?). Then pin the RESET semantics — find the writers that return a retreated unit to pose 0 (candidates: `state_ExecuteMoveOrder` on next move, turn advance). **STOP if reset semantics are unpinnable** — report; simplest-faithful fallback (clears on next move order) proposed, Andy rules.
- [ ] **Step 2 (#13): Implement.** BattleUnit gains the outcome-code field (named per tsv); retreat path in `resolveRetreatOrDestroy` writes 2; reset per Step 1's pin; renderer: `facing = (outcome==2) ? 2 : bu.formation` feeding the EXISTING cell formula (`col = facing<3 ? facing*3+tier : 7` — already ported/verified). facing==3 broken-gun = dead content: document-only, never emit. Test: `[RE]` outcome-write + facing-selection; mutation = drop the override → test fails.
- [ ] **Step 3: Commit** → `feat(battle): retreated-pose sprite via the +0xac outcome code (issue #13)`.
- [ ] **Step 4 (#14): Numerator swap.** map_renderer.cpp:598: `strengthTier(sizesGate, bu.men, classThreshold)` → numerator becomes `organizationStrength(bu.stat7, bu.stat8, bu.men)` (gamedata/roster.h:172 — already ported). The class threshold DENOMINATOR stays raw-men-scaled (that asymmetric pairing IS the original's design — issue #14 + the W5-G review wording). Update strengthTier's scope-decision comment. Extend the existing tier test with the quality-adjusted case; mutation = revert numerator → fails.
- [ ] **Step 5: Green + headless screenshots** (a battered vs fresh unit's tier art; a retreated unit's pose) — EYEBALL. Gates + commit → `fix(battle): strength-tier numerator uses the quality-adjusted composite (issue #14)`.
- [ ] **Step 6: M1 CHECKPOINT** — rebuild `./build`, report to Andy: attrition routs (sudden, not gradual), fleeing pose, retreat-into-stack, tier art, the AI-goes-defensive interaction. Budget a fix wave before M2.

---

## Milestone 2 — The window

### Task 6: #8 detail panel — RE-prep leg (notes-only)

**Files:** `re/notes/battlefield.md`, tsv.

- [ ] **Step 1: Enumerate the original's detail-panel field set.** Start from battlefield.md's panel lanes + `FUN_0049aa30` (draws leader/org names) and its sibling draw fns; walk the panel's WndProc/draw chain. Deliverable: a field TABLE in battlefield.md — label, value source (roster/unit-type/computed field + offset), format (raw int / band string / bar), position — every row cited.
- [ ] **Step 2: Pin the morale presentation** specifically: does the original show raw stat9, a band/word, or a bar? Which string ids if worded?
- [ ] **Step 3: Diff vs the port** (`battle_hud.cpp` `drawUnitPanel` :674 region): list present/missing/wrong-format rows. For any field needing state the port doesn't track: bounded dig for its source; STOP-and-report per field if it walls (do not silently drop it from the table).
- [ ] **Step 4: Gates + commit** → `docs(re): unit detail panel field enumeration + port diff (issue #8)`.

### Task 7: #8 detail panel — build leg

**Files:** `engine/src/shell/screens/battle_hud.{h,cpp}`; tests where the existing HUD/panel tests live (grep `drawUnitPanel` in engine/tests — extend that suite; the Task 1 fixture builder applies).

- [ ] **Step 1: Failing tests**: `[RE]` row presence + format per Task 6's table (assert against the pinned field table, not screenshots); the morale row reads live stat9 (attack a unit through the rules API, panel value changes).
- [ ] **Step 2 (ledger 6 FIRES): `resolveUnitRecord` fold.** battle_hud.cpp:~681 is one of the FIVE bounds-check-then-index roster joins (map_renderer ~:440, battle_screen ~:449, battle_hud ~:681, battle_state unitTypeIdOf, ai_planner ~:52). Introduce the helper (home: rules/battle_state.h beside unitTypeIdOf or gamedata/roster.h — quality reviewer adjudicates) and convert ALL FIVE sites, not just this file's.
- [ ] **Step 3: Implement the missing rows** per the table; layout per the original's pinned positions (kSmallFontSpec idiom per the file's existing font citations).
- [ ] **Step 4: Green + mutation** (blank a new row's source → its test fails). Headless screenshot of the panel — EYEBALL against the field table.
- [ ] **Step 5: Gates + commit** → `feat(shell): complete the unit detail panel — morale row live (issue #8)`.

### Task 8: #7 nameplate readability (recolor twin)

**Files:** `engine/src/ui/font_atlas.{h,cpp}` (kNameplateFontSpec), `re/notes/fonts.md`, `re/notes/battlefield.md`, tsv.

- [ ] **Step 1: Pin the mechanism.** Rows 0x7d/0xac are pixel-identical recolor twins (0/95 glyph ink-diffs — fonts.md corrected note). Determine how the ORIGINAL renders the plaque title readably: a different-color twin row per surface, or a recolor-at-draw (palette remap) on one row. Read the original's plaque draw chain (`render_BuildFont` row selection for the briefing surface; DAT_005e0618's reader on THAT path only — the full ~10-site audit stays deferred).
- [ ] **Step 2: Implement** whichever is pinned: swap kNameplateFontSpec to the correct twin row, or apply the pinned recolor. If the mechanism walls after a bounded dig: STOP — the fallback (carve the lighter twin as an owner-approved readability deviation) goes to Andy with the trail.
- [ ] **Step 3: Verify visually**: headless briefing screenshot (HARDEE4H + an alt-N title) — EYEBALL readability + the existing wrap tests stay green (kNameplateFontSpec metrics must not drift — h9 both twins). Update fonts.md/battlefield.md.
- [ ] **Step 4: Gates + commit** → `fix(ui): nameplate font readable on the gold plaque (issue #7)`.
- [ ] **Step 5: M2 CHECKPOINT** — rebuild `./build`, Andy playtests the panel + nameplate.

---

## Milestone 3 — Mobility + close

### Task 9: #12 movement-cost gap — bounded dig (notes-only)

**Files:** `re/notes/orders.md`, tsv. Hard anchor: Radford's 7-hex col-69 path 6938→6931 = **10 MP dyntrace-verified vs the port's 24** (corpus_battle_test.cpp's two compensating overrides carry the citation).

- [ ] **Step 1: Chase the modifiers.** `state_MoveStepLegalCost`'s callers beyond the TERRFX move column: road/pike handling (the anchor path follows the Warrenton Turnpike — check TILEINFO/road flags on those hexes first, they predict the mechanism), column/march-formation discounts, TRANSFX interaction. The Stage 7 lesson applies: the human move lane is `state_RecomputeMoveRange`/`ExtractMovePath` — read THOSE interiors for cost math the step fn doesn't own.
- [ ] **Step 2: Validate against the anchor.** Whatever model emerges must produce 10 on the pinned path from the shipped data (hand-compute, show the arithmetic per hex). A model that fits the mechanism but not the number is NOT pinned — keep digging or STOP.
- [ ] **Step 3: Write orders.md** — the cost model with citations, or the dead-end trail (what was read, what each ruled out). **Bounded: this task never blocks the stage** — a wall is a legitimate deliverable; append the trail to GH issue #12 (`gh issue comment 12`).
- [ ] **Step 4: Gates + commit** → `docs(re): movement-cost model dig — <pinned|dead-end trail> (issue #12)`.

### Task 10: #12 fix (conditional on Task 9)

**Files:** `engine/src/rules/movement.{h,cpp}`, `engine/tests/movement_test.cpp` (or Task 1's split home), `engine/tests/corpus_battle_test.cpp`.

- [ ] **If Task 9 WALLED: descope** — verify issue #12 carries the trail; done, no code.
- [ ] **Step 1: Failing test**: synthetic fixture exercising the pinned modifier (e.g. road-hex step cost `[RE orders.md <pin>]`) + REMOVE the two MP overrides in corpus_battle_test.cpp — the Radford path must now derive 10 (that's the tooth: `[RE]` the dyntrace number).
- [ ] **Step 2: Implement** in the stepCost family (single home; shading/flood/AI pathing inherit — verify, don't duplicate). Blast radius: reachability shading, `selectApproachHex`, AI driver move budgets — run the full suite + the ai e2e tests.
- [ ] **Step 3: Green + mutation** (revert the modifier → corpus tooth fails). Headless: BULL1 road-march screenshot, movement range visibly extends along the pike — EYEBALL.
- [ ] **Step 4: Gates + commit** → `fix(rules): port the original's movement-cost modifiers — Radford path derives 10 MP (issue #12)`.

### Task 11: Close-out

- [ ] **Step 1: Self-audit** (fresh subagent): marker sweep (TODO/OPEN/APPROXIMATION/UNRESOLVED → FIXABLE-NOW / NEEDS-ORACLE / DEFER-to-GH), ledger check (this plan's carried items: 2 and 9 re-checked, 22 trigger, new items recorded), seeded-suite determinism 3×, stale-note sweep against this stage's diffs.
- [ ] **Step 2: Full gates verbatim** (plain ctest; LintAnnotations; CheckCoverage --strict ×2; 36 unittests; zero-warning build; clean tree) + rebuild top-level `./build`.
- [ ] **Step 3: PR.** Body: stats (tests at cut → now), per-issue closure list (#16/#9/#13/#14/#8/#7, #12 outcome), deviations + behavior notes (closing-clamp bite; any Andy-ruled fallbacks), deferred list (new GH issues filed). `gh pr create` against main; Andy merges (squash). Update stage8-progress.md with the final resume point.

---

## Quality fold ledger (Stage 8 — new items append here at wave closes)

1. `engine/tests/combat_dispatch_test.cpp:596` — the "Wave 6 Task C --
   attackEligibilityFrom" banner actually covers :596-1346 (17 of the file's
   40 cases), including 13 resolveAttack-orchestration tests with no sub-banner.
   On next touch: add a "resolveAttack orchestration" sub-banner at ~:789, or
   split orchestration into its own file (it is the largest topic in the T1
   split). [T1 quality review]
2. 16 test files still do their own ad hoc CWG2_DATA/iso resolution instead of
   `corpus_util.h::corpusDataRoot()` (T1 unified only the 5 ledger-23 files —
   5 of ~21 total): iso-level defaulters ai_planner_test, credits_test,
   cursor_test, font_atlas_test, game_set_test, soundfx_test, videotable_test,
   button_test; CWG2DATA-level defaulters battle_hud_test, battle_screen_test,
   campaign_select_test, fire_estimate_test, load_save_screen_test,
   main_menu_test, menu_flow_e2e_test, scenario_select_test. Convert on next
   touch of EACH (T1's partial-tree probe showed credits_test/ai_planner_test
   FAIL rather than SKIP on a partial data tree — same failure mode T1's
   polish fixed in the five). [T1 quality review; count grep-verified]
   UPDATE [W1-B spec review]: this family BITES in practice — 7 corpus
   tests (534/535/537/538/585/586/840: BULL1.SCF, TURNTIME.TXT, BULL1.NSC
   ×3, MOUSE02.LBM, BULL1.UDT) fail on data-present runs because their
   ad hoc resolution omits the CWG2DATA path segment; root-caused as
   env-layout mismatch, pre-existing (reproduced at base 3c7648b in an
   isolated worktree). Raises this item's priority for the Task 11 audit.
3. DONE (W2 polish bc63603): `expectedRefreshedMorale(...)` extracted into
   combat_test_util.h at the 4th/5th copy (trigger fired in wave 2), all
   four sites converted, assertion count byte-identical. [T3 quality;
   fired+fixed W2]
4. DONE (W1-A f815517): leaderHealthStandIn extracted at the 3rd site
   (routCheck), all three call sites converted with per-caller transforms.
   [T3 quality; fired W1-A]
5. `main.cpp::runScreenshotMode` is at 19 positional params (W1-C added
   combatLog). Single declaration, single call site, dev-only — but the
   trigger is now TIGHTENED: the NEXT param added to this function must
   land as a ScreenshotModeOptions struct instead; no further deferrals.
   [W1 quality]
6. `engine/tests/combat_morale_test.cpp` doubled to 1746 lines / 39 cases
   in wave 1 (absorbed most new morale coverage). Well-bannered, under the
   historical ~2800-3200 split threshold — WATCH: recheck size at the next
   wave that touches it. [W1 quality]
7. retreatCheck's and predictBreakOutcome's "well-supported ratio" shapes
   are structurally similar but verified genuinely distinct (OPPOSITE
   shooter/target binding — two different original functions, two RE
   citations). Not a fold. If a 3rd caller of this shape appears, extract
   a shared helper with a direction flag then. [W1 quality]
8. `leaderHealthStandIn` is misnamed post-W2-D (reads LeaderState u6/u8,
   never health; u6/u8 are PORTED real data, not stand-ins) — rename to
   `leaderInfluenceValue` (pairs with LeaderInfluenceSlot) at next touch
   of the region; churn spans 24 refs / 9 files incl. 3 RE-doc prose
   sites. [W2 quality]
9. `music_player.h:143` test-seam comment cites ai_turn_driver.h without
   its shell/screens/ path (every other cross-directory cite in the file
   is full-path) — one-liner at next touch. [W2 quality]
10. `corpus_battle_test.cpp`'s BULL1 grind comment stacks three
   generations of re-derived numbers (health-stub → W2-D real leader →
   W2-E real weapon) — consolidate to the current derivation + one
   footnote at next touch. [W2 quality]
11. `rules/combat.cpp::resolveAttack` is 631 lines after W3 (was ~480);
   the "applyTerrainStatDamage then applyHotLeadStatDamage" pair is
   written out inline 4× (~:2087/:2185/:2193/:2318, role/idx/severity
   varying) — extract a local applyDecrement lambda inside resolveAttack
   at next touch (citation comments stay at the call sites). [W3 quality]
12. Item 8 append: `leaderU7For` (W3) is a second copy of
   leaderHealthStandIn's bounds-check idiom (2 of the 3-copy threshold) —
   when item 8's rename lands, consider folding leaderU7For into the same
   LeaderInfluenceSlot-keyed scheme. [W3 quality]
13. Item 6 baseline refresh: combat_morale_test.cpp is 2128 lines after
   W3 (was 1746 at the W1 close; watch threshold ~2800-3200). [W3 quality]

Open items now tracked in `docs/superpowers/QUALITY-LEDGER.md` (2026-09-10); this section is history.
