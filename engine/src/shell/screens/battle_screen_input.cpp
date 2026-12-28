#include "shell/screens/battle_screen_input.h"

#include <algorithm>
#include <numeric>
#include <utility>

#include "rules/morale_history.h"
#include "rules/presentation.h"  // kBatteryCannotMoveText
#include "rules/battle_state.h"
#include "rules/combat_eligibility.h"
#include "rules/retreat.h"  // admitsAt (004dca30)
#include "rules/rout_flight.h"
#include "rules/spotting.h"
#include "rules/los.h"  // attackRangeMark -- the mark-2 (indirect no-LOS) overlay set
#include "shell/combat_log.h"
#include "shell/sfx_player.h"

namespace cwg2 {

std::optional<std::string> BattleScreenInput::voiceForUnit(int unitIdx, SoundFxAction action) const {
    const BattleUnit& unit = model_.state.units[size_t(unitIdx)];
    const int unitTypeId = unitTypeIdOf(unit, model_.set.roster);
    return soundFx_.selectVoice(unitTypeId, unit.formation, action);
}

void BattleScreenInput::playUnitVoice(int unitIdx, SoundFxAction action) {
    ++unitVoicePlays_[int(action)];
    if (!sfx_) return;
    if (const auto wav = voiceForUnit(unitIdx, action)) sfx_->play(*wav);
}

namespace {
ScreenXY stepDelta(const Camera& camera, int from, int to) {
    const auto a = hexToScreen(camera, from / 100, from % 100);
    const auto b = hexToScreen(camera, to / 100, to % 100);
    return {b.x - a.x, b.y - a.y};
}

// 004c5ce0 counts the origin and samples every four pixels through the endpoint.
int stepPoints(ScreenXY d) { return (std::max(std::abs(d.x), std::abs(d.y)) + 7) / 4; }
}  // namespace

double BattleScreenInput::stepSeconds(int from, int to) const {
    if (!prefs_ || !prefs_->moveSpeed || !camera_) return kMoveStepSeconds;
    return kMoveStepSeconds + stepPoints(stepDelta(*camera_, from, to)) * prefs_->moveSpeed / 1000.0;
}

ScreenXY MoveAnimation::offset(const Camera& camera) const {
    if (step >= path.size()) return {};
    const auto d = stepDelta(camera, step == 0 ? originHex : path[step - 1], path[step]);
    const int points = stepPoints(d);
    const int frame = std::min(points - 1, int(points * elapsed / durations[step]));
    // Neighbours are either on the same column or one column over. On the latter,
    // 4c5d97..4c5dad advances y only when accumulated |dy| strictly exceeds |dx|.
    const int ySteps = d.x == 0 ? frame : (frame * std::abs(d.y) - 1) / std::abs(d.x);
    return {d.x == 0 ? 0 : (d.x > 0 ? 4 : -4) * frame, (d.y > 0 ? 4 : -4) * ySteps};
}

double MoveAnimation::remainingSeconds() const {
    return std::accumulate(durations.begin() + step, durations.end(), 0.0) - elapsed;
}

std::optional<std::string> BattleScreenInput::startWalkVoice(int unitIdx, SoundFxAction action, double seconds) {
    const std::optional<std::string> wav = voiceForUnit(unitIdx, action);
    // No step taken: 45c3f3's voice would end on the same step at 45cb64 (which runs on every exit, the
    // no-path arm included), so only the stop is presented.
    if (seconds <= 0) {
        stopWalkVoice(wav);
        return std::nullopt;
    }
    ++unitVoicePlays_[int(action)];
    if (!wav) return wav;
    lastWalkVoice_ = std::pair{*wav, seconds};
    if (sfx_) sfx_->playLooped(*wav, seconds);
    return wav;
}

void BattleScreenInput::stopWalkVoice(const std::optional<std::string>& wav) {
    if (!wav) return;
    ++walkVoiceStops_;
    if (sfx_) sfx_->stop(*wav);
}

void BattleScreenInput::playRow(size_t rowIndex) {
    ++rowPlays_[rowIndex];
    if (!sfx_) return;
    if (const std::string* wav = soundFx_.rowFilename(rowIndex)) sfx_->play(*wav);
}

void BattleScreenInput::rejectHint(const std::string& reason, const std::string& fallback) {
    // A complete no-op while the acting side is AI-controlled (Q12; currentSide is
    // read fresh every call). The move rejections and an unaffordable Rest tier funnel
    // here. The Dig In / Formation / Rest
    // pre-check refusals are silent (#272); attack rejections go through
    // presentRefusalCue, which carries the same gate.
    if (model_.state.aiControlled[size_t(model_.state.currentSide)]) return;
    hud_.setMapHint(reason.empty() ? fallback : reason);
    playRow(kSoundFxNoSirRow);
}

void BattleScreenInput::handleMapRightClick(int x, int y) {
    if (!camera_) return;
    const std::optional<HexRef> hex = pixelToHex(*camera_, x, y);
    // A negative col/row is one of pixelToHex's virtual edge-softening cells
    // (hex_geometry.h) -- "no real hex", never selectable.
    if (!hex || hex->col < 0 || hex->row < 0) return;

    const std::vector<int>& occupants = model_.state.unitsAt(hex->col * 100 + hex->row);
    if (occupants.empty() || !model_.state.unitVisible(occupants.front())) return;  // 00417010

    // Repeat right-click on a stack cycles to the occupant AFTER the current
    // selection (wrapping); any other click (nothing selected yet, or the
    // current selection isn't one of this hex's occupants) selects the
    // hex's first occupant.
    size_t nextIdx = 0;
    if (model_.selectedUnit) {
        const auto it = std::find(occupants.begin(), occupants.end(), *model_.selectedUnit);
        if (it != occupants.end())
            nextIdx = (static_cast<size_t>(it - occupants.begin()) + 1) % occupants.size();
    }
    if (!model_.state.unitVisible(occupants[nextIdx])) return;
    model_.selectedUnit = occupants[nextIdx];
    noteSelection(model_.state.units[size_t(*model_.selectedUnit)].side, *model_.selectedUnit);
    recomputeMoveRange();  // Stage 6 Task 8: new selection -> new shading
}

void BattleScreenInput::recomputeMoveRange() {
    if (model_.selectedUnit &&
        model_.state.units[size_t(*model_.selectedUnit)].side == model_.state.currentSide) {
        const int selIdx = *model_.selectedUnit;
        moveRange_ = legalMoves(model_.state, selIdx, unitTypes_, model_.set.map, tileInfo_, terrFx_,
                                transFx_);
        // Ordinary feasibility is shared with both human and AI execution.
        // Charge affordability and consent intentionally do not affect shading.
        // Line of Fire (00433150) feeds the same planner-accepted set; an
        // accepted target an indirect weapon cannot see is mark 2 (P-13).
        const BattleUnit& sel = model_.state.units[size_t(selIdx)];
        const bool indirect = weaponIsIndirect(sel, weapons_);
        const int range = weaponIntCol(sel, weapons_, "Range", 0);
        const AttackEligibilityOptions eligibility = eligibilityOptionsForRules();
        const bool lineOfFire = eligibility.lineOfFire;
        std::unordered_set<int> atk;
        std::unordered_set<int> blind;
        for (const BattleUnit& u : model_.state.units) {
            if (u.side == model_.state.currentSide || u.men <= 0 || atk.count(u.hexId) ||
                !model_.state.unitVisible(u)) continue;
            if (!planAttack(model_.state, selIdx, u.hexId, unitTypes_, weapons_, model_.set.map,
                            tileInfo_, terrFx_, transFx_, eligibility).result.ok)
                continue;
            atk.insert(u.hexId);
            if (attackRangeMark(sel.hexId, u.hexId, range, indirect, lineOfFire, model_.set.map, transFx_) ==
                AttackRangeMark::kIndirectBlind)
                blind.insert(u.hexId);
        }
        attackRange_ = std::move(atk);
        indirectBlind_ = std::move(blind);
    } else {
        moveRange_.reset();
        attackRange_.reset();
        indirectBlind_.reset();
    }
}

void BattleScreenInput::closeOrder(int unitIdx) {
    const int mpBefore = model_.state.units[size_t(unitIdx)].mp;
    if (!closeUnitOrder(model_.state, unitIdx, ruleTables())) return;  // it can still act: nothing (A3)
    if (model_.state.units[size_t(unitIdx)].mp != mpBefore) recomputeMoveRange();  // the leftover MP went
    if (model_.state.aiControlled[size_t(model_.state.currentSide)]) return;
    // A delete during this order has rebuilt the queue (0046c670, Q8) before the flag is set.
    unitCycle_.sync(model_, unitTypes_, unitIdx);
    unitCycle_.setDone(unitIdx, true);
    if (autoSelectNextUnit()) pendingAutoSkip_ = unitIdx;
}

void BattleScreenInput::stashMoveNotice(const BattleUnit& unit, const char* body) {
    // Human seats only, as rejectHint: both 0045bd70 callers are human map clicks (416a65, 416b0e).
    if (!model_.state.aiControlled[size_t(unit.side)]) pendingMoveNotice_ = body;
}

OrderResult BattleScreenInput::issueMoveOrder(int toHexId, bool silentRejection) {
    if (!model_.selectedUnit) return {false, ""};
    const int unitIdx = *model_.selectedUnit;
    const BattleUnit& sel = model_.state.units[size_t(unitIdx)];
    // Orders can only be issued for the side whose half is live (same
    // currentSide framing as handleMapRightClick/mapHint's own citations).
    if (sel.side != model_.state.currentSide) return {false, ""};

    // A hex occupied by the enemy is an ATTACK target, not a move
    // destination (Task 10's own left-click path, orders.md/this task's own
    // brief: "enemy-occupied hexes NOT enterable as moves") -- left
    // completely inert here rather than attempted and rejected.
    if (enemyOccupied(model_.state, sel.side, toHexId)) return {false, ""};

    // 0045bd70's first test (45bda9..45bdc4): a routed unit gets NOTICE 0x66 string 167 whatever the
    // feedback flag, before any path work, and no No_sir.
    if (isRouted(sel)) {
        stashMoveNotice(sel, kRoutedMoveRefusal);
        return {false, kRoutedMoveRefusal};
    }

    auto path = computeMovePath(model_.state, unitIdx, unitTypes_, model_.set.map, tileInfo_, terrFx_,
                                transFx_, toHexId);
    // 0045bd70 after the routed refusal (45bda9): no path (45be14) with the feedback flag set (45be1b), a
    // weapon Range > 1 (45be40) and formation 1 (45be4a) shows NOTICE 0x66 string 668 (45be53) instead of
    // No_sir (45be7b), on any click kind that keeps the flag (#455). Both path searches are bounded by the
    // unit's current MP: 0045d600 passes budget -1 (45d601), 0045e520 reads it as +0xa0 (45e612..45e631) and
    // drops a step whose total exceeds it (45e7ec..45e7fa), and 0045d650 returns count 0 for a hex the flood
    // did not reach (45d6b6).
    if (path.empty() && !silentRejection && sel.formation == 1 &&
        weaponIntCol(sel, weapons_, "Range", 0) > 1) {
        stashMoveNotice(sel, kBatteryCannotMoveText);
        return {false, kBatteryCannotMoveText};
    }
    // 45c183..45c1c7 follows the routed and no-path returns. Both callers
    // are human map clicks (416a65, 416b0e). AI orders submit 'M' directly.
    if (!path.empty() && !model_.state.aiControlled[size_t(sel.side)] &&
        !orderDifficultyGatePasses(model_.state, sel, difficultyForRules())) {
        if (!silentRejection) pendingWithdrawal_ = unitIdx;
        return {false, ""};
    }
    const OrderResult result = applyMovePath(unitIdx, std::move(path));
    if (!result.ok && !silentRejection) rejectHint(result.reason, "No, sir");
    return result;
}

bool BattleScreenInput::issueAiMoveToward(int unitIdx, int targetHex) {
    if (model_.selectedUnit != unitIdx || ownSideSelection() != unitIdx) return false;
    auto path = aiMovePath(model_.state, unitIdx, targetHex, ruleTables());
    if (!path) return false;
    hud_.setStatusText("Enemy Troops Moving"); // 0044d4e0, before execution
    if (path->empty()) {
        // 0044d4e0 clears entrenchment even when 0045c1e0 returns at
        // 45c250..45c267 (the current hex), then still calls 0044a670.
        model_.state.units[size_t(unitIdx)].dugIn = false;
        refreshUnitMorale(model_.state, unitIdx, ruleTables());
        applyMoveHistory(model_.state, unitIdx, statRollInputsForRules());
        closeOrder(unitIdx);
    } else {
        applyMovePath(unitIdx, std::move(*path));
    }
    return true;
}

std::optional<AttackResult> BattleScreenInput::resolveWithdrawal(bool yes) {
    const auto pending = std::exchange(pendingWithdrawal_, std::nullopt);
    if (yes && pending && pending == model_.selectedUnit && size_t(*pending) < model_.state.units.size() &&
        model_.state.units[size_t(*pending)].side == model_.state.currentSide) {
        auto path = withdrawalMovePath(model_.state, *pending, ruleTables());
        // 49771f..497747 submits a fresh ordinary move. The attack waits for its walk and any exit offer.
        if (!path.empty() && applyMovePath(*pending, std::move(path)).ok) return std::nullopt;
    }
    return takeDeferredAttack();  // No, or no walk
}

OrderResult BattleScreenInput::applyMovePath(int unitIdx, std::vector<int> path) {
    const BattleUnit& sel = model_.state.units[size_t(unitIdx)];
    const int originHex = sel.hexId;
    const int outcomeCodeBefore = sel.outcomeCode;
    const OrderResult result = executeMovePath(model_.state, unitIdx, path, ruleTables(), &undo_,
                                               statRollInputsForRules());
    if (!result.ok) return result;

    // 0045cdd0 can interrupt a move on first contact. Animate and check only the walked prefix.
    if (sel.hexId != path.back()) path.erase(std::find(path.begin(), path.end(), sel.hexId) + 1, path.end());
    checkBoardExit(unitIdx, path);
    finishMove(unitIdx, path, originHex, outcomeCodeBefore);
    // 0044d4e0's tail. With the exit modal up it waits for the answer: No runs it; on Yes the unit
    // leaves, and what the tail would select is 0044cfa0's pick (BattleScreen::onBoardExitModalDismissed).
    if (!pendingBoardExit_) closeOrder(unitIdx);
    return result;
}

void BattleScreenInput::checkBoardExit(int unitIdx, const std::vector<int>& path) {
    // 0045c1e0's board-exit offer (45c960..45cb26), human seats only (rules/board_exit.h).
    if (!model_.state.aiControlled[size_t(model_.state.currentSide)]) {
        if (const std::optional<int> value = boardExitOffer(model_.state, unitIdx, path, ruleTables()))
            pendingBoardExit_ = PendingBoardExit{unitIdx, *value};
    }
}

std::optional<BoardExitResult> BattleScreenInput::resolvePendingBoardExit(bool yes) {
    if (!pendingBoardExit_) return std::nullopt;
    const PendingBoardExit pending = *pendingBoardExit_;
    pendingBoardExit_.reset();
    if (!yes) {
        // Answer 7: the move tail runs (45ca62 onward). No sound: the walk voice already stopped before
        // the modal (45c9ed), and 4b0850(unit, 0) at 45ca90 is a stop of the dead 0x3e9.. ids (av.md).
        closeOrder(pending.unitIdx);
        return std::nullopt;
    }
    // Answer 6: 'E' is submitted (45caf3, 45cb1e) behind the move and any attack (#174).
    const BoardExitResult result = applyBoardExit(model_.state, pending.unitIdx, model_.set.map, &undo_);
    hud_.setUndoEnabled(!undo_.empty());
    return result;  // the caller clears the selection, then recomputes the move range
}

bool BattleScreenInput::visibleOnWalk(int unitIdx, int hexId) const {
    const BattleState& state = model_.state;
    const int side = state.units[size_t(unitIdx)].side;
    return !state.fogOfWar || side == state.viewerSide() || spottedAt(state, side, hexId, ruleTables());
}

void BattleScreenInput::startWalk(int unitIdx, int originHex, const std::vector<int>& path, SoundFxAction action) {
    // 0045c1e0 uses the same walk for orders, retreats and flights. Only the voice
    // changes (45c3e0..45c3f3). 45cb64 still stops it on a zero-step flight.
    const bool fleeing = action == SoundFxAction::kRout;
    if (path.empty()) {
        if (fleeing) startWalkVoice(unitIdx, action, 0);
        return;
    }
    if (moveAnim_) stopWalkVoice(moveAnim_->voice);
    auto& walk = moveAnim_.emplace();
    walk.path = path;
    walk.unitIdx = unitIdx;
    walk.originHex = originHex;
    walk.fleeing = fleeing;
    walk.durations.reserve(path.size());
    int from = originHex;
    for (int to : path) {
        walk.durations.push_back(stepSeconds(from, to));
        from = to;
    }
    if (visibleOnWalk(unitIdx, originHex)) walk.voice = startWalkVoice(unitIdx, action, walk.remainingSeconds());
}

void BattleScreenInput::finishMove(int unitIdx, const std::vector<int>& path, int originHex,
                                   int outcomeCodeBefore) {
    const BattleUnit& sel = model_.state.units[size_t(unitIdx)];
    hud_.setUndoEnabled(!undo_.empty());
    recomputeMoveRange();  // Stage 6 Task 8: MP just spent -> shading shrinks
    startWalk(unitIdx, originHex, path, SoundFxAction::kMovement);
    // Stage 8 W1-C: logged AFTER the move fully resolves (sel.hexId/mp/
    // outcomeCode above already read the post-move values, sel being a live
    // reference into model_.state.units) -- only executed orders reach here,
    // matching logAttack's own "resolved, not merely attempted" posture.
    if (combatLog_) {
        combatLog_->logMove(model_.state.turn, model_.state.currentSide, unitIdx,
                            combatLogUnitLabel(model_, unitIdx), originHex, sel.hexId, sel.mp,
                            outcomeCodeBefore, sel.outcomeCode);
    }
}

std::optional<int> BattleScreenInput::ownSideSelection() const {
    if (!model_.selectedUnit) return std::nullopt;
    const int unitIdx = *model_.selectedUnit;
    if (model_.state.units[size_t(unitIdx)].side == model_.state.currentSide) return unitIdx;
    // Inspecting an enemy changes the map cursor, but 0044a790 keeps
    // DAT_005e1730 for ButtonBar1, its keys and the Orders menu.
    return resolvePanelUnit(model_.state.currentSide);
}

// 0045db30, 004bb9d0 and 004bb500 gate both the button art and the orders on 004ffa08.
OrderResult BattleScreenInput::checkFormationToggle(std::optional<int> unitIdx) const {
    if (!unitIdx || model_.placingCommanderOrg) return {false, ""};
    return cwg2::checkFormationToggle(model_.state, *unitIdx, ruleTables());
}

OrderResult BattleScreenInput::checkDigIn(std::optional<int> unitIdx) const {
    if (!unitIdx || model_.placingCommanderOrg) return {false, ""};
    return cwg2::checkDigIn(model_.state, *unitIdx, unitTypes_, model_.set.map, tileInfo_, terrFx_, transFx_,
                           DigInCheck::kButton);
}

OrderResult BattleScreenInput::checkRest(std::optional<int> unitIdx) const {
    if (!unitIdx || model_.placingCommanderOrg) return {false, ""};
    return cwg2::checkRest(model_.state, *unitIdx, unitTypes_, model_.set.map, tileInfo_, terrFx_, transFx_);
}

std::optional<BattleHud::ButtonBar1Art> BattleScreenInput::buttonBar1Art() const {
    const std::optional<int> unitIdx = resolvePanelUnit(model_.state.currentSide);
    if (!unitIdx) return std::nullopt;
    BattleHud::ButtonBar1Art art;
    art.classTwoDigIn = unitClassOf(model_.state.units[size_t(*unitIdx)], unitTypes_) == 2;  // 4bb3c3
    art.digIn = checkDigIn(unitIdx).ok;
    art.rest = checkRest(unitIdx).ok;
    art.formation = checkFormationToggle(unitIdx).ok;
    return art;
}

OrderResult BattleScreenInput::issueFormationToggle() {
    const std::optional<int> selected = ownSideSelection();
    if (!selected) return {false, ""};
    const int unitIdx = *selected;
    // Both callers (the button, devIssueFormationToggle) come through the pre-check 0045d9c0, whose routed
    // refusal the applier lacks (#306).
    if (const OrderResult pre = checkFormationToggle(unitIdx); !pre.ok) return pre;

    // 0045dc00's kind-2 fatigue at the player's difficulty and the turn's day-phase boost (orders.h).
    const OrderResult result =
        applyFormationToggle(model_.state, unitIdx, ruleTables(), &undo_, statRollInputsForRules());
    if (!result.ok) return result;  // silent, as the pre-check (#272)
    resetCharge(model_.state.currentSide);  // 0045dc00:85 -> input_SelectUnitAndSync -> 0042af20

    hud_.setUndoEnabled(!undo_.empty());
    model_.selectedUnit = unitIdx;  // input_SelectUnitAndSync returns to the acting unit (#131)
    // orders.md §3b: formation shifts the terrain-cost table's own lookup
    // axis -- the shading overlay must recompute, same as after a move.
    recomputeMoveRange();
    // input_ApplyFormationCommand (0044cee0, av.md): Action 1=FormationChange.
    // Read AFTER applyFormationToggle -- the voice matches the unit's NEW
    // (post-toggle) formation, the state a live player just switched into.
    if (model_.state.unitVisible(unitIdx)) playUnitVoice(unitIdx, SoundFxAction::kFormationChange);
    closeOrder(unitIdx);  // 0044cee0's tail; the attack-time reform (prepareAttackFormation) has none
    return result;
}

OrderResult BattleScreenInput::issueRest(SupplyTier tier, const std::function<void(double)>& holdAudio) {
    const std::optional<int> selected = ownSideSelection();
    if (!selected) return {false, ""};
    const int unitIdx = *selected;
    const OrderResult result = applyRest(model_.state, unitIdx, unitTypes_, model_.set.map, tileInfo_, terrFx_,
                                         transFx_, weapons_, tier, statRollInputsForRules(), &undo_);
    if (!result.ok) return result;

    hud_.setUndoEnabled(!undo_.empty());
    const bool humanHalf = !model_.state.aiControlled[size_t(model_.state.currentSide)];  // 004c0a10() == 0
    if (humanHalf) {
        resetCharge(model_.state.currentSide);
        // 44ccaf reselects after the Rest credit. Idle and computer Rest skip it.
        refreshUnitMorale(model_.state, unitIdx, ruleTables());
    }
    model_.selectedUnit = unitIdx;  // input_SelectUnitAndSync returns to the acting unit (#131)
    recomputeMoveRange();                                   // MP just zeroed
    if (humanHalf) {
        playUnitVoice(unitIdx, SoundFxAction::kRest);  // 44cc51
        if (holdAudio) holdAudio(0.300);  // 44ccbc, after the select and before the order tail
    }
    closeOrder(unitIdx);                                          // 44ccc4: the tail
    return result;
}

DigInResult BattleScreenInput::issueDigIn(SupplyTier tier, const std::function<void(double)>& holdAudio,
                                          const std::function<void()>& beforeReselect) {
    const std::optional<int> selected = ownSideSelection();
    if (!selected) return {};
    const int unitIdx = *selected;
    // 0044cda0 voices the unit before the order (44cdcd..44cdf0), so before a bridge deletes it.
    const bool visible = model_.state.unitVisible(unitIdx);

    // Stage 9 Task 11: the real Prefs::difficulty + turn-schedule day-phase
    // boost (statRollInputsForRules), not literal-0 defaults.
    const DigInResult result = applyDigIn(model_.state, unitIdx, unitTypes_, model_.set.map, tileInfo_,
                                          terrFx_, transFx_, weapons_, tier, statRollInputsForRules(), &undo_);
    if (!result.ok) {
        // A submitted Engineer order can fail 004bb9d0 after passing
        // 004bbf30. It still commits pending undo and runs the 0044a670
        // tail. The computer pre-checks 004bb9d0 before submitting.
        if (!model_.state.aiControlled[size_t(model_.state.currentSide)] && checkDigIn(unitIdx).ok) {
            undo_.clear();
            hud_.setUndoEnabled(false);
            closeOrder(unitIdx);
        }
        return result;
    }

    hud_.setUndoEnabled(!undo_.empty());  // orders.h: applyDigIn CLEARS undo_ on success
    resetCharge(model_.state.currentSide);  // 0044cda0:25 -> input_SelectUnitAndSync -> 0042af20
    if (visible) playUnitVoice(unitIdx, SoundFxAction::kDigin);
    if (result.engineerConsumed) return result;
    model_.selectedUnit = unitIdx;  // input_SelectUnitAndSync returns to the acting unit (#131)
    recomputeMoveRange();  // MP just zeroed -> everything shades
    if (beforeReselect) {
        beforeReselect();
        noteSelection(model_.state.currentSide, unitIdx);  // 4bc660
    }
    // 0044cda0 tests visibility (004b79b0) on both seats, including computer orders.
    if (visible) {
        refreshUnitMorale(model_.state, unitIdx, ruleTables());  // 44ce48, after the Dig In credit
        if (holdAudio) holdAudio(0.300);  // 44ce55, after the select and before the order tail
    }
    closeOrder(unitIdx);  // 0044cda0's tail
    return result;
}

std::optional<BattleScreenInput::RestModalRequest> BattleScreenInput::prepareRestModal() const {
    const std::optional<int> unitIdx = ownSideSelection();
    if (!unitIdx) return std::nullopt;
    const BattleUnit& unit = model_.state.units[size_t(*unitIdx)];

    const WeaponSupplyInfo weapon = weaponSupplyInfo(unit, weapons_);
    const auto ladder = resupplyLadder(model_.state, unit, model_.set.map, weapon);
    return RestModalRequest{model_.state.supplyPool[size_t(unit.side)], ladder};
}

std::optional<int> BattleScreenInput::resolvePanelUnit(int side) const {
    // Stage 10 Task 12 fix round (spec review MAJOR), shared by
    // prepareManualRally() and toggleCharge() (Stage 11 Task 5 fold -- both
    // used to carry this identical 4-line block): the panel click targets
    // the unit the CLICKED PANEL is showing (battle_hud.h's own
    // noteSelection/lastSelected citation -- "each [panel] persists
    // independently -- selecting an enemy unit fills the right panel and
    // leaves the left alone"), NOT model_.selectedUnit. model_.selectedUnit
    // is a single GLOBAL cross-side cursor a right-click on ANY hex moves
    // (handleMapRightClick), regardless of which panel is later clicked --
    // resolving from it let a routed unit's own panel go silently inert the
    // moment the player right-clicked an enemy to inspect it (repro: select
    // the routed unit -> right-click an enemy -> click the STILL-routed
    // unit's own panel -> no gesture, since model_.selectedUnit now names
    // the enemy). hud_.lastSelected(side) is, by construction, always a
    // `side` unit when set (noteSelection is only ever called with a unit's
    // OWN side, battle_hud.h's own citation) -- the same invariant an older
    // `unit.side != side` guard used to enforce is now structural, not a
    // separate check. Bounds-checked the same defensive way drawUnitPanel()
    // reads this same field (a stale/out-of-range index degrades to
    // "nothing shown" there, "no gesture" here -- never a crash).
    const std::optional<int> shown = hud_.lastSelected(side);
    if (!shown || !model_.state.unitVisible(*shown)) return std::nullopt;
    return shown;
}

std::optional<BattleScreenInput::ManualRallyRequest> BattleScreenInput::prepareManualRally() const {
    const std::optional<int> shown = resolvePanelUnit(model_.state.currentSide);
    if (!shown) return std::nullopt;
    return manualRallyRequest(*shown);
}

std::optional<BattleScreenInput::ManualRallyRequest> BattleScreenInput::manualRallyRequest(int unitIdx) const {
    if (unitIdx < 0 || size_t(unitIdx) >= model_.state.units.size()) return std::nullopt;
    const BattleUnit& unit = model_.state.units[size_t(unitIdx)];
    // input_HandleUnitActionClick's own outcomeCode==2 top-level branch: a
    // routed panel unit is this gesture (Rally); a NON-routed one is the
    // sibling branch toggleCharge() answers instead (Stage 11 Task 5) -- this
    // method only ever resolves the Rally question, so a non-routed unit is
    // simply "no gesture" here, not a refusal.
    if (!isRouted(unit)) return std::nullopt;

    ManualRallyRequest req;
    req.unitIdx = unitIdx;
    req.unitName = combatLogUnitLabel(model_, unitIdx);
    req.plan = planManualRally(model_.state, unitIdx, unitTypes_, weapons_, terrFx_, transFx_, tileInfo_,
                               model_.set.map);
    return req;
}

bool BattleScreenInput::toggleCharge() {
    // [RE 00417d20:29-41] The non-routed branch; BattleScreen tries the Rally
    // branch first, so isRouted() below only guards a direct caller.
    const int side = model_.state.currentSide;
    const std::optional<int> shown = resolvePanelUnit(side);
    if (!shown) return false;
    const int unitIdx = *shown;
    const BattleUnit& unit = model_.state.units[size_t(unitIdx)];
    if (isRouted(unit)) return false;
    if (unit.mp <= 1) return false;
    if (!unitTypeCanCharge(unit, unitTypes_)) return false;

    // State 1 arms with the Charge voice (action 4) and sets DAT_004f4924;
    // state 2 clears it. Then the zone's 0x502 flips the row (00478b00).
    bool& rowSet = chargeRowSet_[size_t(side)];
    if (!rowSet) {
        chargeArmed_[size_t(side)] = true;
        hud_.setChargeArmed(side, true);  // the icon's render mirror
        playUnitVoice(unitIdx, SoundFxAction::kCharge);
    } else {
        clearChargeArmed(side);
    }
    rowSet = !rowSet;
    return true;
}

std::optional<AttackResult> BattleScreenInput::handleMapLeftClick(int x, int y) {
    if (!camera_) return std::nullopt;
    const std::optional<HexRef> hex = pixelToHex(*camera_, x, y);
    if (!hex || hex->col < 0 || hex->row < 0) return std::nullopt;
    const int hexId = hexIdOf(hex->col, hex->row);

    // Left-click gesture grammar (owner's playtest rule, Stage 6 BUG 3b +
    // pass 4):
    //  - enemy-occupied hex   -> ATTACK (issueAttackOrder);
    //  - FRIENDLY-occupied hex -> on the current side's panel unit's own hex,
    //    toggle that panel's rows (Stage 33, below); else, when the
    //    selected unit may stack there (0045cd40), MOVE or the move's refusal
    //    feedback; else INERT;
    //  - empty hex, or an unseen enemy's -> MOVE (issueMoveOrder); for an indirect
    //    weapon or an unseen enemy, the attack path when no move was issued
    //    (Stage 14 #10, P-2; orders.md "The click").
    const std::vector<int>& occupants = model_.state.unitsAt(hexId);
    if (!occupants.empty() && model_.state.unitVisible(occupants.front())) {
        if (model_.state.units[size_t(occupants[0])].side != model_.state.currentSide)
            return issueAttackOrder(hexId);
        // input_HandleMapClick (004161e0:41695a-4169b9): a click on the hex of
        // the current side's selected unit (DAT_005e0644) sends 0x502/0xffff to
        // that side's panel -- toggle all three rows -- and returns without a
        // move (416bac). It is a hex test, so the other unit of a 2-stack
        // matches too. The current side's selection is its panel's unit
        // (resolvePanelUnit), not model_.selectedUnit, which a right-click on
        // an enemy moves. The pinned gates the port carries: battle phase (this
        // screen), no attack in progress (the attack modals swallow input), and
        // BattleScreen's own human-turn gate.
        if (const std::optional<int> panelUnit = resolvePanelUnit(model_.state.currentSide);
            panelUnit && model_.state.units[size_t(*panelUnit)].hexId == hexId) {
            hud_.toggleAllRows(model_.state.currentSide);
            return std::nullopt;
        }
        // FRIENDLY-occupied hex (kind 1), 004161e0 416a0e..416a71. 0045cd40 (416a20) is 00475a20 ->
        // 004dca30(.., 0) (475aeb): admitsAt with flag 0, whose Move range [1,19] includes 00475a20's
        // Move > 0 seed test. A refusal is silent (416a2c -> 416b7a -> 416bfb). An admitted hex goes on
        // to 0045bd70 (416a65) with the feedback flag still set, since kind 1 skips the 416958 clear:
        // issueMoveOrder, which moves or plays the refusal feedback (#455). A deployed battery passes
        // 0045cd40 only on a hex whose .TMD column 1 lifts its Unlimbered Move 0 (a ford, 00414bc0),
        // and then gets the battery NOTICE when its MP falls short (orders.md "RESOLVED (#15)"). The
        // selected unit's own hex is never a move (hexId != selHex).
        if (model_.selectedUnit) {
            const int selIdx = *model_.selectedUnit;
            const auto [col, row] = hexColRow(hexId);
            if (hexId != model_.state.units[size_t(selIdx)].hexId &&
                admitsAt(model_.state, selIdx, col, row, ruleTables(), /*fleeFlag=*/false))
                return moveClick(hexId, /*friendlyHex=*/true);
        }
        return std::nullopt;
    }
    return moveClick(hexId, /*friendlyHex=*/false);
}

std::optional<AttackResult> BattleScreenInput::moveClick(int hexId, bool friendlyHex) {
    // 00475450 runs for the selected unit on both move-click kinds, before 0045bd70: kind 1 after
    // 0045cd40 (416a3f), kind 0 and an unspotted kind 2 first (416aec). Only a
    // human half reaches a map click (AI orders submit 'M' directly), so 0x67's audience 3 always shows
    // and 00477660's Yes (4776c5) is never needed here.
    if (model_.selectedUnit) {
        const int unitIdx = *model_.selectedUnit;
        if (model_.state.units[size_t(unitIdx)].side == model_.state.currentSide &&
            moveLeaderQuestionDue(model_.state, unitIdx)) {
            pendingMoveLeaderQuestion_ = PendingMoveLeaderQuestion{unitIdx, hexId, friendlyHex};
            return std::nullopt;
        }
    }
    return submitMoveClick(hexId, friendlyHex, /*proceed=*/true);
}

std::optional<AttackResult> BattleScreenInput::resolveMoveLeaderQuestion(bool yes) {
    const auto pending = std::exchange(pendingMoveLeaderQuestion_, std::nullopt);
    if (!pending || model_.selectedUnit != pending->unitIdx ||
        model_.state.units[size_t(pending->unitIdx)].side != model_.state.currentSide)
        return std::nullopt;
    // 4754dc..4754e4: Yes calls 00462e60(-1, unit) and returns 1; no +0x90 or +0x94 write.
    // DEVIATION (#460): Yes replaces the leader the question was about, so a wounded attached
    // commander is replaced instead of the unit's own org's leader, and the next click does not ask again.
    if (yes) replaceMoveQuestionLeader(model_.state, pending->unitIdx, rng_);
    return submitMoveClick(pending->hexId, pending->friendlyHex, /*proceed=*/yes);
}

std::optional<AttackResult> BattleScreenInput::submitMoveClick(int hexId, bool friendlyHex, bool proceed) {
    // Kind 1 submits the move (416a51..416a99) and never reaches an attack (416bac..416bb1).
    if (friendlyHex) {
        if (proceed) issueMoveOrder(hexId);
        return std::nullopt;
    }
    const BattleUnit* sel = model_.selectedUnit ? &model_.state.units[size_t(*model_.selectedUnit)] : nullptr;
    if (!sel) return std::nullopt;
    const std::vector<int>& occupants = model_.state.unitsAt(hexId);
    const bool indirect = weaponIsIndirect(*sel, weapons_);
    // An occupied hex reaching here has an unseen first occupant (004b79b0 == 0). Of the other side
    // it is an unspotted kind 2 (004752d0 against the current side).
    const bool unseenEnemy =
        !occupants.empty() && model_.state.units[size_t(occupants.front())].side != model_.state.currentSide;
    // 004161e0 416903..416958: a formation-1 unit validates the move with the feedback flag cleared (no
    // No_sir, no 0x66 NOTICE) on an unspotted kind 2 (416901 je 41693c) or with an Indirect? weapon.
    const bool silentRejection = sel->formation == 1 && (indirect || unseenEnemy);
    // 00475450's 0 (a No) skips 0045bd70 and reaches 416b7a the same way (416af8 je 416b72).
    const bool moved = proceed && issueMoveOrder(hexId, silentRejection).ok;
    // 416b7a: a failed move falls through to 00416c10 on an unspotted kind 2 for any weapon (416baa je
    // 416be5), otherwise only for an Indirect? weapon (416bdb). Only the acting side's own unit attacks;
    // a right-click-selected enemy's click stays the silent no-op the move path returns.
    if (moved || (!indirect && !unseenEnemy) || sel->side != model_.state.currentSide)
        return std::nullopt;
    // 00490430:50-53 code 10 (formation 0 && Form Change): 00490330 case 10 is silent.
    if (indirect && sel->formation == 0 && unitCanChangeFormation(*sel, unitTypes_)) return std::nullopt;
    // 0045bd70 returns 0 after the NOTICE and after either answer to 0x74 (45c183..45c1cf).
    if (pendingMoveNotice_ || withdrawalPending()) {
        deferredAttack_ = DeferredAttack{*model_.selectedUnit, hexId};
        return std::nullopt;
    }
    return issueAttackOrder(hexId);
}

std::optional<AttackResult> BattleScreenInput::takeDeferredAttack() {
    const auto attack = std::exchange(deferredAttack_, std::nullopt);
    // Taking the board exit can select another unit. Never give it the withdrawing unit's order.
    if (!attack || model_.selectedUnit != attack->unitIdx) return std::nullopt;
    // 416b98..416baa retests the first occupant after the walk. A newly spotted enemy no longer
    // gives a direct weapon the fall-through, but 416bdb still admits an indirect weapon.
    const auto& occupants = model_.state.unitsAt(attack->hexId);
    if (!weaponIsIndirect(model_.state.units[size_t(attack->unitIdx)], weapons_) &&
        (occupants.empty() || model_.state.unitVisible(occupants.front())))
        return std::nullopt;
    return issueAttackOrder(attack->hexId);
}

std::string BattleScreenInput::mapHint(int x, int y) const {
    if (!camera_) return "";
    const std::optional<HexRef> hex = pixelToHex(*camera_, x, y);
    if (!hex || hex->col < 0 || hex->row < 0) return "";

    const std::vector<int>& occupants = model_.state.unitsAt(hex->col * 100 + hex->row);
    if (occupants.empty() || !model_.state.unitVisible(occupants.front())) {
        // battlefield.md only captured "LC - Move..." with a FRIENDLY unit
        // currently selected; open ground with nothing (or an enemy)
        // selected has no captured string, so it stays blank. "Friendly"
        // means model_.state.currentSide (Stage 6 Task 7: orders can only
        // be issued for the side whose half is live, not the human's
        // originally-picked army -- same currentSide fix as
        // BattleScreen::centerCameraOnFirstPlayerUnit's own citation).
        if (model_.selectedUnit) {
            const BattleUnit& sel = model_.state.units[size_t(*model_.selectedUnit)];
            if (sel.side == model_.state.currentSide) return "LC - Move selected unit to this location";
        }
        return "";
    }

    // A hex's occupants are always the same side (opposing units can't share
    // a hex in this game) -- the first occupant's side speaks for the stack.
    if (model_.state.units[size_t(occupants[0])].side != model_.state.currentSide)
        return "LC Attack unit, RC Select unit";
    if (occupants.size() > 1) return "LC for Data, RC Select stacked unit";
    return "";  // own single, unstacked unit: no verbatim hint was captured
}

}  // namespace cwg2
