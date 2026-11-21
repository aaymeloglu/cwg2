#include "rules/melee_resolution.h"

#include <optional>
#include <vector>

namespace cwg2 {

MeleeDispatchReason meleeDispatchReasonFor(const BattleUnit& occupant, int dir, const SpreadTable& unitTypes) {
    if (dir >= 0 && occupant.attackedFromDir[size_t(oppositeHexDirection(dir))]) return MeleeDispatchReason::kRear;
    if (occupant.formation != 0 || occupant.outcomeCode != 0) return MeleeDispatchReason::kOrdinary;
    switch (unitClassOf(occupant, unitTypes)) {
        case 1: case 2: case 7: case 8: case 9: case 10: return MeleeDispatchReason::kSurprise;
        default: return MeleeDispatchReason::kOrdinary;
    }
}

MeleeDispatchReason classifyMeleeDispatch(BattleState& state, int attackerIdx, int targetHexId,
                                          const SpreadTable& unitTypes, const SpreadTable& weapons, bool mark) {
    const std::vector<int>& occupants = state.unitsAt(targetHexId);
    if (occupants.empty()) return MeleeDispatchReason::kOrdinary;
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    const auto [fromCol, fromRow] = hexColRow(attacker.hexId);
    const auto [toCol, toRow] = hexColRow(targetHexId);
    const int dir = hexDirection(toCol, toRow, fromCol, fromRow);
    if (dir < 0) return MeleeDispatchReason::kOrdinary;  // not adjacent: the direction log does not apply
    const MeleeDispatchReason reason = meleeDispatchReasonFor(state.units[size_t(occupants[0])], dir, unitTypes);
    if (mark && weaponIntCol(attacker, weapons, "Range", 0) <= 1)
        for (int idx : occupants) state.units[size_t(idx)].attackedFromDir[size_t(dir)] = true;
    return reason;
}

const MeleeWrapperSpec& meleeWrapperSpecFor(CombatDispatch dispatch) {
    return dispatch == CombatDispatch::kRearAttack ? kRearMeleeWrapper : kOrdinaryMeleeWrapper;
}

void resolveMeleeAttack(MeleeContext& ctx) {
    AttackStepInputs& in = ctx.in;
    BattleState& state = in.state;
    const RuleTables& t = in.tables;
    AttackResult& result = ctx.result;
    const MeleeWrapperSpec& spec = ctx.spec;
    const int att = ctx.attackerIdx;
    const int primary = ctx.defenders.empty() ? -1 : ctx.defenders[0];

    // predictBreakOutcome (combat.h's own citation, W1-B fix round 2): evaluated HERE, before the
    // per-defender casualty loop can zero out and evict the primary defender, matching the original's own
    // earliest call site -- `0048aba0`/`0048c510` call `FUN_00464760` before that round's own
    // severity/firepower calc, reading the defender's then-current hex occupancy. Calling it after the loop
    // would read a just-evicted defender's hex as EMPTY rather than single-occupant, changing ratio1 to 0 and
    // making `wellSupported` reachable -- an artifact of this port's own eviction timing. Interim: part B T5
    // moves it to each wrapper's own ratchet point.
    // Diagnostic until the body commit uses it: 00464330 per defender slot, before any fire (T5 head).
    for (size_t i = 0; i < ctx.defenders.size() && i < result.defenderPreFireOutcome.size(); ++i)
        result.defenderPreFireOutcome[i] = static_cast<int>(predictDefenderPreFire(
            state, ctx.defenders[i], att, t, in.rolls.difficulty, ctx.opts.charge, spec.coverRearState));

    MoraleOutcome predicted = MoraleOutcome::kStandFast;
    if (primary >= 0)
        predicted = predictBreakOutcome(state, att, primary, t.unitTypes, t.weapons, t.terrFx, t.transFx, t.tileInfo,
                                        t.map, in.rolls.difficulty, spec.coverRearState);
    result.attackerSlotOutcome = static_cast<int>(predicted);

    // Stage 8 W3: the primary defender's own forward-round severity, kept so the "exchange 2" doubling below
    // can reuse it (a disclosed, bounded approximation; T7 deletes it).
    double primarySeverity = 0.0;
    bool havePrimarySeverity = false;
    for (int def : ctx.defenders) {
        if (state.units[size_t(def)].men <= 0) continue;
        const FirePowerContext fire{.formula = FirePowerFormula::kForward,
                                    .scaleDownFlag = spec.attackerScaleDownFlag,
                                    .twoDefenderStack = false,
                                    .stackChoice = ctx.opts.choice,
                                    .coverMode = FirePowerCoverMode::kNaturalForMelee,
                                    .coverRearState = spec.coverRearState,
                                    .indirectFireMultiplier = 1.0,
                                    .difficulty = in.rolls.difficulty};
        // Main/forward round: the defender is the victim -> Prepared cover is eligible (Batch C2; a dug-in
        // defender is protected). The leader roll's rear bonus is keyed on the wrapper (0048c510); interim,
        // part B T5 pins 00462a60's fifth argument / 00462b80's rear input.
        const ShotResult shot = fireShot(in, att, def, fire, /*preparedCoverEligible=*/true, /*leaderArg=*/0,
                                         /*leaderRearBonus=*/spec.coverRearState, &result.defenderCasualties);
        ctx.defenderCasualtiesByIdx.emplace_back(def, shot.casualties.menKilled);
        tallyLeaderCasualty(result, shot.casualties, /*victimIsAttacker=*/false);
        if (def == primary) {
            primarySeverity = shot.severity;
            havePrimarySeverity = true;
        }
        // Stage 8 W3 per-attack org/health decrement, DEFENDER role (severityClass 3): terrain, then hot-lead
        // from this defender's own casualty severity.
        if (state.units[size_t(def)].men > 0) applyRoleDecrement(in, def, TerrainDamageClass::kDefend, shot.severity);
        // Per-attack morale refresh (00467860, CR 0x1c/0x1d, issue #16): this defender's stat9 off its own
        // just-applied casualties, BEFORE the rout/retreat check reads it (what makes retreatCheck's stat9<2
        // escape live). Skipped for a dead unit.
        if (state.units[size_t(def)].men > 0) refreshUnitMorale(state, def, t);
        resolveDefenderMorale(in, result, def, att, ctx.attackerHex, spec.coverRearState, primary);
    }

    // Melee/rear-attack second exchange (`local_14` in 0048aba0, `local_10` in 0048c510) [RE
    // 0048aba0:42-43,329; 0048c510:41-42,330]. Both wrappers set the SAME two flags at entry -- `g_HthcfMode =
    // (param_4==3); DAT_004f4924 = g_HthcfMode;` -- then gate exchange 2 with the IDENTICAL conjunct: `if
    // ((DAT_00519e48 != 0) || (local_1x == 0 && g_HthcfMode == 0)) goto <force local_1x = 2>` (`local_1x`
    // already 0 unless a hex-capture sub-branch set it to 1; `DAT_00519e48 == 0` means "defender still
    // standing"). So exchange 2 is SKIPPED only when the defender stood fast, the hex is still occupied (no
    // capture), AND `g_HthcfMode != 0` -- an ordinary un-toggled attack always has `g_HthcfMode == 0`,
    // satisfying the OR's second conjunct on its own, so exchange 2 fires unconditionally for both wrappers
    // in that case.
    //
    // Port rule: `g_HthcfMode` is modeled as `AttackOptions::charge` -- a charge is the one case where the
    // flag is set, so exchange 2 is skipped iff the defender also stood fast with the hex still occupied, for
    // kMelee AND kRearAttack dispatch alike.
    //
    // CORRECTED (Stage 11 Task 4 fix round): 0048c510:330 carries the same conjunct as 0048aba0:329 -- an
    // earlier pass's "0048c510 has no g_HthcfMode conjunct" claim was wrong.
    const bool chargeStandFastSkip = ctx.opts.charge && result.defenderOutcomeKind == CombatOutcomeKind::kNone &&
                                     !result.defenderRetreated && !result.defenderDestroyed &&
                                     !state.unitsAt(ctx.targetHex).empty();
    const bool secondExchangeFires = !chargeStandFastSkip;
    result.exchanges = secondExchangeFires ? 2 : 1;

    // Return-fire round: the primary defender fires back at the attacker when it is alive and the attacker is
    // within its reach (returnShotInReach; melee keeps mutual fire, an adjacent attacker is 1 hex away).
    // WATCH S15-B3: the defender's morale (rout collapse, retreat) already ran in the loop above, so a routed
    // defender still in reach fires back in formation 0; the original fires before any rout store.
    //
    // Per-shot rear flag: return fire passes false for its non-cover effects. RESOLVED by raw-disasm (Stage
    // 6 Task 15 F2, combat.md backlog item 8): combat_DrlCheckRearAttack (00463840) is called at most once
    // per attack, only in the FORWARD loop, and none of the return round's callees (severity 00462700,
    // cover-term 00466220, leader-roll 00462b80, apply-casualty 00462a60) read the forward flag as a hidden
    // global; 00462a60's leader roll passes param_6 = 0 here. Separately, the rear wrapper sets attack-wide
    // DAT_004ee810; Stage 12 carries it as `coverRearState` through return fire. Formula: the melee wrappers'
    // return shot uses 00465830 (HandtoHand column, no long-range/9 discount, 1/6-not-hard-zero supply),
    // which fixes cover mode 1. Interim: part B T5 replaces this single return shot with the defenders'
    // volley (every defender, F mode 0 with the scale-down flag).
    double returnSeverity = 0.0;
    bool haveReturnSeverity = false;
    if (primary >= 0 && state.units[size_t(primary)].men > 0 && returnShotInReach(state, t.weapons, primary, att)) {
        // H with the scale-down flag (the old gate: a Range-0 overall attacker and a defender shot).
        const FirePowerContext fire{.formula = FirePowerFormula::kHandToHand,
                                    .scaleDownFlag = true,
                                    .twoDefenderStack = false,
                                    .stackChoice = StackTargetChoice::kNone,
                                    .coverMode = FirePowerCoverMode::kNaturalForMelee,
                                    .coverRearState = spec.coverRearState,
                                    .indirectFireMultiplier = 1.0,
                                    .difficulty = in.rolls.difficulty};
        // Return-fire round: the attacker is the victim -> param_5=1 forces Natural cover (Batch C2), never
        // Prepared.
        const ShotResult shot = fireShot(in, primary, att, fire, /*preparedCoverEligible=*/false, /*leaderArg=*/0,
                                         /*leaderRearBonus=*/false, &result.attackerCasualties);
        tallyLeaderCasualty(result, shot.casualties, /*victimIsAttacker=*/true);
        returnSeverity = shot.severity;
        haveReturnSeverity = true;
        // Stage 8 W3 per-attack org/health decrement, ATTACKER role, hot-lead component (severityClass 4's
        // hot-lead pair) ONLY: present in the melee wrappers' return-fire pre-step (both hot-lead pairs fire
        // every exchange). Its terrain sibling is the attacker's unconditional terrain call below, in the
        // OPPOSITE order (hot-lead first, terrain after), so it is not folded into applyRoleDecrement.
        if (state.units[size_t(att)].men > 0)
            applyHotLeadStatDamage(state, att, TerrainDamageClass::kAttack, shot.severity, in.rolls);
        // Per-attack morale refresh, attacker role (the SAME CR 0x1c mechanic as the defender refresh above),
        // placed right after the only round that applies casualties to the attacker: a documented SAFE
        // SIMPLIFICATION (combat.h's refreshUnitMorale PORT-RULE citation). Skipped for a dead unit.
        if (state.units[size_t(att)].men > 0) refreshUnitMorale(state, att, t);
        // Presentation outcome (AttackResult::attackerOutcomeKind): casualties alone destroyed the attacker.
        if (state.units[size_t(att)].men <= 0) result.attackerOutcomeKind = CombatOutcomeKind::kSurrenderDestroy;
    }

    // Stage 8 W3 per-attack org/health decrement, ATTACKER role, terrain component ONLY, once per attack,
    // gated only on the attacker still being alive.
    if (state.units[size_t(att)].men > 0) applyRoleDecrement(in, att, TerrainDamageClass::kAttack, std::nullopt);

    // Stage 8 W3 -- the second exchange (secondExchangeFires, above): re-applies BOTH roles' decrement a second
    // time. Terrain is a fresh, severity-independent re-roll; hot-lead REUSES each role's own forward/return
    // severity already computed above rather than running a second, unmodeled casualty round -- a disclosed,
    // bounded approximation. The attacker's hot-lead re-application is skipped if no return-fire severity
    // exists to reuse (defender destroyed/out of reach before firing back). T7 deletes it (the oracle fit:
    // one exchange reproduces a2-a5).
    if (secondExchangeFires) {
        if (primary >= 0 && state.units[size_t(primary)].men > 0)
            applyRoleDecrement(in, primary, TerrainDamageClass::kDefend,
                               havePrimarySeverity ? std::optional<double>(primarySeverity) : std::nullopt);
        if (state.units[size_t(att)].men > 0)
            applyRoleDecrement(in, att, TerrainDamageClass::kAttack,
                               haveReturnSeverity ? std::optional<double>(returnSeverity) : std::nullopt);
    }

    // Flat per-attack ammo cost (CR 0xd, AttackResult::supplyCost). Port bound: the port's morale checks
    // above read the pre-cost supply; part B T5 moves it to each wrapper's position (melee half of #50,
    // WATCH S15-B14).
    BattleUnit& attacker = state.units[size_t(att)];
    if (attacker.supply > 0) {
        attacker.supply -= 1;
        result.supplyCost = 1;
    }
}

}  // namespace cwg2
