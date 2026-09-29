# Stage 9 — Save/Load, Movement-Cost Close, and Hygiene Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A battle can be saved to a human-readable file and resumed losslessly (identical continuation trajectory under serialized RNG state); the #12 movement-cost gap is closed with the runtime-observed value from a one-off authorized supervised debugger session; the hygiene ledger is paid down to trigger/watch items.

**Architecture:** Four serial milestones per the spec. M0: the ledger-2 corpus-path opener (test-infra only). M1: save/load in four layers — a pure text serializer (`shell/save_file`), the state seams (RNG stream state, `AiPlan` export, `BattleModel` restore constructor), the shell UI wiring (battle-menu Save/Save As/Load + `LoadSaveShellScreen` modes), and the end-to-end load path with the two anchor invariants. M2: the #12 supervised-session kit + session (notes), then the cost-model port with the corpus overrides turned into teeth. M3: hygiene (renames/folds, the two disclosed approximations, the difficulty/day-phase wiring) + close-out.

**Tech Stack:** C++20, SDL2, CMake, Catch2 v3 (existing); Ghidra 12.1.2 via PyGhidra (`re/scripts/ghidra_run.sh`) for the RE lanes; lldb (read-only attach, EXCEPT the single authorized #12 breakpoint session).

**Spec:** `docs/superpowers/specs/2026-07-31-cwg2-stage9-saveload-and-mobility-design.md` — read it first. Binding decisions: (1) save/load anchor, native-first `.SAF`-aligned INI (the `sav.md` fact-correction is recorded there); (2) Small stage — #21, #20-half, campaign all stay deferred; (3) #12 supervised breakpoint session pre-authorized as a ONE-OFF (read-only rule stays for everything else); (4) RNG = serialize both mt19937 stream states; (5) `AiPlan` persists via a new seam; (6) undo drops on load; (7) saves live in `~/Library/Application Support/CWG2/SAVEGAME/`, never the corpus tree.

**Key RE/data inputs:** `docs/formats/sav.md` (.SAF key vocabulary — the `[session]` section reuses these names), `re/notes/orders.md` (#12 section: FUN_00414b30 OVERWRITE mechanism, breakpoint target 0x415056, Radford anchor 6938→6931 = 10 MP), GH issues #12 (full trail + comment thread), the Stage 8 audit's two disclosed approximations (historyStat term hardcoded 0 in `refreshUnitMorale`; `FUN_00466640` rest/dig-in cap), `re/notes/combat.md` (CR 0x18 in the live rule set {1,2,3,0x18,0x1c,0x1d}).

---

## Context primer (read before any task)

- Build: `cmake -B engine/build -S engine && cmake --build engine/build -j`; test: `ctest --test-dir engine/build --output-on-failure` — **plain ctest, no `CWG2_DATA` env var**; ctest is AUTHORITATIVE (discovery-count guard in place since Stage 8 — never substitute the raw binary). 1058 tests green at branch cut (2b17a40). Zero-warning build is a gate (the lone pre-existing Release warning in battle_hud.cpp predates the branch). Andy's play binary is the TOP-LEVEL `./build` — rebuild (`cmake --build build -j`) at every milestone close.
- Annotation gates (all four at every commit): `python3 re/scripts/LintAnnotations.py re/annotations`; `python3 re/scripts/CheckCoverage.py re/functions.txt re/annotations --strict` (2403/2403); same for `re/functions-promoted.txt`; `python3 -m unittest discover -s re/scripts -p 'test_*.py'` (36, NOT pytest).
- Tests: every assertion is `[INV]` or `[RE file:line]` — NO recorded-output assertions. Mutation-verification per the Stage 8 scoping amendment: MANDATORY for [RE]/[INV] rules-behavior tests and anything silently wrongable (labels, wiring, gating); EXEMPT for by-construction assertions (STATE the exemption, skip the ritual). Post-mutation: rerun the affected test files, ONE full suite at commit. Repo-root data readers get the `[corpus]` tag + skip-if-data-absent guard FROM DAY ONE.
- Rules-behavior tasks: run `./engine/build/cwg2 --data iso/CWG2DATA --scenario HARDEE1 --grind-unit 2021 --grind-attacks 8 --grind-seed 1` before AND after, eyeball the trajectory; reviews of those tasks include one grind run. A test's band must be justified by genuine variance in its own comment — never to absorb a derivation disagreement.
- Decompiler hazards (house list, all have burned us): FPU-sequence mangling; dropped call args (objdump recovery); bit-tests printed as division; BY-ADDRESS OUT-PARAMS invisible to text greps ("no writers" claims need address-extent xrefs or raw push-sequence reads); functions peeking into the CALLER's frame via hardcoded ESP offsets (`FUN_00414b30` is one — Ghidra invents `in_stack_*` names); polarity of "if NOT X { escape } fall through" ladders gets a specific double-check.
- Oracle: read-only attach/dump ONLY (`re/scripts/dyntrace_modal_dump.py` + the recipe doc) — EXCEPT Task 6's single authorized breakpoint session. STOP-and-report beats fabricating; catching an investigator error is success.
- Layering: `cwg2_rules` links PUBLIC `cwg2_gamedata` ONLY (no render/SDL/ui). `BattleScreen` stays SDL-free/headless. `shell/` may use rules types.
- Workflow per task: fresh sonnet implementer, TWO-STAGE review (spec reviewer independently re-derives every RE/data claim; then quality review per DRY/simple/reused), polish until APPROVE, commit per task with explicit `git add <paths>`, never `-a`. Read-only investigations never queue; provably-disjoint writers may use worktrees (symlink `iso/`+`gamefiles/` in), one integration gate at merge; anything touching `rules/combat.cpp` serializes.

## File structure (what Stage 9 creates/modifies)

```
engine/tests/{ai_planner,credits,cursor,font_atlas,game_set,soundfx,videotable,button}_test.cpp        MOD Task 1 (iso-level → corpusDataRoot())
engine/tests/{battle_hud,battle_screen,campaign_select,fire_estimate,load_save_screen,main_menu,menu_flow_e2e,scenario_select}_test.cpp  MOD Task 1 (CWG2DATA-level → corpusDataRoot())
engine/src/shell/save_file.h                  NEW Task 2 (SaveGame struct, pure text serializer/parser, file I/O, original-.SAV sniff)
engine/src/shell/save_file.cpp                NEW Task 2
engine/tests/save_file_test.cpp               NEW Task 2 (fixpoint, degrade, sniff; Task 5 adds [corpus] cases)
engine/src/rules/rng.h                        MOD Task 3 (StdRng::serializeState/deserializeState)
engine/src/rules/battle_state.h/.cpp          MOD Task 3 (index rebuild seam for restored states — exact shape per the file's existing API)
engine/src/battle/battle_model.h              MOD Task 3 (restore constructor)
engine/src/shell/screens/ai_turn_driver.h     MOD Task 3 (previousPlans() export/restore seam)
engine/src/shell/screens/battle_screen.h/.cpp MOD Task 3 (save-bundle accessors, restore threading) + Task 4 (menu dispatch, gating)
engine/src/ui/menu_bar.h                      MOD Task 4 (menu_cmd::kSaveGame/kSaveAs/kLoadGame constants)
engine/src/shell/screens/load_save_screen.h/.cpp MOD Task 4 (save-mode, real Load/Delete, userSaveDir listing, sniff notice)
engine/src/shell/prefs.h/.cpp (or sibling)    MOD Task 4 (userSaveDir() beside Prefs::defaultPath)
engine/src/main.cpp                           MOD Task 5 (--load-save dev flag; restore threading through the pendingBattle factory)
docs/superpowers/plans/2026-08-01-stage9-mvcost-session-recipe.md NEW Task 6
re/notes/orders.md                            MOD Task 6 (#12 observed values), Task 9/10 (pin write-ups where they belong)
engine/src/rules/movement.{h,cpp} (cost path) MOD Task 7 (OVERWRITE cost model)
engine/tests/corpus_battle_test.cpp           MOD Task 7 (overrides → teeth), Task 8 (comment consolidation)
engine/src/rules/combat.{h,cpp}               MOD Task 8 (decrement lambda; rename), Task 9 (historyStat term live), Task 10 (rest/dig-in cap)
engine/src/rules/battle_state.h               MOD Task 9 (BattleUnit::historyStat)
```

---

## Milestone 0 — Test-infra opener

### Task 1: Ledger-2 corpus-path unification (16 files)

**Files:** the 16 test files above; `engine/tests/corpus_util.h` (read-only reference — the helper exists).

- [ ] **Step 1:** Read `corpus_util.h::corpusDataRoot()` and the 5 already-converted files (`corpus_test.cpp` etc.) for the exact idiom (CWG2_DATA honored at iso level; CWG2DATA appended at call sites that need it).
- [ ] **Step 2:** Convert the 8 iso-level defaulters, then the 8 CWG2DATA-level defaulters. Each caller keeps resolving its actual sub-paths; only the root resolution unifies. No assertion changes.
- [ ] **Step 3:** Data-present run: full `ctest` with the corpus in place — the 7 known ledger-2 failures (cases touching BULL1.SCF / TURNTIME.TXT / BULL1.NSC / MOUSE02.LBM / BULL1.UDT) must now PASS.
- [ ] **Step 4:** Absent-tree probe: `mv iso /tmp/iso.hold && ctest --test-dir engine/build && mv /tmp/iso.hold iso` — every corpus test SKIPs, none fail. Repeat the partial-tree probe from Stage 8 T1 (data root present, CWG2DATA subdir hidden).
- [ ] **Step 5:** Full gates + commit: `git add engine/tests/<the 16 files>` → `test(corpus): unify remaining 16 ad hoc data-root resolutions (ledger 2)`.

## Milestone 1 — Save/load

### Task 2: `shell/save_file` — pure serializer/parser + file I/O

**Files:** Create `engine/src/shell/save_file.{h,cpp}`, `engine/tests/save_file_test.cpp`; CMakeLists additions.

Core shape (names binding for later tasks):

```cpp
struct SaveGame {
    int version = kSaveFormatVersion;          // = 1
    std::string scenarioStem;                  // manifest reference, e.g. "BULL1"
    std::string displayName;                   // DOS-8.3 stem
    BattleState state;
    int playerSide = 0; bool night = false;
    std::optional<int> selectedUnit;
    std::array<bool, 2> aiControlled{false, false};
    std::string rngState, aiRngState;          // mt19937 operator<< text (may be empty = unset)
    std::array<std::optional<AiPlan>, 2> aiPlans;
};
std::string writeSaveText(const SaveGame&);                                  // pure
std::optional<SaveGame> parseSaveText(const std::string&, std::string* err); // pure; nullopt on malformation, err filled
bool writeSaveFile(const std::filesystem::path&, const SaveGame&);           // Prefs::save idiom: create dirs, ofstream, bool, never throw
std::optional<SaveGame> loadSaveFile(const std::filesystem::path&, std::string* err);
bool looksLikeOriginalSav(const std::string& text);                          // has a `savegame=` key and no `[save]`/version marker
```

Sections per spec: `[save]` (version/scenario/name), `[session]` with `.SAF`-aligned key NAMES (`currentturn`, `currentplayer`, `first_player`, `humanside`, `gametype`, `men_killed`, `men_wounded`, `ldrs_killed`, `ldrs_wounded`, `men_deserted`, `men_surrendered`, `supply_captured`, `weapons_captured`, `victory_pts` — cite `docs/formats/sav.md:23` in the header comment) plus port keys (`night`, `aicontrolled`, `selectedunit`, `playerside`), `[unit N]`/`[reinforcement N]` (EVERY BattleUnit field incl. `attackedFromDir` as a 6-char bitmask and `leaderPoolIdx` as a comma list), `[leader N]`, `[vp]` (owner pairs + accrued/hexValue/supplyPool), `[rng]`, `[ai0]`/`[ai1]`. Parser: unknown keys TOLERATED (forward-compat), missing per-unit keys default (documented per key), missing required section → nullopt.

- [ ] **Step 1:** Failing test — round-trip fixpoint [INV]: build a battle via `cwg2::test::buildFixtureModel`, hand-mutate a spread of fields (stat9, mp, dugIn, outcomeCode, attackedFromDir bits, leaderPoolIdx, losses tallies, vpOwner entries), populate a `SaveGame`, then `writeSaveText(parse(writeSaveText(sg)).value()) == writeSaveText(sg)` AND field-level equality spot-checks.
- [ ] **Step 2:** Run: `ctest --test-dir engine/build -R save_file` → FAIL (unit not built yet — expect configure/link first, then red).
- [ ] **Step 3:** Implement `save_file.{h,cpp}`. Reuse `parseIni` (`assets/ini.h`) for reading if its section grammar fits; hand-write the emitter (no IniDoc writer exists — do NOT bolt one onto assets/ without quality-review sign-off).
- [ ] **Step 4:** Green + degrade tests: truncated text → nullopt+err; unknown key tolerated; `looksLikeOriginalSav` on a synthetic `savegame=x.saf` body → true, on our own output → false. `[corpus]`-gated: real `TUTOR1.SAV` text → `looksLikeOriginalSav` true.
- [ ] **Step 5:** Mutation-verify the fixpoint tooth (drop one field from the emitter → test fails). State by-construction exemptions for the rest.
- [ ] **Step 6:** Full gates + commit → `feat(shell): save-file format — pure serializer, parser, sniff (spec M1)`.

### Task 3: State seams — RNG stream state, AiPlan export, BattleModel restore

**Files:** Modify `rules/rng.h`, `battle/battle_model.h`, `rules/battle_state.{h,cpp}` (index rebuild seam), `shell/screens/ai_turn_driver.h`, `shell/screens/battle_screen.{h,cpp}`; tests in `save_file_test.cpp` + `rng` cases wherever rng tests live today (grep first; create `engine/tests/rng_test.cpp` only if none exist).

- [ ] **Step 1:** `StdRng` gains `std::string serializeState() const` / `bool deserializeState(const std::string&)` via `std::ostringstream << eng_` / `istringstream >> eng_` (single line, space-separated). Failing test first [INV]: serialize, take 100 rolls; deserialize into a FRESH StdRng (different seed), same 100 rolls verbatim.
- [ ] **Step 2:** `BattleState` restored-state path: the deserialized `units` vector must end with the private `unitsByHex_` index consistent. Follow the file's own API — if `addUnit` is the only writer, deserialize through it; otherwise add the smallest seam (e.g. a `buildBattleState`-sibling `rebuildUnitIndex(BattleState&)`) WITH the invariant comment. Spec reviewer re-derives that the index is exactly reconstructible from `units[i].hexId` (it is — that's its definition).
- [ ] **Step 3:** `BattleModel` restore constructor: `BattleModel(ScenarioSet s, BattleState restored)` — sets `set`, moves `restored` into `state`, does NOT call `buildBattleState`. Extend the existing ctor comment: the foot-gun note doesn't apply because the restored state IS a final state.
- [ ] **Step 4:** `AiTurnDriver`: `const std::array<std::optional<AiPlan>, 2>& previousPlans() const` + `void restorePreviousPlans(std::array<std::optional<AiPlan>, 2>)`. `BattleScreen`: `SaveGame buildSaveGame() const` (collects state copy + rng/aiRng serialized state + plans + playerSide/night/selectedUnit/aiControlled) and a restore path threading deserialized rng states + plans in at construction — exact seam per the existing ctor's rngSeed params, implementer's call, reviewed.
- [ ] **Step 5:** Tests green; mutation-verify the rng tooth (swap deserialize to reseed → 100-roll test fails). Full gates + commit → `feat(rules,shell): save/restore seams — rng stream state, AiPlan, BattleModel splice`.

### Task 4: Shell UI wiring — menu items, screen modes, Delete, location

**Files:** Modify `ui/menu_bar.h`, `shell/screens/battle_screen.{h,cpp}`, `shell/screens/load_save_screen.{h,cpp}`, `shell/prefs.{h,cpp}` or a sibling home for `userSaveDir()`; tests `load_save_screen_test.cpp`, `battle_screen_test.cpp`.

- [ ] **Step 1:** `menu_cmd` gains `kSaveGame = 0x9c45`, `kSaveAs = 0x9ccf`, `kLoadGame = 0x9c46` (the tree already carries these ids verbatim — `menu_bar.cpp` File column; cite it). Enable in `BattleScreen::enter()` beside the existing seven; dispatch cases in `dispatchMenuCommand`.
- [ ] **Step 2:** `userSaveDir()`: `~/Library/Application Support/CWG2/SAVEGAME/` ($HOME-unset fallback `SAVEGAME/` in cwd), beside `Prefs::defaultPath` and following its idiom. `LoadSaveShellScreen::listSaves()` switches from `ctx.paths.saveDir()` to `userSaveDir()` (the corpus SAVEGAME dir with TUTOR1/2 is thereby NOT listed — deliberate, spec Decision 8; note it in the comment).
- [ ] **Step 3:** `LoadSaveShellScreen` gains an explicit mode (Load — the existing main-menu entry; Save — entered from the battle menu): Save mode writes `writeSaveFile(userSaveDir()/name + ".sav", bundle)` on Save/Enter (name from the existing `nameField_`, 8-char rule stands); Load mode's Load/Enter parses and hands off (Task 5 completes the battle relaunch); Delete gets a ConfirmModal (follow the abort-game confirm idiom, string id 214 pattern) then `fs::remove`. The stale "Stage 4 shell" notice text dies. `looksLikeOriginalSav` hit → notice ("Original-format save — import not yet supported"), no crash.
- [ ] **Step 4:** Battle-menu behaviors: `kSaveGame` = quick-save to the battle's current save name; unnamed battle → falls into Save As (opens the screen in Save mode). `kSaveAs`/`kLoadGame` open the screen (Load from battle passes through the existing abandon-confirm). Save is REFUSED (No_sir + hint, the rejectHint idiom) while any modal is open. Keyboard accelerators: wire Ctrl-S/A/L ONLY if a menu-accelerator dispatch mechanism already exists (check `menu_bar` handling; if none, leave labels as-is and note — no new machinery).
- [ ] **Step 5:** Tests (temp-dir fixtures, no corpus needed): list/write/delete round-trip via the screen's API; menu dispatch reaches the save path (BattleScreenTestApi idiom); modal-open save refusal [INV]; sniff-notice path. Mutation-verify the wiring teeth (e.g. break the dispatch case → test fails) — wiring is silently-wrongable, no exemptions here.
- [ ] **Step 6:** Full gates + commit → `feat(shell): save/load UI — battle menu wiring, save-mode shell screen, delete confirm`.

### Task 5: Load path end-to-end + the anchor invariants

**Files:** Modify `main.cpp` (pendingBattle factory threading, `--load-save <path>` dev flag), `load_save_screen.cpp` (Load hand-off), `save_file_test.cpp` / `corpus_battle_test.cpp` ([corpus] invariants).

- [ ] **Step 1:** Load hand-off: parse → `loadScenarioSet(ctx.paths, <scenarioStem→manifest path>)` → `BattleModel(set, restored)` + playerSide/night/selectedUnit/aiControlled from the SaveGame → `ctx.pendingBattle` → `requestPhase(GamePhase::Battle)`; the main.cpp factory threads rngState/aiRngState/aiPlans into the BattleScreen restore seam. Failure at ANY parse/load step → notice, stay on the shell screen, never half-apply. The undo stack is NOT restored (spec Decision 7) — a loaded battle starts with an empty `UndoStack` by construction (fresh BattleScreen); state that in a comment at the restore seam so nobody "fixes" it later. TRAP (T3 fix round): `BattleModel`'s restore ctor takes `hexOrders` with a DEFAULT `{}` — forgetting to thread `SaveGame::hexOrders` through compiles fine and silently normalizes every stack to ascending order; the movement-formed-stack test in Step 3 is the tooth that catches it, so wire the loader BEFORE that test exists at your peril — write the stack test FIRST.
- [ ] **Step 2:** `--load-save <path>` dev flag mirroring `--scenario` (headless-testable load).
- [ ] **Step 3:** Continuation-equality [INV][corpus] — THE anchor tooth: seeded grind K=3 attacks on HARDEE1 unit 2021 → capture SaveGame via the seam → run grind on to N=6 recording the trajectory; separately restore from the SaveGame and grind 3 more; the two K+1..N trajectories (men/stat9/casualties/attackNumber per attack) are IDENTICAL. No band — determinism is exact (that's what Decision 5 bought; a band here would be the Stage 8 band-lesson violation). ADDITION (T3 spec review): the suite must ALSO cover a MOVEMENT-FORMED stack (higher-index unit arrives at the hex first, so arrival order ≠ ascending index) across a save/load cycle — `unitsAt()` order preserved and the stacked pair's return-fire shooter unchanged; the grind scenario alone likely never exercises stacked order.
- [ ] **Step 4:** Round-trip fixpoint on the REAL mid-battle state from step 3 [corpus]; corrupt-file and missing-scenario degrade tests (plain, temp-dir).
- [ ] **Step 5:** Mutation-verify continuation equality (revert deserializeState to reseed → fails; drop one serialized unit field → fixpoint fails). Full gates; rebuild `./build`; commit → `feat(shell): load path end-to-end — continuation equality + fixpoint anchors`.
- [ ] **ANDY CHECKPOINT 1:** save mid-battle, quit, relaunch, load, continue; Save/Save As/Load/Delete from menu + shell screen; TUTOR .SAV politely refused if copied into the user save dir.

## Milestone 2 — #12 movement-cost finish

### Task 6: Supervised-session kit + the session (notes-only)

**Files:** Create `docs/superpowers/plans/2026-08-01-stage9-mvcost-session-recipe.md`; modify `re/notes/orders.md` (#12 section) after the session.

- [ ] **Step 1:** Write the recipe extending the dyntrace kit conventions: attach to the running Wine `Cwg2.exe`; breakpoint at **0x414b30** (`FUN_00414b30`'s true ENTRY — ADDRESS CORRECTION, T6 STOP: the issue's pinned 0x415056 is the CALL SITE in state_ComputeHexMoveCost, 6 bytes before `call 0x414b30`, staging edi for the post-call copy-back; entry-break gives six objdump-verified `$esp+offset` reads where the call site would need unverified caller-frame arithmetic); per hit record the `X` operand of `row.Move + X`, the resolved terrain row id, and `FUN_00415680`'s return; scenario = the Radford col-69 anchor path 6938→6931 (10 MP dyntrace-verified total); expected-shape table from the structural inference (seeded `Contig?` column, medium confidence) so contradictions are visible AT the keyboard; detach protocol; explicit note that THIS SESSION ONLY is exempt from the read-only rule (spec Decision 4).
- [ ] **Step 2:** Andy runs it supervised; transcribe observed values into `re/notes/orders.md` with dyntrace provenance markers (the Stage 8 dyntrace convention). If observations contradict the structural inference: record BOTH, STOP-and-report — the observation is ground truth, re-attack the inference method.
- [ ] **Step 3:** Commit notes → `re(orders): #12 movement-cost session values (authorized supervised session)`.

**SUPERSEDED 2026-09-08 (kit landed 9dbafd3; session RETIRED UNUSED).** A
static re-read of the caller chain (`00414e30` / `00415200` / `00415680` /
`00414c40` / `004149e0` / `0045c1e0` / `0048a330` / `00415420`) pinned every
open operand without a live value, AND showed the "10 MP for 7 hexes"
anchor was a turn-2 one-hex-move-plus-melee-attack delta, not a movement
measurement. Full pin: `re/notes/orders.md` "STATIC PIN (Stage 9,
2026-09-08)". Step 2/3 above do not run; the Decision-4 exception is
closed without having been exercised.

### Task 7: Port the cost model; overrides become teeth

**REWRITTEN 2026-09-08 against the static pin (`re/notes/orders.md`
"STATIC PIN (Stage 9, 2026-09-08)") — the earlier "overwrite semantics /
session-observed X" wording is void.**

**Files:** Modify `rules/movement.{h,cpp}` (`moveCost`/`stepCost`/
`floodFillMoveRange`/`executeMove` — the step cost now needs the FROM hex),
`gamedata/map.h` (pin `u11` = road 7-digit code, `u14` = rail code, `u6` =
elevation — comments only, fields already parsed), `engine/tests/
corpus_battle_test.cpp` (drop the two compensating MP overrides), movement
tests; every `moveCost` caller (ai_planner reachability shading,
`checkAttackMpCost` is unaffected — Attack column, not Move).

- [ ] **Step 1:** Grind BEFORE: the standard HARDEE1 grind + a BULL1
  move-affordability probe (Stage 8 Task 3 noted NO BULL1 side-0 unit could
  afford move+attack under the inflated costs — expect flips along roads;
  justify every AI-test flip against road-following or the climb term).
- [ ] **Step 2:** Failing tests first, all `[RE orders.md: STATIC PIN]`:
  (a) road-following step = the road row's `Contig?` (Radford, class 5 /
  formation 0: 6938→6837 costs 2, not 3); (b) non-road step = summed
  Move (6938→6937 costs 3; 6932→6931 costs 3+0+3 = 6 — 6931's road exits
  N and SW, not S); (c) climb penalty: a step onto a higher `elevGrid`
  adds the difference, descending adds nothing; (d) side/digit decoding
  tooth: the direction index must match the original's 0..5 order
  (`FUN_00474650`'s 18-int table — same as the port's `hexNeighbors`
  parity table; add a test that 6837's code 2101010 opens sides toward
  6836/6938/6738 exactly); (e) the corpus tooth: with Radford's REAL 18 MP
  and no override, `computeMovePath(6938→6931)` is the 8-hex road route
  costing 16, and the straight 24-cost column route is NOT in
  `legalMoves`. Run → FAIL.
- [ ] **Step 3:** Implement: `moveCost(unit, from, to)` = seed (existing
  SUM) unless `roadIdBetween(to, from)` (field 11 / field 14 side digit
  toward `from` > 0 and the matching road/rail bit in `to`'s mask, probe
  order 0x100/0x200/0x4000/0x2 then 0x400/0x800) resolves — then cost =
  that row's `Contig?` (Contig 0 → fall back to the seed, per the
  original's `Move < 1 → restore`; Contig 888 → +2 flat); then the climb
  term. Keep the strictly-positive gate. Do NOT port ZOC / the coast gate /
  the DigIn fold difference this task (disclosed follow-ups in the pin).
- [ ] **Step 4:** Green; grind AFTER + eyeball; sweep AI suites for flips
  (each flip explained by road-following or climb, or STOP).
  Mutation-verify: restore SUM on road steps → (a)/(e) fail; drop the
  climb term → (c) fails; flip the digit order → (d) fails.
- [ ] **Step 5:** Full gates; rebuild `./build`; commit → `fix(rules): #12
  movement-cost model — road-following Contig? cost + climb penalty,
  Radford road tooth (closes #12)`. Close-out text must say the anchor was
  re-derived (turn-2 dump), not measured.
- [ ] **ANDY CHECKPOINT 2:** movement playtest — MP costs on familiar paths (roads now cheaper, climbs dearer); AI mobility feel.

## Milestone 3 — Hygiene + close

### Task 8: Renames, folds, comment fixes (ledger 8+12, 11, 9, 10)

**Files:** Modify `rules/combat.{h,cpp}` (+ every `leaderHealthStandIn` ref — ~24 refs / 9 files incl. 3 RE-doc prose sites), `shell/music_player.h:143`, `engine/tests/corpus_battle_test.cpp` (grind comment).

- [ ] **Step 1:** Ledger 8+12: `leaderHealthStandIn` → `leaderInfluenceValue`; fold `leaderU7For`'s duplicate bounds-check into the same `LeaderInfluenceSlot`-keyed scheme. Grep-complete the 24 refs; RE-doc prose sites updated in the same commit.
- [ ] **Step 2:** Ledger 11: the 4× inline `applyTerrainStatDamage`/`applyHotLeadStatDamage` pair in `resolveAttack` → one local `applyDecrement` lambda (role/idx/severity as args; citation comments stay at call sites). Locate by pattern — line numbers have drifted.
- [ ] **Step 3:** Ledger 9 (full path in the music_player.h:143 cite) + ledger 10 (grind comment consolidated to the current derivation + one footnote). T5-SPEC-REVIEW INPUT for the ledger-10 consolidation: the old "crosses at round 15 / stats never touched by casualties" text is CONFIRMED stale — W3's per-attack defender stat7/8 decrements (combat.cpp ~:2114-2118) drive stat9 down via refreshUnitMorale's 50%-combined-weight terms, so the same fixture now crosses retreatCheck's threshold at rounds 2-3 (traced + instrumented, NOT a regression; routCheck's breakPoint still never fires — the claimed mechanism holds, only the round moved). Write the consolidated comment from THIS confirmed mechanism.
- [ ] **Step 4:** Behavior-neutral verification: full suite green with ZERO count/assertion drift; grind unchanged (identical trajectory, same seed). Exemption statement for mutation ritual (pure rename/fold — by-construction).
- [ ] **Step 5:** Full gates + commit → `refactor(rules): pay ledger 8-12 — leaderInfluenceValue rename, decrement lambda, comment fixes`.

### Task 9: historyStat accumulator (bounded RE-verify + build)

**Files:** RE notes (`re/notes/combat.md` §CR 0x18); modify `rules/battle_state.h` (BattleUnit::historyStat), `rules/combat.cpp` (accumulator + the term goes live), `shell/save_file.cpp` (+the new key), tests `combat_morale_test.cpp`, `save_file_test.cpp`.

- [ ] **Step 1 (RE leg):** Pin CR 0x18's body: what it accumulates, into which per-unit slot, at which dispatch sites, with what scaling. It is IN the live rule set {1,2,3,0x18,0x1c,0x1d} (Stage 8 W2 census); the 0x19 defender echo stays dead (do not port). Raw-verify any constant; the consumer relationship is `refreshUnitMorale`'s `round(historyStat*.2)` term (currently hardcoded 0 with a TODO). STOP-and-report on walls (this is the bounded-dig shape — a wall means the term stays 0 with the trail appended).
- [ ] **Step 2:** Failing test: [RE] mutation-verifiable case in `combat_morale_test.cpp` — after the pinned accumulation event, `refreshUnitMorale` output shifts by the term (exact expected delta from the pinned formula).
- [ ] **Step 3:** Implement: `BattleUnit::historyStat = 0` default; accumulate at the pinned sites; term goes live (drop the TODO + the hardcoded 0).
- [ ] **Step 4:** SAVE-FORMAT interACTION (spec-noted): add `historystat` to `[unit N]` (missing → 0, forward-compat holds — no version bump); extend the Task 2 fixpoint fixture with a nonzero value.
- [ ] **Step 5:** Grind before/after; watch ledger 6/13 (combat_morale_test size, split threshold ~2800-3200). Full gates + commit → `feat(rules): historyStat accumulator live (CR 0x18) — closes the disclosed approximation`.

### Task 10: FUN_00466640 rest/dig-in cap (bounded RE-verify + build)

**Files:** RE notes; modify `rules/orders.cpp` (`applyRestDigInStatBuff` path) or wherever the pin lands; tests beside the existing rest/dig-in coverage.

- [ ] **Step 1 (RE leg):** Pin `FUN_00466640`'s cap semantics (the Stage 8 close-out audit's second disclosed approximation — read the audit marker comment first for what was approximated). Raw-verify constants. Bounded: STOP-and-report on walls.
- [ ] **Step 2:** Failing [RE] test at the boundary the cap changes (a stat that would exceed the cap under the current approximation gets clamped per the pin).
- [ ] **Step 3:** Implement; green; mutation-verify (remove the cap → fails).
- [ ] **Step 4:** Grind before/after (rest feeds the auto-rest sweep — trajectories can legitimately shift; explain any shift). Full gates + commit → `fix(rules): FUN_00466640 rest/dig-in cap — closes the disclosed approximation`.

### Task 11: Difficulty/day-phase wiring gap

**Files:** Modify the two shell call sites (grep the Stage 8 "SHELL-GAP" note: sites passing difficulty=0/day-phase=0 into the rollStatDamage/decrement path), `battle_screen` or the call-site homes; tests.

- [ ] **Step 1:** Locate both sites via the SHELL-GAP comment; confirm the consumers (difficulty selects the binomial p arm — 65 Beginner / 50 / formula; day-phase selects the 0/4/2 boost). The fix threads `Prefs::difficulty` and the REAL turn-schedule day phase instead of literal 0s.
- [ ] **Step 2:** Failing [RE] tests: non-Beginner difficulty reaches the 50/formula arms; night/dawn-dusk phase reaches the 4/2 boosts (mutation-verified — wiring is silently-wrongable). T8-SPEC-REVIEW INPUT: the difficulty-2 formula arm's leaderU7 input currently has NO test through the REAL `leaderU7For`/`leaderInfluenceValue(kSeverityBias)` helper (attrition_test passes hand-picked ints straight into statDamageSuccessProbability) — at least one new test must drive the arm through the real helper chain so a bounds/transform regression there becomes visible.
- [ ] **Step 3:** Implement; green. Grind check: default prefs (Beginner) + day phase on HARDEE1 turn 1 — trajectory should be UNCHANGED if turn 1 is day (justify either way).
- [ ] **Step 4:** Full gates + commit → `fix(shell): thread real difficulty and day-phase into the stat-damage path`.

### Task 12: Close-out

- [ ] **Step 1:** Self-audit (fresh subagent): marker sweep (TODO/OPEN/APPROXIMATION → FIXABLE-NOW / NEEDS-ORACLE / DEFER-to-GH), ledger check (items 5 + 6/13 stay trigger/watch; 1 fires only if the dispatch file was touched; new Stage 9 items recorded at this plan's bottom), seeded-suite determinism 3×, stale-note sweep against this stage's diffs.
- [ ] **Step 2:** File the GH issues: original-.SAV import (pickup: `sav.md`, TUTOR samples, `looksLikeOriginalSav` seam, the `.SAF`-aligned key map already in `save_file.h`); flag #3's "Stage 9 polish" title to Andy for rename (don't rename unilaterally).
- [ ] **Step 3:** Full gates verbatim; from-scratch zero-warning build; rebuild `./build`; clean tree.
- [ ] **Step 4:** PR (plain language, per Andy's standing ask): what save/load does, the #12 close with the session provenance, the hygiene paydown, deviations list (userSaveDir vs original SAVEGAME dir; undo-drop on load; quick-save name rule), test delta.

---

## Quality fold ledger (Stage 9 — new items append here at wave closes)

Carried from Stage 8 (plan `2026-07-25`, bottom): item 1 (dispatch-file banner — fires on touch), item 5 (runScreenshotMode 19-param — NEXT param added must land as an options struct, no further deferrals; Task 5's `--load-save` flag does NOT go through runScreenshotMode, but if an implementer finds it must, the struct fires), items 6/13 (combat_morale_test size watch, baseline 2128 — Task 9 rechecks). Items 2, 8, 9, 10, 11, 12 are PAID by Tasks 1 and 8 this stage.

S9-1. save_file.cpp's numbered-section loops (units/reinforcements/leaders)
   are 3 independent copies of the write+parse loop shape (the AI-plan pair
   is already factored via writeAiPlan/parseAiPlan's prefix param). WATCH:
   promote a shared writeNumberedSection/parseNumberedSection helper if a
   4th independent numbered section appears. [T2 quality]
S9-2. Save-format field additions have SIX non-compiler-enforced touch
   points: struct + writer + parser + fixture (non-default value!) +
   equality helper + **BattleScreen::buildSaveGame() population** (the
   sixth was found the hard way: T3's hexOrders landed in the format with
   full rules plumbing but buildSaveGame never captured it — real saves
   would have shipped the bug the format fix existed to close; T3 quality
   review catch). The fixpoint test only catches write-without-parse;
   everything else is silent. Task 9's historystat addition MUST touch all
   six. [T2 quality; amended T3 quality]
S9-3. Blanket CHECK(saveGamesEqual(...)) failures print bare `false` (no
   differing-field name) — documented tradeoff; revisit with INFO/CAPTURE
   field-diff helpers only if an opaque failure bites in practice.
   [T2 quality, ruled note-only]

S9-4. main.cpp's --load-save block and LoadSaveShellScreen::doLoad()
   duplicate the resolve→loadScenarioSet→BattleModel(set,state,hexOrders)→
   restore-bundle sequence (main.cpp:~782-798 vs load_save_screen.cpp:
   ~250-268; only error surfaces differ, stderr vs notice). Consciously
   deferred (a35afe4: no main() test harness; extraction = real refactor).
   WATCH: fold into a shared helper if a 3rd call site appears or either
   site changes again. [T5 quality]
S9-5. SaveGame vs BattleScreenRestore share field shape (rngState/
   aiRngState/aiPlans/displayName) with no cross-reference explaining the
   split (SaveGame = full disk image; BattleScreenRestore = the narrowed
   ctor bundle BattleModel doesn't already receive). One-line comment in
   either header at next touch. Also: corpus_battle_test's continuation-
   equality fixture omits sg.hexOrders while its adjacent fixpoint twin
   sets it — harmless (no stacks) but confusing; align at next touch.
   [T5 quality]

S9-6. The "cap-binds" test leader (LeaderRecord id 9000, u7=50) is
   hand-rolled 3× (orders_test.cpp:1087-1089/:1121-1123,
   attrition_test.cpp:406-408) beside the promoted
   makeCapNeverBindsLeader() sibling. WATCH: promote a
   makeCapBindingLeader(u7) helper at the 4th site. [T10 quality]

Ledger-2 closure record (T1 spec review, for the durable record): the "7
data-present failures" were REAL and reproducible — via `CWG2_DATA=<iso
path> ctest` (the README-documented invocation) with the FULL corpus
present, at base 3c7648b (IDs 534/535/537/538/585/586 + fire_estimate's
BULL1 case). Root cause: several ad hoc resolvers appended CWG2DATA only
on their unset-default branch, not their env-set branch. A plain unset-env
run never failed, which is why baselines showed 1058/1058. Fixed by
610dbea (verified: same env-set run now 0 failures). Do not re-investigate
as unreproduced.

Open items now tracked in `docs/superpowers/QUALITY-LEDGER.md` (2026-09-10); this section is history.
