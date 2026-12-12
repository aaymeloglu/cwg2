#pragma once

#include <array>
#include <functional>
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
#include "ui/map_reports.h"
#include "battle/map_renderer.h"
#include "battle/modifier_cells.h"
#include "battle/tile_set.h"
#include "battle/unit_sprites.h"
#include "gamedata/aiprefs.h"
#include "gamedata/soundfx.h"
#include "gamedata/spread.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"
#include "gamedata/videotable.h"
#include "rules/movement.h"
#include "rules/orders.h"
#include "rules/presentation.h"
#include "rules/rout_flight.h"
#include "rules/rng.h"
#include "rules/turn.h"
#include "shell/confirm_modal.h"
#include "shell/notice.h"
#include "shell/prefs.h"  // MusicMode -- battleMusicList's own arm selector
#include "shell/resupply_modal.h"
#include "shell/save_file.h"  // SaveGame, AiPlan -- buildSaveGame()/BattleScreenRestore (Stage 9 Task 3)
#include "shell/screen.h"
#include "shell/screens/battle_title.h"
#include "shell/screens/battle_hud.h"
#include "shell/screens/battle_screen_restore.h"  // BattleScreenRestore (Stage 9 T5: own header now)
#include "shell/button_press_flash.h"
#include "shell/screens/report_screen.h"
#include "shell/screens/unit_cycle.h"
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
    // The model is fully loaded before entry. Combat and AI have separate
    // RNG streams (re/notes/rng.md); explicit seeds support reproducible runs.
    // A restore bundle must contain both valid streams or construction throws.
    // AI plan history is installed when enter() creates the driver.
    // SaveGame (save_file.h) is the full disk image; BattleScreenRestore is the narrowed ctor bundle (S9-5).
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
    std::string windowTitle(AppContext& ctx) override {
        if (overlay_) return overlay_->windowTitle(ctx);
        return title_.format(ctx.paths, model_);
    }
    void enter(AppContext&) override;
    void handleEvent(AppContext&, const UiEvent&) override;
    void update(AppContext&, double dtSeconds) override;
    void render(AppContext&, IndexedFramebuffer&) override;
    // battlefield.md "Animation / palette": no shimmer/cycling observed
    // anywhere on the battle screen.
    bool wantsPaletteCycle() const override { return false; }

    // --- Observers and production-driven seams ---
    // Test-ONLY seams live in BattleScreenTestApi (battle_screen_test_api.h,
    // QUALITY-LEDGER S7-9); what stays here is read by production code too
    // (AiTurnDriver, main.cpp's dev CLI, attack_grind) or is a plain observer.
    friend struct BattleScreenTestApi;
    const BattleModel& model() const { return model_; }
    // The composed turn-modal text ("<Side> Commander: ..." \n "Turn 1 out
    // of N"), cached independent of the modal's own lifetime so a test can
    // assert on it before AND after dismiss.
    const std::string& turnModalMessage() const { return turnModalMessage_; }
    // Thin wrapper over the S10-5 fold's single owner (openModal_) -- kept so
    // no existing test call site needs to change.
    bool turnModalOpen() const { return openModal_ == ModalKind::kTurn; }
    // The most recently shown queued modal's text other than the handover (an arrival, a retreat or
    // rout notice, the result modal), cached the same way turnModalMessage_ is -- readable before AND
    // after that modal dismisses. Empty until the first one ever shows.
    const std::string& lastQueuedModalMessage() const { return lastQueuedModalMessage_; }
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
    // Rebel(16); the caller passes campaignSideFlag(), which is both
    // (playBattleMusic, #159). `MusicMode::Alternate`/`::Random` therefore need no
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
    static std::vector<std::string> battleMusicList(bool night, int side, MusicMode music);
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
    // A pending board exit (#76) opens its modal here as on a click.
    OrderResult devIssueMove(int toCol, int toRow);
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
    // Stage 11 Task 5: shares handleEvent's left-click dispatch
    // (dispatchAttackOutcome), so every pending branch opens here exactly as
    // on a click -- e.g. a HUMAN indirect battery aimed at an empty hex opens
    // the Stage 14 consent modal; the AI's own calls never stash.
    AttackResult devIssueAttack(AppContext& ctx, int toCol, int toRow);
    bool moveAnimating() const { return moveAnim_.has_value(); }
    bool undoEmpty() const { return undo_.empty(); }
    // Stage 6 playtest pass 4 (item 5): the move-and-attack shading set
    // (which enemy hexes render UNSHADED) -- AiTurnDriver's target scan too.
    const std::unordered_set<int>* devAttackRangePtr() const { return input_.attackRangePtr(); }
    // Stage 6 Task 8.5 dev/test seams, same class of flag as devIssueMove.
    OrderResult devIssueFormationToggle() { return input_.issueFormationToggle(); }
    // The AI's Dig In: 00476e60 case 4 submits tier 0x411 (Full) with no ladder (476f22).
    OrderResult devIssueDigIn() { return input_.issueDigIn(SupplyTier::kFull); }
    void devOpenRestModal() { openUnitResupplyModal(PendingResupply::kRest); }
    // Selects `hexId`'s first occupant directly (bypassing pixelToHex) --
    // main.cpp's --select dev flag has hex coordinates, not screen pixels,
    // and needs to pick a SPECIFIC unit (e.g. a cavalry unit for the
    // dismount screenshot) rather than whatever auto-select's own org/class
    // priority scan lands on. No-op (false) on an empty hex.
    bool devSelectHex(int hexId) {
        const std::vector<int>& occ = model_.state.unitsAt(hexId);
        if (occ.empty() || !model_.state.unitVisible(occ.front())) return false;
        model_.selectedUnit = occ[0];
        input_.noteSelection(model_.state.units[size_t(occ[0])].side, occ[0]);
        input_.recomputeMoveRange();
        return true;
    }
    // Stage 6 Task 13: a mid-battle/endgame overlay (Command Tent, casualty or
    // endgame report, objectives briefing) is open over the battle.
    bool overlayOpen() const { return overlay_ != nullptr; }
    // Stage 39: the battle's grade from openEndgameReport, from endSide()'s perspective; nullopt until the
    // battle ends. Lane A's headless driver (#176) reads it.
    const std::optional<BattleGrade>& endGrade() const { return endGrade_; }
    // The side the grade is from (resultSideFlag() at the end), valid once endGrade() is set.
    int endSide() const { return endSide_; }
    // Stage 40: the ended battle as the campaign parks it at the result screen's second click
    // (pins-interlude §1): the state, a copy of the gameplay Rng, and the hospital pass's inputs from
    // this battle's scenario. The headless driver (#176) parks the same.
    EndedBattle endedBattle() const;
    // Stage 6 Task 14 test/dev seams: the menu bar (assert the pinned tree,
    // visibility, dispatch) and the Exit/New confirm modal.
    const MenuBar& menuBar() const { return menuBar_; }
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
    bool resupplyModalOpen() const { return openModal_ == ModalKind::kResupply; }
    const ResupplyModal* resupplyModal() const { return resupplyModal_.get(); }
    // The ladder is open and its OK is flashing (#280): input is held, and update() finishes the flash.
    bool resupplyOkFlashing() const { return resupplyModalOpen() && resupplyModal_->okPressActive(); }

    // ---- Stage 7 Task 14/15: AI turn driver seams --------------------------
    // Which side(s) the computer plays (BattleScreenTestApi::setAiSide is
    // the dev/test-only writer); the REAL vs-AI entry point is
    // ScenarioSelectScreen's START handler (Task 15), which sets
    // model_.state.aiControlled BEFORE this screen is even constructed -- enter()
    // reads it once, below, to decide whether to build aiDriver_ at all. ai.md "Seat encoding": the per-half
    // g_AiAutoPlay recompute this array replaces is mirrored not by caching
    // a boolean, but by update() reading `model_.state.aiControlled[currentSide]`
    // FRESH every frame (see update()'s own citation) -- currentSide already
    // flips at half boundaries via the existing turn machinery, so indexing
    // this fixed per-side array by the live currentSide reproduces the
    // original's per-half recompute for free, for the one-AI-seat case the
    // owner scoped this task to (CvC, aiControlled=={true,true}, is
    // unreachable from any wired entry point today).
    bool aiControlled(int side) const {
        return (side == 0 || side == 1) && model_.state.aiControlled[size_t(side)];
    }
    // Selects `stateUnitIdx` DIRECTLY (unlike devSelectHex's "first occupant
    // of a hex") -- AiTurnDriver's own orders name an exact unit (a stacked
    // hex may hold more than one), so it needs the precise-index analogue of
    // devSelectHex/right-click-select rather than a hex-based lookup. false
    // (no selection change) on an invalid index or a dead (men<=0) unit.
    bool aiSelectUnit(int stateUnitIdx) {
        if (stateUnitIdx < 0 || size_t(stateUnitIdx) >= model_.state.units.size()) return false;
        if (model_.state.units[size_t(stateUnitIdx)].men <= 0) return false;
        selectUnit(stateUnitIdx);
        return true;
    }
    // ai_DrlIsUnitSelectable (00475930), the test 00475b00 makes at 475bf2 before its 475c36 routed rewrite.
    bool aiUnitSelectable(int unitIdx) const;
    // The computer's Rally of `unitIdx` (order 0x47 after its select; #302): the panel click's Rally with
    // the computer's answers and no window. See the definition.
    void aiRally(AppContext& ctx, int unitIdx);
    // The move-range cache (hexId -> MP cost) for whatever's currently
    // selected -- devAttackRangePtr's own sibling, same narrow-dev-seam
    // rationale, needed by AiTurnDriver's own "closest reachable hex toward
    // an out-of-range target" fallback (the port's own stand-in for
    // ai_DrlProcessOrderMessage's state_RecomputeMoveRange/ExtractMovePath
    // "walk toward the target" machinery, ai.md's own citation).
    const std::unordered_map<int, int>* devMoveRangePtr() const { return input_.moveRangePtr(); }
    // The computer's Rest (AiTurnDriver; ai.md's Rest arm, tier 0x411): the 'R' command without the
    // ladder, which a computer half never opens (FUN_00483e50's silent auto-answer). `tier` is the
    // caller's (kFull for the AI).
    OrderResult devIssueRest(AppContext& ctx, SupplyTier tier) { return input_.issueRest(tier, ctx.holdAudio); }
    // The bulk end-turn resupply pass, applied DIRECTLY -- the SAME
    // endTurnBulkResupply call endTurn()'s own modal confirm-handler makes,
    // without ever building/showing that modal. AiTurnDriver's own
    // finishEndTurn-not-endTurn citation: "bulk-resupply at AI end-turn
    // resolves silently" -- this is the "resolves" half (the effect still
    // happens), devFinishEndTurn below is the "silently" half (no modal
    // wrapper, no bulk-resupply PREVIEW dialog).
    BulkResupplyResult devApplyBulkResupply(AppContext& /*ctx*/, SupplyTier tier) {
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
        // the real Prefs::difficulty + turn-schedule boost
        // (BattleScreenInput::statRollInputsForRules, the same read devIssueRest
        // above shares).
        sweepIdleUnitsForAutoRest(model_.state, model_.state.currentSide, unitTypes_, weapons_, model_.set.map,
                                  tileInfo_, terrFx_, transFx_, tier, input_.statRollInputsForRules());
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
    // ai_turn_driver.h's own "str-656" citation). hud_.setStatusText: a
    // direct bar write that also drops a latched panel hint (#144), into the
    // SAME messageText() lane the human's own mouse-hover map
    // hint and rejectHint()'s own rejection hint already share
    // (BattleScreenInput's own citations) -- non-blocking, pure text, no
    // modal. AiTurnDriver is the only caller. handleEvent's own MouseMove
    // branch skips recomputing the hover hint from mapHint() while
    // aiControlsCurrentSide() is true (this method's own sibling gate,
    // right there), so nothing here gets stomped mid-half by the human's
    // own idle mouse movement while just watching the AI's half play out.
    void devSetAiStatusHint(const std::string& text) { hud_.setStatusText(text); }

    // Captures state (including stack order), both RNG streams, AI history
    // and seat/selection settings. The save UI supplies scenarioStem and
    // displayName before writing; this snapshot alone is not a loadable file.
    SaveGame buildSaveGame() const;

    // Stage 39 B1: what a finished campaign battle records, 00430da0's accumulation (killed
    // [7d0f70], wounded [7d0f78], VP [7d0fb0]) and 004aa710's history row (the scenario's
    // full_filename and the side-absolute .BTL column, pins-flow.md §2, §3.6).
    struct CampaignBattleResult {
        std::string fullName;
        int column = 3;
        std::array<int, 2> killed{}, wounded{}, vp{};
    };
    // The two campaign calls a battle end makes: recordBattle (rules/campaign_run.h) when the result
    // screen opens, continueCampaign (shell/campaign_flow.h) on its second click. Production uses the
    // real functions; BattleScreenTestApi swaps them to observe the calls.
    struct CampaignCalls {
        std::function<void(CampaignRun&, const CampaignBattleResult&)> record;
        std::function<void(AppContext&, int column)> advance;
        // Reads and clears the restored run's "resume at the result screen" flag (lane A's
        // CampaignRun::resumeAtResult, set from a 651 save's CampaignSave::atBattleEnd).
        std::function<bool(CampaignRun&)> takeResumeAtResult;
    };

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
    // Select Next / Previous Unit (0x9c77 / 0x9c78): the queue's pick, selected and centred.
    void cycleSelection(UnitCycle::Step step);
    // Skip Unit (0x9c9e, 0044a5d0): flags the selection done, then Select Next Unit.
    void skipUnit(AppContext& ctx);
    // #165: issues the Skip an order's tail asked for (BattleScreenInput::pendingAutoSkip) once no
    // modal or move animation is in the way.
    void settleAutoSelect(AppContext& ctx);
    // Select `unitIdx` as the shell's funnel does: model selection, panel (noteSelection), move shading.
    void selectUnit(int unitIdx);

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
        return model_.state.aiControlled[size_t(model_.state.currentSide)];
    }
    // #137, input_CanHumanAct (004869b0(1)): refuses an AI half unless it is
    // the half of g_LocalPlayerSide. DEVIATION (#252; deviations.md row 30): only
    // modem, net and binary-save-load code write that side, so in single-player
    // it stays 0 and the original refuses only side 1's AI half. The port refuses
    // every AI half. With both sides AI, side 0's half passes, as in the original.
    bool panelClicksRefused() const {
        const auto& ai = model_.state.aiControlled;
        if (!aiControlsCurrentSide()) return false;
        return !(ai[0] && ai[1] && model_.state.currentSide == 0);
    }
    // Both seats human: the original's game type 3.
    bool hotseat() const {
        const auto& ai = model_.state.aiControlled;
        return !ai[0] && !ai[1];
    }
    // g_CampaignSideFlag [0x4ed15c]: the side picked at setup (004d72d0, 004d7fb0; a campaign's side,
    // 0045a550), except in hotseat, where 004bf710 sets it to the current player at every half start
    // (4bf856..4bf864), the load's first one included. The Armory, the day music and the two menu
    // gates below key on it (pins-s48-shell.md §1).
    int campaignSideFlag() const { return model_.state.viewerSide(); }
    // g_CampaignSideFlag when the result screen (0042d020, 004306e0, 00430fc0) reads it. Every end runs
    // 004c0800 from 004bf710 with the second-half player current and the flag written: 004c0750 (4bf80f)
    // only in the 0x3a1 arm, before the flip; 4bf88a only after the 0x3a0 arm's flip (4bf7f0/4bf7f7) and the
    // flag write (4bf864), since after a 0x3a1 advance 004c0750 has just found both sides alive. So in
    // hotseat it is the second-half player whoever ended the battle, which campaignSideFlag() at the port's
    // own end points (a first half's End Turn or board exit, before any flip) is not (#259;
    // pins-s53-result.md §1).
    int resultSideFlag() const { return hotseat() ? 1 - model_.state.firstPlayer : model_.playerSide; }
    // Menu commands 0x9c74 Command Tent (004d03b0, 4d0a7e..4d0a9b, #246) and 0x9cd8 Weapon Purchase
    // (4d22f3: 00486980(1), 486980..486994): g_CampaignSideFlag == g_CurrentPlayer, then 004869b0(1)
    // (panelClicksRefused, deviation 30). So they open on the human's half only vs the AI, on the
    // picked side's half with both sides AI when that side is 0, and on every half in hotseat.
    bool campaignSideMenuRefused() const {
        return model_.state.currentSide != campaignSideFlag() || panelClicksRefused();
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
    // The HUD's buttons (#255). Each caller's gate first, then audio_PlayButtonFeedback (00485090):
    // Butpress (not for Formation, zone 0x357), the pressed sprite, and the action 120 ms later
    // (ButtonPressFlash). A refused press is silent and unflashed.
    // pressHudButton: the strip's click dispatch; false when the click is on no wired button.
    bool pressHudButton(const UiEvent& e);
    // ButtonBar1's zone 0x355 / 0x356 / 0x357 (004bad20), from a click, or from the menu items and the
    // D, R and F keys (menu ids 0x9c97/8/9 post the zone to ButtonBar1, 004d03b0:413-438).
    void pressButtonBar1(int index);
    void startButtonPress(int index, ButtonPressFlash::Effect effect, bool classTwoDigIn = false);
    // update()'s share while a press is in flight: the clock, the sprite, then the action and the
    // input that arrived meanwhile.
    void advanceButtonPress(AppContext& ctx, double dtSeconds);
    // A finished flash's tail, shared by the HUD buttons and the ladder's OK: the action, wrapped as
    // handleEvent wraps an event, then the input held during the flash.
    void finishPress(AppContext& ctx, const ButtonPressFlash::Effect& action, const std::vector<UiEvent>& held);
    // Undo, 0x9cc3 (the Undo button's action).
    void undoLastOrder();
    // The body of handleEvent: the modal, menu, key and mouse routing.
    void routeEvent(AppContext& ctx, const UiEvent& e);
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
    bool anyModalOpen() const { return openModal_ != ModalKind::kNone || overlay_ != nullptr; }
    // Stage 9 Task 4: model_.set.manifestPath's stem, or nullopt + a shown
    // notice if empty -- a hand-built test/dev fixture ScenarioSet (never
    // routed through loadScenarioSet, game_set.h's own citation) has no
    // scenario identity to save against; refusing here (coordinator ruling)
    // keeps an unloadable, unidentified save from ever reaching disk.
    std::optional<std::string> requireScenarioStem(AppContext& ctx) const;
    // The overlay route a callback requests (pendingOverlay_; see the overlay section below).
    enum class OverlayTransition { kNone, kClose, kOpenTent, kOpenCasualty, kOpenObjectives, kOpenResult, kOpenArmory };
    // Stage 9 Task 4: Save As AND the unnamed-quick-save fallback both land
    // here -- builds the live SaveGame snapshot (buildSaveGame() +
    // scenarioStem), then opens LoadSaveShellScreen in Save mode as this
    // screen's own overlay_ (NOT a phase transition -- ctx.screens->
    // requestPhase(GamePhase::LoadSaveShell) would destroy model_/rng_/
    // undo_ before the shell screen could ever read them; overlay_ is the
    // established "keep the battle alive underneath" seam, battle_screen.h's
    // own Task 13 citation on Command Tent/Report). No-op (refuses via
    // requireScenarioStem's own notice) if the scenario has no identity.
    // `onClose` is the overlay transition the panel's dismiss requests (a save or a cancel alike): kClose
    // back to the battle, or kOpenResult after the campaign battle-end prompt. Returns false when the
    // panel did not open.
    bool openSaveAs(AppContext& ctx, OverlayTransition onClose = OverlayTransition::kClose);
    // The live save snapshot both Save and Save As write: buildSaveGame() + the scenario stem + the
    // campaign in progress. nullopt (after requireScenarioStem's notice) when the battle has no identity.
    std::optional<SaveGame> snapshotForSave(AppContext& ctx) const;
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

    // Stage 36 (#146, re/notes/night-reload.md): the day or night art set -- the
    // MAINSCRN/NMAINSCR palette and everything resolved against it (battlePalette_,
    // the styles, menuBar_, chrome_), tiles_, mods_, mapBits_ -- and model_.night.
    // Loads into locals first -- the palette, modifier and mapbits sheets, and every
    // HEX page the map draws -- so a missing file throws before anything changes; then
    // assigns the members in place, so renderer_'s and hud_'s references stay valid.
    // Needs tileInfo_. Called by enter() and at a day/night crossing (finishEndTurn).
    void loadPeriodArt(AppContext& ctx, bool night);
    // The battle music for `night`, campaignSideFlag() and the Options pref (battleMusicList).
    // An unchanged list keeps playing (004aff71). Called by enter(), on an overlay's close and on
    // every advance (004bfc96), after any art reload. `sameId`: the advance stayed in the period, so
    // a changed list takes over at the playing tune's end (MusicPlayer::continueWithList).
    void playBattleMusic(AppContext& ctx, bool night, bool sameId = false);

    // Stage 6 Task 13: the mid-battle / endgame overlay screens (Command Tent,
    // casualty report, endgame report, objectives briefing). Owned here rather
    // than swapped in as a ScreenManager phase precisely so the live
    // BattleState survives underneath -- every mid-battle route returns to the
    // tent or the battle; only the endgame report routes onward (to the main
    // menu, or on through the campaign). While `overlay_` is set it swallows every event and paints over
    // the battle. Route callbacks defer their transition through
    // `pendingOverlay_` (applied AFTER the active overlay's handleEvent
    // returns) so a callback never reassigns `overlay_` out from under its own
    // running method.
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
    // Stage 42: the mid-battle, view-only Armory (pins-armory-screen.md §6.2-6.3), over a copy of the
    // battle's org table with its fight marks rebuilt (rebuildFightFlags, plan ruling 7). From the tent
    // its done returns to the tent; from Ctrl-W (kWeaponPurchase) to the battle.
    void openArmory(AppContext& ctx, OverlayTransition returnTo = OverlayTransition::kOpenTent);
    // Stage 51 (#193): the battle menu's Hospital Report (0x9cd9, Ctrl-H), campaign only: the 0x3d8
    // report over the battle, showing the last interlude's text; done returns to the battle.
    void openHospitalReport(AppContext& ctx);
    // Battle end (finishEndTurn's checkBattleEnd, a board exit that empties a side): grades the
    // battle, then, in a campaign, the string-651 save prompt (004c0800, pins-screens.md §2.11), else
    // the result screen directly. `end` supplies the win/lose reason for the turn-efficiency nudge;
    // `totalTurns` is ui_ComputeTotalTurns()'s port.
    void openEndgameReport(AppContext& ctx, const BattleEndResult& end, int totalTurns);
    // The per-battle result screen (0x3d7, 0042d020). In a campaign it records the battle once (its
    // WM_CREATE runs 00430da0, after the 651 save) and its second click continues the campaign;
    // standalone, the second click returns to the main menu.
    void openResultScreen(AppContext& ctx);
    // Sets endSide_ (resultSideFlag()) and endGrade_/endTotalTurns_ for `end` (00430da0's grade, from
    // endSide_'s perspective, which the result screen's art, music, cursor and text key on).
    // Stage 42: also endYearIndex_, the Armory's year at this turn (yearIndexAtTurn).
    void gradeBattle(const GameDataPaths& paths, const BattleEndResult& end, int totalTurns);
    // The campaign record of the graded battle (endGrade_ must be set).
    CampaignBattleResult campaignBattleResult() const;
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
    // (every subsequent half). The half-start rally sweep's flights (sweepRoutFlights_: voice and camera)
    // and 00497760 notices (sweepRoutNotices_) go between (2) and (3): the sweep runs after the handover
    // and before the new side's arrivals (#80, #261).
    // When the sweep emptied the new side (`result.battleEnd`, #83) there is no (3): the queue (the
    // handover only on a human half, #236) opens the endgame report when dismissed, or the report
    // opens at once when it is empty.
    void beginHalfModalSequence(AppContext& ctx, const EndHalfResult& result);
    // Queues 00497760's notices, in order, with their titles (rules/presentation.h routNoticeTitle/Body).
    void queueRoutNotices(const std::vector<RoutNotice>& notices);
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
    // lastQueuedModalMessage_ (the test seam) whenever the popped message is
    // not the cached handover text.
    void openNextModal();
    // Presents and pops the flight entries at modalQueue_'s front (#261), so the queue's front is a box
    // or the queue is empty. A flight entry is never first in a sequence (the handover or the ending
    // side's arrivals precede it) except on a sweep end with no handover, so the two callers are the box's
    // dismissal (onTurnModalDismissed) and that sweep end (beginHalfModalSequence).
    void runQueuedFlights();

    // The Rest or Dig In button's order after its feedback (004bad20, #281): the "Enter amount to
    // resupply" ladder (004bc7c0 with -1) when rules::resupplyLadderAsked, else the order at tier No
    // (0x414) at once. A class-2 Dig In asks no ladder (4baed2..4baf22: tier 0, works flag 1; #87).
    // `order` is kRest or kDigIn. PendingResupply also names the end turn's bulk ladder (pendingResupply_).
    enum class PendingResupply { kNone, kRest, kDigIn, kBulk };
    void orderWithResupply(AppContext& ctx, PendingResupply order);
    // The order itself at `tier`: Dig In through input_.issueDigIn, Rest through input_.issueRest. A refused
    // Rest (only an unaffordable tier: the button pre-checked) shows its hint.
    void applyResupplyOrder(AppContext& ctx, PendingResupply order, SupplyTier tier);
    // The ladder for `order`: input_.prepareRestModal() validates the selection and computes the
    // pool/ladder; this wraps them in the shared ResupplyModal widget (also endTurn's bulk ladder).
    // No-op if no own-side unit is selected.
    void openUnitResupplyModal(PendingResupply order);
    // Wave 5 Task M: builds stackChoiceModal_ from input_.pendingStackChoiceAttack()
    // (no-op if unset). string_2 entries 23/24 (verbatim, re/export-resources/
    // string_2.txt) and string_16 entries 247-250 (button labels) -- the
    // oracle screenshot's own pinned layout for Arm A ("Both Units" LEFT,
    // "Just Artillery" RIGHT); Arm B mirrors it (own citation, corroborated
    // by FUN_0047d0b0's own button-table declaration parity, both dialogs
    // sharing the SAME first-button-is-"Just Artillery" shape). Wood-styled
    // via turnModalStyle_, same borrowed-pointer contract as confirmModal_.
    void openStackChoiceModal();
    // Stage 10 Task 12: the unit-panel click's own dispatch entry point
    // (PC_UNIT1 -> input_HandleUnitActionClick, battle_hud.h's own
    // modeIconClicked citation). input_.prepareManualRally() (no-op nullopt --
    // not routed/not own-side) is this method's own gate; a resolved plan's
    // refusal (kNotEnoughMp/kInsufficientMorale) surfaces as a notice
    // (ctx.screens->showNotice, string 199/format 201) with NO modal opened;
    // a clean plan (kNone) opens rallyModal_ with the confirm text (format
    // 202 on a plan that will succeed, 204 -- unit name -- on one that
    // won't) and stashes the resolved request on pendingManualRally_ for
    // handleEvent's own Yes/No branch to commit.
    // Returns false iff `prepareManualRally()` found no gesture at all (not
    // routed / not this side's own selection) -- Stage 11 Task 5: the panel-
    // click dispatch (handleEvent) falls through to input_.toggleCharge() on
    // false, since a routed unit's own panel click is ALWAYS the Rally
    // gesture, never the Charge arm gesture (orders.md's own Flow step 1
    // "the NON-routed branch, entered only once the routed/Rally branch has
    // already been ruled out"). Every other outcome (a refusal notice or the
    // confirm modal opening) returns true.
    bool handleManualRallyClick(AppContext& ctx);

    // ---- Stage 11 Task 5a: one modal-owner fold (ledger S10-5) -------------
    // Before this fold, a BattleScreen modal had FOUR non-compiler-enforced
    // touch points -- its own unique_ptr member, the anyModalOpen()/update()
    // gate list, a dedicated `if (xModal_) {...}` block in handleEvent, and a
    // line in render() -- and Stage 10 Task 12 missed the render() one; only
    // the owner's own playtest caught the frozen screen (QUALITY-LEDGER.md
    // S10-5). Now there is ONE owner: `openModal_` says WHICH purpose is open
    // (kTurn/kResupply/kConfirm/kStackChoice/kRally), and the open widget
    // lives in whichever of the three widget-typed slots its purpose uses
    // (turnModal_/resupplyModal_/confirmModal_, declared further down,
    // beside their WoodStyle -- confirmModal_ is shared by kConfirm/
    // kStackChoice/kRally, which is safe because at most one modal is ever
    // open at a time: every prior opener already ran only when the others
    // were structurally unreachable, per handleEvent's own dispatch order).
    // A new modal now needs exactly ONE new ModalKind case (handleEvent's
    // switch below, dispatched to a named onXDismissed handler) + one case in
    // renderOpenModal() -- not four independent sites a future Task 12 could
    // half-do again. kCharge (Stage 11 Task 5) is the first modal to go
    // THROUGH this fold rather than being folded IN by it -- see
    // openChargeModal()/onChargeModalDismissed() below; kIndirectFire (Stage
    // 14 #10) is the second.
    enum class ModalKind {
        kNone, kTurn, kResupply, kConfirm, kStackChoice, kRally, kCharge, kIndirectFire, kFlankWarning,
        kBoardExit, kCampaignSave
    };
    // Sets the slot AND openModal_ together (and applies the shared
    // turnModalStyle_/resupplyModalStyle_ styling each caller used to repeat)
    // so a new modal can never set one without the other. `kind` distinguishes
    // WHICH confirm-shaped modal openConfirmModal is opening (the ConfirmModal
    // widget/API is identical across all three purposes; only the dismiss
    // handling differs).
    void openTurnModal(std::unique_ptr<NoticeBox> modal);
    void openResupplyModal(std::unique_ptr<ResupplyModal> modal);
    void openConfirmModal(ModalKind kind, std::unique_ptr<ConfirmModal> modal);
    // Resets whichever slot openModal_ currently names (a no-op if kNone) and
    // sets openModal_ back to kNone -- the single place that must know the
    // slot<->kind mapping, mirrored by renderOpenModal() below.
    void closeModal();
    // render()'s own single call site for whichever slot is open -- the
    // render-touch-point half of the fold (S10-5's own missed site).
    void renderOpenModal(AppContext& ctx, IndexedFramebuffer& fb);
    // The five dismiss handlers below are the exact prior per-modal
    // `handleEvent` bodies (Stage 6/7/9/10's own per-modal citations, kept at
    // each definition), only moved into named methods so handleEvent's switch
    // can dispatch to them by name instead of inlining five separate `if`
    // blocks.
    void onTurnModalDismissed(AppContext& ctx);
    void onConfirmModalDismissed(AppContext& ctx);
    void onStackChoiceModalDismissed(AppContext& ctx);
    void onRallyModalDismissed(AppContext& ctx);
    // A resolved Rally's 'Y' / 'B' (rules::commitManualRally) and the order's tail, for the panel click's Yes
    // and the computer's. `showResult`: the 'Y' result notice (format 203), which the computer's half never
    // shows (aiRally).
    void commitRally(AppContext& ctx, const BattleScreenInput::ManualRallyRequest& req, bool showResult);
    void onResupplyModalDismissed(AppContext& ctx);
    // Ticks the ladder's OK flash (#280); once it confirms, closes the ladder and handles the input held
    // during the flash.
    void advanceResupplyOkPress(AppContext& ctx, double dtSeconds);
    // Stage 11 Task 5: the Charge confirm (orders.md "1b. Charge" §5, string
    // id 37/title 387) -- opened when input_.pendingChargeAttack() is set
    // (handleMapLeftClick/onStackChoiceModalDismissed/devIssueAttack's own
    // three-way dispatch citations), formatted with the plan's own cost
    // (kChargeConfirmFormat's one %d). onChargeModalDismissed replays via
    // input_.resolvePendingChargeAttack(yes) -- Yes commits the
    // ALREADY-RESOLVED plan (rules::planCharge draws no RNG, orders.h's own
    // citation) and logs a CHARGE| line on success; No leaves state
    // untouched and plays No_sir (00464a70 returns code 5).
    void openChargeModal();
    void onChargeModalDismissed(AppContext& ctx);
    // Stage 14 #10: the empty-hex indirect-fire consent -- FUN_00483e50(0x77,
    // 3, 4, "" /*DAT_004ed22c*/, string 407): empty title, Yes/No, opened when
    // input_.pendingIndirectFire() is set. Both answers roll (00490430:90-108);
    // No is then silent (code 10), Yes resolves through the stack-choice /
    // presentAttackResult dispatch.
    void openIndirectFireModal();
    void onIndirectFireModalDismissed(AppContext& ctx);
    // The melee flank-probe consent -- FUN_00483e50(0x65, 3, 4, title string 383
    // "WARNING", string 10), opened when input_.pendingFlankConfirm() is set. Yes resumes
    // the accepted plan through dispatchAttackOutcome; No is code -1 (No_sir, already played).
    void openFlankWarningModal();
    // #76: the board-exit offer, modal 0x76 -- 00483e50(0x76, 3, 4, "", string 406 with the hex's
    // live list8[side]), opened when input_.pendingBoardExit() is set after a move (a map left-click
    // or devIssueMove). Yes applies 'E' (rules/board_exit.h). The original asks after the last step's
    // relocation; the port opens it at once, over the move animation, which keeps walking under it
    // (QUALITY-LEDGER S38-6: open it when the walk ends).
    void openBoardExitModal();
    void onBoardExitModalDismissed(AppContext& ctx);
    // Stage 39 B1: the campaign battle-end save prompt, modal 0x66 -- 00483e50(0x66, 3, 4, "", string
    // 651), empty title, Yes/No. Yes opens Save As, and the panel's close (a save, a cancel, a failed
    // write) opens the result screen, as 0x9ccf's push of 0x3d7 sits outside both save branches; No
    // opens the result screen.
    void onCampaignSaveModalDismissed(AppContext& ctx);
    // 00491260 4915be / 00490430 490817: the pending order notice (title 382/385, body
    // 20/21/48) in the wood-styled turn modal; OK resolves the attack.
    void openOrderNotice();
    void onFlankWarningModalDismissed(AppContext& ctx);
    // After an attack order (a map left-click or devIssueAttack): open the
    // modal for whatever the input layer stashed -- a flank WARNING, an
    // indirect-fire consent, a stack choice, then a Charge confirm -- else
    // present `result` (when there is one). The ONE copy of that dispatch order.
    void dispatchAttackOutcome(AppContext& ctx, const std::optional<AttackResult>& result);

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
    // FUN_004b7660's scroll for `hexId` (the formula centerCameraOnFirstPlayerUnit uses).
    void centerCameraOnHex(int hexId);
    // 00497760's flights (Stage 44): per RoutExit::kFled entry, the camera on the unit (004b7660) and, when
    // the executor ran, its walk (presentFleeWalk). Removals present nothing. Returns the longest walk's
    // time (presentFleeWalk's), 0 when none walked.
    double presentRoutFlights(const std::vector<RoutFlight>& flights);
    // A walk 0045c1e0 runs with fleeing_unit 1 (a retreat move or a flight), which the port snaps: the Rout
    // walk voice for the stepped hexes (45c3f3; #262) and the per-step re-centre on each stepped hex that is
    // off screen (45c68b / 45c829; #260). Returns the walk's time, its stepped hexes x kMoveStepSeconds (the
    // voice's bound).
    double presentFleeWalk(int unitIdx, const std::vector<int>& hexes);
    // Ends the M order's walk (004af080 at 45cb64): stops its voice and drops the animation. The walk's
    // end, Undo, the board exit and a battle re-entry come through here; a screen destroyed mid-walk relies
    // on the voice's finite bound (startWalkVoice).
    void endMoveAnimation();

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
    // `holdSeconds` is how long the original sounds before the wrapper tail's video_PlayQueuedClips (00404260):
    // the longest snapped walk (presentFleeWalk), 00490430's fire-and-impact delays for a Range > 1 attack
    // (kRangedFireSeconds), an approach walk still in flight. When a clip will play the port first holds that
    // long with the audio pumping (ctx.holdAudio), then ends every sound, as video_EnterVideoMode does (403d37,
    // audio_StopSfxAll), before the first clip (#300).
    void playCombatClips(AppContext& ctx, const AttackResult& result, double holdSeconds);

    BattleTitle title_;
    BattleModel model_;
    // Stage 9 Task 4: see BattleScreenTestApi::currentSaveNameForTest --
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
    // The unit queue Select Next / Previous / Skip walk (unit_cycle.h). Not saved.
    UnitCycle unitCycle_;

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
    // Built in enter() ONLY when model_.state.aiControlled has an AI seat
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
    // #103: a restored battle's saved selection (SaveGame::selectedUnit). The original's load (0040bfa0)
    // re-selects it at 40c5c6 after the advance's auto-select, a second panel store; openNextModal applies
    // it once, right after the first kHalfTransition auto-select, then clears it.
    std::optional<int> pendingRestoredSelection_;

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
    // An entry may carry a title (00483e50's title argument, e.g. 00497760's 382 "NOTICE" and 383
    // "WARNING"); an empty title keeps the untitled layout.
    // An entry with `flights` and no text is not a box: the half-start sweep's flights (#261), presented
    // when the box before it is dismissed, or at once at a sweep end with no box before it (runQueuedFlights).
    struct QueuedModal {
        std::string text;
        std::string title;
        std::vector<RoutFlight> flights;
        QueuedModal(std::string t, std::string ti = {}) : text(std::move(t)), title(std::move(ti)) {}
        QueuedModal(const char* t) : text(t) {}
        explicit QueuedModal(std::vector<RoutFlight> f) : flights(std::move(f)) {}
        bool isFlights() const { return !flights.empty(); }
    };
    std::deque<QueuedModal> modalQueue_;
    // Stage 6 Task 10 Commit D: which drain tail openNextModal() runs once
    // modalQueue_ empties -- kHalfTransition (the original, default
    // behavior: auto-select + camera-center) or kAttackResult
    // (presentAttackResult's own sequences: do nothing further, the
    // player's selection/camera stay exactly where they were).
    // kOrderNotice: the ladder's NOTICE / SURPRISE box shown before an attack resolves
    // (openOrderNotice); its dismissal runs the pending attack.
    // kSweepBattleEnd: the half start whose rally sweep emptied the new side (#83): the ending side's
    // arrivals, the handover (#236) and the sweep's 00497760 notices, which the original shows before the
    // delete ends the battle, so their dismissal opens the endgame report (pendingSweepBattleEnd_).
    enum class ModalQueuePurpose { kHalfTransition, kAttackResult, kOrderNotice, kSweepBattleEnd };
    ModalQueuePurpose modalQueuePurpose_ = ModalQueuePurpose::kHalfTransition;
    // The half-start rally sweep's 00497760 notices (RoutedRallyResult::routNotices), captured by
    // finishEndTurn's sweep hook for the half's modal sequence.
    std::vector<RoutNotice> sweepRoutNotices_;
    // Its flights (RoutedRallyResult::routFlights), queued behind the handover with the notices (#261).
    std::vector<RoutFlight> sweepRoutFlights_;
    std::optional<BattleEndResult> pendingSweepBattleEnd_;
    // Pass-4 item 3: the aligned ModalTable for the TERMINAL (result) modal of a
    // kAttackResult sequence -- presentAttackResult builds it, and openNextModal
    // attaches it (NoticeBox::setTable) to the last queued entry, which is always
    // the result modal (any retreat-notice / leader-replacement modals precede
    // it and render as plain wrapped text). Reset once attached.
    std::optional<ModalTable> pendingAttackTable_;
    // Set by openNextModal() whenever the message it just opened ISN'T the
    // cached handover text (turnModalMessage_ already tracks that one) --
    // i.e. the last other queued modal shown (lastQueuedModalMessage()
    // test seam, above), readable before AND after that modal dismisses.
    // Empty until the first one ever shows; overwritten by the next queued
    // modal (each is checked right when it becomes current, matching the
    // per-modal-step assertion pattern this file's tests already use).
    std::string lastQueuedModalMessage_;

    // Stage 6 Task 8.5: the shared supply-ladder modal (rest order + end-
    // turn bulk pass, orders.h's own "same ladder widget, build it once"
    // brief). `resupplyModalStyle_` declared BEFORE `resupplyModal_` for the
    // same borrowed-pointer lifetime reason as turnModalStyle_/turnModal_
    // above. `pendingResupply_` says which order to actually apply once the
    // modal confirms (handleEvent's own dismiss branch) -- kNone when no
    // modal is open.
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
    ButtonPressFlash buttonPress_;  // see pressHudButton()

    // Stage 6 Task 13: the active mid-battle/endgame overlay (nullptr = normal
    // battle). `pendingOverlay_` is the deferred transition a route callback
    // requested, applied by applyOverlayTransition() after the overlay's own
    // handleEvent returns. `battlePalette_` snapshots the battle's master
    // palette (MAINSCRN/NMAINSCR, set in enter()) so closing an overlay -- which
    // installs its own full-screen backdrop palette -- restores the battle's
    // colors without reloading its assets.
    std::unique_ptr<Screen> overlay_;
    OverlayTransition pendingOverlay_ = OverlayTransition::kNone;
    // Stage 39: the battle's grade once it has ended (openEndgameReport), read by the result screen
    // after the campaign save prompt; and whether the campaign record has been made (once per battle:
    // the original's possible re-accumulation on a re-entry to 0x3d7 is not ported, pins-flow.md §2).
    std::optional<BattleGrade> endGrade_;
    int endTotalTurns_ = 1;
    int endYearIndex_ = 0;
    EarlyFinish endEarlyFinish_ = EarlyFinish::kNotEarly;  // gradeBattle's, for settleCapturedWeapons
    int endSide_ = 0;  // gradeBattle's resultSideFlag(): the grade's side, and the result screen's
    bool campaignRecorded_ = false;
    bool capturedWeaponsSettled_ = false;  // 00430da0's tail, once per battle (openResultScreen)
    CampaignCalls campaignCalls_ = defaultCampaignCalls();
    static CampaignCalls defaultCampaignCalls();
    std::array<Color, 256> battlePalette_{};

    // Stage 6 Task 14: the top drop-down menu bar (menu.md menu 102). Hidden by
    // default (the port's normal look; the HUD "Toggle the Menu Bar" button
    // shows it). laid out in enter() once ctx.menuFont exists.
    MenuBar menuBar_;
    MapReports reports_;
    void syncMapReports();
    // Display > "Show Victory Point Locations" (menu_cmd::kShowVpLocations).
    // Gates renderUnits' captured-hex VP flag. Default true = the always-on
    // Stage 6 Task 12 rendering; the menu item toggles it. NOTE (honest
    // deferral): this gates the existing OWNED-hex flag, the closest VP
    // rendering the port has -- NOT an all-objective-locations overlay (the
    // original item's fuller intent, unrendered here). Default-checked
    // diverges from menu.md's default-unchecked so toggling never hides the
    // gameplay-important ownership flags by surprise; flagged for Task 15.
    bool showVpLocations_ = true;
    // S10-5 fold: ONE ConfirmModal slot shared by three purposes that used to
    // be three separate members (confirmModal_/stackChoiceModal_/rallyModal_)
    // -- openModal_ (below) says which is current. Safe because the three
    // openers already never overlapped (each is reachable only when the
    // others structurally aren't; see the T5a fold citation on
    // handleManualRallyClick's declaration above).
    //  - kConfirm: the Exit/New/Load-Game abandon-battle confirm (menu.md:
    //    all three gate on FUN_00483e50). Verbatim prompt for all three
    //    (string id 214, "Do you wish to abort the game in progress?"), but
    //    the Yes routing DIVERGES by which item opened it
    //    (confirmModalCommand_): File->New returns to the MAIN MENU,
    //    File->Exit quits the whole application (ctx.quitRequested),
    //    File->Load Saved Game opens the Load-mode overlay -- oracle-pinned
    //    in the T15 live session (New/Exit) and Stage 9 Task 4 (Load).
    //  - kStackChoice: the combat-choice modal (Arm A/B, Wave 5 Task M,
    //    openConfirmModal's own kStackChoice call site) --
    //    input_.pendingStackChoiceAttack() is the single source of truth for
    //    WHICH dialog/pending attack this answers; this widget only carries
    //    the two-button UI state.
    //  - kRally: the manual-Rally confirm modal (Stage 10 Task 12,
    //    handleManualRallyClick's own citation) -- NOT keyed off
    //    confirmModalCommand_ (a menu_cmd value, a concept this click has
    //    nothing to do with); the pending resolved answer
    //    (BattleScreenInput::ManualRallyRequest, INCLUDING the plan's own
    //    already-rolled outcome -- rules::attemptRally draws no RNG,
    //    orders.h's own citation, so stashing it here and applying it later
    //    on Yes is exactly equivalent to rolling fresh) lives on
    //    pendingManualRally_; this widget only carries the two-button UI
    //    state.
    // All three are wood-styled via turnModalStyle_ (openConfirmModal's own
    // setStyle call), same borrowed-pointer lifetime contract as turnModal_.
    std::unique_ptr<ConfirmModal> confirmModal_;
    // Which menu command (menu_cmd::kNew/kExit/kLoadGame) opened confirmModal_
    // for its kConfirm purpose, so the Yes branch can route New->menu vs
    // Exit->quit vs LoadGame->overlay. Meaningless while openModal_ is
    // kStackChoice/kRally (those purposes don't use it).
    int confirmModalCommand_ = 0;
    std::optional<BattleScreenInput::ManualRallyRequest> pendingManualRally_;
    // The S10-5 fold's own owner: kNone when no modal (of the five kinds
    // above) is open; otherwise names which purpose the slot above holds.
    // anyModalOpen(), update()'s tick gate, handleEvent's routing switch, and
    // renderOpenModal() all read this ONE field instead of five independent
    // unique_ptr checks.
    ModalKind openModal_ = ModalKind::kNone;
};

}  // namespace cwg2
