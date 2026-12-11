#include "shell/screens/battle_screen_input.h"

#include "rules/ai_planner.h"  // aiShouldCharge -- Stage 11 Task 6's own AI charge decision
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

AttackResult BattleScreenInput::finalizeAttack(int unitIdx, int toHexId, AttackOptions opts) {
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
    // #254: a computer Charge keeps its icon through the melee's presentation (showComputerCharge), which
    // the port plays after resolving; the AI's next selection clears it.
    const int attackerSide = model_.state.units[size_t(unitIdx)].side;
    const bool computerCharge = charge == ChargeIntent::kAccepted && model_.state.aiControlled[size_t(attackerSide)];
    const UnitPanelMode modeBefore =
        computerCharge ? selectedUnitMode(model_.state, unitIdx, unitTypes_) : UnitPanelMode::kNone;
    const AttackResult result = resolveAttack(model_.state, unitIdx, toHexId, liveRuleTables(), rng_, &undo_, opts);
    if (result.ok) {
        // The wrappers' 00490290 and input_SelectUnitAndSync (0048aba0:407,760)
        // reset the attacker's panel after every executed attack.
        resetCharge(attackerSide);
        if (computerCharge) hud_.showComputerCharge(attackerSide, unitIdx, modeBefore);
        hud_.setUndoEnabled(!undo_.empty());  // resolveAttack CLEARS undo_ on success (gameplay.md §5)
        recomputeMoveRange();  // the attacker's MP/fired state changed -- shading follows
        // av.md's combat-sound-timing citation: sound plays BEFORE the result
        // modal (gameplay.md §2's own pin) -- resolveAttack has already run
        // (this port resolves the whole attack synchronously, unlike the
        // original's own casualties-after-sound sequencing), so "before the
        // modal" is this port's own faithful equivalent: play here, in
        // finalizeAttack, before returning to the caller that opens
        // presentAttackResult's modal.
        //
        // Action 3=Attack (0048aba0/c510/dee0, the three live ordinary
        // wrappers, av.md's caller census) always plays. Action
        // 7=ArtyShellImpact is the FUN_00490430/00496490 3-then-7 pairing --
        // exclusive to the long-range/artillery-duel path in the original,
        // which this port has no separate code path for (one unified
        // resolveAttack). Attempting the lookup unconditionally and relying
        // on SoundFxTable::selectVoice's own miss (no row) is DATA-gated
        // instead: SOUNDFX.TXT only defines Action 7 rows for the artillery/
        // naval unit-type ids (1006-1012, corpus-verified, soundfx_test.cpp)
        // -- equivalent to, and more precise than, inventing a separate
        // weapon-range/class heuristic this port would otherwise need.
        playUnitVoice(unitIdx, SoundFxAction::kAttack);
        playUnitVoice(unitIdx, SoundFxAction::kArtyShellImpact);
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
    } else {
        // The rejection's sound by refusal code (the 00490330 table). Complete
        // feasibility has already run before any approach movement.
        // presentRefusalCue is a no-op for an AI-controlled acting side (00483e50
        // auto-answers during an AI half), matching presentAttackResult's gate on the
        // modal (battle_screen.cpp).
        presentRefusalCue(result.refusal);
    }
    return result;
}

bool BattleScreenInput::attackWouldExecute(int attackerIdx, int targetHexId) const {
    // Complete ordinary feasibility, including charged movement and reform.
    return planAttack(model_.state, attackerIdx, targetHexId, unitTypes_, weapons_, model_.set.map,
                      tileInfo_, terrFx_, transFx_, eligibilityOptionsForRules()).result.ok;
}

std::optional<StackTargetChoice> BattleScreenInput::resolveOrDeferStackChoice(int unitIdx, int toHexId) {
    // Wave 6 Task A: the modal may only be offered for an attack that will
    // actually EXECUTE -- see attackWouldExecute's own citation. A doomed
    // attack (e.g. a limbered artillery piece, unlimber-gate-rejected) skips
    // straight to kNone below, same as "no modal applies at all" -- the
    // caller's own issueAttackOrderWithChoice planner re-derives and surfaces
    // the real rejection.
    if (!attackWouldExecute(unitIdx, toHexId)) return StackTargetChoice::kNone;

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
    pendingStackChoiceAttack_ = PendingStackChoiceAttack{unitIdx, toHexId, which, std::nullopt};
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

    // Wave 5 Task M: checked BEFORE any move-and-attack repositioning,
    // matching the original's own architecture -- combat_DrlCanWeAttack/
    // FUN_00490430 both run as part of the LEGALITY check, upstream of any
    // move-up command. nullopt means a human must answer a modal first;
    // stashed already, this click is done.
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
    if (model_.state.unitsAt(toHexId).empty() && !model_.state.aiControlled[size_t(sel.side)]) {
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
    const int attackerSide = model_.state.units[size_t(unitIdx)].side;
    const StackChoiceModal which = stackChoiceRequired(model_.state, unitIdx, shot.finalHexId, unitTypes_, weapons_);
    StackTargetChoice choice = StackTargetChoice::kNone;
    if (which != StackChoiceModal::kNone) {
        if (!model_.state.aiControlled[size_t(attackerSide)]) {
            pendingStackChoiceAttack_ = PendingStackChoiceAttack{unitIdx, shot.finalHexId, which, shot};
            return {};  // synthetic placeholder -- caller checks pendingStackChoiceAttack() first
        }
        choice = aiStackChoiceAnswer(which);
    }
    return finalizeAttack(unitIdx, shot.aimedHexId, indirectOptions(shot, choice));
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
    // 00416c10 -- the AI's analog of the arm gesture. Melee only (0048e740/0048dee0
    // clear the Charge mode at entry for Range > 1). The port keeps it a local.
    const bool aiWantsCharge = !armed && model_.state.aiControlled[size_t(side)] && melee &&
        aiShouldCharge(model_.state, unitIdx, toHexId, unitTypes_, weapons_, difficultyForRules());
    const bool charge = (armed || aiWantsCharge) && melee;
    // The shared flag is what the panel's icon draws from (0049af00), so the computer's decision lights it
    // (#254). The refusal rungs below then clear it or keep it as they do the human's.
    if (aiWantsCharge) hud_.showComputerCharge(side, unitIdx, selectedUnitMode(model_.state, unitIdx, unitTypes_));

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
        // The notice belongs to code 0 only: a flank plan never carries one.
        if (plan.ladderNotice && !model_.state.aiControlled[size_t(model_.state.currentSide)]) {
            pendingOrderNotice_ = PendingOrderNotice{*plan.ladderNotice, plan, choice, charge, chargeRolls,
                std::nullopt, plan.attackerIdx, plan.targetHexId, model_.state.units[size_t(plan.attackerIdx)],
                targetSnapshots(model_.state, plan.targetHexId), model_.state.currentSide};
            return {};  // synthetic placeholder -- caller checks pendingOrderNotice() first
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
    std::optional<int> stat9AfterMove;
    if (!plan.movement.path.empty()) {
        const int outcomeBefore = model_.state.units[size_t(plan.attackerIdx)].outcomeCode;
        // 00416c10 runs the ladder once (416d70 call 00491260), then submits M (416ddf call 0044c130)
        // and F (416e7c call 0044c200) and A with no second ladder, so the ladder read the pre-move
        // stat9. M's tail store (45cbc7, #104) is overwritten by A's CR 1 setup store (49619f /
        // 496224) before any original reader sees it. resolveAttack re-runs the ladder (the port's
        // own second check) and must read the value the first run read, so the approach keeps the
        // pre-move stat9 until that setup store.
        const int stat9AtLadder = model_.state.units[size_t(plan.attackerIdx)].stat9;
        // PORT BOUND (#76): the approach M runs 0045c1e0, whose board-exit offer (45c960..45cb26) could
        // ask here, with 'E' queued after the A. The port never offers the exit on an approach move.
        const auto moved = executeMovePath(model_.state, plan.attackerIdx, plan.movement.path,
                                           ruleTables(), &undo_);
        if (!moved.ok) return rejectAttackPlan(moved);
        stat9AfterMove = model_.state.units[size_t(plan.attackerIdx)].stat9;
        model_.state.units[size_t(plan.attackerIdx)].stat9 = stat9AtLadder;
        finishMove(plan.attackerIdx, plan.movement.path, plan.movement.originHexId, outcomeBefore);
        if (afterApproachMoveForTest_) afterApproachMoveForTest_(model_.state);
    }
    AttackOptions opts;
    opts.choice = choice;
    opts.eligibility.charge = charge ? ChargeIntent::kAccepted : ChargeIntent::kNone;  // 00464a70 returned 0
    opts.chargeRolls = chargeRolls;
    const AttackResult result = finalizeAttack(plan.attackerIdx, plan.targetHexId, opts);
    // Port-only: the second ladder refused after the move committed. The original has no such
    // refusal; the move stands, so the mover keeps the move's own stat9 store.
    if (!result.ok && stat9AfterMove) model_.state.units[size_t(plan.attackerIdx)].stat9 = *stat9AfterMove;
    return result;
}

}  // namespace cwg2
