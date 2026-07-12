# Stage 6 — Core Gameplay Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A complete playable hotseat battle — orders by left-click, movement, combat with the original's exact formulas, two-half turns, VP capture, battle end, and the after-action losses report — closing the loop title → select → briefing → battle → report → select.

**Architecture:** New pure-logic library `engine/src/rules/` (`cwg2_rules`): a mutable `BattleState`/`BattleUnit` built once from the immutable roster — **mirroring the ROSTER record's live fields (0xf8), per the 2026-07-11 dyntrace** (combat.md "Dyntrace 2026-07-11": the DRL/combatrl engine is the ONLY live combat engine; Combat.c and its 0xc8 on-board struct are dead code in real battles) — an injected RNG seam, FORMULA.C math with instruction-verified constants (valid on the DRL side per the constants cross-check pin), a `CombatResolver` porting the CR_* step pipeline literally (sequence verified against `combat_DrlDoCombatRule` during Task 10), movement and turn controllers. UI stays dumb: `BattleScreen` translates gestures to order requests; `rules/` validates and mutates. See the spec's post-dyntrace addendum — it supersedes the original "Combat.c only / 0xc8 mirror" framing.

**Tech Stack:** C++20, SDL2, CMake, Catch2 v3 (existing); Ghidra 12.1.2 via PyGhidra (`re/scripts/ghidra_run.sh`) for the RE lane; Wine oracle (`WINEPREFIX=~/.wine-cwg2-whq`) for capture sessions.

**Spec:** `docs/superpowers/specs/2026-07-10-cwg2-stage6-core-gameplay-design.md` — read it first (including the post-capture addendum).
**Key RE inputs:** `re/notes/gameplay.md` (**Task 1 capture — AUTHORITATIVE for all UI behavior; read before any task**), `re/notes/combat.md` (pipeline + formulas + on-board struct), `re/notes/state.md` (phase machine, report writer), `re/notes/rng.md` (two rand streams), `re/notes/battlefield.md` (fire-estimate reframe §"ammo", menu-bar mechanism, big-star gate §Round-6), `docs/formats/udt.md`, `re/notes/ui.md`.

**AMENDED 2026-07-11 after Task 1:** the capture surfaced mechanics no prior RE pass had — formation system (incl. cavalry mount/dismount), per-side supply-point pool + three resupply surfaces, flee mode, leader replacement, per-turn VP accrual, movement-range shading (MASK*.LBM lead), Command Tent. Task briefs below carry the additions inline; Task 8.5 added; Task 13 rescoped to the full report/tent family. Combat animations: BOUNDED RE attempt in Task 3; defer with honest instant resolution if the art source doesn't pin (Andy-approved).

**AMENDED 2026-07-12 (Task 10 dig, independently verified) — THE COMBAT PIVOT:** the CR_* combat pipeline this plan's Task 9/10 assumed (and Task 9's `rules/formula.cpp` ported) is **REAL BUT DEAD on the live attack path**. The four live `do_the_combat` wrappers (0048aba0/0048dee0/0048e740/0048c510) invoke `combat_DrlDoCombatRule` only for CR 1/2/3/0x18/0x1c/0x1d (setup/move/rear/history/morale-write) — NEVER the firepower/take-effect/casualty/morale/leader-death steps. The live casualty math is a separate family: **FUN_00462700 (severity, no RNG) → FUN_00462a60 (mutator: menKilled=round(strength×severity), decrements roster +0xbc, writes DAT_007d0f70/78 → the report via campaign_ComputeBattleOutcome → DAT_004ed170..) → FUN_00463df0/63f20 (retreat/rout)**. Proven decisively: the after-action report reads only globals the live family writes; the CR family's accumulators feed nothing displayed; and the two are different mechanics (live=deterministic, CR=RNG). Consequences: **Task 9's formula.cpp = documented DEAD-BUT-VERIFIED RE, RETAINED in-tree + git-tagged `s6-formula-cr-pipeline-port`** (not deleted — real exact port of unreachable code; may inform the live family; guards against a 4th liveness reversal). **Task 9b inserted** (RE the live family, in flight). **Task 10 rescoped** to port the live family, NOT the CR_* table. Salvage: gamedata `organizationStrength`, `TerrFxRow` cover columns, `terrainEffectSum`, the `Rng` seam, and possibly the cover-gate functions survive; the firepower-variant/casualty/split math is replaced. See re/notes/combat.md's Task 9b section (authoritative) + the spec's post-pivot addendum.

---

## Context primer (read before any task)

- Engine composes into `cwg2::IndexedFramebuffer` (`engine/src/platform/framebuffer.h`); blits via `engine/src/render/blit.h`; `PaletteManager` (`render/palette.h`). Screens implement `cwg2::Screen` (`shell/screen.h`) under `ScreenManager`; `AppContext` carries paths/palette/style/fonts/cursor/music/prefs. Screens invariant: `enter()` installs palette + `ctx.style.resolve()` before chrome draws.
- Battle rendering (Stage 5): `engine/src/battle/` (`HexGeometry`, `Camera`, `TileSet`, `UnitSpriteSet`, `MapBitsSet`, `UnitChromeSet`, `MapRenderer`), `shell/screens/battle_screen.{h,cpp}` + `battle_hud.{h,cpp}`. `BattleScreen` is SDL-free and headless-screenshotable: `./engine/build/cwg2 --data iso/CWG2DATA --scenario BULL1 [--side N] [--scroll col,row] --screenshot out.png`. **Self-verify every visual change this way and EYEBALL the result before claiming it works.**
- `BattleModel` (`battle/battle_model.h`) currently = `ScenarioSet` + `playerSide` + `night` + `selectedUnit` + app-level `vpHexOwner` placeholder. Renderer and HUD read roster `UnitRecord`s via `set.placement`/`set.roster`. Stage 6 re-points them at `BattleUnit`s (Task 6).
- Gamedata layer is immutable parse output — runtime state never goes there (spec §Decisions 6). `UnitRecord` pinned fields: id, orgNodeId, name, unitTypeId, weaponId, leaderId, hexId (99999 off-board), arrivalTurn, movePoints (field 15), u7/u8 (stat-cluster columns 7/8), side, men, origMen, raw[35].
- Tests: Catch2, `engine/tests/*.cpp`, registered in `engine/CMakeLists.txt`. Corpus tests skip when `iso/` absent. Build: `cmake -B engine/build -S engine && cmake --build engine/build -j`; run: `ctest --test-dir engine/build --output-on-failure`. **440 tests green at branch cut.** Run plain ctest — no `CWG2_DATA` env var (Stage 5 note: two tests interpret it differently).
- RE ground rules: `re/export*/`, `re/CWG2/`, `gamefiles/`, `iso/`, `re/oracle/`, `re/extracted/` gitignored; `re/functions.txt` pristine (2403 lines); `re/functions-promoted.txt` (33 lines) second inventory; every named annotation carries evidence; **never paste decompiled bodies into committed files** — addresses, identifiers, constants, paraphrase only.
- Annotation gates (green at every commit): `python3 re/scripts/LintAnnotations.py re/annotations`; `python3 re/scripts/CheckCoverage.py re/functions.txt re/annotations --strict` (2403/2403); same for functions-promoted (33/33); `python3 -m unittest discover -s re/scripts -p 'test_*.py'` (36 tests, NOT pytest).
- Ghidra cycle: `re/scripts/ghidra_run.sh "$PWD/re/scripts/ApplyAnnotations.py" "$PWD/re/annotations"` then `.../ExportDecomp.py" "$PWD/re/export"`. PyGhidra: guard `if __name__ == "__main__"`; exceptions must reach a `BaseException → _die` guard or PyGhidra exits 0 on failure.
- **Trust shards over plan prose; when decompile labels look circular, drop to raw disassembly** (`ghidra_run.sh` + a scratch DumpFunc.py — the Stage 5 strength-badge and camera sessions are the precedent). Oracle captures are non-uniform scale — never assume 2×; calibrate within the image.
- Live oracle sessions: Andy runs `WINEPREFIX=~/.wine-cwg2-whq` (NOT the stale GPTK prefix). Dynamic traces: lldb READ-ONLY after load, short bounded attach/detach, `memory read --outfile --binary`; **watchpoints freeze the process — never use them** (battlefield.md Round-5 stability note).
- Evidence-string convention: double quotes = verbatim `strings.txt` citations (lint-enforced); backticks = non-verbatim.

## File structure (what Stage 6 creates/modifies)

```
re/notes/gameplay.md                    NEW  Task 1 oracle capture: gestures, combat flow, reports
re/notes/orders.md                      NEW  Task 2: order/input/movement lane annotation notes
re/notes/combat.md                      MOD  Task 3: exact constants, g_CombatType table, splits
re/notes/state.md                       MOD  Task 4: end-check/victory/report lane resolutions
re/notes/battlefield.md                 MOD  Tasks 2/4: big-star verdict, menu tree pin
docs/formats/udt.md                     MOD  Task 3: stat-cluster column→stat mapping pinned
re/annotations/functions.d/*.tsv        MOD  Tasks 2-4: new named rows (input/move/turn/state lanes)
re/annotations/globals.d/*.tsv          MOD  Tasks 2-4

engine/src/rules/battle_state.{h,cpp}   NEW  BattleUnit + BattleState + buildBattleState
engine/src/rules/rng.h                  NEW  Rng seam (own generator + fixed-roll override)
engine/src/rules/formula.{h,cpp}        NEW  FORMULA.C math, exact constants
engine/src/rules/combat.{h,cpp}         NEW  CombatResolver: CR_* pipeline
engine/src/rules/movement.{h,cpp}       NEW  MP costs, legal destinations, execution
engine/src/rules/turn.{h,cpp}           NEW  side halves, resets, reinforcements, end conditions
engine/src/rules/fire_estimate.{h,cpp}  NEW  the panel "ammo" number
engine/src/battle/battle_model.h        MOD  holds BattleState; selection points at BattleUnit
engine/src/battle/map_renderer.{h,cpp}  MOD  read BattleUnits (Task 6); VP owner from state
engine/src/shell/screens/battle_screen.{h,cpp} MOD  left-click orders, end-turn, per-side modal
engine/src/shell/screens/battle_hud.{h,cpp}    MOD  currentSide layout, live buttons, fire estimate
engine/src/shell/screens/report_screen.{h,cpp} NEW  casualty/endgame report (one class, Task 13)
engine/src/shell/screens/command_tent_screen.{h,cpp} NEW  tent + hotspots (Task 13)
engine/src/rules/orders.{h,cpp}         NEW? formation/dig-in/rest orders (Task 8.5; may fold into movement)
engine/src/ui/menu_bar.{h,cpp}          NEW  drawn battle menu bar (Task 14)
engine/CMakeLists.txt                   MOD  new lib cwg2_rules; report_screen, menu_bar; tests
engine/tests/battle_state_test.cpp      NEW
engine/tests/formula_test.cpp           NEW
engine/tests/combat_test.cpp            NEW
engine/tests/movement_test.cpp          NEW
engine/tests/turn_test.cpp              NEW
engine/tests/fire_estimate_test.cpp     NEW
engine/tests/report_screen_test.cpp     NEW
engine/tests/menu_bar_test.cpp          NEW
engine/tests/corpus_battle_test.cpp     MOD  buildBattleState over all 213 scenarios
```

Library layering: `cwg2_rules` links PUBLIC `cwg2_gamedata` ONLY (no render, no SDL, no ui). `cwg2_battle` and `cwg2_shell` add `cwg2_rules`.

Conventions for all Stage 6 tasks:

- Every `BattleUnit` field and every formula constant carries its shard citation (`int men; // roster +0xbc, current strength (combat.md Dyntrace 2026-07-11)`), same density as Stage 5 — citations are what the spec reviewer re-verifies.
- Porting principle (spec §Decisions 7): literal where the original is already clean atomic steps; restructured (explicit params over globals) where cleaner gets the same outcome.
- Rules functions never throw during play: illegal orders return a rejection `std::string` (or enum + string) for the message strip; formula inputs clamp where the original clamps.
- TDD per task: failing test → verify fail → implement → verify pass → commit. Corpus tests append to `corpus_battle_test.cpp`.

**Task order & dependencies:** Task 1 (Andy, DONE 9f0aa03) → Tasks 2-4 (RE spine, sequential Ghidra work) → Tasks 5-15 (implementation, sequential; Task 8.5 follows 8). Task 5 needs Task 3's stat-column mapping; Tasks 8/8.5 need Task 2; Task 9 needs Task 3; Tasks 12-14 need Task 4. If a capture item in Task 1 failed to pin something, the dependent RE task chases it in Ghidra instead — the plan amends, not stalls (Stage 5 Task 1 precedent).

---

### Task 1: Oracle gameplay capture session (human-in-the-loop)

**Needs Andy at the keyboard.** Implementer preps the checklist, Andy drives the original, implementer records ground truth live into `re/notes/gameplay.md` (battlefield.md's row format). This is the empirical anchor for the gesture grammar, combat presentation, and report layout — Stage 4/5 both proved early capture rescopes tasks cheaply.

**Files:**
- Create: `re/notes/gameplay.md`
- Output: `re/oracle/31-…*.png` onward (gitignored)

- [ ] **Step 1: Prep.** Read spec + combat.md + battlefield.md §"ammo"/§Round-6. Write the capture checklist into `re/notes/gameplay.md` as empty rows first (so nothing gets skipped live).

- [ ] **Step 2: Launch** (Andy): `WINEPREFIX=~/.wine-cwg2-whq "$HOME/oracle-wine/Wine Stable.app/Contents/Resources/wine/bin/wine" ~/.wine-cwg2-whq/drive_c/game/Cwg2.exe`. If launch flakes: `WINEPREFIX=~/.wine-cwg2-whq wineserver -k` first (known flaky assert, NOT the GamePath issue).

- [ ] **Step 3: Capture checklist** (BULL1 Confederate unless noted; screenshot each numbered item; record facts as text rows, never image data):
  1. **Move gesture end-to-end:** select own unit (right-click), then left-click an empty reachable hex — what happens at each stage (path preview? cursor change? immediate move? animation? MP feedback in panel?). Left-click an UNreachable hex — exact rejection feedback (message-strip text verbatim, sound, cursor).
  2. **Attack gesture:** left-click adjacent enemy; left-click ranged enemy in range (artillery unit); out of range. Record the full combat presentation sequence: what draws, what the message strip says (verbatim), casualty feedback, how long, any modal. Rear-attack question if it appears (verbatim).
  3. **Cursor inventory:** hover own unit / enemy in range / enemy out of range / empty reachable / empty unreachable / HUD — screenshot each cursor shape (closes the Stage 5 sword/hand residual empirically).
  4. **Order buttons:** press each button-strip button + all 4 TurnDisplay slots with a unit selected; record what each does (hint text already pinned; now the action). Dig-in: how issued, marker timing, MP cost. Mount/dismount if present (cavalry unit).
  5. **Undo:** move a unit, press undo — what restores (position? MP? fired state?); try undo after combat (expect refused — verify); undo depth (one move or many?).
  6. **End turn + handover:** press end-turn as Confederate — capture the exact handover sequence (modal text verbatim for the Union half, what re-centers, what resets). Play the Union half, end it — turn counter increments when? Day→night flip if schedule allows.
  7. **Big-star probe:** with orders issued (moved + attacked units), scan for the large `orgMarkerSelected`-style star anywhere (map, panels, org displays). If it appears, record the exact trigger state.
  8. **Fire-estimate behavior:** watch the panel "ammo" number for one unit as it: moves closer to an enemy, attacks (fired flag), ends turn. Record values + context per observation (calibration rows for Task 11).
  9. **VP hexes:** move a unit onto a VP-flagged hex — does the flag flip immediately? Message? Both-sides flag states on the minimap/map.
  10. **Menu bar:** toggle it on; screenshot every top-level menu open (File/Game Controls/Display/Officer's Reports/Reports/Help), record every item label verbatim + which are greyed. Open the Reinforcements Report and one casualty/loss report if present — screenshot layouts.
  11. **Battle end:** if a quick path exists (resign/quit item in File?, TUTOR1 if short), drive to the after-action report and screenshot it; record every field label + value verbatim. If no quick path, record what the File menu offers for ending and defer the report capture to Task 15's session (Task 4 pins the writer from Ghidra regardless).
  12. **Stacking:** try moving a third unit into a 2-stack (expect "Too many units per hex" — verbatim + feedback channel).

- [ ] **Step 4: Commit** `re/notes/gameplay.md` (notes only): `git commit -m "re(gameplay): Stage 6 oracle capture — gestures, combat flow, turn handover, menus"`.

### Task 2: RE-prep A — order/input/movement/turn lanes

Annotate the live lanes Stage 6 implements, Stage-5-Task-2 depth (named rows + notes + gates green). Ghidra-only task, no engine code.

**Files:**
- Create: `re/notes/orders.md`
- Modify: `re/annotations/functions.d/*.tsv`, `globals.d/*.tsv`, `re/notes/state.md` (turn-half detail), `re/notes/battlefield.md` (big-star verdict)

- [ ] **Step 1: Input lane.** Start from Stage 5's pinned entry points: `00417a50` (the pixelToHex caller that resolves clicks) and the left-button branch it feeds. Trace click → order dispatch: name the gesture-decode function(s), the order-issue function(s), and the cursor-shape selection table (bounded attempt — the Stage 5 residual; if the sword/hand table stays unpinned after a focused pass, record the dead end and move on). Cross-check every finding against Task 1's captured behavior — where shard and capture disagree, drop to raw disassembly (strength-badge precedent).
- [ ] **Step 2: Movement lane.** Name the MP-cost function (terrain × unit class — expect a UNITTYPE/TILEINFO column consumer), the legal-destination/reachability scan, the move-execute writer (what writes `+0x50` hex and decrements MP), ZOC/enemy-adjacency rules if present, and the stacking gate — NOTE (gameplay.md §12): runtime stacking is enforced INSIDE reachability (full hexes render shaded/unreachable), not as an error path. Pin `.UDT` col 15 (movePoints) consumption + refresh rule. **Movement-range SHADING mechanism** (gameplay.md §1): find the reachability-overlay renderer and confirm the `MASK0-4`/`HMASK*`/`NMASK*`/`NHMASK*` family as its art (the H/N variants imply the same zoom/night axes as the tile sheets); pin cell selection. Also pin the camera-follow rule during the move animation (recenter-on-edge + recenter-at-end) and the "No, sir" rejection voice asset.
- [ ] **Step 2b: FORMATION system (NEW, gameplay.md §4).** Find the change-formation order writer: where the formation state lives per unit, the MP cost rule (observed non-constant: 13→10→6→0 on infantry; cavalry variable), the class flavoring (infantry line/march, cavalry mounted/dismounted — expect the `+0x91`/`+0xb0` mounted plumbing), the FP −1 coupling, and the F/R/Z hotkey dispatch. **Re-read `004dce70`'s state-bit derivation with this lens** — Stage 5 Task 9 pinned the sprite `state` input as `(occCount==2)`; the live art swap on formation toggle says the bit is (or is also) formation; resolve the contradiction and correct unitgfx.md if needed.
- [ ] **Step 2c: SUPPLY system (NEW, gameplay.md §4/§6).** Find the per-side supply-point pool global (observed 2105→1371 over turns), the rest-and-resupply order (modal ladder "Over/Full/Half/Qrtr/No Supply", per-unit full cost e.g. 157/200 — pin the cost formula and what the lower-tier 0s mean), dig-in's exact stat effects (which stats "up"), and the end-turn bulk-resupply pass ("all units that did not move this turn").
- [ ] **Step 3: Turn halves.** Annotate the 0x3a0/0x3a1 dispatch to working depth (state.md has the graph): what runs at half-start (modal, auto-select `00449cb0`, resets), what end-turn triggers (bulk-resupply pass THEN handover per gameplay.md §6), where the turn counter increments (pinned empirically: when the FIRST player's half begins), where reinforcements (`arrivalTurn`) get placed and HOW (entry hex source, stacking overflow rule, per-formation arrival modal "…has arrived." per §6b), where fired/MP reset. Day→night flip presentation (not observed live — pin from code).
- [ ] **Step 4: Undo.** Name the undo implementation; pin exactly what it snapshots/restores (observed: position + MP; single-level; formation changes undoable; attacks/dig-in/rest CLEAR it) — the port will likely generalize to multi-level (Andy preference), so pin the CLEARING conditions exhaustively.
- [ ] **Step 5: Big-star.** Xref `g_UnitOrgMarkerSelected`'s cell consumer (`00443dd0`-adjacent) for its real call condition; verdict = trigger found (document state) or closed-no-trigger (document search — gameplay.md §7's negative probe strengthens the latter). Update battlefield.md + `map_bits.h`'s header comment claim either way.
- [ ] **Step 5b: Stat-block writer.** Locate the unit panel's numeric stat-block painter (gameplay.md §6's "Org/Qual/Exp/Hlth/Mor + #Men → + MP/SP/FP" layout, `48-…png`) and the leader mini-panel (Infl/Org/Loyl/Hlth) — pin fields, positions, fonts, and the `#Men n -> n` arrow-pair semantics (Task 11/13 consumers).
- [ ] **Step 6: Write `re/notes/orders.md`** (the lane map: functions, globals, gesture grammar table, MP rules, formation + supply systems, undo semantics, turn-half sequence), run the annotation cycle + all four gates, commit: `git commit -m "re(orders): Stage 6 RE-prep A — input/movement/formation/supply/turn lanes annotated"`.

### Task 3: RE-prep B — combat math exactness (the FPU pass)

Close every numeric gap combat.md flags. Ghidra + raw disassembly; no engine code. **Every constant instruction-verified** (FPU opcodes read directly, not decompiler float rendering — the origMen lesson).

**Files:**
- Modify: `re/notes/combat.md` (constants + tables), `docs/formats/udt.md` (stat columns), annotations tsv

- [ ] **Step 1: FORMULA.C constants.** Extract exact values (hex bit pattern + decimal) of `_DAT_004ea080`, `_DAT_004ea088`, `_DAT_004ea6e8`, `_DAT_004ea700`, `_DAT_004ea708`, `_DAT_004ea710`, and every other constant the four firepower variants (`004c65a0`/`004c6970`/`004ca010`/`004ca250`) and `combat_TakeEffectOfBeingShot` (`004231c0`) load. Record the FULL factor combination per variant as explicit arithmetic (operand order, float vs double, truncation points — `__ftol` sites), not shape prose.
- [ ] **Step 2: The un-named FORMULA.C interiors** `004c78a0`/`004c7b10`: name them, pin what they roll and how the roll modulates the result.
- [ ] **Step 3: `g_CombatType` (004ee800) table.** Pin all values 1..0xe: which CR_* steps fire in what order per value (read `combat_DoTheCombat`'s branch structure), which are player-issuable vs internal.
- [ ] **Step 4: Stat plumbing.** Pin the `.UDT` column → battle-struct stat mapping (which of cols 7-11 is experience/quality/health/organization/morale — udt.md's open cluster) by reading the on-board copy setup writer (the loader that fills `g_UnitBattleData` +0x60..64 from roster fields). Also pin supply (+0x68) initial source, mounted (+0x91) initial value, and the killed-vs-wounded split (which per-side sub-total is which — the `__ftol` pair `005f413c`/`005e1754`).
- [ ] **Step 5: In-combat stat tables.** Reconcile `g_CombatWeaponPwrTable` (005f4514, 0x68 stride, power +0x2e) / `g_CombatLeaderTable` (005f44c8) against the loader tables — derived/compacted view or direct? Pin the WEAPON.TXT/LDR column each +0x2e value comes from.
- [ ] **Step 6: Fire estimate.** Decode `FUN_00465df0`/`00465b50` fully (combat.md's shape → exact arithmetic), including `FUN_004664c0`'s terrain/distance sub-formula and the `+0x9c` gate's meaning. Validate the formula against Task 1 item 8's calibration rows.
- [ ] **Step 7: Retreat math + morale + FLEE.** `combat_GetRetreatHex`/`FindRetreatHexes` hex-choice rule; morale check thresholds (`00425f80`), surrender/desertion conditions, leader-death chance, CR 0x1a-0x1d morale-update arithmetic. **FLEE mode (NEW, gameplay.md §13):** the trigger threshold, the run-to-boundary pathing (autonomous per-turn movement), the exit condition + permanent removal, and both modal wordings (flee-start wording unverified — the captured text is the EXIT modal: "A brigade done run back to their farms, General. …"). **Leader replacement (NEW, §2):** on mortal wound, the "replaced by his second-in-command" source (org chain? `.LDR` commandId?) and the stat consequences (observed Morale/VPs swing 37/−28).
- [ ] **Step 7b: Combat-result modal + presentation.** Pin the result modal's four delta rows ("Firepower"/"Casualties"/"Morale/VPs"/"Supply" + conditional "Leaders Killed") — which internal quantities produce each signed value; note "Morale/VPs" is ONE coupled row (victory-math lead). Reconcile the fire-estimate's `FUN_004664c0` factor with gameplay.md §8's observation that enemy DISTANCE does not move FP (own-hex terrain? context gate?). Pin the rear-attack question wording (not observed live).
- [ ] **Step 7c: Combat animations — BOUNDED attempt (Andy-approved).** Presentation per gameplay.md §2: sound → defender anim → attacker anim (retreat variant; click-through; center-screen ~1/3 size). One focused pass at the animation art source (sprite sheets? .SMK? runtime-composed like the figurine cards?) and the sound selection table. If it pins → a small implementation task gets added; if not → STOP, document the dead end, Stage 6 ships sound + result modal + instant resolution and animations join the deferred-art backlog. Do not guess.
- [ ] **Step 8: Update combat.md** (constants table, g_CombatType table, stat mapping, splits, flee, leader replacement — replacing the "open questions" entries), udt.md, run gates, commit: `git commit -m "re(combat): Stage 6 RE-prep B — exact constants, combat-type table, stat plumbing, flee/leader lanes"`.

### Task 4: RE-prep C — battle end, victory, report, menu lanes

**Files:**
- Modify: `re/notes/state.md`, `re/notes/battlefield.md` (menu tree), annotations tsv

- [ ] **Step 1: End-check lane.** Find the per-half/per-turn end evaluation: turn-limit check (consumer of the `battleTurnCount` formula), any early-outs (all-units-dead, army-morale collapse, VP sudden-death — pin what exists, explicitly record what does NOT exist). Also the "New" (File menu) abort path: straight to main menu, NO report (gameplay.md §11) — pin any confirm modal wording.
- [ ] **Step 2: Victory evaluation + VP ACCRUAL.** Pin the grading formula: inputs and output labels (one pinned live: "The Confederacy has suffered a Major Defeat" — get the full label family from strings.txt). **Per-turn VP accrual (NEW, gameplay.md §9):** VP total changes turn-to-turn from held hexes — pin the accrual formula, and the TWO distinct quantities behind the report rows "Value of Controlled Victory Hexes" (mid-battle, current holding value) vs "Victory Points from Victory Hexes" (endgame, accrued) vs total "Victory Points". Combat's "Morale/VPs" delta row couples in too (RE-prep B Step 7b cross-ref).
- [ ] **Step 3: VP capture writer.** Who flips `g_HexFlagGrid` ownership bits on occupation — flip is IMMEDIATE, no sound/message (gameplay.md §9) — settles the Stage 5 polarity conflict (read the writer, not the drawer).
- [ ] **Step 4: Report writer + screens.** The report family is now field-pinned live (gameplay.md: casualty report `45-…png`, endgame report `59/60-…png` — 10 rows verbatim, turn/ending-time lines, grading headline). Pin: data sources (which accumulator feeds which line — incl. "Supply Captured"/"Weapon Cost Captured", two NEW accumulators combat.md doesn't row yet), both backdrop arts (sepia montage; endgame painting) + layout rects/fonts, the endgame two-stage dismissal, and funeral/sad music cues. Confirm mid-battle casualty report and endgame report share the writer (expected).
- [ ] **Step 5: Menu bar tree + Command Tent.** Extract the FULL menu tree from Cwg2.exe's PE MENU resources (labels, accelerators — File tree pinned live: "New | Save Game, Save As, Load Saved Game | Options | Exit"; Cmd/Ctrl-T = end turn) + grey conditions + handler targets. Mid-battle Reinforcements Report (`0x3dd`, REINFRPT.LBM): layout + data source. **Command Tent (NEW, gameplay.md §4):** backdrop art (the painted scene `43-…png`), the four hotspot rects + hover captions ("return to game"/"objectives report"/"casualty report"/"weapons report"), and the armory tips-modal gate ("Show these tips again next time?" preference) — armory itself is DEFERRED, only its hotspot notice matters.
- [ ] **Step 6: Update notes, gates, commit:** `git commit -m "re(state): Stage 6 RE-prep C — end/victory/VP-accrual/report/menu/tent lanes annotated"`.

### Task 5: rules library skeleton — BattleState + buildBattleState + Rng

**Files:**
- Create: `engine/src/rules/battle_state.h`, `battle_state.cpp`, `rng.h`
- Test: `engine/tests/battle_state_test.cpp`; Modify: `engine/tests/corpus_battle_test.cpp`, `engine/CMakeLists.txt` (new `add_library(cwg2_rules src/rules/battle_state.cpp …)` linking PUBLIC `cwg2_gamedata`; `cwg2_battle`/`cwg2_shell` link it; register tests)

- [ ] **Step 1: Read** combat.md's on-board struct table + Task 3's stat-column mapping (udt.md update) + Task 2's MP refresh rule. These pin every field source below — if any mapping is still open, STOP and flag to the coordinator rather than guessing.

- [ ] **Step 2: Failing tests**

```cpp
#include <catch2/catch_test_macros.hpp>
#include "rules/battle_state.h"
#include "rules/rng.h"
using namespace cwg2;

// Synthetic ScenarioSet helpers already exist for roster rows — reuse
// shell_test_util.h's builders; do NOT hand-roll new LBM/roster scaffolding.

TEST_CASE("buildBattleState copies placed units only, raw .UDT order") {
    ScenarioSet set = /* synthetic: 2 placed units, 1 off-board (hexId 99999),
                         1 reinforcement (arrivalTurn 3) */;
    BattleState st = buildBattleState(set);
    REQUIRE(st.units.size() == 2);           // placed only
    REQUIRE(st.pendingReinforcements.size() == 1);
    REQUIRE(st.currentSide == 0);            // Confederate opens (verify vs
                                             // Task 2's half-order pin)
    REQUIRE(st.turn == 1);
}

TEST_CASE("BattleUnit fields map the pinned roster columns") {
    // one synthetic unit with distinct values in every consumed column;
    // assert side/hex/men/origMen/mp/stat-cluster land in the right fields
    // (exact stat mapping per Task 3's udt.md pin — cite columns in asserts)
}

TEST_CASE("stacking cap: third unit in a hex is rejected at build") {
    // 3 units authored on one hex -> loud error or documented clamp per the
    // 00405ff0 rule Task 2 pinned ("Too many units per hex")
}

TEST_CASE("fixed-roll Rng override forces the pinned value") {
    FixedRng rng(100);                        // the g_fixed_random hook
    REQUIRE(rng.roll(0, 32767) == 100);
}
```

- [ ] **Step 3: Run** `ctest --test-dir engine/build -R battle_state --output-on-failure` — expect FAIL (nothing implemented).

- [ ] **Step 4: Implement.** `rng.h`:

```cpp
#pragma once
#include <cstdint>
#include <random>
namespace cwg2 {

// Injected RNG seam. The original calls its own _rand (00486aa0, game/combat
// stream — rng.md) at every pinned roll site; the port keeps the SITES and
// SEMANTICS faithful but uses its own generator (spec §Decisions 4, the one
// deliberate math deviation). FixedRng ports the g_fixed_random (004fdc2c)
// force-a-roll override as the deterministic-test hook.
class Rng {
public:
    virtual ~Rng() = default;
    virtual int roll(int lo, int hi) = 0;    // inclusive
};

class StdRng final : public Rng {
public:
    explicit StdRng(uint32_t seed) : eng_(seed) {}
    int roll(int lo, int hi) override {
        return std::uniform_int_distribution<int>(lo, hi)(eng_);
    }
private:
    std::mt19937 eng_;
};

class FixedRng final : public Rng {
public:
    explicit FixedRng(int v) : v_(v) {}
    int roll(int, int) override { return v_; }
private:
    int v_;
};

}  // namespace cwg2
```

`battle_state.h` — `BattleUnit` mirrors the ROSTER record's live fields (0xf8; combat.md "Dyntrace 2026-07-11" field map — AMENDED from the original 0xc8 plan): the five-stat block from `.UDT` c7-c11 → `+0x74/+0x78/+0x7c/[+0x80 gap]/+0x84/+0x88` (43/43 dump-verified; which stat NAME maps to which column is still OPEN — use `stat7..stat11` field names with the column citation, NOT guessed names), hex `+0x8c` (col/row mirrors `+0x90/+0x94`), supply `+0x9c`, current MP `+0xa0`, formation `+0xb0` (Task 2's unk_0x9c+0x14 == +0xb0 pin), origMen `+0xb8`, **current men `+0xbc`** (the third-flip settled: types.h swap correction), dugIn `+0xd0`, **fleeing flag per Task 3 Step 7's pin**, fired flag per orders.md's pin, weaponId/leaderId/unitTypeId resolved indices from the existing UnitRecord joins, rosterIndex back-reference. `BattleState` (units, pendingReinforcements, currentSide, turn, vpOwner map keyed hexId, **per-side `supplyPool` per Task 2 Step 2c's pin**, `LossTotals` — the three accumulator sets from combat.md **plus the supply-captured / weapon-cost-captured accumulators Task 4 Step 4 pins**, named members with citations). `buildBattleState(const ScenarioSet&)` in `battle_state.cpp`: iterate roster in file order (the dyntrace lesson: index ≠ id−1000), placed = `hexId != 99999 && arrivalTurn == 0` (same gate as Stage 5 placement), enforce the stacking cap per Task 2's pin.

- [ ] **Step 5: Corpus test** (append to `corpus_battle_test.cpp`): `buildBattleState` over all 213 scenarios — no throw, unit counts == placement counts, every stat within its pinned range.

- [ ] **Step 6: Run full ctest** — 440+new green. **Step 7: Commit** `feat(rules): BattleState/BattleUnit + buildBattleState + Rng seam`.

### Task 6: Re-point rendering/HUD at BattleState (behavior-neutral refactor)

**Files:**
- Modify: `engine/src/battle/battle_model.h` (owns `BattleState`; `selectedUnit` indexes `state.units`; `vpHexOwner` map replaced by `state.vpOwner`), `battle/map_renderer.{h,cpp}` (occupants from BattleState positions — build the per-hex index from `state.units`, not roster placement), `shell/screens/battle_screen.cpp`, `battle_hud.{h,cpp}` (panels read BattleUnit + roster for display-only strings), affected tests.

- [ ] **Step 1:** Add a hex→occupants index to `BattleState` (`unitsAt(hexId)`, roster-order stable — the Stage 5 stack-cycling contract) with a unit test mirroring the existing placement one.
- [ ] **Step 2:** Mechanically switch readers: everywhere renderer/HUD reads `set.placement`/roster units for position/men/side, read `BattleUnit`; display-only strings (names, org paths) keep reading the roster via `rosterIndex`. Strength badge stays `round(f(u7)*f(u8)*origMen)` — now off BattleUnit's stat fields per Task 3's mapping.
- [ ] **Step 3:** `--screenshot` BULL1 both sides; pixel-diff against pre-refactor captures of the same build (expect identical frames — this task changes plumbing, not pixels). EYEBALL both.
- [ ] **Step 4:** Full ctest green; commit `refactor(battle): render/HUD read BattleState, roster is load-only`.

### Task 7: Turn machinery

**Files:**
- Create: `engine/src/rules/turn.{h,cpp}`; Test: `engine/tests/turn_test.cpp`
- Modify: `battle_screen.{h,cpp}` (end-turn button live, per-side modal, auto-select per half), `battle_hud.{h,cpp}` (strip layout + org-star gate off `currentSide`)

- [ ] **Step 1: Read** Task 2's turn-half pin (half sequence, reset list, reinforcement placement rule) + gameplay.md item 6.
- [ ] **Step 2: Failing tests** — `TurnController` over a synthetic BattleState: `endHalf()` flips `currentSide` after first half; after second half increments `turn`, resets fired/MP per the pinned rule, flips day/night per `turnScheduleIsNight`, places due reinforcements — **port `state_ArriveReinforcements` (004c0320, the ROSTER-side mechanism; orders.md §5c) — NOT the board-writing `state_PlaceDueReinforcements` twin** (vestigial-but-OPEN, documented there) — entry rule per Task 2, overflow per stacking pin; reinforcement arriving into a full hex follows the pinned rule; placement goes through the BattleState mutation seam (`addUnit`/`moveUnit` — Task 8 owns adding it; if Task 7 runs first, add the minimal `addUnit` here per the battle_state.h signpost and Task 8 extends); `isNight(turn)` matches `turn_schedule` (reuse `gamedata/turn_schedule.h` — do not duplicate the formula).
- [ ] **Step 3: Implement** `turn.{h,cpp}` (pure, operates on BattleState&, cites the 0x3a0/0x3a1 dispatch addresses Task 2 named). Run tests green.
- [ ] **Step 4: Wire the screen:** end-turn button → **the bulk-resupply modal FIRST** ("Enter amount to resupply all units that did not move this turn", ladder per gameplay.md §6 / Task 2 Step 2c's cost pins; needs Task 8.5's supply functions — if Task 8.5 hasn't landed yet, wire end-turn directly and leave a TODO the plan tracks) → `TurnController::endHalf()`; turn-start modal shows the CURRENT side's commander (fixes the Stage 5 playerSide flag); **per-formation reinforcement arrival modals** after the turn modal ("<name> (<org>), <type> has arrived." per §6b); auto-select first unit of the new current side (`00449cb0` scan already ported — parameterize by side); hud strip layout + org-star gate + panels switch `model.playerSide` → `state.currentSide` (grep for every playerSide consumer; the Stage 5 proxies are listed in stage5-progress + spec §Ground truth). **NoticeBox: ENTER = OK everywhere** (gameplay.md §11) + Cmd/Ctrl-T end-turn accelerator. **Hotseat entry:** main-menu MULTI PLAYER → straight into the battle-select flow as a hotseat session (Andy ruling: hotseat only, no session-type picker — gameplay.md §14).
- [ ] **Step 5:** `--screenshot` at half 1 and half 2 (drive `endHalf` via a dev hook or scripted event in the test harness): Confederate half shows Confederate strip arrangement, Union half shows Union's (the Stage 5 mirror rule, now by currentSide). EYEBALL. Full ctest; commit `feat(rules): turn halves, resets, reinforcements; screen handover`.

### Task 8: Movement + move orders + undo

**Files:**
- Create: `engine/src/rules/movement.{h,cpp}`; Test: `engine/tests/movement_test.cpp`
- Modify: `battle_screen.{h,cpp}` (left-click gesture → order request, cursor feedback, message strip), `battle_hud.cpp` (MP display if pinned)

- [ ] **Step 1: Read** orders.md (gesture grammar, MP cost rule, reachability, ZOC, undo semantics) + gameplay.md items 1/5/12.
- [ ] **Step 2: Failing tests** — FIRST (Task 7 quality-review duty): extract the duplicated rules-test scaffolding (TempDir/writeTextFile/idOnlyTable/makeSet-via-resolveRoster, currently copied in battle_state_test.cpp AND turn_test.cpp with diverging makeUnit signatures) into a shared rules-test util header living alongside the rules tests (distinct from the shell-layer shell_test_util.h), switch both existing files to it, THEN write this task's tests on top. Tests: MP cost per terrain/class matches Task 2's pinned table (cite the source rows in each assert); legal-destination set on a synthetic map (unreachable = occupied-full, enemy, impassable terrain, insufficient MP); `executeMove` writes hex + decrements MP + is refused per pinned rules; undo restores the pinned snapshot exactly and refuses after the pinned barriers (combat/fired per orders.md); ALSO the Task 7 pointer case now buildable with moveUnit: a reinforcement deferred at half-start (blocked hex) whose hex frees mid-half gets placed by the ending-side retry pass (see turn_test.cpp's comment block).
- [ ] **Step 3: Implement** `movement.{h,cpp}`: `moveCost(state, unit, fromHex, toHex)`, `legalMoves(state, unitIdx)` (full hexes = unreachable, the runtime stacking gate per gameplay.md §12), `executeMove(state, unitIdx, toHex) -> OrderResult{ok, reason}`, `undoLast(state)`. **This task OWNS the BattleState mutation seam** (quality-review find, Task 5): `unitsByHex_` currently has NO update path by design — add `BattleState::moveUnit(unitIdx, toHex)` (and `addUnit` for Task 7's reinforcements if cheap) that updates `units` and `unitsByHex_` together; do NOT bypass via public/friend access (the signpost comment in battle_state.h says the same). Task 7 uses the same seam for arrivals. **Undo: implement MULTI-LEVEL (a stack), cleared by attack/dig-in/rest per Task 2 Step 4's exhaustive clearing-condition pin — Andy-approved deviation from the original's single-level; document at the impl site. Fall back to single-level only if the clearing semantics make the stack unsound.** Tests green.
- [ ] **Step 4: Wire the gesture** per orders.md's grammar: left-click reachable hex with own unit selected issues the move — NO preview/confirm (gameplay.md §1); hex-by-hex move animation with camera recenter-on-edge and recenter-at-end; MP display updates at move end; unreachable click = "No, sir" voice (asset per Task 2) + no visual change. **Movement-range SHADING** (gameplay.md §1): render the reachability overlay — shade every non-reachable hex per Task 2 Step 2's pinned mechanism/art (MASK family); recompute on selection and after each move. Cursors: region-keyed three-shape model (map sword / panel glove / minimap arrow — §3), no per-target changes. Undo button → `undoLast`, greyed when the stack is empty.
- [ ] **Step 5:** `--screenshot` (a) with a unit selected — shading overlay visible over unreachable ground, compare vs `31-move-range-shading.png`; (b) before/after a scripted move (unit relocated, MP updated). EYEBALL both. Full ctest; commit `feat(rules): movement + move orders + range shading + undo`.

### Task 8.5: Formation + supply orders (NEW post-capture)

**Files:**
- Modify: `engine/src/rules/movement.h/.cpp` OR create `engine/src/rules/orders.{h,cpp}` (implementer's call — one home for formation/dig-in/rest order application, following where Task 8 put `OrderResult`); `battle_screen.{h,cpp}` (buttons + hotkeys + resupply modal), `battle_hud.cpp` (button enable states)
- Test: `engine/tests/movement_test.cpp` append (or `orders_test.cpp` if split)

- [x] **Step 1: Read** orders.md §formation + §supply (Task 2 Steps 2b/2c pins) + gameplay.md §4.
- [x] **Step 2: Failing tests** — formation toggle: state flips, MP cost per the pinned rule (13→10→6→0-shaped trajectory reproduced structurally — the exact numbers depend on terrain/MP context, not byte-for-byte replicated), cavalry mounted/dismounted maps to the SAME `formation` bit driving the sprite's facing axis (Task 2's own resolution — the on-board `+0x91` field is dead-engine per the Dyntrace verdict, not a port target); dig-in: sets dugIn, MP→0, per-unit stat effects flagged as a bounded dead end (deeper than orders.md's own framing — see this task's orders.md addendum), clears undo; rest-and-resupply: pool-decrement + unit supply set per the (newly-derived) ladder cost formula, refused when pool insufficient, MP→0, clears undo; end-turn bulk pass: only units with `movedThisHalf==false`, pool arithmetic, skips (not aborts) unaffordable units. 24 new tests (orders_test.cpp 17, resupply_modal_test.cpp 5, battle_screen_test.cpp 8, terrfx_test.cpp 1 — some overlap with wiring below).
- [x] **Step 3: Implement** the three order functions + the supply-pool arithmetic in `rules/orders.{h,cpp}` (new file, per the plan's own "implementer's call"); wired buttons 1-3 + F/R hotkeys + the two resupply modals (ResupplyModal, `shell/resupply_modal.{h,cpp}` — one widget, both surfaces); formation toggle re-renders the unit's sprite via `BattleUnit::formation` (map_renderer.cpp's `facing` was still hardcoded 0 — this task wired it, per the plan's own contingency). Tests green.
- [x] **Step 4:** `--screenshot` (a) cavalry mounted vs dismounted (`--select 69,38`/`--formation`, camera-centered via `--scroll`): confirmed a real sprite-art swap; (b) dug-in unit: shovel-style marker visible at the hex's own decoration slot; (c) resupply modal open (`--rest`): matches gameplay.md's own row format exactly ("Supply Points Available = N" / ladder rows / OK). All EYEBALLED. Full ctest (527/527); commits: `feat(gamedata): TerrFxRow gains Form/DigIn/Rest columns`, `refactor(rules): shared terrainEffectSum/hexNeighbors; movedThisHalf; wire sprite facing`, `feat(rules): formation toggle + dig-in/rest/bulk supply orders`, `feat(rules): aggregateResupplyLadder`, `feat(shell): ResupplyModal`, `feat(shell): wire formation/dig-in/rest orders + bulk resupply into BattleScreen`, `feat(main): dev flags; re(orders): Task 8.5 addendum`.

### Task 9: formula.{h,cpp} — the exact math

**Files:**
- Create: `engine/src/rules/formula.{h,cpp}`; Test: `engine/tests/formula_test.cpp`

- [ ] **Step 1: Read** Task 3's combat.md update + the Dyntrace section's constants cross-check pin (⚠ only the casualty formula + cav-dismounted variant were instruction-verified on the DRL side — **as you port each remaining formula, verify its DRL twin's constants/op-order against Task 3's Combat.c-side table** (the twins live in drlform.c 00461ed0+ / combatrl.c; cheap while you're reading them anyway) and cite BOTH addresses per constant). Every constant goes into the header as a named `constexpr` with hex-bit-pattern + address citation:

```cpp
// FORMULA.C constants, instruction-verified (combat.md, Stage 6 RE-prep B).
// Values are the exact IEEE bit patterns the original loads; DO NOT retype
// from decimal — copy the hex and static_assert the round-trip.
inline constexpr double kCasualtyK1 = /* _DAT_004ea080, hex from combat.md */;
inline constexpr double kCasualtyK2 = /* _DAT_004ea088 */;
// … one per pinned constant, exact set per Task 3
```

- [ ] **Step 2: Failing tests** — hand-computed vectors: for each firepower variant, at least 3 input tuples (stats/weapon/cover/men) worked through Task 3's explicit arithmetic BY HAND in the test comment, asserted to the produced value; casualty formula vectors incl. clamp edges (pct<0, pct>1, menKilled>origMen cap, the min floor if pinned); supply==0 → firepower 0; truncation points (`__ftol`) exercised with values where rounding direction matters.
- [ ] **Step 3: Implement** faithfully to the pinned arithmetic (float/double widths and operation order as pinned — fidelity lives in the details). Tests green.
- [ ] **Step 4:** Full ctest; commit `feat(rules): FORMULA.C firepower/casualty math, instruction-verified constants`.

### Task 10: CombatResolver + attack orders

**Files:**
- Create: `engine/src/rules/combat.{h,cpp}`; Test: `engine/tests/combat_test.cpp`
- Modify: `battle_screen.{h,cpp}` (attack gesture + combat presentation per gameplay.md), `battle_hud.cpp` (message strip)

**RESCOPED 2026-07-12 (combat pivot — see the AMENDED note in the header):** port the LIVE combat formula family (FUN_00462700 severity / FUN_00462a60 mutator / FUN_00463df0/63f20 retreat), NOT the dead CR_* pipeline. Task 9b (re/notes/combat.md "LIVE combat formula family" section) is this task's authoritative RE input — it replaces the CR_* table. The step structure below is preserved but "CR step" → "live-family step" throughout; the sequencing is the four wrappers' real per-attack order (Task 9b's LIVE SEQUENCE), not combat_DrlDoCombatRule's switch. Rear-attack (already pinned by the Task 10 dig): FUN_00463840 pre-dispatch gate reads roster 6-byte dir-log +0xa4..a9, routes 0048aba0 vs 0048c510. Reuse from Task 9/gamedata per Task 9b's SALVAGE MAP (organizationStrength, cover columns, terrainEffectSum, Rng seam, cover-gate fns if the gate matches).

- [ ] **Step 1 (superseded by the rescope above): Read** combat.md's Task 9b LIVE section end-to-end + gameplay.md item 2 (presentation). The old CR_*/g_CombatType-table reading is retained only as historical/dead-code context (formula.cpp, tag `s6-formula-cr-pipeline-port`). Verify the live per-attack sequence against the four wrappers' own bodies before hard-coding it.
- [ ] **Step 2: Failing tests** (fixed RNG throughout) — `canAttackHex` legality matrix per the pinned gate (class/terrain/adjacency/range/supply); one test per CR step against synthetic two-unit states (setup loads the right units; firepower calls formula with the right operands; take-effect applies the casualty math + writes the correct accumulator sets — all three, role vs side keying per combat.md; morale retreat/flee thresholds; surrender/desertion conditions; leader-death roll consumes the RNG once and applies the pinned effect; retreat-hex choice per the pinned rule, −1 destroyed path adds whole strength to all three sets); full-sequence tests per issuable `g_CombatType` family asserting the step ORDER (instrument with a step-log seam); defender-loop abort on the short-circuit condition.
- [ ] **Step 3: Implement** `CombatResolver`: one method per CR step (literal port — the original is already atomic steps), a sequencing table per combat type, explicit `CombatContext` struct replacing the combat globals (attacker/defender indices, firepowers, abort flag — restructure-for-clarity per spec §Decisions 7). Tests green.
- [ ] **Step 3b: Flee + leader replacement** (Task 3 Step 7's pins): flee trigger sets the fleeing state; fleeing units auto-path toward the boundary each turn and leave the battle permanently at the edge (exit modal "A brigade done run back to their farms, General. We'll not see them again for this battle."); leader mortal wound → replacement by second-in-command per the pinned source, with modal ("The defending general received mortal wound, and has been replaced by his second-in-command."). Unit tests for trigger, pathing direction, exit removal, and replacement stat effects.
- [ ] **Step 4: Wire the attack gesture + presentation** per orders.md grammar and gameplay.md §2's pinned sequence — **EXTRACTION TRIGGER HAS FIRED (Task 8.5 quality review measured: 7 MouseDown branches, ~478 code-lines) — this task's FIRST step is the extraction: pull battle_screen_input.{h,cpp} out (owning handleMapLeftClick/handleMapRightClick/issueMoveOrder + the dig-in/rest/formation dispatches/mapHint, taking BattleModel&/UndoStack&/BattleHud& by reference), behavior-neutral with the existing tests as the gate, THEN add the attack gesture there** — attack SOUND (selection table per Task 3 pins) → **animations ONLY if Task 3 Step 7c pinned the art** (skippable, center-screen; retreat variant) — otherwise instant resolution, documented → **combat-result modal** with the four signed delta rows ("Firepower"/"Casualties"/"Morale/VPs"/"Supply", + "Leaders Killed" row when nonzero) per Task 3 Step 7b's quantity pins; retreat notice modal before presentation when the defender broke ("Sir, the defender's men have given up their ground."); out-of-range attack = the pinned rejection modal ("Sir, there is no chance of attacking that enemy. …"); rear-attack question if pinned; fired flag blocks re-attack per pinned rule.
- [ ] **Step 5:** Scripted-battle corpus test (append `corpus_battle_test.cpp`): BULL1, seeded `StdRng`, fixed order sequence (move+attack+end-turn ×2 halves) → assert the exact resulting state (men counts, positions, accumulators). This is the determinism gate for all later refactors.
- [ ] **Step 6:** `--screenshot` post-attack frame (casualty feedback visible). EYEBALL. Full ctest; commit `feat(rules): CombatResolver CR_* pipeline + attack orders`.

### Task 11: Fire estimate + big-star closure

**Files:**
- Create: `engine/src/rules/fire_estimate.{h,cpp}`; Test: `engine/tests/fire_estimate_test.cpp`
- Modify: `battle_hud.cpp` (replace the ammo placeholder), `battle/map_bits.h` or renderer (big-star per Task 2's verdict)

- [ ] **Step 1: Failing tests** — estimate formula per Task 3's exact decode (base `FUN_00475180` term reuse — call the SAME strength function `battle_hud` uses, don't duplicate it; weapon range factor; terrain/distance per `FUN_004664c0`'s pin; mounted mod; clamp [0,99]; `+0x9c` gate → 0). Calibration asserts from gameplay.md item 8's observed rows (unit/context → value) — these are the ground-truth vectors.
- [ ] **Step 2: Implement + wire** into the unit panel where the placeholder sits (`battle_hud.cpp`'s documented deferred slot). Leaders/HQ (range-0 weapons) show 0 per the pin.
- [ ] **Step 3: Big-star:** per Task 2's verdict — the trigger WAS found (leader-reassignment 'C' command mode); wire it if that order lands in scope, else finalize `map_bits.h`/`map_renderer.cpp:451`'s KNOWN-STALE comments with the pinned trigger + citation (battlefield.md's correction).
- [ ] **Step 3b: Strength-badge field recheck** (dyntrace follow-up, flagged-not-fixed in a89b036): `battle_hud.cpp` `displayedStrength()` uses `u.origMen` (commit 3046aaa) but the dyntrace showed FUN_00475180 reads roster +0xbc = CURRENT men — the badge is likely a live casualty display. Verify with the port itself: drive the scripted combat (Task 10's corpus path), check whether the badge should drop; cross-check one live oracle moment if ambiguous (Task 15 session). If confirmed, revert origMen→men + update the comment chain + battlefield.md; if not, document why the static reading survives.
- [ ] **Step 4:** `--screenshot` with a front-line unit selected (nonzero estimate) and an HQ (0). EYEBALL vs oracle 27's Archer 18/Beauregard 0 pattern. Full ctest; commit `feat(battle): live firepower estimate replaces ammo placeholder; big-star verdict`.

### Task 12: VP capture + end conditions + victory

**Files:**
- Modify: `engine/src/rules/turn.{h,cpp}` (+end evaluation), `battle_state.{h,cpp}` (vpOwner writer), `map_renderer.cpp` (VP flag polarity per Task 4's writer pin); Test: `turn_test.cpp` append

- [ ] **Step 1: Failing tests** — occupation flips `vpOwner` per Task 4's writer semantics, immediately, no message (and the polarity now matches the pinned writer — update the renderer's dual-reading comment to a single CONFIRMED one); **per-turn VP accrual** per Task 4 Step 2's formula (held hexes accrue VP each turn; "value of controlled hexes" and "accrued VP from hexes" tested as the two DISTINCT quantities the reports show); end-condition evaluation: turn limit fires after the last half; each pinned early-out fires on its condition (and a test documenting what does NOT end the battle); victory grading vectors per Task 4's formula (inputs → level label, incl. the pinned "Major Defeat" family).
- [ ] **Step 2: Implement**; `BattleModel::vpHexOwner` app-placeholder replaced by `state.vpOwner` everywhere (delete the placeholder comment block).
- [ ] **Step 3:** Full ctest; commit `feat(rules): VP capture, end conditions, victory grading`.

### Task 13: Report screens + Command Tent (rescoped post-capture)

**Files:**
- Create: `engine/src/shell/screens/report_screen.{h,cpp}` (ONE screen class parameterized mid-battle/endgame — same 10-row writer, different backdrop/headline/one row label, per Task 4 Step 4's pin), `engine/src/shell/screens/command_tent_screen.{h,cpp}`; Test: `engine/tests/report_screen_test.cpp`, `command_tent_test.cpp`
- Modify: `battle_screen.cpp` (end → endgame report → main menu; Command Tent button live), `engine/CMakeLists.txt`

- [ ] **Step 1: Read** Task 4's pins (fields/sources/backdrops/rects/hotspots) + gameplay.md §4 (tent, casualty report), §11 (endgame, verbatim rows + "Major Defeat" headline + two-stage dismissal + music cues).
- [ ] **Step 2: Failing tests** — report screen renders all 10 pinned rows from a synthetic BattleState (labels verbatim; killed/wounded/deserted/surrendered/supply-captured/weapon-cost-captured from the right accumulators; the mid-battle vs endgame VP row difference — "Value of Controlled Victory Hexes" vs "Victory Points from Victory Hexes" — as two distinct sources); endgame headline from the grading result; endgame dismiss → main menu, mid-battle dismiss → back to tent/battle; tent hotspot hit-tests (four rects, hover captions, return/objectives/casualty targets; armory hotspot → not-implemented notice per Andy's ruling).
- [ ] **Step 3: Implement** — tent = backdrop + hotspots (briefing_screen.cpp is the sibling idiom); objectives hotspot pushes the EXISTING BriefingScreen (reuse, don't copy); casualty report + endgame report = the one parameterized screen; music cues per pin (funeral on casualty report, endgame sting).
- [ ] **Step 4:** Drive a full short battle end via the scripted corpus path → `--screenshot` the endgame report; `--screenshot` the tent + casualty report (harness-driven). EYEBALL vs `43/45/59-…png`. Full ctest; commit `feat(shell): report screens + Command Tent`.

### Task 14: Battle menu bar

**Files:**
- Create: `engine/src/ui/menu_bar.{h,cpp}`; Test: `engine/tests/menu_bar_test.cpp`
- Modify: `battle_screen.{h,cpp}` (toggle + content shift per `DAT_005f4de8` mechanism), `battle_hud.cpp` (menu button live), `engine/CMakeLists.txt`

- [ ] **Step 1: Failing tests** — bar renders the pinned tree (labels verbatim from Task 4); open/close per click; wired items dispatch (quit→confirm→select screen, end turn→TurnController, show-VP toggle→the existing flag, Reinforcements Report→its screen/overlay if Task 4 pinned it cheap); unwired items render greyed and consume the click inert; toggle shifts battle content down by the bar height and back (the `-SM_CYMENU` mechanism — assert first map row y).
- [ ] **Step 2: Implement** as a `WidgetGroup`-family widget in `ui/` (WoodStyle precedent for chrome; follow the pinned original look from Task 1 item 10 captures).
- [ ] **Step 3:** `--screenshot` bar closed/open/menu-dropped. EYEBALL vs oracle 30. Full ctest; commit `feat(ui): battle menu bar — toggle, pinned tree, wired entries`.

### Task 15: Fidelity pass + live oracle session + gates + PR

- [ ] **Step 1: Self-audit.** Grep the diff for every VERIFY/placeholder marker added this stage; resolve or explicitly document each in the PR backlog. Re-run the scripted-battle determinism test 3× (flake check).
- [ ] **Step 2: Live session (Andy at keyboard).** Side-by-side port vs oracle on BULL1: same opening moves in both, compare rule behavior (legality rejections, MP costs, retreat directions, VP flips, report fields) and outcome plausibility (NOT roll-equality — own RNG). Capture the after-action report if Task 1 couldn't. Andy's rule: every flagged item gets an explicit planned-vs-bug answer.
- [ ] **Step 3: Fix round(s)** from the session, each with the two-stage review, until Andy is satisfied.
- [ ] **Step 4: Gates** (all green, in order): `cmake --build engine/build -j`; plain `ctest --test-dir engine/build --output-on-failure` (440-at-cut + all new); `python3 re/scripts/LintAnnotations.py re/annotations`; `CheckCoverage.py` strict ×2 (2403/2403, 33/33); `python3 -m unittest discover -s re/scripts -p 'test_*.py'` (36); `git status` clean.
- [ ] **Step 5: PR** to main: deliverable statement, per-task summary, gate results, deferred-items backlog (carry forward: art pass, dyntrace leftovers, half-zoom, anything Task 15 flagged). Andy merges.

---

## Self-review notes (writing-time)

- Spec coverage: hotseat halves (T7), full order inventory (T2 pins, T8/T10 implement, T1 captures), exact-formula/own-RNG (T3/T5/T9), battle end + report (T12/T13), fire estimate (T11), big-star (T2/T11), menu bar (T4/T14), VP polarity closure (T4/T12), playerSide proxy fixes (T7), stacking cap (T5), occupancy/reinforcements (T5/T7). Deferred art + dyntrace leftovers: explicitly parked (spec §Decisions 5), listed for the PR backlog in T15.
- RE-dependent values are never invented in this plan: every such step names the exact note file + RE task that pins it, and Task 5 Step 1 mandates STOP-and-flag if a mapping is open.
- Type/name consistency: `BattleState`/`BattleUnit`/`buildBattleState`/`TurnController::endHalf`/`OrderResult`/`CombatResolver`/`FixedRng` used uniformly above.
