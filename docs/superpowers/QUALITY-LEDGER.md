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
| S7-2 | `2026-07-15-stage7-ai-and-presentation.md` item 2 | `engine/src/shell/screens/battle_screen.h` | Move `endgameSmkName` (pure (side, BattleGrade) → filename mapping) out of BattleScreen into `rules/presentation.h` beside `BattleGrade`, per the Task 8 precedent that pure presentation mappings live in rules/. | WATCH (status unrecorded at origin — Stage 8's plan said "re-checked at Task 11"; no outcome is recorded anywhere in stage8's history) |
| S7-3 | `2026-07-15-stage7-ai-and-presentation.md` item 3 | `engine/src/shell/sfx_player.cpp`, `engine/src/shell/music_player.cpp` | Next touch of either audio player: lift `chunkSpan`'s span arithmetic (currently reimplemented inline in sfx_player.cpp) to one shared free function. | WATCH |
| S7-4 | `2026-07-15-stage7-ai-and-presentation.md` item 4 | `engine/src/shell/sfx_player.cpp`, `engine/src/shell/music_player.cpp` | Next touch of either `play()` method: shared `openDeviceOrDisable(...)` helper for the lazy AudioOutput-open try/catch(log+disable) block (fold together with S7-3). | WATCH |
| S7-6 | `2026-07-15-stage7-ai-and-presentation.md` item 6 (Stage 8 plan text claimed FIRED/PAID in Task 7 — `grep -rn resolveUnitRecord engine/src/` finds no such helper anywhere in the tree; re-opened at Stage 11 T1 spec review) | `engine/src/rules/battle_state.cpp:61-64` (`unitTypeIdOf`, bounds-checked), `engine/src/rules/ai_planner.cpp:52-55` (`groupKey`, bounds-checked), `engine/src/shell/combat_log.cpp:7-11` (`combatLogUnitLabel`, bounds-checked — the "6th site" that made Stage 8 claim the fold), `engine/src/battle/map_renderer.cpp:540-541` (`drawOccupant`, **no bounds check at all**), `engine/src/shell/screens/battle_screen.cpp:664-668` (arrival message, bounds-checked), `engine/src/shell/screens/battle_hud.cpp:791-794` (`drawUnitPanel`, bounds-checked as of Stage 11 T5 — `bu.rosterIndex` now resolves through a null-checked `const UnitRecord*`, the same guard shape `unitTypeIdOf` uses, since this task's own mode-icon work touched this exact function; the fold into a single shared `resolveUnitRecord` accessor is still NOT done, so this remains a one-off fix, not the hoist), plus two sites outside the original count that carry the identical join: `engine/src/shell/battle_restore.cpp:27-31` (bounds-checked via `require()`) and `engine/src/shell/attack_grind.cpp:21-24` + `:47-50` (`rosterIdLabel`/`findByRosterId`, both bounds-checked) | Next touch of ANY of these sites: hoist ONE bounds-checked `resolveUnitRecord(const BattleUnit&, const Roster&) -> const UnitRecord*` (or equivalent) accessor and convert all of them — one of the six originally-claimed sites (`map_renderer.cpp`) still indexes `roster.units[rosterIndex]` with no bounds check whatsoever, which is worse than the duplication the fold was meant to fix. | OPEN |
| S7-9 | `2026-07-15-stage7-ai-and-presentation.md` item 9 | `engine/src/shell/screens/battle_screen.h` | Extract a `BattleScreenTestApi` (or equivalent) consolidation of the dev/test seam region (~260+ lines / ~40 methods and growing). | WATCH (status unrecorded at origin — same "re-checked at Task 11" gap as S7-2) |
| S7-13 | `2026-07-15-stage7-ai-and-presentation.md` item 13 | `engine/tests/menu_flow_e2e_test.cpp`, `engine/src/main.cpp` | If `main.cpp`'s Briefing/Battle `pendingBattle`-handoff logic changes, or on next touch of either file: extract the shared handoff cases into a free function both call — `makeScreen()` in the test is currently a hand-maintained mirror of main.cpp's factory lambda. | WATCH |
| S7-14 | `2026-07-15-stage7-ai-and-presentation.md` item 14 | `engine/tests/briefing_screen_test.cpp` | If a THIRD PCX-fixture writer appears (`writeSolidOvw`/`writeMinimalOvw` are the first two, ~15 lines of duplicated header/palette boilerplate). | WATCH |
| S7-15 | `2026-07-15-stage7-ai-and-presentation.md` item 15 | `engine/src/rules/combat.cpp` (`firePowerCore`/`attackFirePowerTotal`) | A 4th trailing bool/enum param (currently 3 bools + 1 enum, 14 params total) folds the tail into a small FirePowerContext-style struct. | PAID (`444935a`, Stage 12 T2 context fold) |
| S7-22 | `2026-07-15-stage7-ai-and-presentation.md` item 22 | `engine/src/rules/ai_planner.cpp` | A 4th "nearest living opposing unit" loop copy (the first three: `computeObjectiveHex`, the `bestAdjacentAttackHex` lambda, `scoreFriendlyHex`'s FUN_0043aac0 computation — e.g. a redirect-tree port) folds all of them. | WATCH |
| S8-1 | `2026-07-25-stage8-attrition-and-panel.md` item 1 | `engine/tests/combat_dispatch_test.cpp` | Next touch: add a "resolveAttack orchestration" sub-banner at ~:789 (13 of the 40 cases are currently unbannered inside the wider "attackEligibilityFrom" banner), or split orchestration into its own file. | PAID (`533d1ee`, Stage 12 T5 banner) |
| S8-5 | `2026-07-25-stage8-attrition-and-panel.md` item 5 | `engine/src/main.cpp` (`runScreenshotMode`) | The NEXT param added to `runScreenshotMode` (19 positional params as of W1-C) must land as a `ScreenshotModeOptions` struct — no further deferrals. | OPEN |
| S8-6, S8-13 | `2026-07-25-stage8-attrition-and-panel.md` items 6 and 13 (same watch, size re-measured at W3, Stage 10 close-out, and again at Stage 11 close-out) | `engine/tests/combat_morale_test.cpp` | Recheck size at the next wave/task that touches the file; split when it nears the historical ~2800-3200-line threshold (2628 lines as of the Stage 10 close-out audit; unchanged at 2628 lines as of the Stage 11 close-out -- Stage 11's T3/T4/T7 rules-behavior tasks all avoided this file, landing their new tests in `charge_test.cpp` instead). | PAID (`63bea15`, Stage 12 T4 predictor split; fixture follow-up `1155b8e`; morale 2628 → 2433 lines, ratio file 418 lines) |
| S8-7 | `2026-07-25-stage8-attrition-and-panel.md` item 7 | `engine/src/rules/combat.cpp` (`retreatCheck`, `predictBreakOutcome`) | A 3rd caller of the "well-supported ratio" shape extracts a shared helper with a direction flag (the two existing sites are verified genuinely distinct — different original functions — so this is not a fold today). | WATCH |
| S9-1 | `2026-07-31-stage9-saveload-and-mobility.md` item S9-1 | `engine/src/shell/save_file.cpp` | A 4th independent numbered-section write+parse loop (units/reinforcements/leaders are the first three; the AI-plan pair is already factored) promotes a shared `writeNumberedSection`/`parseNumberedSection` helper. | WATCH |
| S9-2 | `2026-07-31-stage9-saveload-and-mobility.md` item S9-2 | `engine/src/shell/save_file.{h,cpp}`, `engine/src/shell/screens/battle_screen.cpp` (`buildSaveGame`), the save-file test fixture + equality helper | Standing process note, not a one-time fold: every future save-format field addition must touch all SIX non-compiler-enforced points — struct, writer, parser, fixture (at a non-default value), equality helper, and `BattleScreen::buildSaveGame()` population. The sixth was missed once already (T3's hexOrders) and only the fixpoint test catches write-without-parse; everything else fails silently. Stage 9's historystat field and Stage 10's moralePool field both hit all six — keep doing that. | WATCH |
| S9-3 | `2026-07-31-stage9-saveload-and-mobility.md` item S9-3 | `engine/tests/save_file_test.cpp` (`saveGamesEqual`) | Revisit only if an opaque bare-`false` `CHECK(saveGamesEqual(...))` failure (no differing-field name) actually bites in practice; add INFO/CAPTURE field-diff helpers then. Ruled note-only at origin. | WATCH (note-only) |
| S9-4 | `2026-07-31-stage9-saveload-and-mobility.md` item S9-4 | `engine/src/main.cpp` (`--load-save` block), `engine/src/shell/screens/load_save_screen.cpp` (`doLoad()`) | Fold the duplicated resolve→loadScenarioSet→BattleModel(...)→restore-bundle sequence into a shared helper if a 3rd call site appears or either site changes again. Consciously deferred at origin (a35afe4: no main() test harness). | WATCH |
| S9-5 | `2026-07-31-stage9-saveload-and-mobility.md` item S9-5 | `engine/src/shell/save_file.h` (`SaveGame`), `engine/src/shell/screens/battle_screen.h` (`BattleScreenRestore`) | One-line cross-reference comment in either header at next touch, explaining the SaveGame (full disk image) vs BattleScreenRestore (narrowed ctor bundle) split. Also align `corpus_battle_test`'s continuation-equality fixture to set `hexOrders` like its adjacent fixpoint twin does. | WATCH |
| S9-6 | `2026-07-31-stage9-saveload-and-mobility.md` item S9-6 | `engine/tests/orders_test.cpp`, `engine/tests/attrition_test.cpp` | A 4th hand-rolled "cap-binds" test leader (LeaderRecord id 9000, u7=50; currently 3 hand-rolled sites beside the promoted `makeCapNeverBindsLeader()` sibling) promotes a `makeCapBindingLeader(u7)` helper. | WATCH |
| S10-2 | `2026-09-09-stage10-mobility-and-rally.md` item S10-2 | `engine/src/rules/movement_cost.cpp` (`resolveUnitClass`), `engine/src/rules/combat.h` (`unitClassOf`) | Unit-class resolution lives twice across the layering seam (combat.h includes movement.h, so movement_cost.cpp can't call unitClassOf). If a 3rd home appears, hoist ONE accessor into movement.h (the cycle-free shared home, same story as `unitStackOf`). | WATCH |
| S10-3 | `2026-09-09-stage10-mobility-and-rally.md` item S10-3 | `engine/src/rules/movement.cpp` | Split into `movement_cost.cpp` (terrain-sum + road-cost resolution) + `movement_flow.cpp` (evalStep/floodFillMoveRange/legalMoves/computeMovePath/executeMove) at the next growth touch (618 lines at T2b, 631 as of the Stage 10 close-out, still 631 as of the Stage 11 close-out — Stage 11 never touched this file, per `git diff --name-only 1aa26e6..HEAD` — watch as it nears ~700). The file's two comment-fold sub-items (transit-only insert comment; infantry+artillery test annotation) were already PAID during Stage 10 T11 — this row is only the file-split watch, which is still open. | PAID (`f847331`, Stage 13 Task 2 behavior-neutral movement split; author `2fd66d8`) |
| S10-5 | `2026-09-09-stage10-mobility-and-rally.md` item S10-5 | `engine/src/shell/screens/battle_screen.{h,cpp}` | A BattleScreen modal owner has FOUR non-compiler-enforced touch points (the unique_ptr member, the anyModalOpen()/tick() gate list, handleEvent routing, render()) — Task 12 missed render() and only the owner's playtest caught the frozen screen. Folded into one owner (`ModalKind openModal_` + three widget-typed slots `turnModal_`/`resupplyModal_`/`confirmModal_`, the last shared by the former confirmModal_/stackChoiceModal_/rallyModal_ purposes) — `anyModalOpen()`, the `update()` tick gate, `handleEvent`'s routing switch, and `renderOpenModal()` each now read the one field; opening goes through `openTurnModal`/`openResupplyModal`/`openConfirmModal`, closing through `closeModal()`. Full suite (1203 tests) green with NO test edits. | PAID (Stage 11 T5a fold commit — see branch `stage11-charge`) |
| S11-1 | `2026-09-10-stage11-charge.md` Task 3 (quality review) | `engine/src/rules/combat.{h,cpp}` (`calcAttackNumber`) | A 3rd trailing defaulted parameter on `calcAttackNumber` (currently `rallyRollBonus = 0`, `ownHexOverride = -1`; 12 params total) folds the tail into a small options struct — same posture as S7-15's `firePowerCore` watch. | WATCH |
| S11-2 | `2026-09-10-stage11-charge.md` Task 3 (quality review) | `engine/src/rules/orders.cpp` (`rallyLadderRoll`, `planCharge`'s roll loop) | A 3rd "roll 1..5, first roll clearing predicate P wins" loop (Rally's class-threshold predicate and Charge's direct-threshold predicate are the first two — structurally similar, genuinely different predicates/return shapes) extracts one predicate-based loop helper. | WATCH |
| S11-3 | `2026-09-10-stage11-charge.md` Task 3 (quality review, minor) | `engine/src/rules/orders.cpp` (`planCharge`) | `const int opponentIdx = occupants[0];` is declared twice in sibling scopes (~:876-897); hoist once above both blocks at the next touch of `planCharge`. | FOLD at next touch |
| S11-4 | `2026-09-10-stage11-charge.md` Task 8 (close-out size sweep) | `engine/src/shell/screens/battle_screen.cpp` (2290 lines), `engine/src/shell/screens/battle_screen_input.cpp` (856 lines), `engine/src/shell/screens/battle_hud.cpp` (1175 lines), `engine/src/rules/combat.cpp` (2851 lines) | None of the four had an existing size watch row before this stage; all four grew from Stage 11's Charge work (battle_screen_input.cpp alone grew from ~625 to 856 lines) and are now large enough to watch. Only `battle_screen_input.cpp` has an identifiable natural seam today: the arm/selection/panel-voice code (`voiceForUnit`..`recomputeMoveRange`, ~:1-311) vs. the attack-orchestration code (`prepareManualRally`..`handleMapLeftClick`, ~:314-856, including `armCharge`/`resolvePendingChargeAttack`/`finalizeAttack`/`issueAttackOrder*`) — split into `battle_screen_input.cpp` + `battle_screen_attack.cpp` (or similar) at the next growth touch of this file. The other three are watch-only for now: `battle_hud.cpp` has a loose render-vs-input-geometry seam (`drawBottomBar`/`drawUnitPanel`/`drawMinimap` vs. the rect helpers + `handleEvent`/`noteSelection`) but it is not yet a forcing function; `battle_screen.cpp` and `combat.cpp` mix modal/event/order-dispatch and gates/firepower/morale/leader logic respectively closely enough that no clean single seam was identified this pass — recheck at the next stage's close-out audit. | Input/attack portion PAID (`c750b20`, Stage 13 Task 3 behavior-neutral split; author `4b00492`): input 856 → 476, attack 387 at split; final Stage 13 code checkpoint `5fb36b8`: input 395, attack 325. Remaining THREE watches after close-out recheck: battle_screen.cpp 2286, battle_hud.cpp 1175, combat.cpp 2780 lines. HUD retains its loose render/input-geometry seam; screen and combat still have no single forcing seam. Recheck at next stage close-out. Historical Stage 12 close-out: input 856 lines, only combat.cpp changed that stage; input seam had no growth touch, and the other three had no forcing single seam. |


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
