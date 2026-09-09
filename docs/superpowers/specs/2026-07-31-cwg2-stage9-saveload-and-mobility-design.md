# CWG2 Stage 9 — Save/Load, Movement-Cost Close, and Hygiene: Design

**Date:** 2026-07-31
**Status:** Approved pending user review
**Parent spec:** `2026-07-04-cwg2-mac-port-design.md`
**Branch:** `stage9-saveload-and-mobility` (cut from main @ 2b17a40, Stage 8 =
PR #26 squash-merged)

## Goal

A Small stage (owner decision, brainstorm 2026-07-31): the last big missing
feature — save/load — plus two bounded ride-alongs, delivered as sequential
playtestable milestones.

1. **Save/load** — port-native, human-readable saves with full mid-battle
   restore: save → quit → reload → continue, provably lossless.
2. **Movement-cost finish (#12)** — the last unknown pinned via a one-off
   authorized supervised debugger session, then the cost model ported and the
   corpus MP overrides turned into teeth.
3. **Hygiene** — the owed quality-fold ledger items that are standalone-doable,
   the two disclosed approximations from the Stage 8 audit, and the cheap
   difficulty/day-phase shell wiring gap.

End state: a battle can be saved at any quiet point and resumed losslessly
(identical continuation trajectory under the saved RNG state); movement costs
match the original on the pinned Radford anchor or the gap is closed with the
runtime-observed value; the hygiene ledger is paid down to trigger/watch items
only.

## Decisions (brainstorm, 2026-07-31)

1. **Anchor: save/load.** The last big missing feature; campaign chaining,
   the AI deep-fidelity tier (#17), and the combat-gap issues stay deferred.
2. **Format: native-first, `.SAF`-aligned (Approach C).** One human-readable
   INI file per save. FACT CORRECTION recorded: the original's save format is
   NOT an unknown dig — `docs/formats/sav.md` (Stage 2) documents the
   `.SAV` manifest + `.SAF` session INI + per-save `.UDT`/`.LDR`/`.ORG`/`.MHX`
   copies, all formats the port already parses read-side, with shipped samples
   `TUTOR1`/`TUTOR2`. The Stage 8 memory's "zero .SAV format RE" was stale.
   Owner still chose native-first for scope; the port's session section reuses
   `.SAF` key NAMES where they correspond so a future `.SAV` import/export is
   nearly mechanical. Original-format files are detected by content (theirs
   has `savegame=`; ours has a version marker) and refused with a clear
   notice; original-save import is filed as a GitHub issue citing `sav.md` +
   the TUTOR samples.
3. **Stage size: Small.** Save/load + two ride-alongs (#12 finish, hygiene
   cluster). Declined: #21 VP accrual, #20's remaining half (both stay GH
   issues with their existing pins).
4. **#12 oracle-policy: supervised exception authorized.** A one-off,
   owner-supervised live-breakpoint session under Wine is pre-authorized for
   #12 specifically (the last unknown in `FUN_00414b30` is runtime-only; the
   static trail is exhausted and recorded on the issue). The read-only
   attach/dump-only oracle rule stays in force for everything else.
5. **RNG across save/load: serialize full stream state.** Both `StdRng`
   mt19937 engines (combat stream + AI CRT-analog stream) serialize via the
   standard `operator<<`/`operator>>` into the save. This makes save/load
   correctness a falsifiable determinism property (see Testing) instead of an
   eyeballed claim. Reseed-on-load was considered and rejected.
6. **AI plan persists.** `AiTurnDriver::previousPlan_` (per-side `AiPlan`:
   orders/groups/globalStrategy — plain data) gains a seam and is saved, so
   the AI's sticky groups and persisted strategy survive a reload instead of
   silently rebuilding from scratch (a fidelity leak otherwise).
7. **Undo stack drops on load** — deliberately not serialized; a load has
   half-start semantics, matching the existing barrier-order clearing rules.
8. **Save location: `~/Library/Application Support/CWG2/SAVEGAME/`** (beside
   the existing `prefs.ini`), NOT the gitignored corpus
   `iso/CWG2DATA/SAVEGAME/`. User data stays out of the game-files tree.
   `LoadSaveShellScreen` lists this directory.

## Milestone 0 — Test-infra opener

- **Task: ledger item 2** — unify the 16 test files still doing ad hoc
  `CWG2_DATA`/`iso` resolution onto `corpus_util.h::corpusDataRoot()`
  (iso-level defaulters ai_planner_test, credits_test, cursor_test,
  font_atlas_test, game_set_test, soundfx_test, videotable_test, button_test;
  CWG2DATA-level defaulters battle_hud_test, battle_screen_test,
  campaign_select_test, fire_estimate_test, load_save_screen_test,
  main_menu_test, menu_flow_e2e_test, scenario_select_test). This family
  bites in practice (7 corpus tests fail on data-present runs — W1-B ledger
  note). Verify the absent-tree (all SKIP) and partial-tree cases, per the
  Stage 8 T1 polish precedent. Done first so Stage 9's new save/load tests
  land on the unified helper.

## Milestone 1 — Save/load

- **Format.** One INI file per save (`NAME.sav`, DOS-8.3 stem per the
  existing name-field convention), written in the `Prefs::save` idiom
  (create-dirs, plain `ofstream`, bool-return, never-throw). Sections:
  - `[save]` — format version, scenario manifest reference (`.NSC` path or
    stem; a save is a DELTA over the unmodified scenario, the original's own
    structure per `sav.md`), display name.
  - `[session]` — `.SAF`-aligned key names where they correspond
    (`currentturn`, `currentplayer`, `first_player`, `humanside`, `gametype`,
    `men_killed`/`men_wounded`/`ldrs_killed`/`ldrs_wounded`/`men_deserted`/
    `men_surrendered`/`supply_captured`/`weapons_captured` from `LossTotals`)
    plus port fields (`night`, `aiControlled`, `selectedUnit`, `playerSide` —
    serialized once as `humanside`). The `victory_pts` family lives in `[vp]`
    (it names `vpAccrued`; writing it in both sections would invite drift —
    T2 spec-review reconciliation of a self-contradiction in this doc's
    first draft).
  - `[unit N]` / `[reinforcement N]` — every `BattleUnit` field (stats incl.
    stat9, men/origMen, mp, formation, dugIn, fleeing, fired, movedThisHalf,
    outcomeCode, attackedFromDir, leaderPoolIdx, supply, hexId, and the table
    indices rosterIndex/weaponIdx/leaderIdx/unitTypeIdx — indices are safe:
    loaders are deterministic file-order parses). `[leader N]` for
    `LeaderState`; `[vp]` for `vpOwner` pairs + `vpAccrued`/`vpHexValue`/
    `supplyPool`.
  - `[rng]` — both mt19937 stream states (Decision 5).
  - `[ai]` — per-side `AiPlan` when present (Decision 6).
- **Load path.** Parse save → `loadScenarioSet(ctx.paths, manifest)` →
  construct `BattleModel` with the saved `BattleState` spliced in place of the
  fresh `buildBattleState` result (the private `unitsByHex_` index:
  MEMBERSHIP is rebuilt from `units[i].hexId`; per-hex occupant ORDER for
  multi-occupant hexes is PERSISTED in a `[stacks]` section and re-applied —
  order is arrival-dependent and combat-consequential [return-fire shooter =
  `defenders[0]`, rear-attack check reads `occupants[0]`], so rebuild-only
  would silently normalize it; T3 spec-review catch, coordinator-ruled,
  owner veto open at Checkpoint 1) → `ctx.pendingBattle` →
  `requestPhase(GamePhase::Battle)` — the exact seam `ScenarioSelectScreen`
  and `--scenario` already use.
- **UI wiring.** The battle menu's existing unwired items get `menu_cmd`
  constants, enablement, and dispatch: `Save Game` (0x9c45, quick-save to
  current name or falls into Save As when unnamed), `Save As` (0x9ccf →
  `LoadSaveShellScreen` in save mode, name field already exists), `Load Saved
  Game` (0x9c46 → shell screen, with an abandon-battle confirm). The shell
  screen's `boundaryNotice` stubs (`load_save_screen.cpp:170-201`) become
  real Load/Delete (Delete gets a confirm modal); the stale "Stage 4 shell"
  notice text dies. Save is gated on no-modal-open. Menu accelerator labels
  (Ctrl-S/A/L) are wired only if a keyboard-dispatch mechanism already
  exists; no new accelerator machinery in scope.
- **Presentation (T4 spec-review corroboration):** in-battle Save/Save
  As/Load run as a BattleScreen OVERLAY (Command Tent pattern), not a phase
  transition — a transition destroys the live battle before it could be
  saved, and menu.md's decompiled command table shows the original likewise
  never routes 0x9c45/0x9ccf/0x9c46 through `state_ChangePhase` (they hit
  `save_CanSaveNow`-gated direct writes / `save_ReadGameIniSet`), unlike
  every genuine screen-changing item in that table.
- **Failure posture.** Failed save → notice, battle continues untouched.
  Corrupt/missing-file/missing-scenario load → notice, stay on the shell
  screen. Never crash, never half-apply a load.

- **ANDY CHECKPOINT 1:** save mid-battle, quit, relaunch, load, continue;
  Save/Save As/Load/Delete from both menu and shell screen; original TUTOR
  `.SAV` refused politely if pointed at.

## Milestone 2 — Movement-cost finish (#12)

- **Task: supervised-session kit + session.** Prepare the exact lldb recipe
  (breakpoint on `FUN_00414b30`, the Radford col-69 anchor path 6938→6931,
  which values to read: the `X` operand in `row.Move + X` and
  `FUN_00415680`'s return; expected shapes from the structural inference —
  seeded `Contig?` column, medium confidence). Owner runs it once under
  supervision; values recorded to `re/notes`; detach. One-off exception per
  Decision 4.
- **Task: port the cost model.** The OVERWRITE-not-sum semantics with the
  observed value; remove the two compensating MP overrides in
  `corpus_battle_test` — they become teeth (Radford path must re-derive to
  10 MP). Rules-behavior task: `--grind-unit` before/after per the standing
  trajectory rule; review includes a grind run. If the session's observed
  values contradict the structural inference, STOP-and-report — no fitting.

- **ANDY CHECKPOINT 2:** movement playtest — MP costs on known paths.

## Milestone 3 — Hygiene + close

- **Ledger 8+12:** `leaderHealthStandIn` → `leaderInfluenceValue` rename
  (pairs with `LeaderInfluenceSlot`), folding `leaderU7For`'s duplicate
  bounds-check idiom into the same slot-keyed scheme (~24 refs / 9 files
  incl. 3 RE-doc prose sites).
- **Ledger 11:** `resolveAttack`'s 4× inline
  applyTerrainStatDamage/applyHotLeadStatDamage pair → local lambda
  (citation comments stay at call sites).
- **Ledger 9 + 10:** the `music_player.h:143` path cite one-liner; the
  BULL1 grind comment consolidated to the current derivation + one footnote.
- **historyStat accumulator** (bounded RE-verify + fix): CR 0x18 is in the
  live rule set; `refreshUnitMorale`'s historyStat term is a hardcoded-0
  TODO. Pin the accumulator's semantics and port it; the 0x19 defender echo
  stays dead per the Stage 8 pin. STOP-and-report on walls.
- **FUN_00466640 rest/dig-in cap** (bounded RE-verify + fix): the disclosed
  approximation from the Stage 8 close-out audit. Same bounded shape.
- **Difficulty/day-phase wiring gap:** the two shell call sites passing
  difficulty=0/day-phase=0 get the real values (no RE needed; the consumers
  are already ported — Beginner p=65 arm etc. becomes reachable as shipped).
- **Task: close-out.** Self-audit (marker sweep; ledger check — items 5,
  6/13 remain trigger/watch; new items recorded), seeded determinism 3×,
  full gates, PR body in plain language, final `./build` rebuild.

## Out of scope (stay as GH issues)

Campaign chaining + #21 VP accrual; AI deep-fidelity tier #17 (incl. the
elevation pin and #23's elevation half); #3 game-art dialog theme; #10
blind-fire/scatter; #11 counter-battery duel block; #15 human-path stacking
thread; #18 untraced string triggers; #20's remaining half (manual rally UI +
routed move-block); #22 param_6 toggle; #25 close-assault toggle; original
`.SAV` import (new issue, filed with `sav.md` + TUTOR pickup notes). New
deferrals discovered mid-stage go straight to GH issues.

## Testing house rules (binding, unchanged from Stage 8)

Tests assert only [INV] invariants or [RE file:line] cited facts — never
recorded outputs; mutation-verification per the Stage 8 scoping amendment
(mandatory for [RE]/[INV] rules-behavior tests and anything silently
wrongable; exempt-with-statement for by-construction assertions). Stage 9
anchor invariants, both mutation-verified:

1. **Round-trip fixpoint [INV]:** save → load → save is byte-identical.
2. **Continuation equality [INV]:** seeded grind K attacks → save → load →
   continue to N ≡ uninterrupted N-attack run, compared per-attack on the
   full trajectory (men/stat9/casualties/attackNumber). This is what
   Decision 5's RNG serialization buys.

Plus degrade tests (corrupt file, missing scenario, unwritable dir). A
test's acceptance band must be justified by genuine variance — never used to
absorb an unresolved derivation disagreement (Stage 8 lesson, standing).
Raw-PE-byte verification for constants; decompiler-hazard list per the
Stage 8 kickoff (FPU mangling, dropped args, by-address out-params,
caller-frame ESP peeks, polarity ladders). Repo-root data readers get the
[corpus]/SKIP guard from day one.

## Workflow & gates (binding, unchanged incl. Stage 8 amendments)

Brainstorming → this spec → writing-plans → subagent-driven development.
Main thread (Fable) coordinates only; sonnet subagents; fresh implementer per
task. TWO-STAGE review per task: spec reviewer independently re-derives every
RE/data claim from primary sources (finding an error is success), then
quality review per the DRY/simple/reused directive; polish until APPROVE.
Read-only investigations never queue behind writers; reviewers and
provably-disjoint writers may run in git worktrees (symlink gitignored
`iso/`/`gamefiles/` in) with one integration gate at merge; anything touching
rules/combat.cpp serializes. Commit per task, explicit `git add <paths>`.
Gates green at every commit: plain ctest (NO CWG2_DATA; ctest is
authoritative — discovery guard in place), LintAnnotations, CheckCoverage
--strict 2403/2403 and the promoted file, re/scripts unittests (36),
zero-warning build (the one pre-existing Release battle_hud.cpp warning
excepted), clean tree. Rebuild `./build` after every wave. Oracle asks only
for what code inspection cannot settle, dead-end trail shown; the #12
supervised session is the stage's single authorized debugger exception.
Live progress memory: `stage9-progress.md`, updated at every task closure
with a resume point. PR at the end for Andy's squash merge.
