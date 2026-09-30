#include "shell/screens/battle_screen_input.h"

#include "rules/ai_planner.h"  // aiShouldCharge -- Stage 11 Task 6's own AI charge decision
#include "shell/combat_log.h"

namespace cwg2 {

AttackResult BattleScreenInput::resolvePendingChargeAttack(bool yes) {
    if (!pendingChargeAttack_) return {};
    const PendingChargeAttack pending = *pendingChargeAttack_;
    pendingChargeAttack_.reset();
    if (!yes) return {};  // orders.md's own "on modal No, nothing" reading -- no state change, no log
    return issueAttackOrderExecute(pending.unitIdx, pending.toHexId, pending.choice, /*charge=*/true,
                                   pending.plan.rollsUsed);
}

AttackResult BattleScreenInput::finalizeAttack(int unitIdx, int toHexId, StackTargetChoice choice, bool charge,
                                               int chargeRolls) {
    // Stage 9 Task 11: the real Prefs::difficulty + turn-schedule day-phase
    // boost (setPaths/setPrefs's own citation), threaded into resolveAttack's
    // own per-attack org/health decrement package AND (transitively, via
    // resolveAttack's internal prepareAttackFormation call, combat.cpp) the
    // melee-reform formation-fatigue decrement -- was resolveAttack's own
    // literal-0 defaults, combat.h's own resolveAttack citation's disclosed
    // pre-existing gap, now paid off.
    // Stage 11 Task 5: `charge`/`chargeRolls` -- the ALREADY-DECIDED Charge
    // outcome (issueAttackOrderWithChoice's own citation has the full
    // decision; this method only forwards it into AttackOptions, same as
    // `choice` above).
    AttackOptions opts;
    opts.choice = choice;
    opts.difficulty = difficultyForRules();
    opts.timeOfDayBonus = dayPhaseBonusForRules();
    opts.charge = charge;
    opts.chargeRolls = chargeRolls;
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
        // citation) never logs. `chargeRolls` is this method's own parameter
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
                                      combatLogUnitLabel(model_, unitIdx), chargeRolls, result.chargeCost,
                                      model_.state.moralePool[size_t(model_.state.units[size_t(unitIdx)].side)]);
            }
        }
    } else {
        // The out-of-range rejection hint (gameplay.md §2's verbatim string, or
        // resolveAttack's own reason when it has one). Set here rather than at each
        // caller: the map hint is neither read nor invalidated by the move-and-attack
        // rollback, so that branch just does its undo housekeeping afterwards.
        // rejectHint itself is a no-op for an AI-controlled acting side (Wave 8
        // Task R fix, its own citation) -- an AI-issued rejection must be a
        // complete no-op presentation-wise, matching presentAttackResult's own
        // sibling gate on the modal (battle_screen.cpp) -- both halves of
        // "modal + hint + beep" the owner's playtest bug report covers.
        rejectHint(result.reason, "Sir, there is no chance of attacking that enemy at this range.");
    }
    return result;
}

std::optional<int> BattleScreenInput::selectApproachHex(int unitIdx, int targetHexId, int weaponRange) const {
    if (!moveRange_) return std::nullopt;
    const int selHex = model_.state.units[size_t(unitIdx)].hexId;
    std::optional<int> best;
    int bestCost = 0;
    for (const auto& [h, cost] : *moveRange_) {
        if (h == selHex) continue;  // the current hex is already known out of reach (caller's branch)
        if (!withinWeaponReach(h, targetHexId, weaponRange)) continue;
        // Nearest-by-path-cost firing position, ties broken by lowest hexId for
        // determinism. FLAGGED DIVERGENCE from the pin: 00416c10:106 takes the
        // PENULTIMATE hex of state_ComputeMovePath's single path to the target
        // (`aiStack_4b8[local_580]` = path[numSteps-2], the last hex before the
        // enemy-occupied target). This port cannot path ONTO the enemy hex --
        // computeMovePath/legalMoves hard-block enemy-occupied destinations
        // (movement.h) -- so it cannot read that exact penultimate hex; it picks
        // instead the cheapest-to-reach hex that is itself within weapon reach of
        // the target (the SAME firing position the pass-4 shading already treats as
        // attackable). For the common melee/short-range case the cheapest such hex
        // coincides with the pathfinder's penultimate step; a future pass wanting
        // byte-exact parity would need a computeMovePath variant that paths to an
        // adjacency OF the target rather than the target itself.
        if (!best || cost < bestCost || (cost == bestCost && h < *best)) {
            best = h;
            bestCost = cost;
        }
    }
    return best;
}

bool BattleScreenInput::attackWouldExecute(int attackerIdx, int targetHexId) const {
    // Wave 6 Task C: now a thin caller of the SAME attackEligibilityFrom
    // predicate the shading overlay uses (recomputeMoveRange's own citation),
    // probed at the attacker's CURRENT hex/MP -- battle_screen_input.h's own
    // citation on why this stays current-hex-only (move-and-attack is a
    // caller-level decision, upstream of this probe). attackEligibilityFrom
    // is READ-ONLY (composes computeAttackFormationPreview/
    // computeAttackMpCostPreview, neither of which mutates), so the scratch
    // BattleState copy this function used to need (to keep
    // prepareAttackFormation's real reform-MP mutation from leaking into
    // model_.state before a human answers the stack-choice modal) is gone --
    // there is no mutation left to protect against.
    const BattleUnit& atk = model_.state.units[size_t(attackerIdx)];
    return attackEligibilityFrom(model_.state, attackerIdx, atk.hexId, atk.mp, targetHexId, unitTypes_, weapons_,
                                 model_.set.map, tileInfo_, terrFx_, transFx_)
        .ok;
}

std::optional<StackTargetChoice> BattleScreenInput::resolveOrDeferStackChoice(int unitIdx, int toHexId) {
    // Wave 6 Task A: the modal may only be offered for an attack that will
    // actually EXECUTE -- see attackWouldExecute's own citation. A doomed
    // attack (e.g. a limbered artillery piece, unlimber-gate-rejected) skips
    // straight to kNone below, same as "no modal applies at all" -- the
    // caller's own finalizeAttack/resolveAttack call re-derives and surfaces
    // the real rejection.
    if (!attackWouldExecute(unitIdx, toHexId)) return StackTargetChoice::kNone;

    const StackChoiceModal which = stackChoiceRequired(model_.state, unitIdx, toHexId, unitTypes_, weapons_);
    if (which == StackChoiceModal::kNone) return StackTargetChoice::kNone;

    const int side = model_.state.units[size_t(unitIdx)].side;
    if (model_.aiControlled[size_t(side)]) {
        // AI never opens a modal (same gating pattern ai_turn_driver.cpp
        // already uses elsewhere, e.g. bulk resupply) -- passes the pinned
        // constant explicitly [RE FUN_00477660 case 0x69->kBothUnits /
        // 0x68->kJustCombat] rather than relying on kNone's own identical
        // fallback, for clarity/testability at the call site.
        return which == StackChoiceModal::kFishInBarrel ? StackTargetChoice::kBothUnits
                                                          : StackTargetChoice::kJustCombat;
    }
    // Human: stash and defer -- BattleScreen notices pendingStackChoiceAttack()
    // and opens the matching modal; resolvePendingStackChoiceAttack replays
    // this same attack once the human answers.
    pendingStackChoiceAttack_ = PendingStackChoiceAttack{unitIdx, toHexId, which};
    return std::nullopt;
}

AttackResult BattleScreenInput::resolvePendingStackChoiceAttack(StackTargetChoice choice) {
    if (!pendingStackChoiceAttack_) return {};
    const PendingStackChoiceAttack pending = *pendingStackChoiceAttack_;
    pendingStackChoiceAttack_.reset();
    return issueAttackOrderWithChoice(pending.unitIdx, pending.toHexId, choice);
}

AttackResult BattleScreenInput::issueAttackOrder(int toHexId) {
    if (!model_.selectedUnit) return {};
    const int unitIdx = *model_.selectedUnit;
    const BattleUnit& sel = model_.state.units[size_t(unitIdx)];
    // Orders can only be issued for the side whose half is live (same
    // currentSide framing as issueMoveOrder/handleMapRightClick's own
    // citations).
    if (sel.side != model_.state.currentSide) return {};

    // Wave 5 Task M: checked BEFORE any move-and-attack repositioning,
    // matching the original's own architecture -- combat_DrlCanWeAttack/
    // FUN_00490430 both run as part of the LEGALITY check, upstream of any
    // move-up command. nullopt means a human must answer a modal first;
    // stashed already, this click is done.
    const std::optional<StackTargetChoice> choice = resolveOrDeferStackChoice(unitIdx, toHexId);
    if (!choice) return {};
    return issueAttackOrderWithChoice(unitIdx, toHexId, *choice);
}

AttackResult BattleScreenInput::issueAttackOrderWithChoice(int unitIdx, int toHexId, StackTargetChoice choice) {
    const BattleUnit& sel = model_.state.units[size_t(unitIdx)];
    const int side = sel.side;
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
        // fromHexId: the SAME move-and-attack approach-hex gate
        // issueAttackOrderExecute's own citation documents below, computed
        // HERE too -- planCharge needs to know, BEFORE dispatch, which hex
        // the charger will actually be standing on (orders.md's own Flow
        // step 5, `DAT_004f9ed4` "the penultimate move-path hex" citation),
        // not the unit's CURRENT hex when a move-and-attack applies.
        const std::vector<int>& occupants = model_.state.unitsAt(toHexId);
        const bool enemyTarget =
            !occupants.empty() && model_.state.units[size_t(occupants[0])].side != model_.state.currentSide;
        std::optional<int> approach;
        if (enemyTarget && !sel.fired && sel.supply > 0 && !withinWeaponReach(sel.hexId, toHexId, range))
            approach = selectApproachHex(unitIdx, toHexId, range);
        const int fromHexId = approach.value_or(sel.hexId);

        const ChargePlan plan = planCharge(model_.state, unitIdx, toHexId, fromHexId, unitTypes_, weapons_, terrFx_,
                                           transFx_, tileInfo_, model_.set.map);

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
                return issueAttackOrderExecute(unitIdx, toHexId, choice, /*charge=*/false, /*chargeRolls=*/0);
            }
            if (!plan.needsConfirm) {
                // Free charge -- same "issue at once" reading the human path
                // uses just below.
                return issueAttackOrderExecute(unitIdx, toHexId, choice, /*charge=*/true, /*chargeRolls=*/0);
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
                return issueAttackOrderExecute(unitIdx, toHexId, choice, /*charge=*/true, plan.rollsUsed);
            }
            return issueAttackOrderExecute(unitIdx, toHexId, choice, /*charge=*/false, /*chargeRolls=*/0);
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
            return issueAttackOrderExecute(unitIdx, toHexId, choice, /*charge=*/true, /*chargeRolls=*/0);
        }
        // Needs a human confirm -- unreachable for an AI attacker (the
        // `aiWantsCharge` branch above already returned before this point):
        // `wasArmed` can never be true for an AI-controlled side to begin
        // with (armCharge() only ever sets chargeArmed_ via BattleScreen's
        // own human panel-click dispatch, gated !aiTurn there), so reaching
        // HERE means a human attacker armed the charge.
        pendingChargeAttack_ = PendingChargeAttack{unitIdx, toHexId, choice, plan};
        return {};  // synthetic placeholder -- caller checks pendingChargeAttack() first
    }

    return issueAttackOrderExecute(unitIdx, toHexId, choice, /*charge=*/false, /*chargeRolls=*/0);
}

AttackResult BattleScreenInput::issueAttackOrderExecute(int unitIdx, int toHexId, StackTargetChoice choice,
                                                        bool charge, int chargeRolls) {
    const BattleUnit& sel = model_.state.units[size_t(unitIdx)];
    // MOVE-AND-ATTACK in one click (Stage 6 playtest pass 5 item 2,
    // input_HandleAttackClick 00416c10:103-153). When the target is NOT within
    // weapon reach of the unit's CURRENT hex but the unit can MOVE to a firing
    // position and attack this turn, the original's single attack click does BOTH:
    // after combat_DrlCanWeAttack passes (iVar3==0, :102) it MOVES the unit to the
    // approach hex (:103-127), auto-reforms (:128-153), then submits the attack
    // (:154+) -- the whole thing budgeted against MP by FUN_00491760. Orchestrated
    // here in the INPUT layer, composing the existing rules calls (executeMove via
    // issueMoveOrder, then resolveAttack) exactly as the original's handler composes
    // input_BuildMoveCommand + input_BuildAttackCommand -- so rules::resolveAttack
    // stays pure (no move buried inside it). Gated to the case that actually needs
    // it: an enemy target out of current reach, with the whole-set attack gates open
    // (moving can't rescue a unit that has already fired or is out of supply -- those
    // fall straight through to resolveAttack's canonical rejection below).
    const int range = weaponIntCol(sel, weapons_, "Range", 0);
    const std::vector<int>& occupants = model_.state.unitsAt(toHexId);
    const bool enemyTarget =
        !occupants.empty() && model_.state.units[size_t(occupants[0])].side != model_.state.currentSide;
    // Move-and-attack is Range<=1 only (Stage 7 Task 9 Wave 2, owner bug #6):
    // combat_DrlCanWeAttack (Range<=1) computes a real move-up path before
    // firing; FUN_00490430 (Range>1, true long-range/artillery) has no
    // movement step at all -- see recomputeMoveRange's own citation for the
    // full RE trail. A Range>1 unit out of current reach just falls through
    // to the direct resolveAttack call below, which correctly rejects it.
    if (range <= 1 && enemyTarget && !sel.fired && sel.supply > 0 && !withinWeaponReach(sel.hexId, toHexId, range)) {
        if (const std::optional<int> approach = selectApproachHex(unitIdx, toHexId, range)) {
            // issueMoveOrder charges the move MP, clears dug-in, starts the walk
            // animation (moveAnim_), and pushes the move onto undo_.
            const OrderResult moved = issueMoveOrder(*approach);
            if (moved.ok) {
                const AttackResult atk = finalizeAttack(unitIdx, toHexId, choice, charge, chargeRolls);
                if (!atk.ok) {
                    // The reform/attack was unaffordable from the approach hex.
                    // 00416c10 budgets move+form+attack TOGETHER and only commits
                    // the move once the whole thing fits; this port commits the move
                    // then rolls it back on an unaffordable attack, leaving the click
                    // a true no-op (the "no state change" the pass-5 brief requires).
                    // resolveAttack rejects BEFORE it clears undo_ (canAttackHex /
                    // prepareAttackFormation run first, combat.cpp), so the move's
                    // undo entry is still on the stack to pop. finalizeAttack already
                    // set the rejection hint.
                    undo_.undoLast(model_.state);
                    moveAnim_.reset();
                    hud_.setUndoEnabled(!undo_.empty());
                    recomputeMoveRange();
                }
                return atk;
            }
        }
    }

    // Direct attack (already in reach) OR no reachable firing position: resolve /
    // reject from the current hex (finalizeAttack sets the rejection hint itself).
    return finalizeAttack(unitIdx, toHexId, choice, charge, chargeRolls);
}

}  // namespace cwg2
