# Quality fold ledger

**Purpose:** one durable record of code-quality items a quality reviewer flagged
as "fold this refactor at the next touch of file X" and that are still open.
Before this file, each stage plan (`docs/superpowers/plans/*.md`) carried its
own ledger at the bottom, and each new stage's plan re-copied the still-open
items from the previous one into a growing run-on carry paragraph. Over five
stages that paragraph got hard to audit by hand — Stage 10's own close-out
missed a fold trigger (ledger item S10-5) because nobody was reading the
ledger at the moment it mattered. This file replaces all of that: ONE table,
kept current.

**Rules:**
1. An implementer brief for a task that touches a file listed below MUST
   quote that file's open row(s) verbatim in the brief.
2. Each stage's close-out appends its own newly-flagged items to this table
   and marks any item it paid off `PAID (<commit>)` — struck through or
   removed at the next ledger tidy, never silently deleted without a record.

**Id-prefix convention:** the Stage 7 and Stage 8 plan ledgers numbered their
items bare (`1`, `2`, ...); here those are prefixed `S7-`/`S8-` to disambiguate
the two independent number lines. The Stage 9 and Stage 10 plan ledgers already
used prefixed ids (`S9-`, `S10-`) at origin, so those ids carry over unchanged.
New stages follow the same shape: `S<stage>-<n>`.

Closed/paid items are not carried here — see each origin plan file's own
ledger section (now historical) for the full record, including what was
paid and the evidence.

| id | origin (plan file, task) | files | trigger | status |
|---|---|---|---|---|
| S7-2 | `2026-07-15-stage7-ai-and-presentation.md` item 2 | `engine/src/shell/screens/battle_screen.h` | Move `endgameSmkName` (pure (side, BattleGrade) → filename mapping) out of BattleScreen into `rules/presentation.h` beside `BattleGrade`, per the Task 8 precedent that pure presentation mappings live in rules/. | CLOSED (Stage 39 B2: `endgameSmkName` and the endgame movie were removed; the original never plays it, pins-flow headline 2) |
| S7-4 | `2026-07-15-stage7-ai-and-presentation.md` item 4 | `engine/src/shell/sfx_player.cpp`, `engine/src/shell/music_player.cpp` | Next touch of either `play()` method: shared `openDeviceOrDisable(...)` helper for the lazy AudioOutput-open try/catch(log+disable) block. | WATCH |
| S7-6 | `2026-07-15-stage7-ai-and-presentation.md` item 6 (Stage 8 plan text claimed FIRED/PAID in Task 7 — `grep -rn resolveUnitRecord engine/src/` finds no such helper anywhere in the tree; re-opened at Stage 11 T1 spec review) | `engine/src/rules/battle_state.cpp:61-64` (`unitTypeIdOf`, bounds-checked), `engine/src/rules/ai_planner.cpp:52-55` (`groupKey`, bounds-checked), `engine/src/shell/combat_log.cpp:7-11` (`combatLogUnitLabel`, bounds-checked — the "6th site" that made Stage 8 claim the fold), `engine/src/battle/map_renderer.cpp:540-541` (`drawOccupant`, **no bounds check at all**), `engine/src/shell/screens/battle_screen.cpp:664-668` (arrival message, bounds-checked), `engine/src/shell/screens/battle_hud.cpp:791-794` (`drawUnitPanel`, bounds-checked as of Stage 11 T5 — `bu.rosterIndex` now resolves through a null-checked `const UnitRecord*`, the same guard shape `unitTypeIdOf` uses, since this task's own mode-icon work touched this exact function; the fold into a single shared `resolveUnitRecord` accessor is still NOT done, so this remains a one-off fix, not the hoist), plus two sites outside the original count that carry the identical join: `engine/src/shell/battle_restore.cpp:27-31` (bounds-checked via `require()`) and `engine/src/shell/attack_grind.cpp:21-24` + `:47-50` (`rosterIdLabel`/`findByRosterId`, both bounds-checked) | Next touch of ANY of these sites: hoist ONE bounds-checked `resolveUnitRecord(const BattleUnit&, const Roster&) -> const UnitRecord*` (or equivalent) accessor and convert all of them — one of the six originally-claimed sites (`map_renderer.cpp`) still indexes `roster.units[rosterIndex]` with no bounds check whatsoever, which is worse than the duplication the fold was meant to fix. | PAID (`e3e6ef4`, Stage 15 audit fix Q8: `unitRecordOf(BattleUnit, Roster)` beside `unitTypeIdOf` in `battle_state.{h,cpp}` serves all nine sites — `battle_state.cpp` `unitTypeIdOf`, `ai_planner.cpp` `groupKey`, `combat_log.cpp`, `map_renderer.cpp` `drawOccupant` (which gains the bounds check), the arrival message in `battle_screen.cpp`, `battle_hud.cpp` `drawUnitPanel`, the `battle_restore.cpp` check, `attack_grind.cpp` `rosterIdLabel`/`findByRosterId`; grinds identical) |
| S7-9 | `2026-07-15-stage7-ai-and-presentation.md` item 9 | `engine/src/shell/screens/battle_screen.h` | Extract a `BattleScreenTestApi` (or equivalent) consolidation of the dev/test seam region (~260+ lines / ~40 methods and growing). | PAID (`7b03096`, Stage 14 T7: `shell/screens/battle_screen_test_api.h`, 22 test-only seams moved plus T7's new ones; `battle_screen.h` 1105 → 1014 lines at `f70410b`; production-driven dev seams for AiTurnDriver/main.cpp/attack_grind stay on BattleScreen) |
| S7-13 | `2026-07-15-stage7-ai-and-presentation.md` item 13 | `engine/tests/menu_flow_e2e_test.cpp`, `engine/src/main.cpp` | If `main.cpp`'s Briefing/Battle `pendingBattle`-handoff logic changes, or on next touch of either file: extract the shared handoff cases into a free function both call — `makeScreen()` in the test is currently a hand-maintained mirror of main.cpp's factory lambda. | PAID (`beb66bf`, Stage 14 T8b: `cwg2::makePendingBattleScreen` in `shell/screens/battle_handoff.{h,cpp}` now owns the Briefing/Battle `pendingBattle`+`pendingRestore` handoff; main.cpp's lambda and the test's `makeScreen()` both call it, keeping only their fallbacks local) |
| S7-14 | `2026-07-15-stage7-ai-and-presentation.md` item 14 | `engine/tests/briefing_screen_test.cpp` | If a THIRD PCX-fixture writer appears (`writeSolidOvw`/`writeMinimalOvw` are the first two, ~15 lines of duplicated header/palette boilerplate). | WATCH |
| S7-15 | `2026-07-15-stage7-ai-and-presentation.md` item 15 | `engine/src/rules/combat.cpp` (`firePowerCore`/`attackFirePowerTotal`) | A 4th trailing bool/enum param (currently 3 bools + 1 enum, 14 params total) folds the tail into a small FirePowerContext-style struct. | PAID (`444935a`, Stage 12 T2 context fold) |
| S7-22 | `2026-07-15-stage7-ai-and-presentation.md` item 22 | `engine/src/rules/ai_planner.cpp` | A 4th "nearest living opposing unit" loop copy (the first three: `computeObjectiveHex`, the `bestAdjacentAttackHex` lambda, `scoreFriendlyHex`'s FUN_0043aac0 computation — e.g. a redirect-tree port) folds all of them. | WATCH |
| S8-1 | `2026-07-25-stage8-attrition-and-panel.md` item 1 | `engine/tests/combat_dispatch_test.cpp` | Next touch: add a "resolveAttack orchestration" sub-banner at ~:789 (13 of the 40 cases are currently unbannered inside the wider "attackEligibilityFrom" banner), or split orchestration into its own file. | PAID (`533d1ee`, Stage 12 T5 banner) |
| S8-5 | `2026-07-25-stage8-attrition-and-panel.md` item 5 | `engine/src/main.cpp` (`runScreenshotMode`) | The NEXT param added to `runScreenshotMode` (19 positional params as of W1-C) must land as a `ScreenshotModeOptions` struct — no further deferrals. | OPEN |
| S8-6, S8-13 | `2026-07-25-stage8-attrition-and-panel.md` items 6 and 13 (same watch, size re-measured at W3, Stage 10 close-out, and again at Stage 11 close-out) | `engine/tests/combat_morale_test.cpp` | Recheck size at the next wave/task that touches the file; split when it nears the historical ~2800-3200-line threshold (2628 lines as of the Stage 10 close-out audit; unchanged at 2628 lines as of the Stage 11 close-out -- Stage 11's T3/T4/T7 rules-behavior tasks all avoided this file, landing their new tests in `charge_test.cpp` instead). | PAID (`63bea15`, Stage 12 T4 predictor split; fixture follow-up `1155b8e`; morale 2628 → 2433 lines, ratio file 418 lines) |
| S8-7 | `2026-07-25-stage8-attrition-and-panel.md` item 7 | `engine/src/rules/combat.cpp` (`retreatCheck`, `predictBreakOutcome`) | A 3rd caller of the "well-supported ratio" shape extracts a shared helper with a direction flag (the two existing sites are verified genuinely distinct — different original functions — so this is not a fold today). | WATCH |
| S9-1 | `2026-07-31-stage9-saveload-and-mobility.md` item S9-1 | `engine/src/shell/save_file.cpp` | A 4th independent numbered-section write+parse loop (units/reinforcements/leaders are the first three; the AI-plan pair is already factored) promotes a shared `writeNumberedSection`/`parseNumberedSection` helper. | PAID (`e57de59`, Stage 15 T8b: `writeNumberedSections`/`parseNumberedSections` serve all six numbered loops — units, reinforcements, leaders, orgs, AI orders, AI groups) |
| S9-2 | `2026-07-31-stage9-saveload-and-mobility.md` item S9-2 | `engine/src/shell/save_file.{h,cpp}`, `engine/src/shell/screens/battle_screen.cpp` (`buildSaveGame`), the save-file test fixture + equality helper | Standing process note, not a one-time fold: every future save-format field addition must touch all SIX non-compiler-enforced points — struct, writer, parser, fixture (at a non-default value), equality helper, and `BattleScreen::buildSaveGame()` population. The sixth was missed once already (T3's hexOrders) and only the fixpoint test catches write-without-parse; everything else fails silently. Stage 9's historystat field and Stage 10's moralePool field both hit all six — keep doing that. | WATCH **Stage 15 (`4234033`):** all six points touched three times and recorded: T8b org table and leader chain fields (`e57de59`; a fixture hole with seven fields at parse defaults was fixed before commit), T9b `LeaderState::id` (`6c65a2b`), T9c removal of `leaderpoolidx=`/`assigned=` with the version bump to 2 (`7ac8a4c`; equality and `buildSaveGame` are defaulted `==` and a whole-state copy). |
| S9-3 | `2026-07-31-stage9-saveload-and-mobility.md` item S9-3 | `engine/tests/save_file_test.cpp` (`saveGamesEqual`) | Revisit only if an opaque bare-`false` `CHECK(saveGamesEqual(...))` failure (no differing-field name) actually bites in practice; add INFO/CAPTURE field-diff helpers then. Ruled note-only at origin. | WATCH (note-only) **Stage 15 (`4234033`):** the file was touched (T8, T9, T10); the helper this row names is gone — `SaveGame::operator==` is defaulted (already so at `51635ef`), with the same bare-`false` opacity. Note-only, unchanged. |
| S9-4 | `2026-07-31-stage9-saveload-and-mobility.md` item S9-4 | `engine/src/main.cpp` (`--load-save` block), `engine/src/shell/screens/load_save_screen.cpp` (`doLoad()`) | Fold the duplicated resolve→loadScenarioSet→BattleModel(...)→restore-bundle sequence into a shared helper if a 3rd call site appears or either site changes again. Consciously deferred at origin (a35afe4: no main() test harness). | WATCH |
| S9-5 | `2026-07-31-stage9-saveload-and-mobility.md` item S9-5 | `engine/src/shell/save_file.h` (`SaveGame`), `engine/src/shell/screens/battle_screen.h` (`BattleScreenRestore`) | One-line cross-reference comment in either header at next touch, explaining the SaveGame (full disk image) vs BattleScreenRestore (narrowed ctor bundle) split. Also align `corpus_battle_test`'s continuation-equality fixture to set `hexOrders` like its adjacent fixpoint twin does. | Comment half DONE (`449e0ce`). `hexOrders` half OBSOLETE and CLOSED at the Stage 15 close-out: `corpus_battle_test.cpp` has no `hexOrders` at all (T5 census E; the file was touched by `7dcfd22` and `40b4932`). No open work remains. |
| S9-6 | `2026-07-31-stage9-saveload-and-mobility.md` item S9-6 | `engine/tests/orders_test.cpp`, `engine/tests/attrition_test.cpp` | A 4th hand-rolled "cap-binds" test leader (LeaderRecord id 9000, u7=50; currently 3 hand-rolled sites beside the promoted `makeCapNeverBindsLeader()` sibling) promotes a `makeCapBindingLeader(u7)` helper. | WATCH **Stage 15 (`4234033`):** `orders_test.cpp`/`attrition_test.cpp` hunks add no hand-rolled cap-binding leader (comment re-derivations and fixture helpers only). |
| S10-2 | `2026-09-09-stage10-mobility-and-rally.md` item S10-2 | `engine/src/rules/movement_cost.cpp` (`resolveUnitClass`), `engine/src/rules/combat.h` (`unitClassOf`) | Unit-class resolution lives twice across the layering seam (combat.h includes movement.h, so movement_cost.cpp can't call unitClassOf). If a 3rd home appears, hoist ONE accessor into movement.h (the cycle-free shared home, same story as `unitStackOf`). | PAID (`39a8023`, Stage 15 T9 fix: `resolveUnitClass` deleted; `movement_cost.cpp` uses `unitClassOf` from `rules/combat_basics.h`; identical behaviour verified — `findColumn` is case-insensitive and `cellIntAt` returns the −1 fallback for a negative row) |
| S10-3 | `2026-09-09-stage10-mobility-and-rally.md` item S10-3 | `engine/src/rules/movement.cpp` | Split into `movement_cost.cpp` (terrain-sum + road-cost resolution) + `movement_flow.cpp` (evalStep/floodFillMoveRange/legalMoves/computeMovePath/executeMove) at the next growth touch (618 lines at T2b, 631 as of the Stage 10 close-out, still 631 as of the Stage 11 close-out — Stage 11 never touched this file, per `git diff --name-only 1aa26e6..HEAD` — watch as it nears ~700). The file's two comment-fold sub-items (transit-only insert comment; infantry+artillery test annotation) were already PAID during Stage 10 T11 — this row is only the file-split watch, which is still open. | PAID (`f847331`, Stage 13 Task 2 behavior-neutral movement split; author `2fd66d8`) |
| S10-5 | `2026-09-09-stage10-mobility-and-rally.md` item S10-5 | `engine/src/shell/screens/battle_screen.{h,cpp}` | A BattleScreen modal owner has FOUR non-compiler-enforced touch points (the unique_ptr member, the anyModalOpen()/tick() gate list, handleEvent routing, render()) — Task 12 missed render() and only the owner's playtest caught the frozen screen. Folded into one owner (`ModalKind openModal_` + three widget-typed slots `turnModal_`/`resupplyModal_`/`confirmModal_`, the last shared by the former confirmModal_/stackChoiceModal_/rallyModal_ purposes) — `anyModalOpen()`, the `update()` tick gate, `handleEvent`'s routing switch, and `renderOpenModal()` each now read the one field; opening goes through `openTurnModal`/`openResupplyModal`/`openConfirmModal`, closing through `closeModal()`. Full suite (1203 tests) green with NO test edits. | PAID (Stage 11 T5a fold commit — see branch `stage11-charge`) **Stage 15 (`4234033`):** the standing rule holds for `ModalKind::kFlankWarning` (T5): it goes through `openConfirmModal`, `closeModal`, `renderOpenModal` and the `handleEvent` switch, and has a pixel render test ("render() draws the open WARNING modal (S10-5 rule)"). |
| S11-1 | `2026-09-10-stage11-charge.md` Task 3 (quality review) | `engine/src/rules/combat.{h,cpp}` (`calcAttackNumber`) | A 3rd trailing defaulted parameter on `calcAttackNumber` (currently `rallyRollBonus = 0`, `ownHexOverride = -1`; 12 params total) folds the tail into a small options struct — same posture as S7-15's `firePowerCore` watch. | WATCH (Stage 14 note as before.) **Stage 15:** `calcAttackNumber` still has 12 params and no new tail; T4 gave the sibling `calcAttackNumberAtHex` a required `fromHexId` (no default). |
| S11-2 | `2026-09-10-stage11-charge.md` Task 3 (quality review) | `engine/src/rules/orders.cpp` (`rallyLadderRoll`, `planCharge`'s roll loop) | A 3rd "roll 1..5, first roll clearing predicate P wins" loop (Rally's class-threshold predicate and Charge's direct-threshold predicate are the first two — structurally similar, genuinely different predicates/return shapes) extracts one predicate-based loop helper. | WATCH (**Stage 15:** `planCharge` was edited by T5 but no third roll ladder was added; the two loops are `rallyLadderRoll` and `planCharge`'s.) |
| S11-3 | `2026-09-10-stage11-charge.md` Task 3 (quality review, minor) | `engine/src/rules/orders.cpp` (`planCharge`) | `const int opponentIdx = occupants[0];` is declared twice in sibling scopes (~:876-897); hoist once above both blocks at the next touch of `planCharge`. | PAID (`7dcfd22`, Stage 15 T5: `opponentIdx` is declared once above both blocks in `planCharge`) |
| S11-4 | `2026-09-10-stage11-charge.md` Task 8 (close-out size sweep) | `engine/src/shell/screens/battle_screen.cpp` (2290 lines), `engine/src/shell/screens/battle_screen_input.cpp` (856 lines), `engine/src/shell/screens/battle_hud.cpp` (1175 lines), `engine/src/rules/combat.cpp` (2851 lines) | None of the four had an existing size watch row before this stage; all four grew from Stage 11's Charge work (battle_screen_input.cpp alone grew from ~625 to 856 lines) and are now large enough to watch. Only `battle_screen_input.cpp` has an identifiable natural seam today: the arm/selection/panel-voice code (`voiceForUnit`..`recomputeMoveRange`, ~:1-311) vs. the attack-orchestration code (`prepareManualRally`..`handleMapLeftClick`, ~:314-856, including `armCharge`/`resolvePendingChargeAttack`/`finalizeAttack`/`issueAttackOrder*`) — split into `battle_screen_input.cpp` + `battle_screen_attack.cpp` (or similar) at the next growth touch of this file. The other three are watch-only for now: `battle_hud.cpp` has a loose render-vs-input-geometry seam (`drawBottomBar`/`drawUnitPanel`/`drawMinimap` vs. the rect helpers + `handleEvent`/`noteSelection`) but it is not yet a forcing function; `battle_screen.cpp` and `combat.cpp` mix modal/event/order-dispatch and gates/firepower/morale/leader logic respectively closely enough that no clean single seam was identified this pass — recheck at the next stage's close-out audit. | Input/attack portion PAID (`c750b20`, Stage 13 Task 3 behavior-neutral split; author `4b00492`): input 856 → 476, attack 387 at split; final Stage 13 code checkpoint `5fb36b8`: input 395, attack 325. Remaining THREE watches after close-out recheck: battle_screen.cpp 2286, battle_hud.cpp 1175, combat.cpp 2780 lines. HUD retains its loose render/input-geometry seam; screen and combat still have no single forcing seam. Recheck at next stage close-out. **Stage 14 close-out re-measure (`f70410b`):** battle_screen.cpp 2322 (+36: indirect modal + zero-defender presentation; S7-9 extraction moved seams to the header side), battle_hud.cpp 1175 (untouched), combat.cpp 2880 (+100: Line of Fire 0xc, `indirectTargetEligibility`, `calcAttackNumberAtHex` core move, indirect resolution wiring — the pure roll/scatter/multiplier logic went to the new `indirect_fire.cpp`, 54 lines; LOS to `los.cpp`, 193). Paid owners: battle_screen_input.cpp 423, battle_screen_attack.cpp 405. Combat now has a candidate seam (WATCH S14-3). Historical Stage 12 close-out: input 856 lines, only combat.cpp changed that stage; input seam had no growth touch, and the other three had no forcing single seam. **Stage 15 close-out re-measure (`4234033`; `51635ef` in brackets):** combat.cpp 2265 (2880, net −615: T2 ladder split, T6 retreat move, T9a leader move), combat.h 1399 (1629), battle_screen.cpp 2314 (2322), battle_hud.cpp 1175 (1175, comments only), battle_screen_input.cpp 413 (423), battle_screen_attack.cpp 376 (405). New owners: combat_eligibility.cpp 260 / .h 168, retreat.cpp 319, leader_replacement.cpp 359 / .h 48, combat_basics.h 37. Watches remain on battle_screen.cpp, battle_hud.cpp and combat.cpp (S14-3, its suggested seam, is paid). |
| S14-1 | `2026-09-30-stage14-retreat-los-indirect.md` Task 2B (quality review) | `engine/src/rules/movement.h`, `engine/src/rules/movement_cost.cpp` (`terrainEffectSum`, `moveCost`, `retreatAdmits`), `engine/src/rules/ai_planner.h` (`AiMapContext::tileInfo`) and their ~20 rules callers | TileInfoTable plumbing in rules/ is dead after Stage 14 T2B (`terrainEffectSum` has `(void)tileInfo;`; no rules read remains). The next signature touch of `moveCost`/`terrainEffectSum`/`AiMapContext` sweeps the parameter out of rules/ in one mechanical pass. The HUD kept `effectiveTerrFxMask` until Stage 35; no src code reads it now. | WATCH (**Stage 15:** `movement.h` and `movement_cost.cpp` were touched for `hexColRow`/`hexIdOf` and `unitClassOf`, not for a `moveCost`/`terrainEffectSum`/`AiMapContext` signature; trigger not fired.; **Stage 28:** re-checked, still WATCH.) |
| S14-2 | `2026-09-30-stage14-retreat-los-indirect.md` Task 4 (quality review W1) | `engine/src/rules/combat.{h,cpp}` (`attackEligibilityFrom`, 12 params), `engine/src/rules/attack_plan.{h,cpp}` (`planAttack`, 10 params) | Both gained a trailing defaulted `bool lineOfFire = false` (Stage 14 T4). The next added flag or parameter on either folds the tail into an options struct (S11-1/S7-15 posture; `finalizeAttack`'s fold to `AttackOptions` at `2fede07` is the in-stage precedent). AI-planner callers must keep passing `lineOfFire` explicitly. | PAID (`4745e85`, Stage 15 T2: `AttackEligibilityOptions`; every shell and AI caller gets it from `BattleScreenInput::eligibilityOptionsForRules`, which fills every field) |
| S14-3 | `2026-09-30-stage14-retreat-los-indirect.md` Task 8 (close-out S11-4 recheck) | `engine/src/rules/combat.cpp` (eligibility ladder ~:270-460: `attackGates`, `canAttackHex`, `computeAttackMpCostPreview`, `checkAttackMpCost`, `attackEligibilityFrom`, `indirectTargetEligibility`) | Suggested seam for the S11-4 combat.cpp watch (2880 lines): move the attack-eligibility ladder into `combat_eligibility.cpp`. It is self-contained (file-local `attackGates` plus the public predicates) and grew this stage. Do it as a behavior-neutral split at the next growth touch of that ladder. | PAID (`4745e85`, Stage 15 T2 behaviour-neutral split into `rules/combat_eligibility.{h,cpp}`; 223/154 lines at the split, 260/168 at the close-out) |
| S14-4 | `2026-09-30-stage14-retreat-los-indirect.md` Task 7 (quality re-check note) | `engine/tests/battle_screen_test.cpp` (:452, :4599 local `countIndex` lambdas) | Stage 14 T7 hoisted `countIndex`/`leftClickHex` into `battle_screen_test_util.h`, but two pre-existing local `countIndex` lambdas remain in battle_screen_test.cpp. Switch both to the shared helper at the next touch of either test case. | FOLD at next touch (**Stage 15:** `battle_screen_test.cpp` was edited, but neither test case holding a local `countIndex` (`:452`, `:4606`) was touched.) |
| S14-5 | `2026-09-30-stage14-retreat-los-indirect.md` Task 3 (quality re-review, Andy's Option A ruling 2026-10-01) | `engine/src/rules/los.cpp` (`entryHeight`) | LOS port bound: off-map line entries read the `0049a090` reset record (elevation 5, non-blocking). The original can also read a stale terrain word left by a previously loaded map in the same session; the port does not reproduce that (8,558 corpus pairs would change with a stale blocking word). Revisit only if an oracle shows a map-edge LOS divergence after a second scenario load. | WATCH (note-only; **Stage 15:** `los.cpp` changed only for `hexColRow`/`hexIdOf` and the `combat_basics.h` include, `95cc8e6`; `entryHeight` untouched) |
| S14-6 | `2026-09-30-stage14-retreat-los-indirect.md` whole-stage quality audit (Minor) | `engine/src/rules/los.cpp` (:6), `engine/src/rules/indirect_fire.cpp` (:3) | Both include the ~1629-line `combat.h` only for `roundHalfAway` (los) / `weaponIntCol` + `weaponIsIndirect` (indirect_fire). At the next touch of either, move those helpers into a small rules header (no include cycle today; compile-weight/layering hygiene). | PAID (`95cc8e6`, Stage 15 T7: `rules/combat_basics.h` holds `weaponIntCol`, `weaponIsIndirect`, `roundHalfAway`; `los.cpp` and `indirect_fire.cpp` include it instead of `combat.h`. `unitClassOf` moved there in `7886691`, so `leader_replacement.cpp` includes `combat_basics.h`, not `combat.h`.) |
| S14-7 | `2026-09-30-stage14-retreat-los-indirect.md` whole-stage quality audit (Minor) | `engine/src/rules/los.cpp` (:96-98, :138-139), `engine/src/rules/indirect_fire.cpp` (:21) | These sites split hex ids by hand (`id/100`, `id%100`) because `detail::hexColRow` is movement-internal. Fold them onto one public helper if `hexColRow` is made public, or at the next touch of those sites. | PAID (`95cc8e6`, Stage 15 T7: public `hexColRow`/`hexIdOf` in `movement.h`, used at the `los.cpp`/`indirect_fire.cpp` sites; `movement_internal.h` deleted) |
| S15-A1 | `2026-11-18-stage15-part-a-common-and-attack-ladder.md` decision 7 (T5 review) | `engine/src/rules/attack_plan.{h,cpp}` (`APPROXIMATION (WATCH S15-A1)`) | The flank rung (code −1) runs when no strict-stacking approach reaches the target within MP; three residual bounds: (a) the original's path ends on the enemy hex, the port tests reach from the approach hex; (b) the port picks its own approach (Stage 13), so the attack-from hex and the d+1/d+5 flank hexes can differ from the original's `path[n-2]`; (c) when a friend-free route reaches the target but the attack from it is unaffordable, the original refuses at rung 3 (code 1) while the port attacks through the friend unwarned. Revisit with any change to approach selection. Stage 49 (#231): the move flood now breaks equal costs by insertion order, but `planAttack` still ranks equal-cost approach hexes by hex id, where the original takes the flood's predecessor of the enemy hex. | WATCH |
| S15-A2 | part A decision 4 | `engine/src/rules/combat_eligibility.{h,cpp}` (`canAttackHex`) | `canAttackHex` is kept as a terrain-free partial ladder (port-only gates, then ranged limber/reach/supply or melee reach/supply; no night, MP, worthiness, difficulty, Charge or Line of Fire rung) with no `src` caller, kept for its tests. Delete it or move its tests onto `attackEligibilityFrom` at the next touch. | PAID (`761e799`, Stage 15 audit fix Q7: `canAttackHex` and `checkAttackMpCost` deleted; their cases moved onto `attackEligibilityFrom` (Ladder fixture) and `computeAttackMpCostPreview`) |
| S15-A3 | part A decision 9 (T5) | `engine/src/rules/combat_eligibility.cpp` (melee rung 8), `engine/src/shell/screens/battle_screen_attack.cpp` | The port evaluates rung 8 (supply − Charge) inside `planAttack` before the `0x70` confirm; the original asks `0x70` inside rung 6 and only then evaluates rung 8. Edge case: an armed paid Charge at supply 1 — the original shows the confirm then string 44, the port shows string 44 only. Since #153 the flag follows: the original's No is code 5 and disarms, its Yes is code 6 and keeps; the port keeps it on every click, so the icon is the player's only way out. | WATCH |
| S15-B1 | part B close-out inputs | `engine/src/rules/retreat.cpp` (`chooseAttackerRelocation`) | `00498990` step 3 returning −1: the original fails the `004dca30` re-check, calls the `combatrl.c` 0xc35 assert (`498af8` → `004842c0`) and reaches `00497550` with hex −1 (`498b11`); the port keeps the attacker on its hex with outcome code 2. Revisit only with an oracle capture of a stacked ranged attacker whose every exit is closed. | WATCH (note-only) |
| S15-B2 | part B close-out inputs | `engine/src/rules/retreat.cpp` (`retreatFacingDirection`) | When no `004337d0` entry neighbours the origin the original asserts and indexes its row tables with d = 6; the port uses d = 0. Never observed in the Q5 sweeps (212,800 interior and 113,120 all-on-map pairs). | WATCH (note-only) |
| S15-B3 | part B decision 15 (ruled); narrowed in Stage 17 (#50) and Stage 18 (#73) | `engine/src/rules/retreat.cpp`, `engine/src/rules/combat.cpp` (`resolveFireExchange`) | Stage 17 split the ranged and short defender loop: all forward fire now precedes every morale check. Still open: each defender's 00498be0 resolution (collapse, retreat or removal) runs beside its own check, where the original runs every check and the attacker's check first; the port's return round (no counterpart in `0048e740`, Q16) runs after the defender morale loop, so a routed defender still in reach fires back in formation 0 and a trapped (removed) defender fires none. Stage 18 (#73) moved the attacker's terrain pair before the −1, as in both wrappers. Stage 43 (#210): a routed defender's `00497760` zeroes its supply before that return round, so a routed defender still in reach fires back with 0 supply and its shot is zeroed (`firePowerCore`'s forward-formula supply gate, `combat.cpp` ~:205). Stage 44 (#45): a routed defender now flees (`00497760`'s flight, up to 2/3 of its full MP) before that return round, so it fires back only if it is still within its own reach of the attacker; one removed at its flee target (DEVIATION #224) fires none. Accepted deviation; revisit with any further reordering of the morale loop. | WATCH |
| S15-B4 | part B decision 8 | `engine/src/rules/retreat.cpp` (`relocateBrokenAttacker`) | On a withdrawal (`498b21`) the port applies string 29 and supply −min(2, s) but not `00403650(attacker, hex, 2)` or the `00494750(attacker, removed, 1, 0, 1)` pool update (neither walked). The same two callees are skipped on the defender side: `00498be0`'s found branch calls `00494750(unit, removed, 1, 0, 0)` (`498f0d`, unless `0x4f9ef8`) and `00403650(unit, defenderHex, 2)` (`498f61`); the port applies that branch's supply −2 but neither call (Stage 15 audit fix M1). | PAID (Stage 43, #210: both `00494750` calls credit the amount taken through `captureSupply`; `00403650` is the clip, presentation only) |
| S15-B5 | part B drafting decision 4 | `engine/src/rules/orders.cpp` (`sweepRoutedUnitsForRally`, `:716`) | The half-start forced rout reuses `resolveRetreatOrDestroy` as a stand-in for the unported `00497760`; with away = own hex the mode-0 search uses d = 0. The excluded hex is also the unit's own hex, so a loop back to it is skipped and the sweep never ends trapped by the own-hex rule (only by an empty search). It does not run `00498be0`'s found-branch effects (supply, morale refresh, dug-in, formation rule): those are `00498be0`'s, and the sweep's counterpart is `00497760`. Replace when `00497760` is ported (new issue drafted at the close-out). Stage 42: the stand-in's trapped arm now credits `497c21`'s captured weapon cost (`captureWeaponCost`, mode 2); `497829`'s flee-state delete (cost × men/8) waits on #45. Stage 43: that arm also credits `497c21`'s captured supply (`captureSupply`). | PAID (Stage 44, #45: the sweep runs the `00497760` port, `executeRoutFlight`; the stand-in `resolveRetreatOrDestroy` is retired) |
| S15-B6 | T6 quality review | `engine/src/rules/retreat.cpp` (`searchMode0`) | Retreat search cost: no visited set, up to ~5^11 frames for a two-unit origin inside an exit-less blob of lone friends (-O0: 12.6 s at radius 5). | PAID (`23b68ad`, Stage 15 T6: exact per-call memo keyed on (origin, away, budget); radius 5 now 0.010 s; a 300-board equivalence test against a memo-free reference) |
| S15-B7 | T6/T7 quality reviews | `engine/src/rules/combat.h` (retreat declarations) | The retreat declarations stay in `combat.h` (T7 added four declarations and `AttackerRelocation`). Split `rules/retreat.h` out at the next public retreat addition or when the morale enums move. | WATCH |
| S15-B8 | T6 quality review | `engine/src/rules/battle_state.h`, `retreat.cpp`, `orders.cpp` | Bare `outcomeCode` literals 0/2/5. | PAID (`95cc8e6`, Stage 15 T7: `kOutcomeActive`/`kOutcomeRouted`/`kOutcomeRemoved`; tests pin raw values) |
| S15-B9 | T7 quality review | `engine/src/rules/retreat.cpp`, `combat.h` (`resolveRetreatOrDestroy`), `engine/src/rules/orders.cpp` | `resolveRetreatOrDestroy`'s `outcome` parameter is only a stand-fast guard; drop it when `sweepRoutedUnitsForRally` is next touched. | PAID (moot, Stage 44: `resolveRetreatOrDestroy` is retired; the sweep runs `executeRoutFlight`) |
| S15-B10 | T7 quality review | `engine/src/rules/ai_planner.cpp` (`:578-579`, `:597`, `:667`, `:671`, `:799`, `:803`), `engine/src/shell`, tests | Hand-rolled hex ids (`id / 100`, `id % 100`, `col * 100 + row`) remain; use `hexColRow`/`hexIdOf` at the next touch of each site. | WATCH |
| S15-B11 | T7 quality review | `engine/src/shell/screens/battle_screen.cpp` (`:944-946`) and two tests | Strings 31/33 are function-local literals; hoist them to `rules/presentation.h` beside `kDefenderRetreatedText` and trim the notice narration above them at the next touch. | PAID (Stage 34 Task 1: `kTrappedSurrenderedText`/`kTrappedDesertedText` in `rules/presentation.h`, the narration trimmed, both tests use them) |
| S15-B12 | T7 quality review | `engine/src/rules/retreat.cpp` (`relocateBrokenAttacker`) | `attackedFromDir` cleared for a stay-put attacker, unpinned. | PAID (`823c33e`, Stage 15 T7 fix: cleared only for a routed attacker, as the stand-in for `00497760` `497d71`; a withdrawing attacker keeps it; test pins both); Stage 44, #45: the clear is now `00497760`'s own `004946c0` (`497d71`) in `executeRoutFlight`, not `relocateBrokenAttacker`'s) |
| S15-B13 | T7 quality review | `engine/src/shell/screens/ai_turn_driver.cpp` (and other `combat.h` includers) | Files that include `combat.h` only for what `rules/combat_basics.h` now holds; switch the include at the next touch. | WATCH |
| S15-B14 | T7 spec review (decision 16 superseded) | `engine/src/rules/combat.cpp` (`resolveFireExchange`, flat attack cost) | The original charges the attacker's flat −1 after all forward fire and before every morale check (Stage 16 T1 Q11); the port charged it after them. Stage 17 moved it: the supply-1 rows of the T7 supply-order test now pin the attacker's and a defender's checks reading post-cost supply and the forward fire reading pre-cost supply. | PAID (Stage 17, #50) |
| S15-B15 | T7 quality re-check | `engine/tests/combat_morale_test.cpp` (lone-attacker rout case) | Fold the case onto the `RangedDuel` fixture at the next touch. | WATCH |
| S15-B16 | Stage 15 audit fix M1; narrowed by the final-round B16 port | `engine/src/rules/retreat.cpp` (`rollFoundBranchStats`) | `00498be0`'s found-branch rolls `004671a0(unit, 0, 5)` / `00467340(unit, 0, 5)` (`498f6d`, `498f79`) are ported through `rollStatDamage` with `statDamageSuccessProbability(..., mode 1, hqNearInLine = commandingHqNearInLine, ...)`. The difficulty-2 +15 term (`466bf6..466c58`) is PAID (#56, Stage 23: `commandingHqNearInLine`). Draw position: the port takes these draws in its ranged morale loop (after all forward fire since Stage 17), so they still precede the stat rolls of the port's return round, which has no counterpart in `0048e740` (S15-B3); a found retreat therefore shifts those later rolls (HARDEE1 grind i=3: the attacker's stat8 60 → 59). The draw order goes with S15-B3. | WATCH |
| S15-B17 | Stage 15 audit fix S6 | `engine/src/rules/retreat.cpp` (`expandMode0`, fallback roots) | The `originalHexOnMap` test on a fallback root is a port addition (`48a7a6..48a7f4` tests occupancy and side only; `00474650` bounds the probe to the full grid): the port's movement can leave a unit where `0045e900` would refuse. Drop it when the port's movement applies `00475620` (new-issue candidate at the close-out). | WATCH |
| S15-C1 | part C decision 5 | `engine/src/rules/leader_replacement.cpp` (`referencedLeaders`) | Units dropped at load (off-board) do not count as referencing a leader; `00408b70` counts every `.UDT` row. Bound: such a unit's leader is also its org's commander (15,982/15,982), so a difference needs that leader promoted by tier 2 and then replaced again. Units removed in play (outcome 5) are dropped faithfully (`45be2e7`). Revisit if an oracle shows a tier-5 pick of such a leader. | WATCH |
| S15-C2 | part C decision 6 | `engine/src/rules/leader_replacement.cpp` (`rollLeaderCasualty`) | The 41..60 Yes/No (`0x67`) is not asked; both seats take the AI's Yes (`+0x90` set). Revisit with a mid-attack modal owner (new issue drafted). | WATCH |
| S15-C3 | part C decision 6 | `engine/src/rules/leader_replacement.cpp`, `engine/src/rules/battle_state.h` | `.LDR` f15 / `+0x94` (written by `00462cf0`) is not modelled: no reader in the chain. | PAID (Stage 40 B1: `LeaderState::woundedThisBattle`, set in all three `00462cf0` bands; the interlude reads it) |
| S15-C4 | part C decision 13 (amended by the T9 fix round) | `engine/src/rules/leader_replacement.cpp` (`replaceOrgLeader`) | The original's tier-2 refill recursion (`462ec8..462edd`) has no bound. The port counts refills and throws `std::logic_error` past `orgs.size()` (a port guard; only a corrupt or hand-edited save can cycle; shipped data cannot, F4). See S15-D18 for the restore side. | WATCH |
| S15-C5 | part C decision 7 | `engine/src/rules/leader_replacement.cpp` (mint), `engine/src/shell/screens/battle_hud.cpp` (`:885-889`, `:1032-1034`) | Minted leaders: the portrait draw (`463084..463098`) is consumed and discarded and no name is generated; the HUD draws no name or portrait for a leader past the `.LDR` rows. | WATCH **Stage 40 B1:** the name is built (`OrgState::mintNameSuffix`, `LeaderState::name`; the interlude report prints it). **Stage 40 fix round:** the portrait draw is kept (`LeaderState::portraitGfxId`) and the fold carries it, so a carried mint's portrait draws in his next battle. The fresh mint's in-battle HUD remains (#203). |
| S15-C6 | part C decision 8 | `engine/src/gamedata/branch_rank.cpp` (`indexOfId`), `engine/src/rules/battle_state.cpp` | BRANCH row and band rank-index resolution is first-match; `004a11e0` takes the last match with no default (an unresolved id reads row 0 / index 0 there, empty bands and rank 99999 here). The leader `+0x64` rank index is first-match in the original too (`408eb2..408ec7`). Ids are unique as shipped. | WATCH (note-only) |
| S15-D2 | T8 quality review | `engine/src/assets/ini.cpp` (`:50-54`), `engine/src/shell/save_file.cpp` | `IniDoc::section` is a linear scan, so save parsing is O(sections²). Index once in `parseNumberedSections` at the next save-format touch. | WATCH |
| S15-D3 | T8 quality review | `engine/src/battle/map_renderer.cpp` (`:26`, `:645`) | Reads `.UDT` f22 from `raw` beside the typed `UnitRecord::attachedOrgId`; fold with S7-6 (`drawOccupant`). | WATCH **Stage 15 audit round:** the S7-6 fold (`e3e6ef4`) landed without this: the typed `attachedOrgId` and the `raw` read can differ for hand-built fixtures that set one and not the other, which was not checked. Still WATCH. |
| S15-D4 | T8 quality review | `engine/src/battle/map_renderer.cpp:17-20`, `engine/src/gamedata/terrfx.cpp:117`, `engine/src/shell/screens/battle_hud.cpp:1139`, `engine/src/gamedata/game_set.cpp:135` | Older per-file 99999 constants → `roster.h` `kNoneId` where the sentinel is the "no id" value. The two true no-id sites were folded (`map_renderer.cpp` `kNoOrg`, `ai_planner.cpp` `kNoAncestor`); the rest are different sentinels and are split into S15-D20 (`.MHX` overlay) and S15-D21 (off-board hex). | PAID (`0c440f4`; remainder split into S15-D20, S15-D21) |
| S15-D5 | T8 quality review | `engine/src/gamedata/roster.h` (`OrgRecord::parentOrgId`) | `.ORG` f3 is read as a unit-type id under a parent-org name. | PAID (accessor `7886691`; field renamed `OrgRecord::unitTypeId` and the accessor and superseded comment deleted, `0c440f4`) |
| S15-D6 | T8 quality review | `engine/src/shell/battle_restore.cpp` | Old-save detection by `orgs.empty()`. | PAID (`7ac8a4c`, Stage 15 T9c: seeding iff version 1 and no org table; residual S15-D14) |
| S15-D7 | T8 quality review | `engine/src/shell/save_file.cpp` (`writeOrg`/`parseOrg`), `battle_restore.cpp` | Static org facts are serialised and then required to equal the scenario; at the next save-format touch save only `commanderidx`/`poolidx` and stop serialising `id=` for authored leader rows. | WATCH |
| S15-D8 | T8 quality review | `engine/tests/battle_screen_test.cpp` ("HUMAN end-turn path"), `engine/src/shell/screens/battle_screen.h:76` | The case took the `std::random_device` default seed and flaked. Seed fixed (`40b4932`); the wider cure — remove the `random_device` default arguments (`battle_screen.h:76-77`; `battle_handoff.cpp` passes explicitly) — stays a WATCH. 220 `BattleScreen` constructions in tests, most on those defaults; `variantRng_` (`battle_screen.cpp:101`) is always `random_device`. No flake in 40 Release loops (quality audit). | PAID for the flake (`40b4932`); WATCH for the default arguments |
| S15-D9 | T8 quality review | Stage 15 additions in `engine/src` and `engine/tests` | Source comments citing evidence paths, plan sections, task ids or the "Stage 15 T1 pins" heading. Scope: Stage 15 additions only; pointers to `re/notes` sections by topic or Q-number stay. Pre-Stage-15 "fix round"/task-tag narration in older files is not in scope. | PAID (`40b4932`, `4234033`, `6bda820`) |
| S15-D10 | T8 quality review | `engine/src/gamedata/game_set.cpp`, `engine/src/rules/battle_state.cpp` | Two leader id→row indices. | PAID (`6c65a2b` one last-match `Roster` map; `a2acc7b` one record-index builder with a first/last-wins switch) |
| S15-D11 | T8 quality review | `engine/src/shell/battle_restore.cpp` (`withSavedMutables(LeaderState)`) | u6/u7/u8 treated as mutable on restore. | PAID (`7ac8a4c`, Stage 15 T9c; a corruption pins it) |
| S15-D12 | T9 quality review | `engine/src/rules/battle_state.h` (`LeaderState::id`), chain tests | `LeaderState::id` defaults to `kNoneId`, so hand-built leaders share one id (affects the referenced flag, the last-row install and the mint counter). Build chain fixtures from `LeaderRecord`s with distinct ids. | WATCH |
| S15-D14 | T9 quality review | `engine/src/shell/battle_restore.cpp` | A version-1 save of a scenario with no `.ORG` rows has its health re-based twice (no shipped scenario lacks `.ORG` rows). | WATCH (note-only) |
| S15-D15 | T9 quality review | `docs/formats/sav.md`, `engine/src/shell/battle_restore.cpp` | A pre-Stage-15 save holding a Stage 11 minted leader is rejected ("save without an org table cannot hold minted leaders"); documented in `sav.md` (`40b4932`). | WATCH (documented) |
| S15-D16 | T9 quality re-check | `engine/tests/charge_test.cpp` | Derivation comments omitted the leaderless +0.004 term. | PAID (`40b4932`) |
| S15-D17 | T9 quality re-check | `engine/tests/combat_harness_test.cpp` (`:380-388`), `engine/tests/leader_replacement_test.cpp:35`, `:52-88`, `engine/tests/battle_state_test.cpp:341`, `engine/tests/save_file_test.cpp:80`, `engine/tests/spread_fixture_text.h` | Three "unit types with a Branch column" tables (`battle_state_test.cpp:341`, `leader_replacement_test.cpp:35`, `save_file_test.cpp:80`); `leaderRec`/`orgRec`/`unitRec` are file-local to `leader_replacement_test.cpp:52-88`, while `battle_state_test.cpp` (10 records), `save_file_test.cpp` (4) and `combat_harness_test.cpp:380-388` build the same records by hand. Hoist the three builders and one table into `spread_fixture_text.h` at the next touch of any. | WATCH |
| S15-D18 | T9 quality re-check (coordinator decision: WATCH only) | `engine/src/rules/leader_replacement.cpp`, `engine/src/shell/battle_restore.cpp` | The refill-cycle guard throws during play; restore does not detect a cycle. When the guard throws, the casualty's health, loss counts and earlier attack effects are already applied. The throw is the defined failure for a corrupt save. | WATCH |
| S15-D19 | T9 spec re-check | `engine/src/rules/leader_replacement.cpp` (`orgHasUnit`, `removedFromRoster`) | `0046c670` has 18 callers. Mapped: the seven wrapper sites that delete a defender with outcome 5 (`48b7e4`, `48c3dd`, `48d185`, `48dd9b`, `48e634`, `48f622`, `48f6b7`). Unreachable until the melee attacker rout is ported: the four melee attacker-slot sites (`48b859`→`48b869`, `48c452`→`48c462`, `48d1fa`→`48d20a`, `48de10`→`48de20`). Mapped in Stage 44 (#45): `00497832` (`00497760`'s early delete; immediate at half start, at the attack's tail inside an attack, DEVIATION #224) and `00497fd5` (`00497f60` after a no-path removal), both as outcome 5 through `removedFromRoster` (`rules/rout_flight.cpp`, `rules/orders.cpp`). Unmapped: `0044d075` (the 'E' command handler `0044cfa0`), `0046bca2`, `0046c5ba`, `004bc5f5`, `004dc089` (unread). Also: an org also named by an f22 attachment or a dropped unit (3 orgs) keeps a unit in the original; an org whose only unit is a kept unit's f22 attachment (3,148 orgs) keeps one in the port and loses it in the original. Men-0 units staying counted is faithful (`00462a60`). New issue drafted. | WATCH |
| S15-D20 | Stage 15 quality audit Q9 | `engine/src/battle/map_renderer.cpp:17` (`kNoOverlay`), `engine/src/gamedata/terrfx.cpp:117`, `engine/src/shell/screens/battle_hud.cpp:1131` (`kNoOverlayId`) | The `.MHX` list3 overlay sentinel (99999) has three homes; one constant in `gamedata/map.h` at the next touch of any. | PAID (`ae635ac`, Stage 21: `kNoOverlayId` in `gamedata/map.h`; row found stale at Stage 35) |
| S15-D21 | Stage 15 quality audit Q9 | `engine/src/gamedata/game_set.cpp:135`, `engine/src/rules/battle_state.cpp:13` (`kOffBoard`), literals at `engine/src/shell/save_file.cpp:346`, `engine/src/shell/battle_restore.cpp:133`, `:139`, `engine/src/rules/combat.cpp:783` | The off-board hex sentinel (`.UDT` f12 99999) has two constants and four literals; one named constant at the next touch of any. | WATCH (**Stage 28:** re-checked, still WATCH.) |
| S15-D36 | Stage 15 final quality re-check | `engine/src/rules/combat.cpp:97`, `engine/src/rules/orders.cpp:252`, `engine/src/rules/retreat.cpp:211` | `kFormulaSeverityCap = 0.5` (`004ea268`) has three local definitions; one shared constant (e.g. in `combat_basics.h`) at the next touch of any. | PAID (Stage 37: one `kFormulaSeverityCap` in `combat_basics.h`; the three local definitions removed) |
| S15-D22 | Stage 15 quality audit Q11 | `engine/src/rules/leader_replacement.cpp:30` (`validSide`), `engine/src/rules/battle_state.cpp:83`, `engine/src/shell/save_file.cpp:323` | Side validity (`side == 0 \|\| side == 1`) has three homes; one predicate in `battle_state.h` at the next touch of any. (The shell's per-side array guards in `battle_screen_input.h`, `battle_hud.h`, `battle_screen.h` and `combat_log.cpp` are the same test and can use it too.) | WATCH |
| S15-D23 | Stage 15 quality audit Q11 | `engine/src/rules/combat_eligibility.h:20` (`attackerIndexValid`), `engine/src/rules/leader_replacement.cpp:29` (`validUnit`), `engine/src/shell/battle_restore.cpp:173` (`unitIndex`), hand-written at `engine/src/rules/attack_plan.cpp:53` | Unit-index validity has four homes; one predicate in `battle_state.h` at the next touch of any. | WATCH |
| S15-D24 | Stage 15 quality audit Q11 | `engine/src/rules/retreat.cpp:95`, `engine/src/rules/movement.cpp:74`, `:181`, `engine/src/rules/movement_flow.cpp:103`, `engine/src/rules/orders.cpp:26` | The neighbour bounds test `nc < 0 \|\| nc >= xsize \|\| …` has five copies (`retreat.cpp:95` is the fifth); one `inMapBounds` in `movement.h` at the next touch of any. (The `ai_planner.cpp`/`ai_turn_driver.cpp` `nc < 0 \|\| nr < 0` filters are a weaker variant.) | PAID (Stage 37: `inMapBounds` in `movement.h`; the five copies in `movement.cpp` (2), `movement_flow.cpp`, `orders.cpp` and `retreat.cpp` call it) |
| S15-D25 | Stage 15 quality audit Q11 | `engine/src/rules/orders.h:572-581` (Charge texts), `engine/src/rules/presentation.h` (refusal texts) | Original refusal strings live in two headers: `orders.h:572-581` (`kCharge*Text`) and `presentation.h`, so `presentation.cpp` includes `orders.h` and `orders.cpp` includes `presentation.h`. Move all texts into `presentation.h` at the next touch of either. | WATCH |
| S15-D26 | Stage 15 quality audit Q13 | `engine/src/shell/battle_restore.cpp`, `engine/src/shell/save_file.cpp`, `docs/formats/sav.md` | The interim version-1-with-org-sections load path exists only for saves written between `e57de59` and `7ac8a4c` on this branch; delete it once Andy confirms no such save exists. | WATCH (owner decision) |
| S15-D28 | Stage 15 spec audit | `engine/src/rules/leader_replacement.cpp` (mint) | The mint's `+0x98 = 1` (`463072`) is not modelled (no reader found in the chain). | WATCH (note-only) |
| S15-D29 | Stage 15 spec audit | `engine/src/rules/leader_replacement.cpp` (`nextMintedLeaderId`), `engine/src/shell/battle_restore.cpp` | `0041de30`'s per-side counter lives for the whole process (raised only at load by `004d9920`); the port recomputes it from the state, which equals it for a fresh process. A reload after a mint, or the leader dialog `0041d130`, makes the original skip ids. | WATCH (note-only) |
| S15-D30 | Stage 15 spec audit | `engine/src/gamedata/roster.cpp:99` | `.LDR` f14 is loaded `== 1`; the loader's bytes test `!= 0` (`407284..40728f`). Equivalent on the corpus (f14 is 0 or 1 in every row). | WATCH (note-only) |
| S15-D31 | Stage 15 spec audit | `engine/src/shell/screens/battle_screen.cpp` (trapped notices) | The port shows the trapped-defender notice (string 31 or 33) for the primary defender only; the original picks per unit by side (`498d54..498d97`). | WATCH |
| S15-D32 | Stage 15 spec audit | `engine/src/rules/attack_plan.cpp:96` | The "Range > 1 is direct-only / melee is Range ≤ 1" predicate is written out at several sites beside `attackUsesRangedLadder`; use the one predicate at the next touch. | WATCH **Stage 47:** `battle_screen_attack.cpp`'s Charge decision now uses `attackUsesRangedLadder`; `attack_plan.cpp` remains. |
| S15-D33 | Stage 15 quality audit (layering note) | `engine/src/rules/combat.h` (includes) | `combat.h` includes three headers for one leaf type each: `presentation.h` (only `CombatOutcomeKind`), `indirect_fire.h` (only `IndirectShot`), `combat_eligibility.h` (only `AttackEligibilityOptions`/`ChargeIntent`). Move those types to a leaf header (e.g. `combat_basics.h`) when any of the three is next touched. | WATCH |
| S15-D34 | Stage 15 re-audit (quality) | `engine/src/rules/battle_state.h` (`removalsPendingThisAttack`), `engine/src/rules/retreat.cpp` (`WrapperPath`, `resolveRetreatOrDestroy`), `engine/src/rules/leader_replacement.cpp` (`removedFromRoster`), `engine/src/shell/save_file.cpp` (`validateSaveState`) | The units trapped by the current attack live in a transient member of the saved state struct (with a save guard and its test); the found-branch inputs travel as a nullable `const WrapperPath*` used as a flag; `removedFromRoster` matches a pending unit by address. Move the list into the resolve call's own context (a span passed through `rollLeaderCasualty` to the chain), which deletes the member, the guard and the test, and pass the wrapper inputs explicitly. Trigger: the next touch of the chain's signatures or of `resolveMoraleOutcome`. Stage 44: `WrapperPath` and `resolveRetreatOrDestroy` are retired and the found branch's `rolls` is now a `const StatRollInputs&`, so only the pending-removals half remains (`removalsPendingThisAttack` now also holds `00497760`'s in-attack early deletes, #224). | WATCH |
| S15-D35 | Stage 15 re-audit (spec) | `engine/src/shell/battle_restore.cpp` (`seedMissingLeaderChain`) | Seeding a pre-Stage-15 save empties every pool slot that names a promoted leader (the original's `004637e0` clears only the slot in the leader's last naming org), and leaves the seeded org commander as the scenario's, i.e. the replaced leader (the original's `00463600` writes the new one at `463630`). Both are bounded by the old port's own state, which records only the unit's leader. | WATCH (note-only) |
| S15-Q4 | T5 quality review | `engine/src/shell/screens/battle_screen_input.h` (`eligibilityOptionsForRules`, `nightForRules`) | The options builder runs four times per human attack click and `nightForRules` recomputes the TURNTIME row each time; no cache. Revisit if attack input shows up in profiles. | WATCH |
| S36-1 | Stage 36 lane review | `engine/src/battle/battle_model.h` (`BattleModel::night`), `engine/src/shell/screens/battle_hud.cpp` (`nightNow`), `engine/src/shell/screens/battle_screen_input.h` (`nightForRules`) | Three readers of one fact, the live turn's TURNTIME night flag: the art flag BattleScreen keeps, the HUD's per-turn cache, and the rules' re-read. Fold the HUD and the rules onto `BattleModel::night` once the HUD and rules fixtures set `model.night` (today they build models without a BattleScreen, so the flag is unset there). | WATCH |
| S15-Q5 | T5 quality review | `engine/src/shell/screens/battle_hud.cpp`, `engine/src/rules/fire_estimate.cpp`, `engine/src/battle/map_renderer.cpp`, `engine/src/rules/leader_replacement.cpp:333` (spells out `organizationStrength(stat7, stat8, men)`, the body of `effectiveStrength`) | Copies of the `effectiveStrength` computation outside `combat.cpp`; fold onto the one function at the next touch of any. Natural home for `effectiveStrength`: `combat_basics.h`. | WATCH **Stage 34:** `battle_hud.cpp` `displayedStrength` now calls `effectiveStrength`; `fire_estimate.cpp`, `map_renderer.cpp` and `leader_replacement.cpp` remain. **Stage 36:** `effectiveStrength` moved to `combat_basics.h`; `map_renderer.cpp`'s strength tier calls it. `fire_estimate.cpp` and `leader_replacement.cpp` remain. |
| S15-Q6 | T5 quality review | `engine/src/shell/screens/battle_screen_input.h` (`PendingIndirectFire`, `PendingChargeAttack`, `PendingFlankConfirm`) | Pending-consent structs → one `ConsentSnapshot`; `candidate()` recomputes previews. T5 added the third struct (`PendingFlankConfirm`) and a third copy of the staleness check (`battle_screen_attack.cpp:347-350`), so the trigger is the next touch of any of the three (a fourth, `PendingStackChoiceAttack`, has the same shape). | WATCH |
| S15-Q9 | T5 quality review | `engine/src/rules/combat.cpp` (`leaderInfluenceValue`) | The `0044aed0` [1,99] clamp was applied by hand at two of six read sites. | PAID (`2247fb5`, Stage 15 T9b: in the accessor; changes only leaderless units, none shipped) |
| S38-1 | Stage 38 lane A review | `engine/src/shell/save_file.cpp` (`[vp] vpowner=` parse) | `vpowner=` parses each entry with `find(':')` and silently overwrites a repeated hex, unlike the Stage 38 keys `hexvp=` / `meleevpcount=` (`splitOn` plus a duplicate reject). Fold it onto `splitOn` and the same reject at the next touch. | OPEN |
| S38-2 | Stage 38 lane A review | `engine/src/battle/map_renderer.cpp` (VP flag gate), `engine/src/rules/ai_planner.cpp` (`vpHexRatio`) | The flag gate looks the hex up twice (`map.hexes[idx]` for the supply test, then `vpPairAt`) and keeps a redundant `hex &&` now that `vpPairAt` returns {0,0} off the map; `vpHexRatio` calls `hexAt` and then `vpValueAt`, which looks the hex up again. Drop the duplicate lookups at the next touch. | OPEN |
| S38-3 | Stage 38 lane A review | `engine/src/gamedata/vp_rules.cpp` (`loadVpRules`), `engine/src/assets/ini.cpp` (`parseIni`) | A Civilwar.ini that exists but fails to parse (a line without `=`) gives all-zero VpRules silently; only the dev headers (`--grind-unit`, `--combat-log`) show it. Consider a one-line stderr note when the file exists but fails to parse, or a `lenient` flag on `parseIni` that skips such lines as `GetPrivateProfileStringA` does. | OPEN |
| S28-1 | Stage 28 lane review | `engine/src/shell/screens/battle_screen_input.cpp` (2), `battle_screen_attack.cpp` (2), `battle_screen.cpp` (1) | Five inline `RuleTables{unitTypes_, weapons_, model_.set.map, tileInfo_, terrFx_, transFx_}` aggregates in the shell; one `ruleTables()` accessor on `BattleScreenInput` at the next touch of any of them. | PAID (Stage 34: `BattleScreenInput::ruleTables()` / `liveRuleTables()`; every inline aggregate in the battle screen now uses them) |
| S30-1 | Stage 30 lane review | `engine/src/rules/ai_planner.cpp:229`, `org_chart.cpp:24`, `leader_replacement.cpp:65`, `:87`, `engine/src/shell/save_file.cpp:344`, `battle_restore.cpp:57`, `:78`, `:115`, `:152`, `:173` | Ten `for (const auto* units : {&s.units, &s.pendingReinforcements})` walks over every roster record; one `BattleState` roster-record walker (a `forEachRosterRecord` or a range) at the next touch of any of them. | WATCH |
| S38-4 | Stage 38 lane B review | `engine/src/rules/movement.cpp` (`hexDistance`), `engine/src/rules/los.cpp` (`axialOf`, `axialDistance`, `colRowDistance`) | Two ports of hex distance: `hexDistance` (odd-q cube over col*100+row ids) and los.cpp's `axialOf`/`axialDistance`/`colRowDistance` (00434190/00434150/00434100, raw col/row so off-map row -1 line entries work). They agree on on-map cells. Fold into one hex-geometry home at the next touch of los.cpp or movement.cpp. | WATCH |
| S38-5 | Stage 38 lane C review | `engine/src/rules/board_exit.h` (`kBoardExitPromptFormat`), `engine/src/rules/presentation.h` | The board-exit prompt (string 406) sits in `board_exit.h`; `kFlankWarningText`, the sibling modal text, lives in `presentation.h`. Move it there at the next touch of either file. | WATCH |
| S38-6 | Stage 38 lane C review | `engine/src/shell/screens/battle_screen.cpp` (`update`, `onBoardExitModalDismissed`), `battle_screen.h` | The original asks modal 0x76 after the last step's relocation; the port opens it at once and lets the move animation walk under it (a special case at the `update()` modal gate). Opening it when `moveAnim_` ends needs order input (moves, undo, End Turn) gated while an exit is pending, since clicks are not blocked during a walk. Fold when move-animation input gating is next touched. | WATCH |
| S39-1 | Stage 39 lane B review | `engine/src/shell/screens/battle_screen.h` (`CampaignCalls`) | `record` and `takeResumeAtResult` were test seams for lane A's absent code; with `campaign_run` merged they only wrap `recordBattle` and a bool field. Collapse `CampaignCalls` to `advance` (tests assert on `ctx.campaign`'s history and flag instead) and drop `CampaignBattleResult`, which restates `recordBattle`'s arguments. Next touch of the battle-end code. | OPEN |
| S39-2 | Stage 39 lane C review | `engine/src/shell/screens/campaign_select_screen.cpp` (`drawInstructions`), `scenario_select_screen.cpp` | The instruction-panel loop is duplicated between the two select screens. Hoist it into `select_common` as `parchment::drawInstructions`. Next touch of either select screen. | OPEN |
| S39-3 | Stage 39 lane C review | `engine/src/shell/campaign_flow.cpp` (`routeCampaignAdvance`) | It writes `run.pendingChoices`, which `advanceCampaign` already set; the run should own the field as it owns `currentStem`. Removing it means rebuilding `campaign_flow_test`'s hand-made advance through `advanceCampaign`. | OPEN |


## Stage 13 close-out audit at `5fb36b8` (2026-09-30)

Only S10-3 and the input/attack portion of S11-4 are paid by this stage.
Measured with `wc -l`: movement.cpp 205, movement_cost.cpp 221,
movement_flow.cpp 328; battle_screen_input.cpp 395, battle_screen_attack.cpp 325;
battle_screen.cpp 2286, battle_hud.cpp 1175, combat.cpp 2780. Geometry/stack/ZOC,
pure terrain cost and movement flow remain coherent split boundaries. Input
selection/arming and attack orchestration are distinct owners. HUD rendering
versus input geometry is still a possible later seam; unchanged HUD and the
screen's modal/event/report dispatch do not require a new split here. Combat
still couples gates, firepower, morale/leader handling and exchange orchestration;
its smaller final size does not discharge that watch.

The complete `ae046b1..5fb36b8` diff and changed hunks were checked, not merely
file-name matches. S7-6's roster joins are untouched: battle_screen.cpp changes
only a Charge-modal comment, and AI/HUD temporary mutation sites were restored.
No shared accessor fold is paid. The BattleScreen owner header is unchanged,
so S7-2/S7-9/S9-5 do not fire; no new modal or save field triggers S10-5/S9-2.
S10-2 still has two class-resolution homes; S8-7 has no third ratio consumer;
S11-1 adds no trailing calcAttackNumber parameter. Orders changes only formation
preview/toggle: no third roll ladder (S11-2), and planCharge is untouched, so
S11-3 remains due at its next touch. All other open rows' files/sites are
untouched. S7-15, S8-1 and S8-6/S8-13 remain already paid in Stage 12.

Task 8 additionally updates only an ai_turn_driver.cpp explanatory comment
under explicit coordinator authorization; no ledger row names that file,
no executable token changes, and no new fold is triggered. Its caller path
now names planAttack and battle_screen_attack.cpp. The owner header's comment
that Yes commits the accepted plan remains true after successful revalidation;
no owner-header touch was needed. Whole-stage final audits remain pending at
this documentation checkpoint. Audit artifacts:
`/private/tmp/cwg2-stage13-t8-evidence/INDEX.md`.

## Stage 14 close-out audit at `f70410b` (2026-10-01)

Scope: the complete `c8d0482..f70410b` diff (61 files; 27 under
`engine/src`, 26 test/CMake files), audited hunk by hunk, not just by file
name. Measured with `wc -l`: combat.cpp 2880, combat.h 1625,
battle_screen.cpp 2322, battle_screen.h 1014, battle_screen_test_api.h 167,
battle_screen_input.cpp 423, battle_screen_input.h 594,
battle_screen_attack.cpp 405, battle_hud.cpp 1175, movement_cost.cpp 272,
ai_planner.cpp 1149, los.cpp 193, indirect_fire.cpp 54.

Dispositions:
- **S7-9 PAID (`7b03096`).** The test seams moved to `BattleScreenTestApi`,
  and T7's four new seams were added there.
- **S7-2** is unchanged: `endgameSmkName` is still at `battle_screen.h:140`
  and its region was not touched.
- **S9-5:** the comment half is done (`449e0ce`, `battle_screen.h:75`). The
  `corpus_battle_test` `hexOrders` half is still open (that file is
  unchanged).
- **S10-5:** the standing rule is satisfied. `ModalKind::kIndirectFire` goes
  through the fold (`closeModal`, `renderOpenModal`, the `handleEvent`
  switch and `openConfirmModal`; the switches have no default case, so
  `-Wswitch` enforces them), and it has a pixel render test.
- **S11-4:** re-measured in the row above. Three watches remain
  (battle_screen.cpp, battle_hud.cpp, combat.cpp). The new pure logic went
  into new owners (`los.cpp`, `indirect_fire.cpp`). S14-3 names a candidate
  combat seam.
- **S10-2:** still two class-resolution homes. `retreatAdmits` reuses
  `resolveUnitClass`; the indirect code reuses `unitClassOf`/`weaponIntCol`
  and `weaponIsIndirect`.
- **S8-7:** still exactly two `wellSupported` sites; no third ratio caller.
- **S11-1:** `calcAttackNumber` keeps no new tail parameter. The posture was
  applied to `finalizeAttack`, now `(unitIdx, toHexId, AttackOptions)` at
  `2fede07`. S7-15 stays PAID: T6 added one `FirePowerContext` field
  (`indirectFireMultiplier`), which is the fold's purpose.
- **S7-6:** none of its sites was touched. The `ai_planner.cpp` hunks are at
  :140 (`isNavalClass`), :664-677, :700-757; `groupKey` (:52-55) is not
  among them. `map_renderer.cpp` changed only at the `renderUnits` shade
  site (:405, :467-475); `drawOccupant` did not change. `battle_screen.cpp`
  has no hunk at the arrival message. `battle_state.cpp`, `combat_log.cpp`,
  `battle_hud.cpp`, `battle_restore.cpp` and `attack_grind.cpp` are
  unchanged.
- **S7-22:** no fourth nearest-enemy loop. T5 edits the existing `00437f10`
  richness loop.
- **S9-2:** no save field. Line of Fire stays in `prefs.ini`; the RNG state
  was already saved.
- **S11-3/S11-2:** `orders.cpp` is unchanged.
- **S9-4:** `main.cpp` was touched by `beb66bf` (the S7-13 fold), but the
  `--load-save` block is unchanged, so S9-4's trigger did not fire.
- **S8-5:** `main.cpp` changed only in `beb66bf` (the S7-13 fold);
  `runScreenshotMode`'s parameters did not change, so S8-5's trigger did
  not fire.
- **S9-6:** the `orders_test.cpp` hunks are terrain-word and `ScriptedRng`
  fixtures only; no new cap-binding leader.
- **S7-3/S7-4:** only a comment in `music_player.h` changed (it now names
  `BattleScreenTestApi`). The `play()` bodies and `chunkSpan` are
  untouched, so neither row's trigger fired.
- **S7-13 — triggered by touch, not folded (flagged).** Its trigger includes
  "on next touch of either file", and `menu_flow_e2e_test.cpp` was touched
  twice:
  - T2B added one `h.u2 = 1;` fixture line;
  - T7 mechanically rewrote two calls to
    `BattleScreenTestApi::hasAiDriverForTest`.

  Neither touch changed the handoff logic or `makeScreen()`. Both task
  reviews recorded S7-13 as untouched, which is inaccurate. The row stays
  WATCH, and this audit records the miss. The decision is Andy's: fold
  `makeScreen()`'s handoff mirror in a follow-up, or narrow the trigger to
  handoff-logic changes.
  - **Follow-up: folded, PAID (`beb66bf`, Stage 14 T8b).** Andy's
    standing fold-at-next-touch directive applied. The handoff moved to
    `cwg2::makePendingBattleScreen` (`shell/screens/battle_handoff.{h,cpp}`,
    in `cwg2_shell`). main.cpp and `makeScreen()` both call it; the
    fallbacks stay local (main.cpp's private `BlankScreen` vs the test's
    `nullptr`). Behavior-neutral: 1357/1357 serial and parallel, corpus
    green, HARDEE1/MALVER2 grinds byte-identical to `9b31146`. Mutation
    (Battle case builds a BriefingScreen) failed both menu-walk tests.

Layering: `los.h` and `indirect_fire.h` include only gamedata,
`battle_state.h` and `rng.h`. Their `.cpp` files include `combat.h`, and
`combat.h` includes `indirect_fire.h` only. New rows: S14-1..S14-7 (S14-6/S14-7 from the whole-stage quality audit; table
above).

T8 also edits two directly stale source comments, both in `combat.h` and
comment-only:
- The `findRetreatHex` header (~:1195-1209) had a stale tie-break "OPEN
  item" and a plain-order claim. It now states the away-sorted search and
  the unported original recursion.
- The `historyTerm` citation (~:780-794) claimed all `historyStat` writers
  were ported. It now names the unported `00467c80`→`00467a60` writer.

No ledger row names either site. S11-1's `calcAttackNumber` declaration is
untouched. Audit artifacts:
`/private/tmp/cwg2-stage14-t8-evidence/INDEX.md`. The whole-stage spec and
quality audits are still pending at this documentation checkpoint.

## Stage 15 close-out audit at `4234033` (2026-11-20)

Scope: the complete `51635ef..4234033` diff (101 files), audited hunk by hunk for every row whose
files it touches. File-list check (`re/export/stage15-evidence/closeout/stage-files.txt` against
`ledger-files.txt`, brace paths expanded by hand): 26 literal intersections plus
`attack_plan.{h,cpp}`, `combat.{h,cpp}`, `save_file.{h,cpp}`, `battle_screen.{h,cpp}`. Measured with
`wc -l` (`51635ef` in brackets): combat.cpp 2265 (2880), combat.h 1399 (1629),
combat_eligibility.cpp 260 / .h 168 (new), retreat.cpp 319 (new), leader_replacement.cpp 359 /
.h 48 (new), combat_basics.h 37 (new), battle_state.cpp 261 (232), save_file.cpp 596 (521),
battle_restore.cpp 182 (93), battle_screen.cpp 2314 (2322), battle_screen.h 1018,
battle_screen_input.cpp 413 (423), battle_screen_input.h 620, battle_screen_attack.cpp 376 (405),
battle_hud.cpp 1175 (1175), attack_plan.cpp 150 (85), movement_cost.cpp 254 (272),
combat_morale_test.cpp 2521 (2433). `combat.cpp` and `combat.h` shrank net over the stage.

Dispositions (rows whose files the diff touches, then rows checked and untouched):

| Row | Disposition | Evidence |
|---|---|---|
| S14-3 | PAID `4745e85` | ladder split into `combat_eligibility.{h,cpp}` |
| S14-2 | PAID `4745e85` | `AttackEligibilityOptions`; AI callers via `eligibilityOptionsForRules` |
| S14-6 | PAID `95cc8e6` | `combat_basics.h`; `leader_replacement.cpp` includes it, not `combat.h` |
| S14-7 | PAID `95cc8e6` | public `hexColRow`/`hexIdOf` |
| S9-1 | PAID `e57de59` | six loops on the shared helpers |
| S10-2 | PAID `39a8023` | `resolveUnitClass` deleted, behaviour identical |
| S11-3 | PAID `7dcfd22` | `opponentIdx` hoisted in `planCharge` |
| S15-B6, B8, B12 | PAID `23b68ad`, `95cc8e6`, `823c33e` | memo; outcome constants; facing clear for kRout only |
| S15-D5, D6, D10, D11, Q9 | PAID `7886691`, `7ac8a4c`, `6c65a2b`+`a2acc7b`, `7ac8a4c`, `2247fb5` | see rows |
| S15-D8, D9, D16 | PAID `40b4932` (D9 also `4234033`) | seeded flaky case; process citations; charge derivations |
| S9-5 | CLOSED (`hexOrders` half obsolete) | no `hexOrders` in `corpus_battle_test.cpp` |
| S7-6 | OPEN — fired by touch, not folded | `battle_restore.cpp` rewritten around the join (T8 F5 deferred); `battle_hud.cpp` comments only near `drawUnitPanel` |
| S15-D4 | WATCH — fired by touch at T9, not folded | `game_set.cpp`, `battle_hud.cpp` |
| S9-2 | WATCH (standing rule satisfied three times) | T8b, T9b, T9c, each with all six points |
| S10-5 | standing rule satisfied | `kFlankWarning` through the fold, render test |
| S11-4 | WATCH, re-measured | three watches remain; new owners listed |
| S9-3 | WATCH (note-only) | helper is the defaulted `operator==` |
| S9-6 | WATCH | no new cap-binding leader |
| S11-1 | WATCH | no new `calcAttackNumber` tail |
| S11-2 | WATCH | no third roll ladder |
| S8-7 | WATCH | still two `wellSupported` sites (`retreatCheck`, `predictBreakOutcome`) |
| S14-1 | WATCH | no `moveCost`/`terrainEffectSum`/`AiMapContext` signature touch |
| S14-4 | FOLD at next touch | neither `countIndex` test case touched |
| S14-5 | WATCH (note-only) | `entryHeight` untouched |
| S7-2 | WATCH | `battle_screen.h` touched (ModalKind, flank decls); `endgameSmkName` untouched |
| S7-13, S8-1, S8-6/S8-13, S7-15, S7-9, S10-3 | already PAID | `menu_flow_e2e_test.cpp` gained BRANCH/RANK fixture writes only; `combat_dispatch_test.cpp` and `combat_morale_test.cpp` edits were census/fixture work |
| S7-22 | WATCH | `ai_planner.cpp` changed only an include comment and nothing near the three loops |
| S7-3, S7-4, S7-14, S8-5, S9-4 | untouched | `sfx_player.cpp`, `music_player.cpp`, `briefing_screen_test.cpp`, `main.cpp`, `load_save_screen.cpp` not in the diff |

New rows: S15-A1..A3, S15-B1..B15, S15-C1..C6, S15-D2..D19 (D1 and D13 were never assigned),
S15-Q4..Q7 and Q9 (Q1..Q3 appear in no task record; Q8 was dropped when T5 folded the two
difficulty fields, `65f90b1`). Ids follow the briefs; part C's S15-C ids are as the plan proposed,
with S15-C1 extended (removed units drop out faithfully) and S15-C4 rewritten for the port guard.

Files the diff touches that no plan part named, each traced to a ruled fold or review fix:
`movement.cpp`, `movement_flow.cpp`, `los.cpp`, `indirect_fire.cpp` (T7 hex-id and `combat_basics.h`
folds), `movement_cost.cpp` (`39a8023`), `ai_planner.cpp` (`5b33716` include comment),
`map_renderer.{h,cpp}`, `attack_grind.h`, `combat_firepower_test.cpp`, `shell_test_util.h`
(`c03eddb` T3 fixes), `terrfx.h`, `terrfx_test.cpp` (`57cd9e6` T2 fixes), `battle_hud_test.cpp`
(`7dcfd22` census), `combat_ratio_test.cpp`, `orders_test.cpp` (`2247fb5` clamp comments),
`rules_test_util.h` (`f4454e0`), `attrition_test.cpp` (census and clamp comments),
`corpus_battle_test.cpp` (census and `40b4932`), `spread_fixture_text.h` (`22139e4`), `CMakeLists.txt`
(new sources). Named in a plan but untouched: `rules/los.h`, `tests/corpus_util.h` (mentioned, not
listed for edits).

Layering: `leader_replacement.h` includes only `spread.h`, `battle_state.h` and `rng.h`, never
`combat.h`; `leader_replacement.cpp` includes `combat_basics.h` and `roster.h`; `combat.h`
includes `combat_basics.h`, `combat_eligibility.h` and `indirect_fire.h`, none of which includes
`combat.h`.

Owner-facing changes to earlier rulings (also in the PR body): the Stage 11 AI Charge
fall-through is removed (part A decision 8 / C3); Andy's Stage 14 ruling that `00464e50` applies to
indirect empty-hex targets only is superseded by the Stage 15 spec (part A C2; T4 flipped the
`indirect_fire_test.cpp` worthiness assertion).

The close-out docs commit also edits two directly stale source comments, comment-only: the
`findFirstPlayerUnit` header in `battle_screen.cpp` (`:145-152`, which called `DAT_004ec18c` a
scenario-editor-only setting; it is the scenario `level=` key) and a port-bound sentence above
`groupKey` in `ai_planner.cpp` (`:44-46`, the same key). Rows naming those files: S7-6 (no join
changed), S11-4 (battle_screen.cpp 2314 → 2302), S7-22 and S15-B10 (no loop or hex-id site
changed).

The whole-stage spec and quality audits and the final runs (plan part C Steps 6-8) are pending
at this documentation checkpoint.

### Re-stamp after the whole-stage audits (code at `6bda820`, 2026-11-20)

Both whole-stage audits (spec and quality, at `1f92c53`) returned APPROVED WITH FIXES; the fixes
landed as `c72f40c`, `f445a66`, `af71010` (Lane B: the `00498be0` found branch, units trapped by
the current attack kept on the leader chain) and `3b2f9a0`..`6bda820` (the rest). The stage diff
`51635ef..6bda820` is 109 files. Measured with `wc -l` (`51635ef` in brackets): combat.cpp 2266
(2880), combat.h 1401 (1629), combat_eligibility.cpp 230 / .h 152, retreat.cpp 356,
leader_replacement.cpp 366, battle_state.cpp 266 (232), battle_state.h 250 (201),
save_file.cpp 598 (521), battle_restore.cpp 200 (93), battle_screen.cpp 2303 (2322),
battle_hud.cpp 1167 (1175), battle_screen_input.cpp 413 (423), battle_screen_attack.cpp 376
(405). 1469 tests.

Row changes in this round:
- **PAID:** S7-6 (`e3e6ef4`, `unitRecordOf` at all nine sites), S15-A2 (`761e799`, `canAttackHex`
  and `checkAttackMpCost` deleted), S15-D4 (`0c440f4`, the two no-id sites; remainder split into
  S15-D20/D21), S15-D5 (`0c440f4`, `OrgRecord::unitTypeId`).
- **Corrected:** S15-D19 (18 `0046c670` callers, 11 wrapper sites including four melee
  attacker-slot sites), S15-Q5 (`leader_replacement.cpp:333`), S15-Q6 (trigger), S15-Q7 (text),
  S15-D8 (220 constructions), S15-D17 (fixture hoist folded in), S15-D3 (S7-6 landed without it),
  S15-B14 (test location).
- **Lane B (Part 1 author):** S15-B3 and S15-B5 amended, S15-B4 extended to the defender side, new
  S15-B16 (found-branch stat rolls) and S15-B17 (on-map test on fallback roots).
- **New WATCH:** S15-D20..D33 (sentinels, validity helpers, neighbour bounds, refusal-text homes,
  the interim save path, Charge flag clearing, mint `+0x98`, the `0041de30` counter, f14 `== 1`,
  trapped notices, the Range predicate, `combat.h` leaf-type includes). Q7, Q11, Q12 and Q14 texts
  follow the quality audit's report, line numbers re-derived at `6bda820`.
- S8-5 and S9-4 (`main.cpp`): `main.cpp` changed only inside `runScreenshotMode`'s body (explicit
  headless Prefs, S4); no parameter added and the `--load-save` block untouched.
- `removalsPendingThisAttack` (transient, Part 1): never written; `validateSaveState` now refuses a
  state that carries an entry (`f767d35`); a save round trip compares equal.

### Final re-stamp (code at `2e53df7`, 2026-11-20)

The re-audit at `43be0ae` approved the quality fixes and asked for the found-branch stat rolls,
the end-to-end pending-removal case and two test gaps; they landed as `3a9056e`, `4e4b26d`,
`69847b6`, `9a92124`, `2e53df7` (evidence `re/export/stage15-evidence/t11/b16/`). The stage diff is
109 files (110 with the second save fixture, `dd1bfea`); 1473 tests at `2e53df7`, 1474 with that fixture. Sizes changed since the previous re-stamp: combat.h 1410, retreat.cpp 391
(combat.cpp 2266 and battle_screen.cpp 2303 unchanged). Row changes: S15-B16 narrowed to the
difficulty-2 +15 term and the rolls' draw position (Part 3 author) and linked to its issue draft;
S15-D9 status adds `6bda820`; new S15-D34 (the home of `removalsPendingThisAttack`, the
`WrapperPath*` flag, address matching) and S15-D35 (seeding's pool clearing and commander,
note-only). The rolls changed two grind artifacts against T9's reference (HARDEE1 stdout,
2VICKS5 log); `t11/b16/grinds` is the final reference set.

Closing nits (after both auditors approved `7714a0a`): the commit that adds this paragraph wraps
one 121-column line in `combat.cpp` and states the two save fixtures' provenance without a
git-ignored path (comment-only), and adds S15-D36; it is the stage's final code head. Grinds stay
31/31 identical to `t11/b16/grinds`; 1474 tests.

## Stage 16 deferred refactors (open; fold in at the next touch of the file)

- Fire terms (term1, term3, term5 helpers) live together in `rules/fire_estimate.{h,cpp}` or a new
  `rules/fire_terms.{h,cpp}`, not in `combat.cpp`. Next touch: T2d. **PAID** (`33fde2f` pure move to `rules/fire_terms.{h,cpp}`; term5 added there in `2acc89d`).
- ~~`difficulty` becomes a required parameter of `firePowerDeterministic` / `attackFirePowerTotal`
  and leaves `FirePowerContext`.~~ PAID (`26730e3`; the formula/scale-down split `014f88f`).
- ~~`AttackTestSeam` gets a mutable cursor or a role-keyed shape.~~ PAID (T3, `3e61c5d`): role-keyed
  lists, cursors in `AttackStepInputs::seamShots`.
- The retreat public API and the `resolveAttack` family take `RuleTables`. Retreat half PAID (T3c:
  `moraleCheck`, `resolveMoraleOutcome`, `resolveDefenderSlotOutcome`, the relocation pair); the
  `resolveAttack` half PAID (`7fcbc51`).
- `MeleeDispatchReason` and its predicate move to `rules/melee_resolution.h`. The enum cannot move
  there (AttackResult in combat.h holds it, and melee_resolution.h includes combat.h); the predicate and
  `classifyMeleeDispatch` move at T4, the enum stays in combat.h.
- ~~Includers use `rules/stat_roller.h` directly instead of through `combat.h`.~~ PAID (T3, `390b968`).
- S15-D34 (pending removals leave `BattleState`, wrapper inputs explicit): still open. Sized at the
  Lane B close: `removedFromRoster` sits under `orgHasUnit` / `referencedLeaders`, which about a dozen
  leader-chain helpers in `leader_replacement.cpp` call, so the list must thread through
  `applyCasualtySeverity` -> `rollLeaderCasualty` -> `selectAndReplaceLeader` -> `replaceOrgLeader` and
  every pool helper (or the chain becomes a context object), plus `retreatOrDestroy`'s split into
  `retreatDestination` / `removeTrappedUnit` and the save guard's deletion. Next touch of
  `leader_replacement.cpp`.
- ~~Mutation survivor (pre-existing, ranged): `resolveFireExchange`'s 0048e740 attacker `moraleCheck`
  passed difficulty 0 instead of the attack's survives the suite.~~ PAID (Stage 17, #53): the check is now
  `moraleCheckWithRoutStore`, pinned by "moraleCheckWithRoutStore hands its difficulty to retreatCheck".
- The oracle dump-roster read (stride 0xf8 fields from `re/dumps/dyntrace-oracle-w3/*.roster.bin`) is
  hand-rolled twice, in `attached_org_test.cpp` and `defenses_this_turn_test.cpp`: one shared reader beside
  `melee_oracle_fixture.h`. Next touch of either test (T2d review).
- Lane B review L1: `resolveDefenders` (`melee_resolution.cpp`) repeats the primary-defender bookkeeping
  and the 0-men destroy of `resolveDefenderMorale` (`attack_steps.cpp`). Fold them into one helper. Next
  touch of either (the ranged body, #53).
- Lane B review L2: the `combat_invariants.h` supply check skips a two-exchange melee's defenders, because
  the out flags (who paid in exchange 2) are not in `AttackResult`. Expose them and restore the check.
  Next touch of `combat_invariants.h` or the melee result.
- Lane B review L3: `PendingOrderNotice` (`battle_screen_input.h`) joins S15-Q6's `ConsentSnapshot` fold;
  `orderStateUnchanged` already shares the staleness check.
- Lane B review L4: a draw-order summary on `MeleeExchange::runExchange` (F / H per active slot, 0-men
  slots included; the leader rolls, R3; AF; the rout pass's kind-6 N live draws; the retreat search), and
  the spec's RNG section corrected for kind 6 (the live roller `00466cf0`, pins contradiction 2). Next
  touch of `melee_resolution.cpp`.
- Stage 19: `originalHexOnMap` (00475620) is declared in `indirect_fire.h` but now serves movement,
  retreat and indirect fire. Move it beside `hexAt`/`hexColRow`. Next touch of `indirect_fire.h` or
  `movement.h`.

## Stage 21 deferred refactors (open; fold in at the next touch of the file)

- S21-1: `CombatFixture::map` (`engine/tests/rules_test_util.h`) is `mutable` so a `const CombatFixture`
  can hand `resolveAttack` a writable map (`LiveRuleTables`, #61). A const lie, accepted for now: drop the
  `mutable` and the `const` on the fixtures that attack. Next touch of `rules_test_util.h`.

## Stage 23 deferred refactors (open; fold in at the next touch of the file)

- S23-1: `orgHasUnit` (`engine/src/rules/leader_replacement.cpp`) and `commandingHqUnit` (`rules/org_chart.cpp`) both walk
  `units` and `pendingReinforcements` for the org `+0xd0` unit, but `orgHasUnit` counts f1 only (an org
  named only by an f22 attachment keeps its unit after that unit is removed). Folding it onto
  `commandingHqUnit`'s walk (f1 or f22, not removed) would move its result toward the original (its f22
  port bound), leaving only the load-dropped `hasUnit` part. Factor the walk as `orgUnit(s, orgIdx)` and
  fold (into `rules/org_chart.cpp`, with S23-2's move done in Stage 24). Next touch of `orgHasUnit`.
- S23-3: `corpus_battle_test.cpp`'s continuation test copies `scenarioLevel` by hand because it skips
  `restoreBattle` (no AI rng state saved). Route it through `restoreBattle` at the next touch.

## Stage 24 deferred refactors (open; fold in at the next touch of the file)

- S24-1: `leader_replacement_test.cpp` "resolveAttack: a stacked defender trapped first still counts..."
  does not test what it says. With `retreat.cpp`'s `removalsPendingThisAttack.push_back` deleted, the
  regiment's replacement is leader 8 either way (5600 is index 7), so the test passes. Rework the board
  so the chain reaches tier 5 only when the trapped unit is deleted early, and add a `resolveAttack` case
  where a later found-branch roll reads a trapped partner at −1 (#91). Next touch of that test.

## Stage 33 deferred refactors (open; fold in at the next touch of the file)

- S33-1: `BattleHud::load` reads FONTS.LBM a second time to carve `kTerrainDataFontSpec`; `main.cpp`
  has already loaded the same sheet for `AppContext`'s fonts. Carve it once beside the others (a new
  `AppContext` font, set at both `main.cpp` carve sites and in the hand-built test contexts) and drop
  the HUD's own load. Next touch of `battle_hud.cpp` or `main.cpp`'s font setup.
  **PAID (Stage 35):** `AppContext::terrainDataFont`, carved at both `main.cpp` sites.
- S33-2: the row-0 plate lives in two tables and two draw sites (`kPortraitPlateSrc` in
  `drawUnitPanel`, `kLeaderBoxPlateSrc` in `drawLeaderBox`, whose comment credits `FUN_0049ba10` though
  `0049afd0` draws it). Fold both into one `[side][state-1]` table drawn once before the branch, like
  `kTerrainPlateSrc`. Next touch of `battle_hud.cpp`.
  **PAID (Stage 35):** `kPortraitPlateSrc[side][state - 1]`, drawn once in `drawUnitPanel`.

## Stage 35 deferred refactors (open; fold in at the next touch of the file)

- S35-1: `effectiveTerrFxMask` (`gamedata/terrfx.h/.cpp`) has no src caller since the thumbnail moved
  to u2; only tests use it, to build u2 from tile fixtures (`combat_test_util.h`, `terrain_u2_test.cpp`,
  `terrfx_test.cpp`). Move it into the test utilities. Next touch of `terrfx.h`. Deferred, not
  folded in Stage 35 although `terrfx.h` was touched: the move spans three test files and the
  shared test utilities, outside the thumbnail change.

Stage 35 re-check: `battle_screen.cpp` (one comment), `battle_screen_test.cpp` (the camera corpus
case), `main.cpp` and `screen.h` (the S33-1 font) were touched; S7-2, S7-9, S9-2, S9-5, S10-5, S11-4,
S14-4, S15-B11, S15-D8, S15-D31 and S28-1 have narrower triggers that did not fire. Still WATCH.
`main.cpp` rows: S8-5 (the next `runScreenshotMode` parameter; none added) and S9-4 (a third
resolve-load-restore call site; none added) did not fire either. S8-5 stays OPEN, S9-4 WATCH.
S15-Q5: `displayedStrength` is gone (Stage 35); the HUD calls `effectiveStrength` directly.

## Stage 36 re-check (no new deferred refactors)

Touched: `battle_screen.{h,cpp}`, `battle_screen_test_api.h`, `battle_screen_input.h` (comment),
`battle_hud.{h,cpp}`, `map_renderer.cpp`, `battle_restore.cpp`, `save_file.h` (comment), `main.cpp`,
`scenario_select_screen.cpp`, `combat.{h,cpp}`, `combat_basics.h`. S15-Q5 gained the map renderer's
fold (above). No save field was added (S9-2, S15-D7 did not fire); no modal owner was added (S10-5).
S7-2, S9-5, S11-4 (`battle_screen.cpp` 2292 lines, `battle_hud.cpp` 1423), S15-D3, S15-D8, S15-D31,
S15-Q4, S15-Q6, S15-Q7, S8-5 and S9-4 have narrower triggers that did not fire. Still WATCH.

## Stage 37 re-check (#103, #130)

Touched: `combat.cpp`, `combat_eligibility.{h,cpp}`, `orders.{h,cpp}`,
`retreat.cpp`, `combat_basics.h`, `battle_hud.cpp`, `battle_screen_input.{h,cpp}` and
`attack_grind.cpp`. Paid: S15-D36, S15-D24. The four scaled attack-number sums (00464f70,
00465100, 00464e00, 004650b0) now share `scaledAttackNumber`, and the three `"Charge?"` reads share
`unitTypeCanCharge`. Not fired: S11-2 (no third roll ladder), S11-4 (no file split; the additions are
small), S15-Q4 / Q6 / Q7 (no change to the options builder, the pending-consent structs or the charge
flags), S15-B13 and S15-D33 (no include changes). Still WATCH. Fired but deferred: S15-D23 (all four are
the same range check, but the fold edits `leader_replacement.cpp`, `battle_restore.cpp` and `attack_plan.cpp`,
which this stage does not otherwise touch), S15-D25 (moving the `kCharge*Text` strings into `presentation.h`
reworks the `orders.h` / `presentation.h` / `combat_eligibility.cpp` include graph, unrelated to #103 and
#130). Both stay WATCH.

## Stage 40 deferred refactors (open; fold in at the next touch of the file)

- S40-B1: `removeFromOrgPool` and `tier6Mint` (`rules/leader_replacement.cpp`) call `deriveHomeOrgIds`
  where it is a no-op (the pool clear is always followed by install → apply → derive; no org names a new
  mint). Drop them or keep them as a stated invariant; the lane B mutation log records the equivalence.
- S40-B2: `validLeader`/`validSide` live inline in `leader_replacement.h`. `validLeader` belongs beside
  `validOrg` in `rules/org_chart.h`; `validSide` duplicates `side == 0 || side == 1` at about ten shell sites.
- S40-B3: `InterludeInputs` holds `BranchTable` and `RankTable` by value (copied per pass); const
  references would do.
- S40-B4: `HospitalPass::grow` uses a comma-operator `if`. Size `healDelta_`/`newlyOut_` at construction
  and grow them in one place.
- S40-B5: WATCH. Lane A's `campaign_army.cpp addToPool` (OrgRecord ids) and lane B's
  `addToPool`/`hasFreePoolSlot` (OrgState indices) both port 004adca0/004add00 on different forms.
  Fold if a third form appears.
- S40-B6: `campaign_interlude_test.cpp`'s corpus case re-implements the promotion predicate in the
  test body; it checks the column map and the rename predicate, not `HospitalPass::promote`. Drive
  the real pass if the corpus case is touched again.
- S40-A1: `copyOrgToUnits` and `regenerateRegiments` (`rules/campaign_army.cpp`) each build the same
  last-match org id → index map. One `lastOrgIndexById(army)` helper would serve both.
- S40-A2: the battle-N path loads UNITTYPE and WEAPON twice (`loadArmyTables` for `reloadRoster`, then
  `attachRoster` in `loadCampaignBattleSet`). `loadCampaignBattleSet` could take the `ArmyTables`.
- S40-C1: `postsAsBuilt` (`rules/campaign_writeback.cpp`) re-implements `makeOrgStates`' id → index join
  (last match). Share one helper (e.g. through `resolveRoster`/`Roster`) so the fold's "as built" cannot
  drift from `buildBattleState`.
- S40-C2: the carried-battle restore (`shell/campaign_flow.cpp`, `loadCarriedCampaignBattle`) calls
  `loadArmyTables`, which loads UNITTYPE, WEAPON, BRANCH and RANK; it needs only WEAPON.
- S41-A1: `rules/defenses_this_turn.{h,cpp}` now holds both wrapper-tail counters (+0xcc and the +0xd4
  combat counter, `stepCombatCounters`). Rename the file to say so (e.g. `tail_counters`) at its next touch.
- S41-D1: `shell/screens/battle_screen.cpp` `kScfYearBase` (1861) duplicates the base in
  `gamedata/scenario.cpp`'s `toYear`. Hoist one constant into `scenario.h`.
- S41-D2: `rules/campaign_interlude.cpp`, the promotion's delta: the `gain` ternary repeats the `stat`
  ternary. Index both by the stat (`{&l.u6, &l.u7, &l.u8}`, `{&d.u6, &d.u7, &d.u8}`).

## Stage 43 deferred refactors (open; fold in at the next touch of the file)

- S43-B1: `BattleEndResult::winningSide` (`rules/turn.h`) is written by `checkBattleEnd`/`startNextHalf`
  but read only by tests (`turn_test`, `attrition_test`). Grading takes its direction from
  `earlyFinishDirection` (00475680). Drop the field, or keep it as the tests' survivor statement.

## Stage 44 deferred refactors (open; fold in at the next touch of the file)

- S44-C1: `engine/src/rules/retreat.cpp` asks `directionToward` only whether two hexes are adjacent in
  two places (the trapped capture mode and 00498990's step 2). `adjacentOnOriginalMap`
  (`rules/rout_flight.h`, 004748a0) answers that; the two differ only off the original map. Fold them
  onto it at the next touch.

## Stage 45 deferred refactors (open; fold in at the next touch of the file)

- S45-U1: `BattleScreen::findFirstPlayerUnit` (`shell/screens/battle_screen.cpp`) builds the whole queue
  and returns a roster index, which `centerCameraOnFirstPlayerUnit` converts back. Use
  `unitCycle_.front()`.
- S45-U2: the Rest tail is written twice (`battle_screen.h` `devIssueRest` and the Rest success path in
  `battle_screen.cpp`). Share one helper.
- S45-U3: `UnitCycle::sync` (`shell/screens/unit_cycle.cpp`) counts the removed units over the whole
  roster on every event and frame. A removal counter on `BattleState` would replace it.

## Stage 47 re-check (#153, S15-Q7)

Touched: `combat.{h,cpp}`, `combat_eligibility.{h,cpp}`, `melee_resolution.cpp`, `orders.h` (comment),
`attack_grind.cpp`, `battle_screen_input.h`, `battle_screen_attack.cpp`. Paid: S15-Q7 (the rules-side
Charge has one spelling, `AttackOptions::eligibility.charge`; the shell's `bool charge` parameters and
`chargeArmed_` / `chargeRowSet_` stay, the latter two being the original's two variables) and S15-D27
(#153). S15-D32 paid at the shell site only. Fired but deferred: S15-D33 (`combat_eligibility.h` touched;
moving `AttackEligibilityOptions` / `ChargeIntent` to a leaf header reworks the include graph, unrelated
to #153), S15-Q6 (the pending structs are unchanged; only their rejections now route through
`rejectLadderRefusal`), S15-A3 (rung 8 before the `0x70` confirm, unchanged). Still WATCH.

## Stage 48 deferred refactors (open; fold in at the next touch of the file)

- S48-A1: `g_CampaignSideFlag` is computed in two places that disagree with both seats AI:
  `BattleScreen::campaignSideFlag()` (`shell/screens/battle_screen.h`; the picked side, `playerSide`, except
  the current side in hotseat) and `noticeSide()` (`rules/rout_flight.cpp`; the non-AI side vs the AI, else
  `currentSide`). The original has one variable (`[0x4ed15c]`; writers in
  `re/export/stage48-evidence/pins-s48-shell.md` §1). At the next touch of either, fold both onto one source,
  e.g. the flag kept in `BattleState`.

Stage 48 lane A paid S7-3: `audioChunkSpan` (`shell/audio_chunk.h`) is the one span helper for both audio
players' pumps; S7-4 stays WATCH (neither `play()` changed).

## Stage 50 deferred refactors (open; fold in at the next touch of the file)

- S50-C1: `SpriteCursor::frameForCursorId` (`ui/cursor.{h,cpp}`, g_CursorShapeDefs) now resolves the original's
  cursor ids, but three screens still carry hand-translated frames: `armory_screen.cpp` `kCursorSabre = 5`
  (id 6), `main_menu_screen.h` `kCursorHand = 8` / `kCursorSword = 9` (ids 9 / 0x0a), and `battle_screen.cpp`'s
  `kPlaceholderSwordCursorFrame` / `kPlaceholderHandCursorFrame`. Make `frameForCursorId` constexpr and name
  each site by its cursor id at the next touch of that file.

## Stage 51 deferred refactors (open; fold in at the next touch of the file)

- S51-B1: `LossTotals::eliminated` (`rules/battle_state.h`) is now only the Men Surrendered tally (`0x7d0f98`;
  writer `retreat.cpp`'s trapped branch, adjacent arm). Rename it `surrendered` across `retreat.cpp`,
  `save_file.cpp` (`men_surrendered=` stays the key), `report_screen.cpp` and the tests at the next touch.

## Stage 54 deferred refactors (open; fold in at the next touch of the file)

- S54-D1: `BattleScreen::devIssueRest` (`battle_screen.h`, the AI's Rest) and `applyResupplyOrder`'s Rest branch
  (`battle_screen.cpp`, the button's) repeat the same `applyRest` call and bookkeeping (undo button, move range,
  voice, `closeOrder`), and only the latter calls `resetCharge` (0044cbf0:29). Both are the 'R' handler
  `0044cbf0`; fold them into one Rest applier (keeping the button's refusal hint) at the next touch, and check
  whether the AI's Rest should reset Charge too.
