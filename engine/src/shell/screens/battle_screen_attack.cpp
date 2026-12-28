#include "shell/screens/battle_screen_input.h"

#include <algorithm>

#include "rules/ai_planner.h"  // aiShouldCharge -- Stage 11 Task 6's own AI charge decision
#include "rules/combat_eligibility.h"
#include "rules/indirect_fire.h"
#include "rules/presentation.h"  // attackRefusalFeedback -- presentRefusalCue
#include "shell/combat_log.h"

namespace cwg2 {

namespace {

// AI never opens the combat-choice modal: the pinned constant answers
// [RE FUN_00477660 case 0x69->kBothUnits / 0x68->kJustCombat].
StackTargetChoice aiStackChoiceAnswer(StackChoiceModal which) {
    return which == StackChoiceModal::kFishInBarrel ? StackTargetChoice::kBothUnits : StackTargetChoice::kJustCombat;
}

// An indirect order's options: its rolled shot and the stack answer (never a Charge).
AttackOptions indirectOptions(const IndirectShot& shot, StackTargetChoice choice) {
    AttackOptions opts;
    opts.choice = choice;
    opts.indirect = shot;
    return opts;
}

std::vector<std::pair<int, BattleUnit>> targetSnapshots(const BattleState& state, int hexId) {
    std::vector<std::pair<int, BattleUnit>> targets;
    for (int idx : state.unitsAt(hexId)) targets.emplace_back(idx, state.units[size_t(idx)]);
    return targets;
}
}  // namespace

void BattleScreenInput::presentRefusalCue(AttackRefusal refusal) {
    if (model_.state.aiControlled[size_t(model_.state.currentSide)]) return;  // Q12
    // No arm writes the message bar: 00490330's message arms call 004b55a0 (a dialog,
    // presentAttackResult's), and a port-only text can be wider than the 257 px strip.
    switch (attackRefusalFeedback(refusal).kind) {
        case RefusalPresentation::kPortGate:         // port gate: No_sir + the modal
        case RefusalPresentation::kReasonThenNoSir:  // code 5: 00464a70's own modal (if any), then No_sir
        case RefusalPresentation::kNoSir:            // default arm: 490341..49035a audio_PlaySfx(4,1)
            playRow(kSoundFxNoSirRow);
            return;
        case RefusalPresentation::kMessage:  // the modal only, no sound
        case RefusalPresentation::kSilent:   // code 10: 4903f3 bare ret
            return;
    }
}

AttackResult BattleScreenInput::rejectLadderRefusal(int side, LadderKind ladder, const OrderResult& result) {
    if (refusalDisarmsCharge(ladder, result.refusal)) clearChargeArmed(side);  // the flag only; the row stays
    return rejectAttackPlan(result);
}

AttackResult BattleScreenInput::rejectAttackPlan(const OrderResult& result) {
    presentRefusalCue(result.refusal);
    AttackResult rejected;
    rejected.reason = result.reason;
    rejected.refusal = result.refusal;
    return rejected;
}

AttackEligibilityOptions BattleScreenInput::eligibilityOptionsWithCharge(bool charge) const {
    AttackEligibilityOptions opts = eligibilityOptionsForRules();
    opts.charge = charge ? ChargeIntent::kArmed : ChargeIntent::kNone;
    return opts;
}

AttackResult BattleScreenInput::resolvePendingChargeAttack(bool yes) {
    if (!pendingChargeAttack_) return {};
    const PendingChargeAttack pending = std::move(*pendingChargeAttack_);
    pendingChargeAttack_.reset();
    // 00464a70: a declined confirm returns 5 -> 00490330's default arm (No_sir); 491477 disarms.
    if (!yes)
        return rejectLadderRefusal(pending.attackerAtRequest.side, LadderKind::kMelee,
                                   attackRefusal(AttackRefusal::kChargeRefused));
    const auto fresh = planAttack(model_.state, pending.unitIdx, pending.toHexId, unitTypes_, weapons_,
                                 model_.set.map, tileInfo_, terrFx_, transFx_, eligibilityOptionsWithCharge(true));
    // Port-only: the original has no stale refusal. It keeps the armed flag (no 00491260 rung ran).
    const auto stale = [&] { return rejectAttackPlan({false, kAttackChangedReason}); };
    if (!fresh.result.ok || !equivalentAttackPlan(pending.attackPlan, *fresh.plan)) return stale();
    const auto charge = planCharge(model_.state, pending.unitIdx, pending.toHexId, fresh.plan->fromHexId,
                                  unitTypes_, weapons_, terrFx_, transFx_, tileInfo_, model_.set.map);
    if (model_.state.currentSide != pending.currentSideAtRequest ||
        model_.state.units[size_t(pending.unitIdx)] != pending.attackerAtRequest ||
        targetSnapshots(model_.state, pending.toHexId) != pending.targetsAtRequest ||
        model_.state.units[0] != pending.pricingUnitAtRequest ||
        charge.refusal != pending.plan.refusal || charge.needsConfirm != pending.plan.needsConfirm ||
        charge.rollsUsed != pending.plan.rollsUsed || charge.cost != pending.plan.cost ||
        charge.pool != pending.plan.pool) return stale();
    return proceedWithPlan(pending.attackPlan, pending.choice, true, charge.rollsUsed);
}

BattleScreenInput::RangedPanels BattleScreenInput::rangedPanelsAt(int finalHex) const {
    const auto& state = model_.state;
    const auto& occupants = state.unitsAt(finalHex);
    if (occupants.empty() || state.units[size_t(occupants.front())].side == state.currentSide) return {};
    // 490a99 takes occupant 0. 490f46 skips it only for Range < 2, even if the second gun has more range.
    const int first = occupants.front();
    const int gun = occupants.size() > 1 && !attackUsesRangedLadder(state.units[size_t(first)], weapons_)
                        ? occupants[1] : first;
    return {hud_.lastSelected(1 - state.currentSide).value_or(-1), first, gun};
}

void BattleScreenInput::noteCombatSelection(int attackerIdx, int defenderIdx) {
    const BattleState& state = model_.state;
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    // 0048aba0 / 004a7890 clear a deleted attacker, including the unit
    // that ButtonBar1 would otherwise retain during enemy inspection.
    if (state.removedFromRoster(attacker)) {
        model_.selectedUnit.reset();
        showSelection(attacker.side, -1);
    }
    // 0048e740 leaves the inspected enemy alone on empty or friendly impacts.
    // Model the ensuing 0049d120 paint here, outside the rules replay.
    if (defenderIdx < 0) return;
    const BattleUnit& defender = state.units[size_t(defenderIdx)];
    if (defender.side == attacker.side) return;
    if (state.removedFromRoster(defender))
        showSelection(defender.side, -1);
    else if (state.unitVisible(defender))
        noteSelection(defender.side, defenderIdx);
    else
        showSelection(defender.side, defenderIdx);  // 004b79b0 gates the paint and morale store
}

AttackResult BattleScreenInput::finalizeAttack(int unitIdx, int toHexId, AttackOptions opts) {
    // 490c59..490d16 asks the defending side after the attacker chooses targets.
    const int impact = opts.indirect ? opts.indirect->finalHexId : toHexId;
    const auto& state = model_.state;
    if (canWithdrawArtillery(state, unitIdx, impact, unitTypes_, weapons_)) {
        const int side = state.units[size_t(state.unitsAt(impact).front())].side;
        if (!state.aiControlled[size_t(side)])
            return askArtilleryQuestion(ArtilleryQuestion::kWithdraw, unitIdx, toHexId, opts);
        opts.withdrawArtillery = aiWithdrawArtillery(rng_);
    }
    return askCounterBattery(unitIdx, toHexId, impact, opts);
}

// 490d20..490e4d: guns that stay, or a hex 0x6a skipped, may still be asked to counterfire.
AttackResult BattleScreenInput::askCounterBattery(int unitIdx, int toHexId, int impact, AttackOptions opts) {
    const auto& state = model_.state;
    const int gun = opts.withdrawArtillery
                        ? -1
                        : counterBatteryCandidate(state, unitIdx, toHexId, impact, unitTypes_, weapons_);
    if (gun >= 0) {
        if (!state.aiControlled[size_t(state.units[size_t(gun)].side)])
            return askArtilleryQuestion(ArtilleryQuestion::kCounterBattery, unitIdx, toHexId, opts);
        opts.counterBattery = aiCounterBattery(rng_);
    }
    return commitAttack(unitIdx, toHexId, opts);
}

AttackResult BattleScreenInput::askArtilleryQuestion(ArtilleryQuestion question, int unitIdx, int toHexId,
                                                     const AttackOptions& opts) {
    pendingArtilleryQuestion_ = PendingArtilleryQuestion{question, holdAttack(unitIdx, toHexId, opts)};
    return {};
}

BattleScreenInput::HeldAttack BattleScreenInput::holdAttack(int unitIdx, int aimedHex, AttackOptions opts) const {
    const auto& state = model_.state;
    const int impact = opts.indirect ? opts.indirect->finalHexId : aimedHex;
    return HeldAttack{unitIdx, aimedHex, impact, std::move(opts), state.units[size_t(unitIdx)],
                      targetSnapshots(state, impact), state.currentSide};
}

std::optional<AttackResult> BattleScreenInput::heldAttackRefusal(const HeldAttack& order) {
    if (attackerIndexValid(model_.state, order.unitIdx) &&
        orderStateUnchanged(order.unitIdx, order.impact, order.attacker, order.targets, order.currentSide))
        return std::nullopt;
    return rejectAttackPlan({false, kAttackChangedReason});
}

AttackResult BattleScreenInput::resolveArtilleryQuestion(bool yes) {
    auto pending = std::exchange(pendingArtilleryQuestion_, std::nullopt);
    if (!pending) return {};
    HeldAttack& order = pending->order;
    if (auto refused = heldAttackRefusal(order)) return *refused;
    if (pending->question == ArtilleryQuestion::kCounterBattery) {
        order.options.counterBattery = yes;
        return commitAttack(order.unitIdx, order.aimedHex, order.options);
    }
    order.options.withdrawArtillery = yes;
    return askCounterBattery(order.unitIdx, order.aimedHex, order.impact, order.options);
}

AttackResult BattleScreenInput::resolveLeaderQuestion(bool yes) {
    auto pending = std::exchange(pendingLeaderQuestion_, std::nullopt);
    if (!pending) return {};
    HeldAttack& order = pending->order;
    if (auto refused = heldAttackRefusal(order)) {
        heldAttackVoiced_ = false;
        return *refused;
    }
    order.options.leaderReplacementAnswers.push_back(yes);
    return commitAttack(order.unitIdx, order.aimedHex, order.options);
}

AttackResult BattleScreenInput::commitAttack(int unitIdx, int toHexId, AttackOptions opts) {
    // The real Prefs::difficulty + turn-schedule day-phase boost (setPaths/
    // setPrefs's own citation), threaded into resolveAttack's own per-attack
    // org/health decrement package AND (transitively, via resolveAttack's
    // internal prepareAttackFormation call, combat.cpp) the melee-reform
    // formation-fatigue decrement.
    // Callers set the order's own decisions (choice, the ALREADY-DECIDED
    // Charge outcome in eligibility.charge -- issueAttackOrderWithChoice's own
    // citation -- and an indirect order's rolled shot); this method fills the
    // shell-owned rest.
    opts.timeOfDayBonus = dayPhaseBonusForRules();
    // The ladder inputs (Line of Fire, night, difficulty -- also the decrement package's;
    // P-5: AI attacks share this seam); the caller's Charge stays.
    // Cannot differ from the ladder's: every entry re-runs the ladder with the builder in the
    // same call, and the resumed modals block end-turn and update() while they are open.
    const ChargeIntent charge = opts.eligibility.charge;
    opts.eligibility = eligibilityOptionsForRules();
    opts.eligibility.charge = charge;
    // 0048aba0 paints the pre-combat mode before spending MP (#276).
    const int attackerSide = model_.state.units[size_t(unitIdx)].side;
    const bool accepted = charge == ChargeIntent::kAccepted;
    const UnitPanelMode modeBefore =
        accepted ? selectedUnitMode(model_.state, unitIdx, unitTypes_) : UnitPanelMode::kNone;
    // 00462cf0's 0x67 can stop a human seat's order mid-volley (PendingLeaderQuestion). The copy
    // shares no state with the battle: its own state, live map (the Abatis strip) and stream.
    if (!(model_.state.aiControlled[0] && model_.state.aiControlled[1])) {
        BattleState probeState = model_.state;
        ScenarioMap probeMap = model_.set.map;
        StdRng probeRng = rng_;
        AttackResult probe = resolveAttack(probeState, unitIdx, toHexId,
                                           {unitTypes_, weapons_, probeMap, tileInfo_, terrFx_, transFx_}, probeRng,
                                           /*undo=*/nullptr, opts);
        if (probe.ok && probe.unansweredLeaderQuestion()) {
            pendingLeaderQuestion_ = PendingLeaderQuestion{holdAttack(unitIdx, toHexId, std::move(opts)), std::move(probe)};
            return {};
        }
    }
    const bool ranged = attackUsesRangedLadder(model_.state.units[size_t(unitIdx)], weapons_);
    const auto panels = ranged ? rangedPanelsAt(opts.indirect ? opts.indirect->finalHexId : toHexId) : RangedPanels{};
    const AttackResult result = resolveAttack(model_.state, unitIdx, toHexId, liveRuleTables(), rng_, &undo_, opts);
    if (result.ok) {
        if (ranged) rangedPanels_ = panels;
        noteCombatSelection(unitIdx, result.defenderIdx);
        // The wrappers' 00490290 and input_SelectUnitAndSync (0048aba0:407,760)
        // reset the attacker's panel after every executed attack.
        resetCharge(attackerSide);
        if (result.charged && model_.selectedUnit == unitIdx) hud_.holdChargeIcon(attackerSide, unitIdx, modeBefore);
        hud_.setUndoEnabled(!undo_.empty());  // resolveAttack CLEARS undo_ on success (gameplay.md §5)
        recomputeMoveRange();  // the attacker's MP/fired state changed -- shading follows
        // Stage 11 Task 5: one CHARGE| line per COMMITTED charge (mirroring
        // logRally's own "only executed orders reach here" posture,
        // combat_log.h's own logCharge citation) -- gated on
        // `result.charged`, NOT the requested Charge above, so a charge
        // requested against a Range>1/short-no-return dispatch (which
        // resolveAttack silently ignores, AttackOptions' Charge citation)
        // never logs. `opts.chargeRolls` is the caller's value
        // -- the ONE place both the free-charge path (issueAttackOrderWithChoice,
        // rollsUsed=0) and the confirmed-Yes replay (resolvePendingChargeAttack,
        // rollsUsed=plan.rollsUsed) already have the right value in scope,
        // rather than trying to recover it from the returned AttackResult
        // (chargeCost alone doesn't invert to a roll count, the unit-zero
        // pricing quirk's own citation). `pool` is moralePool[this unit's
        // side] AFTER resolveAttack's own debit.
        if (result.charged) {
            if (combatLog_) {
                combatLog_->logCharge(model_.state.turn, model_.state.currentSide, unitIdx,
                                      combatLogUnitLabel(model_, unitIdx), opts.chargeRolls, result.chargeCost,
                                      model_.state.moralePool[size_t(model_.state.units[size_t(unitIdx)].side)]);
            }
        }
        // 0044d2b0's tail, every attack kind. resolveAttack has zeroed the MP, so the attacker is spent.
        // DEVIATION (#241; deviations.md row 29): the original's tail re-reads a stale
        // index after a kill earlier in the roster and judges whichever unit slid into this slot.
        closeOrder(unitIdx);
    }
    // 00416c10 submits M before A. Keep resolution and logging synchronous, including for the
    // computer, but let the walk finish before any feedback from the second ladder (#299).
    if (opts.beforeApproach && moveAnim_)
        moveAnim_->followingAttack = result;
    else
        presentAttackCue(result);
    return result;
}

void BattleScreenInput::presentAttackCue(const AttackResult& result) {
    const bool voiced = std::exchange(heldAttackVoiced_, false);
    if (!result.ok) {
        presentRefusalCue(result.refusal);
        return;
    }
    // 00490430 plays its two sounds with the map sprites (BattleScreen::startRangedShot).
    if (result.dispatch != CombatDispatch::kRangedMutual && !voiced)
        playUnitVoice(result.attackerIdx, SoundFxAction::kAttack);
}

void BattleScreenInput::voiceHeldAttack(const AttackResult& probe) {
    if (probe.dispatch != CombatDispatch::kRangedMutual && !std::exchange(heldAttackVoiced_, true))
        playUnitVoice(probe.attackerIdx, SoundFxAction::kAttack);
}

bool BattleScreenInput::attackWouldExecute(int attackerIdx, int targetHexId) const {
    // Complete ordinary feasibility, including charged movement and reform.
    return planAttack(model_.state, attackerIdx, targetHexId, unitTypes_, weapons_, model_.set.map,
                      tileInfo_, terrFx_, transFx_, eligibilityOptionsForRules()).result.ok;
}

std::optional<StackTargetChoice> BattleScreenInput::resolveOrDeferStackChoice(
    int unitIdx, int toHexId, std::optional<IndirectShot> shot) {
    const StackChoiceModal which = stackChoiceRequired(model_.state, unitIdx, toHexId, unitTypes_, weapons_);
    if (which == StackChoiceModal::kNone) return StackTargetChoice::kNone;

    const int side = model_.state.units[size_t(unitIdx)].side;
    if (model_.state.aiControlled[size_t(side)]) {
        // AI never opens a modal (same gating pattern ai_turn_driver.cpp
        // already uses elsewhere, e.g. bulk resupply) -- passes the pinned
        // constant explicitly rather than relying on kNone's own identical
        // fallback, for clarity/testability at the call site.
        return aiStackChoiceAnswer(which);
    }
    // Human: stash and defer -- BattleScreen notices pendingStackChoiceAttack()
    // and opens the matching modal; resolvePendingStackChoiceAttack replays
    // this same attack once the human answers.
    pendingStackChoiceAttack_ = PendingStackChoiceAttack{unitIdx, toHexId, which, shot};
    return std::nullopt;
}

AttackResult BattleScreenInput::resolvePendingStackChoiceAttack(StackTargetChoice choice) {
    if (!pendingStackChoiceAttack_) return {};
    const PendingStackChoiceAttack pending = *pendingStackChoiceAttack_;
    pendingStackChoiceAttack_.reset();
    // P-14: an indirect order's choice was asked on its final hex; resolve the
    // SAME rolled shot (no re-plan, no re-roll).
    if (pending.indirectShot)
        return finalizeAttack(pending.unitIdx, pending.indirectShot->aimedHexId,
                              indirectOptions(*pending.indirectShot, choice));
    if (attackUsesRangedLadder(model_.state.units[size_t(pending.unitIdx)], weapons_)) {
        // The direct ranged ladder has already shown its notice. It never moves or charges.
        AttackOptions opts;
        opts.choice = choice;
        return finalizeAttack(pending.unitIdx, pending.toHexId, opts);
    }
    return issueAttackOrderWithChoice(pending.unitIdx, pending.toHexId, choice);
}

AttackResult BattleScreenInput::issueAttackOrder(int toHexId) {
    if (!model_.selectedUnit) return {};
    const int unitIdx = *model_.selectedUnit;
    if (unitIdx < 0 || size_t(unitIdx) >= model_.state.units.size()) return {};
    const BattleUnit& sel = model_.state.units[size_t(unitIdx)];
    // Orders can only be issued for the side whose half is live (same
    // currentSide framing as issueMoveOrder/handleMapRightClick's own
    // citations).
    if (sel.side != model_.state.currentSide) return {};
    // Stage 14 #10 (P-5): 00416c10 sends every Range >= 2 weapon through
    // 00490430; an indirect one rolls and scatters there, the AI's included.
    if (weaponIsIndirect(sel, weapons_)) return issueIndirectFireOrder(unitIdx, toHexId);

    // 00490430 shows the ladder notice (490817) before firing and asking 0x69.
    // 00491260 asks the Specialist first. Keep its feasibility probe so a doomed
    // move or attack goes straight to the real refusal.
    if (attackUsesRangedLadder(sel, weapons_) || !attackWouldExecute(unitIdx, toHexId))
        return issueAttackOrderWithChoice(unitIdx, toHexId, StackTargetChoice::kNone);
    const std::optional<StackTargetChoice> choice = resolveOrDeferStackChoice(unitIdx, toHexId);
    if (!choice) return {};
    return issueAttackOrderWithChoice(unitIdx, toHexId, *choice);
}

AttackResult BattleScreenInput::issueIndirectFireOrder(int unitIdx, int toHexId) {
    const BattleUnit& sel = model_.state.units[size_t(unitIdx)];
    // 00490430 never writes DAT_004f4924: a refused order keeps an armed Charge; an executed
    // one resets it in finalizeAttack (0048e740's entry zero).
    const OrderResult legal = indirectTargetEligibility(model_.state, unitIdx, toHexId, unitTypes_, weapons_,
                                                        model_.set.map, tileInfo_, terrFx_, transFx_,
                                                        eligibilityOptionsForRules());
    if (!legal.ok) return rejectAttackPlan(legal);
    // 00490430:75-91: an empty aimed hex asks first (string 407); the AI's
    // 00477660 case 0x77 answers Yes with no draw.
    const auto& target = model_.state.unitsAt(toHexId);
    if ((target.empty() || !model_.state.units[size_t(target.front())].spotted) &&
        !model_.state.aiControlled[size_t(sel.side)]) {
        pendingIndirectFire_ = PendingIndirectFire{unitIdx, toHexId, sel, model_.state.currentSide};
        return {};  // synthetic placeholder -- caller checks pendingIndirectFire() first
    }
    return finishIndirect(unitIdx, rollIndirectShot(model_.state, unitIdx, toHexId, weapons_, model_.set.map,
                                                    transFx_, rng_));
}

AttackResult BattleScreenInput::resolvePendingIndirectFire(bool yes) {
    if (!pendingIndirectFire_) return {};
    const PendingIndirectFire pending = *pendingIndirectFire_;
    pendingIndirectFire_.reset();
    // Port-only defensive path: nothing can intervene while the modal is open.
    // Stale consent never rolls; Yes rejects like the Charge precedent, No stays silent.
    if (pending.unitIdx < 0 || size_t(pending.unitIdx) >= model_.state.units.size() ||
        model_.state.currentSide != pending.currentSideAtRequest ||
        model_.state.units[size_t(pending.unitIdx)] != pending.attackerAtRequest)
        return yes ? rejectAttackPlan({false, kAttackChangedReason}) : AttackResult{};
    // 00490430:90-108 rolls BEFORE the answer is acted on: a declined order
    // still consumes the draws (T6 contract), then returns code 10 silently.
    const IndirectShot shot = rollIndirectShot(model_.state, pending.unitIdx, pending.aimedHexId, weapons_,
                                               model_.set.map, transFx_, rng_);
    if (!yes) return {};
    return finishIndirect(pending.unitIdx, shot);
}

AttackResult BattleScreenInput::finishIndirect(int unitIdx, const IndirectShot& shot) {
    if (unitIdx < 0 || size_t(unitIdx) >= model_.state.units.size()) return {};
    // P-14: 00490430's 0x69 check reads the post-scatter hex -- and only when
    // the attacker's side (+0xb4) differs from that hex's owner side (+0x30+0xc,
    // 00490430:138-140). On the attacker's OWN side's hex the question is never
    // asked and DAT_004f9ee8 keeps the 0 that 00416c10:35 reset it to, i.e.
    // Just Artillery (0048e740:117-131), for human and AI alike.
    // The occupant read stands in for the owner read at 4907b9 / 490bee (#110): an occupied hex's owner is
    // its occupant's side, and for an empty hex both of the original's arms reach 490875 / 490e57 alike.
    const std::vector<int>& finalOccupants = model_.state.unitsAt(shot.finalHexId);
    const int attackerSide = model_.state.units[size_t(unitIdx)].side;
    if (!finalOccupants.empty() && model_.state.units[size_t(finalOccupants[0])].side == attackerSide)
        return finalizeAttack(unitIdx, shot.aimedHexId, indirectOptions(shot, StackTargetChoice::kJustArtillery));
    // 490817: on a hostile hex the notice loop runs on the post-scatter hex from the
    // attacker's own hex (490502), before the 0x69 question (LAB_00490bc9).
    if (!model_.state.aiControlled[size_t(attackerSide)]) {
        const BattleUnit& attacker = model_.state.units[size_t(unitIdx)];
        if (const auto notice = orderLadderNotice(model_.state, attacker.hexId, shot.finalHexId, LadderKind::kRanged,
                                                  unitTypes_, weapons_, model_.set.map)) {
            pendingOrderNotice_ = PendingOrderNotice{*notice, {}, StackTargetChoice::kNone, false, 0, shot, unitIdx,
                shot.finalHexId, attacker, targetSnapshots(model_.state, shot.finalHexId), model_.state.currentSide};
            return {};  // synthetic placeholder -- caller checks pendingOrderNotice() first
        }
    }
    return finishIndirectStackChoice(unitIdx, shot);
}

AttackResult BattleScreenInput::finishIndirectStackChoice(int unitIdx, const IndirectShot& shot) {
    const auto choice = resolveOrDeferStackChoice(unitIdx, shot.finalHexId, shot);
    if (!choice) return {};
    return finalizeAttack(unitIdx, shot.aimedHexId, indirectOptions(shot, *choice));
}

AttackResult BattleScreenInput::issueAttackOrderWithChoice(int unitIdx, int toHexId, StackTargetChoice choice) {
    if (unitIdx < 0 || size_t(unitIdx) >= model_.state.units.size()) return rejectAttackPlan({false, ""});
    const BattleUnit& sel = model_.state.units[size_t(unitIdx)];
    const int side = sel.side;
    if (side != model_.state.currentSide) return {};
    const LadderKind ladder = attackUsesRangedLadder(sel, weapons_) ? LadderKind::kRanged : LadderKind::kMelee;
    const bool melee = ladder == LadderKind::kMelee;

    // orders.md "1b. Charge": the order reads DAT_004f4924 and does not clear it. 00491260
    // zeroes it on four refusal rungs (refusalDisarmsCharge), 00490430 never; an executed
    // attack resets it (finalizeAttack). A kept flag stays armed for the retry.
    const bool armed = chargeArmed(side);
    // orders.md "AI verdict": ai_DrlShouldCharge (004373d0) sets DAT_004f4924 before
    // 00416c10. Range 1 shares this ladder but becomes a short attack at
    // 416eac..416ed3, before the order builder tests the flag (#114).
    const bool aiWantsCharge = !armed && model_.state.aiControlled[size_t(side)] && melee &&
        aiShouldCharge(model_.state, unitIdx, toHexId, unitTypes_, weapons_, difficultyForRules());
    const bool charge = (armed || aiWantsCharge) && melee;
    // The shared flag is what the panel's icon draws from (0049af00), so the computer's decision lights it
    // (#254). The refusal rungs below then clear it or keep it as they do the human's.
    if (aiWantsCharge) hud_.holdChargeIcon(side, unitIdx, selectedUnitMode(model_.state, unitIdx, unitTypes_));

    // The armed Charge is a ladder input: rung 6 (00464a70, codes 7/5) and rung 8 (code 6)
    // sit at their 00491260 positions, so a Charge refusal refuses the attack -- for the
    // AI too, silently (Q1 rung 6 returns the code; Q12).
    const auto planned = planAttack(model_.state, unitIdx, toHexId, unitTypes_, weapons_, model_.set.map,
                                    tileInfo_, terrFx_, transFx_, eligibilityOptionsWithCharge(charge));
    if (!planned.result.ok) return rejectLadderRefusal(side, ladder, planned.result);
    const AttackPlan& attackPlan = *planned.plan;
    if (!charge) return proceedWithPlan(attackPlan, choice, /*charge=*/false, /*chargeRolls=*/0);

    // 00464a70 returned 0 inside the ladder: free (no confirm) or paid (confirm 0x70).
    const ChargePlan plan = planCharge(model_.state, unitIdx, toHexId, attackPlan.fromHexId, unitTypes_, weapons_,
                                       terrFx_, transFx_, tileInfo_, model_.set.map);
    if (!plan.needsConfirm) return proceedWithPlan(attackPlan, choice, /*charge=*/true, /*chargeRolls=*/0);
    if (aiWantsCharge) {
        // 00477660 case 0x70 (orders.md "Auto-answer verdict"). DEVIATION (#319): the charge's own cost,
        // where the original compares the stale DAT_004fd4cc (the last Rally question's cost, 0 before any).
        // DEVIATION (#302): the attacker's own side's pool, not the Confederate
        // one the original reads for either side (computerAcceptsMoraleSpend). A No makes 00464a70
        // return 5: the attack is refused, silently.
        if (computerAcceptsMoraleSpend(model_.state, side, plan.cost))
            return proceedWithPlan(attackPlan, choice, /*charge=*/true, plan.rollsUsed);
        return rejectLadderRefusal(side, ladder, attackRefusal(AttackRefusal::kChargeRefused));
    }
    // A human armed it (the AI branch returned above): the 0x70 confirm, format 37.
    pendingChargeAttack_ = PendingChargeAttack{unitIdx, toHexId, choice, plan, attackPlan, sel,
        targetSnapshots(model_.state, toHexId), model_.state.units[0], model_.state.currentSide};
    return {};  // synthetic placeholder -- caller checks pendingChargeAttack() first
}

bool BattleScreenInput::orderStateUnchanged(int attackerIdx, int targetHexId, const BattleUnit& attackerAtRequest,
                                            const std::vector<std::pair<int, BattleUnit>>& targetsAtRequest,
                                            int currentSideAtRequest) const {
    return model_.state.currentSide == currentSideAtRequest &&
           model_.state.units[size_t(attackerIdx)] == attackerAtRequest &&
           targetSnapshots(model_.state, targetHexId) == targetsAtRequest;
}

AttackResult BattleScreenInput::proceedWithPlan(const AttackPlan& plan, StackTargetChoice choice, bool charge,
                                                int chargeRolls) {
    if (!plan.flankWarning) {
        // Code 0 only. A melee order can show both notices before the approach move.
        const auto& state = model_.state;
        if (!state.aiControlled[size_t(state.currentSide)]) {
            const auto& attacker = state.units[size_t(plan.attackerIdx)];
            const auto ammo = orderAmmunitionNotice(state, attacker, plan.targetHexId, weapons_);
            if (plan.ladderNotice || ammo) {
                pendingOrderNotice_ = PendingOrderNotice{plan.ladderNotice, plan, choice, charge, chargeRolls,
                    std::nullopt, plan.attackerIdx, plan.targetHexId, attacker,
                    targetSnapshots(state, plan.targetHexId), state.currentSide, ammo};
                return {};  // dispatchAttackOutcome opens the notices
            }
        }
        return executeAttackPlan(plan, choice, charge, chargeRolls);
    }
    if (model_.state.aiControlled[size_t(model_.state.currentSide)])
        return rejectAttackPlan(attackRefusal(AttackRefusal::kNoSafeFallback));  // 00477660 case 0x65 -> 7
    pendingFlankConfirm_ = PendingFlankConfirm{plan, choice, charge, chargeRolls,
        model_.state.units[size_t(plan.attackerIdx)], targetSnapshots(model_.state, plan.targetHexId),
        model_.state.currentSide};
    return {};  // synthetic placeholder -- caller checks pendingFlankConfirm() first
}

AttackResult BattleScreenInput::resolvePendingFlankConfirm(bool yes) {
    if (!pendingFlankConfirm_) return {};
    const PendingFlankConfirm pending = std::move(*pendingFlankConfirm_);
    pendingFlankConfirm_.reset();
    // 416d9f -> 00490330 default arm. Code -1 keeps an armed Charge (00491260 does not clear it).
    if (!yes) return rejectAttackPlan(attackRefusal(AttackRefusal::kNoSafeFallback));
    // Port-only defensive path, the Charge/indirect precedent: nothing can intervene while
    // the modal is open, but stale consent never executes.
    if (!orderStateUnchanged(pending.plan.attackerIdx, pending.plan.targetHexId, pending.attackerAtRequest,
                             pending.targetsAtRequest, pending.currentSideAtRequest))
        return rejectAttackPlan({false, kAttackChangedReason});
    return executeAttackPlan(pending.plan, pending.choice, pending.charge, pending.chargeRolls);
}

AttackResult BattleScreenInput::resolvePendingOrderNotice() {
    if (!pendingOrderNotice_) return {};
    const PendingOrderNotice pending = std::move(*pendingOrderNotice_);
    pendingOrderNotice_.reset();
    // Port-only defensive path (the Charge / flank precedent).
    if (!orderStateUnchanged(pending.attackerIdx, pending.targetHexId, pending.attackerAtRequest,
                             pending.targetsAtRequest, pending.currentSideAtRequest))
        return rejectAttackPlan({false, kAttackChangedReason});
    if (pending.indirect) return finishIndirectStackChoice(pending.attackerIdx, *pending.indirect);
    return executeAttackPlan(pending.plan, pending.choice, pending.charge, pending.chargeRolls);
}

AttackResult BattleScreenInput::executeAttackPlan(const AttackPlan& plan, StackTargetChoice choice,
                                                   bool charge, int chargeRolls) {
    // Re-plans with the intent the plan was chosen with: rung 6 reads the attack-from hex,
    // so kArmed and kNone can choose different approaches.
    const auto fresh = planAttack(model_.state, plan.attackerIdx, plan.targetHexId, unitTypes_, weapons_,
                                 model_.set.map, tileInfo_, terrFx_, transFx_, eligibilityOptionsWithCharge(charge));
    if (!fresh.result.ok) return rejectAttackPlan(fresh.result);
    if (!equivalentAttackPlan(plan, *fresh.plan))
        return rejectAttackPlan({false, kAttackChangedReason});
    if (attackUsesRangedLadder(model_.state.units[size_t(plan.attackerIdx)], weapons_)) {
        const auto target = resolveOrDeferStackChoice(plan.attackerIdx, plan.targetHexId);
        if (!target) return {};
        choice = *target;
    }
    AttackOptions opts;
    if (!plan.movement.path.empty()) {
        const auto& attacker = model_.state.units[size_t(plan.attackerIdx)];
        const int outcomeBefore = attacker.outcomeCode;
        opts.beforeApproach = ApproachStats{attacker.stat7, attacker.stat8, attacker.stat9};
        const auto moved = executeMovePath(model_.state, plan.attackerIdx, plan.movement.path,
                                           ruleTables(), &undo_, statRollInputsForRules());
        if (!moved.ok) return rejectAttackPlan(moved);
        const int reached = model_.state.units[size_t(plan.attackerIdx)].hexId;
        if (reached != plan.movement.destinationHexId) {
            // A discovery interrupted the approach. Do not fire from a stale attack hex.
            const auto& path = plan.movement.path;
            const auto at = std::find(path.begin(), path.end(), reached);
            finishMove(plan.attackerIdx, std::vector<int>(path.begin(), at + 1),
                       plan.movement.originHexId, outcomeBefore);
            closeOrder(plan.attackerIdx);
            return {};
        }
        // The approach M also passes useFlee = 0 at 44d53b..44d55f (#174).
        checkBoardExit(plan.attackerIdx, plan.movement.path);
        finishMove(plan.attackerIdx, plan.movement.path, plan.movement.originHexId, outcomeBefore);
        if (afterApproachMoveForTest_) afterApproachMoveForTest_(model_.state);
    }
    opts.choice = choice;
    opts.eligibility.charge = charge ? ChargeIntent::kAccepted : ChargeIntent::kNone;  // 00464a70 returned 0
    opts.chargeRolls = chargeRolls;
    return finalizeAttack(plan.attackerIdx, plan.targetHexId, opts);
}

}  // namespace cwg2
