#include "shell/screens/battle_screen.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <utility>

#include "assets/lbm.h"
#include "battle/battle_names.h"
#include "battle/hex_geometry.h"
#include "battle/map_report_paint.h"
#include "gamedata/aiprefs.h"
#include "gamedata/roster.h"
#include "gamedata/spread.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"
#include "gamedata/turn_schedule.h"
#include "platform/framebuffer.h"
#include "render/blit.h"
#include "rules/abatis_strip.h"  // engineerWorkCase
#include "rules/ai_planner.h"
#include "rules/battle_state.h"
#include "rules/campaign_run.h"
#include "rules/campaign_writeback.h"
#include "rules/indirect_fire.h"
#include "rules/org_chart.h"
#include "rules/spotting.h"
#include "rules/vp_accrual.h"
#include "shell/campaign_flow.h"
#include "shell/combat_log.h"
#include "shell/prefs.h"
#include "shell/screen_manager.h"
#include "shell/sfx_player.h"
#include "shell/screens/ai_turn_driver.h"
#include "shell/screens/armory_screen.h"
#include "shell/screens/briefing_screen.h"
#include "shell/screens/command_tent_screen.h"
#include "shell/screens/hospital_report_screen.h"
#include "shell/screens/reinforcements_report.h"
#include "shell/screens/load_save_screen.h"
#include "shell/screens/options_screen.h"

namespace cwg2 {

namespace {

// 0043cce0 drains before exit and after setup, including phases the shell
// hosts within BattleScreen. Use the same queue as ScreenManager (#305).
class BattlePhaseChange {
public:
    BattlePhaseChange(ScreenManager* screens, unsigned& phase, bool changing = true)
        : screens_(changing ? screens : nullptr) {
        if (changing) ++phase;
        drain();
    }
    ~BattlePhaseChange() { drain(); }

private:
    void drain() const { if (screens_) screens_->drainPhaseInput(); }
    ScreenManager* screens_;
};


// String 651 (00483e50(0x66, 3, 4, "", id 651) at 004c0849..4c086e, pins-screens.md §2.11).
constexpr const char* kCampaignSavePromptText =
    "The smoke has cleared, General.\nDo you wish to save the game\nbefore proceeding to the campaign "
    "screens\nand re-equipping your army?";

// Placeholder ids until the battle cursor pair is pinned (0043d060).
constexpr int kPlaceholderSwordCursorFrame = SpriteCursor::frameForCursorId(2);
constexpr int kPlaceholderHandCursorFrame = SpriteCursor::frameForCursorId(1);

// Edge-scroll trigger geometry, ported from input_EdgeScrollTick (004d2eb0):
// an edge hit is the EXACT outermost pixel (x==0, x==kWidth-1, y==0, or
// y==kHeight-1) -- NOT a several-pixel margin -- split into a mid-edge band
// vs. a kCornerBand-px corner band (the shard's literal 0x14=20) on each side
// to choose a cardinal vs. a diagonal direction.
constexpr int kCornerBand = 20;

std::string sideName(int side) {
    // docs/formats/scf.md "first_player side assignment": 0 = Confederate,
    // 1 = Union, code-confirmed via state_FormatBattleReport's printed
    // header order.
    return side == 0 ? "Confederate" : "Union";
}

}  // namespace

BattleScreen::BattleScreen(BattleModel model, uint32_t rngSeed, uint32_t aiRngSeed,
                          const BattleScreenRestore* restore)
    : model_(std::move(model)),
      // videotable.h's own citation: the clip variant pick is a cosmetic
      // side channel, deliberately NOT sourced from rng_ (which must stay
      // replay/lockstep-relevant) -- seeded independently. Declared (and so
      // constructed) BEFORE rng_ -- listed here in that same order to avoid
      // a member-init-order warning under this project's zero-warning gate.
      variantRng_(std::random_device{}()),
      rng_(rngSeed),
      // Stage 7 Task 15: the AI's OWN stream (this class's own constructor
      // citation on rng.md's stream separation) -- listed right after rng_,
      // matching declaration order, same reorder-warning discipline as
      // variantRng_ above.
      aiChanceRng_(aiRngSeed),
      input_(model_, undo_, hud_, unitTypes_, tileInfo_, terrFx_, transFx_, weapons_, soundFx_, camera_, moveAnim_,
             rng_, unitCycle_) {
    if (model_.state.aiControlled[0] && model_.state.aiControlled[1]) model_.state.spectatorSide = model_.playerSide;
    if (restore) {
        if (!rng_.deserializeState(restore->rngState) ||
            !aiChanceRng_.deserializeState(restore->aiRngState))
            throw std::runtime_error("save has missing or invalid random-generator state");
        pendingRestorePlans_ = restore->aiPlans;
        currentSaveName_ = restore->displayName;
        pendingRestoredSelection_ = model_.selectedUnit;  // restoreBattle copied SaveGame::selectedUnit
    }
}

// Out-of-line: aiDriver_ is std::unique_ptr<AiTurnDriver> over the
// forward-declared type (battle_screen.h's own citation) -- this
// translation unit includes ai_turn_driver.h above, so AiTurnDriver's
// destructor is visible here for the implicit member teardown to call.
BattleScreen::~BattleScreen() = default;

// Stage 9 save/load Task 3 (see this method's own header citation for the
// scenarioStem/displayName asymmetry).
SaveGame BattleScreen::buildSaveGame() const {
    SaveGame save;
    save.state = model_.state;
    save.playerSide = model_.playerSide;
    save.night = model_.night;
    save.selectedUnit = model_.selectedUnit;
    save.rngState = rng_.serializeState();
    save.aiRngState = aiChanceRng_.serializeState();
    if (aiDriver_) save.aiPlans = aiDriver_->previousPlans();
    return save;
}

std::optional<SaveGame> BattleScreen::snapshotForSave(AppContext& ctx) const {
    const std::optional<std::string> stem = requireScenarioStem(ctx);
    if (!stem) return std::nullopt;
    SaveGame sg = buildSaveGame();
    sg.scenarioStem = *stem;
    // A save after the battle ended is the 651 prompt's (the result screen allows no save), and resumes
    // into the result screen (CampaignRun::resumeAtResult on restore).
    if (ctx.campaign) {
        sg.campaign = campaignSaveOf(*ctx.campaign);
        sg.campaign->atBattleEnd = endGrade_.has_value();
    }
    return sg;
}

BattleScreen::CampaignCalls BattleScreen::defaultCampaignCalls() {
    return {[](CampaignRun& run, const CampaignBattleResult& r) {
                recordBattle(run, r.fullName, r.column, r.killed, r.wounded, r.vp);
            },
            [](AppContext& ctx, int column) { continueCampaign(ctx, column); },
            // Reads and clears the restored run's flag (a 651 save's CampaignSave::atBattleEnd).
            [](CampaignRun& run) {
                const bool r = run.resumeAtResult;
                run.resumeAtResult = false;
                return r;
            }};
}

void BattleScreen::centerCameraOnFirstPlayerUnit() {
    if (!camera_) return;
    // model_.state.currentSide, NOT model_.playerSide (Stage 6 Task 7 fix):
    // the OPENING side is the scenario's firstPlayer (orders.md §5a;
    // buildBattleState seeds currentSide from it), which is independent of the
    // army the human chose to command. A human who picked the non-opening side
    // used to see this center on THEIR units at battle open, ahead of a turn
    // modal that (pre-fix) also announced the wrong commander — both wrong; the
    // opening half belongs to firstPlayer's side. currentSide tracks every
    // subsequent half too (endTurn()), so this same call re-centers correctly
    // at every handover, not just turn 1.
    // enter() builds the queue here. On later halves selectFirstPlayerUnit already synced it.
    unitCycle_.sync(model_, unitTypes_);
    const std::optional<int> stateIdx = unitCycle_.front();
    if (!stateIdx || !model_.state.unitVisible(*stateIdx)) return;
    const BattleUnit& u = model_.state.units[size_t(*stateIdx)];
    centerCameraOnHex(u.hexId);
}

void BattleScreen::centerCameraOnHex(int hexId) {
    if (!camera_) return;
    // 004b7660 uses the live spans for the current scale.
    camera_->scrollToFocus(HexGeometry::colOf(hexId) - camera_->spanX() / 2,
                           HexGeometry::rowOf(hexId) - camera_->spanY() / 2);
}

void BattleScreen::selectFirstPlayerUnit() {
    // The half start builds the queue and selects its head (4bff05, then [0x5e1730] = queue[0] at
    // 4bff0e). currentSide, not playerSide -- see centerCameraOnFirstPlayerUnit's own citation.
    unitCycle_.sync(model_, unitTypes_);
    model_.selectedUnit = autoSelectForHalf(model_.state, input_.ruleTables(), unitCycle_.front());
    if (model_.selectedUnit) input_.showSelection(model_.state.currentSide, *model_.selectedUnit);
    input_.recomputeMoveRange();
}

void BattleScreen::cycleSelection(UnitCycle::Step step) {
    // 004b7120 / 004b70b0 -> 004b6cd0 / 004b6f00 (N3..N12). No sound on a pick (N10).
    // N4: under g_AiAutoPlay the pick is the current selection, so nothing happens on any AI half; N1's
    // 004869b0(1) (panelClicksRefused, deviation 30) refuses a subset of those halves.
    if (aiControlsCurrentSide()) return;
    unitCycle_.sync(model_, unitTypes_);
    const std::optional<int> pick = unitCycle_.pick(model_.selectedUnit, step);
    // Nothing to pick (an empty queue, or a selection outside it with every entry done): the selection
    // stays. The original's -1 here is deviations.md row 27.
    if (!pick || !unitCycle_.contains(*pick)) return;
    // N7, N8: the selection, its panel and stat9 store, the Charge row reset (0042af20, also N12) and
    // the move shading, all selectUnit's. N9: 004b7660 always recentres, on screen or not.
    selectUnit(*pick);
    centerCameraOnHex(model_.state.units[size_t(*pick)].hexId);
}

void BattleScreen::selectUnit(int unitIdx) {
    model_.selectedUnit = unitIdx;
    // battlefield.md "Bottom bar": each side panel persists independently of
    // the CURRENT selection.
    input_.noteSelection(model_.state.units[size_t(unitIdx)].side, unitIdx);
    input_.recomputeMoveRange();  // Stage 6 Task 8: new selection -> new shading
}

void BattleScreen::skipUnit(AppContext& ctx) {
    // 0044a5d0 (44a5d0..44a620): flag the current selection done, then send Select Next Unit (0x9c77,
    // with its own gates). A selection outside the queue has no flag to set; the original then does
    // nothing at all, and the port's Next starts from the head (deviations.md row 27).
    unitCycle_.sync(model_, unitTypes_);
    if (model_.selectedUnit) unitCycle_.setDone(*model_.selectedUnit, true);
    dispatchMenuCommand(ctx, menu_cmd::kSelectNextUnit);
}

void BattleScreen::settleAutoSelect(AppContext& ctx) {
    const std::optional<int> unit = input_.pendingAutoSkip();
    if (!unit) return;
    // The original sends the Skip from the order's tail, after the order's own modals and its walk. The
    // port's order is applied before its presentation, so the Skip waits for that to finish.
    if (anyModalOpen() || !modalQueue_.empty() || moveAnim_ || rangedShot_ || input_.pendingBoardExit()) return;
    input_.clearPendingAutoSkip();
    // The half has moved on, the order was undone, or the player has picked another unit meanwhile:
    // nothing to skip.
    if (aiControlsCurrentSide() || model_.state.units[size_t(*unit)].side != model_.state.currentSide) return;
    if (!unitCycle_.isDone(*unit)) return;
    if (model_.selectedUnit && *model_.selectedUnit != *unit) return;
    // An attacker removed by its own attack is never in the rebuilt queue, so isDone above drops its
    // Skip: as in the original, where 0044a5d0 does nothing with no selection.
    skipUnit(ctx);
}

std::string BattleScreen::windowTitle(AppContext& ctx) {
    if (overlay_) return overlay_->windowTitle(ctx);
    std::optional<int> seconds;
    if (turnSecondsLeft_) seconds = int(std::ceil(*turnSecondsLeft_));
    else if (modalQueuePurpose_ == ModalQueuePurpose::kTimeExpired) seconds = -1;
    return title_.format(ctx.paths, model_, seconds);
}

void BattleScreen::endTurn(AppContext& ctx) {
    (void)ctx;  // finishEndTurn() (called once the bulk-resupply modal confirms) is the real ctx consumer
    if (!camera_) return;  // enter() failed to load -- nothing to advance
    // Stage 6 Task 8.5 (resolves the earlier TODO): the original shows a
    // BULK-RESUPPLY modal here first -- "Enter amount to resupply all units
    // that did not move this turn" (gameplay.md §6) -- before the handover.
    // The actual TurnController::endHalf() call moves to finishEndTurn(),
    // invoked once this modal confirms (handleEvent's own resupplyModal_
    // dismiss branch). Always shown (unconditionally, matching gameplay.md's
    // own "End-turn press -> a BULK RESUPPLY modal first") even when no unit
    // is currently eligible -- aggregateResupplyLadder's own zero-cost rows
    // degrade gracefully in that case.
    pendingResupply_ = PendingResupply::kBulk;
    const auto ladder =
        aggregateResupplyLadder(model_.state, model_.state.currentSide, model_.set.map, weapons_);
    openResupplyModal(std::make_unique<ResupplyModal>(
        model_.state.supplyPool[size_t(model_.state.currentSide)],
        "Enter amount to resupply all units that did not move this turn", ladder));
}

void BattleScreen::finishEndTurn(AppContext& ctx) {
    const bool skipDuringLoad = halfStart_ == HalfStart::kScenario &&
                                modalQueuePurpose_ == ModalQueuePurpose::kEmptyHalf;
    modalQueuePurpose_ = ModalQueuePurpose::kHalfTransition;
    // No order's Skip outlives its half. A guard only: settleAutoSelect already drops a Skip whose side
    // is not up, at the first idle moment of the next half.
    input_.clearPendingAutoSkip();
    // End Turn can interrupt an ordinary march. The move has committed,
    // but its voice and camera tracking belong to the outgoing half.
    endMoveAnimation();
    // 004bf710 closes the ending side's half first: its arrivals, then the held-hex VP accrual and
    // drift (0045a8a0 at 4bf7bf, #108), both ahead of the flip and the battle-end check, so the last
    // half's accrual counts in the grade. The day test reads the ending half's schedule row.
    const int totalTurns = battleTurnCount(ctx.paths, model_.set.info);
    // The 'T' command goes through input_SubmitCommand (004c3e6c, 004d00e9 after 0044c1a0 builds tag 0x54),
    // whose entry (44bbd5..44bc04) flushes a pending undo snapshot and clears [0x4f2788]: no undo crosses
    // the half boundary, for the human as for the AI (AiTurnDriver::endHalf).
    undo_.clear();
    hud_.setUndoEnabled(false);
    // Combat, exits and the rally sweep finish an elimination at the action itself.
    // A half already empty on entry also skips arrivals and accrual (4bf72d, 4bf7b0).
    std::vector<ArrivalInfo> endingSideArrivals;
    if (!skipDuringLoad && !eitherSideEliminated(model_.state))
        endingSideArrivals = TurnController::closeHalf(model_.state, input_.ruleTables(),
                                                       TurnController::isDayHalf(ctx.paths, model_.set.info, model_.state));
    // Stage 6 Task 13: the battle-end check runs with currentSide == the side that just acted, BEFORE
    // the flip -- the point turn.h's checkBattleEnd documents (the original evaluates
    // state_CheckBattleEnd while g_CurrentPlayer is still the ending side). A decisive result routes
    // to the endgame report instead of advancing.
    const BattleEndResult end = TurnController::checkBattleEnd(model_.state, totalTurns);
    if (end.over) {
        openEndgameReport(ctx, end, totalTurns);
        return;
    }
    // Stage 8 W1-C: turn/half stamp for the half that just ENDED -- captured
    // BEFORE startNextHalf's own flip (this function's own citation, just above,
    // on why checkBattleEnd already reads state at this same point).
    const int endingTurn = model_.state.turn;
    const int endingHalf = model_.state.currentSide;
    // The half change resets the charge (state_AdvanceTurnCampaign 004bf710:204 ->
    // input_ResetSelectionUiState, after the player flip; the live half advance), both panels.
    // 004bf710 clears the selected and defending slots before the phase flip.
    model_.selectedUnit.reset();
    hud_.clearPanelSelections();
    input_.resetMoveRange();
    input_.resetCharge(0);
    input_.resetCharge(1);
    // Stage 8 W3 -- the routed-unit rally/settle sweep (orders.md §5d,
    // combat_DrlSweepRoutedUnitsForRally 00497f60) for the NEW (incoming) side. startNextHalf runs it
    // after the flip and before 004c02d0's arrivals and resets, the original's order (#80).
    // The roll inputs are read inside the hook, after the turn++ (Stage 9 Task 11: real
    // Prefs::difficulty + turn-schedule day-phase boost, BattleScreenInput::statRollInputsForRules).
    sweepRoutNotices_.clear();
    sweepRoutFlights_.clear();
    const BattlePhaseChange phase(ctx.screens, inputPhase_);  // 0x3a0 / 0x3a1
    // [0x4ed160] during setup skips closing work, the rally sweep, arrivals and MP reset
    // (4bf72d, 4bf7b0, 4bfecf, 004c02d0). The phase and turn still advance.
    const auto sweep = [this](BattleState& state) {
        RoutedRallyResult rally = sweepRoutedUnitsForRally(state, state.currentSide, unitTypes_, weapons_,
                                                           model_.set.map, tileInfo_, terrFx_, transFx_,
                                                           input_.statRollInputsForRules());
        sweepRoutNotices_ = std::move(rally.routNotices);
        sweepRoutFlights_ = std::move(rally.routFlights);
        return rally.sideEliminated;
    };
    const EndHalfResult result = skipDuringLoad
        ? TurnController::flipHalf(model_.state)
        : TurnController::startNextHalf(model_.state, input_.ruleTables(), std::move(endingSideArrivals), sweep);
    // The sweep resolves now. Its walks and notices wait for the handover (beginHalfModalSequence, #261).
    // #83: when the sweep deleted the new side's last unit, result.battleEnd is set and the half start
    // below still runs up to the handover, as 004bf710 does before its sweep at 4bfede (#236);
    // beginHalfModalSequence then ends the battle.
    if (combatLog_ && !result.battleEnd.over) {
        combatLog_->logTurnTransition(endingTurn, endingHalf, result.turnAdvanced,
                                      combatLogSideSummaryFor(model_, 0), combatLogSideSummaryFor(model_, 1));
    }
    hud_.setCurrentSide(model_.state.currentSide);
    // Stage 7 Task 15 fix round wave 2: mirror the flip into the menu bar's
    // own End Turn item -- greyed for the incoming half iff it's now the
    // AI's (dispatchMenuCommand's kEndTurn case citation), visually honest
    // rather than merely inert.
    menuBar_.setEnabled(menu_cmd::kEndTurn, !aiControlsCurrentSide());
    // state_AdvanceTurnCampaign 004bfc26-004bfc50 (night-reload.md): at a first-half start whose
    // night flag differs from the previous row's (004c0910), the day/night sheets reload. The
    // previous row's flag is the one last loaded, model_.night. Only the advancing half moves the
    // schedule index, so only it reads TURNTIME.
    const bool nightBefore = model_.night;
    if (result.turnAdvanced) {
        const bool night = TurnController::isNight(ctx.paths, model_.set.info, model_.state);
        if (night != model_.night) {
            // A missing night file keeps the current art (nothing is installed until every sheet
            // has loaded), so the half sequence goes on; the next advance tries again.
            try {
                loadPeriodArt(ctx, night);
            } catch (const std::exception& e) {
                std::fprintf(stderr, "cwg2: day/night art not reloaded: %s\n", e.what());
            }
        }
    }
    // 004bfc55 render_LoadMainScreen(0) runs on every advance, crossing or not: it re-installs
    // entries 10..245 (004a13ec) from the period's CMAP, which resets the 0x48-0x4b colour cycle.
    ctx.palette.setRange(battlePalette_, 10, 0xec);
    // 004bfc96 -> state_ChangePhase 0043cce0 asks for the period's music id on every advance, after the
    // reload above: a crossing's half starts the new period's music at once. In the same period the id is
    // unchanged and 004aff50 returns, so the tune goes on (#159).
    playBattleMusic(ctx, model_.night, /*sameId=*/model_.night == nightBefore);
    playTurnScheduleCue(ctx, result);
    beginHalfModalSequence(ctx, result);
}

void BattleScreen::playTurnScheduleCue(AppContext& ctx, const EndHalfResult& result) {
    // Stage 7 Task 10 [RE]: state_AdvanceTurnCampaign's (004bf710) own
    // per-turn ambience cue -- NOT the dead streamed-speech night1/night2.wav
    // pair av.md's Task 10 micro-pins section documents as unreachable (and
    // absent from the shipped corpus); this is the real, live mechanism,
    // fired via the SAME cached-SFX one-shot path (audio_StartSample) every
    // other unit-voice/UI sound in this screen already uses through
    // soundFx_/ctx.sfx. Gated on `result.turnAdvanced` -- the ONE point per
    // full turn where g_TurnScheduleIndex itself rolls over (turn.h's own
    // citation); the original's own read (unconditional, every half-end)
    // would otherwise fire the same cue a second time on the half that
    // DOESN'T advance the schedule index (a re-read of the unchanged
    // previous row) -- a bug-for-bug replay this port deliberately does not
    // reproduce (documented simplification, not a fidelity gap worth a
    // second call site for).
    if (!result.turnAdvanced || !ctx.sfx) return;
    const int scheduleIndex = turnScheduleIndex(ctx.paths, model_.set.info, model_.state.turn);
    const std::optional<size_t> cueRow = turnScheduleCueRow(ctx.paths, scheduleIndex);
    if (!cueRow) return;
    if (const std::string* wav = soundFx_.rowFilename(*cueRow)) ctx.sfx->play(*wav);
}

void BattleScreen::loadPeriodArt(AppContext& ctx, bool night) {
    // The master palette is MAINSCRN.LBM / NMAINSCR.LBM's CMAP (render_LoadMainScreen 004a1320,
    // night-reload.md). The original sets entries 10..245 only; this pair differs only inside that
    // range, so the whole-palette install matches. MAINSCR2/NMAINSC2 (the menu-bar layout twins)
    // are not used: MAINSCRN = MAINSCR2, and NMAINSCR differs from NMAINSC2 in entry 18 only.
    const IndexedImage bg = loadLbm(ctx.paths.picsDir() / (night ? "NMAINSCR.LBM" : "MAINSCRN.LBM"));
    PaletteManager palette;
    palette.setMaster(bg.palette);
    PeriodArt full = mapArt(ctx.paths, night, false, palette.master());
    std::optional<PeriodArt> half;
    if (camera_ && camera_->halfZoom()) half = mapArt(ctx.paths, night, true, palette.master());

    ctx.palette = palette;
    ctx.style.resolve(ctx.palette.master());
    // Closing a full-screen overlay (each installs its backdrop's palette) restores this.
    battlePalette_ = ctx.palette.master();
    // The wood modals (gameplay.md `36-resupply-modal.png`) and the menu bar's flat-white chrome
    // (menu_bar.h) resolve against the same live palette.
    turnModalStyle_.resolve(ctx.palette.master());
    resupplyModalStyle_.resolve(ctx.palette.master());
    menuBar_.resolve(ctx.palette.master());
    fullArt_ = std::move(full);
    if (half) halfMap_->art = std::move(*half);
    else halfMap_.reset();
    model_.night = night;
}

BattleScreen::PeriodArt BattleScreen::mapArt(const GameDataPaths& paths, bool night, bool halfZoom,
                                             const std::array<Color, 256>& palette) const {
    TileSet tiles = TileSet::load(paths, tileInfo_, night, halfZoom);
    // Resolve every used page before publishing a new period or zoom level.
    for (const MapHex& hex : model_.set.map.hexes) {
        (void)tiles.cellForTileId(hex.tileId);
        for (const int overlay : hex.list3) (void)tiles.cellForTileId(overlay);
    }
    return {std::move(tiles), ModifierCells::load(paths, night, halfZoom),
            MapBitsSet::load(paths, night, halfZoom), UnitChromeSet::generate(palette, hud_.buttonSheet(), halfZoom)};
}

void BattleScreen::toggleZoom(AppContext& ctx) {
    if (!camera_) return;
    if (!halfMap_) {
        try {
            // 0049fa20: both the half-map labels and number overlays use 005e0aa0.
            constexpr FontAtlas::CarveSpec font{0, 430, 28, 440, 7, 10, 10, "half map"};
            halfMap_.emplace(mapArt(ctx.paths, model_.night, true, battlePalette_),
                             UnitSpriteSet::load(ctx.paths, true),
                             FontAtlas::carve(loadLbm(ctx.paths.picsDir() / "FONTS.LBM"), font));
        } catch (const std::exception& e) {
            std::fprintf(stderr, "cwg2: could not zoom map: %s\n", e.what());
            return;
        }
    }
    camera_->toggleZoom();
    const bool half = camera_->halfZoom();
    const PeriodArt& art = half ? halfMap_->art : fullArt_;
    renderer_.emplace(art.tiles, art.mods, half ? halfMap_->sprites : sprites_, art.bits, art.chrome, unitTypes_);
    menuBar_.setChecked(menu_cmd::kZoom, half);
}

void BattleScreen::playBattleMusic(AppContext& ctx, bool night, bool sameId) {
    // SPREAD/MUSIC.TXT's per-side/per-night SCROLL TUNE rows (14 = night, overriding both sides;
    // 15 = Union; 16 = Rebel; 17/18 = Alternate/Random per the Options "Music" pref), the FULL list
    // via playList() (battleMusicList's own citation). GamePhase::Battle has no phaseMusic row
    // (screen_manager.cpp) because the choice needs side, night and pref. The day remap keys on
    // g_CurrentPlayer in hotseat and g_CampaignSideFlag otherwise (004aff50), both campaignSideFlag().
    // The music pump (004afef0) re-asks the id at every tune's end, so the remap runs again then: with
    // the id unchanged (`sameId`), the playing tune ends and the next comes from the current family
    // (continueMusicList; pins-s48-shell.md §3).
    const MusicMode music = ctx.prefs ? ctx.prefs->music : MusicMode::Historical;
    const std::vector<std::string> list = battleMusicList(night, campaignSideFlag(), music);
    if (sameId)
        continueMusicList(ctx, list);
    else
        playMusicList(ctx, list);
}

ReportInputs BattleScreen::buildReportInputs(ReportMode mode, int totalTurns) const {
    ReportInputs in;
    in.mode = mode;
    in.losses = model_.state.losses;
    for (int side = 0; side < 2; ++side)
        in.controlledVpHexValue[size_t(side)] = controlledVpHexValue(model_.state, model_.set.map, side);
    in.vpFromHexes = model_.state.vpFromHexes;
    in.vpAccrued = model_.state.vpAccrued;
    in.turn = model_.state.turn;
    in.totalTurns = totalTurns;
    // Only the endgame reads the side (openResultScreen sets it). The mid-battle casualty report reads
    // none: 004306e0's one g_CampaignSideFlag read (430ba3) sits behind the 0x3d7 test at 430b93, and
    // 0042cdd0 reads none (pins-s48-shell.md §2).
    return in;
}

void BattleScreen::openEndgameReport(AppContext& ctx, const BattleEndResult& end, int totalTurns) {
    turnSecondsLeft_.reset();
    gradeBattle(ctx.paths, end, totalTurns);

    // No endgame movie: video_PlayEndgameSmk (00458ec0) is called only from campaign_FinishBattle
    // (00458d30), which no battle reaches -- its callers run 004c4050 with no battle loaded; live
    // battles end through 004bf710 -> 004c0750 -> 004c0800 (pins-flow.md headline 2, §4).

    // 004c0800: a campaign battle first asks whether to save (string 651); g_IsCampaignGame alone
    // gates it. A standalone battle goes straight to 0x3d7 (pins-screens.md §2.11).
    if (ctx.campaign) {
        openConfirmModal(ModalKind::kCampaignSave, std::make_unique<ConfirmModal>(kCampaignSavePromptText));
        return;
    }
    openResultScreen(ctx);
}

void BattleScreen::gradeBattle(const GameDataPaths& paths, const BattleEndResult& end, int totalTurns) {
    endYearIndex_ = yearIndexAtTurn(paths, model_.set.info, model_.state.turn);
    // 00430da0 grades side 0's VP share; 0042d020 (music, art, cursor), 004306e0 and 00430fc0 (the text)
    // read it through g_CampaignSideFlag. The port grades from the flag's side, so the tier, its label and
    // the art agree: resultSideFlag(), the picked side vs the computer, the second-half player in hotseat
    // (#259). The column and the weapon settlement take the same side, so they are side-independent.
    endSide_ = resultSideFlag();
    // The turn-efficiency ±1 nudge direction, from endSide_'s perspective: 00430da0's 00475680 test
    // (earlyFinishDirection, #211), which favours the survivor of an elimination end and nobody when both
    // rosters are empty. A turn-limit end is never early. Both sides are present there, which
    // earlyFinishDirection would read as side 0, and devOpenEndgameReport and enter()'s resume
    // fallback pass kTurnLimit on any turn (pins-early-finish.md §8).
    const EarlyFinish ef = end.reason == BattleEndReason::kTurnLimit
                               ? EarlyFinish::kNotEarly
                               : earlyFinishDirection(model_.state, endSide_);
    endGrade_ = computeBattleOutcome(model_.state.vpAccrued, endSide_, model_.state.turn, totalTurns, ef);
    endTotalTurns_ = totalTurns;
    endEarlyFinish_ = ef;
}

BattleScreen::CampaignBattleResult BattleScreen::campaignBattleResult() const {
    CampaignBattleResult r;
    r.fullName = model_.set.info.fullName;
    r.column = outcomeColumn(endGrade_ ? endGrade_->tier : 3, endSide_);
    r.killed = model_.state.losses.killed;
    r.wounded = model_.state.losses.wounded;
    r.vp = model_.state.vpAccrued;
    return r;
}

EndedBattle BattleScreen::endedBattle() const {
    // The scenario level, branches and ranks come from this battle's set: advanceCampaign has moved
    // the run's stem by the time the pass runs. Growth's lyear is [0x4ec1d4], the .SCF lyear= (0-based
    // from 1861; ScenarioInfo holds the real year), and its turn count 00470410 over the battle's
    // first and last dates: endTotalTurns_, which gradeBattle set from battleTurnCount on every path
    // here (pins-gaps §1.2; the bound in pins-interlude §7).
    return EndedBattle{model_.state, rng_,
                       InterludeInputs{model_.set.info.level, model_.set.branches, model_.set.ranks,
                                       model_.set.info.lastTurn.year - kScfYearBase, endTotalTurns_},
                       {},
                       endYearIndex_};
}

void BattleScreen::openResultScreen(AppContext& ctx) {
    const BattlePhaseChange phase(ctx.screens, inputPhase_);
    // 0042d020 WM_CREATE runs 00430da0. Its tail settles the captured weapon cost, campaign or not, before
    // its campaign branch and before WM_PAINT's 004306e0 draws the pair (pins-armory-logic §1.3). Once
    // per battle, and after the 651 save, so a resume at the result screen settles once.
    if (!capturedWeaponsSettled_) {
        capturedWeaponsSettled_ = true;
        settleCapturedWeapons(model_.state, endSide_, endTotalTurns_, endEarlyFinish_);
    }
    // The campaign branch accumulates the totals and writes the history row (004aa710) -- after the 651
    // save, so the save holds the run before this battle. Once per battle (endGrade_'s battle): a second
    // open does not record again.
    int column = 3;
    if (ctx.campaign) {
        const CampaignBattleResult r = campaignBattleResult();
        column = r.column;
        if (!campaignRecorded_) {
            campaignRecorded_ = true;
            campaignCalls_.record(*ctx.campaign, r);
        }
    }

    ReportInputs in = buildReportInputs(ReportMode::kEndgame, endTotalTurns_);
    in.grade = endGrade_;
    in.side = endSide_;
    auto rep = std::make_unique<ReportScreen>(std::move(in));
    // The second click: standalone -> main menu; campaign -> park the ended battle, then the .BTL advance
    // (0042d020, pins-flow.md §3.1; pins-interlude §1).
    rep->setOnDismiss([this, column](AppContext& c) {
        if (c.campaign) {
            c.campaign->endedBattle = endedBattle();
            campaignCalls_.advance(c, column);
        } else if (c.screens) {
            c.screens->requestPhase(GamePhase::MainMenu);
        }
    });
    rep->enter(ctx);
    overlay_ = std::move(rep);
}

void BattleScreen::openCommandTent(AppContext& ctx) {
    const BattlePhaseChange phase(ctx.screens, inputPhase_);
    // The tent's art (004caeb0:62) and tune (0043cce0 case 0x3d2) key on g_CurrentPlayer. Both
    // entries open it only on a half the flag allows, so in hotseat that is either side.
    auto tent = std::make_unique<CommandTentScreen>(model_.state.currentSide);
    // Routes DEFER their transition through pendingOverlay_ (applied once the
    // tent's own handleEvent has returned) -- never reassign overlay_ from
    // inside a callback the running overlay dispatched.
    tent->setOnReturn([this](AppContext&) { pendingOverlay_ = OverlayTransition::kClose; });
    tent->setOnReinforcements([this](AppContext&) { pendingOverlay_ = OverlayTransition::kOpenReinforcements; });
    tent->setOnCasualty([this](AppContext&) { pendingOverlay_ = OverlayTransition::kOpenCasualty; });
    tent->setOnObjectives([this](AppContext&) { pendingOverlay_ = OverlayTransition::kOpenObjectives; });
    tent->setOnArmory([this](AppContext&) { pendingOverlay_ = OverlayTransition::kOpenArmory; });
    tent->enter(ctx);
    overlay_ = std::move(tent);
}

void BattleScreen::openReinforcements(AppContext& ctx, OverlayTransition returnTo) {
    const BattlePhaseChange phase(ctx.screens, inputPhase_);
    auto report = std::make_unique<ReinforcementsReport>(
        model_, unitTypes_, hud_, reinforcementOffset_,
        [this] { input_.playRow(kSoundFxButpressRow); },
        [this, returnTo] { pendingOverlay_ = returnTo; });
    report->enter(ctx);
    overlay_ = std::move(report);
}

void BattleScreen::openCasualtyReport(AppContext& ctx, OverlayTransition returnTo) {
    const BattlePhaseChange phase(ctx.screens, inputPhase_);
    const int totalTurns = battleTurnCount(ctx.paths, model_.set.info);
    ReportInputs in = buildReportInputs(ReportMode::kMidBattle, totalTurns);
    const TurnDateText ending = turnDateText(ctx.paths, model_.set.info, totalTurns);
    in.title = title_.format(ctx.paths, model_);
    in.endingTime = ending.time;
    in.endingDate = ending.date;
    auto rep = std::make_unique<ReportScreen>(std::move(in));
    // `returnTo`: the tent entry route (gameplay.md §4: reached FROM the tent)
    // reopens the tent; the menu-bar entry passes kClose to return to battle.
    rep->setOnDismiss([this, returnTo](AppContext&) { pendingOverlay_ = returnTo; });
    rep->enter(ctx);
    overlay_ = std::move(rep);
}

void BattleScreen::openObjectivesReport(AppContext& ctx, OverlayTransition returnTo) {
    const BattlePhaseChange phase(ctx.screens, inputPhase_);
    // gameplay.md §4: the tent's "objectives report" REUSES the pre-battle
    // briefing screen. It gets a COPY of the model (a read-only view) and its
    // objectives-report mode redirects done/Escape back to whichever route
    // opened it (the tent, or -- via the menu bar -- straight back to battle).
    // 004493b0: menu 0x9ca1 arms 4fd490. Tent hotspot 0x67 sets 4fe46c
    // and leaves a previous arm alone.
    if (returnTo == OverlayTransition::kClose) model_.intelligenceNoticePending = true;
    auto brief = std::make_unique<BriefingScreen>(model_);
    brief->setObjectivesReportMode(
        [this, returnTo](AppContext&) { pendingOverlay_ = returnTo; });
    brief->enter(ctx);
    // The tent's hotspot 0x67 (004caeb0) and menu command 0x9ca1 (004d03b0, push 0x3e0 at 4d141d) enter
    // 0x3e0 through state_ChangePhase, which plays id 2 (Batcry_F) there as before the battle (0043cce0;
    // #185).
    playMusic(ctx, musicFileForId(2));
    overlay_ = std::move(brief);
}

void BattleScreen::openArmory(AppContext& ctx, OverlayTransition returnTo) {
    const BattlePhaseChange phase(ctx.screens, inputPhase_);
    // AL §11: the lists come from 004ae240's marks over every unit slot (rebuildFightFlags) and the
    // delete-time stores since (recordMidBattleDeletes), the money is this battle's 7d0fa8, and the
    // stock's year is the current turn's. Side and money key on g_CampaignSideFlag (4cc30c, 4cdf71,
    // 4cf5bf; pins-s48-shell.md §2): the current player in hotseat (#253).
    ArmoryMidBattle in;
    in.scenarioName = model_.set.info.fullName;
    in.orgs = model_.set.roster.orgs;
    rebuildFightFlags(in.orgs, model_.state, model_.state.scenarioLevel);
    recordMidBattleDeletes(in.orgs, model_.state);  // 0046c670's 004ae1d0 since the load
    in.state = &model_.state;
    in.leaderRecords = &model_.set.roster.leaders;
    in.ranks = &model_.set.ranks;
    in.side = campaignSideFlag();
    in.money = model_.state.losses.weaponCostCaptured[size_t(in.side)];
    in.yearIndex = yearIndexAtTurn(ctx.paths, model_.set.info, model_.state.turn);
    auto armory = std::make_unique<ArmoryScreen>(std::move(in));
    armory->setOnDone([this, returnTo](AppContext& c) {
        // ArmoryPainter::load installs WEAP_BIG's CMAP over entries 10..245, the battle's cycle range
        // included. Either way out restores the battle's own palette first; the tent then installs its
        // backdrop's over it, as it does on every open.
        c.palette.setMaster(battlePalette_);
        c.style.resolve(c.palette.master());
        pendingOverlay_ = returnTo;
    });
    armory->enter(ctx);
    overlay_ = std::move(armory);
}

void BattleScreen::openHospitalReport(AppContext& ctx) {
    const BattlePhaseChange phase(ctx.screens, inputPhase_);
    // 0x9cd9 sets [0x4fe538] = 1 and enters 0x3d8 (4d238f..4d2399). 004013b0 reads g_CampaignSideFlag's
    // "%s%d.txt", the file the last interlude's 004ab480 wrote. DEVIATION (#287, deviations.md row 31):
    // that file is outside the original's save, so it can be another playthrough's report; the port keeps
    // the text in CampaignRun::report, which the campaign save carries. Before the first interlude it is
    // empty.
    const std::string& text = ctx.campaign->report.text[size_t(campaignSideFlag())];
    auto report = std::make_unique<HospitalReportScreen>(text);
    // Done (00401000 cmd 3 with [0x4fe538] set) leaves through 004ddd40 back to the battle: kClose
    // restores the battle's palette and music.
    report->setOnDone([this](AppContext&) { pendingOverlay_ = OverlayTransition::kClose; });
    report->enter(ctx);
    // state_ChangePhase(0x3d8) plays id 12 (Grace), as in the interlude (0043cce0).
    playMusic(ctx, musicFileForId(12));
    overlay_ = std::move(report);
}

std::optional<std::string> BattleScreen::requireScenarioStem(AppContext& ctx) const {
    std::string stem = model_.set.manifestPath.stem().string();
    if (stem.empty()) {
        // game_set.h's own citation: empty means a hand-built fixture never
        // routed through loadScenarioSet, not a scenario literally named "".
        if (ctx.screens)
            ctx.screens->showNotice(ctx, "This battle has no scenario identity to save (dev fixture?).");
        return std::nullopt;
    }
    return stem;
}

bool BattleScreen::openSaveAs(AppContext& ctx, OverlayTransition onClose) {
    std::optional<SaveGame> sg = snapshotForSave(ctx);
    if (!sg) return false;
    // displayName is left at buildSaveGame()'s own default -- the shell
    // screen fills it from whatever the player types/picks (doSave()'s own
    // citation).

    ctx.pendingLoadSaveMode = LoadSaveShellMode::kSave;
    ctx.pendingSaveName = currentSaveName_;  // "" pre-fills nothing (a new save)

    auto shell = std::make_unique<LoadSaveShellScreen>();
    shell->setPendingSaveGame(std::move(*sg));
    LoadSaveShellScreen* raw = shell.get();
    shell->setOnDismiss([this, raw, onClose](AppContext&) {
        // raw stays valid until pendingOverlay_ actually applies (handleEvent's
        // own "overlay is never freed mid-method" ordering, above) -- read its
        // result BEFORE requesting the close.
        if (!raw->lastSavedName().empty()) currentSaveName_ = raw->lastSavedName();
        pendingOverlay_ = onClose;
    });
    shell->enter(ctx);
    overlay_ = std::move(shell);
    return true;
}

void BattleScreen::openLoadShell(AppContext& ctx) {
    ctx.pendingLoadSaveMode = LoadSaveShellMode::kLoad;
    auto shell = std::make_unique<LoadSaveShellScreen>();
    shell->setOnDismiss([this](AppContext&) { pendingOverlay_ = OverlayTransition::kClose; });
    shell->enter(ctx);
    overlay_ = std::move(shell);
}

void BattleScreen::toggleMenuBar() {
    const bool show = !menuBar_.barVisible();
    menuBar_.setVisible(show);
    // The content shift (DAT_005f4de8): the map's whole screen origin drops by
    // the bar height while it's visible, so its first row clears the bar (see
    // Camera::setContentTopY / menu.md). No-op if assets failed to load
    // (camera_ unset -- "screen never half-enters").
    if (camera_) camera_->setContentTopY(show ? MenuBar::kHeight : 0);
}

bool BattleScreen::pressHudButton(const UiEvent& e) {
    // No click reaches here on a computer half: the frame is disabled (#405, routeEvent). So 004c3ca0
    // tests no side for End Turn, Undo or Zoom, and ButtonBar1's own test below never fires in play.
    const bool aiTurn = aiControlsCurrentSide();
    // TurnDisplay (004c3ca0) zone 0x367: the feedback, then the turn advance.
    if (hud_.buttonClicked(e, BattleHud::kEndTurnButtonIndex)) {
        if (model_.placingCommanderOrg) return true;
        startButtonPress(BattleHud::kEndTurnButtonIndex, [this](AppContext& c) { endTurn(c); });
        return true;
    }
    // 004c3ca0, zone 0x37f.
    if (hud_.buttonClicked(e, BattleHud::kZoomButtonIndex)) {
        startButtonPress(BattleHud::kZoomButtonIndex, [this](AppContext& c) { toggleZoom(c); });
        return true;
    }
    // Zone 0x380: only with an undo pending (g_UndoSnapshotPending, 4c3f72); otherwise
    // audio_PlaySfx(0x41b), which plays nothing (4c3fdd). Then it posts 0x9cc3 (004d03b0:801-829).
    if (hud_.buttonClicked(e, BattleHud::kUndoButtonIndex)) {
        if (model_.placingCommanderOrg) return true;
        if (!undo_.empty())
            startButtonPress(BattleHud::kUndoButtonIndex, [this](AppContext&) { undoLastOrder(); });
        return true;
    }
    for (const int index : {BattleHud::kDigInButtonIndex, BattleHud::kRestButtonIndex,
                            BattleHud::kFormationButtonIndex}) {
        if (!hud_.buttonClicked(e, index)) continue;
        if (!aiTurn) pressButtonBar1(index);
        return true;
    }
    // ButtonBar2 (0048a110) checks 004869b0(1) before either button's feedback (#246, #249); on a
    // computer half the frame gate stops the click first (#405). The Tent button (0x35a) has no
    // g_CampaignSideFlag test, unlike menu command 0x9c74.
    if (hud_.buttonClicked(e, BattleHud::kTentButtonIndex)) {
        if (!panelClicksRefused())
            startButtonPress(BattleHud::kTentButtonIndex, [this](AppContext& c) { openCommandTent(c); });
        return true;
    }
    // Zone 0x359 toggles the strip (004d2d10).
    if (hud_.buttonClicked(e, BattleHud::kMenuButtonIndex)) {
        if (!panelClicksRefused())
            startButtonPress(BattleHud::kMenuButtonIndex, [this](AppContext&) { toggleMenuBar(); });
        return true;
    }
    return false;
}

void BattleScreen::pressButtonBar1(int index) {
    // No selected unit of the side playing returns silently (004bad20: DAT_005e1730 == -1); then each
    // zone's pre-check, whose refusal returns silently with no text (its silent twin runs first; av.md).
    if (index == BattleHud::kDigInButtonIndex) {
        // 0x355: class 2 runs 004bbf30 and flashes 5812da (4baed9), the others 004bb9d0 and 58300b.
        if (!input_.checkDigIn().ok) return;
        const BattleUnit& unit = model_.state.units[size_t(*input_.ownSideSelection())];
        startButtonPress(index, [this](AppContext& c) { orderWithResupply(c, PendingResupply::kDigIn); },
                         unitClassOf(unit, unitTypes_) == 2);
    } else if (index == BattleHud::kRestButtonIndex) {
        // 0x356 (004bb500).
        if (!input_.checkRest().ok) return;
        startButtonPress(index, [this](AppContext& c) { orderWithResupply(c, PendingResupply::kRest); });
    } else if (index == BattleHud::kFormationButtonIndex) {
        // 0x357 (0045d9c0). 00485090 skips the sound for this zone alone (485108); the order's own
        // FormationChange voice follows.
        if (!input_.checkFormationToggle().ok) return;
        startButtonPress(index, [this](AppContext&) { input_.issueFormationToggle(); });
    }
}

void BattleScreen::startButtonPress(int index, ButtonPressFlash::Effect effect, bool classTwoDigIn) {
    if (index != BattleHud::kFormationButtonIndex) input_.playRow(kSoundFxButpressRow);  // 485108..48511b
    hud_.setPressedButton(index, classTwoDigIn);
    buttonPress_.start(index, std::move(effect));
}

void BattleScreen::advanceButtonPress(AppContext& ctx, double dtSeconds) {
    std::optional<ButtonPressFlash::Finished> done = buttonPress_.advance(dtSeconds);
    if (!buttonPress_.pressedShowing()) hud_.setPressedButton(std::nullopt);
    if (!done) return;
    finishPress(ctx, done->effect, done->queued);
}

void BattleScreen::finishPress(AppContext& ctx, const ButtonPressFlash::Effect& action,
                               const std::vector<UiEvent>& held) {
    // The action, wrapped as handleEvent wraps an event (the unit queue, then Auto-Select's Skip).
    unitCycle_.sync(model_, unitTypes_);
    const unsigned phase = inputPhase_;
    action(ctx);
    settleAutoSelect(ctx);
    replayHeldInput(ctx, held, phase);
}

void BattleScreen::replayHeldInput(AppContext& ctx, const std::vector<UiEvent>& held, unsigned phase) {
    for (const UiEvent& event : held) {
        if (phase != inputPhase_ && event.type != UiEvent::MouseMove && event.type != UiEvent::MouseWheel) continue;
        handleEvent(ctx, event);
    }
}

void BattleScreen::undoLastOrder() {
    const std::optional<int> undone = undo_.lastUnit();
    if (!undo_.undoLast(model_.state)) return;
    endMoveAnimation();  // a stale in-flight animation would reference a reverted state
    input_.clearPendingAutoSkip();  // the undone order's Auto-Select Skip goes with it
    // Undo 0x9cc3 (004d03b0:801-829): the restored unit becomes the selection
    // ([0x5e1730] = g_UndoUnitIndex, input_SelectUnitAndSync -> 0042af20), its done flag
    // clears (4d1d9f..4d1dac) and the camera centres on it (004b7660 under [0x5f4e98] = 1).
    input_.resetCharge(model_.state.currentSide);
    hud_.setUndoEnabled(!undo_.empty());
    if (undone && *undone >= 0 && size_t(*undone) < model_.state.units.size()) {
        selectUnit(*undone);
        unitCycle_.setDone(*undone, false);
        centerCameraOnHex(model_.state.units[size_t(*undone)].hexId);
    } else {
        input_.recomputeMoveRange();
    }
}

void BattleScreen::beginCommanderAssignment(AppContext& ctx) {
    if (anyModalOpen() || aiControlsCurrentSide() || model_.placingCommanderOrg) return;
    const auto source = input_.resolvePanelUnit(model_.state.currentSide);
    if (!source) return;
    const auto commander = reassignableCommander(model_.state, *source, unitTypes_);
    if (!commander) {
        if (ctx.screens)
            ctx.screens->showNotice(ctx, "To reassign commanders, the selected unit\n"
                                         "must have a commander and\nalso have full movement points.");
        return;
    }
    // 004d12a0..004d132b: string 658 is an instruction, with no Yes/No decision.
    const LeaderState& leader = model_.state.leaders[size_t(*commander)];
    const auto& ranks = model_.set.ranks.rows;
    const auto& leaders = model_.set.roster.leaders;
    std::string who;
    if (leader.rankIdx >= 0 && size_t(leader.rankIdx) < ranks.size() && ranks[size_t(leader.rankIdx)].raw.size() > 1)
        who = ranks[size_t(leader.rankIdx)].raw[1] + " ";
    who += size_t(*commander) < leaders.size() ? leaders[size_t(*commander)].name : leader.name;
    if (ctx.screens)
        ctx.screens->showNotice(ctx, who + " may be reassigned to any of his subordinate units.\n"
                                           "Left click to assign, Right click to cancel.");
    model_.placingCommanderOrg = model_.state.units[size_t(*source)].attachedOrgIdx;
}

void BattleScreen::commanderMapClick(const UiEvent& e) {
    if (e.rightButton) {  // 00417010
        model_.placingCommanderOrg.reset();
        return;
    }
    const auto hex = pixelToHex(*camera_, e.x, e.y);
    const auto source = input_.resolvePanelUnit(model_.state.currentSide);
    if (!hex || !source || !originalHexOnMap(model_.set.map, hex->col, hex->row)) return;
    const int org = *model_.placingCommanderOrg;
    if (model_.state.units[size_t(*source)].attachedOrgIdx != org) return;
    const auto& orgs = model_.set.roster.orgs;
    const int gate = size_t(org) < orgs.size() ? orgs[size_t(org)].f21 : 0;  // 004dc7c2
    const auto target = reassignCommander(model_.state, *source, hex->col * 100 + hex->row, unitTypes_, gate);
    if (!target) return;
    undo_.clear();  // C goes through input_SubmitCommand, 44bbd5..44bc04
    hud_.setUndoEnabled(false);
    selectUnit(*target);
    commanderHoldMs_ = 500;
}

void BattleScreen::syncDisplayMenu() {
    const auto& display = model_.display;
    menuBar_.setChecked(menu_cmd::kGrid, display.grid);
    menuBar_.setChecked(menu_cmd::kOverview, hud_.overviewVisible());
    menuBar_.setChecked(menu_cmd::kTimesDefended, display.defended);
    menuBar_.setChecked(menu_cmd::kRangeGrayout, display.grayout);
    for (size_t i = 0; i < menu_cmd::kHighlights.size(); ++i)
        menuBar_.setChecked(menu_cmd::kHighlights[i], display.highlight == static_cast<BattleModel::Highlight>(i));
}

void BattleScreen::syncMapReports() {
    for (size_t i = 0; i < kMapReportCommands.size(); ++i)
        menuBar_.setChecked(kMapReportCommands[i], reports_.active(static_cast<MapReport>(i)));
}

void BattleScreen::dispatchMenuCommand(AppContext& ctx, int command) {
    auto& display = model_.display;
    for (size_t i = 0; i < menu_cmd::kHighlights.size(); ++i) {
        if (command != menu_cmd::kHighlights[i]) continue;
        const auto choice = static_cast<BattleModel::Highlight>(i);
        if (display.highlight == choice) display.highlight.reset();
        else display.highlight = choice;
        syncDisplayMenu();
        return;
    }
    for (size_t i = 0; i < kMapReportCommands.size(); ++i) {
        if (kMapReportCommands[i] != command) continue;
        if (!anyModalOpen()) {
            reports_.toggle(static_cast<MapReport>(i));
            syncMapReports();
        }
        return;
    }
    // Only the WIRED items reach here (MenuBar consumes greyed items inert);
    // every case reuses an existing lane rather than forking a parallel path.
    switch (command) {
        case menu_cmd::kOptions:
            if (!anyModalOpen() && ctx.prefs) {
                overlay_ = std::make_unique<OptionsScreen>(OptionsScreen::Battle{
                    !model_.state.fogOfWar, model_.state.lineOfSight,
                    [this](AppContext& app) { playBattleMusic(app, model_.night); },
                    [this] { pendingOverlay_ = OverlayTransition::kCloseOptions; }});
                overlay_->enter(ctx);
            }
            break;
        case menu_cmd::kNew:
            // 0x9c47 (004d03b0, 4d072a): 00486980(1) refuses New silently, as it does the tent
            // (#253 audit); Exit has no such gate.
            if (campaignSideMenuRefused()) break;
            [[fallthrough]];
        case menu_cmd::kExit:
            // menu.md: both gate on the SAME confirm modal (FUN_00483e50) before
            // abandoning the battle. RESOLVED in the T15 live-oracle session
            // (owner at keyboard, screenshots of the original):
            //  - Verbatim prompt for BOTH: "Do you wish to abort the game in
            //    progress?" -- string id 214 (STRINGTABLE bundle
            //    re/export-resources/string_14.txt; strings.txt @ 0081c0ec,
            //    xref 0041a570). NOT id 213 ("...the current game?").
            //  - Yes routing DIVERGES: File->New returns to the MAIN MENU;
            //    File->Exit quits the whole APPLICATION (handled below via
            //    confirmModalCommand_). NO victory-point-forfeit prompt (id 406
            //    is a separate mid-battle board-exit flow, not this one).
            // Wood-styled like the turn modal.
            confirmModalCommand_ = command;
            openConfirmModal(ModalKind::kConfirm,
                              std::make_unique<ConfirmModal>("Do you wish to abort the game in progress?"));
            break;
        case menu_cmd::kEndTurn:
            // The SAME end-turn lane the HUD button/Cmd-T accelerator use --
            // and the SAME guard (aiControlsCurrentSide()'s own citation).
            // Stage 7 Task 15 fix round wave 2 (review-caught census gap):
            // the menu bar stays live/visible during an AI half BY DESIGN
            // (a human watching a vs-AI battle can still open File/Game
            // Controls), but this ONE command must not -- it was the sole
            // menu item both enabled at enter() AND left ungated, letting a
            // human end the AI's OWN half on its behalf. Belt-and-suspenders
            // with the setEnabled(..., !aiControlsCurrentSide()) calls below
            // (finishEndTurn()/enter()), which grey the item so it reads as
            // inert rather than silently doing nothing -- this guard is what
            // actually stops it if dispatchMenuCommand is ever reached another
            // way (e.g. a future test seam bypassing the greyed hit-test).
            if (!aiControlsCurrentSide() && !model_.placingCommanderOrg) endTurn(ctx);
            break;
        case menu_cmd::kZoom:
            if (!anyModalOpen()) toggleZoom(ctx);  // 004d03b0, no press flash on menu or accelerator
            break;
        case menu_cmd::kGrid:
        case menu_cmd::kOverview:
        case menu_cmd::kRangeGrayout:
        case menu_cmd::kTimesDefended:
            // 004d03b0 gates G/O/Ctrl-M on 004869b0(1). I has no AI gate.
            if (command != menu_cmd::kTimesDefended && panelClicksRefused()) break;
            if (command == menu_cmd::kGrid) display.grid = !display.grid;
            if (command == menu_cmd::kOverview) hud_.setOverviewVisible(!hud_.overviewVisible());
            if (command == menu_cmd::kRangeGrayout) display.grayout = !display.grayout;
            if (command == menu_cmd::kTimesDefended) display.defended = !display.defended;
            syncDisplayMenu();
            break;
        case menu_cmd::kCommandTent:
            // Refused silently otherwise (004869b0's sfx 0x41b is a dead row). The tent
            // returns to battle on close (kClose), unlike the two reports below.
            if (!campaignSideMenuRefused()) openCommandTent(ctx);
            break;
        case menu_cmd::kCasualtyReport:
            // 0x9c95 (4d0e41) and 0x9ca1 (4d13b4): 00486980(1) refuses both silently, as it does the
            // tent. Entered DIRECTLY from the menu: dismiss returns to BATTLE, not the
            // tent (Task 13 return-target coupling -- see openCasualtyReport).
            if (!campaignSideMenuRefused()) openCasualtyReport(ctx, OverlayTransition::kClose);
            break;
        case menu_cmd::kObjectivesReport:
            if (!campaignSideMenuRefused()) openObjectivesReport(ctx, OverlayTransition::kClose);
            break;
        case menu_cmd::kWeaponPurchase:
            // 0x9cd8 (004d03b0, bytes 4d22e4..4d233c): 00486980(1) refuses it as the tent's command is
            // refused, silently (004869b0's SFX 0x41b is a dead row). Done returns to the battle (AS §6.2).
            if (!campaignSideMenuRefused()) openArmory(ctx, OverlayTransition::kClose);
            break;
        case menu_cmd::kReinforcementsReport:
            // 004d1364 calls 004869b0(1) directly, including on the other hotseat half.
            if (!panelClicksRefused()) openReinforcements(ctx, OverlayTransition::kClose);
            break;
        case menu_cmd::kHospitalReport:
            // 0x9cd9 (004d03b0, 4d234b..4d23b1): the handler's own g_IsCampaignGame test (4d234b), then
            // 00486980(1) (4d2358) as 0x9cd8.
            if (ctx.campaign && !campaignSideMenuRefused()) openHospitalReport(ctx);
            break;
        case menu_cmd::kSaveGame:
        case menu_cmd::kSaveAs:
            // 0049e0b0 refuses either computer side silently. The campaign's post-battle
            // prompt calls openSaveAs separately, after autoplay ends (004c0800).
            if (aiControlsCurrentSide()) break;
            if (anyModalOpen()) {
                if (ctx.screens) ctx.screens->showNotice(ctx, "Sir, we cannot save a game right now.");
                break;
            }
            if (command == menu_cmd::kSaveAs || currentSaveName_.empty()) {
                openSaveAs(ctx);
                break;
            }
            if (std::optional<SaveGame> sg = snapshotForSave(ctx)) {
                sg->displayName = currentSaveName_;
                if (!writeSaveFile(ctx.userSaveDir / (currentSaveName_ + ".sav"), *sg))
                    if (ctx.screens) ctx.screens->showNotice(ctx, "Could not save the game.");
            }
            break;
        case menu_cmd::kLoadGame:
            if (anyModalOpen()) {
                if (ctx.screens) ctx.screens->showNotice(ctx, "Sir, we cannot load a game right now.");
                break;
            }
            // menu.md: gates on the SAME abandon-game confirm as New/Exit
            // (string id 214) -- the Yes branch (handleEvent's confirmModal_
            // block, above) opens the Load-mode overlay.
            confirmModalCommand_ = command;
            openConfirmModal(ModalKind::kConfirm,
                              std::make_unique<ConfirmModal>("Do you wish to abort the game in progress?"));
            break;
        case menu_cmd::kReassignCommander:
            beginCommanderAssignment(ctx);
            break;
        case menu_cmd::kSelectNextUnit:
        case menu_cmd::kSelectPreviousUnit:
            // 004869b0 and the 004ffa08 commander mode gate.
            if (anyModalOpen() || model_.placingCommanderOrg) break;
            cycleSelection(command == menu_cmd::kSelectNextUnit ? UnitCycle::Step::kNext
                                                                : UnitCycle::Step::kPrevious);
            break;
        case menu_cmd::kSkipUnit:
            // 0x9c9e (U5): no 004869b0 gate of its own; 0044a5d0 does nothing under g_AiAutoPlay.
            if (aiControlsCurrentSide() || anyModalOpen() || model_.placingCommanderOrg) break;
            skipUnit(ctx);
            break;
        case menu_cmd::kCenterOnUnit:
            // 0x9c8c (U6): 004869b0 and a selection, then 004b7660 with [0x5f4e98] = 1.
            if (panelClicksRefused() || anyModalOpen() || !model_.selectedUnit) break;
            if (const BattleUnit& u = model_.state.units[size_t(*model_.selectedUnit)]; BattleState::occupiesBoard(u))
                centerCameraOnHex(u.hexId);
            break;
        case menu_cmd::kDigIn:
        case menu_cmd::kRestAndResupply:
        case menu_cmd::kChangeFormation:
            // 0x9c97 / 0x9c98 / 0x9c99 (004d03b0:413-438): 004869b0 and a selection, then the zone posted to
            // ButtonBar1 (DAT_004feca0 = 0x355 / 0x356 / 0x357, WM_LBUTTONDOWN), so the item is its button:
            // the same pre-check, feedback and order. The ladder's own message loop (004bc7c0) lets no
            // menu command through, hence anyModalOpen. DEVIATION (#252): 004869b0(1) (4d0f26) refuses only side
            // 1's computer half in single-player; the port refuses every computer half. This is the
            // accelerators' path: a menu-bar click never arrives on a computer half (#405).
            if (aiControlsCurrentSide() || anyModalOpen()) break;
            pressButtonBar1(command == menu_cmd::kDigIn             ? BattleHud::kDigInButtonIndex
                            : command == menu_cmd::kRestAndResupply ? BattleHud::kRestButtonIndex
                                                                    : BattleHud::kFormationButtonIndex);
            break;
        default:
            // Not wired: nothing to do (MenuBar shouldn't have dispatched it).
            break;
    }
}

void BattleScreen::devShowMenuBar(int openColumn) {
    // Screenshot seam (--menubar): show the strip (with the content shift) and,
    // if openColumn >= 0, drop that column's menu -- for the bar-closed/open/
    // menu-dropped eyeball vs oracle capture 30.
    if (!menuBar_.barVisible()) toggleMenuBar();
    if (openColumn >= 0) {
        const Rect h = menuBar_.headerRect(openColumn);
        menuBar_.handleEvent(UiEvent::mouseDown(h.x + h.w / 2, h.y + h.h / 2));
    }
}

void BattleScreen::devOpenCommandTent(AppContext& ctx) { openCommandTent(ctx); }

void BattleScreen::devOpenCasualtyReport(AppContext& ctx) { openCasualtyReport(ctx); }

void BattleScreen::devOpenObjectivesReport(AppContext& ctx) {
    openObjectivesReport(ctx, OverlayTransition::kClose);
}

void BattleScreen::devOpenEndgameReport(AppContext& ctx) {
    const int total = battleTurnCount(ctx.paths, model_.set.info);
    // A synthetic turn-limit end (no decisive winner) so the grade comes
    // straight from the live VP totals -- the same path finishEndTurn takes.
    openEndgameReport(ctx, BattleEndResult{true, BattleEndReason::kTurnLimit, -1}, total);
}

void BattleScreen::applyOverlayTransition(AppContext& ctx) {
    const OverlayTransition t = pendingOverlay_;
    pendingOverlay_ = OverlayTransition::kNone;
    switch (t) {
        case OverlayTransition::kNone:
            return;
        case OverlayTransition::kCloseOptions:
            // Dialog 190 never changed phase, palette or track on dismissal.
            overlay_.reset();
            updateCursor(ctx, false);
            return;
        case OverlayTransition::kClose: {
            // The Load/Save window has its own message loop (004d4f90).
            const BattlePhaseChange phase(ctx.screens, inputPhase_,
                                           overlay_->phase() != GamePhase::LoadSaveShell);
            // Back to the battle: drop the overlay and restore the battle's
            // own palette (the overlay installed its backdrop's). The original
            // leaves the tent and the reports through 004ddd40, which re-enters
            // 0x3a0/0x3a1: state_ChangePhase (0043cce0) re-picks the battle
            // music there, replacing the tent's tune or Taps (#182).
            overlay_.reset();
            updateCursor(ctx, false);
            ctx.palette.setMaster(battlePalette_);
            ctx.style.resolve(ctx.palette.master());
            playBattleMusic(ctx, model_.night);
            return;
        }
        case OverlayTransition::kOpenTent:
            openCommandTent(ctx);
            return;
        case OverlayTransition::kOpenReinforcements:
            openReinforcements(ctx, OverlayTransition::kOpenTent);
            return;
        case OverlayTransition::kOpenCasualty:
            openCasualtyReport(ctx);
            return;
        case OverlayTransition::kOpenObjectives:
            openObjectivesReport(ctx);
            return;
        case OverlayTransition::kOpenResult:
            openResultScreen(ctx);
            return;
        case OverlayTransition::kOpenArmory:
            openArmory(ctx);  // from the tent, back to the tent
            return;
    }
}

std::string BattleScreen::buildArrivalMessage(const std::vector<ArrivalInfo>& arrivals) const {
    // gameplay.md §6b: "<name> (<org>), <type> has arrived." per formation.
    // orders.md §5c flags the original as Ghidra-ambiguous between one
    // modal PER formation and one COMBINED modal for the whole half -- the
    // plan's 2026-07-11 amendment picks the combined reading (the data
    // needed is identical either way; fewer required clicks on a
    // multi-arrival half), cited here rather than silently assumed.
    if (arrivals.empty()) return "";
    const int descCol = findColumn(unitTypes_, "Description");
    std::string msg;
    for (const ArrivalInfo& a : arrivals) {
        // These are the acting side's own arrivals (004c0320). For retries the
        // incoming hotseat player may already have a different fog view.
        if (a.stateIndex < 0 || size_t(a.stateIndex) >= model_.state.units.size()) continue;
        const BattleUnit& bu = model_.state.units[size_t(a.stateIndex)];
        const UnitRecord* rec = unitRecordOf(bu, model_.set.roster);
        if (!rec) continue;
        const UnitRecord& u = *rec;
        const int orgIdx = model_.set.roster.orgIndex(u);
        const std::string orgName = orgIdx >= 0 ? model_.set.roster.orgs[size_t(orgIdx)].name : "";
        const std::string typeDesc = cellStringAt(unitTypes_, bu.unitTypeIdx, descCol, "");
        if (!msg.empty()) msg += "\n";
        msg += u.name + " (" + orgName + "), " + typeDesc + " has arrived.";
    }
    return msg;
}

void BattleScreen::beginHalfModalSequence(AppContext& ctx, const EndHalfResult& result) {
    // #405: 004bf710 disables the frame for a computer half before its handover box, and
    // EnableWindow(FALSE) sends WM_CANCELMODE, which ends the frame's menu loop: an open dropdown
    // (Ctrl+T or the timer ending the half) closes.
    if (aiControlsCurrentSide()) menuBar_.closeMenu();
    modalQueue_.clear();
    modalQueuePurpose_ = ModalQueuePurpose::kHalfTransition;

    // 4c062d: arrival notices use audience 0 on the half that placed the units.
    // The retry ran before the flip (4bf72d). Its human may still need to click OK.
    if (const std::string msg = buildArrivalMessage(result.endingSideArrivals); !msg.empty())
        queueNotice(0, msg, {}, 1 - model_.state.currentSide);

    // 4bfd26..4bfd5a consumes the arm even on a human opening. Audience
    // 2 selects the computer half. Hotseat bypasses the entire call.
    if (std::exchange(model_.intelligenceNoticePending, false) && !hotseat())
        queueNotice(2, "Enemy troop movements detected!\nPlease wait while we gather intelligence.",
                    {}, std::nullopt, 30);

    // (2) the handover modal for the NOW-current side/turn.
    const int totalTurns = battleTurnCount(ctx.paths, model_.set.info);
    turnModalMessage_ = sideName(model_.state.currentSide) +
                        " Commander: Prepare to issue orders.\nTurn " +
                        std::to_string(model_.state.turn) + " out of " + std::to_string(totalTurns);
    queueNotice(0, turnModalMessage_);  // 4bfe98..4bfe9c
    turnSecondsLeft_.reset();
    if (ctx.prefs && ctx.prefs->timeLimit != TimeLimit::None && !result.battleEnd.over) {
        // 4bfea4..4bfec9 arms timer 17 after the handover, before the sweep and arrivals.
        modalQueue_.emplace_back([this, limit = ctx.prefs->timeLimit](AppContext&) {
            constexpr int minutes[] = {0, 5, 10, 15, 20, 30};
            turnSecondsLeft_ = 60 * minutes[static_cast<size_t>(limit)];
        });
    }

    // 00497f60 at 4bfede follows the handover (4bfea1). Each 00497760 finishes
    // its walk and notices before the sweep considers the next unit (#261, #296).
    std::span<const RoutNotice> notices = sweepRoutNotices_;
    for (const auto& flight : sweepRoutFlights_) {
        queueRoutFlight(flight);
        queueRoutNotices(notices.first(flight.sweepNoticeCount));
        notices = notices.subspan(flight.sweepNoticeCount);
    }
    sweepRoutFlights_.clear();
    queueRoutNotices(notices);
    sweepRoutNotices_.clear();

    // #83: the sweep deleted the new side's last unit, so 004c02d0 skipped its arrivals ([0x4ed160] set) and the delete's re-entry of
    // 004bf710 ends the battle with no second handover. The state is post-flip, and post-turn++ only when
    // the new side is the first player (the 0x3a0 arm, the recorded deviation: the report then reads the
    // advanced turn). The report opens once the queue is dismissed (openNextModal).
    // DEVIATION (#242): stop here even if the queue has no head. Resuming the original's
    // 4bffe0 check after 004c0800 can ask to save the same campaign result twice.
    if (result.battleEnd.over) {
        modalQueuePurpose_ = ModalQueuePurpose::kSweepBattleEnd;
        pendingSweepBattleEnd_ = result.battleEnd;
        openNextModal(ctx);
        return;
    }

    // (3) the NEW side's own start-half arrivals.
    if (const std::string msg = buildArrivalMessage(result.arrivals); !msg.empty())
        queueNotice(0, msg);

    openNextModal(ctx);
}

void BattleScreen::startModalQueue(ModalQueuePurpose purpose) {
    modalQueue_.clear();
    pendingAttackTable_.reset();
    modalQueuePurpose_ = purpose;
}

void BattleScreen::openNextModal(AppContext& ctx) {
    // A walk yields until update stops its voice. A filtered notice or an absent walk never blocks.
    while (!modalQueue_.empty() && modalQueue_.front().action) {
        auto action = std::move(modalQueue_.front().action);
        modalQueue_.pop_front();
        action(ctx);
        if (rangedShot_ || (moveAnim_ && moveAnim_->fleeing)) return;
    }
    if (modalQueue_.empty()) {
        if (modalQueuePurpose_ == ModalQueuePurpose::kSweepBattleEnd) {
            modalQueuePurpose_ = ModalQueuePurpose::kHalfTransition;
            const BattleEndResult end = *pendingSweepBattleEnd_;
            pendingSweepBattleEnd_.reset();
            openEndgameReport(ctx, end, battleTurnCount(ctx.paths, model_.set.info));
            return;
        }
        // 0048aba0 -> 004175e0 -> 0042af20, after the last notice, or
        // immediately after the clips when reports are disabled (#276).
        if (modalQueuePurpose_ == ModalQueuePurpose::kAttackResult) {
            hud_.releaseChargeIcon();
            // The combat tail deletes trapped units after the report (48c3dd, 48c462).
            // DEVIATION (#83, #91): test both sides, including zero men, before a queued
            // board exit can score or an empty attacker can hand over one more half.
            if (eitherSideEliminated(model_.state)) {
                input_.clearPendingBoardExit();
                input_.clearPendingAutoSkip();
                const int total = battleTurnCount(ctx.paths, model_.set.info);
                openEndgameReport(ctx, TurnController::checkBattleEnd(model_.state, total), total);
                return;
            }
        }
        // 0044bd20 dispatches the queued E after A, including a second-ladder refusal (#174).
        if ((modalQueuePurpose_ == ModalQueuePurpose::kAttackResult ||
             modalQueuePurpose_ == ModalQueuePurpose::kAttackRefusal) && input_.pendingBoardExit() && !moveAnim_)
            finishBoardExit(ctx, true);
        // 004161e0 416b7a runs the click's attack path once 0045bd70's NOTICE has returned.
        if (modalQueuePurpose_ == ModalQueuePurpose::kMoveRefusal) {
            if (const std::optional<AttackResult> atk = input_.takeDeferredAttack()) dispatchAttackOutcome(ctx, atk);
            return;
        }
        if (modalQueuePurpose_ == ModalQueuePurpose::kHalfTransition) {
            selectFirstPlayerUnit();
            // DEVIATION (#385): resume a spent half. With the load flag set, 0040bfa0's
            // advance can skip every remaining turn without refreshing movement.
            if (!model_.selectedUnit && halfStart_ != HalfStart::kRestore) {
                // 4bffe0..4c0006: notice 401, then advance without the End Turn resupply prompt.
                modalQueuePurpose_ = ModalQueuePurpose::kEmptyHalf;
                queueNotice(0, "Sir, there are no more troops to\nissue orders to! We must sit\n"
                               " tight until our reinforcements arrive.", "ILLEGAL ACTION");
                if (!modalQueue_.empty()) openNextModal(ctx);
                return;
            }
            halfStart_ = HalfStart::kPlaying;
            centerCameraOnFirstPlayerUnit();
            // 0040bfa0 40c5c6: a load re-selects the saved selection after the auto-select (#103).
            if (pendingRestoredSelection_) selectUnit(*pendingRestoredSelection_);
            pendingRestoredSelection_.reset();
        }
        return;
    }
    assert(!modalQueue_.front().action);
    const QueuedModal next = modalQueue_.front();
    modalQueue_.pop_front();
    // turnModalMessage_ already tracks the handover text on its own (set at
    // beginHalfModalSequence's build time, independent of queue position,
    // per its own documented "before AND after dismiss" contract) -- this
    // only needs to catch the others.
    if (next.text != turnModalMessage_) lastQueuedModalMessage_ = next.text;
    auto box = std::make_unique<NoticeBox>(next.text);
    if (!next.title.empty()) box->setTitle(next.title);
    openTurnModal(std::move(box));
    noticeSecondsLeft_ = next.timeoutSeconds;
    // Pass-4 item 3: the terminal modal of a kAttackResult sequence renders as
    // an aligned table. That entry is always the LAST one queued (any retreat /
    // leader-replacement modals precede it), so the queue being empty right
    // after this pop uniquely identifies it. Attach the stashed table once.
    if (modalQueuePurpose_ == ModalQueuePurpose::kAttackResult && modalQueue_.empty() && pendingAttackTable_) {
        turnModal_->setTable(std::move(*pendingAttackTable_));
        turnModal_->enableCombatOk(hud_.buttonSheet(), [this] { input_.playRow(kSoundFxButpressRow); });
        pendingAttackTable_.reset();
    }
}

namespace {
VideoSide videoSideOf(int side) { return side == 0 ? VideoSide::kConfederate : VideoSide::kUnion; }

// videoUnitTypeBucket's own "no bucket" sentinel reading (videotable.h): an
// int outside VideoUnitType's domain never matches a VIDEO.TXT row, the same
// "no match, no clip, no invention" shape a genuinely absent action/terrain
// combination already has.
int videoUnitTypeOf(const BattleUnit& u, const SpreadTable& unitTypes) {
    if (const auto bucket = videoUnitTypeBucket(unitClassOf(u, unitTypes))) return static_cast<int>(*bucket);
    return -1;
}

// hexId -> VideoTerrain, via rules::hexAt + Task 9's own RE pin
// (gamedata::videoTerrainBucket(hex.u2), mhx.md field 2). An unresolved hexId
// (out of bounds, or the -1 "no such hex" sentinel AttackResult's own fields
// carry when unpopulated) reads as flags 0 -> kGrass, never a crash.
VideoTerrain terrainAt(const ScenarioMap& map, int hexId) {
    const MapHex* hex = hexAt(map, hexId);
    return videoTerrainBucket(hex ? hex->u2 : 0);
}

// P-4: 0048e740 with g_ComboDefenderCount == 0 -- only an indirect order whose
// final hex is empty resolves with no defender (AttackResult::defenderIdx).
bool zeroDefenderShot(const AttackResult& r) { return r.ok && r.indirect && r.defenderIdx < 0; }

}  // namespace

void BattleScreen::queueNotice(int audience, std::string text, std::string title,
                               std::optional<int> actingSide, double timeoutSeconds) {
    // 483ec9..483fe7: hotseat shows all. Otherwise 1 always shows,
    // 2 shows on a computer half, and 0 and 3 show on a human half.
    const bool computer = aiControlled(actingSide.value_or(model_.state.currentSide));
    if (!hotseat() && audience != 1 && (audience == 2) != computer) return;
    modalQueue_.emplace_back(std::move(text), std::move(title));
    modalQueue_.back().timeoutSeconds = timeoutSeconds;
}

void BattleScreen::queueRoutNotices(std::span<const RoutNotice> notices) {
    for (const RoutNotice& n : notices) {
        const char* title = routNoticeTitle(n.titleStringId);
        const char* body = routNoticeBody(n.bodyStringId);
        if (title && body) queueNotice(n.audience, body, title);
    }
}

CombatPresentationInput BattleScreen::buildCombatPresentationInput(AppContext& ctx,
                                                                    const AttackResult& result) const {
    CombatPresentationInput input;
    input.dispatch = result.dispatch;
    input.hasDefender = !zeroDefenderShot(result);

    const auto& units = model_.state.units;
    if (result.attackerIdx >= 0 && size_t(result.attackerIdx) < units.size()) {
        const BattleUnit& attacker = units[size_t(result.attackerIdx)];
        input.attackerSide = videoSideOf(attacker.side);
        input.attackerUnitType = videoUnitTypeOf(attacker, unitTypes_);
    }
    if (result.defenderIdx >= 0 && size_t(result.defenderIdx) < units.size()) {
        const BattleUnit& defender = units[size_t(result.defenderIdx)];
        input.defenderSide = videoSideOf(defender.side);
        input.defenderUnitType = videoUnitTypeOf(defender, unitTypes_);
    }

    input.attackerHexTerrain = terrainAt(model_.set.map, result.attackerHexIdAtStart);
    input.defenderHexTerrain = terrainAt(model_.set.map, result.defenderHexIdAtStart);

    // presentation.h's "collapsed to ONE bool per side": a leaderkilled clip per role whose leader
    // the wound roll hit, whatever the band or the 0x67 answer (the wrappers test 00462a60's result
    // against 99999: 48af1c, 48f078 -> 48f084, read at 48f0c3..48f0d9).
    input.attackerLeaderKilled = result.attackerLeaderHit;
    input.defenderLeaderKilled = result.defenderLeaderHit;
    for (const AttackResult::CounterBatteryShot& gun : result.counterBatteryShots)
        input.counterFire.push_back({.unitType = videoUnitTypeOf(units[size_t(gun.gunIdx)], unitTypes_),
                                     .attackerLeaderKilled = gun.attackerLeaderKilled});

    // The Rout clip is 00497760's flight clip, 00403650(unit, [0x519e70], 3) (497cdc, pins-rout-body.md §4
    // step 2): queued only on the flight exit, never on the early delete. A slot whose rout did not take
    // that exit queues no Rout clip.
    const auto clipKind = [](CombatOutcomeKind kind, bool tookFlight) {
        return kind == CombatOutcomeKind::kRout && !tookFlight ? CombatOutcomeKind::kNone : kind;
    };
    // Each attacker slot 00498990 broke (attackerBreaks: A0, then A1 at 48f4bd) queues its clip inside that
    // call. The Rout clip takes the combat's defender hex (e70) for either role (av.md:411's coda;
    // pins-rout-body.md §4 step 2), not the slot's own. The two roles' Retreat clips are queued by different
    // functions and read different hexes: an attacker slot's comes from 00498990 after the re-place,
    // 00403650(slot, edi, 2) at 498b38, where edi is the hex 00475510 returned (498abf..498ac7) and 00497550
    // placed the unit on (498b19), i.e. that slot's retreatHexId. Driving A0 from its entry also gives
    // 0048dee0's seeded-2 attacker (00498990(0) at 48e549) the Rout clip when it flees, as 00497760 queues it.
    const auto attackerSlotOutcome = [&](const AttackResult::AttackerBreak& b) {
        CombatOutcome outcome{clipKind(b.kind, b.fled), input.defenderHexTerrain};
        if (b.kind == CombatOutcomeKind::kRetreat)
            outcome.retreatHexTerrain = terrainAt(model_.set.map, b.retreatHexId);
        return outcome;
    };
    for (const AttackResult::AttackerBreak& b : result.attackerBreaks) {
        if (b.unitIdx == result.attackerIdx) {
            input.attackerOutcome = attackerSlotOutcome(b);
        } else if (b.unitIdx == result.secondAttackerIdx && b.unitIdx >= 0 && size_t(b.unitIdx) < units.size()) {
            const BattleUnit& a1 = units[size_t(b.unitIdx)];
            input.secondAttackerOutcome = SlotPresentation{videoSideOf(a1.side), videoUnitTypeOf(a1, unitTypes_),
                                                           attackerSlotOutcome(b)};
        }
    }
    // An A0 whose attackerOutcomeKind is kSurrenderDestroy plays surrender then destroy on its own hex, in place
    // of any 00498990 entry: casualties zeroed it (no entry), or the 48cd74 quirk deleted it at the tail after
    // its kRout entry. The original queues no attacker surrender or destroy clip at all (#474). A destroyed A1
    // gets none here, as in the original.
    if (result.attackerOutcomeKind == CombatOutcomeKind::kSurrenderDestroy)
        input.attackerOutcome = {CombatOutcomeKind::kSurrenderDestroy, input.attackerHexTerrain};

    // The wrapper visits each broken defender in order. Both 00498be0's Retreat
    // (498f61) and 00497760's Rout (497cdc) read the original defender hex e70.
    for (const auto& b : result.defenderBreaks) {
        if (b.unitIdx < 0 || size_t(b.unitIdx) >= units.size()) continue;
        const auto& u = units[size_t(b.unitIdx)];
        const bool retreatFirst = b.kind == CombatOutcomeKind::kRout && b.retreatHexId >= 0;
        const CombatOutcome outcome{clipKind(b.kind, b.fled), input.defenderHexTerrain, input.defenderHexTerrain};
        input.defenderOutcomes.push_back({videoSideOf(u.side), videoUnitTypeOf(u, unitTypes_), outcome, retreatFirst});
    }

    // g_VideoClipsEnabled (av.md's `&Video Clips` toggle, default ON) --
    // Prefs::videoClips is the port's own live-reachable toggle surface (the
    // Options-screen checkbox, options_screen.cpp's own kVideoClips control;
    // menu.md's own 0x9c63 item lives on menu_106/107, NOT the live menu 102
    // this port's MenuBar implements -- av.md's own citation on the two-
    // writer story already names the Options dialog as writer #2, and #1 is
    // not on a menu this port has). ctx.prefs is nullable (headless/tests) --
    // default true there, matching the original's own default-ON init.
    input.enabled = ctx.prefs ? ctx.prefs->videoClips : true;
    return input;
}

void BattleScreen::startRangedShot(int unitIdx, int from, int target, bool counterFire) {
    endMoveAnimation();
    rangedShot_.emplace(RangedShot{unitIdx, from, target, counterFire});
    centerCameraOnHex(from);  // 00460370 -> 004b7660 (490e79 for the counter-battery pair)
    input_.playUnitVoice(unitIdx, SoundFxAction::kAttack);  // 4909b5, 490f9b
}

void BattleScreen::advanceRangedShot(AppContext& ctx, double dtSeconds) {
    auto& shot = *rangedShot_;
    shot.elapsed += dtSeconds;
    constexpr double delay = .300;  // 00485680 at 490a24 and 490bc1 (49100a and 4911c7)
    if (shot.elapsed < delay) return;
    if (!shot.impact) {
        shot.impact = true;
        shot.elapsed -= delay;
        centerCameraOnHex(shot.target);  // 490a39, 491023
        input_.playUnitVoice(shot.unitIdx, SoundFxAction::kArtyShellImpact);  // 490b84, 49118a
        return;
    }
    rangedShot_.reset();
    if (input_.pendingStackChoiceAttack()) {
        firedBeforeQuestion_ = true;
        openStackChoiceModal();  // 490bc9 asks 0x69 after the impact
    } else if (awaitingArtilleryQuestion()) {
        firedBeforeQuestion_ = true;
        openArtilleryQuestionModal();
    } else {
        openNextModal(ctx);
    }
}

void BattleScreen::drawRangedShot(IndexedFramebuffer& fb) const {
    const auto& shot = *rangedShot_;
    const bool half = camera_->halfZoom();
    const int hex = shot.impact ? shot.target : shot.from;
    auto pos = hexToScreen(*camera_, hex / 100, hex % 100);
    if (shot.impact) {
        const auto& bits = half ? halfMap_->art.bits : fullArt_.bits;
        if (const auto cell = bits.shellImpact())
            blitImageRect(fb, *cell->sheet, cell->srcX, cell->srcY, cell->w, cell->h, pos.x, pos.y, true);
    } else if (const auto* sheet = hud_.buttonSheet()) {
        // 00454bb0 cuts both directions from MOUSE01. 490aee..490b3e shifts
        // the muzzle toward the side the unit faces, independent of the target.
        // The counter-battery pair mirrors it (4910f4..49114a).
        const bool unionSide = (model_.state.units[size_t(shot.unitIdx)].side == 1) != shot.counterFire;
        const int x = half ? (unionSide ? 206 : 170) : (unionSide ? 86 : 16);
        pos.x += (unionSide ? -1 : 1) * (half ? 18 : 45);
        blitImageRect(fb, *sheet, x, half ? 399 : 386, half ? 27 : 55, half ? 32 : 67, pos.x, pos.y, true);
    }
}

void BattleScreen::playCombatClips(AppContext& ctx, const CombatPresentationInput& input) {
    if (!ctx.playClip) return;  // headless/tests -- the seam's own null-safe contract (screen.h)
    const std::vector<PresentationStep> steps = buildCombatPresentation(input, videoTable_, variantRng_);
    const auto isClip = [](const PresentationStep& step) { return step.kind == PresentationStepKind::kClip; };
    // 00404260 enters video mode (and so stops every sound) only when clips are on; with them off the queue is
    // empty here and nothing is stopped. 00404260 enters before it tests the queue count, so with clips on an
    // empty queue would stop every sound and, never reaching video_ExitVideoMode (004040f0), leave the music
    // paused. That is unreachable with the shipped VIDEO.TXT and WEAPON.TXT (presentation_test.cpp's corpus
    // case): every wrapper's unconditional lookups hit, and no HQ weapon has a Range above 0.
    if (std::none_of(steps.begin(), steps.end(), isClip)) return;
    // video_EnterVideoMode (00403aa0) 403d37: audio_StopSfxAll as the clip queue starts. Whatever is left of
    // the attack or shell impact sound is cut here and does not resume after the clips (004040f0 resumes
    // only the music).
    if (ctx.sfx) ctx.sfx->stopAll();
    for (const PresentationStep& step : steps)
        if (isClip(step)) ctx.playClip(step.clipFilename);
}

void BattleScreen::presentAttackResult(AppContext& ctx, const AttackResult& result) {
    // Stage 8 W1-C: logged here -- the ONE choke point every resolved attack
    // (a real click, devIssueAttack, AiTurnDriver's own devIssueAttack calls,
    // and the resumed stack-choice-modal path below) funnels through, per
    // this screen's own module-level citation on why the move funnel differs.
    if (result.ok && combatLog_) {
        // Stage 8 W2-C: stat9 read HERE, after resolveAttack has already
        // applied this attack's casualties/morale -- the POST-attack value
        // (combat_log.h's own combatLogStat9For citation), not a pre-attack
        // snapshot.
        combatLog_->logAttack(model_.state.turn, model_.state.currentSide,
                              combatLogUnitLabel(model_, result.attackerIdx),
                              combatLogUnitLabel(model_, result.defenderIdx),
                              combatLogUnitLabel(model_, result.secondAttackerIdx), result,
                              combatLogStat9For(model_, result.attackerIdx),
                              combatLogStat9For(model_, result.defenderIdx));
    }

    if (moveAnim_ && moveAnim_->followingAttack) return;
    showAttackResult(ctx, result);
}

void BattleScreen::queueAttackRetreats(const AttackResult& result) {
    // 48b585..48b598 and siblings: each slot's 00498be0 notice, then its 0044d710
    // walk, then 00497760. The latter warns of reaching the supply train after the
    // flight (497d68 before 497e58..497e8f). A removal has a notice but no walk.
    size_t move = 0, flight = 0, notice = 0;
    const auto queueThrough = [&](size_t movesEnd, size_t flightsEnd, size_t noticesEnd) {
        while (move < movesEnd) {
            const auto& walk = result.retreatMoves.at(move++);
            const int from = walk.unitIdx == result.attackerIdx ? result.attackerHexIdAtStart
                                                               : result.defenderHexIdAtStart;
            modalQueue_.emplace_back([this, walk, from](AppContext&) {
                if (model_.state.unitVisible(walk.unitIdx))
                    input_.startWalk(walk.unitIdx, from, walk.hexes, SoundFxAction::kRout);
            });
        }
        while (flight < flightsEnd) queueRoutFlight(result.routFlights.at(flight++));
        while (notice < noticesEnd) {
            const auto& n = result.routNotices.at(notice++);
            queueRoutNotices(std::span(&n, 1));
        }
    };

    for (const auto& b : result.defenderBreaks) {
        if (b.retreatHexId >= 0) {
            queueNotice(3, kDefenderRetreatedText);
        } else if (b.trapped) {
            // 498d54..498d9b: only a desertion by the viewer's unit on the other half uses 2.
            if (hexDistance(result.attackerHexIdAtStart, result.defenderHexIdAtStart) == 1) {
                queueNotice(3, kTrappedSurrenderedText);
            } else {
                const auto& state = model_.state;
                const int viewer = campaignSideFlag();
                const bool own = b.unitIdx >= 0 && size_t(b.unitIdx) < state.units.size() &&
                                 state.units[size_t(b.unitIdx)].side == viewer;
                queueNotice(own && viewer != state.currentSide ? 2 : 3, kTrappedDesertedText);
            }
        }
        queueThrough(b.retreatMovesEnd, b.routFlightsEnd, b.routNoticesEnd);
    }
    // 00498990 follows all defenders, once per broken attacker slot, A0 then A1 (48f42f..48f4cf). A routed
    // slot runs 00497760 (498bc6); a withdrawal instead announces string 29 (498b21..498b53). Only 00498be0
    // walks, so every walk precedes the attacker slots.
    for (const auto& b : result.attackerBreaks) {
        queueThrough(result.retreatMoves.size(), b.routFlightsEnd, b.routNoticesEnd);
        if (b.kind == CombatOutcomeKind::kRetreat) queueNotice(3, kAttackersWithdrewText);
    }
    queueThrough(result.retreatMoves.size(), result.routFlights.size(), result.routNotices.size());
}

void BattleScreen::showAttackResult(AppContext& ctx, const AttackResult& result) {
    // Resetting the table is stale-table hardening: the !ok path never sets it below.
    startModalQueue(result.ok ? ModalQueuePurpose::kAttackResult : ModalQueuePurpose::kAttackRefusal);
    const bool firedBeforeChoice = std::exchange(firedBeforeQuestion_, false);
    const bool counterFiredBeforeChoice = std::exchange(counterFiredBeforeQuestion_, false);
    const size_t leaderEventsPresented = std::exchange(leaderEventsPresented_, 0);

    if (!result.ok) {
        // 00490330 routes its message arms through 004b55a0 (audience 0).
        if (const auto text = attackRefusalModalText(result.refusal, result.reason)) queueNotice(0, *text);
        openNextModal(ctx);
        return;
    }

    if (result.dispatch == CombatDispatch::kRangedMutual) {
        const int finalHex = result.indirect ? result.indirect->finalHexId : result.defenderHexIdAtStart;
        const int attackerHex = result.attackerHexIdAtStart;
        // The stack and withdrawal answers resume the shot already shown at impact.
        if (!firedBeforeChoice)
            modalQueue_.emplace_back([this, unit = result.attackerIdx, attackerHex, finalHex](AppContext&) {
                startRangedShot(unit, attackerHex, finalHex);
            });
        // 490e57..4911c7: after a counter-battery Yes the gun answers before 0048e740 runs: its muzzle on the
        // final hex, the attacker's Attack voice, 300 ms, the burst on the attack-from hex ([0x4f9ed4]) with
        // ArtyShellImpact, 300 ms. The combat's walks and clips follow.
        if (result.counterBatteryFired() && !counterFiredBeforeChoice)
            modalQueue_.emplace_back([this, unit = result.attackerIdx, attackerHex, finalHex](AppContext&) {
                startRangedShot(unit, finalHex, attackerHex, /*counterFire=*/true);
            });
    }
    // The wrappers roll leaders (00462a60 at 48aee1/48b1f1 and siblings) before their 00498be0
    // calls (48b585 and siblings) and the clip queue (00404260 at 48b6e4 and siblings).
    queueLeaderNotices(result.leaderCasualties, leaderEventsPresented, result.leaderCasualties.size());
    queueAttackRetreats(result);
    if (ctx.playClip)
        modalQueue_.emplace_back([this, input = buildCombatPresentationInput(ctx, result)](AppContext& c) {
            playCombatClips(c, input);
        });
    // An indirect shot at an empty final hex has only the Attacker-fires clip (0048e740).
    if (zeroDefenderShot(result)) {
        openNextModal(ctx);
        return;
    }

    // 0048f7a0 gates only this table. The other notices still run.
    const auto report = ctx.prefs ? ctx.prefs->combatReport : CombatReport::Always;
    if (report == CombatReport::Always || (report == CombatReport::OnlyAttack && !aiControlsCurrentSide()) ||
        (report == CombatReport::OnlyDefend && aiControlsCurrentSide())) {
        pendingAttackTable_ = buildAttackResultModal(result);
        modalQueue_.push_back(formatAttackResultModal(result));
    }
    openNextModal(ctx);
}

std::vector<std::string> BattleScreen::battleMusicList(bool night, int side, MusicMode music) {
    // Hardcoded from SPREAD/MUSIC.TXT's own rows -- the same
    // corpus-data-is-hardcodable precedent phaseMusic() (screen_manager.cpp)
    // already follows, not a runtime parse. Filenames verbatim (uppercase,
    // matching the actual case of every file under iso/CWG2DATA/MUSIC/).
    // Silence.wav entries are ordinary list entries (real WAV files -- the
    // pause between tunes IS a track), passed through unchanged to
    // MusicPlayer::playList.
    //
    // Stage 8 W1-D fix round: MusicMode::None means TOTAL SILENCE, night
    // included -- audio_PlayMusicFile (004b0060:0x93) gates on
    // `DAT_005f3e02=='\0'` and returns before streaming ANYTHING,
    // unconditionally; both audio_PlayMusicId(0xe) (night) and the
    // sentinel-0x13 remap (state_ChangePhase, 0043cce0:30-35) route through
    // that SAME call, so "No Music" silences night turns too, not just the
    // day scroll tunes. (The remap's own arithmetic incidentally sends
    // None(0) and Random(3) both to id 18 internally -- `0x12 -
    // (DAT_005f3e02==2)`, 004aff50:34 -- but that's moot once the file-level
    // gate is closed; nothing downstream of it ever streams.) playMusicList
    // (screen_manager.h) applies that gate as a stop().
    if (music == MusicMode::None) return {};

    if (night) return {"NIGHT.WAV"};  // MUSIC.TXT row 37, id 14: 1 tune

    switch (music) {
        case MusicMode::Alternate:
            // MUSIC.TXT row 40, id 17 (Alternate Scroll Tunes): 10 tunes.
            return {"JOHNYALT.WAV", "SILENCE.WAV", "BATCYALT.WAV", "SILENCE.WAV",
                    "TRAMPALT.WAV", "SILENCE.WAV", "BONIEALT.WAV", "SILENCE.WAV",
                    "DIXIEALT.WAV", "SILENCE.WAV"};
        case MusicMode::Random:
            // MUSIC.TXT row 41, id 18 (Random Scroll Tunes): 22 tunes.
            return {"BATLCRY.WAV",  "SILENCE.WAV", "BONN.WAV",     "SILENCE.WAV",
                    "TRAMP.WAV",    "SILENCE.WAV", "JOHNYALT.WAV", "SILENCE.WAV",
                    "BATCYALT.WAV", "SILENCE.WAV", "BATLHYMN.WAV", "SILENCE.WAV",
                    "JOHNY.WAV",    "SILENCE.WAV", "DIXIE.WAV",    "SILENCE.WAV",
                    "TRAMPALT.WAV", "SILENCE.WAV", "BONIEALT.WAV", "SILENCE.WAV",
                    "DIXIEALT.WAV", "SILENCE.WAV"};
        case MusicMode::Historical:
        case MusicMode::None:  // unreachable (handled above); keeps the switch exhaustive
        default:
            // MUSIC.TXT rows 38/39, ids 15/16 (Union/Rebel Scroll Tunes): 6
            // tunes each, the same shape (MusicPlayer::continueWithList relies on
            // it). side 1 is Union: 004aff50 picks 15 for side != 0.
            if (side == 1) {
                return {"BATLHYMN.WAV", "SILENCE.WAV", "BATLCRY.WAV",
                        "SILENCE.WAV",  "JOHNY.WAV",   "SILENCE.WAV"};
            }
            return {"DIXIE.WAV", "SILENCE.WAV", "BONN.WAV",
                    "SILENCE.WAV", "TRAMP.WAV",  "SILENCE.WAV"};
    }
}

ModalTable BattleScreen::buildAttackResultModal(const AttackResult& result) {
    // Two-column (Attacker | Defender) modal, grounded on the owner's oracle
    // captures (oracle 33: two columns, right-aligned values). This is the
    // SINGLE SOURCE of the modal's quantities; formatAttackResultModal renders
    // the same table to text. Rows and their per-side sources:
    //  * Firepower  -- each side's slot sum of 00465a20 terms, after minus
    //    before (AttackResult::attackerFirePowerDelta; #97).
    //  * Casualties -- men lost per side (attacker = return-fire casualties,
    //    defender = forward-round casualties). Unsigned counts.
    //  * Morale/VPs -- AttackResult::attackerMoraleChange/defenderMoraleChange
    //    (Stage 8 W1-B, supersedes the old "single scalar can't split
    //    per-side" note -- that investigation found the real source,
    //    combat_DrlAccumulateComboMoraleAndVp (00462190), IS per-side; see
    //    combat.h's own comboMoraleAndVp citation for the full RE trail).
    //    The modal reads these raw, matching the original's own
    //    no-arithmetic direct read of g_AttackerGlobalMoraleChange/
    //    g_DefenderGlobalMoraleChange.
    //  * Supply     -- the supply each side captured in this attack, not ammo
    //    spent: 0048fb20 prints [0x6026cc] in the Attacker column and
    //    [0x6026d0] in the Defender column (48fec5, 49004b), the per-attack
    //    pair 00494750's supply arm adds to (AttackResult::supplyCaptured;
    //    pins-supply.md §0.2, §3.2). The HARDEE1 dumps show 0/0 for a1..a4,
    //    whose attackers each paid 1 supply, and 552/0 for a5. supplyCost
    //    stays the combat log's and the attacker's own ammo.
    // Alignment is now REAL: NoticeBox::setTable right-aligns each numeric cell
    // at a computed x (the report_screen drawRightAligned idiom), so the pixel
    // columns line up under the proportional shell font -- superseding the old
    // wrapText-space-collapse deferral (combat.md item 13).
    //
    // "Leaders Killed" row -- Wave 3 fix (owner bugs #5/#7, combat.md's
    // "Leaders Killed N footnote... single-count + label caveat" backlog item,
    // now closed) + Wave 7 fix (this row is a REAL 5th table row, not a joined
    // footnote string -- gameplay.md §2: "the battle-result modal then carries
    // an EXTRA ROW below a blank line", oracle capture 33 shows it absent with
    // no leader event, oracle 55 shows it present as a right-aligned "(0/1)"
    // Attacker/Defender pair, same as every other row). gameplay.md's own
    // oracle capture (54/55: "Leader casualties in combat") pins this row's
    // TRUE source: it shows the mortal-wound REPLACEMENT modal firing in
    // lockstep with a nonzero, PER-SIDE "(0/1)" row -- the row counts
    // REPLACEMENTS, not every landed wound roll.
    // The prior code sourced this from `leadersCasualty` (combat.cpp: incremented
    // for EVERY landed roll, including the 61-99 "no effect, no notice" band --
    // combat.md's own leader-replacement section) as a single combined number.
    // That is owner bug #5 exactly: a no-effect-band roll lands (no modal, by
    // original design -- correct), yet the footnote still reported
    // "Leaders Killed 1" with no way to tell which side, because it was counting
    // ANY roll, not an actual kill/replacement, and had no per-side split. Owner
    // bug #7 (the mortal-wound modal DID show, correctly) is the SAME code path
    // working as designed for a real forced-replacement band -- no divergence to
    // explain there, just the missing #5 case above.
    // Fix: gate on `leadersReplaced` (only rolls that actually forced a
    // replacement -- leader_replacement.cpp's `outcome.replaced`, set exactly when
    // `leaderHealthBand() != kNoEffect`) and report the SAME per-side
    // Attacker/Defender split as every other row, matching the oracle's "(0/1)"
    // pair and the mortal-wound modal's own side-specific wording one-to-one.
    // The band-appropriate STRING variant for the modal itself (entry 8 "Leader
    // Has Died" for the dead band, entries 16/17 for badly-wounded, vs this
    // fix's entries 14/15 always) stays the pre-existing, separately-tracked
    // combat.md backlog item ("Leader-modal band→string mapping") -- its exact
    // band cutoffs are inferred from string wording, not oracle-band-confirmed,
    // so it is NOT invented here; not what either owner bug reported.
    // signedField (shell/combat_log.h): the MODAL-facing formatter -- bare
    // positives, signed negatives, matching the owner's oracle screenshot
    // exactly (Wave 3 fix; this row used to render "+22"/"+24" via a local
    // duplicate of combat_log.cpp's own formatter that always prefixed "+").
    ModalTable t;
    t.headers = {"Attacker", "Defender"};
    t.rows.push_back({"Firepower",
                      {signedField(result.attackerFirePowerDelta), signedField(result.defenderFirePowerDelta)}});
    t.rows.push_back({"Casualties",
                      {std::to_string(result.attackerCasualties), std::to_string(result.defenderCasualties)}});
    t.rows.push_back({"Morale/VPs", {signedField(result.attackerMoraleChange), signedField(result.defenderMoraleChange)}});
    t.rows.push_back({"Supply", {signedField(result.supplyCaptured[0]), signedField(result.supplyCaptured[1])}});
    if (result.leadersReplaced > 0)
        t.footnotes.push_back({"Leaders Killed",
                               {std::to_string(result.attackerLeaderReplaced ? 1 : 0),
                                std::to_string(result.defenderLeaderReplaced ? 1 : 0)}});
    return t;
}

std::string BattleScreen::formatAttackResultModal(const AttackResult& result) {
    // Render buildAttackResultModal's table to the padded, newline-joined string
    // (byte-identical to the pre-item-3 output for the four main rows): the
    // queue fallback text and the parse target for combat_invariants.h A4 /
    // battle_screen_test. Deriving it from the same ModalTable keeps the text
    // and the on-screen table in lockstep.
    constexpr int kLabelW = 14;  // widest label ("Leaders Killed")
    constexpr int kColW = 9;     // widest header ("Attacker"/"Defender") + a lead space
    auto ljust = [](const std::string& s, int w) {
        return s + std::string(size_t(std::max(0, w - int(s.size()))), ' ');
    };
    auto rjust = [](const std::string& s, int w) {
        return std::string(size_t(std::max(0, w - int(s.size()))), ' ') + s;
    };
    const ModalTable t = buildAttackResultModal(result);
    // Appends one row's line, shared by the main rows and the footnote rows
    // below -- both are the same label + right-justified-cells shape.
    auto appendRow = [&](std::string& out, const ModalTable::Row& r) {
        out += "\n" + ljust(r.label, kLabelW);
        for (const auto& c : r.cells) out += rjust(c, kColW);
    };
    std::string msg = ljust("", kLabelW);
    for (const auto& h : t.headers) msg += rjust(h, kColW);
    for (const auto& r : t.rows) appendRow(msg, r);
    // The Leaders Killed row, when present, is a REAL row (label + per-side
    // right-aligned cells under the same columns) set apart by a blank line --
    // gameplay.md §2's "carries an EXTRA ROW below a blank line", oracle 55.
    if (!t.footnotes.empty()) {
        msg += "\n";  // the blank separator
        for (const auto& r : t.footnotes) appendRow(msg, r);
    }
    return msg;
}

void BattleScreen::recenterCameraIfHexOutsideViewport(int hexId) {
    if (!camera_) return;
    const int col = HexGeometry::colOf(hexId);
    const int row = HexGeometry::rowOf(hexId);
    const VisibleHexRange vis = camera_->visibleHexRange();
    if (col < vis.colLo || col > vis.colHi || row < vis.rowLo || row > vis.rowHi) centerCameraOnHex(hexId);
}

void BattleScreen::queueRoutFlight(const RoutFlight& flight) {
    modalQueue_.emplace_back([this, flight](AppContext&) { presentRoutFlight(flight); });
}

void BattleScreen::presentRoutFlight(const RoutFlight& f) {
    // Early deletes and no-path removals have no camera or voice (pins-rout-body.md §5).
    if (f.exit != RoutExit::kFled || !model_.state.unitVisible(f.unitIdx)) return;
    centerCameraOnHex(f.fromHexId);  // 004b7660(-1, unit) before the walk
    if (f.stopHexId != kNoFleeTarget && f.stopHexId != f.fromHexId)  // 497d45..497d68
        input_.startWalk(f.unitIdx, f.fromHexId, f.hexes, SoundFxAction::kRout);
}

void BattleScreen::endMoveAnimation() {
    if (!moveAnim_) return;
    input_.stopWalkVoice(moveAnim_->voice);
    moveAnim_.reset();
}

// ---- Stage 11 Task 5a: one modal-owner fold (ledger S10-5) ----------------
// See battle_screen.h's own ModalKind/openModal_ citation (beside
// handleManualRallyClick's declaration) for the full rationale. The three
// openers below set the slot AND openModal_ together (and apply each
// widget's shared style, which every prior call site used to repeat) so a
// caller can never do one without the other; closeModal() undoes whichever
// is set; renderOpenModal() is render()'s single call site. The five
// onXDismissed handlers below that are the exact prior per-modal
// `handleEvent` bodies, unchanged except for closeModal() replacing each
// modal's own `.reset()`.

void BattleScreen::openTurnModal(std::unique_ptr<NoticeBox> modal) {
    turnModal_ = std::move(modal);
    // Task 13 fidelity fix (live-session finding #3): the real modal is
    // wood-styled, not Win95 plain gray -- see wood_style.h's citation.
    turnModal_->setStyle(&turnModalStyle_, turnModalStyle_.bodyTextInk());
    openModal_ = ModalKind::kTurn;
}

void BattleScreen::openResupplyModal(std::unique_ptr<ResupplyModal> modal) {
    resupplyModal_ = std::move(modal);
    resupplyModal_->setStyle(&resupplyModalStyle_, resupplyModalStyle_.bodyTextInk());
    resupplyModal_->setOkSheet(hud_.buttonSheet());
    resupplyModal_->setPressSound([this]() { input_.playRow(kSoundFxButpressRow); });
    openModal_ = ModalKind::kResupply;
}

void BattleScreen::openNameChange(BattleHud::NameTarget target) {
    // DEVIATION (#450): an indirect hit can select a hidden defender (48e740).
    // Apply the panel's visibility check (4b79b0) before reading either name.
    if (!model_.state.unitVisible(target.unitIdx)) return;
    const auto name = target.leader ? battleLeaderName(model_, target.unitIdx) : battleUnitName(model_, target.unitIdx);
    if (!name) return;
    nameChange_ = std::make_unique<PendingNameChange>(target, *name);
    openModal_ = ModalKind::kNameChange;
}

void BattleScreen::onNameChangeDismissed() {
    if (nameChange_->dialog.confirmed()) {
        const auto [idx, leader] = nameChange_->target;
        const auto& text = nameChange_->dialog.text();
        if (leader) renameBattleLeader(model_, idx, text);
        else renameBattleUnit(model_, idx, text);
        // Confirm invalidates just this panel (47b610). Its visible paint
        // refreshes morale (49d31b / 49c6e3) without changing selection.
        if (model_.state.unitVisible(idx)) refreshUnitMorale(model_.state, idx, input_.ruleTables());
    }
    closeModal();
}

void BattleScreen::openConfirmModal(ModalKind kind, std::unique_ptr<ConfirmModal> modal) {
    confirmModal_ = std::move(modal);
    confirmModal_->setStyle(&turnModalStyle_, turnModalStyle_.bodyTextInk());
    openModal_ = kind;
}

void BattleScreen::closeModal() {
    switch (openModal_) {
        case ModalKind::kTurn:
            noticeSecondsLeft_ = 0;
            turnModal_.reset();
            break;
        case ModalKind::kNameChange: nameChange_.reset(); break;
        case ModalKind::kResupply: resupplyModal_.reset(); break;
        case ModalKind::kConfirm:
        case ModalKind::kStackChoice:
        case ModalKind::kRally:
        case ModalKind::kCharge:
        case ModalKind::kIndirectFire:
        case ModalKind::kArtilleryQuestion:
        case ModalKind::kLeaderQuestion:
        case ModalKind::kFlankWarning:
        case ModalKind::kWithdrawal:
        case ModalKind::kBoardExit:
        case ModalKind::kCampaignSave: confirmModal_.reset(); break;
        case ModalKind::kNone: break;
    }
    openModal_ = ModalKind::kNone;
}

void BattleScreen::renderOpenModal(AppContext& ctx, IndexedFramebuffer& fb) {
    switch (openModal_) {
        case ModalKind::kTurn:
            if (turnModal_) turnModal_->render(ctx, fb);
            break;
        case ModalKind::kNameChange:
            nameChange_->dialog.render(ctx, fb, turnModalStyle_, turnModalStyle_.bodyTextInk());
            break;
        case ModalKind::kResupply:
            if (resupplyModal_) resupplyModal_->render(ctx, fb);
            break;
        case ModalKind::kConfirm:
        case ModalKind::kStackChoice:
        case ModalKind::kRally:
        case ModalKind::kCharge:
        case ModalKind::kIndirectFire:
        case ModalKind::kArtilleryQuestion:
        case ModalKind::kLeaderQuestion:
        case ModalKind::kFlankWarning:
        case ModalKind::kWithdrawal:
        case ModalKind::kBoardExit:
        case ModalKind::kCampaignSave:
            if (confirmModal_) confirmModal_->render(ctx, fb);
            break;
        case ModalKind::kNone:
            break;
    }
}

void BattleScreen::onTurnModalDismissed(AppContext& ctx) {
    // openNextModal() opens modalQueue_'s next message (the ending-side
    // arrival modal, the handover modal, or the new-side arrival modal --
    // whichever is left) or, once the queue is drained, runs the
    // auto-select/camera-center tail. Re-centering on the tail is a no-op
    // change of scrollTo target on turn 1 (the queue head hasn't moved
    // between enter()'s own centering call and this dismiss) and a real
    // handover re-center on every half after.
    closeModal();
    if (modalQueuePurpose_ == ModalQueuePurpose::kTimeExpired) {
        endTurn(ctx);
        return;
    }
    if (modalQueuePurpose_ == ModalQueuePurpose::kOrderNotice && modalQueue_.empty()) {
        modalQueuePurpose_ = ModalQueuePurpose::kAttackResult;
        dispatchAttackOutcome(ctx, input_.resolvePendingOrderNotice());  // the attack runs now
        return;
    }
    if (modalQueuePurpose_ == ModalQueuePurpose::kEmptyHalf) {
        finishEndTurn(ctx);
        return;
    }
    openNextModal(ctx);
}

void BattleScreen::onConfirmModalDismissed(AppContext& ctx) {
    // Stage 6 Task 14/15: the Exit/New/Load-Game abandon-battle confirm. On
    // Yes the three items DIVERGE (T15 oracle / Stage 9 Task 4): File->New
    // returns to the MAIN MENU; File->Exit quits the whole application
    // (ctx.quitRequested -- the exact lane MainMenuScreen's Quit
    // button/Escape use); File->Load Saved Game opens the Load-mode overlay
    // (openLoadShell's own citation on why that's an overlay_, not a phase
    // transition). No abandon on No/Escape.
    const bool yes = confirmModal_->confirmed();
    const int cmd = confirmModalCommand_;
    closeModal();
    if (yes) {
        if (cmd == menu_cmd::kExit) {
            ctx.quitRequested = true;
        } else if (cmd == menu_cmd::kNew) {
            if (ctx.screens) ctx.screens->requestPhase(GamePhase::MainMenu);
        } else if (cmd == menu_cmd::kLoadGame) {
            openLoadShell(ctx);
        }
    }
}

void BattleScreen::onStackChoiceModalDismissed(AppContext& ctx) {
    // Wave 5 Task M: the combat-choice modal (Arm A "fish in a barrel" / Arm
    // B the Specialist target picker) -- same two-button FORCED-CHOICE idiom
    // as the kConfirm purpose above (Escape resolves to the LEFT/default
    // answer, NOT a cancel -- the pinned original dialogs have no cancel
    // path, own citation on ConfirmModal's Escape/N handling). confirmed()
    // == true is always the RIGHT button, "Just Artillery" in BOTH dialogs
    // (openStackChoiceModal's own citation) -- confirmed() alone doesn't say
    // which ENUM value that means without knowing which dialog is open,
    // read from input_.pendingStackChoiceAttack() (still set -- only
    // resolvePendingStackChoiceAttack below clears it).
    const bool justArtillery = confirmModal_->confirmed();
    StackTargetChoice choice = StackTargetChoice::kNone;
    if (const auto& pending = input_.pendingStackChoiceAttack()) {
        if (pending->which == StackChoiceModal::kFishInBarrel) {
            choice = justArtillery ? StackTargetChoice::kJustArtillery : StackTargetChoice::kBothUnits;
        } else {
            choice = justArtillery ? StackTargetChoice::kJustArtillery : StackTargetChoice::kJustCombat;
        }
    }
    closeModal();
    const AttackResult r = input_.resolvePendingStackChoiceAttack(choice);
    // A Specialist answer replays through issueAttackOrderWithChoice, which can stash a Charge
    // confirm or a refusal notice (the SAME three-way check handleMapLeftClick's
    // own dispatch needs, its own citation) -- a stack-choice answer and a
    // charge confirm can chain on the SAME click when a unit is both
    // stack-choice-eligible and charge-armed.
    dispatchAttackOutcome(ctx, r);
}

void BattleScreen::onRallyModalDismissed(AppContext& ctx) {
    // Stage 10 Task 12: the manual-Rally confirm modal
    // (handleManualRallyClick's own citation). No on Escape/the left button
    // drops pendingManualRally_ with NO state change and NO notice
    // (orders.md's own "on modal No, nothing" reading -- the original builds
    // no command at all on a declined confirm). Yes commits the
    // ALREADY-RESOLVED plan (rules::commitManualRally never re-rolls) and,
    // on a successful rally, shows the result notice (format 203, unit
    // name) -- a failed rally shows nothing further (orders.md's own
    // effects table: 'B' has no result modal, unlike 'Y''s "Out of Flee").
    const bool yes = confirmModal_->confirmed();
    const std::optional<BattleScreenInput::ManualRallyRequest> req = pendingManualRally_;
    pendingManualRally_.reset();
    closeModal();
    if (yes && req) commitRally(ctx, *req, /*showResult=*/true);
}

void BattleScreen::commitRally(AppContext& ctx, const BattleScreenInput::ManualRallyRequest& req, bool showResult) {
    const OrderResult result = commitManualRally(model_.state, req.unitIdx, req.plan, &undo_);
    if (!result.ok) return;
    // Both Y and B centre visible units (0044c8bb, 0044cafc). Only Y plays a cue (0044c96c).
    const BattleUnit& unit = model_.state.units[size_t(req.unitIdx)];
    if (model_.state.unitVisible(unit)) {
        centerCameraOnHex(unit.hexId);
        if (req.plan.succeeded) {
            constexpr size_t kUnionRally = 5, kConfederateRally = 6, kNavalRally = 7;
            input_.playRow(isNavalClass(unitClassOf(unit, unitTypes_)) ? kNavalRally
                                                                      : unit.side == 0 ? kConfederateRally : kUnionRally);
        }
    }
    hud_.setUndoEnabled(!undo_.empty());  // commitManualRally CLEARS undo_ unconditionally
    input_.recomputeMoveRange();          // mp just zeroed
    if (combatLog_) {
        combatLog_->logRally(model_.state.turn, model_.state.currentSide, req.unitIdx, req.unitName,
                             req.plan.succeeded, req.plan.rollsUsed, req.plan.cost);
    }
    input_.closeOrder(req.unitIdx);  // 0044c850 / 0044ca90's tail (and their 0044a630 at entry)
    if (showResult && req.plan.succeeded) {
        char buf[512];
        std::snprintf(buf, sizeof(buf), kRallySuccessFormat, req.unitName.c_str());
        if (ctx.screens) ctx.screens->showNotice(ctx, buf);
    }
}

bool BattleScreen::aiUnitSelectable(int unitIdx) const {
    return cwg2::aiUnitSelectable(model_.state, unitIdx, input_.ruleTables());
}

void BattleScreen::aiRally(AppContext& ctx, int unitIdx) {
    // Order 0x47's funnel case (00476e60, after its select at 47727c): 0047b6f0 -> 00417d20's routed branch,
    // the panel click's own Rally, with every question answered by 00477660 and no box drawn (00483e50 on
    // the computer's turn: audience 3 at 483f55, audience 0 at 483f28..483f3e). The 0x66 refusals ("already
    // tried", "too low") answer 1 and change nothing; 0x70 is computerAcceptsRally; and the 'Y' result notice
    // (0044c850, audience 0) is not shown.
    const std::optional<BattleScreenInput::ManualRallyRequest> req = input_.manualRallyRequest(unitIdx);
    if (!req || req->plan.refusal != ManualRallyRefusal::kNone) return;
    if (!computerAcceptsRally(model_.state, unitIdx, req->plan)) return;  // No: 463d19 / 463de2, no command
    commitRally(ctx, *req, /*showResult=*/false);
}

void BattleScreen::onResupplyModalDismissed(AppContext& ctx) {
    // Stage 6 Task 8.5: the supply-ladder modal (rest order or end-turn bulk
    // pass, pendingResupply_ says which).
    const bool confirmed = resupplyModal_->confirmed();
    const SupplyTier tier = resupplyModal_->selectedTier();
    const PendingResupply pending = pendingResupply_;
    closeModal();
    pendingResupply_ = PendingResupply::kNone;
    if (confirmed && (pending == PendingResupply::kRest || pending == PendingResupply::kDigIn)) {
        applyResupplyOrder(ctx, pending, tier);
    } else if (confirmed && pending == PendingResupply::kBulk) {
        // The player's confirmed bulk order precedes the idle sweep. The
        // AI has no bulk order and uses only the sweep (004c00b0, #221).
        endTurnBulkResupply(model_.state, model_.state.currentSide, model_.set.map, weapons_, tier);
        restIdleUnits(tier);
        finishEndTurn(ctx);
    }
    // Only bulk resupply can be cancelled.
}

void BattleScreen::advanceResupplyOkPress(AppContext& ctx, double dtSeconds) {
    std::optional<std::vector<UiEvent>> queued = resupplyModal_->advanceOkPress(ctx, dtSeconds);
    if (!queued) return;
    finishPress(ctx, [this](AppContext& c) { onResupplyModalDismissed(c); }, *queued);
}

void BattleScreen::orderWithResupply(AppContext& ctx, PendingResupply order) {
    const std::optional<int> unitIdx = input_.ownSideSelection();
    if (!unitIdx) return;
    const BattleUnit& unit = model_.state.units[size_t(*unitIdx)];
    const bool engineerWorks = order == PendingResupply::kDigIn && unitClassOf(unit, unitTypes_) == 2;
    if (!engineerWorks && resupplyLadderAsked(unit, weaponSupplyInfo(unit, weapons_)))
        openUnitResupplyModal(ctx, order);
    else
        applyResupplyOrder(ctx, order, SupplyTier::kNo);
}

DigInResult BattleScreen::issueDigInOrder(AppContext& ctx, SupplyTier tier) {
    // 004bc390 takes the next queued unit (0044a3e0, 4bc5e6) before it deletes a bridging Engineer.
    const std::optional<int> unitIdx = input_.ownSideSelection();
    std::optional<int> next;
    if (unitIdx && !aiControlsCurrentSide() && unitClassOf(model_.state.units[size_t(*unitIdx)], unitTypes_) == 2) {
        const MapHex* hex = hexAt(model_.set.map, model_.state.units[size_t(*unitIdx)].hexId);
        if (hex && engineerWorkCase(*hex) == EngineerWork::kBuildPontoon) {
            unitCycle_.sync(model_, unitTypes_);
            next = unitCycle_.pick(*unitIdx, UnitCycle::Step::kNext);
        }
    }
    const DigInResult result = input_.issueDigIn(tier, ctx.holdAudio);
    if (result.engineerConsumed) finishBridge(ctx, *unitIdx, next, result.sideEliminated);
    return result;
}

void BattleScreen::applyResupplyOrder(AppContext& ctx, PendingResupply order, SupplyTier tier) {
    if (order == PendingResupply::kDigIn) {
        issueDigInOrder(ctx, tier);
        return;
    }
    if (!model_.selectedUnit) return;
    if (const OrderResult r = input_.issueRest(tier, ctx.holdAudio); !r.ok) input_.rejectHint(r.reason, "");
}

void BattleScreen::openUnitResupplyModal(AppContext& ctx, PendingResupply order) {
    const std::optional<BattleScreenInput::RestModalRequest> req = input_.prepareRestModal();
    if (!req) return;

    const SupplyTier first = unitResupplyDefault(req->ladder, req->poolAvailable);
    if (first == SupplyTier::kNo) {
        // 004bc930: no paid rung. Strings 667, 696 and 697 also say
        // "rested" for a Dig In.
        const auto limited = [&](SupplyTier tier) { return req->ladder[size_t(tier)].limited; };
        const char* message = limited(SupplyTier::kHalf)
            ? "No supply can get past the enemy.\nThe unit has rested,\nbut will have to pull back\n"
              "if we want to resupply them, Sir."
            : limited(SupplyTier::kFull)
            ? "Only a trickle of supply can get through, Sir.\nIt's not enough to make a difference.\n"
              "The unit has rested."
            : "We don't have a enough supply to help out this unit, Sir\nThe unit has rested.";
        if (ctx.screens) ctx.screens->showNotice(ctx, message);
        applyResupplyOrder(ctx, order, SupplyTier::kNo);
        return;
    }
    pendingResupply_ = order;
    openResupplyModal(
        std::make_unique<ResupplyModal>(req->poolAvailable, "Enter amount to resupply:", req->ladder, first));
}

void BattleScreen::openStackChoiceModal() {
    const auto& pending = input_.pendingStackChoiceAttack();
    if (!pending) return;

    // string_2 entries 23/24 (00817bc0/00817c6c, re/export/strings.txt),
    // string_16 entries 247-250 (button labels, re/export-resources/
    // string_16.txt) -- both verbatim.
    if (pending->which == StackChoiceModal::kFishInBarrel) {
        openConfirmModal(ModalKind::kStackChoice,
                          std::make_unique<ConfirmModal>(
                              "General, should we target the enemy battery?\nOr blast 'em all, like fish in a barrel?",
                              "Both Units", "Just Artillery"));
    } else {
        openConfirmModal(ModalKind::kStackChoice,
                          std::make_unique<ConfirmModal>("Which unit shall our sharpshooters harass, Sir?",
                                                          "Just Combat", "Just Artillery"));
    }
}

bool BattleScreen::handleManualRallyClick(AppContext& ctx) {
    const std::optional<BattleScreenInput::ManualRallyRequest> req = input_.prepareManualRally();
    // No gesture at all (not routed / not this side's own selection) --
    // Stage 11 Task 5: `false` here is what lets the panel-click dispatch
    // (battle_screen.cpp's own handleEvent) fall through to input_.toggleCharge()
    // instead -- a routed unit's own panel click is ALWAYS this gesture
    // (never the charge arm gesture), matching orders.md's own Flow step 1
    // citation ("the NON-routed branch, entered only once the routed/Rally
    // branch has already been ruled out").
    if (!req) return false;

    char buf[512];
    switch (req->plan.refusal) {
        case ManualRallyRefusal::kNotRouted:
            return true;  // defensive -- prepareManualRally already gates this
        case ManualRallyRefusal::kNotEnoughMp:
            // string 199 carries no numbers -- the literal text, verbatim.
            if (ctx.screens) ctx.screens->showNotice(ctx, kRallyNotEnoughMpText);
            return true;
        case ManualRallyRefusal::kInsufficientMorale:
            // format 201's own two %d's: cost, then pool (orders.h's own
            // citation on the arg order).
            std::snprintf(buf, sizeof(buf), kRallyInsufficientMoraleFormat, req->plan.cost, req->plan.pool);
            if (ctx.screens) ctx.screens->showNotice(ctx, buf);
            return true;
        case ManualRallyRefusal::kNone:
            break;
    }

    // Both preconditions cleared -- the real 5-try ladder already ran inside
    // planManualRally (orders.h's own "attemptRally draws no RNG" citation:
    // stashing its already-rolled outcome here and applying it on Yes is
    // exactly equivalent to rolling fresh at that later point). Success
    // shows format 202 (cost only); failure shows format 204 (unit name,
    // then cost) -- both titled "Morale Boost Question" (id 387) in the
    // original, which this port's ConfirmModal has no separate title field
    // for (every other confirmModal_/stackChoiceModal_ caller in this file
    // folds its own RE-pinned title the same way: documented here, not
    // rendered as a second widget element). The cost shown is the rounded one the question pushes
    // ([0x4fd4cc], 463c7b / 463d58: plan.askedCost), not the truncated estimate the pool gate reads.
    pendingManualRally_ = *req;
    if (req->plan.succeeded) {
        std::snprintf(buf, sizeof(buf), kRallyConfirmSuccessFormat, req->plan.askedCost);
    } else {
        std::snprintf(buf, sizeof(buf), kRallyConfirmFailureFormat, req->unitName.c_str(), req->plan.askedCost);
    }
    openConfirmModal(ModalKind::kRally, std::make_unique<ConfirmModal>(buf));
    return true;
}

void BattleScreen::openChargeModal() {
    const auto& pending = input_.pendingChargeAttack();
    if (!pending) return;
    // format 37 (title 387, "Morale Boost Question" -- the SAME title Rally's
    // own confirm uses, this port's ConfirmModal has no separate title field
    // for, handleManualRallyClick's own citation), one %d: plan.cost.
    char buf[512];
    std::snprintf(buf, sizeof(buf), kChargeConfirmFormat, pending->plan.cost);
    openConfirmModal(ModalKind::kCharge, std::make_unique<ConfirmModal>(buf));
}

AttackResult BattleScreen::devIssueAttack(AppContext& ctx, int toCol, int toRow) {
    const AttackResult result = input_.issueAttackOrder(toCol * 100 + toRow);
    dispatchAttackOutcome(ctx, result);
    return result;
}

void BattleScreen::dispatchAttackOutcome(AppContext& ctx, const std::optional<AttackResult>& result) {
    if (input_.pendingMoveLeaderQuestion()) {
        // 00475450 (#457): 00483e50(0x67, 3, 4, [0x5e10ac], [0x5e0b64]) before the move.
        openConfirmModal(ModalKind::kLeaderQuestion, std::make_unique<ConfirmModal>(kWoundedLeaderMoveQuestionText));
    } else if (input_.pendingFlankConfirm()) {
        openFlankWarningModal();
    } else if (input_.pendingIndirectFire()) {
        openIndirectFireModal();
    } else if (const auto& pending = input_.pendingStackChoiceAttack()) {
        if (pending->which == StackChoiceModal::kFishInBarrel)
            startRangedShot(pending->unitIdx, model_.state.units[size_t(pending->unitIdx)].hexId, pending->toHexId);
        else
            openStackChoiceModal();
    } else if (const auto& request = input_.pendingArtilleryQuestion()) {
        if (firedBeforeQuestion_)
            openArtilleryQuestionModal();  // a stack choice or 0x6a just closed
        else
            startRangedShot(request->order.unitIdx, request->order.attacker.hexId, request->order.impact);
    } else if (input_.pendingLeaderQuestion()) {
        presentLeaderQuestion(ctx);
    } else if (input_.pendingChargeAttack()) {
        openChargeModal();
    } else if (input_.pendingOrderNotice()) {
        openOrderNotice(ctx);
    } else if (result) {
        presentAttackResult(ctx, *result);
    }
}

void BattleScreen::openOrderNotice(AppContext& ctx) {
    const auto& pending = input_.pendingOrderNotice();
    if (!pending) return;
    startModalQueue(ModalQueuePurpose::kOrderNotice);
    for (const auto& notice : {pending->notice, pending->ammunitionNotice})
        if (notice) queueNotice(3, ladderNoticeBody(notice->bodyId), ladderNoticeTitle(notice->titleId));
    openNextModal(ctx);
}

void BattleScreen::openFlankWarningModal() {
    if (!input_.pendingFlankConfirm()) return;
    openConfirmModal(ModalKind::kFlankWarning, std::make_unique<ConfirmModal>(kFlankWarningText));
}

OrderResult BattleScreen::devIssueMove(int toCol, int toRow) {
    const OrderResult result = input_.issueMoveOrder(hexIdOf(toCol, toRow));
    input_.clearMoveNotice();  // no AppContext here to show it; the result's reason carries its text
    openPendingWithdrawal();
    return result;
}

void BattleScreen::finishMapClick(AppContext& ctx, const std::optional<AttackResult>& atk) {
    // 0045bd70's refusals (the 0x74 withdrawal offer, the move's NOTICE) come first; 00475450's 0x67
    // runs before 0045bd70, so a held move question opens from dispatchAttackOutcome with neither set.
    // A click that stashes a pending order (stack choice, Charge confirm, flank WARNING, a question)
    // returns a synthetic ok=false result; dispatchAttackOutcome opens the pending modal first.
    if (openPendingWithdrawal() || openPendingMoveNotice(ctx)) return;
    dispatchAttackOutcome(ctx, atk);
}

bool BattleScreen::openPendingMoveNotice(AppContext& ctx) {
    const char* body = input_.pendingMoveNotice();
    if (!body) return false;
    input_.clearMoveNotice();
    startModalQueue(ModalQueuePurpose::kMoveRefusal);
    queueNotice(3, body, kNoticeTitleText);  // 00483e50(0x66, 3, 0, 382, body): 45bdc4 or 45be53
    openNextModal(ctx);
    return true;
}

bool BattleScreen::openPendingWithdrawal() {
    if (!input_.withdrawalPending()) return false;
    openConfirmModal(ModalKind::kWithdrawal, std::make_unique<ConfirmModal>(kWithdrawalPrompt));
    return true;
}

void BattleScreen::openBoardExitModal() {
    const auto& pending = input_.pendingBoardExit();
    if (!pending) return;
    char buf[128];
    std::snprintf(buf, sizeof(buf), kBoardExitPromptFormat, pending->value);
    openConfirmModal(ModalKind::kBoardExit, std::make_unique<ConfirmModal>(buf));
}

void BattleScreen::onBoardExitModalDismissed(AppContext& ctx) {
    const bool yes = confirmModal_->confirmed();
    closeModal();
    if (auto attack = std::exchange(attackAfterExitPrompt_, std::nullopt)) {
        // The attack already ran its order tail. No drops the offer without closing the move twice.
        if (!yes) input_.clearPendingBoardExit();
        presentAfterApproach(ctx, *attack);
        return;
    }
    if (input_.pendingLeaderQuestion()) {
        if (!yes) input_.clearPendingBoardExit();
        presentLeaderQuestion(ctx);
        return;
    }
    finishBoardExit(ctx, yes);
}

void BattleScreen::presentAfterApproach(AppContext& ctx, const AttackResult& attack) {
    input_.presentAttackCue(attack);
    showAttackResult(ctx, attack);
}

void BattleScreen::finishBoardExit(AppContext& ctx, bool yes) {
    // #175, 0044cfa0 (44d05c..44d0cf, X1): the next unit is taken from the queue before the delete, with
    // the exiting unit as the selection; a pick that is the exiting unit itself is none.
    std::optional<int> next;
    if (yes && input_.pendingBoardExit()) {
        const int exiting = input_.pendingBoardExit()->unitIdx;
        unitCycle_.sync(model_, unitTypes_);
        next = unitCycle_.pick(exiting, UnitCycle::Step::kNext);
        if (next == exiting) next.reset();
    }
    const std::optional<BoardExitResult> exited = input_.resolvePendingBoardExit(yes);
    if (!exited) return;
    const int side = exited->side;
    if (model_.selectedUnit == exited->unitIdx) model_.selectedUnit.reset();
    if (hud_.lastSelected(side) == exited->unitIdx) hud_.noteSelection(side, -1);
    input_.resetCharge(side);
    // The delete rebuilds the queue (44d07e), which forgets every done flag (X2). The port's unit
    // indices do not shift, so the pick needs none of 004a7890's fix-up.
    unitCycle_.sync(model_, unitTypes_);
    if (next) {
        // 004175e0(-1, next) and 004b7660(hex, next): the next unit is selected and centred on.
        selectUnit(*next);
        centerCameraOnHex(model_.state.units[size_t(*next)].hexId);
    } else {
        input_.recomputeMoveRange();  // none (00455050): the selection stays cleared
    }
    // 0046c670's tail (46c810): the exit emptied the side, which loses. DEVIATION (#83, deviations.md
    // row 3): the original tests the side of the roster record after the deleted one (46c7e4..46c7fb), so
    // it sees this only when the exiting unit was the last record; otherwise the half goes on and the
    // next End Turn runs that half's arrivals and accrual before 004c08b0 ends it. The port ends it here
    // and skips both. When the original does see it, the report also opens at once: 004bf710 runs with
    // [0x4ed160] = 1, and 4bf72d / 4bf7b0 skip the arrivals and the accrual.
    if (exited->sideEliminated)
        openEndgameReport(ctx, BattleEndResult{true, BattleEndReason::kOwnEliminated, 1 - side},
                          battleTurnCount(ctx.paths, model_.set.info));
}

void BattleScreen::finishBridge(AppContext& ctx, int engineer, std::optional<int> next, bool sideEliminated) {
    const int side = model_.state.units[size_t(engineer)].side;
    if (hud_.lastSelected(side) == engineer) hud_.noteSelection(side, -1);
    // 0046c670's tail (46c810), DEVIATION #83 as in finishBoardExit: the bridge emptied the side.
    if (sideEliminated) {
        model_.selectedUnit.reset();
        openEndgameReport(ctx, BattleEndResult{true, BattleEndReason::kOwnEliminated, 1 - side},
                          battleTurnCount(ctx.paths, model_.set.info));
        return;
    }
    // 004a7890 clears a selection that was the Engineer (a pick that found no other unit), and 0046c670's
    // 00449cb0 rebuilds the queue, forgetting the done flags. The second 0044a3e0 (4bc5fd) steps on from
    // the first pick, so the selection lands one unit further on. From no selection, or from the Engineer
    // (no longer queued), the port's pick starts at the head of the queue (deviations.md row 27).
    unitCycle_.sync(model_, unitTypes_);
    const std::optional<int> pick = unitCycle_.pick(next, UnitCycle::Step::kNext);
    if (pick) {
        selectUnit(*pick);  // 4175e0 (4bc660, 44ce48); no centring
        refreshUnitMorale(model_.state, *pick, input_.ruleTables());
        if (ctx.holdAudio && model_.state.unitVisible(*pick)) ctx.holdAudio(0.300);  // 44ce55
    } else {
        model_.selectedUnit.reset();
        input_.recomputeMoveRange();
    }
    // 004bc390 (4bc616..4bc627) and then 0044cda0's tail (44ce5d..44ceb4) read the command's unit index
    // again. After the delete that slot holds the next roster record, of either side: when it cannot act,
    // both flag its queue entry done, the tail zeroes its MP, and Auto-Select sends Skip, which flags the
    // new selection done and moves on. With no record after the Engineer the slot is stale with MP 0, so
    // only the Skip follows. A pending reinforcement in that slot is taken the same way (port bound: its
    // record is not modelled).
    const int successorRoster = model_.state.nextRosterRecordAfter(model_.state.units[size_t(engineer)].rosterIndex);
    const std::optional<int> successor = model_.state.stateIndexForRoster(successorRoster);
    if (successor && !closeUnitOrder(model_.state, *successor, input_.ruleTables())) return;
    if (successor) unitCycle_.setDone(*successor, true);
    input_.recomputeMoveRange();
    if (input_.autoSelectNextUnit()) skipUnit(ctx);
}

void BattleScreen::onCampaignSaveModalDismissed(AppContext& ctx) {
    const bool yes = confirmModal_->confirmed();
    closeModal();
    // Yes (6) -> WM_COMMAND 0x9ccf, File -> Save As; its tail pushes 0x3d7 outside both the
    // save_CanSaveNow and the name-panel branches, so a cancel or a refused save still advances
    // (pins-screens.md §2.11). A battle the panel cannot save (no scenario identity) advances at once.
    if (yes && openSaveAs(ctx, OverlayTransition::kOpenResult)) return;
    openResultScreen(ctx);  // No: push 0x3d7 @4c0895
}

void BattleScreen::onFlankWarningModalDismissed(AppContext& ctx) {
    const bool yes = confirmModal_->confirmed();
    closeModal();
    const AttackResult r = input_.resolvePendingFlankConfirm(yes);
    if (!yes) return;  // code -1: No_sir already played (presentRefusalCue); no modal
    dispatchAttackOutcome(ctx, r);
}

void BattleScreen::openArtilleryQuestionModal() {
    const auto& pending = input_.pendingArtilleryQuestion();
    if (!pending) return;
    const bool duel = pending->question == BattleScreenInput::ArtilleryQuestion::kCounterBattery;
    openConfirmModal(ModalKind::kArtilleryQuestion,
                     std::make_unique<ConfirmModal>(duel ? kCounterBatteryText : kArtilleryWithdrawalText));
}

void BattleScreen::presentLeaderQuestion(AppContext& ctx) {
    const auto& pending = input_.pendingLeaderQuestion();
    if (!pending || moveAnim_) return;
    startModalQueue(ModalQueuePurpose::kLeaderQuestion);
    // 00490430 animates the shot before the wrapper resolves it (the 0x6a precedent).
    const AttackResult& probe = pending->probe;
    if (probe.dispatch == CombatDispatch::kRangedMutual && !std::exchange(firedBeforeQuestion_, true)) {
        const int target = probe.indirect ? probe.indirect->finalHexId : probe.defenderHexIdAtStart;
        modalQueue_.emplace_back([this, unit = probe.attackerIdx, from = probe.attackerHexIdAtStart, target]
                                 (AppContext&) { startRangedShot(unit, from, target); });
    }
    // The gun's answer (490e57..4911c7) also plays before the wrapper call that asks 0x67.
    if (probe.counterBatteryFired() && !std::exchange(counterFiredBeforeQuestion_, true)) {
        const int target = probe.indirect ? probe.indirect->finalHexId : probe.defenderHexIdAtStart;
        modalQueue_.emplace_back([this, unit = probe.attackerIdx, from = probe.attackerHexIdAtStart, target]
                                 (AppContext&) { startRangedShot(unit, target, from, /*counterFire=*/true); });
    }
    input_.voiceHeldAttack(probe);  // a melee or short-range order's voice, before its notices and box
    const auto& events = probe.leaderCasualties;
    const size_t asked = size_t(&pending->question() - events.data());
    queueLeaderNotices(events, leaderEventsPresented_, asked);
    leaderEventsPresented_ = asked + 1;
    const char* text = leaderCasualtyText(pending->question().health, pending->question().side,
                                          model_.state.currentSide);
    modalQueue_.emplace_back([this, text](AppContext&) {
        openConfirmModal(ModalKind::kLeaderQuestion, std::make_unique<ConfirmModal>(text));
    });
    openNextModal(ctx);
}

void BattleScreen::queueLeaderNotices(const std::vector<LeaderCasualtyEvent>& events, size_t from, size_t to) {
    for (size_t i = from; i < to && i < events.size(); ++i) {
        const LeaderCasualtyEvent& e = events[i];
        if (leaderHealthBand(e.health) != LeaderHealthBand::kForcedReplacement) continue;
        // 462d35, 462daf; 00483e50 gives 0x78 30000 ms before 0047c010's Enter (4840c7..4840eb).
        queueNotice(1, leaderCasualtyText(e.health, e.side, model_.state.currentSide), kNoticeTitleText,
                    std::nullopt, 30);
    }
}

void BattleScreen::openIndirectFireModal() {
    if (!input_.pendingIndirectFire()) return;
    // FUN_00483e50(0x77, 3, 4, "" /*DAT_004ed22c*/, string 407): empty title, Yes/No.
    openConfirmModal(ModalKind::kIndirectFire, std::make_unique<ConfirmModal>(kIndirectEmptyHexConfirmText));
}

void BattleScreen::onIndirectFireModalDismissed(AppContext& ctx) {
    const bool yes = confirmModal_->confirmed();
    closeModal();
    const AttackResult r = input_.resolvePendingIndirectFire(yes);
    if (!yes) return;  // code 10: 00490330 case 10, silent
    dispatchAttackOutcome(ctx, r);
}

void BattleScreen::onChargeModalDismissed(AppContext& ctx) {
    const bool yes = confirmModal_->confirmed();
    closeModal();
    // Yes revalidates the accepted plan, snapshots and Charge terms before its exact
    // approach (stale consent rejects without movement or RNG); a flank WARNING may follow
    // (0x70 is asked at rung 6, 0x65 after the ladder). No is 00464a70's code 5: No_sir
    // (presentRefusalCue), no state change, no modal (orders.md "Correction to §1b").
    const AttackResult r = input_.resolvePendingChargeAttack(yes);
    if (!yes) return;
    dispatchAttackOutcome(ctx, r);
}

void BattleScreen::updateCursor(AppContext& ctx, bool overChrome) const {
    if (!ctx.cursor) return;
    ctx.cursor->setShape(overChrome ? kPlaceholderHandCursorFrame : kPlaceholderSwordCursorFrame);
}

void BattleScreen::enter(AppContext& ctx) {
    // S10-5 fold: ONE call now clears whichever of the five modal purposes
    // (kTurn/kResupply/kConfirm/kStackChoice/kRally) was left open, replacing
    // the four separate `.reset()` calls this used to need (turnModal_/
    // resupplyModal_/confirmModal_/rallyModal_ -- stackChoiceModal_ was never
    // among them, a gap this fold's single shared slot closes for free).
    closeModal();
    turnModalMessage_.clear();
    modalQueue_.clear();
    camera_.reset();
    renderer_.reset();
    assetsLoaded_ = false;
    mouseX_ = mouseY_ = -1;
    scrollDelay_ = 0.0;
    // Stage 6 Task 8: a fresh battle has no orders issued yet.
    undo_.clear();
    model_.placingCommanderOrg.reset();
    commanderHoldMs_ = 0;
    commanderHeldInput_.clear();
    input_.resetMoveRange();
    endMoveAnimation();
    hud_.setUndoEnabled(false);
    // Stage 6 Task 8.5: no resupply order is pending at battle start.
    pendingResupply_ = PendingResupply::kNone;
    halfStart_ = pendingRestorePlans_ ? HalfStart::kRestore : HalfStart::kScenario;
    unitCycle_.reset();  // a load or a new battle rebuilds the queue (40c4dd)
    input_.clearPendingAutoSkip();
    input_.clearPendingBoardExit();
    attackAfterExitPrompt_.reset();
    rangedShot_.reset();
    firedBeforeQuestion_ = false;
    counterFiredBeforeQuestion_ = false;
    input_.clearPendingArtilleryQuestion();
    input_.clearPendingLeaderQuestion();
    input_.clearPendingMoveLeaderQuestion();
    leaderEventsPresented_ = 0;
    // Stage 6 Task 13: no overlay open at battle start.
    overlay_.reset();
    pendingOverlay_ = OverlayTransition::kNone;
    // Stage 6 Task 14: the menu bar starts hidden (the port's normal look; the
    // HUD "Toggle the Menu Bar" button shows it) and no confirm modal is open.
    // Lay it out against the live font so its hit-test rects exist before the
    // first event; enable the items this stage can service and mirror the VP
    // tick. A default-constructed test ctx has no menuFont -- the layout is
    // simply deferred (the bar stays hidden until a font-bearing run anyway).
    menuBar_.setVisible(false);
    // Stage 10 Task 12: no manual-Rally pending request survives a fresh
    // enter() -- same "no modal open at battle start" posture as
    // pendingResupply_/overlay_ above (the modal itself is already cleared by
    // closeModal() at the top of this function).
    pendingManualRally_.reset();
    reinforcementOffset_ = 0;
    reports_ = {};
    for (int cmd : kMapReportCommands) menuBar_.setEnabled(cmd, true);
    syncMapReports();
    model_.display = {};
    hud_.setOverviewVisible(true);
    for (int cmd : menu_cmd::kHighlights) menuBar_.setEnabled(cmd, true);
    syncDisplayMenu();
    menuBar_.setEnabled(menu_cmd::kZoom, true);
    menuBar_.setChecked(menu_cmd::kZoom, false);
    if (ctx.menuFont) menuBar_.layout(*ctx.menuFont);
    for (int cmd : {menu_cmd::kNew, menu_cmd::kExit, menu_cmd::kEndTurn,
                    menu_cmd::kGrid, menu_cmd::kOverview, menu_cmd::kTimesDefended, menu_cmd::kRangeGrayout,
                    menu_cmd::kCommandTent, menu_cmd::kReinforcementsReport,
                    menu_cmd::kCasualtyReport, menu_cmd::kObjectivesReport, menu_cmd::kWeaponPurchase,
                    // Stage 9 Task 4: Save Game / Save As / Load Saved Game.
                    menu_cmd::kSaveGame, menu_cmd::kSaveAs, menu_cmd::kLoadGame, menu_cmd::kOptions,
                    // Stage 45: never greyed in the original (U4); the handlers carry the gates.
                    menu_cmd::kSelectNextUnit, menu_cmd::kSelectPreviousUnit, menu_cmd::kSkipUnit,
                    menu_cmd::kCenterOnUnit, menu_cmd::kReassignCommander,
                    // #273: likewise never greyed (only 004d03b0 names 0x9c97-0x9c99).
                    menu_cmd::kDigIn, menu_cmd::kRestAndResupply, menu_cmd::kChangeFormation})
        menuBar_.setEnabled(cmd, true);
    // 0041f880: EnableMenuItem(0x9cd9, g_IsCampaignGame == 0) greys Hospital Report outside a campaign.
    menuBar_.setEnabled(menu_cmd::kHospitalReport, ctx.campaign.has_value());

    // Screens invariant: resolve against whatever palette the caller left
    // installed BEFORE the risky loads below, so a failure's showNotice()
    // still has a drawable style (ScenarioSelectScreen::enter() precedent).
    ctx.style.resolve(ctx.palette.master());

    try {
        // tileInfo_ is now a member too (Stage 6 Task 8: rules::moveCost/
        // legalMoves need their own resolvable copy independent of
        // TileSet's private internal one, which still just copies this same
        // parse rather than borrowing it -- tile_set.h's own contract).
        tileInfo_ = loadTileInfo(ctx.paths.spreadDir() / "TILEINFO.TXT");
        terrFx_ = loadTerrFx(ctx.paths.spreadDir() / "TERRFX.TXT");
        transFx_ = loadTransFx(ctx.paths.spreadDir() / "TRANSFX.TXT");
        // The HUD and both map zooms share MOUSE01 (00454970).
        hud_.load(ctx.paths);
        // Every load path (new battle, restore) picks the art from the live turn's
        // TURNTIME flag; a save's own `night=` key is not read back.
        // DEVIATION (#151): the original shows mismatched day/night art after a
        // load in two cases (map bits never reloaded; a 3:00 first-half save
        // reads the schedule row before index 0). The port loads every sheet for
        // the current turn. re/notes/deviations.md rows 10 and 11.
        loadPeriodArt(ctx, TurnController::isNight(ctx.paths, model_.set.info, model_.state));
        sprites_ = UnitSpriteSet::load(ctx.paths);
        unitTypes_ = loadSpreadTable(ctx.paths.spreadDir() / "UNITTYPE.TXT");
        // Stage 6 Task 8.5: the supply-pool ladder's own cost source
        // (rules::weaponSupplyInfo's own citation).
        weapons_ = loadSpreadTable(ctx.paths.spreadDir() / "WEAPON.TXT");
        // Stage 7 Task 6: the unit-action/combat voice table (gamedata/
        // soundfx.h's own citation) + the late-bound SfxPlayer* (ctx.sfx
        // isn't available at BattleScreenInput's own construction time,
        // battle_screen_input.h's setSfx citation) -- set every enter() the
        // same way every OTHER ctx-derived dependency here is refreshed.
        soundFx_ = loadSoundFx(ctx.paths.spreadDir() / "SOUNDFX.TXT");
        input_.setSfx(ctx.sfx);
        // Stage 8 W1-C: the --combat-log writer, late-bound the same way/
        // place as ctx.sfx just above.
        combatLog_ = ctx.combatLog;
        input_.setCombatLog(ctx.combatLog);
        // Stage 9 Task 11: same late-bound pattern as setSfx/setCombatLog just
        // above -- ctx.paths/ctx.prefs aren't available at BattleScreenInput's
        // own construction time either. ctx.prefs stays nullable (headless/
        // tests, the SAME convention ctx.prefs->videoClips below follows).
        input_.setPaths(&ctx.paths);
        input_.setPrefs(ctx.prefs);
        model_.state.blendCommanders = rulesDifficulty(ctx.prefs) != 0;
        refreshCommanderBands(model_.state);  // 00405080 / 0040bfa0, fresh and restored
        // The restore bundle includes the saved per-unit discoveries, even those outside current range.
        if (!pendingRestorePlans_ && ctx.prefs) {
            model_.state.fogOfWar = !ctx.prefs->fullVisibility;
            model_.state.lineOfSight = model_.state.fogOfWar && ctx.prefs->lineOfSight;
            refreshSpotting(model_.state, input_.ruleTables());
        }
        // Stage 7 Task 9: the combat-clip table (gamedata/videotable.h),
        // loaded the same way/place as soundFx_ just above.
        videoTable_ = loadVideoTable(ctx.paths.spreadDir() / "VIDEO.TXT");
        renderer_.emplace(fullArt_.tiles, fullArt_.mods, sprites_, fullArt_.bits, fullArt_.chrome, unitTypes_);

        // Stage 7 Task 15: the AI turn driver, built ONLY when this battle
        // actually has an AI seat (model_.state.aiControlled, set before this
        // screen was even constructed -- ScenarioSelectScreen's START
        // handler or main.cpp's --ai-side dev flag). A fully-human/hotseat
        // battle never allocates one -- aiControlled()'s own citation on why
        // update()'s per-frame currentSide check needs no separate "which
        // side" plumbing here; ONE driver instance covers whichever side(s)
        // end up AI-controlled across the whole battle.
        if (model_.state.aiControlled[0] || model_.state.aiControlled[1]) {
            aiPrefs_ = loadAiPrefs(ctx.paths);
            aiTotalTurns_ = battleTurnCount(ctx.paths, model_.set.info);
            // Wave 8 Task H fix round: thread the REAL map/terrain tables
            // this screen already owns (tileInfo_/terrFx_/transFx_, loaded
            // just above) so the AI's own real per-arm scorers actually fire
            // in a live battle -- AiTurnDriver's own constructor citation on
            // why the previous no-mapCtx call silently degraded every scored
            // arm back to the old placeholder.
            const AiMapContext aiMapCtx{&model_.set.map, &tileInfo_, &terrFx_, &transFx_};
            aiDriver_ = std::make_unique<AiTurnDriver>(*this, model_.set.roster, unitTypes_, weapons_, aiPrefs_,
                                                        aiTotalTurns_, aiChanceRng_, aiMapCtx);
            // Stage 9 Task 3: apply the constructor's stashed restore
            // bundle now that aiDriver_ finally exists (BattleScreenRestore
            // ::aiPlans, battle_screen.h's own pendingRestorePlans_
            // citation on why this couldn't happen at construction time).
            if (pendingRestorePlans_) {
                aiDriver_->restorePreviousPlans(*pendingRestorePlans_);
                pendingRestorePlans_.reset();
            }
        }

        camera_.emplace(model_.set.map.info.xsize, model_.set.map.info.ysize);
        centerCameraOnFirstPlayerUnit();

        hud_.resetMinimap(model_.set.map.info.xsize, model_.set.map.info.ysize);
        // Task 13 live-session round 2: side-mirrored button strip
        // (battle_hud.h's setCurrentSide citation) and the minimap's real
        // per-hex terrain (attachTileSet -- fullArt_.tiles is already loaded above
        // and, per this class's own lifetime-contract comment, outlives this
        // screen's hud_ member). Stage 6 Task 7: currentSide, not
        // playerSide (see centerCameraOnFirstPlayerUnit's own citation) --
        // equals the scenario's firstPlayer (the OPENING side, either army)
        // here since no half has run yet, but endTurn() calls this again every
        // time TurnController::endHalf() flips it.
        hud_.setCurrentSide(model_.state.currentSide);
        // Stage 7 Task 15 fix round wave 2: turn 1's opening half can start
        // on an AI-controlled side too (a scenario whose firstPlayer is the
        // AI's seat) -- the unconditional setEnabled(kEndTurn, true) loop
        // above predates this AI-aware check, so re-assert it here the same
        // way finishEndTurn() does at every later half boundary.
        menuBar_.setEnabled(menu_cmd::kEndTurn, !aiControlsCurrentSide());
        hud_.attachTileSet(&fullArt_.tiles);
        // Stage 6 Task 11: the panel's own live fire-estimate number
        // (rules/fire_estimate.h) -- unitTypes_/weapons_ are already loaded
        // above and, per attachTileSet's own established lifetime contract,
        // outlive this screen's hud_ member.
        hud_.attachCombatTables(&unitTypes_, &weapons_);
        hud_.attachTerrainTables(&tileInfo_, &terrFx_, &transFx_);  // same lifetime contract

        // Last, once every risky load above has succeeded: a screen that failed
        // to load shows only a notice, with no battle music over it.
        playBattleMusic(ctx, model_.night);

        assetsLoaded_ = true;
    } catch (const std::exception& e) {
        // "Screen never half-enters": leave camera_/renderer_ unset so
        // render() (guarded on both) draws a plain background rather than
        // touching a half-built renderer; show the notice here rather than
        // relying on a catch further up the call chain -- ScreenManager::
        // applyPending() does not wrap enter() in a try/catch today (it
        // swaps screens synchronously with no error path of its own), so
        // this screen catches its own risky loads, matching
        // ScenarioSelectScreen::enter()'s existing precedent for optional
        // art.
        renderer_.reset();
        camera_.reset();
        if (ctx.screens) ctx.screens->showNotice(ctx, e.what());
    }

    // The turn-open modal needs only ScenarioInfo + TURNTIME.TXT, independent
    // of whether the heavier rendering assets above loaded -- but skip it if
    // they didn't (nothing to look at behind it, and TURNTIME.TXT living next
    // to a broken SPREAD/PICS tree is itself suspect). EndHalfResult{} (no
    // arrivals): buildBattleState's own placement gate already put every
    // at-start unit on the board, so turn 1's opening half can't have any
    // reinforcement arrivals to announce -- only endTurn()'s own
    // TurnController::endHalf() calls ever produce a nonempty one.
    // Stage 39: a campaign save made at the 651 prompt resumes into the result screen, without the prompt
    // again (port-designed resume, pins-army.md §5). The flag is taken whether or not the assets loaded,
    // so a failed load cannot leave it armed for a later enter(). The saved state is the ended battle's,
    // so checkBattleEnd reproduces its end; the record is made once, by openResultScreen.
    const bool resumeAtResult = ctx.campaign && campaignCalls_.takeResumeAtResult(*ctx.campaign);
    if (assetsLoaded_ && resumeAtResult) {
        const int totalTurns = battleTurnCount(ctx.paths, model_.set.info);
        BattleEndResult end = TurnController::checkBattleEnd(model_.state, totalTurns);
        if (!end.over) end = BattleEndResult{true, BattleEndReason::kTurnLimit, -1};  // defensive: VP-graded
        gradeBattle(ctx.paths, end, totalTurns);
        openResultScreen(ctx);  // sets the result screen's own cursor
        return;
    }

    if (assetsLoaded_) beginHalfModalSequence(ctx, EndHalfResult{});


    updateCursor(ctx, false);
}

void BattleScreen::handleEvent(AppContext& ctx, const UiEvent& e) {
    // A second order, Undo or End Turn must not replace the walk or change sides before
    // its pending question or attack. Ordinary moves remain interruptible.
    if (rangedShot_) return;
    if (moveAnim_ && (moveAnim_->fleeing || moveAnim_->followingAttack || input_.pendingBoardExit() ||
                      input_.pendingLeaderQuestion()))
        return;
    if (commanderHoldMs_ > 0) {
        commanderHeldInput_.push_back(e);
        return;
    }
    // 00485090 holds the thread for its 120 ms; what arrives meanwhile is handled after the button's
    // action (advanceButtonPress).
    if (buttonPress_.active()) {
        buttonPress_.defer(e);
        return;
    }
    // Input during the OK flash waits until the ladder has closed (00485090).
    if (resupplyOkFlashing()) {
        resupplyModal_->handleEvent(ctx, e);
        return;
    }
    // The queue is built at the half start, before the half's first order (4bff05): membership is the
    // MP each unit had then (Q5, N6).
    unitCycle_.sync(model_, unitTypes_);
    routeEvent(ctx, e);
    settleAutoSelect(ctx);
}

void BattleScreen::routeEvent(AppContext& ctx, const UiEvent& e) {
    // Stage 6 Task 13: a mid-battle/endgame overlay swallows every event while
    // open (the same "modal owns input" contract as turnModal_). Its route
    // callbacks set pendingOverlay_; applyOverlayTransition runs it AFTER the
    // overlay's handleEvent returns, so the overlay is never freed mid-method.
    if (overlay_) {
        overlay_->handleEvent(ctx, e);
        applyOverlayTransition(ctx);
        return;
    }

    switch (openModal_) {
        case ModalKind::kNameChange:
            nameChange_->dialog.handleEvent(e);
            if (nameChange_->dialog.dismissed()) onNameChangeDismissed();
            return;
        case ModalKind::kTurn:
            turnModal_->handleEvent(ctx, e);
            if (turnModal_->dismissed()) onTurnModalDismissed(ctx);
            return;  // the modal swallows every event while open (notice.h)
        case ModalKind::kConfirm:
            confirmModal_->handleEvent(ctx, e);
            if (confirmModal_->dismissed()) onConfirmModalDismissed(ctx);
            return;
        case ModalKind::kStackChoice:
            confirmModal_->handleEvent(ctx, e);
            if (confirmModal_->dismissed()) onStackChoiceModalDismissed(ctx);
            return;
        case ModalKind::kRally:
            confirmModal_->handleEvent(ctx, e);
            if (confirmModal_->dismissed()) onRallyModalDismissed(ctx);
            return;
        case ModalKind::kCharge:
            confirmModal_->handleEvent(ctx, e);
            if (confirmModal_->dismissed()) onChargeModalDismissed(ctx);
            return;
        case ModalKind::kArtilleryQuestion:
            confirmModal_->handleEvent(ctx, e);
            if (confirmModal_->dismissed()) {
                const bool yes = confirmModal_->confirmed();
                closeModal();
                dispatchAttackOutcome(ctx, input_.resolveArtilleryQuestion(yes));
            }
            return;
        case ModalKind::kLeaderQuestion:
            confirmModal_->handleEvent(ctx, e);
            if (confirmModal_->dismissed()) {
                const bool yes = confirmModal_->confirmed();
                closeModal();
                if (input_.pendingMoveLeaderQuestion()) {
                    // The click resumes from 00475450's return.
                    finishMapClick(ctx, input_.resolveMoveLeaderQuestion(yes));
                    return;
                }
                dispatchAttackOutcome(ctx, input_.resolveLeaderQuestion(yes));
            }
            return;
        case ModalKind::kIndirectFire:
            confirmModal_->handleEvent(ctx, e);
            if (confirmModal_->dismissed()) onIndirectFireModalDismissed(ctx);
            return;
        case ModalKind::kFlankWarning:
            confirmModal_->handleEvent(ctx, e);
            if (confirmModal_->dismissed()) onFlankWarningModalDismissed(ctx);
            return;
        case ModalKind::kWithdrawal:
            confirmModal_->handleEvent(ctx, e);
            if (confirmModal_->dismissed()) {
                const bool yes = confirmModal_->confirmed();
                closeModal();
                input_.resolveWithdrawal(yes);
            }
            return;
        case ModalKind::kBoardExit:
            confirmModal_->handleEvent(ctx, e);
            if (confirmModal_->dismissed()) onBoardExitModalDismissed(ctx);
            return;
        case ModalKind::kCampaignSave:
            confirmModal_->handleEvent(ctx, e);
            if (confirmModal_->dismissed()) onCampaignSaveModalDismissed(ctx);
            return;
        case ModalKind::kResupply:
            // Timer 17 always submits T after the ladder (4d00aa). Escape cannot
            // return the player to an expired half.
            if (modalQueuePurpose_ == ModalQueuePurpose::kTimeExpired &&
                e.type == UiEvent::KeyDown && e.keycode == UiKey::Escape) return;
            // Both ladders disable the main window, including its menu (004bc9f5, 004bdf00).
            resupplyModal_->handleEvent(ctx, e);
            if (resupplyModal_->dismissed()) onResupplyModalDismissed(ctx);
            return;
        case ModalKind::kNone:
            break;
    }

    // #405: 004bf710 disables the frame [005f417c] whenever the computer takes the half (4bf974 or
    // 4bfa1d, 4bfae2 or 4bfb83), the opening half included: a battle starts through 00405080, which
    // runs 004bf710(0) (40567c). Wrappers that enable it for a box or a clip disable it again
    // (00483e50, 0048f7a0, 00403aa0/004040f0, 004297c0; 4bffda). A disabled window and its children get
    // no mouse input, so no click or hover reaches the menu bar, the map (right-click inspection
    // included) or the strip; only the floating Overview, an owned popup, still does. A release only
    // ends a drag, so it passes. Keys are not filtered here (turn-display.md). The pointer is still
    // tracked: edge scroll reads the cursor position, not a window message (004d2eb0).
    if (aiControlsCurrentSide() && (e.type == UiEvent::MouseDown || e.type == UiEvent::MouseMove) &&
        !hud_.overviewTakesMouse(e.x, e.y)) {
        if (e.type == UiEvent::MouseMove) {
            mouseX_ = e.x;
            mouseY_ = e.y;
        }
        return;
    }

    // Stage 6 Task 14: the menu bar (when visible) sees events before the map.
    // It consumes bar/dropdown clicks and, while a dropdown is open, a
    // click-away that closes it; a wired item's command comes back via
    // consumeCommand() to dispatch here with the AppContext in hand. Events
    // that miss the bar entirely (bar visible, nothing open) fall through so
    // the map/HUD still handle them (e.g. the menu-toggle button below).
    // The Overview, an owned popup, sits above the frame's menu bar, so a press or hover on it never
    // reaches the bar; only an open dropdown, the menu loop's own window, sits above the Overview.
    const bool onOverview = (e.type == UiEvent::MouseDown || e.type == UiEvent::MouseMove) &&
                            hud_.overviewTakesMouse(e.x, e.y) && !menuBar_.menuOpen();
    if (menuBar_.barVisible() && !onOverview) {
        const bool consumed = menuBar_.handleEvent(e);
        if (const std::optional<int> cmd = menuBar_.consumeCommand()) dispatchMenuCommand(ctx, *cmd);
        if (consumed) return;
    }

    if (e.type == UiEvent::TextChar) {
        // Accelerator table 107 (U2), unmodified keys: Next is `=`, N and numpad plus; Previous is `-`, P
        // and numpad minus; Skip is S and Centre is C; Dig In D, Rest R, Change Formation F (#273). The
        // numpad keys arrive as the characters `+` and `-`. Each is its menu command, gates included.
        switch (e.ch) {
            case '=': case '+': case 'n': case 'N':
                dispatchMenuCommand(ctx, menu_cmd::kSelectNextUnit);
                return;
            case '-': case 'p': case 'P':
                dispatchMenuCommand(ctx, menu_cmd::kSelectPreviousUnit);
                return;
            case 's': case 'S':
                dispatchMenuCommand(ctx, menu_cmd::kSkipUnit);
                return;
            case 'z': case 'Z':
                dispatchMenuCommand(ctx, menu_cmd::kZoom);
                return;
            case 'a': case 'A':
                dispatchMenuCommand(ctx, menu_cmd::kReassignCommander);
                return;
            case 'c': case 'C':
                dispatchMenuCommand(ctx, menu_cmd::kCenterOnUnit);
                return;
            case 'g': case 'G':
                dispatchMenuCommand(ctx, menu_cmd::kGrid);
                return;
            case 'o': case 'O':
                dispatchMenuCommand(ctx, menu_cmd::kOverview);
                return;
            case 'i': case 'I':
                dispatchMenuCommand(ctx, menu_cmd::kTimesDefended);
                return;
            case 'd': case 'D':
                dispatchMenuCommand(ctx, menu_cmd::kDigIn);
                return;
            case 'r': case 'R':
                dispatchMenuCommand(ctx, menu_cmd::kRestAndResupply);
                return;
            case 'f': case 'F':
                dispatchMenuCommand(ctx, menu_cmd::kChangeFormation);
                return;
            default:
                break;
        }
        return;
    }

    if (e.type == UiEvent::KeyDown && e.keycode >= UiKey::CtrlF2 && e.keycode <= UiKey::CtrlF7) {
        if (!e.isRepeat && !e.shift)
            dispatchMenuCommand(ctx, menu_cmd::kHighlights[int(e.keycode) - int(UiKey::CtrlF2)]);
        return;
    }
    if (e.type == UiEvent::KeyDown && e.keycode >= UiKey::F2 && e.keycode <= UiKey::F12) {
        if (!e.isRepeat && !e.shift)
            dispatchMenuCommand(ctx, kMapReportCommands[int(e.keycode) - int(UiKey::F2)]);
        return;
    }

    // Accelerator table 107, the Ctrl rows the port wires (UiKey::Ctrl only ever
    // arrives with Ctrl/Cmd held -- main.cpp's mapKey):
    if (e.type == UiEvent::KeyDown && e.keycode == UiKey::Ctrl) {
        switch (e.ch) {
            case 'O':
                if (!e.isRepeat && !e.shift) dispatchMenuCommand(ctx, menu_cmd::kOptions);
                break;
            case 'M':
                if (!e.isRepeat && !e.shift) dispatchMenuCommand(ctx, menu_cmd::kRangeGrayout);
                return;
            case 'T':
                // Ctrl+T, 0x9c96 End Turn (gameplay.md §11), AI-half guard included.
                dispatchMenuCommand(ctx, menu_cmd::kEndTurn);
                break;
            case 'C':
                // Ctrl+C, 0x9c74 Command Tent (#246): the menu item's own gates.
                dispatchMenuCommand(ctx, menu_cmd::kCommandTent);
                break;
            case 'W':
                // Ctrl+W, 0x9cd8 Weapon Purchase Screen (#219): the menu item's own
                // command, AI-half refusal included.
                dispatchMenuCommand(ctx, menu_cmd::kWeaponPurchase);
                break;
            case 'R':
                dispatchMenuCommand(ctx, menu_cmd::kReinforcementsReport);
                break;
            case 'H':
                // Ctrl+H, 0x9cd9 Hospital Report (#193; accel_107): the menu item's own gates.
                dispatchMenuCommand(ctx, menu_cmd::kHospitalReport);
                break;
            default:
                break;
        }
        return;
    }

    // #137 [RE input_CanHumanAct 004869b0(1), the head of WM_LBUTTONDOWN in both
    // panel procs, 00478560:68 / 0044e000:67]: during an AI half every left
    // click inside a panel window is refused before its zone is hit-tested --
    // row toggles, the mode icon, anywhere (panelClicksRefused). Silent: the
    // refusal's sfx 0x41b is outside the SOUNDFX table (av.md). In a
    // single-machine battle the frame gate above already stops these clicks
    // on every computer half; this is the panel procs' own test.
    if (e.type == UiEvent::MouseDown && !e.rightButton && panelClicksRefused() && hud_.panelWindowAt(e.x, e.y))
        return;
    // 478560 / 44e000, zones 0x288 and 0x364. 4d6ba0 excludes hotseat.
    if (e.type == UiEvent::MouseDown && !e.rightButton && !hotseat()) {
        if (const auto target = hud_.nameTargetAt(e.x, e.y)) {
            openNameChange(*target);
            return;
        }
    }
    // Task 11: minimap drag/click-recenter and button hover all need a live
    // camera (viewport-rect math, click-to-recenter) -- forwarded before the
    // MouseMove early-return below so hud_ sees every mouse event this
    // screen does. Its bool return says whether (x,y) fell on HUD chrome
    // (bottom bar or the live minimap rect) -- Task 12's own map right-click/
    // hover-hint logic below must not fire there (see battle_hud.h).
    bool hudConsumed = false;
    if (camera_ && (e.type == UiEvent::MouseMove || e.type == UiEvent::MouseDown ||
                    e.type == UiEvent::MouseUp)) {
        hudConsumed = hud_.handleEvent(e, *camera_, &model_);
    }
    // The Overview is a popup above the frame and its children: a press on it reaches 004317e0 alone
    // (the recenter 00432230, or the caption drag) and nothing beneath it, on any half (#405).
    if (e.type == UiEvent::MouseDown && hud_.minimapRect().contains(e.x, e.y)) return;

    if (e.type == UiEvent::MouseMove) {
        mouseX_ = e.x;
        mouseY_ = e.y;
        // hud_'s own button-hover hint (messageText()) already takes
        // priority over whatever this sets -- "HUD chrome wins" is enforced
        // there, not by skipping the call here; but a stale map hint must
        // not linger once the pointer leaves the map, hence "" on chrome.
        // Wave 8 Task S: also skipped entirely while aiControlsCurrentSide()
        // -- the human is just watching the AI's own half play out, and
        // AiTurnDriver's own devSetAiStatusHint() is using this SAME
        // hud_.setMapHint() lane for the message-bar AI status text
        // (662/663/664); recomputing it from idle mouse hover here would
        // stomp that text mid-half every time the human's mouse merely sits
        // over the map (this method's own sibling gate, BattleScreen::
        // devSetAiStatusHint's citation).
        if (camera_ && !aiControlsCurrentSide())
            hud_.setMapHint(hudConsumed ? "" : input_.mapHint(e.x, e.y));
        updateCursor(ctx, hudConsumed);
        return;
    }

    // battlefield.md "Selection model": RIGHT-click selects (friendly or
    // enemy); left-click on the map is the order gesture.
    if (e.type == UiEvent::MouseDown) {
        // The HUD strip's buttons (pressHudButton: their gates, then 00485090's feedback).
        if (pressHudButton(e)) return;
        if (model_.placingCommanderOrg) {
            if (camera_ && !hudConsumed) commanderMapClick(e);
            return;
        }
        // Stage 10 Task 12: PC_UNIT1 -> input_HandleUnitActionClick (00417d20)
        // -- a click on the CURRENTLY ACTING side's own mode icon (battle_hud.h's
        // modeIconClicked: 0043d060's zone 0x35d is the left panel's icon for
        // player 0, 0x35e the right panel's for player 1; panel 0 is the
        // LEFT/Confederate panel, panel 1 the RIGHT/Union one, each tracking
        // that SIDE's own last selection, not mirrored by turn the way the
        // button strip is). The OTHER side's icon is not this gesture, and the
        // panel's row toggles (portrait / stat / terrain) never reach it.
        // prepareManualRally's own fix-round citation has WHICH unit this
        // resolves to (the panel's own displayed unit, hud_.lastSelected
        // (currentSide) -- NOT necessarily model_.selectedUnit, which a
        // right-click on any hex can move independently of either panel).
        // During an AI half the click never gets here: the panel gate at the
        // HUD forwarding site above refuses it (#137). Stage 11 Task 5:
        // a routed unit's own panel click is ALWAYS the Rally gesture, so
        // that's tried FIRST; handleManualRallyClick returning false (no
        // gesture -- not routed) means this click instead tries the Charge
        // toggle (toggleCharge's own 00417d20 gate; a silent no-op if that
        // gate fails too).
        if (hud_.modeIconClicked(e, model_.state.currentSide)) {
            if (!handleManualRallyClick(ctx)) input_.toggleCharge();
            return;
        }
        if (camera_ && e.rightButton && !hudConsumed) {
            input_.handleMapRightClick(e.x, e.y);
            return;
        }
        // The map order gesture issues orders for the side playing, so a computer half refuses it.
        if (!aiControlsCurrentSide() && camera_ && !e.rightButton && !hudConsumed) {
            finishMapClick(ctx, input_.handleMapLeftClick(e.x, e.y));
        }
        return;
    }

    if (e.type != UiEvent::KeyDown) return;

    if (e.keycode == UiKey::Escape) {
        // Map-level Escape abandons the battle in progress. It must NOT reuse
        // the select-screen `requestPhase(previousPhase())` pattern: from Battle
        // previousPhase() is Briefing (battle is entered FROM the briefing), but
        // the factory builds Briefing by CONSUMING the one-shot pendingBattle
        // handoff -- already spent entering Battle -- so re-requesting it yields
        // the grey BlankScreen defensive fallback, which then quits the whole app
        // on the next keypress (Stage 6 playtest pass 3, BUG 3a; reproduced in
        // screen_manager_test's "BUG 3a" case). Instead route to the SAME
        // abort-confirm the File->New menu item uses (menu.md: "New" ABORTS the
        // game in progress -> string id 214 "Do you wish to abort the game in
        // progress?", Yes -> main menu). The original has no pinned map-Escape
        // behavior, so reusing the existing, grounded abort-confirm lane (no
        // parallel path) is the safe, sensible match -- dispatchMenuCommand's
        // kNew case opens exactly that modal.
        dispatchMenuCommand(ctx, menu_cmd::kNew);
        return;
    }

    if (!camera_) return;

    // Key -> (deltaCol, deltaRow), code-confirmed by chasing TWO shards
    // together rather than reading either alone (input_ScrollKeyToDir
    // 00484660's own 1..8 output does NOT match input_EdgeScrollTick's
    // 004d2eb0 screen-corner 1..8 numbering -- they are two DIFFERENT
    // direction spaces bridged by main_PostDeferredScrollKey 00434a80, which
    // translates an edge-hit dir into a synthetic arrow/Home/End/PageUp/
    // PageDown keydown and re-enters ScrollKeyToDir's path):
    //   input_ScrollMapView (00484350) switch on ScrollKeyToDir's dir is the
    //   actual (deltaCol,deltaRow) ground truth: 1=row-1, 2=row+1, 3=col+1,
    //   4=col-1, 5=row-1&col+1, 6=row+1&col+1, 7=row-1&col-1, 8=row+1&col-1.
    //   ScrollKeyToDir's scan-code table then gives: Up=1, Down=2, Right=3,
    //   Left=4, PageUp=5, PageDown=6, Home=7, End=8 -- so arrows are pure
    //   cardinals and Home/End/PageUp/PageDown are the four diagonals,
    //   matching their physical corners in the keypad arrow cluster
    //   (Home=top-left/NW, PageUp=top-right/NE, End=bottom-left/SW,
    //   PageDown=bottom-right/SE). This resolved an apparent contradiction:
    //   read in isolation, EdgeScrollTick's own screen-corner geometry
    //   assigns dir codes in a completely different order, which would have
    //   produced a nonsensical Left-arrow-scrolls-southeast mapping if
    //   applied directly.
    // 00484350 waits after scrolling. Throttle held arrows without losing distinct key presses.
    if (e.isRepeat && scrollDelay_ > 0) return;
    const int col = camera_->scrollCol(), row = camera_->scrollRow();
    switch (e.keycode) {
        case UiKey::Up:       camera_->scrollBy(0, -1); break;
        case UiKey::Down:     camera_->scrollBy(0, 1); break;
        case UiKey::Right:    camera_->scrollBy(1, 0); break;
        case UiKey::Left:     camera_->scrollBy(-1, 0); break;
        case UiKey::PageUp:   camera_->scrollBy(1, -1); break;
        case UiKey::PageDown: camera_->scrollBy(1, 1); break;
        case UiKey::Home:     camera_->scrollBy(-1, -1); break;
        case UiKey::End:      camera_->scrollBy(-1, 1); break;
        default: break;
    }
    if (ctx.prefs && (camera_->scrollCol() != col || camera_->scrollRow() != row))
        scrollDelay_ = ctx.prefs->scrollSpeed / 1000.0;
}

void BattleScreen::update(AppContext& ctx, double dtSeconds) {
    if (turnSecondsLeft_) *turnSecondsLeft_ -= dtSeconds;
    if (commanderHoldMs_ > 0) {
        commanderHoldMs_ -= dtSeconds * 1000;
        if (commanderHoldMs_ <= 0) {
            model_.placingCommanderOrg.reset();
            replayHeldInput(ctx, std::exchange(commanderHeldInput_, {}), inputPhase_);
        }
        return;
    }
    // Stage 42: an open overlay gets the tick (the Armory's stepper repeat and press flash, AS §6.4; the
    // other overlays' update is a no-op), and a transition its update requested applies here.
    if (overlay_) {
        overlay_->update(ctx, dtSeconds);
        applyOverlayTransition(ctx);
        return;
    }
    if (turnModalOpen() && turnModal_->okPressActive()) {
        if (auto held = turnModal_->advanceOkPress(dtSeconds))
            finishPress(ctx, [this](AppContext& c) { onTurnModalDismissed(c); }, *held);
        return;
    }
    if (resupplyOkFlashing()) {
        advanceResupplyOkPress(ctx, dtSeconds);
        return;
    }
    // A HUD button's press holds everything else, the AI's tick included, as 00485090's spin does.
    if (buttonPress_.active()) {
        advanceButtonPress(ctx, dtSeconds);
        return;
    }
    if (!camera_) return;
    unitCycle_.sync(model_, unitTypes_);  // handleEvent's citation
    settleAutoSelect(ctx);
    // 00483e50 gives 0x78 30000 ms. 0047c010 sends Enter once the
    // displayed box passes that deadline, even without user input.
    if (turnModalOpen() && noticeSecondsLeft_ > 0) {
        noticeSecondsLeft_ -= dtSeconds;
        if (noticeSecondsLeft_ <= 0) onTurnModalDismissed(ctx);
        return;
    }
    // The queue has already filtered silent notices. Every visible box blocks the AI.
    if (openModal_ != ModalKind::kNone) return;

    // An AI half hides notice 401. Advance one empty half per tick so two waiting
    // armies cannot recurse through a whole battle before the next arrival.
    if (modalQueuePurpose_ == ModalQueuePurpose::kEmptyHalf) {
        finishEndTurn(ctx);
        return;
    }

    if (rangedShot_) {
        advanceRangedShot(ctx, dtSeconds);
        return;
    }

    // Stage 6 Task 8: the move-order camera animation, while one is in
    // flight, takes over from edge-scroll for this frame (a player's mouse
    // sitting at a screen edge shouldn't fight the order's own camera pans
    // mid-move). The order's STATE mutation already happened synchronously
    // at click time (gameplay.md §1: "commits immediately") -- this only
    // plays the camera through the path the unit actually walked, exactly
    // orders.md's own per-step "did the unit just leave the viewport" gate.
    // Stage 6 playtest bug 9: the unit SPRITE now slides hex-by-hex too --
    // this loop's `step` cursor is what render() reads to draw the moving unit
    // at path[step-1] (see MoveAnimSprite there), so advancing the step both
    // recenters the camera AND steps the sprite in lockstep, reproducing
    // gameplay.md §1's "hex-by-hex slide (not instant)". The move's STATE is
    // still final from click time; this stays presentation-only.
    if (moveAnim_) {
        moveAnim_->elapsed += dtSeconds;
        while (moveAnim_->step < moveAnim_->path.size()) {
            const int hex = moveAnim_->path[moveAnim_->step];
            const double seconds = moveAnim_->durations[moveAnim_->step];
            if (moveAnim_->elapsed < seconds) break;
            moveAnim_->elapsed -= seconds;
            if (input_.visibleOnWalk(moveAnim_->unitIdx, hex)) recenterCameraIfHexOutsideViewport(hex);
            ++moveAnim_->step;
        }
        if (moveAnim_->step >= moveAnim_->path.size()) {
            const bool fleeing = moveAnim_->fleeing;
            auto attack = std::move(moveAnim_->followingAttack);
            endMoveAnimation();
            if (fleeing) {
                openNextModal(ctx);
            } else if (input_.pendingBoardExit()) {
                // A held 0x67 follows the offer (onBoardExitModalDismissed), as a resolved attack does.
                attackAfterExitPrompt_ = std::move(attack);
                openBoardExitModal();
            } else if (attack) {
                presentAfterApproach(ctx, *attack);
            } else if (input_.pendingLeaderQuestion()) {
                presentLeaderQuestion(ctx);
            }
        }
        return;
    }

    // 4d0045..4d00e9 compares whole seconds with strict >, stops the timer, then
    // submits End Turn after the timed notice. Let an in-flight action finish first.
    if (turnSecondsLeft_ && *turnSecondsLeft_ <= -1 && !model_.placingCommanderOrg &&
        !(ctx.screens && ctx.screens->noticeOpen())) {
        turnSecondsLeft_.reset();
        if (aiControlsCurrentSide() && aiDriver_) {
            aiDriver_->endHalf(ctx);
        } else {
            modalQueuePurpose_ = ModalQueuePurpose::kTimeExpired;
            queueNotice(0, "Time just ran out.", "Question?", std::nullopt, 30);
            openNextModal(ctx);
        }
        return;
    }

    // The computer issues one order per frame after the preceding walk finishes. Edge scroll still
    // runs (#405): main_IdleTick (004d2e70) calls 004d2eb0 before ai_ProcessTurn on every half, and
    // 00434a80 delivers the direction by SendMessageA to the map, which a disabled window still takes.
    if (aiDriver_ && aiControlsCurrentSide()) {
        hud_.clearHover();  // a hint left from the human's half must not hide the computer's status (#405)
        aiDriver_->tick(ctx);
        edgeScroll(ctx, dtSeconds);
        return;
    }
    edgeScroll(ctx, dtSeconds);
}

void BattleScreen::edgeScroll(AppContext& ctx, double dtSeconds) {
    if (!camera_) return;
    // input_EdgeScrollTick (004d2eb0): the SAME direction space as
    // input_ScrollMapView (see handleEvent's citation above), derived here
    // straight from the shard's screen-position geometry rather than
    // re-deriving it from the key table -- an edge hit is the exact
    // outermost pixel; a mid-edge band picks the cardinal, a kCornerBand-px
    // corner band picks the diagonal.
    constexpr int kW = IndexedFramebuffer::kWidth;
    constexpr int kH = IndexedFramebuffer::kHeight;
    const bool atLeft = mouseX_ == 0, atRight = mouseX_ == kW - 1;
    const bool atTop = mouseY_ == 0, atBottom = mouseY_ == kH - 1;
    const bool midX = mouseX_ > kCornerBand && mouseX_ < kW - kCornerBand;
    const bool midY = mouseY_ > kCornerBand && mouseY_ < kH - kCornerBand;

    int dCol = 0, dRow = 0;
    if (atTop && midX) {
        dRow = -1;
    } else if (atBottom && midX) {
        dRow = 1;
    } else if (atLeft && midY) {
        dCol = -1;
    } else if (atRight && midY) {
        dCol = 1;
    } else if ((atTop && mouseX_ >= kW - kCornerBand) || (atRight && mouseY_ < kCornerBand)) {
        dCol = 1; dRow = -1;                                        // top-right corner (NE)
    } else if ((atBottom && mouseX_ >= kW - kCornerBand) || (atRight && mouseY_ >= kH - kCornerBand)) {
        dCol = 1; dRow = 1;                                         // bottom-right corner (SE)
    } else if ((atTop && mouseX_ < kCornerBand) || (atLeft && mouseY_ < kCornerBand)) {
        dCol = -1; dRow = -1;                                       // top-left corner (NW)
    } else if ((atBottom && mouseX_ < kCornerBand) || (atLeft && mouseY_ >= kH - kCornerBand)) {
        dCol = -1; dRow = 1;                                        // bottom-left corner (SW)
    }

    scrollDelay_ = std::max(0.0, scrollDelay_ - dtSeconds);
    if ((dCol || dRow) && scrollDelay_ == 0) {
        const int col = camera_->scrollCol(), row = camera_->scrollRow();
        camera_->scrollBy(dCol, dRow);
        if (ctx.prefs && (camera_->scrollCol() != col || camera_->scrollRow() != row))
            scrollDelay_ = ctx.prefs->scrollSpeed / 1000.0;
    }
}

void BattleScreen::render(AppContext& ctx, IndexedFramebuffer& fb) {
    fb.clear(0);

    if (camera_ && renderer_) {
        // 004b72f0 and the numeric report passes share the zoom-specific font.
        const FontAtlas* mapFont = camera_->halfZoom() ? &halfMap_->font : ctx.menuFont.get();
        const FontAtlas* labels = reports_.active(MapReport::Labels) ? mapFont : nullptr;
        renderer_->renderTerrain(fb, *camera_, model_, labels);
        // Stage 6 Task 8: moveRange_ (nullopt when no own-side unit is
        // selected -- BattleScreenInput::recomputeMoveRange's own citation)
        // drives the movement-range shading overlay; render() only reads the
        // cache (via input_'s own moveRangePtr(), Task 10 Step 0), never
        // recomputes it.
        // Stage 6 playtest bug 10: attackRangePtr() is the selected unit's
        // planAttack set -- MapRenderer leaves those enemy hexes unshaded so
        // attackable enemies render normally instead of greyed.
        // Stage 6 playtest bug 9: while a move animation is in flight, hand the
        // renderer the sliding unit + the hex it currently occupies so the
        // sprite steps hex-by-hex instead of teleporting to its (already-final)
        // destination. The occupied hex is originHex for the first dwell (step
        // 0 -- nothing stepped into yet), else path[step-1], the last hex
        // update()'s recenter loop stepped it into (kept in lockstep with the
        // camera-follow so sprite and camera track the same hex each frame).
        std::optional<MoveAnimSprite> animSprite;
        if (moveAnim_) {
            const MoveAnimation& ma = *moveAnim_;
            const int hex = (ma.step == 0) ? ma.originHex : ma.path[ma.step - 1];
            animSprite = MoveAnimSprite{ma.unitIdx, hex, input_.visibleOnWalk(ma.unitIdx, hex)};
            animSprite->offset = ma.offset(*camera_);
        }
        // Stage 14 T4 (P-13): input_.indirectBlindPtr() is the mark-2 subset.
        std::optional<MapReportPaint> reportPaint;
        if (reports_.hasNumbers() && mapFont)
            reportPaint.emplace(reports_, input_.ruleTables(), *mapFont, rulesDifficulty(ctx.prefs),
                                [this](int i) { return model_.state.unitVisible(i); });
        // AI orders still need the planner's range caches. Their shading would give away a hidden unit.
        const bool showRanges = model_.display.grayout && model_.state.currentSide == campaignSideFlag() &&
                                (!model_.selectedUnit || model_.state.unitVisible(*model_.selectedUnit));
        renderer_->renderUnits(fb, *camera_, model_, showRanges ? input_.moveRangePtr() : nullptr,
                               showRanges ? input_.attackRangePtr() : nullptr,
                               animSprite ? &*animSprite : nullptr, showRanges ? input_.indirectBlindPtr() : nullptr,
                               reportPaint ? &*reportPaint : nullptr);
        if (rangedShot_) drawRangedShot(fb);
    }

    // Task 11: the real HUD -- needs a live camera for the minimap's
    // viewport-rect math, so it draws only once camera_ is set (matching
    // renderer_'s own guard above; "never half-enters").
    if (camera_) {
        hud_.setButtonBar1Art(input_.buttonBar1Art());  // read at paint time, as the mode icon (#274)
        hud_.render(ctx, fb, model_, *camera_);
    }

    // Stage 6 Task 14: the menu strip (and any open dropdown) paints over the
    // top of the map/HUD, under the modals below. Needs the live font.
    if (menuBar_.barVisible() && ctx.menuFont) menuBar_.render(fb, ctx.style, *ctx.menuFont);

    // S10-5 fold: one call renders whichever of the five modal purposes is
    // open (renderOpenModal's own switch) instead of five independent
    // pointer checks -- the render()-touch-point half of the fold (Stage 10
    // Task 12c's own missed site).
    renderOpenModal(ctx, fb);

    // Stage 6 Task 13: the overlay paints its full-screen backdrop over the
    // battle (drawn last so it covers everything). ScreenManager still draws
    // its own notice box on top of this if one is open (e.g. the Armory
    // deferral notice).
    if (overlay_) overlay_->render(ctx, fb);
}

}  // namespace cwg2
