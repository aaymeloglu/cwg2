#pragma once

#include <array>
#include <deque>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "battle/battle_model.h"
#include "battle/camera.h"
#include "battle/map_bits.h"
#include "battle/map_renderer.h"
#include "battle/modifier_cells.h"
#include "battle/tile_set.h"
#include "battle/unit_sprites.h"
#include "gamedata/aiprefs.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/soundfx.h"
#include "gamedata/spread.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"
#include "gamedata/videotable.h"
#include "rules/movement.h"
#include "rules/orders.h"
#include "rules/presentation.h"
#include "rules/rng.h"
#include "rules/turn.h"
#include "shell/confirm_modal.h"
#include "shell/notice.h"
#include "shell/prefs.h"  // MusicMode -- battleMusicList's own arm selector
#include "shell/resupply_modal.h"
#include "shell/save_file.h"  // SaveGame, AiPlan -- buildSaveGame()/BattleScreenRestore (Stage 9 Task 3)
#include "shell/screen.h"
#include "shell/screens/battle_hud.h"
#include "shell/screens/battle_screen_restore.h"  // BattleScreenRestore (Stage 9 T5: own header now)
#include "shell/screens/report_screen.h"
#include "shell/screens/battle_screen_input.h"
#include "ui/menu_bar.h"
#include "ui/wood_style.h"

namespace cwg2 {

// Forward-declared only (Stage 7 Task 15): ai_turn_driver.h itself includes
// THIS header (its own constructor takes a BattleScreen&), so a full
// #include here would cycle. BattleScreen owns its driver behind
// std::unique_ptr<AiTurnDriver> -- legal with an incomplete type as long as
// the destructor (which needs AiTurnDriver's full definition to delete it)
// is declared here and DEFINED out-of-line in battle_screen.cpp, which does
// include ai_turn_driver.h.
class AiTurnDriver;
// Stage 8 W1-C: same forward-declare-only rationale as AiTurnDriver above --
// this screen only ever holds a borrowed CombatLog* (ctx.combatLog, screen.h),
// never a value or a unique_ptr, so the full definition (shell/combat_log.h)
// is only needed in battle_screen.cpp.
class CombatLog;

// GamePhase::Battle (Stage 5 Task 10): the scrollable, keyboard-navigable
// battlefield. enter() builds the terrain/unit rendering stack (TileSet,
// UnitSpriteSet, MapBitsSet, ModifierCells, MapRenderer) from the model's
// ScenarioSet and opens on a turn-announcement modal (battlefield.md "The
// battle screen") that auto-selects the player's first at-start unit on
// dismiss. Task 11 fills the real HUD (BattleHud: dual unit panels, button
// strip + hints, minimap window); Task 12 adds right-click selection, which
// will drive BattleHud::noteSelection the same way the post-modal auto-select
// already does.
class BattleScreen : public Screen {
public:
    // model must already be fully loaded (ScenarioSet parsed, playerSide and
    // night decided) — loading happens BEFORE the screen swap, in whichever
    // screen builds it, so a bad scenario's error surfaces there and this
    // screen is never asked to render a half-loaded set.
    //
    // Stage 6 Task 10 Commit D: `rngSeed` seeds `rng_` (the combat lane's
    // own CRT-stream seam, rules::attackFirePowerTotal/rollLeaderCasualty's
    // own citations) -- a real random seed by default (gameplay), or a
    // caller-supplied fixed value for reproducible headless runs (main.cpp's
    // own dev flags, Task 10 Commit E's determinism test). `rng_` is a
    // concrete StdRng (not a swappable pointer) precisely so `input_`'s own
    // `Rng&` reference, bound once at construction, never dangles -- there
    // is no post-construction reseed seam by design.
    //
    // Stage 7 Task 15: `aiRngSeed` seeds `aiChanceRng_` -- the AI planner's
    // OWN stream (rng.md stream 2, rng_RandCrt/004df000: ai_AssignGroupOrders'
    // change-chance gates, ai_CalculateGlobalStrategy's flip roll), kept
    // SEPARATE from `rngSeed`/`rng_` (stream 1, the combat/game stream) --
    // rng.md's own stream-separation citation, av.md's independent
    // confirmation. A genuinely random default like rngSeed's own; callers
    // wanting a reproducible AI battle (tests, --screenshot) pass both
    // explicitly.
    //
    // Stage 9 Task 3: `restore` (nullptr = the ordinary fresh-battle path,
    // the only case before this stage) threads the load path's own
    // BattleScreenRestore bundle in at construction -- rng_/aiChanceRng_
    // still get constructed from `rngSeed`/`aiRngSeed` above (StdRng has no
    // default constructor), then this constructor's body attempts to
    // deserialize BOTH streams from the bundle's text. ALL-OR-NOTHING: if
    // EITHER stream's text fails to parse, NEITHER is applied -- both stay
    // on their fresh-seeded values rather than leaving the combat and AI
    // streams desynced from each other by a partial restore (a bundle only
    // ever reaches here already validated by loadSaveFile/parseSaveText,
    // Task 5's own load path, so a failure here means a hand-crafted or
    // since-corrupted bundle). `restore->aiPlans` is stashed and applied to
    // aiDriver_ once enter() builds it (aiDriver_ doesn't exist yet at
    // construction time -- see enter()'s own citation).
    explicit BattleScreen(BattleModel model, uint32_t rngSeed = std::random_device{}(),
                          uint32_t aiRngSeed = std::random_device{}(),
                          const BattleScreenRestore* restore = nullptr);
    // Out-of-line (battle_screen.cpp, where ai_turn_driver.h's full
    // definition is visible) -- required because aiDriver_ is a
    // std::unique_ptr<AiTurnDriver> over the forward-declared type above; an
    // implicit/inline destructor here couldn't call AiTurnDriver's own
    // destructor.
    ~BattleScreen() override;

    GamePhase phase() const override { return GamePhase::Battle; }
    void enter(AppContext&) override;
    void handleEvent(AppContext&, const UiEvent&) override;
    void update(AppContext&, double dtSeconds) override;
    void render(AppContext&, IndexedFramebuffer&) override;
    // battlefield.md "Animation / palette": no shimmer/cycling observed
    // anywhere on the battle screen.
    bool wantsPaletteCycle() const override { return false; }

    // --- Test seams ---
    const BattleModel& model() const { return model_; }
    // Stage 6 Task 8.5: BattleState::supplyPool's own initial value is a
    // genuinely unpinned RE gap (battle_state.h's own citation: "Task
    // 7/8.5 initializes this from whatever pin lands... zero here is a
    // build-time placeholder") -- no scenario data source has landed yet,
    // so tests seed it explicitly rather than relying on a real loader.
    void setSupplyPoolForTest(int side, int amount) {
        if (side == 0 || side == 1) model_.state.supplyPool[size_t(side)] = amount;
    }
    // The composed turn-modal text ("<Side> Commander: ..." \n "Turn 1 out
    // of N"), cached independent of the modal's own lifetime so a test can
    // assert on it before AND after dismiss.
    const std::string& turnModalMessage() const { return turnModalMessage_; }
    bool turnModalOpen() const { return turnModal_ != nullptr; }
    // The most recently shown reinforcement-arrival modal's text (gameplay.md
    // §6b), cached the same way turnModalMessage_ is -- readable before AND
    // after that modal dismisses. Empty until the first one ever shows.
    const std::string& arrivalModalMessage() const { return arrivalModalMessage_; }
    // The combat-result modal BODY, as an aligned ModalTable (Pass-4 item 3 /
    // oracle 33): headers Attacker|Defender, rows Firepower / Casualties /
    // Morale-VPs / Supply, + a per-side "Leaders Killed A/D" footnote when a
    // replacement actually landed (Wave 3 fix, owner bugs #5/#7 -- gated on
    // `leadersReplaced`, not every landed wound roll; see buildAttackResultModal's
    // own citation). The SINGLE SOURCE of the modal's quantities.
    // presentAttackResult feeds this straight to NoticeBox::setTable for true
    // right-aligned columns.
    static ModalTable buildAttackResultModal(const AttackResult& result);
    // The same body rendered to the padded, newline-joined STRING form (byte-
    // identical to the pre-item-3 output). Kept as the queue fallback and the
    // parse target for the invariant harness (combat_invariants.h A4) and
    // battle_screen_test; derived from buildAttackResultModal so the two never
    // drift. Exposed static so a test can assert quantities without a full attack.
    static std::string formatAttackResultModal(const AttackResult& result);
    // Stage 7 Task 10 [RE]: the endgame result movie's bare filename, side x
    // outcome. av.md's Task 10 micro-pin: `video_PlayEndgameSmk` (00458ec0)
    // cleanly pins the SIDE half in code (g_LocalPlayerSide==0 selects the
    // confederate pair winc.smk/losec.smk, else the union pair winu.smk/
    // loseu.smk); the WIN-vs-LOSE half reads a stack local the function's
    // own prologue never initializes (raw-disasm-confirmed UB in the
    // shipped binary) -- NOT replicated. This ports the SIDE half verbatim
    // and sources win/lose from the port's own perspective-correct
    // `BattleGrade` instead (turn.h), per Task 7's own recommendation. The
    // original's own win/lose selector is a bare boolean (no third state);
    // a Draw grade maps to the LOSE filename, preserving that binary shape
    // rather than inventing a draw-specific asset family the corpus doesn't
    // have.
    static std::string endgameSmkName(int side, const BattleGrade& grade);
    // Stage 8 W1-D [RE MUSIC.TXT + av.md]: the FULL tune list `enter()`
    // queues for the battle-turn scroll-tune slot. `audio_PlayMusicId`
    // (004aff50)'s own sentinel-0x13 remap picks among MUSIC.TXT's four
    // scroll-tune ids by TWO independent axes this port had conflated into
    // one until this task's own re-read of the decompile: the OUTER pick
    // (which id-FAMILY) is `DAT_005f3e02`, the Options dialog's "Music"
    // radio (No Music/Historical/Alternate/Random, ui.md's own citation) --
    // already ported verbatim as `MusicMode` (prefs.h) -- NOT `g_GameType`;
    // only WITHIN the Historical family does an inner pick (`g_GameType==3`
    // ? `g_CurrentPlayer` : `g_CampaignSideFlag`) choose Union(15) vs
    // Rebel(16) by whichever side is CURRENTLY at turn -- both of which
    // just mean "the active side," so this port's existing, deliberate
    // playerSide-keyed choice (enter()'s own "Deliberately playerSide, NOT
    // currentSide" citation, unrevisited by this task) stands in for it
    // unchanged. `MusicMode::Alternate`/`::Random` therefore need no
    // vsAI/hotseat/game-type distinction at all -- they're reachable today
    // via the Options screen alone, so no "unreachable in port" fallback
    // was needed for Task W1-D's 17/18 arm.
    //
    // FIX ROUND: `MusicMode::None` returns an EMPTY list, meaning total
    // silence -- night included. CORRECTED from this function's first pass,
    // which folded None into the Historical arm on the (wrong) theory that
    // the port had a pre-existing "always plays the historical side tune"
    // behavior to preserve; there was no such behavior to preserve --
    // `audio_PlayMusicFile` (004b0060) gates on `DAT_005f3e02=='\0'` and
    // returns BEFORE STREAMING ANYTHING, unconditionally, for every call
    // through this whole family (night's id-14 call included, since
    // `state_ChangePhase`'s 0043cce0:30-35 night/day branch both funnel into
    // the SAME `audio_PlayMusicId` -> `audio_PlayMusicFile` chain) -- "No
    // Music" is total silence in the original, not "play the historical
    // tune anyway." (The remap's own arithmetic incidentally sends None(0)
    // and Random(3) both to id 18 internally, `0x12 - (DAT_005f3e02==2)`,
    // 004aff50:34 -- irrelevant once the file-level gate is closed.) The
    // pre-existing, still out-of-scope gap this task does NOT fix is a
    // DIFFERENT surface: `phaseMusic()` (screen_manager.cpp) ignores `music`
    // entirely for the menu/select-screen tracks, regardless of pref value.
    static std::vector<std::string> battleMusicList(bool night, int playerSide, MusicMode music);
    // Stage 6 Task 10 Commit D: turns one resolved attack (issued via
    // input_.handleMapLeftClick's own attack-gesture branch) into the modal
    // sequence gameplay.md §2 pins: a rejection modal (out-of-range/illegal,
    // ONE message) OR, for a resolved attack, up to four messages in order --
    // the retreat-notice modal FIRST ("Sir, the defender's men have given up
    // their ground.") when `result.defenderRetreated`; THEN the leader mortal-
    // wound + replacement modal (Pass-4 item 4) when `result.defenderLeader
    // Replaced` / `attackerLeaderReplaced` -- string_1 entries 14/15, the
    // "during the animation phase" step; THEN the result modal itself, an
    // aligned two-column table (buildAttackResultModal / NoticeBox::setTable,
    // item 3) with a per-side "Leaders Killed A/D" footnote when
    // `result.leadersReplaced>0` (Wave 3 fix).
    // Reuses turnModal_/modalQueue_ (the SAME wood-styled widget beginHalfModal
    // Sequence drives) rather than a second modal type -- sets
    // `modalQueuePurpose_` to `kAttackResult` so openNextModal's drain tail
    // skips the half-start-only auto-select/recenter step. Public as a test
    // seam (same rationale as formatAttackResultModal). Sound already played
    // in finalizeAttack, BEFORE this call (battle_screen_input.cpp's own
    // citation); Stage 7 Task 9: combat SMK clip playback (playCombatClips)
    // now runs HERE, first thing, before any modal is queued -- av.md's own
    // sound-then-clips-then-modal ordering. Takes AppContext now (Task 9:
    // the clip seam needs it) -- every other call here stayed value-only
    // before this.
    void presentAttackResult(AppContext& ctx, const AttackResult& result);
    const Camera* camera() const { return camera_ ? &*camera_ : nullptr; }
    const BattleHud& hud() const { return hud_; }
    // Dev/debug seam (Round-3 Item 3, rail render-debug): lets main.cpp's
    // --scroll flag move the camera to an arbitrary hex before a --screenshot
    // dump, since the normal camera-centering logic only ever lands on the
    // selected unit's own hex. No gameplay path calls this.
    Camera* devCamera() { return camera_ ? &*camera_ : nullptr; }
    // Stage 6 Task 8 dev/debug seam, same class of flag as --scroll/
    // --end-turn: drives the SAME order path handleMapLeftClick uses
    // (issueMoveOrder, now on BattleScreenInput per Task 10 Step 0's
    // extraction), by hex (col,row) rather than a pixel click, so main.cpp's
    // --move col,row can self-verify a move's before/after state headlessly.
    // Returns the OrderResult so the caller (or a test) can assert on
    // rejection too.
    OrderResult devIssueMove(int toCol, int toRow) { return input_.issueMoveOrder(toCol * 100 + toRow); }
    // Stage 6 Task 10 Commit D dev/test seam, same class of flag as
    // devIssueMove: drives the SAME order path handleMapLeftClick's own
    // attack-gesture branch uses (issueAttackOrder), by hex (col,row), and
    // presents the result through the SAME modal sequence a real click
    // would -- so main.cpp's --attack flag can screenshot the result modal
    // headlessly, not just assert on the returned AttackResult. Wave 5 Task
    // M: mirrors handleMapLeftClick's own real-click branch -- a triggering
    // click for a HUMAN attacker stashes instead of resolving (`result` is
    // then a synthetic ok=false placeholder, not a real rejection), so this
    // opens the combat-choice modal instead of presenting it as a result.
    // ai_turn_driver.cpp's own calls through this seam never hit that branch
    // (AI never stashes, resolveOrDeferStackChoice's own citation).
    AttackResult devIssueAttack(AppContext& ctx, int toCol, int toRow) {
        const AttackResult result = input_.issueAttackOrder(toCol * 100 + toRow);
        if (input_.pendingStackChoiceAttack()) {
            openStackChoiceModal();
        } else {
            presentAttackResult(ctx, result);
        }
        return result;
    }
    bool moveAnimating() const { return moveAnim_.has_value(); }
    bool undoEmpty() const { return undo_.empty(); }
    // Stage 6 playtest pass 4 (item 5) test seams: the move-and-attack shading
    // set (which enemy hexes render UNSHADED), and a mutable model handle so a
    // test can author a field (e.g. supply/fired) the synthetic roster fixtures
    // don't set before re-running recomputeMoveRange via devSelectHex. Same
    // narrow-dev-seam class as devIssueMove / menuBarForTest.
    const std::unordered_set<int>* devAttackRangePtr() const { return input_.attackRangePtr(); }
    BattleModel& modelForTest() { return model_; }
    // Stage 6 Task 8.5 dev/test seams, same class of flag as devIssueMove.
    OrderResult devIssueFormationToggle() { return input_.issueFormationToggle(); }
    OrderResult devIssueDigIn() { return input_.issueDigIn(); }
    // Stage 7 Task 6 test seam: the SFX wiring's own testable "decision"
    // layer (battle_screen_input.h's voiceForUnit citation) -- which wav, if
    // any, model_.state.units[stateUnitIdx] would play for `action`, via the
    // SAME unitTypeIdOf + SoundFxTable::selectVoice composition
    // playUnitVoice uses, without needing an SfxPlayer.
    std::optional<std::string> devVoiceForUnit(int stateUnitIdx, SoundFxAction action) const {
        return input_.voiceForUnit(stateUnitIdx, action);
    }
    // Stage 9 Task 11 test seam, same "testable decision, not side-effect"
    // class as devVoiceForUnit just above: the difficulty/day-phase values
    // difficultyForRules()/dayPhaseBonusForRules() (private, below) actually
    // resolve for devIssueRest/devApplyBulkResupply/finishEndTurn/the
    // rest-modal confirm handler, without needing a real RNG roll (rng_ is a
    // concrete StdRng, not FixedRng-injectable) to observe them indirectly.
    int devDifficultyForRules(const AppContext& ctx) const { return difficultyForRules(ctx); }
    int devDayPhaseBonusForRules(const AppContext& ctx) const { return dayPhaseBonusForRules(ctx); }
    // Same seam class, for BattleScreenInput's OWN independent
    // difficultyForRules()/dayPhaseBonusForRules() (issueDigIn/
    // finalizeAttack, battle_screen_input.h's own citation) -- a late-bound
    // seam, not ctx-parameterized like the pair above, so it needs no ctx arg.
    int devIssueDigInDifficultyForTest() const { return input_.difficultyForRulesForTest(); }
    int devIssueDigInDayPhaseBonusForTest() const { return input_.dayPhaseBonusForRulesForTest(); }
    void devOpenRestModal() { openRestModal(); }
    // Selects `hexId`'s first occupant directly (bypassing pixelToHex) --
    // main.cpp's --select dev flag has hex coordinates, not screen pixels,
    // and needs to pick a SPECIFIC unit (e.g. a cavalry unit for the
    // dismount screenshot) rather than whatever auto-select's own org/class
    // priority scan lands on. No-op (false) on an empty hex.
    bool devSelectHex(int hexId) {
        const std::vector<int>& occ = model_.state.unitsAt(hexId);
        if (occ.empty()) return false;
        model_.selectedUnit = occ[0];
        hud_.noteSelection(model_.state.units[size_t(occ[0])].side, occ[0]);
        input_.recomputeMoveRange();
        return true;
    }
    // Stage 6 Task 13: a mid-battle/endgame overlay (Command Tent, casualty or
    // endgame report, objectives briefing) is open over the battle.
    bool overlayOpen() const { return overlay_ != nullptr; }
    // Stage 6 Task 14 test/dev seams: the menu bar (assert the pinned tree,
    // visibility, dispatch) and the Exit/New confirm modal.
    const MenuBar& menuBar() const { return menuBar_; }
    MenuBar& menuBarForTest() { return menuBar_; }
    bool confirmModalOpen() const { return confirmModal_ != nullptr; }
    const ConfirmModal* confirmModal() const { return confirmModal_.get(); }
    // Wave 5 Task M test/dev seams, same class as confirmModalOpen()/
    // confirmModal() above.
    bool stackChoiceModalOpen() const { return stackChoiceModal_ != nullptr; }
    const ConfirmModal* stackChoiceModal() const { return stackChoiceModal_.get(); }
    // Stage 6 Task 13 dev/screenshot seams (same class as devIssueMove/
    // devOpenRestModal): open each overlay headlessly so main.cpp's
    // --tent/--casualty/--endgame can dump it for an oracle eyeball.
    // Stage 6 Task 14 screenshot seam: show the menu bar and optionally drop
    // column `openColumn` (< 0 = just show the bar).
    void devShowMenuBar(int openColumn = -1);
    void devOpenCommandTent(AppContext& ctx);
    void devOpenCasualtyReport(AppContext& ctx);
    void devOpenEndgameReport(AppContext& ctx);
    // Opens the objectives-report briefing overlay headlessly (same reuse the
    // Command Tent uses) so main.cpp's --briefing can dump the BriefingScreen
    // text box for a right-margin eyeball; kClose returns straight to battle.
    void devOpenObjectivesReport(AppContext& ctx);
    bool resupplyModalOpen() const { return resupplyModal_ != nullptr; }
    const ResupplyModal* resupplyModal() const { return resupplyModal_.get(); }
    // Drives the open resupply modal's own tier selection then confirms
    // (Enter) -- the dev CLI has no pixel coordinates to click with.
    void devConfirmResupply(AppContext& ctx, SupplyTier tier) {
        if (!resupplyModal_) return;
        resupplyModal_->selectTier(tier);
        handleEvent(ctx, UiEvent::key(UiKey::Enter));
    }

    // ---- Stage 7 Task 14/15: AI turn driver seams --------------------------
    // Which side(s) the computer plays. `setAiSide` remains a dev/test-only
    // affordance for AiTurnDriver's OWN direct unit tests (which construct
    // their own driver and never touch this screen's internal aiDriver_ at
    // all); the REAL vs-AI entry point is ScenarioSelectScreen's START
    // handler (Task 15), which sets model_.aiControlled BEFORE this screen
    // is even constructed -- enter() reads it once, below, to decide whether
    // to build aiDriver_ at all. ai.md "Seat encoding": the per-half
    // g_AiAutoPlay recompute this array replaces is mirrored not by caching
    // a boolean, but by update() reading `model_.aiControlled[currentSide]`
    // FRESH every frame (see update()'s own citation) -- currentSide already
    // flips at half boundaries via the existing turn machinery, so indexing
    // this fixed per-side array by the live currentSide reproduces the
    // original's per-half recompute for free, for the one-AI-seat case the
    // owner scoped this task to (CvC, aiControlled=={true,true}, is
    // unreachable from any wired entry point today).
    bool aiControlled(int side) const {
        return (side == 0 || side == 1) && model_.aiControlled[size_t(side)];
    }
    void setAiSide(int side, bool ai) {
        if (side == 0 || side == 1) model_.aiControlled[size_t(side)] = ai;
    }
    // Selects `stateUnitIdx` DIRECTLY (unlike devSelectHex's "first occupant
    // of a hex") -- AiTurnDriver's own orders name an exact unit (a stacked
    // hex may hold more than one), so it needs the precise-index analogue of
    // devSelectHex/right-click-select rather than a hex-based lookup. false
    // (no selection change) on an invalid index or a dead (men<=0) unit.
    bool aiSelectUnit(int stateUnitIdx) {
        if (stateUnitIdx < 0 || size_t(stateUnitIdx) >= model_.state.units.size()) return false;
        if (model_.state.units[size_t(stateUnitIdx)].men <= 0) return false;
        model_.selectedUnit = stateUnitIdx;
        hud_.noteSelection(model_.state.units[size_t(stateUnitIdx)].side, stateUnitIdx);
        input_.recomputeMoveRange();
        return true;
    }
    // The move-range cache (hexId -> MP cost) for whatever's currently
    // selected -- devAttackRangePtr's own sibling, same narrow-dev-seam
    // rationale, needed by AiTurnDriver's own "closest reachable hex toward
    // an out-of-range target" fallback (the port's own stand-in for
    // ai_DrlProcessOrderMessage's state_RecomputeMoveRange/ExtractMovePath
    // "walk toward the target" machinery, ai.md's own citation).
    const std::unordered_map<int, int>* devMoveRangePtr() const { return input_.moveRangePtr(); }
    // Rest, applied DIRECTLY (bypasses the resupply-ladder MODAL openRestModal
    // builds) -- reuses the EXACT SAME applyRest call + bookkeeping the
    // modal's own confirm-handler runs (handleEvent's resupplyModal_ branch),
    // just triggered without a widget in between. ai.md's own "AI halves
    // never block on modals" verdict (FUN_00483e50's silent auto-answer)
    // means AiTurnDriver must never open a REAL resupply ladder and wait on
    // it; this is that silent path, not a parallel apply mechanism -- same
    // rules::applyRest call, same undo_/hud_/recomputeMoveRange/voice
    // bookkeeping, only the widget is skipped. `tier` is caller-chosen
    // (AiTurnDriver cites its own SupplyTier::kFull default, ai.md's "0x411
    // literal" pin for the Rest arm).
    OrderResult devIssueRest(AppContext& ctx, SupplyTier tier) {
        if (!model_.selectedUnit) return OrderResult{false, ""};
        const int unitIdx = *model_.selectedUnit;
        // Stage 9 Task 11: real Prefs::difficulty + the full turn-schedule
        // day-phase boost (difficultyForRules/dayPhaseBonusForRules, below),
        // superseding the prior difficulty-0/binary-night reading
        // (RestDigInStatParams's own citation).
        const RestDigInStatParams stat{difficultyForRules(ctx), dayPhaseBonusForRules(ctx)};
        const OrderResult r = applyRest(model_.state, unitIdx, unitTypes_, model_.set.map, tileInfo_, terrFx_,
                                        transFx_, weapons_, tier, rng_, stat, &undo_);
        if (r.ok) {
            hud_.setUndoEnabled(!undo_.empty());
            input_.recomputeMoveRange();
            input_.playUnitVoice(unitIdx, SoundFxAction::kRest);
        }
        return r;
    }
    // The bulk end-turn resupply pass, applied DIRECTLY -- the SAME
    // endTurnBulkResupply call endTurn()'s own modal confirm-handler makes,
    // without ever building/showing that modal. AiTurnDriver's own
    // finishEndTurn-not-endTurn citation: "bulk-resupply at AI end-turn
    // resolves silently" -- this is the "resolves" half (the effect still
    // happens), devFinishEndTurn below is the "silently" half (no modal
    // wrapper, no bulk-resupply PREVIEW dialog).
    BulkResupplyResult devApplyBulkResupply(AppContext& ctx, SupplyTier tier) {
        const BulkResupplyResult result =
            endTurnBulkResupply(model_.state, model_.state.currentSide, model_.set.map, weapons_, tier);
        // Stage 8 W3 -- the idle-unit auto-rest sweep (orders.md §5d,
        // ui_SweepIdleUnitsForAutoRest 004c00b0): runs alongside the bulk
        // resupply pass above (both are the ENDING side's own pre-flip
        // work, state_AdvanceTurnCampaign's own 004c0070 wrapper), at the
        // SAME `tier` the bulk pass just used -- orders.md's own citation:
        // "DAT_005154d4... the player's OWN choice in the... end-turn
        // resupply modal" is this exact tier for a human side; AI sides
        // reuse whatever `devApplyBulkResupply` was called with
        // (AiTurnDriver's own SupplyTier::kFull default). Stage 9 Task 11:
        // difficulty/day-phase bonus now thread the real Prefs::difficulty +
        // turn-schedule boost (difficultyForRules/dayPhaseBonusForRules,
        // below -- same read devIssueRest above shares) instead of the
        // literal-0 default this sweep used to share with the dig-in call
        // site's own pre-existing gap.
        sweepIdleUnitsForAutoRest(model_.state, model_.state.currentSide, unitTypes_, weapons_, model_.set.map,
                                  tileInfo_, terrFx_, transFx_, tier, rng_, difficultyForRules(ctx),
                                  dayPhaseBonusForRules(ctx));
        return result;
    }
    // Clears the undo stack without touching anything else -- AiTurnDriver's
    // own "undo must not span the AI half" seam (Stage 6's existing
    // undo-clearing convention: attack/dig-in/rest are barrier orders that
    // already CLEAR undo_ on success, movement.h's own UndoStack citation;
    // enter() clears it at battle start the same way). Public because
    // AiTurnDriver -- not a BattleScreen method -- is the caller.
    void devClearUndo() {
        undo_.clear();
        hud_.setUndoEnabled(false);
    }
    // finishEndTurn(), exposed directly -- AiTurnDriver's own "call
    // finishEndTurn() directly, NOT endTurn()" design: endTurn() ALWAYS opens
    // the bulk-resupply PREVIEW modal (ai.md: AI halves never block on a
    // modal), so the AI's own half-end skips that wrapper and goes straight
    // to the checkBattleEnd + endHalf + handover-modal-sequence tail
    // finishEndTurn() already implements -- the Dawn/Dusk/Night ambience cue
    // (Stage 7 Task 10) lives there too, so this preserves it for free.
    void devFinishEndTurn(AppContext& ctx) { finishEndTurn(ctx); }
    // AI-half message-bar status text (Wave 8 Task S: strings 662/663/664 --
    // NOT str-656, which the port never shows at all, see
    // ai_turn_driver.h's own "str-656" citation). Reuses the SAME
    // hud_.setMapHint()/messageText() lane the human's own mouse-hover map
    // hint and rejectHint()'s own rejection hint already share
    // (BattleScreenInput's own citations) -- non-blocking, pure text, no
    // modal. AiTurnDriver is the only caller. handleEvent's own MouseMove
    // branch skips recomputing the hover hint from mapHint() while
    // aiControlsCurrentSide() is true (this method's own sibling gate,
    // right there), so nothing here gets stomped mid-half by the human's
    // own idle mouse movement while just watching the AI's half play out.
    void devSetAiStatusHint(const std::string& text) { hud_.setMapHint(text); }
    // Stage 7 Task 15: whether enter() built this screen's own internally-
    // owned AiTurnDriver (update()'s own citation) -- a test seam for
    // asserting the WIRING exists (item 2's own remit), independent of the
    // AI-vs-human battle-outcome tests that drive a separately-constructed
    // AiTurnDriver directly (ai_turn_test.cpp's own established pattern).
    bool hasAiDriverForTest() const { return aiDriver_ != nullptr; }

    // ---- Stage 9 save/load Task 3: the save-side bundle ---------------
    // Snapshots everything a save needs THAT THIS SCREEN OWNS: a copy of
    // the live state, the human's side/night/selection/AI-seat choices,
    // both RNG streams' serialized text (rng.h's own StdRng::
    // serializeState citation), and (T3 quality round, coordinator-ruled)
    // `hexOrders` via `model_.state.multiOccupantHexOrders()` -- WITHOUT
    // this, every real save renormalizes movement-formed stacks on load
    // (`rules/battle_state.h`'s own `rebuildUnitIndex` correction), the
    // exact bug the `[stacks]`/`applyHexOrder` seam exists to close, moved
    // one layer up by simply forgetting to call the capture here. `aiPlans`
    // comes from aiDriver_'s own previousPlans() when this battle has one,
    // empty optionals otherwise (matching SaveGame::aiPlans' own "hasn't
    // planned yet / isn't AI-controlled" nullopt contract, shell/
    // save_file.h). REMINDER for the next `SaveGame` field addition: it
    // needs a line HERE too, not just in the struct/writer/parser/fixture
    // (ledger S9-2's own five-touch-point warning -- this file is a sixth
    // spot that warning didn't originally name).
    //
    // ASYMMETRY, deliberate: `scenarioStem`/`displayName` are left at
    // SaveGame's own empty-string defaults. Stage 9 T4 added
    // `ScenarioSet::manifestPath` (game_set.h), so this screen COULD read
    // `model_.set.manifestPath.stem()` directly -- but doesn't, since
    // `displayName` has no candidate here regardless (only the player/UI
    // knows what name to save under), and filling one of the pair but not
    // the other would be worse than filling neither (a half-identified
    // `SaveGame` is exactly as unloadable as a fully-unidentified one, but
    // looks less obviously incomplete). Filled AFTER calling this, but not
    // always by the SAME call site: the named quick-save path
    // (dispatchMenuCommand's kSaveGame case) fills both together, right
    // there, since it already has the chosen name in `currentSaveName_`.
    // Save As (`openSaveAs`) only fills `scenarioStem` -- `displayName` has
    // no value to fill in yet at that point (the player hasn't typed/picked
    // a name), so `LoadSaveShellScreen::doSave` fills it later, once they
    // have. Either way, buildSaveGame()'s result ALONE is not yet a
    // loadable save; a caller that skips both fill-ins and writes this
    // straight to disk gets a save with no scenario reference.
    SaveGame buildSaveGame() const;
    // Stage 9 Task 4 test seam: the battle's own quick-save target name --
    // "" until the first successful Save/Save As write (or, Task 5, a
    // successful Load). menu_cmd::kSaveGame writes straight to this name
    // when non-empty; empty routes to Save As instead (spec M1's own
    // "quick-save to current name or falls into Save As when unnamed").
    const std::string& currentSaveNameForTest() const { return currentSaveName_; }

private:
    // Index into model_.set.roster.units (a ROSTER index, NOT a
    // model_.state.units index -- this scan needs org-table membership,
    // which BattleUnit doesn't mirror, so it stays a roster-level lookup;
    // callers convert via model_.state.stateIndexForRoster before writing
    // to selectedUnit) of the unit FUN_00449cb0 (battlefield.md "SELECTION
    // LOGIC -- ANSWERED", Task 13) selects for `side`: the first ORG-table-
    // order org matching `side` (Corps echelon), then that org's highest-
    // UNITTYPE.TXT-class-priority member (class 4 preferred, falling
    // through 11/12/{7,8,9,10}/2/3/6/5/1) among units CURRENTLY on the map
    // (live BattleUnit::arrivalTurn < 1 -- Stage 6 Task 7: reads the
    // on-board state, not the static roster snapshot, so a reinforcement
    // that has since arrived is eligible too, matching the original's own
    // live-struct read) with move points remaining -- NOT roster/file
    // order, NOT simply "first unit of the matching side." nullopt if that
    // side has no on-board units reachable this way. Stage 6 Task 7:
    // parameterized by `side` (was hardcoded to model_.playerSide) so the
    // SAME scan drives auto-select at every half's start, not just the
    // battle's opening one -- centerCameraOnFirstPlayerUnit/
    // selectFirstPlayerUnit both call it with model_.state.currentSide,
    // the authority for "whose half is this" (plan: "BattleState::
    // currentSide replaces every Stage 5 playerSide proxy").
    std::optional<int> findFirstPlayerUnit(int side) const;
    void centerCameraOnFirstPlayerUnit();
    void selectFirstPlayerUnit();

    // Stage 7 Task 15 fix round (owner playtest bug: "I chose confederacy...
    // now it's the union's turn... and I'm still controlling the union"):
    // true while the CURRENTLY ACTIVE side is AI-controlled. Order-issuing
    // human input -- map clicks that move/attack, and the formation/dig-in/
    // rest/undo/end-turn hotkeys and buttons -- must be inert during this
    // window; handleEvent's own call sites gate on this. Selection
    // (right-click) and camera pan/scroll are NOT order-issuing and stay
    // live, so a human watching a vs-AI battle can still look around --
    // ai.md/gameplay.md's own AI-half capture never shows the human
    // intervening, but says nothing about mere observation either. JUDGED,
    // cited here rather than silently narrowed.
    bool aiControlsCurrentSide() const {
        return model_.aiControlled[size_t(model_.state.currentSide)];
    }

    // Stage 6 Task 7: end-turn (button click or the Cmd/Ctrl-T accelerator)
    // -> TurnController::endHalf() -> a modal sequence of up to three
    // messages (beginHalfModalSequence, below) -> auto-select + camera-
    // center once every modal in the sequence has been dismissed
    // (handleEvent's turnModal_ branch drains modalQueue_ via
    // openNextModal()).
    void endTurn(AppContext& ctx);

    // Stage 6 Task 14: the top drop-down menu bar (menu.md's menu 102).
    // toggleMenuBar() shows/hides the strip from the HUD's "Toggle the Menu
    // Bar" button and shifts the map content down/up by MenuBar::kHeight (the
    // camera's contentTopY, the port's DAT_005f4de8 seam). dispatchMenuCommand
    // services the wired items (menu_cmd::*) with the AppContext in hand;
    // greyed items never reach it (MenuBar consumes them inert). Split so the
    // dispatch switch stays out of handleEvent's already-long body.
    void toggleMenuBar();
    void dispatchMenuCommand(AppContext& ctx, int command);
    // Stage 9 Task 4: true while ANY modal/overlay owns input -- the belt-
    // and-suspenders gate save/save-as/load's own dispatch cases check
    // before acting. Most of these (turnModal_/confirmModal_/
    // stackChoiceModal_/overlay_) already structurally block a menu-bar
    // click from ever reaching dispatchMenuCommand (handleEvent's own
    // early-return-and-swallow blocks, all checked BEFORE the menuBar_
    // branch) -- but resupplyModal_ is checked AFTER menuBar_, so a
    // resupply ladder being open does NOT stop a save/load click from
    // reaching here; this is the one case where the check is load-bearing,
    // not merely defensive.
    bool anyModalOpen() const {
        return turnModal_ != nullptr || confirmModal_ != nullptr || stackChoiceModal_ != nullptr ||
               resupplyModal_ != nullptr || overlay_ != nullptr;
    }
    // Stage 9 Task 4: model_.set.manifestPath's stem, or nullopt + a shown
    // notice if empty -- a hand-built test/dev fixture ScenarioSet (never
    // routed through loadScenarioSet, game_set.h's own citation) has no
    // scenario identity to save against; refusing here (coordinator ruling)
    // keeps an unloadable, unidentified save from ever reaching disk.
    std::optional<std::string> requireScenarioStem(AppContext& ctx) const;
    // Stage 9 Task 4: Save As AND the unnamed-quick-save fallback both land
    // here -- builds the live SaveGame snapshot (buildSaveGame() +
    // scenarioStem), then opens LoadSaveShellScreen in Save mode as this
    // screen's own overlay_ (NOT a phase transition -- ctx.screens->
    // requestPhase(GamePhase::LoadSaveShell) would destroy model_/rng_/
    // undo_ before the shell screen could ever read them; overlay_ is the
    // established "keep the battle alive underneath" seam, battle_screen.h's
    // own Task 13 citation on Command Tent/Report). No-op (refuses via
    // requireScenarioStem's own notice) if the scenario has no identity.
    void openSaveAs(AppContext& ctx);
    // Stage 9 Task 4: opens LoadSaveShellScreen in Load mode as this
    // screen's own overlay_ -- same "can't be a phase transition" reasoning
    // as openSaveAs, EXCEPT here backing out is always safe (Load mode's
    // own dismiss just closes the overlay; nothing about entering it
    // destroys the battle -- only an actual successful Load, wired in Task
    // 5, ever replaces this screen for real, via a genuine ctx.pendingBattle
    // + requestPhase(Battle) that legitimately tears everything down).
    // Called from the abort-confirm's Yes branch for menu_cmd::kLoadGame.
    void openLoadShell(AppContext& ctx);
    // The second half of endTurn() -- TurnController::endHalf() + the modal
    // sequence -- split out so it can run either immediately (no resupply
    // pool to spend, kept simple) or, per Task 8.5's own brief ("end-turn
    // press -> bulk modal -> choice applied -> endHalf"), AFTER the bulk-
    // resupply modal's OK dispatches endTurnBulkResupply. Called from
    // endTurn() when there's nothing to preview (defensive: camera_ unset)
    // and from handleEvent's resupplyModal_ dismiss branch on confirm.
    void finishEndTurn(AppContext& ctx);

    // Stage 7 Task 10 [RE]: fires the per-turn day/night/dawn/dusk ambience
    // cue on the ONE half-end per full turn that actually advances the
    // schedule index (finishEndTurn's own EndHalfResult::turnAdvanced) --
    // see the .cpp definition for the full citation.
    void playTurnScheduleCue(AppContext& ctx, const EndHalfResult& result);

    // Stage 6 Task 13: the mid-battle / endgame overlay screens (Command Tent,
    // casualty report, endgame report, objectives briefing). Owned here rather
    // than swapped in as a ScreenManager phase precisely so the live
    // BattleState survives underneath -- every mid-battle route returns to the
    // tent or the battle; only the endgame report routes onward (to the main
    // menu). While `overlay_` is set it swallows every event and paints over
    // the battle. Route callbacks defer their transition through
    // `pendingOverlay_` (applied AFTER the active overlay's handleEvent
    // returns) so a callback never reassigns `overlay_` out from under its own
    // running method.
    enum class OverlayTransition { kNone, kClose, kOpenTent, kOpenCasualty, kOpenObjectives };
    void openCommandTent(AppContext& ctx);
    // `returnTo` is the transition the report's dismiss requests. Defaults to
    // kOpenTent (the Command-Tent entry route -- gameplay.md §4's casualty/
    // objectives reports are reached FROM the tent and return to it). The menu
    // bar opens these DIRECTLY and passes kClose so dismiss returns to the
    // BATTLE instead -- parameterized rather than duplicated so the two entry
    // routes share one opener body (Task 13 quality-review directive).
    void openCasualtyReport(AppContext& ctx, OverlayTransition returnTo = OverlayTransition::kOpenTent);
    void openObjectivesReport(AppContext& ctx,
                              OverlayTransition returnTo = OverlayTransition::kOpenTent);
    // Battle end (finishEndTurn's checkBattleEnd) -> the endgame report ->
    // main menu. `end` supplies the win/lose reason for the turn-efficiency
    // nudge; `totalTurns` is ui_ComputeTotalTurns()'s port.
    void openEndgameReport(AppContext& ctx, const BattleEndResult& end, int totalTurns);
    // Assembles the 10-row report's inputs from the live BattleState (the
    // display-vs-state layering: the screen never reaches into rules/).
    ReportInputs buildReportInputs(ReportMode mode, int totalTurns) const;
    // Applies a deferred overlay transition once the active overlay's event
    // handling has returned.
    void applyOverlayTransition(AppContext& ctx);
    // Builds the modal sequence for one endHalf() transition, in the order
    // the player sees them: (1) `result.endingSideArrivals`' combined
    // arrival modal, if any -- round-3 spec review: the ending side's own
    // same-half retry pass is genuinely modal-worthy, not silent (see
    // rules/turn.h's own citation); (2) the handover modal for
    // model_.state's now-current side/turn (also sets turnModalMessage_,
    // the existing test seam); (3) `result.arrivals`' combined arrival
    // modal, if any. Queues them into modalQueue_ and opens the first via
    // openNextModal(). Shared by enter() (turn 1's opening modal, an
    // EndHalfResult{} default -- no arrivals possible before any half has
    // run, so the queue is just the one handover message) and endTurn()
    // (every subsequent half).
    void beginHalfModalSequence(AppContext& ctx, const EndHalfResult& result);
    // gameplay.md §6b: "<name> (<org>), <type> has arrived." per formation,
    // joined one-per-line into ONE combined modal (orders.md §5c's own
    // note: Ghidra-ambiguous whether the original shows one modal per
    // formation or one combined; the plan's amendment picks combined,
    // cited at this method's call sites). "" if `arrivals` is empty (no
    // modal needed). Shared by both arrival-list slots in
    // beginHalfModalSequence -- one string-building pass, not two copies.
    std::string buildArrivalMessage(const std::vector<ArrivalInfo>& arrivals) const;
    // Pops modalQueue_'s front message into a freshly wood-styled
    // turnModal_, or -- once the queue is empty -- runs the tail matching
    // `modalQueuePurpose_` (Stage 6 Task 10 Commit D's own addition): a
    // half-transition sequence auto-selects + camera-centers as before; an
    // attack-result sequence does nothing further (presentAttackResult's own
    // citation covers why re-selecting/re-centering after every single
    // attack would be a UX regression nobody asked for). Tracks
    // arrivalModalMessage_ (the test seam) whenever the popped message is an
    // arrival one rather than the cached handover text.
    void openNextModal();

    // Stage 9 Task 11: `Prefs::difficulty`'s int value / the real turn-
    // schedule day-phase boost (`TurnController::dayPhaseBonus`, reusing the
    // SAME schedule-index resolution `TurnController::isNight` already
    // used), shared by this class's own four call sites (devIssueRest,
    // devApplyBulkResupply, finishEndTurn, the rest-modal confirm handler in
    // handleEvent) so the read lives in exactly one place per value rather
    // than four independent copies -- `ctx` is already in scope at every one
    // of those call sites, so (unlike `BattleScreenInput`, which needs a
    // late-bound seam) this stays a plain private helper taking `ctx`
    // directly. Exposed read-only via devDifficultyForRules/
    // devDayPhaseBonusForRules above for the wiring test.
    int difficultyForRules(const AppContext& ctx) const {
        return ctx.prefs ? static_cast<int>(ctx.prefs->difficulty) : 0;
    }
    int dayPhaseBonusForRules(const AppContext& ctx) const {
        return TurnController::dayPhaseBonus(ctx.paths, model_.set.info, model_.state);
    }

    // Stage 6 Task 8.5: the actual modal-BUILDING half of the rest order --
    // input_.prepareRestModal() (Task 10 Step 0's extraction) validates the
    // selection and computes the pool/ladder; this wrapper turns that into
    // the shared ResupplyModal widget (resupplyModal_/resupplyModalStyle_/
    // pendingResupply_ stay BattleScreen-owned since endTurn()'s own bulk-
    // resupply path builds the SAME widget type). No-op (no modal opened) if
    // prepareRestModal() returns nullopt (no own-side unit selected).
    void openRestModal();
    // Wave 5 Task M: builds stackChoiceModal_ from input_.pendingStackChoiceAttack()
    // (no-op if unset). string_2 entries 23/24 (verbatim, re/export-resources/
    // string_2.txt) and string_16 entries 247-250 (button labels) -- the
    // oracle screenshot's own pinned layout for Arm A ("Both Units" LEFT,
    // "Just Artillery" RIGHT); Arm B mirrors it (own citation, corroborated
    // by FUN_0047d0b0's own button-table declaration parity, both dialogs
    // sharing the SAME first-button-is-"Just Artillery" shape). Wood-styled
    // via turnModalStyle_, same borrowed-pointer contract as confirmModal_.
    void openStackChoiceModal();
    // Sword over the map, hand over HUD chrome -- battlefield.md "Scrolling &
    // cursor". Takes the caller's already-computed hudConsumed (hud_.
    // handleEvent's own bottomBarRect()/minimap-rect containment check,
    // handleEvent's MouseMove branch) rather than re-testing the same rects
    // here -- one source of truth for "is (x,y) HUD chrome", not two.
    void updateCursor(AppContext&, bool overChrome) const;

    // Recenters the camera on `hexId` (the same FUN_004b7660-equivalent
    // formula centerCameraOnFirstPlayerUnit already uses) iff `hexId` falls
    // outside the camera's current visible window -- orders.md's own
    // per-step "did the unit just leave the viewport" gate,
    // state_ExecuteMoveOrder's citation: identical on every step including
    // the last, not a separate MP-exhaustion-specific or final-step-
    // specific event.
    void recenterCameraIfHexOutsideViewport(int hexId);

    // Stage 7 Task 9: the AttackResult -> CombatPresentationInput bridge
    // (rules/presentation.h's own citation on why this conversion lives in
    // the shell, not rules/ -- "rules links gamedata only," VIDEO.TXT-domain
    // bucketing is a shell-layer concern here). Reads model_.state (unit
    // side/type via result.attacker/defenderIdx, still valid post-resolution
    // since state.units is never erased) and model_.set.map (hex terrain via
    // rules::hexAt + gamedata::videoTerrainBucket, Task 9's own RE pin --
    // mhx.md field 2 / MapHex::u2). `ctx.prefs` (nullable) drives `enabled`;
    // defaults true when unset (headless/tests), matching the original's own
    // default-ON toggle (av.md).
    CombatPresentationInput buildCombatPresentationInput(AppContext& ctx, const AttackResult& result) const;
    // Builds the clip sequence (buildCombatPresentationInput + rules::
    // buildCombatPresentation) and plays every kClip step through
    // ctx.playClip, in queue order. No-op when ctx.playClip is unset
    // (headless/tests -- the seam's own null-safe contract, screen.h's
    // citation) -- every call site must still be reachable without a
    // renderer for the existing headless test suite to stay green.
    void playCombatClips(AppContext& ctx, const AttackResult& result);

    BattleModel model_;
    // Stage 9 Task 4: see currentSaveNameForTest()'s own citation above --
    // set on a successful Save/Save As write (openSaveAs's onDismiss
    // callback reads LoadSaveShellScreen::lastSavedName()); Task 5's own
    // load path will set it too, once a battle can actually START from a
    // loaded save (a freshly-constructed BattleScreen has no other way to
    // learn "this battle already has a name").
    std::string currentSaveName_;

    // Built in enter(); all borrowed by renderer_, which must not outlive
    // them (map_renderer.h's lifetime contract) — hence plain members here,
    // not locals, all owned by this screen for exactly as long as it lives.
    // (A SEPARATE TileInfoTable copy IS a member now too, Task 8 --
    // TileSet::load() still copies its own internal one rather than
    // borrowing, but rules::moveCost/legalMoves need their own resolvable
    // table independent of TileSet's private one; see enter()'s own load.)
    TileSet tiles_;
    ModifierCells mods_;
    UnitSpriteSet sprites_;
    MapBitsSet mapBits_;
    // Default-constructed here; enter() replaces this with
    // UnitChromeSet::generate(ctx.palette.master()) once the live palette is
    // known (Item 2 — see map_renderer.h's own citation). Outline art is
    // real as of that fix; vpFlag() is a SEPARATE, still-unpinned gap
    // (source .lbm never identified) and stays nullopt regardless.
    UnitChromeSet chrome_;
    SpreadTable unitTypes_;
    // Stage 6 Task 8.5: WEAPON.TXT, the supply-pool ladder's own cost source
    // (rules::weaponSupplyInfo's own citation) -- loaded alongside
    // unitTypes_ in enter().
    SpreadTable weapons_;
    // Stage 6 Task 8: the movement lane's own gamedata (TILEINFO.TXT again,
    // TERRFX.TXT new) -- see gamedata/terrfx.h's own citation on the
    // terrain-cost data source and its honest evidence-grounded-but-
    // unverified derivation.
    TileInfoTable tileInfo_;
    TerrFxTable terrFx_;
    // Spec-review fix round: the real bitmask->TERRFX-id join table
    // (gamedata/terrfx.h's own citation) -- TRANSFX.TXT, replacing the
    // earlier name-matching heuristic.
    TransFxTable transFx_;
    // Stage 7 Task 6: the unit-action/combat voice table (gamedata/
    // soundfx.h's own citation) -- loaded in enter() alongside unitTypes_/
    // weapons_, passed by reference into input_'s constructor the SAME way
    // every other gamedata table member here already is.
    SoundFxTable soundFx_;
    // Stage 7 Task 9: the combat-clip table (gamedata/videotable.h's own
    // citation) -- loaded in enter() alongside soundFx_, the same "own
    // dedicated-parser gamedata table" pattern. variantRng_ is VideoTable's
    // OWN seam (VariantRng, deliberately NOT rules::Rng -- videotable.h's
    // own citation on why a clip's cosmetic variant pick must never drain
    // the replay-relevant gameplay stream), seeded independently of rng_.
    VideoTable videoTable_;
    StdVariantRng variantRng_;
    std::optional<Camera> camera_;
    std::optional<MapRenderer> renderer_;
    bool assetsLoaded_ = false;

    // Stage 6 Task 8: this task's own mutation/order-tracking state.
    // UndoStack -- Andy-approved multi-level deviation (movement.h's own
    // citation); owned here (the UI layer), not BattleState, per Task 8's
    // brief. moveAnim_ -- the camera-panning "hex-by-hex move animation"
    // state (update(dt) drives it, see that method's own citation on why the
    // UNIT sprite itself doesn't visually slide -- a documented
    // simplification, not a fidelity gap this port silently dropped);
    // MoveAnimation itself is hoisted to battle_screen_input.h (Task 10 Step
    // 0) since input_.issueMoveOrder is what starts it now, but BattleScreen
    // keeps OWNING the optional (update()/moveAnimating()/the undo button's
    // reset are all BattleScreen-only concerns the extraction didn't touch).
    UndoStack undo_;
    std::optional<MoveAnimation> moveAnim_;

    // Stage 6 Task 10 Commit D: the combat lane's own RNG seam (this
    // class's own constructor citation covers why it's a concrete StdRng,
    // not a swappable pointer). Declared here (before hud_/input_) so it's
    // already alive when input_'s own constructor binds a reference to it.
    StdRng rng_;

    // Stage 7 Task 15: the AI planner's OWN stream (this class's own
    // constructor citation on stream separation from rng_) -- declared
    // right after rng_, matching the constructor's own init-list order.
    StdRng aiChanceRng_;
    // aiprefs.txt, loaded in enter() alongside unitTypes_/weapons_ (gamedata/
    // aiprefs.h's own loadAiPrefs citation) -- only actually read if
    // aiDriver_ gets built (a fully-human battle never needs it, but loading
    // it unconditionally is cheap and keeps enter()'s load sequence
    // uniform).
    AiPrefs aiPrefs_;
    // battleTurnCount(ctx.paths, model_.set.info)'s own result, cached at
    // enter() -- planAiTurn's own `totalTurns` parameter (ai_planner.h's
    // citation), same value finishEndTurn() computes fresh from ctx.paths
    // each call; aiDriver_ needs it at CONSTRUCTION time, before any
    // finishEndTurn() call has happened yet.
    int aiTotalTurns_ = 0;
    // Built in enter() ONLY when model_.aiControlled has an AI seat
    // (nullptr for a fully-human/hotseat battle -- no wasted allocation).
    // update() ticks it once per frame whenever this screen's OWN
    // aiControlled(currentSide) reads true; see update()'s and
    // aiControlled()'s own citations for why this per-frame currentSide
    // read is the faithful per-half mirror, not a cache. Side-agnostic by
    // construction (AiTurnDriver's own per-side plan-history array already
    // tracks both sides internally) -- ONE instance serves the whole
    // battle, whichever side(s) end up AI-controlled.
    std::unique_ptr<AiTurnDriver> aiDriver_;
    // Stage 9 Task 3: the load path's own AiPlan bundle (BattleScreenRestore
    // ::aiPlans), stashed at construction until enter() builds aiDriver_ --
    // aiDriver_ doesn't exist yet at construction time (it needs ctx.paths
    // for aiprefs.txt, only available once enter() runs). Applied via
    // AiTurnDriver::restorePreviousPlans() right after aiDriver_'s own
    // construction (see enter()'s citation there), then cleared. nullopt =
    // no restore was requested, or the restore bundle carried no plans --
    // both are the same "nothing to apply" shape a fresh vs-AI battle
    // already has.
    std::optional<std::array<std::optional<AiPlan>, 2>> pendingRestorePlans_;

    // Stage 8 W1-C: late-bound in enter() from ctx.combatLog (screen.h), the
    // SAME "ctx isn't available at construction time" reason input_'s own
    // sfx_/combatLog_ members are late-bound via setSfx/setCombatLog. nullptr
    // unless main.cpp's --combat-log flag was given. presentAttackResult and
    // finishEndTurn are this screen's own two log call sites (the move funnel
    // lives on input_ instead, since BattleScreenInput::issueMoveOrder is
    // where BOTH a real click and devIssueMove/AiTurnDriver actually resolve
    // a move -- see that class's own combatLog_ citation).
    CombatLog* combatLog_ = nullptr;

    // Task 11: the real HUD (dual unit panels, button strip + hints, minimap
    // window) -- see battle_hud.h for the geometry citations. Needs a live
    // Camera (viewport-rect math) so it only renders once camera_ is set.
    BattleHud hud_;

    // Stage 6 Task 10 Step 0: the order-issuing / gesture-resolution lane,
    // extracted out of this class (battle_screen_input.h's own citation on
    // what moved and why). Declared AFTER model_/undo_/hud_/the gamedata
    // tables/camera_/moveAnim_ -- every one of the references its
    // constructor binds -- so member construction order (declaration order,
    // not initializer-list order) has them all already alive when input_'s
    // own constructor runs (see the constructor's own citation).
    BattleScreenInput input_;

    // Stage 5 Task 13 fidelity fix: the turn-open modal is wood-styled in the
    // original (wood_style.h's own citation), not Win95 plain gray -- resolved
    // alongside ctx.style in enter() and handed to turnModal_ via setStyle().
    // A screen member (not a local): NoticeBox::setStyle borrows the pointer,
    // so it must outlive turnModal_ -- declared BEFORE turnModal_ so member
    // destruction order (reverse of declaration) tears turnModal_ down first.
    WoodStyle turnModalStyle_;
    std::unique_ptr<NoticeBox> turnModal_;
    std::string turnModalMessage_;
    // Messages still to show, built by beginHalfModalSequence() and drained
    // one at a time by openNextModal() (handleEvent's turnModal_ dismiss
    // branch calls it on every dismiss). Up to 3 entries per half
    // transition: the ending side's arrival modal, the handover modal, the
    // new side's arrival modal (any of the two arrival slots may be
    // absent). Empty queue = nothing left to show -> openNextModal() runs
    // the tail `modalQueuePurpose_` selects instead of opening a modal.
    std::deque<std::string> modalQueue_;
    // Stage 6 Task 10 Commit D: which drain tail openNextModal() runs once
    // modalQueue_ empties -- kHalfTransition (the original, default
    // behavior: auto-select + camera-center) or kAttackResult
    // (presentAttackResult's own sequences: do nothing further, the
    // player's selection/camera stay exactly where they were).
    enum class ModalQueuePurpose { kHalfTransition, kAttackResult };
    ModalQueuePurpose modalQueuePurpose_ = ModalQueuePurpose::kHalfTransition;
    // Pass-4 item 3: the aligned ModalTable for the TERMINAL (result) modal of a
    // kAttackResult sequence -- presentAttackResult builds it, and openNextModal
    // attaches it (NoticeBox::setTable) to the last queued entry, which is always
    // the result modal (any retreat-notice / leader-replacement modals precede
    // it and render as plain wrapped text). Reset once attached.
    std::optional<ModalTable> pendingAttackTable_;
    // Set by openNextModal() whenever the message it just opened ISN'T the
    // cached handover text (turnModalMessage_ already tracks that one) --
    // i.e. this is "the last ARRIVAL modal shown" (arrivalModalMessage()
    // test seam, above), readable before AND after that modal dismisses.
    // Empty until the first one ever shows; overwritten by a second arrival
    // modal in the same half-transition (the ending-side and new-side
    // arrival texts are never both needed simultaneously by a test -- each
    // is checked right when it becomes current, matching the existing
    // per-modal-step assertion pattern this file's tests already use).
    std::string arrivalModalMessage_;

    // Stage 6 Task 8.5: the shared supply-ladder modal (rest order + end-
    // turn bulk pass, orders.h's own "same ladder widget, build it once"
    // brief). `resupplyModalStyle_` declared BEFORE `resupplyModal_` for the
    // same borrowed-pointer lifetime reason as turnModalStyle_/turnModal_
    // above. `pendingResupply_` says which order to actually apply once the
    // modal confirms (handleEvent's own dismiss branch) -- kNone when no
    // modal is open.
    enum class PendingResupply { kNone, kRest, kBulk };
    WoodStyle resupplyModalStyle_;
    std::unique_ptr<ResupplyModal> resupplyModal_;
    PendingResupply pendingResupply_ = PendingResupply::kNone;

    // Edge-scroll (update(dt)): last known mouse position from MouseMove
    // (-1,-1 = none yet, so a screen that never sees a MouseMove never edge-
    // scrolls), and the accumulator driving the placeholder cadence — see
    // battle_screen.cpp's update() for the UNPINNED-cadence citation
    // (input_EdgeScrollTick 004d2eb0's real throttle is a Prefs-scrollSpeed-
    // driven delay this port doesn't wire up yet).
    int mouseX_ = -1, mouseY_ = -1;
    double edgeScrollAccum_ = 0.0;

    // Stage 6 Task 13: the active mid-battle/endgame overlay (nullptr = normal
    // battle). `pendingOverlay_` is the deferred transition a route callback
    // requested, applied by applyOverlayTransition() after the overlay's own
    // handleEvent returns. `battlePalette_` snapshots the battle's master
    // palette (MAINSCRN/NMAINSCR, set in enter()) so closing an overlay -- which
    // installs its own full-screen backdrop palette -- restores the battle's
    // colors without reloading its assets.
    std::unique_ptr<Screen> overlay_;
    OverlayTransition pendingOverlay_ = OverlayTransition::kNone;
    std::array<Color, 256> battlePalette_{};

    // Stage 6 Task 14: the top drop-down menu bar (menu.md menu 102). Hidden by
    // default (the port's normal look; the HUD "Toggle the Menu Bar" button
    // shows it). laid out in enter() once ctx.menuFont exists.
    MenuBar menuBar_;
    // Display > "Show Victory Point Locations" (menu_cmd::kShowVpLocations).
    // Gates renderUnits' captured-hex VP flag. Default true = the always-on
    // Stage 6 Task 12 rendering; the menu item toggles it. NOTE (honest
    // deferral): this gates the existing OWNED-hex flag, the closest VP
    // rendering the port has -- NOT an all-objective-locations overlay (the
    // original item's fuller intent, unrendered here). Default-checked
    // diverges from menu.md's default-unchecked so toggling never hides the
    // gameplay-important ownership flags by surprise; flagged for Task 15.
    bool showVpLocations_ = true;
    // Exit / New confirm modal (menu.md: both gate on FUN_00483e50 before
    // abandoning the battle). Both show the SAME verbatim prompt (string id 214,
    // "Do you wish to abort the game in progress?"), but the Yes routing DIVERGES
    // by which item opened it (confirmModalCommand_): File->New returns to the
    // MAIN MENU, File->Exit quits the whole application (ctx.quitRequested) --
    // both oracle-pinned in the T15 live session. Wood-styled via turnModalStyle_
    // (resolved in enter(); same borrowed-pointer lifetime contract as
    // turnModal_).
    std::unique_ptr<ConfirmModal> confirmModal_;
    // Which menu command (menu_cmd::kNew or kExit) opened confirmModal_, so the
    // Yes branch can route New->menu vs Exit->quit.
    int confirmModalCommand_ = 0;

    // Wave 5 Task M: the combat-choice modal (Arm A/B, openStackChoiceModal's
    // own citation). Wood-styled via turnModalStyle_, same borrowed-pointer
    // lifetime contract as confirmModal_ above -- input_.pendingStackChoiceAttack()
    // is the single source of truth for WHICH dialog/pending attack this
    // answers; this widget only carries the two-button UI state.
    std::unique_ptr<ConfirmModal> stackChoiceModal_;
};

}  // namespace cwg2
