#include "shell/screens/battle_screen.h"

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <stdexcept>
#include <utility>

#include "assets/lbm.h"
#include "battle/hex_geometry.h"
#include "battle/map_report_paint.h"
#include "gamedata/aiprefs.h"
#include "gamedata/roster.h"
#include "gamedata/spread.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"
#include "gamedata/turn_schedule.h"
#include "platform/framebuffer.h"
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

// String 651 (00483e50(0x66, 3, 4, "", id 651) at 004c0849..4c086e, pins-screens.md §2.11).
constexpr const char* kCampaignSavePromptText =
    "The smoke has cleared, General.\nDo you wish to save the game\nbefore proceeding to the campaign "
    "screens\nand re-equipping your army?";

// UNPINNED: SpriteCursor (ui/cursor.h) exposes 46 raw mouse02.lbm frames with
// no semantic shape table yet (that indirection is a Task 15+ concern per the
// header's own note) — no capture or RE work has identified which raw frame
// is the "sword over the map" cursor battlefield.md describes. Frames 1/0 are
// placeholders: cursor ids 0/1 map to frame 0 (input_LoadCursors 0044f3f0), the
// hand most screens use, and frame 1 is its sabre. Each screen's real pair comes
// from its state_BuildPhaseControls (0043d060) cursor ids, as the main menu's
// 8/9 do (main_menu_screen.h).
constexpr int kPlaceholderSwordCursorFrame = 1;
constexpr int kPlaceholderHandCursorFrame = 0;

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
    if (const std::optional<int> unitIdx = unitCycle_.front()) {
        selectUnit(*unitIdx);
    } else {
        model_.selectedUnit.reset();
        input_.recomputeMoveRange();
    }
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
    if (anyModalOpen() || !modalQueue_.empty() || moveAnim_ || input_.pendingBoardExit()) return;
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
    // degrade gracefully in that case, same as the per-unit ladder does.
    pendingResupply_ = PendingResupply::kBulk;
    const auto ladder =
        aggregateResupplyLadder(model_.state, model_.state.currentSide, model_.set.map, weapons_);
    openResupplyModal(std::make_unique<ResupplyModal>(
        model_.state.supplyPool[size_t(model_.state.currentSide)],
        "Enter amount to resupply all units that did not move this turn", ladder));
}

void BattleScreen::finishEndTurn(AppContext& ctx) {
    // No order's Skip outlives its half. A guard only: settleAutoSelect already drops a Skip whose side
    // is not up, at the first idle moment of the next half.
    input_.clearPendingAutoSkip();
    // 004bf710 closes the ending side's half first: its arrivals, then the held-hex VP accrual and
    // drift (0045a8a0 at 4bf7bf, #108), both ahead of the flip and the battle-end check, so the last
    // half's accrual counts in the grade. The day test reads the ending half's schedule row.
    const int totalTurns = battleTurnCount(ctx.paths, model_.set.info);
    // The 'T' command goes through input_SubmitCommand (004c3e6c, 004d00e9 after 0044c1a0 builds tag 0x54),
    // whose entry (44bbd5..44bc04) flushes a pending undo snapshot and clears [0x4f2788]: no undo crosses
    // the half boundary, for the human as for the AI (AiTurnDriver::endHalf).
    undo_.clear();
    hud_.setUndoEnabled(false);
    // An elimination end closes no half: the delete that empties a side (0046c670 -> 46c810) sets
    // [0x4ed160] = 1 and re-enters 004bf710, and that one flag skips both the ending side's 004c0070
    // arrivals and per-unit loop (4bf72d) and the accrual 0045a8a0 (4bf7b0) (pins-vp.md §2). Port bound:
    // the port sees a combat or rally-sweep elimination here at End Turn rather than mid-half. A board
    // exit that empties its side ends the battle at the exit instead (onBoardExitModalDismissed,
    // deviations.md row 3).
    std::vector<ArrivalInfo> endingSideArrivals;
    if (!eitherSideEliminated(model_.state))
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
    input_.resetCharge(0);
    input_.resetCharge(1);
    // Stage 8 W3 -- the routed-unit rally/settle sweep (orders.md §5d,
    // combat_DrlSweepRoutedUnitsForRally 00497f60) for the NEW (incoming) side. startNextHalf runs it
    // after the flip and before 004c02d0's arrivals and resets, the original's order (#80).
    // The roll inputs are read inside the hook, after the turn++ (Stage 9 Task 11: real
    // Prefs::difficulty + turn-schedule day-phase boost, BattleScreenInput::statRollInputsForRules).
    sweepRoutNotices_.clear();
    sweepRoutFlights_.clear();
    const EndHalfResult result = TurnController::startNextHalf(
        model_.state, input_.ruleTables(), std::move(endingSideArrivals),
        [this](BattleState& state) {
            RoutedRallyResult sweep = sweepRoutedUnitsForRally(state, state.currentSide, unitTypes_, weapons_,
                                                               model_.set.map, tileInfo_, terrFx_, transFx_,
                                                               input_.statRollInputsForRules());
            sweepRoutNotices_ = std::move(sweep.routNotices);
            sweepRoutFlights_ = std::move(sweep.routFlights);
            return sweep.sideEliminated;
        });
    // The sweep's flights move now, as the port's other automatic moves do (no animation). Their camera
    // and rout voice wait behind the handover with the notices (beginHalfModalSequence, #261).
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
            MapBitsSet::load(paths, night, halfZoom), UnitChromeSet::generate(palette, halfZoom)};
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
    constexpr int kScfYearBase = 1861;  // gamedata/scenario.cpp toYear
    return EndedBattle{model_.state, rng_,
                       InterludeInputs{model_.set.info.level, model_.set.branches, model_.set.ranks,
                                       model_.set.info.lastTurn.year - kScfYearBase, endTotalTurns_},
                       {},
                       endYearIndex_};
}

void BattleScreen::openResultScreen(AppContext& ctx) {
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
    auto report = std::make_unique<ReinforcementsReport>(
        model_, unitTypes_, hud_, reinforcementOffset_,
        [this] { input_.playRow(kSoundFxButpressRow); },
        [this, returnTo] { pendingOverlay_ = returnTo; });
    report->enter(ctx);
    overlay_ = std::move(report);
}

void BattleScreen::openCasualtyReport(AppContext& ctx, OverlayTransition returnTo) {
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
    // gameplay.md §4: the tent's "objectives report" REUSES the pre-battle
    // briefing screen. It gets a COPY of the model (a read-only view) and its
    // objectives-report mode redirects done/Escape back to whichever route
    // opened it (the tent, or -- via the menu bar -- straight back to battle).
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
    // End Turn, Undo and ButtonBar1's three issue orders for the side playing the half, so a computer
    // half refuses them (Stage 7 Task 15). The Tent (panelClicksRefused) and the menu toggle (#249) are
    // gated separately below.
    const bool aiTurn = aiControlsCurrentSide();
    // TurnDisplay (004c3ca0) zone 0x367: the feedback, then the turn advance.
    if (hud_.buttonClicked(e, BattleHud::kEndTurnButtonIndex)) {
        if (model_.placingCommanderOrg) return true;
        if (!aiTurn) startButtonPress(BattleHud::kEndTurnButtonIndex, [this](AppContext& c) { endTurn(c); });
        return true;
    }
    // 004c3ca0, zone 0x37f. The display button also works while watching an AI half.
    if (hud_.buttonClicked(e, BattleHud::kZoomButtonIndex)) {
        startButtonPress(BattleHud::kZoomButtonIndex, [this](AppContext& c) { toggleZoom(c); });
        return true;
    }
    // Zone 0x380: only with an undo pending (g_UndoSnapshotPending, 4c3f72); otherwise
    // audio_PlaySfx(0x41b), which plays nothing (4c3fdd). Then it posts 0x9cc3 (004d03b0:801-829).
    if (hud_.buttonClicked(e, BattleHud::kUndoButtonIndex)) {
        if (model_.placingCommanderOrg) return true;
        if (!aiTurn && !undo_.empty())
            startButtonPress(BattleHud::kUndoButtonIndex, [this](AppContext&) { undoLastOrder(); });
        return true;
    }
    for (const int index : {BattleHud::kDigInButtonIndex, BattleHud::kRestButtonIndex,
                            BattleHud::kFormationButtonIndex}) {
        if (!hud_.buttonClicked(e, index)) continue;
        if (!aiTurn) pressButtonBar1(index);
        return true;
    }
    // ButtonBar2 (0048a110) zone 0x35a, the Command Tent: 004869b0(1) heads the window's
    // WM_LBUTTONDOWN, so a refused click is silent and unflashed (#246). panelClicksRefused() refuses
    // every AI half; the original refuses only side 1's (DEVIATION #252, deviations.md row 30). It
    // does not test g_CampaignSideFlag, unlike menu command 0x9c74. An open tent pauses the AI's tick
    // (update()'s overlay_ gate) until closed.
    if (hud_.buttonClicked(e, BattleHud::kTentButtonIndex)) {
        if (!panelClicksRefused())
            startButtonPress(BattleHud::kTentButtonIndex, [this](AppContext& c) { openCommandTent(c); });
        return true;
    }
    // Zone 0x359, the menu toggle (FUN_004d2d10): shows/hides the top menu strip. The original refuses it on
    // the computer's half (004869b0(1) heads 0048a110); the port does not yet (#249).
    if (hud_.buttonClicked(e, BattleHud::kMenuButtonIndex)) {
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
    action(ctx);
    settleAutoSelect(ctx);
    // What arrived during the flash, now (the original's queued messages). A replayed click that
    // starts another press queues the rest behind it again.
    for (const UiEvent& q : held) handleEvent(ctx, q);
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
            // spec M1: quick-save to the battle's current name; falls into
            // Save As (openSaveAs) when the battle has never been named yet.
            // Coordinator ruling: showNotice(), not rejectHint() -- the
            // latter's plumbing (hud_ map-hint text) is themed for map-click
            // ORDER rejection, not a File-menu action.
            if (anyModalOpen()) {
                if (ctx.screens) ctx.screens->showNotice(ctx, "Sir, we cannot save a game right now.");
                break;
            }
            if (currentSaveName_.empty()) {
                openSaveAs(ctx);
                break;
            }
            if (std::optional<SaveGame> sg = snapshotForSave(ctx)) {
                sg->displayName = currentSaveName_;
                if (!writeSaveFile(ctx.userSaveDir / (currentSaveName_ + ".sav"), *sg))
                    if (ctx.screens) ctx.screens->showNotice(ctx, "Could not save the game.");
            }
            break;
        case menu_cmd::kSaveAs:
            if (anyModalOpen()) {
                if (ctx.screens) ctx.screens->showNotice(ctx, "Sir, we cannot save a game right now.");
                break;
            }
            openSaveAs(ctx);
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
            // 1's computer half in single-player; the port refuses every computer half, as for ButtonBar1's
            // own clicks (deviation 30).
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
        case OverlayTransition::kClose:
            // Back to the battle: drop the overlay and restore the battle's
            // own palette (the overlay installed its backdrop's). The original
            // leaves the tent and the reports through 004ddd40, which re-enters
            // 0x3a0/0x3a1: state_ChangePhase (0043cce0) re-picks the battle
            // music there, replacing the tent's tune or Taps (#182).
            overlay_.reset();
            ctx.palette.setMaster(battlePalette_);
            ctx.style.resolve(ctx.palette.master());
            playBattleMusic(ctx, model_.night);
            return;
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
        if (!model_.state.unitVisible(a.stateIndex)) continue;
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
    modalQueue_.clear();
    modalQueuePurpose_ = ModalQueuePurpose::kHalfTransition;

    // str-656 is deliberately NEVER queued here -- see ai_turn_driver.h's
    // own "str-656" citation for the full evidence trail (an earlier fix
    // round briefly placed it here as a once-per-battle notice; that too is
    // overruled, not just the original per-AI-half placement).

    // (1) the ENDING side's own same-half retry pass -- round-3 spec
    // review: genuinely modal-worthy (rules/turn.h's own citation refutes
    // the earlier "silent by design" reading), shown FIRST since these
    // units belong to the side about to lose control.
    if (const std::string msg = buildArrivalMessage(result.endingSideArrivals); !msg.empty())
        modalQueue_.push_back(msg);

    // (2) the handover modal for the NOW-current side/turn.
    const int totalTurns = battleTurnCount(ctx.paths, model_.set.info);
    turnModalMessage_ = sideName(model_.state.currentSide) +
                        " Commander: Prepare to issue orders.\nTurn " +
                        std::to_string(model_.state.turn) + " out of " + std::to_string(totalTurns);
    // 004bf710 shows it (4bfe9c) on the human's half vs the AI and on every half in hotseat
    // (4bfd64..4bfda0); on an AI half the AI driver dismisses it unseen. When the sweep below ends the
    // battle the driver no longer runs (update's kSweepBattleEnd gate), so it is queued only where shown.
    const bool sweepEnded = result.battleEnd.over;
    if (!sweepEnded || !aiControlsCurrentSide()) modalQueue_.push_back(turnModalMessage_);

    // The new side's rally sweep (00497f60 at 4bfede) runs after the handover (4bfea1) and before (3)'s
    // arrivals (004c02d0), so its flights' camera and Rout voice (presentRoutFlights, 00497760's 004b7660 and
    // 0045c1e0) play once the handover is dismissed (#261), then its 00497760 notices show. Port bound: the
    // flights all come before the notices, not interleaved per unit (as in presentAttackResult).
    if (!sweepRoutFlights_.empty()) modalQueue_.emplace_back(std::move(sweepRoutFlights_));
    sweepRoutFlights_.clear();
    queueRoutNotices(sweepRoutNotices_);
    sweepRoutNotices_.clear();

    // #83: the sweep deleted the new side's last unit, so 004c02d0 skipped its arrivals ([0x4ed160] set) and the delete's re-entry of
    // 004bf710 ends the battle with no second handover. The state is post-flip, and post-turn++ only when
    // the new side is the first player (the 0x3a0 arm, the recorded deviation: the report then reads the
    // advanced turn). The report opens once the queue is dismissed (onTurnModalDismissed).
    if (sweepEnded) {
        runQueuedFlights();  // no handover on an AI half: the flights play now
        if (modalQueue_.empty()) {
            openEndgameReport(ctx, result.battleEnd, totalTurns);
            return;
        }
        modalQueuePurpose_ = ModalQueuePurpose::kSweepBattleEnd;
        pendingSweepBattleEnd_ = result.battleEnd;
        openNextModal();
        return;
    }

    // (3) the NEW side's own start-half arrivals.
    if (const std::string msg = buildArrivalMessage(result.arrivals); !msg.empty())
        modalQueue_.push_back(msg);

    openNextModal();
}

void BattleScreen::runQueuedFlights() {
    while (!modalQueue_.empty() && modalQueue_.front().isFlights()) {
        const std::vector<RoutFlight> flights = std::move(modalQueue_.front().flights);
        modalQueue_.pop_front();
        presentRoutFlights(flights);
    }
}

void BattleScreen::openNextModal() {
    if (modalQueue_.empty()) {
        // Every modal in this sequence has been shown and dismissed --
        // kHalfTransition resumes normal play for the (possibly new)
        // current side; kAttackResult (Stage 6 Task 10 Commit D) leaves
        // selection/camera exactly where they were.
        if (modalQueuePurpose_ == ModalQueuePurpose::kHalfTransition) {
            selectFirstPlayerUnit();
            centerCameraOnFirstPlayerUnit();
            // 0040bfa0 40c5c6: a load re-selects the saved selection after the auto-select (#103).
            if (pendingRestoredSelection_) selectUnit(*pendingRestoredSelection_);
            pendingRestoredSelection_.reset();
        }
        return;
    }
    // runQueuedFlights takes a flights entry before any box opens (its two callers); one here would open
    // an empty box.
    assert(!modalQueue_.front().isFlights());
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
    // Pass-4 item 3: the terminal modal of a kAttackResult sequence renders as
    // an aligned table. That entry is always the LAST one queued (any retreat /
    // leader-replacement modals precede it), so the queue being empty right
    // after this pop uniquely identifies it. Attach the stashed table once.
    if (modalQueuePurpose_ == ModalQueuePurpose::kAttackResult && modalQueue_.empty() && pendingAttackTable_) {
        turnModal_->setTable(std::move(*pendingAttackTable_));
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

void BattleScreen::queueRoutNotices(const std::vector<RoutNotice>& notices) {
    // Shown whatever RoutNotice::audience says: the port shows every notice, and 00483e50's audience
    // routing is #228.
    for (const RoutNotice& n : notices) {
        const char* title = routNoticeTitle(n.titleStringId);
        const char* body = routNoticeBody(n.bodyStringId);
        if (title && body) modalQueue_.push_back({body, title});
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

    // presentation.h's own "collapsed to ONE bool per side" citation: this
    // port's own leader-casualty signal worth presenting is exactly the
    // FORCED-REPLACEMENT flag the existing text modal already keys off
    // (Pass-4 item 4) -- a mere wound with no replacement is the documented
    // "no effect, no notice" band (leader_replacement.h's LeaderHealthBand
    // citation), so it queues no leaderkilled clip either.
    input.attackerLeaderKilled = result.attackerLeaderReplaced;
    input.defenderLeaderKilled = result.defenderLeaderReplaced;

    // The Rout clip is 00497760's flight clip, 00403650(unit, [0x519e70], 3) (497cdc, pins-rout-body.md §4
    // step 2): queued only on the flight exit, never on the early delete. A role whose rout did not take
    // that exit queues no Rout clip.
    const auto fled = [&](int unitIdx) {
        return std::any_of(result.routFlights.begin(), result.routFlights.end(), [&](const RoutFlight& f) {
            return f.exit == RoutExit::kFled && f.unitIdx == unitIdx;
        });
    };
    const auto clipKind = [&](CombatOutcomeKind kind, int unitIdx) {
        return kind == CombatOutcomeKind::kRout && !fled(unitIdx) ? CombatOutcomeKind::kNone : kind;
    };
    input.attackerOutcome.kind = clipKind(result.attackerOutcomeKind, result.attackerIdx);
    // The clip takes the combat's defender hex (e70) for either role (av.md:411's coda; pins-rout-body.md
    // §4 step 2), so a routed attacker's clip reads the defender's hex terrain, not its own.
    input.attackerOutcome.ownHexTerrain = terrainAt(
        model_.set.map, result.attackerOutcomeKind == CombatOutcomeKind::kRout ? result.defenderHexIdAtStart
                                                                               : result.attackerHexIdAtStart);
    // The two roles' Retreat clips are queued by different functions and read different hexes. A kRetreat
    // attacker's comes from 00498990 after the re-place: 00403650(attacker, edi, 2) at 498b38, where edi is
    // the hex 00475510 returned (498abf..498ac7) and 00497550 placed the unit on (498b19), i.e.
    // attackerRetreatHexId.
    if (result.attackerOutcomeKind == CombatOutcomeKind::kRetreat)
        input.attackerOutcome.retreatHexTerrain = terrainAt(model_.set.map, result.attackerRetreatHexId);

    // 00498be0 queues Retreat on finding a hex, even if 00497760 then deletes the unit
    // before it can queue Rout (498eb3, 498f61, 497cdc).
    input.defenderRetreatBeforeRout =
        result.defenderOutcomeKind == CombatOutcomeKind::kRout && result.defenderRetreatHexId >= 0;
    input.defenderOutcome.kind = clipKind(result.defenderOutcomeKind, result.defenderIdx);
    input.defenderOutcome.ownHexTerrain = terrainAt(model_.set.map, result.defenderHexIdAtStart);
    // A defender's comes from 00498be0 before the move: 00403650(unit, [0x519e70], 2) at 498f58..498f61, the
    // defender's own hex where it broke, not the hex the search found (#279).
    if (result.defenderOutcomeKind == CombatOutcomeKind::kRetreat)
        input.defenderOutcome.retreatHexTerrain = terrainAt(model_.set.map, result.defenderHexIdAtStart);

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

void BattleScreen::playCombatClips(AppContext& ctx, const AttackResult& result, double holdSeconds) {
    if (!ctx.playClip) return;  // headless/tests -- the seam's own null-safe contract (screen.h)
    const CombatPresentationInput input = buildCombatPresentationInput(ctx, result);
    const std::vector<PresentationStep> steps = buildCombatPresentation(input, videoTable_, variantRng_);
    const auto isClip = [](const PresentationStep& step) { return step.kind == PresentationStepKind::kClip; };
    // 00404260 enters video mode (and so stops every sound) only when clips are on; with them off the queue is
    // empty here and nothing is stopped. 00404260 enters before it tests the queue count, so with clips on an
    // empty queue would stop every sound and, never reaching video_ExitVideoMode (004040f0), leave the music
    // paused. That is unreachable with the shipped VIDEO.TXT and WEAPON.TXT (presentation_test.cpp's corpus
    // case): every wrapper's unconditional lookups hit, and no HQ weapon has a Range above 0.
    if (std::none_of(steps.begin(), steps.end(), isClip)) return;
    // What the original sounds before the wrapper tail plays the queue (presentAttackResult's holdSeconds: the
    // snapped walks' Rout voices, 00490430's fire and impact, an approach walk) gets that long first.
    // Port bound: the frame on screen during the hold is the last one drawn.
    if (holdSeconds > 0 && ctx.holdAudio) ctx.holdAudio(holdSeconds);
    // video_EnterVideoMode (00403aa0) 403d37: audio_StopSfxAll as the clip queue starts. Whatever is left of
    // the Attack voice (finalizeAttack) is cut here and does not resume after the clips (004040f0 resumes
    // only the music).
    if (ctx.sfx) ctx.sfx->stopAll();
    for (const PresentationStep& step : steps)
        if (isClip(step)) ctx.playClip(step.clipFilename);
}

void BattleScreen::presentAttackResult(AppContext& ctx, const AttackResult& result) {
    modalQueue_.clear();
    pendingAttackTable_.reset();  // stale-table hardening: the !ok path never sets it below
    modalQueuePurpose_ = ModalQueuePurpose::kAttackResult;

    if (!result.ok) {
        // gameplay.md §2: the rejection modal (attackRefusalModalText). No
        // refusal writes the hint strip (presentRefusalCue): 00490330's message
        // arms call 004b55a0, a dialog only, no sound, no message-bar write.
        // No clip queue for a rejected attack (av.md: clips only ever queue
        // inside an ACTIVE attack resolution, g_AttackInProgress's own gate
        // -- an illegal/rejected attack never reaches the do_the_combat
        // wrappers at all).
        //
        // Codes without a modal (0xb, 0xc, -1 No_sir only; 10
        // silent) open nothing, which also keeps the AI driver from pausing on
        // a rejection it can route around.
        //
        // Wave 8 Task R fix: also gated on the acting side being HUMAN
        // (aiControlsCurrentSide()'s own established fresh-per-frame
        // pattern -- read model_.state.aiControlled[currentSide] every call, not a
        // cached flag). An AI-issued rejection was surfacing this SAME modal
        // to the human mid-enemy-turn ("Sir, there is no chance of
        // attacking..." repeatedly) -- the owner's playtest report. Unlike
        // the genuine attack-RESULT modals (retreat/leader-death/casualty
        // table), which this port deliberately keeps blocking even during
        // the AI's own half (this file's own "MODALS (FIX ROUND)" citation
        // on ai_turn_driver.h), a REJECTION never reached the original's own
        // human dialog either way -- FUN_00483e50's own auto-answer branch
        // covers it (ai_turn_driver.h's own citation) -- so this one modal
        // stays a complete no-op for the AI, not merely deferred.
        // The modal half of the ONE 00490330 table (rules/presentation.h);
        // the sound half already ran in BattleScreenInput::presentRefusalCue.
        if (!aiControlsCurrentSide()) {
            if (const auto text = attackRefusalModalText(result.refusal, result.reason)) {
                modalQueue_.push_back(*text);
                openNextModal();
            }
        }
        return;
    }

    // Stage 8 W1-C: logged here -- the ONE choke point every resolved attack
    // (a real click, devIssueAttack, AiTurnDriver's own devIssueAttack calls,
    // and the resumed stack-choice-modal path below) funnels through, per
    // this screen's own module-level citation on why the move funnel differs.
    if (combatLog_) {
        // Stage 8 W2-C: stat9 read HERE, after resolveAttack has already
        // applied this attack's casualties/morale -- the POST-attack value
        // (combat_log.h's own combatLogStat9For citation), not a pre-attack
        // snapshot.
        combatLog_->logAttack(model_.state.turn, model_.state.currentSide,
                              combatLogUnitLabel(model_, result.attackerIdx),
                              combatLogUnitLabel(model_, result.defenderIdx), result,
                              combatLogStat9For(model_, result.attackerIdx),
                              combatLogStat9For(model_, result.defenderIdx));
    }

    // Stage 7 Task 9: combat SMK clips play HERE -- sound already fired in
    // finalizeAttack (battle_screen_input.cpp, BEFORE this call), and this
    // runs before any modal is queued below (av.md's own sound-then-clips-
    // then-modal ordering, av.md's video-mode contract).
    // 00498be0's retreat moves and 00497760's flights run inside the wrappers, before 0048e740/the wrapper
    // tail plays the queued clips. A retreat move is 0045c1e0 with fleeing_unit 1 (44d785): the Rout voice
    // (45c3e0..45c3f3) when the unit is visible (004b79b0) and its
    // path has more than one entry (45c37f: a move to another hex). 0044d710 has no centre before the walk.
    // Port bound: across several defender slots the moves come before the flights, not interleaved per slot.
    double holdSeconds = 0;
    for (const RetreatMove& move : result.retreatMoves) {
        const int from = move.unitIdx == result.attackerIdx ? result.attackerHexIdAtStart
                                                            : result.defenderHexIdAtStart;
        holdSeconds = std::max(holdSeconds, presentFleeWalk(move.unitIdx, from, move.hexes));
    }
    holdSeconds = std::max(holdSeconds, presentRoutFlights(result.routFlights));
    // 00416c10 sends every attack with weapon Range > 1 (416c48..416c52) through 00490430, whose accepted
    // arm (code 0, 490875) plays the Attack voice (4909b5), waits 00485680(300) (490a24), plays the shell
    // impact (490b84) and waits 300 again (490bc1), before 0048e740's tail reaches 00404260. A Yes to the
    // counter-battery question 0x6b ([0x4f9ee4], 490e4d) adds a second pair (490f9b..4911c7); the port asks no
    // such question (#11), so it holds for the one pair. Port bounds: the impact voice starts with the Attack
    // voice (finalizeAttack), not 300 ms after it, and the shell sprite is not drawn.
    if (result.dispatch == CombatDispatch::kRangedMutual) holdSeconds = std::max(holdSeconds, kRangedFireSeconds);
    // An approach walk still in flight (#299: the port animates it after the attack): the original walks it,
    // Movement voice and all, before the attack, so its remaining bound joins the hold.
    if (moveAnim_) holdSeconds = std::max(holdSeconds, moveAnim_->remainingSeconds());
    playCombatClips(ctx, result, holdSeconds);
    // P-4: zero defenders (an indirect shot's empty final hex) -- 0048e740:95's
    // Attacker-fires clip only; 00462190/0048f7a0 (Morale/VPs, after-combat
    // report) both need a defender, so nothing is queued.
    if (zeroDefenderShot(result)) return;

    // Retreat notices BEFORE the result modal (gameplay.md §2), in the original's
    // order: the defenders' (00498be0: string 28, or the trapped 31/33) and their
    // 00497760 notices, then 00498990's for the attacker: the withdrawal (498b21..
    // 498b53, string 29, only when its slot outcome is still 1 = kind kRetreat),
    // or for outcome 2 its 00497760 notice instead (AttackResult::routNotices).
    if (result.defenderRetreated) modalQueue_.push_back(kDefenderRetreatedText);

    // The trapped-destroy NOTICE: `combat_DrlResolveRetreatOrDestroy` (`00498be0`)
    // on its "no legal retreat hex" branch always shows a modal, picking the
    // text by an adjacency test on the attacker/defender hexes (`FUN_004748a0`):
    // adjacent -> string 31, otherwise string 33. Not gated on an AI half
    // (attack-result modals stay visible). Gated on `defenderTrappedDestroyed`,
    // not on `kSurrenderDestroy`: that kind also covers a unit zeroed by
    // casualties alone (`00462a60`, no modal).
    if (result.defenderTrappedDestroyed) {
        const bool adjacentAttack = hexDistance(result.attackerHexIdAtStart, result.defenderHexIdAtStart) == 1;
        modalQueue_.push_back(adjacentAttack ? kTrappedSurrenderedText : kTrappedDesertedText);
    }

    // 00497760's notices (Stage 44), in call order: the wrappers run it per routed defender slot, after that
    // slot's 00498be0 (BODY §7), and every wrapper runs 00498990 after its whole defender loop (48b6cb,
    // 48c2cf, 48d063, 48dc76, 48e54c, 48f4bd), where a routed attacker's (498bc6) comes last. The
    // withdrawal (29, attacker outcome 1) never shares an attack with the attacker's 00497760 (outcome 2),
    // so it follows them all. Port bound: AttackResult keeps 00498be0's notices as flags, so across several
    // defender slots they all come first rather than interleaved per slot.
    queueRoutNotices(result.routNotices);
    if (result.attackerOutcomeKind == CombatOutcomeKind::kRetreat) modalQueue_.push_back(kAttackersWithdrewText);

    // Pass-4 item 4: the leader mortal-wound + replacement modal. gameplay.md §2
    // pins it appearing DURING the battle-animation phase -- i.e. AFTER the
    // retreat notice (which precedes the animations) and BEFORE the result modal
    // (which follows). Verbatim strings are string_1 entries 14 (defender) and
    // 15 (attacker); the two physical lines are joined with a space (NoticeBox
    // word-wraps the body anyway). The forward round resolves before return
    // fire, so a defender-leader replacement is queued before an attacker one.
    // Keyed on REPLACEMENT (not a mere wound): a wound landing in the 61-99
    // "no effect, no notice" band leaves both flags false (combat.md leader
    // section). Animation/sound playback itself is Stage-7 deferred (see
    // combat.md); this modal is the pinned textual half.
    if (result.defenderLeaderReplaced)
        modalQueue_.push_back(
            "The defending general received mortal wound, and has been replaced by his second-in-command.");
    if (result.attackerLeaderReplaced)
        modalQueue_.push_back("The attacking general fell to a lucky shot, and was replaced by his aide.");

    // 0048f7a0 gates only this table. The other notices still run.
    const auto report = ctx.prefs ? ctx.prefs->combatReport : CombatReport::Always;
    if (report == CombatReport::Always || (report == CombatReport::OnlyAttack && !aiControlsCurrentSide()) ||
        (report == CombatReport::OnlyDefend && aiControlsCurrentSide())) {
        pendingAttackTable_ = buildAttackResultModal(result);
        modalQueue_.push_back(formatAttackResultModal(result));
    }
    openNextModal();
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

double BattleScreen::presentRoutFlights(const std::vector<RoutFlight>& flights) {
    double longest = 0;
    for (const RoutFlight& f : flights) {
        // The early delete and the no-path removal have no camera or voice of their own (pins-rout-body.md
        // §5); only the flight does.
        if (f.exit != RoutExit::kFled || !model_.state.unitVisible(f.unitIdx)) continue;
        // 004b7660(-1, unit) centres on the unit's hex before the walk (pins-rout-body.md §4 step 4).
        centerCameraOnHex(f.fromHexId);
        // 497d45..497d68: the executor runs only for a stop hex that is neither 99999 nor the unit's own.
        if (f.stopHexId == kNoFleeTarget || f.stopHexId == f.fromHexId) continue;
        longest = std::max(longest, presentFleeWalk(f.unitIdx, f.fromHexId, f.hexes));
    }
    return longest;
}

double BattleScreen::presentFleeWalk(int unitIdx, int from, const std::vector<int>& hexes) {
    // 0045c1e0 45c3e0..45c3f3: action 2 (Rout) for fleeing_unit = 1, before the step loop, when the unit is
    // visible (004b79b0). It loops until 45cb64 ends it with the
    // walk, which the port bounds at the stepped hexes (startWalkVoice).
    // Port bound: every snapped walk of one batch starts in the same frame, and playLooped's stop-first
    // (004af510 → 004af5f0) ends an earlier walk's voice of the same file. The original's walks are
    // sequential, each ended at 45cb64 before the next starts. So a routed defender's retreat voice is cut
    // by its own flight's, and in a sweep only the last same-file flight's bound is heard (#296).
    if (!model_.state.unitVisible(unitIdx)) return 0;
    double duration = 0;
    for (int to : hexes) {
        duration += input_.stepSeconds(from, to);
        from = to;
    }
    input_.startWalkVoice(unitIdx, SoundFxAction::kRout, duration);
    // Each step that leaves the viewport re-centres on its hex before the unit steps in (45c68b / 45c829:
    // 00451d30 and the 004b79b0 fog test; no fleeing or retreat-mode gate, #260). The port snaps the walk
    // rather than animating it, so the re-centres run back to back.
    for (const int hexId : hexes) recenterCameraIfHexOutsideViewport(hexId);
    return duration;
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
    resupplyModal_->setPressSound([this]() { input_.playRow(kSoundFxButpressRow); });
    openModal_ = ModalKind::kResupply;
}

void BattleScreen::openConfirmModal(ModalKind kind, std::unique_ptr<ConfirmModal> modal) {
    confirmModal_ = std::move(modal);
    confirmModal_->setStyle(&turnModalStyle_, turnModalStyle_.bodyTextInk());
    openModal_ = kind;
}

void BattleScreen::closeModal() {
    switch (openModal_) {
        case ModalKind::kTurn: turnModal_.reset(); break;
        case ModalKind::kResupply: resupplyModal_.reset(); break;
        case ModalKind::kConfirm:
        case ModalKind::kStackChoice:
        case ModalKind::kRally:
        case ModalKind::kCharge:
        case ModalKind::kIndirectFire:
        case ModalKind::kFlankWarning:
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
        case ModalKind::kResupply:
            if (resupplyModal_) resupplyModal_->render(ctx, fb);
            break;
        case ModalKind::kConfirm:
        case ModalKind::kStackChoice:
        case ModalKind::kRally:
        case ModalKind::kCharge:
        case ModalKind::kIndirectFire:
        case ModalKind::kFlankWarning:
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
    runQueuedFlights();  // the handover's dismissal plays the sweep's flights (#261)
    if (modalQueuePurpose_ == ModalQueuePurpose::kOrderNotice) {
        modalQueuePurpose_ = ModalQueuePurpose::kAttackResult;
        dispatchAttackOutcome(ctx, input_.resolvePendingOrderNotice());  // the attack runs now
        return;
    }
    if (modalQueuePurpose_ == ModalQueuePurpose::kSweepBattleEnd && modalQueue_.empty()) {
        modalQueuePurpose_ = ModalQueuePurpose::kHalfTransition;
        const BattleEndResult end = *pendingSweepBattleEnd_;
        pendingSweepBattleEnd_.reset();
        openEndgameReport(ctx, end, battleTurnCount(ctx.paths, model_.set.info));
        return;
    }
    openNextModal();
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
    // Stage 11 Task 5: resolvePendingStackChoiceAttack replays through
    // issueAttackOrderWithChoice, which can ITSELF now stash a pending Charge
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
    // ai_DrlIsUnitSelectable 00475930: the current player's unit, on the board (placementGate == 0: every
    // state.units record is), that 0044a670 says can still act.
    if (unitIdx < 0 || size_t(unitIdx) >= model_.state.units.size()) return false;
    return model_.state.units[size_t(unitIdx)].side == model_.state.currentSide &&
           unitCanStillAct(model_.state, unitIdx, input_.ruleTables());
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
        // Stage 8 W3 fix round (quality review CRITICAL catch): this used to
        // call endTurnBulkResupply directly, bypassing devApplyBulkResupply's
        // own idle-unit auto-rest sweep (sweepIdleUnitsForAutoRest) -- only
        // the AI path (which DOES go through devApplyBulkResupply,
        // ai_turn_driver.cpp's own citation) got the sweep; a HUMAN end-turn
        // never did. Routing through the same dev seam both collapses the
        // duplicated endTurnBulkResupply call pair into one and closes that
        // hole -- human and AI end-turns now share identical bulk-resupply +
        // idle-rest-sweep behavior.
        devApplyBulkResupply(ctx, tier);
        finishEndTurn(ctx);
    }
    // Escape-cancelled: no order applied (rest, dig in) / no turn advance (bulk). The original's ladder
    // (004bc930) has no cancel; the port's Escape is its own.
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
        openUnitResupplyModal(order);
    else
        applyResupplyOrder(ctx, order, SupplyTier::kNo);
}

void BattleScreen::applyResupplyOrder(AppContext& ctx, PendingResupply order, SupplyTier tier) {
    if (order == PendingResupply::kDigIn) {
        input_.issueDigIn(tier);
        return;
    }
    if (!model_.selectedUnit) return;
    if (const OrderResult r = input_.issueRest(tier, ctx.holdAudio); !r.ok) input_.rejectHint(r.reason, "");
}

void BattleScreen::openUnitResupplyModal(PendingResupply order) {
    const std::optional<BattleScreenInput::RestModalRequest> req = input_.prepareRestModal();
    if (!req) return;

    pendingResupply_ = order;
    openResupplyModal(
        std::make_unique<ResupplyModal>(req->poolAvailable, "Enter amount to resupply:", req->ladder));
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
    if (input_.pendingFlankConfirm()) {
        openFlankWarningModal();
    } else if (input_.pendingIndirectFire()) {
        openIndirectFireModal();
    } else if (input_.pendingStackChoiceAttack()) {
        openStackChoiceModal();
    } else if (input_.pendingChargeAttack()) {
        openChargeModal();
    } else if (input_.pendingOrderNotice()) {
        openOrderNotice();
    } else if (result) {
        presentAttackResult(ctx, *result);
    }
}

void BattleScreen::openOrderNotice() {
    const auto& pending = input_.pendingOrderNotice();
    if (!pending) return;
    modalQueue_.clear();
    pendingAttackTable_.reset();
    modalQueuePurpose_ = ModalQueuePurpose::kOrderNotice;
    auto box = std::make_unique<NoticeBox>(ladderNoticeBody(pending->notice.bodyId));
    box->setTitle(ladderNoticeTitle(pending->notice.titleId));  // 382 "NOTICE" / 385 "SURPRISE ATTACK !!!"
    openTurnModal(std::move(box));
}

void BattleScreen::openFlankWarningModal() {
    if (!input_.pendingFlankConfirm()) return;
    openConfirmModal(ModalKind::kFlankWarning, std::make_unique<ConfirmModal>(kFlankWarningText));
}

OrderResult BattleScreen::devIssueMove(int toCol, int toRow) {
    const OrderResult result = input_.issueMoveOrder(toCol * 100 + toRow);
    if (input_.pendingBoardExit()) openBoardExitModal();
    return result;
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
    endMoveAnimation();  // its unit has left the board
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
    unitCycle_.reset();  // a load or a new battle rebuilds the queue (40c4dd)
    input_.clearPendingAutoSkip();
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

        // Task 11: BattleHud's own SCRNPART.LBM load is best-effort (a flat-
        // fill fallback, never a blocked screen -- see battle_hud.h).
        // Round-3: also loads the leader-portrait and terrain-thumbnail
        // sheets (both day and night; the paint picks, #134).
        hud_.load(ctx.paths);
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


    // Cursor split (battlefield.md "Scrolling & cursor"): sword over the map,
    // hand over the bottom bar. BattleHud::bottomBarRect() now has the real
    // hit-test rect (Task 11), but wiring the hover-based split itself is
    // still not done here -- this just sets the screen's default shape (see
    // kPlaceholderSwordCursorFrame above for why the literal frame index is a
    // placeholder). Left for a follow-up polish pass.
    if (ctx.cursor) ctx.cursor->setShape(kPlaceholderSwordCursorFrame);
}

void BattleScreen::handleEvent(AppContext& ctx, const UiEvent& e) {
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
    // The ladder's OK flash (#280) holds everything, the menu bar included (routeEvent consults the bar
    // before the ladder): the modal queues it for after the confirm.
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

    // S10-5 fold: ONE switch replaces four of the five per-modal `if` blocks
    // this used to be (turnModal_/confirmModal_/stackChoiceModal_/
    // rallyModal_) -- each "swallows every event while open" contract is now
    // a case dispatching to its own named onXDismissed handler (bodies
    // unchanged, see their own definitions for the full per-modal citations).
    // kResupply is deliberately EXCLUDED here and handled separately below,
    // AFTER the menu bar -- anyModalOpen()'s own citation explains why:
    // resupplyModal_ alone does NOT structurally block a menu-bar click from
    // reaching dispatchMenuCommand (unlike the four below, all of which
    // return before the menu bar is ever consulted); this fold preserves
    // that load-bearing ordering verbatim rather than folding it away.
    switch (openModal_) {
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
        case ModalKind::kIndirectFire:
            confirmModal_->handleEvent(ctx, e);
            if (confirmModal_->dismissed()) onIndirectFireModalDismissed(ctx);
            return;
        case ModalKind::kFlankWarning:
            confirmModal_->handleEvent(ctx, e);
            if (confirmModal_->dismissed()) onFlankWarningModalDismissed(ctx);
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
        case ModalKind::kNone:
            break;  // kResupply: handled below, after the menu bar; kNone: nothing open
    }

    // Stage 6 Task 14: the menu bar (when visible) sees events before the map.
    // It consumes bar/dropdown clicks and, while a dropdown is open, a
    // click-away that closes it; a wired item's command comes back via
    // consumeCommand() to dispatch here with the AppContext in hand. Events
    // that miss the bar entirely (bar visible, nothing open) fall through so
    // the map/HUD still handle them (e.g. the menu-toggle button below).
    if (menuBar_.barVisible()) {
        const bool consumed = menuBar_.handleEvent(e);
        if (const std::optional<int> cmd = menuBar_.consumeCommand()) dispatchMenuCommand(ctx, *cmd);
        if (consumed) return;
    }

    // Stage 6 Task 8.5: the supply-ladder modal (rest order or end-turn
    // bulk pass, pendingResupply_ says which) -- same "swallows every event
    // while open" contract as the switch above, but checked AFTER the menu
    // bar (anyModalOpen()'s own citation on why this one case is load-bearing).
    if (openModal_ == ModalKind::kResupply) {
        resupplyModal_->handleEvent(ctx, e);
        if (resupplyModal_->dismissed()) onResupplyModalDismissed(ctx);
        return;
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
    // refusal's sfx 0x41b is outside the SOUNDFX table (av.md). Hover, right
    // clicks, the minimap and the button bars are other messages or other
    // windows and pass here; the button bars carry their own gates below.
    if (e.type == UiEvent::MouseDown && !e.rightButton && panelClicksRefused() && hud_.panelWindowAt(e.x, e.y))
        return;
    // Task 11: minimap drag/click-recenter and button hover all need a live
    // camera (viewport-rect math, click-to-recenter) -- forwarded before the
    // MouseMove early-return below so hud_ sees every mouse event this
    // screen does. Its bool return says whether (x,y) fell on HUD chrome
    // (bottom bar or the live minimap rect) -- Task 12's own map right-click/
    // hover-hint logic below must not fire there (see battle_hud.h).
    bool hudConsumed = false;
    if (camera_ && (e.type == UiEvent::MouseMove || e.type == UiEvent::MouseDown ||
                    e.type == UiEvent::MouseUp)) {
        hudConsumed = hud_.handleEvent(e, *camera_);
    }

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
            const std::optional<AttackResult> atk = input_.handleMapLeftClick(e.x, e.y);
            if (input_.pendingBoardExit()) {  // a move, never an attack, stashed it (#76)
                openBoardExitModal();
                return;
            }
            // Wave 5 Task M: a triggering click against a HUMAN attacker
            // stashes a pending combat-choice attack instead of resolving --
            // openStackChoiceModal() (below) owns opening the right modal;
            // this click is done either way, no presentAttackResult (the
            // "result" it got back is a synthetic ok=false placeholder, not
            // a real rejection). A Charge needing confirm and a flank WARNING
            // stash the same way (pendingChargeAttack(), pendingFlankConfirm());
            // a refused Charge is an ordinary rejection carrying its code.
            dispatchAttackOutcome(ctx, atk);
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
    if (commanderHoldMs_ > 0) {
        commanderHoldMs_ -= dtSeconds * 1000;
        if (commanderHoldMs_ <= 0) {
            model_.placingCommanderOrg.reset();
            for (const auto& event : std::exchange(commanderHeldInput_, {})) handleEvent(ctx, event);
        }
        return;
    }
    // Stage 7 Task 15 fix round (owner playtest bug: the AI seat never
    // engaged through the REAL menu flow): the kTurn purpose alone must NOT
    // gate the AI branch below. beginHalfModalSequence() unconditionally
    // opens the incoming-side handover modal as kTurn -- including for an
    // AI-controlled incoming side, where it is supposed to be dismissed
    // SILENTLY by the driver itself (planHalf()'s own
    // dismissIncomingHandoverModal(), ai_turn_driver.h's "MODALS (FIX
    // ROUND)" citation). That dismissal can only run from INSIDE tick(),
    // which is only reached past this gate -- so gating the AI branch on
    // kTurn made tick() unreachable while the ONE modal it exists to clear
    // was open: a genuine chicken-and-egg deadlock, not merely a pacing
    // quirk. In real interactive play nothing else ever calls handleEvent()
    // to break it, so the handover modal sat there exactly like an ordinary
    // hotseat prompt; a human clicking it through (as muscle memory from
    // every prior human-vs-human turn) then landed on a freshly
    // auto-selected enemy unit with no guard stopping them from driving it
    // themselves (see aiControlsCurrentSide()'s own citation on the sibling
    // fix) -- exactly the reported "I'm still controlling the union". The
    // other four purposes (kResupply/kConfirm/kStackChoice/kRally) stay
    // absolute: tick() has no logic to wait on any of those, so a human
    // opening one of them still genuinely pauses the AI, same as before.
    // kStackChoice (Wave 5 Task M) and kRally (Stage 10 Task 12) never open
    // for an AI-controlled side to begin with
    // (resolveOrDeferStackChoice's/handleManualRallyClick's own !aiTurn
    // gate), but listed here anyway (via the `else` branch) for the same
    // "swallows every event" contract every other modal in this list gets.
    // S10-5 fold: this used to be a 5-member OR-chain plus a special case
    // for turnModal_; now it's one openModal_ read.
    // Stage 42: an open overlay gets the tick (the Armory's stepper repeat and press flash, AS §6.4; the
    // other overlays' update is a no-op), and a transition its update requested applies here.
    if (overlay_) {
        overlay_->update(ctx, dtSeconds);
        applyOverlayTransition(ctx);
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
    if (openModal_ == ModalKind::kTurn) {
        // A sweep-end queue (the ending side's arrivals, the sweep's notices; #83, #236) opens the endgame
        // report when dismissed, so the AI driver must not answer it as a handover and go on to plan a
        // half of an ended battle.
        if (!aiControlsCurrentSide() || modalQueuePurpose_ == ModalQueuePurpose::kSweepBattleEnd) return;
    } else if (openModal_ != ModalKind::kNone && !(openModal_ == ModalKind::kBoardExit && moveAnim_)) {
        // The board-exit modal opens with the move (the original asks after the last step's relocation)
        // and lets the walk finish under it; opening it at the walk's end instead is QUALITY-LEDGER S38-6.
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
        if (moveAnim_->step >= moveAnim_->path.size()) endMoveAnimation();
        return;
    }

    // Stage 7 Task 15: drive the AI, one order per frame, whenever the
    // CURRENT side is AI-controlled -- checked here (not cached) so this is
    // the exact per-frame equivalent of ai.md's per-half g_AiAutoPlay
    // recompute (aiControlled()'s own citation on the equivalence). Placed
    // AFTER the moveAnim_ guard above (which already returned if one is in
    // flight) so an AI-issued move's own camera/sprite animation plays out
    // fully, at the same pace a human's move would, before the NEXT tick()
    // dispatches another order -- this is what makes the AI's half "play
    // out visibly" (ai_turn_driver.h's own framing) rather than resolving
    // instantly. tick() itself further pauses on any open attack-result
    // modal (its own citation), so a human watching a vs-AI battle sees
    // exactly the same pacing an AI-vs-AI or human half would show. This is
    // ALSO the call that, on the first tick() of a fresh AI half, silently
    // clears whatever handover modal the relaxed gate above just let through
    // (planHalf()'s dismissIncomingHandoverModal) -- the fix that breaks the
    // deadlock this function's own top-of-function citation describes.
    if (aiDriver_ && aiControlsCurrentSide()) {
        aiDriver_->tick(ctx);
        return;
    }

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
            if (ma.step < ma.path.size()) {
                const int to = ma.path[ma.step];
                const auto a = hexToScreen(*camera_, hex / 100, hex % 100);
                const auto b = hexToScreen(*camera_, to / 100, to % 100);
                const double progress = std::min(1.0, ma.elapsed / ma.durations[ma.step]);
                animSprite->offset = {int((b.x - a.x) * progress), int((b.y - a.y) * progress)};
            }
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
