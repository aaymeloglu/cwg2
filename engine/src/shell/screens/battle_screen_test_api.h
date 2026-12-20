#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <unordered_set>
#include <vector>

#include "rules/combat.h"  // refreshUnitMorale
#include "rules/stat_roller.h"
#include "shell/screens/battle_screen.h"

namespace cwg2 {

// QUALITY-LEDGER S7-9: the TEST-ONLY seam surface of BattleScreen, consolidated
// out of battle_screen.h's public section. Every member here is called from
// engine/tests only -- nothing in engine/src may call it. BattleScreen's own
// public surface keeps the seams that production code drives (AiTurnDriver's
// order/selection seams, main.cpp's dev-CLI/screenshot seams, attack_grind's
// devIssueAttack) and the plain read-only observers (model()/hud()/camera()/
// menuBar()/turnModalOpen()/resupplyModal()). A new test-only seam goes HERE,
// not into battle_screen.h.
//
// All members are static and take the screen explicitly (observers by const&,
// mutators by &), so a const BattleScreen& helper can still observe -- a
// friend of BattleScreen, so no private member needs a public wrapper.
struct BattleScreenTestApi {
    // ---- model / state authoring -------------------------------------------
    // Stage 6 Task 8.5: BattleState::supplyPool's own initial value is a
    // genuinely unpinned RE gap (battle_state.h's own citation: "Task
    // 7/8.5 initializes this from whatever pin lands... zero here is a
    // build-time placeholder") -- no scenario data source has landed yet,
    // so tests seed it explicitly rather than relying on a real loader.
    static void setSupplyPoolForTest(BattleScreen& s, int side, int amount) {
        if (side == 0 || side == 1) s.model_.state.supplyPool[size_t(side)] = amount;
    }
    // Stage 6 playtest pass 4 (item 5): a mutable model handle so a test can
    // author a field (e.g. supply/fired) the synthetic roster fixtures don't
    // set before re-running recomputeMoveRange via devSelectHex.
    static BattleModel& modelForTest(BattleScreen& s) { return s.model_; }
    // The order layer, for asking its pre-checks directly (#274's paint-time icons against them).
    static BattleScreenInput& input(BattleScreen& s) { return s.input_; }
    // Leaves `side` with no panel unit, as a board exit of its selected unit does (hud_.noteSelection(side, -1)).
    static void clearPanelSelection(BattleScreen& s, int side) { s.hud_.noteSelection(side, -1); }
    // #255: a HUD button's action waits out 00485090's 120 ms flash (ButtonPressFlash). Runs it now when
    // a press is in flight, as the frame loop's update would; false when none is.
    static bool finishButtonPress(BattleScreen& s, AppContext& ctx) {
        if (!s.buttonPress_.active()) return false;
        s.advanceButtonPress(ctx, 1.0);
        return true;
    }
    static bool buttonPressActive(const BattleScreen& s) { return s.buttonPress_.active(); }
    // buildReportInputs: the report's VP and loss rows (#108). The endgame's side and grade are set only
    // by openResultScreen, so they are left at their defaults here.
    static ReportInputs reportInputsForTest(const BattleScreen& s, ReportMode mode) {
        return s.buildReportInputs(mode, /*totalTurns=*/1);
    }
    // #103: a selection stores the unit's refreshed stat9 (BattleScreenInput::noteSelection) and then
    // shades from it. Puts back each unit's `stat9` and re-shades, for a fixture whose stat9 is the
    // value at the order rather than what its refresh inputs give.
    static void restoreStat9ForTest(BattleScreen& s, const std::vector<int>& stat9) {
        for (size_t i = 0; i < stat9.size() && i < s.model_.state.units.size(); ++i)
            s.model_.state.units[i].stat9 = stat9[i];
        s.input_.recomputeMoveRange();
    }
    // What the selection store would write for unit `idx` now: rules::refreshUnitMorale on a copy, with the
    // screen's own tables.
    static int refreshedStat9ForTest(const BattleScreen& s, int idx) {
        BattleState copy = s.model_.state;
        return refreshUnitMorale(copy, idx, s.input_.ruleTables());
    }
    // Which side(s) the computer plays -- a dev/test-only affordance; the REAL
    // vs-AI entry point is ScenarioSelectScreen's START handler (Task 15),
    // which sets model_.state.aiControlled BEFORE the screen is even constructed
    // (BattleScreen::aiControlled's own citation).
    static void setAiSide(BattleScreen& s, int side, bool ai) {
        if (side == 0 || side == 1) s.model_.state.aiControlled[size_t(side)] = ai;
    }

    // ---- input-layer observers ---------------------------------------------
    // P-13 mark 2: the indirect-blind subset of the attack-range shading set.
    static const std::unordered_set<int>* devIndirectBlindPtr(const BattleScreen& s) {
        return s.input_.indirectBlindPtr();
    }
    // Stage 7 Task 6: the SFX wiring's own testable "decision" layer
    // (battle_screen_input.h's voiceForUnit citation) -- which wav, if any,
    // model_.state.units[stateUnitIdx] would play for `action`, via the SAME
    // unitTypeIdOf + SoundFxTable::selectVoice composition playUnitVoice
    // uses, without needing an SfxPlayer.
    static std::optional<std::string> devVoiceForUnit(const BattleScreen& s, int stateUnitIdx,
                                                      SoundFxAction action) {
        return s.input_.voiceForUnit(stateUnitIdx, action);
    }
    // How often a SOUNDFX row has played (e.g. No_sir).
    static int devRowPlayCount(const BattleScreen& s, size_t rowIndex) {
        return s.input_.rowPlayCountForTest(rowIndex);
    }
    // Stage 9 Task 11 / Stage 16 T2b: the StatRollInputs every shell roll passes
    // (devIssueRest, restIdleUnits, finishEndTurn, the rest-modal confirm
    // handler, issueDigIn, the formation toggle) -- BattleScreenInput's one builder.
    static StatRollInputs devStatRollInputsForRules(const BattleScreen& s) {
        return s.input_.statRollInputsForRules();
    }
    // BattleScreenInput's difficultyForRules()/dayPhaseBonusForRules() (issueDigIn/
    // finalizeAttack, battle_screen_input.h's own citation), a late-bound seam.
    static int devDifficultyForRulesForTest(const BattleScreen& s) { return s.input_.difficultyForRulesForTest(); }
    static int devDayPhaseBonusForRulesForTest(const BattleScreen& s) {
        return s.input_.dayPhaseBonusForRulesForTest();
    }
    // Stage 11 Task 5: whether `side`'s Charge arm gesture is currently armed
    // (BattleScreenInput::chargeArmed(), battle_screen_input.h's own citation)
    // -- charge_screen_test.cpp's own primary state-assertion hook.
    static bool devChargeArmedForTest(const BattleScreen& s, int side) { return s.input_.chargeArmed(side); }
    static bool devChargeRowSetForTest(const BattleScreen& s, int side) { return s.input_.chargeRowSet(side); }
    static int devUnitVoiceCount(const BattleScreen& s, SoundFxAction action) {
        return s.input_.unitVoiceCountForTest(action);
    }
    // The fire/impact pair on screen (00490430): its voice unit, from and target hexes, and whether it is the
    // counter-battery pair (490f9b..4911c7).
    struct RangedShotView {
        int unitIdx, from, target;
        bool counterFire, impact;
    };
    static std::optional<RangedShotView> rangedShot(const BattleScreen& s) {
        if (!s.rangedShot_) return std::nullopt;
        const auto& shot = *s.rangedShot_;
        return RangedShotView{shot.unitIdx, shot.from, shot.target, shot.counterFire, shot.impact};
    }
    // The unit the current walk animates (a retreat move or a rout flight), -1 when none is running.
    static int walkingUnit(const BattleScreen& s) { return s.moveAnim_ ? s.moveAnim_->unitIdx : -1; }
    // How many walk voices have been ended (BattleScreenInput::stopWalkVoice; 004af080, #262).
    static int devWalkVoiceStopCount(const BattleScreen& s) { return s.input_.walkVoiceStopCountForTest(); }
    static std::optional<std::pair<std::string, double>> devLastWalkVoice(const BattleScreen& s) {
        return s.input_.lastWalkVoiceForTest();
    }
    // BattleScreenInput::setAfterApproachMoveForTest: runs between an approach move and its attack.
    static void setAfterApproachMoveForTest(BattleScreen& s, std::function<void(BattleState&)> hook) {
        s.input_.setAfterApproachMoveForTest(std::move(hook));
    }

    // ---- modal observers (S10-5 fold) --------------------------------------
    // confirmModal_ is ONE ConfirmModal slot shared by several purposes
    // (openModal_ says which); each getter returns the shared widget only when
    // ITS OWN purpose is the one currently open, nullptr otherwise (so e.g.
    // `confirmModal()` reads nullptr while a stack-choice or rally dialog is
    // up, exactly as if it were still a separate never-set member).
    static const NameChangeModal* nameChangeModal(const BattleScreen& s) {
        return isOpen(s, BattleScreen::ModalKind::kNameChange) ? &s.nameChange_->dialog : nullptr;
    }
    static bool confirmModalOpen(const BattleScreen& s) { return isOpen(s, BattleScreen::ModalKind::kConfirm); }
    static bool anyModalOpen(const BattleScreen& s) { return s.anyModalOpen(); }
    static const ConfirmModal* confirmModal(const BattleScreen& s) {
        return confirmSlot(s, BattleScreen::ModalKind::kConfirm);
    }
    // Wave 5 Task M: the combat-choice (Arm A / Arm B) dialog.
    static bool stackChoiceModalOpen(const BattleScreen& s) {
        return isOpen(s, BattleScreen::ModalKind::kStackChoice);
    }
    static const ConfirmModal* stackChoiceModal(const BattleScreen& s) {
        return confirmSlot(s, BattleScreen::ModalKind::kStackChoice);
    }
    // Stage 10 Task 12: the manual-Rally confirm.
    static bool rallyModalOpen(const BattleScreen& s) { return isOpen(s, BattleScreen::ModalKind::kRally); }
    static const ConfirmModal* rallyModal(const BattleScreen& s) {
        return confirmSlot(s, BattleScreen::ModalKind::kRally);
    }
    // Stage 11 Task 5: the Charge confirm (format 37, plan.cost).
    static bool chargeModalOpen(const BattleScreen& s) { return isOpen(s, BattleScreen::ModalKind::kCharge); }
    static const ConfirmModal* chargeModal(const BattleScreen& s) {
        return confirmSlot(s, BattleScreen::ModalKind::kCharge);
    }
    // Stage 14 #10: the empty-hex indirect-fire consent (string 407, Yes/No).
    static const ConfirmModal* artilleryQuestionModal(const BattleScreen& s) {
        return confirmSlot(s, BattleScreen::ModalKind::kArtilleryQuestion);
    }
    // #48: 0x67, the Leader Replacement Question.
    static const ConfirmModal* leaderQuestionModal(const BattleScreen& s) {
        return confirmSlot(s, BattleScreen::ModalKind::kLeaderQuestion);
    }
    static StdRng& rngForTest(BattleScreen& s) { return s.rng_; }
    static bool indirectFireModalOpen(const BattleScreen& s) {
        return isOpen(s, BattleScreen::ModalKind::kIndirectFire);
    }
    static const ConfirmModal* indirectFireModal(const BattleScreen& s) {
        return confirmSlot(s, BattleScreen::ModalKind::kIndirectFire);
    }
    static void rebuildUnitCycle(BattleScreen& s) {
        s.unitCycle_.reset();
        s.unitCycle_.sync(s.model_, s.unitTypes_);
    }
    // The unit queue (unit_cycle.h), for reading its entries and setting a done flag directly.
    static UnitCycle& unitCycleForTest(BattleScreen& s) { return s.unitCycle_; }
    static const ConfirmModal* withdrawalModal(const BattleScreen& s) {
        return confirmSlot(s, BattleScreen::ModalKind::kWithdrawal);
    }
    // #76: the board-exit offer (modal 0x76, string 406).
    static bool boardExitModalOpen(const BattleScreen& s) { return isOpen(s, BattleScreen::ModalKind::kBoardExit); }
    static const ConfirmModal* boardExitModal(const BattleScreen& s) {
        return confirmSlot(s, BattleScreen::ModalKind::kBoardExit);
    }
    // The melee flank-probe WARNING (0x65, string 10, Yes/No).
    static bool flankWarningModalOpen(const BattleScreen& s) {
        return isOpen(s, BattleScreen::ModalKind::kFlankWarning);
    }
    // Stage 39 B1: the campaign battle-end save prompt (string 651).
    static const ConfirmModal* campaignSaveModal(const BattleScreen& s) {
        return confirmSlot(s, BattleScreen::ModalKind::kCampaignSave);
    }
    // Stage 45 perf harness: a menu command as the menu bar dispatches it (the overlays' open paths).
    static void dispatchMenuCommandForTest(BattleScreen& s, AppContext& ctx, int command) {
        s.dispatchMenuCommand(ctx, command);
    }
    // The open overlay (the save panel or the result screen), for a dynamic_cast.
    static Screen* overlayForTest(const BattleScreen& s) { return s.overlay_.get(); }
    // Replaces recordBattle / continueCampaign with observers.
    static void setCampaignCallsForTest(BattleScreen& s, BattleScreen::CampaignCalls calls) {
        s.campaignCalls_ = std::move(calls);
    }
    // Opens the result screen again, as a re-entry to 0x3d7 would.
    static void reopenResultScreenForTest(BattleScreen& s, AppContext& ctx) { s.openResultScreen(ctx); }
    // The battle menu's Save bundle (campaign block included), without the Save As screen.
    static std::optional<SaveGame> snapshotForSaveForTest(const BattleScreen& s, AppContext& ctx) {
        return s.snapshotForSave(ctx);
    }
    static const ConfirmModal* flankWarningModal(const BattleScreen& s) {
        return confirmSlot(s, BattleScreen::ModalKind::kFlankWarning);
    }
    // The order ladders' NOTICE / SURPRISE box (pendingOrderNotice), shown before the attack.
    static bool orderNoticeOpen(const BattleScreen& s) {
        return isOpen(s, BattleScreen::ModalKind::kTurn) &&
               s.modalQueuePurpose_ == BattleScreen::ModalQueuePurpose::kOrderNotice;
    }
    static std::string orderNoticeTitle(const BattleScreen& s) {
        return orderNoticeOpen(s) ? s.turnModal_->title() : std::string();
    }
    static std::string orderNoticeText(const BattleScreen& s) {
        return orderNoticeOpen(s) ? s.turnModal_->message() : std::string();
    }
    // Present just the flights, with no handover or half-start camera change after them.
    static void presentRoutFlightsForTest(BattleScreen& s, AppContext& ctx, const std::vector<RoutFlight>& flights) {
        s.modalQueuePurpose_ = BattleScreen::ModalQueuePurpose::kAttackResult;
        for (const auto& flight : flights) s.queueRoutFlight(flight);
        s.openNextModal(ctx);
    }
    // The AttackResult -> clip-builder bridge playCombatClips feeds.
    static CombatPresentationInput combatPresentationInputForTest(const BattleScreen& s, AppContext& ctx,
                                                                  const AttackResult& r) {
        return s.buildCombatPresentationInput(ctx, r);
    }
    // The open turn modal's title and text ("" when none is open; an untitled modal's title is "").
    static std::string turnModalTitle(const BattleScreen& s) {
        return isOpen(s, BattleScreen::ModalKind::kTurn) ? s.turnModal_->title() : std::string();
    }
    static std::string turnModalText(const BattleScreen& s) {
        return isOpen(s, BattleScreen::ModalKind::kTurn) ? s.turnModal_->message() : std::string();
    }
    // Stage 44: the half-start sequence as finishEndTurn runs it after a rally sweep that raised `notices`
    // and `flights` (RoutedRallyResult::routNotices, routFlights), without an End Turn; with `end`, the
    // sweep emptied the new side.
    static void beginHalfAfterSweepForTest(BattleScreen& s, AppContext& ctx, std::vector<RoutNotice> notices,
                                           EndHalfResult result = {},
                                           std::optional<BattleEndResult> end = std::nullopt,
                                           std::vector<RoutFlight> flights = {}) {
        s.sweepRoutNotices_ = std::move(notices);
        s.sweepRoutFlights_ = std::move(flights);
        if (end) result.battleEnd = *end;
        s.beginHalfModalSequence(ctx, result);
    }
    // P-14: inject an already-rolled shot for `unitIdx` (no seed search) and
    // run the same pending dispatch a real order does.
    static AttackResult devFinishIndirectShot(BattleScreen& s, AppContext& ctx, int unitIdx,
                                              const IndirectShot& shot) {
        const AttackResult r = s.input_.finishIndirect(unitIdx, shot);
        s.dispatchAttackOutcome(ctx, r);
        return r;
    }
    // The hex a pending combat-choice modal targets (-1 when none) -- an
    // indirect order's FINAL hex (P-14).
    static int devPendingStackChoiceHex(const BattleScreen& s) {
        const auto& pending = s.input_.pendingStackChoiceAttack();
        return pending ? pending->toHexId : -1;
    }
    // Drives the open resupply modal's own tier selection then confirms
    // (Enter, then the OK's whole press flash) -- a test has no pixel coordinates to click with.
    static void devConfirmResupply(BattleScreen& s, AppContext& ctx, SupplyTier tier) {
        if (!s.resupplyModal_) return;
        s.resupplyModal_->selectTier(tier);
        s.handleEvent(ctx, UiEvent::key(UiKey::Enter));
        if (s.resupplyOkFlashing()) s.advanceResupplyOkPress(ctx, 1.0);
    }

    // ---- shell wiring observers --------------------------------------------
    // Stage 6 Task 14: the menu bar, mutable.
    static MenuBar& menuBarForTest(BattleScreen& s) { return s.menuBar_; }
    // Stage 7 Task 15: whether enter() built this screen's own internally-
    // owned AiTurnDriver (update()'s own citation) -- asserts the WIRING
    // exists, independent of the AI-vs-human battle-outcome tests that drive
    // a separately-constructed AiTurnDriver directly (ai_turn_test.cpp's own
    // established pattern).
    static AiTurnDriver* aiDriverForTest(BattleScreen& s) { return s.aiDriver_.get(); }
    static bool hasAiDriverForTest(const BattleScreen& s) { return s.aiDriver_ != nullptr; }
    // Stage 9 Task 4: the battle's own quick-save target name -- "" until the
    // first successful Save/Save As write (or, Task 5, a successful Load).
    // menu_cmd::kSaveGame writes straight to this name when non-empty; empty
    // routes to Save As instead (spec M1's own "quick-save to current name or
    // falls into Save As when unnamed").
    static const std::string& currentSaveNameForTest(const BattleScreen& s) { return s.currentSaveName_; }
    // Stage 36 (#146): the day/night art loadPeriodArt installs.
    struct PeriodArt {
        const std::array<Color, 256>& battlePalette;
        const TileSet& tiles;
        const ModifierCells& mods;
        const MapBitsSet& mapBits;
    };
    static PeriodArt periodArtForTest(const BattleScreen& s) {
        const auto& art = s.camera_ && s.camera_->halfZoom() ? s.halfMap_->art : s.fullArt_;
        return {s.battlePalette_, art.tiles, art.mods, art.bits};
    }

private:
    static bool isOpen(const BattleScreen& s, BattleScreen::ModalKind kind) { return s.openModal_ == kind; }
    static const ConfirmModal* confirmSlot(const BattleScreen& s, BattleScreen::ModalKind kind) {
        return s.openModal_ == kind ? s.confirmModal_.get() : nullptr;
    }
};

}  // namespace cwg2
