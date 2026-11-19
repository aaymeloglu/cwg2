#include "shell/screens/battle_screen_input.h"

#include "rules/ai_planner.h"  // aiShouldCharge -- Stage 11 Task 6's own AI charge decision
#include "rules/presentation.h"  // attackRefusalFeedback -- presentRefusalCue
#include "shell/combat_log.h"

namespace cwg2 {

namespace {
// Stale consent (Charge, indirect fire) or a plan that changed before execution.
const char* const kAttackChangedReason = "Sir, this attack has changed. Issue a new order.";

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

void BattleScreenInput::presentRefusalCue(const std::string& reason, AttackRefusal refusal) {
    if (model_.aiControlled[size_t(model_.state.currentSide)]) return;  // Q12
    const AttackRefusalFeedback feedback = attackRefusalFeedback(refusal);
    switch (feedback.kind) {
        case RefusalPresentation::kPortGate:
            rejectHint(reason, kPortGateFallbackText);
            return;
        case RefusalPresentation::kMessage:
            // 00490330's message arms call 004b55a0: a dialog only (presentAttackResult);
            // no sound, no message-bar write.
            return;
        case RefusalPresentation::kReasonThenNoSir:
            if (!reason.empty()) hud_.setMapHint(reason);
            playRow(kSoundFxNoSirRow);
            return;
        case RefusalPresentation::kNoSir:
            playRow(kSoundFxNoSirRow);  // 490341..49035a audio_PlaySfx(4,1)
            return;
        case RefusalPresentation::kSilent:
            return;  // 4903f3 bare ret
    }
}

AttackResult BattleScreenInput::rejectAttackPlan(const OrderResult& result) {
    presentRefusalCue(result.reason, result.refusal);
    AttackResult rejected;
    rejected.reason = result.reason;
    rejected.refusal = result.refusal;
    return rejected;
}

AttackResult BattleScreenInput::resolvePendingChargeAttack(bool yes) {
    if (!pendingChargeAttack_) return {};
    const PendingChargeAttack pending = std::move(*pendingChargeAttack_);
    pendingChargeAttack_.reset();
    if (!yes) return {};
    const auto fresh = planAttack(model_.state, pending.unitIdx, pending.toHexId, unitTypes_, weapons_,
                                 model_.set.map, tileInfo_, terrFx_, transFx_, eligibilityOptionsForRules());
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
    return executeAttackPlan(pending.attackPlan, pending.choice, true, charge.rollsUsed);
}

AttackResult BattleScreenInput::finalizeAttack(int unitIdx, int toHexId, AttackOptions opts) {
    // Stage 9 Task 11: the real Prefs::difficulty + turn-schedule day-phase
    // boost (setPaths/setPrefs's own citation), threaded into resolveAttack's
    // own per-attack org/health decrement package AND (transitively, via
    // resolveAttack's internal prepareAttackFormation call, combat.cpp) the
    // melee-reform formation-fatigue decrement -- was resolveAttack's own
    // literal-0 defaults, combat.h's own resolveAttack citation's disclosed
    // pre-existing gap, now paid off.
    // Callers set the order's own decisions (choice, the ALREADY-DECIDED
    // Charge outcome -- issueAttackOrderWithChoice's own citation -- and an
    // indirect order's rolled shot); this method fills the shell-owned rest.
    opts.difficulty = difficultyForRules();
    opts.timeOfDayBonus = dayPhaseBonusForRules();
    opts.lineOfFire = lineOfFireForRules();  // P-5: AI attacks share this seam
    // Cannot differ from the ladder's: every entry re-runs the ladder with the builder in the same call,
    // and the resumed stack-choice modal blocks end-turn and update() while it is open.
    opts.night = nightForRules();
    const AttackResult result = resolveAttack(model_.state, unitIdx, toHexId, unitTypes_, weapons_, terrFx_,
                                              transFx_, tileInfo_, model_.set.map, rng_, &undo_, opts);
    if (result.ok) {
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
        // `result.charged`, NOT the `charge` parameter above, so a charge
        // requested against a Range>1/short-no-return dispatch (which
        // resolveAttack silently ignores, AttackOptions::charge's own
        // citation) never logs. `opts.chargeRolls` is the caller's value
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
    } else {
        // The rejection's hint and sound by refusal code (Stage 15 T3, the
        // 00490330 table). Complete feasibility has already run before any
        // approach movement.
        // presentRefusalCue is a no-op for an AI-controlled acting side (Wave 8
        // Task R fix, Q12) -- an AI-issued rejection must be a
        // complete no-op presentation-wise, matching presentAttackResult's own
        // sibling gate on the modal (battle_screen.cpp) -- both halves of
        // "modal + hint + beep" the owner's playtest bug report covers.
        presentRefusalCue(result.reason, result.refusal);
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
    if (model_.aiControlled[size_t(side)]) {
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
    clearChargeArmed(sel.side);  // "any attack by the unit clears" (issueAttackOrderWithChoice)
    const OrderResult legal = indirectTargetEligibility(model_.state, unitIdx, toHexId, unitTypes_, weapons_,
                                                        model_.set.map, tileInfo_, terrFx_, transFx_,
                                                        eligibilityOptionsForRules());
    if (!legal.ok) return rejectAttackPlan(legal);
    // 00490430:75-91: an empty aimed hex asks first (string 407); the AI's
    // 00477660 case 0x77 answers Yes with no draw.
    if (model_.state.unitsAt(toHexId).empty() && !model_.aiControlled[size_t(sel.side)]) {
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
    const std::vector<int>& finalOccupants = model_.state.unitsAt(shot.finalHexId);
    const int attackerSide = model_.state.units[size_t(unitIdx)].side;
    if (!finalOccupants.empty() && model_.state.units[size_t(finalOccupants[0])].side == attackerSide)
        return finalizeAttack(unitIdx, shot.aimedHexId, indirectOptions(shot, StackTargetChoice::kJustArtillery));
    const StackChoiceModal which = stackChoiceRequired(model_.state, unitIdx, shot.finalHexId, unitTypes_, weapons_);
    StackTargetChoice choice = StackTargetChoice::kNone;
    if (which != StackChoiceModal::kNone) {
        if (!model_.aiControlled[size_t(attackerSide)]) {
            pendingStackChoiceAttack_ = PendingStackChoiceAttack{unitIdx, shot.finalHexId, which, shot};
            return {};  // synthetic placeholder -- caller checks pendingStackChoiceAttack() first
        }
        choice = aiStackChoiceAnswer(which);
    }
    return finalizeAttack(unitIdx, shot.aimedHexId, indirectOptions(shot, choice));
}

AttackResult BattleScreenInput::issueAttackOrderWithChoice(int unitIdx, int toHexId, StackTargetChoice choice) {
    const auto planned = planAttack(model_.state, unitIdx, toHexId, unitTypes_, weapons_, model_.set.map,
                                    tileInfo_, terrFx_, transFx_, eligibilityOptionsForRules());
    if (unitIdx < 0 || size_t(unitIdx) >= model_.state.units.size()) return rejectAttackPlan(planned.result);
    const BattleUnit& sel = model_.state.units[size_t(unitIdx)];
    const int side = sel.side;
    if (side != model_.state.currentSide) return {};
    const int range = weaponIntCol(sel, weapons_, "Range", 0);

    // Stage 11 Task 5 (orders.md "1b. Charge"): the Charge decision -- read
    // BEFORE clearing, since clearing must still happen even when the flag
    // was already false or Range>1 rules Charge out entirely ("any attack by
    // the unit clears" -- a stale arm must never survive an unrelated
    // attack). `range<=1` mirrors combat.h's own AttackOptions::charge gate
    // (a Range>1/short-no-return attacker "zeroes the option at wrapper
    // entry" -- there is no point even asking planCharge for a dispatch that
    // will ignore the option regardless).
    const bool wasArmed = chargeArmed(side);
    clearChargeArmed(side);
    if (!planned.result.ok) return rejectAttackPlan(planned.result);
    const AttackPlan& attackPlan = *planned.plan;

    // Stage 11 Task 6 (orders.md "AI verdict"): the AI seat's OWN charge
    // decision -- `ai_DrlShouldCharge`/`FUN_004373d0`, the executor-side
    // analog of the human's `armCharge()` panel gesture (which can never be
    // true for an AI-controlled side to begin with -- `wasArmed`'s own
    // citation above). Melee-only (`range<=1`, same gate `wasArmed` is
    // already checked against just below -- Charge is melee-only by
    // construction, `0048e740`/`0048dee0`'s own unconditional
    // `g_HthcfMode=0` at entry, orders.md's own Flow step 7 citation).
    // `!wasArmed` is defensive symmetry, not load-bearing (the two are
    // mutually exclusive by construction: `chargeArmed_` is only ever set
    // via a human panel click, gated `!aiControlled` at BattleScreen's own
    // dispatch).
    const bool aiWantsCharge = !wasArmed && model_.aiControlled[size_t(side)] && range <= 1 &&
        aiShouldCharge(model_.state, unitIdx, toHexId, unitTypes_, weapons_);

    if ((wasArmed || aiWantsCharge) && range <= 1) {
        const ChargePlan plan = planCharge(model_.state, unitIdx, toHexId, attackPlan.fromHexId, unitTypes_,
                                           weapons_, terrFx_, transFx_, tileInfo_, model_.set.map);

        if (aiWantsCharge) {
            // Stage 11 Task 6: the AI never opens a modal or shows a notice
            // (same gating pattern ai_turn_driver.cpp/resolveOrDeferStackChoice
            // already use elsewhere) -- `planCharge` still runs the SAME gate
            // `00464a70` runs for a human attempt (this port has no separate
            // `param_4=0` "AI early-checks-only" shape; the pin's own "AI
            // verdict" section only disclosed `ai_DrlShouldCharge`'s OWN
            // predicate as AI-specific, not a second copy of the affordability
            // gate). A refusal here just falls through to an ordinary
            // (non-charge) attack -- `combat_DrlCanWeAttack`'s own
            // `00491260:74-76` "a nonzero gate return clears the flag" reading
            // -- rather than ever being presented.
            if (plan.refusal != ChargeRefusal::kNone) {
                return executeAttackPlan(attackPlan, choice, /*charge=*/false, /*chargeRolls=*/0);
            }
            if (!plan.needsConfirm) {
                // Free charge -- same "issue at once" reading the human path
                // uses just below.
                return executeAttackPlan(attackPlan, choice, /*charge=*/true, /*chargeRolls=*/0);
            }
            // Auto-answer (orders.md's own "Auto-answer verdict" pin,
            // `FUN_00477660` case `0x70`): `plan.cost < moralePool[0] >> 2` --
            // the CONFEDERATE slot, hardcoded, read even for a Union
            // attacker (the original's own genuine quirk -- `DAT_004fd4cc`'s
            // own staleness is NOT replicated here, per the pin's own
            // explicit instruction: this port reads the CURRENT charge's own
            // just-computed cost, not a stale cross-order global this port
            // has no equivalent of).
            const bool autoYes = plan.cost < (model_.state.moralePool[0] >> 2);
            if (autoYes) {
                return executeAttackPlan(attackPlan, choice, /*charge=*/true, plan.rollsUsed);
            }
            return executeAttackPlan(attackPlan, choice, /*charge=*/false, /*chargeRolls=*/0);
        }

        // Refusals present as a NOTICE (BattleScreen's own click dispatch
        // checks consumeChargeRefusalNotice() before presentAttackResult),
        // NOT the ordinary out-of-range attack rejection's modal --
        // mirroring handleManualRallyClick's own refusal presentation, this
        // struct's own citation on why the text can't travel inside an
        // AttackResult a caller would otherwise hand straight to
        // presentAttackResult.
        switch (plan.refusal) {
            case ChargeRefusal::kLosingHeart:
                chargeRefusalNotice_ = kChargeLosingHeartText;
                return {};
            case ChargeRefusal::kInsufficientMorale:
                // string 36 carries no %d's (orders.h's own citation) --
                // cost/pool are populated on `plan` for a future caller that
                // wants them, but the text itself is verbatim, not formatted.
                chargeRefusalNotice_ = kChargeInsufficientMoraleText;
                return {};
            case ChargeRefusal::kNotEnoughSupply:
                chargeRefusalNotice_ = kChargeNotEnoughSupplyText;
                return {};
            case ChargeRefusal::kNone:
                break;
        }
        if (!plan.needsConfirm) {
            // Free charge (an > threshold at roll 0): issue AT ONCE, no modal
            // -- combat_DrlCheckAttackMoraleAffordable's own "an>threshold"
            // return still leaves the affordability flag SET, but this
            // port's own resolveAttack reads needsConfirm==false as exactly
            // that: proceed as a charge, no pool debit request (rollsUsed=0).
            return executeAttackPlan(attackPlan, choice, /*charge=*/true, /*chargeRolls=*/0);
        }
        // Needs a human confirm -- unreachable for an AI attacker (the
        // `aiWantsCharge` branch above already returned before this point):
        // `wasArmed` can never be true for an AI-controlled side to begin
        // with (armCharge() only ever sets chargeArmed_ via BattleScreen's
        // own human panel-click dispatch, gated !aiTurn there), so reaching
        // HERE means a human attacker armed the charge.
        pendingChargeAttack_ = PendingChargeAttack{unitIdx, toHexId, choice, plan, attackPlan, sel,
            targetSnapshots(model_.state, toHexId), model_.state.units[0], model_.state.currentSide};
        return {};  // synthetic placeholder -- caller checks pendingChargeAttack() first
    }

    return executeAttackPlan(attackPlan, choice, /*charge=*/false, /*chargeRolls=*/0);
}

AttackResult BattleScreenInput::executeAttackPlan(const AttackPlan& plan, StackTargetChoice choice,
                                                   bool charge, int chargeRolls) {
    const auto fresh = planAttack(model_.state, plan.attackerIdx, plan.targetHexId, unitTypes_, weapons_,
                                 model_.set.map, tileInfo_, terrFx_, transFx_, eligibilityOptionsForRules());
    if (!fresh.result.ok) return rejectAttackPlan(fresh.result);
    if (!equivalentAttackPlan(plan, *fresh.plan))
        return rejectAttackPlan({false, kAttackChangedReason});
    if (!plan.movement.path.empty()) {
        const int outcomeBefore = model_.state.units[size_t(plan.attackerIdx)].outcomeCode;
        const auto moved = executeMovePath(model_.state, plan.attackerIdx, plan.movement.path, unitTypes_,
            model_.set.map, tileInfo_, terrFx_, transFx_, &undo_);
        if (!moved.ok) return rejectAttackPlan(moved);
        finishMove(plan.attackerIdx, plan.movement.path, plan.movement.originHexId, outcomeBefore);
    }
    AttackOptions opts;
    opts.choice = choice;
    opts.charge = charge;
    opts.chargeRolls = chargeRolls;
    return finalizeAttack(plan.attackerIdx, plan.targetHexId, opts);
}

}  // namespace cwg2
