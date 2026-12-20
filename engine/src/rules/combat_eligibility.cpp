#include "rules/combat_eligibility.h"

#include <algorithm>
#include <vector>

#include "rules/combat.h"        // withinWeaponReach, calcAttackNumberAtHex, effectiveStrength, sumTroopsInHex,
                                 // leaderInfluenceValue; weaponIntCol, weaponIsIndirect and unitClassOf
                                 // come through its combat_basics.h
#include "rules/los.h"           // attackRangeMark -- Line of Fire code 0xc
#include "rules/melee_resolution.h"  // meleeDispatchReasonFor (00463840)
#include "rules/orders.h"        // unitCanChangeFormation, computeAttackFormationPreview, planCharge
#include "rules/presentation.h"  // attackRefusalFeedback
#include "rules/retreat.h"       // hexFacingDirection (00434230)

namespace cwg2 {

namespace {

// Port-only gates (no original code; they run ahead of the ladder): attacker index ->
// side -> already fired -> target occupancy (empty refused unless `allowEmptyTarget`,
// the Stage 14 indirect aimed hex; a friendly hex always refused). Supply and the
// unlimber test are ladder rungs. An unseen enemy is a target like any other (#462): none
// of the 71 004b79b0 call sites lies in 00416c10, 00490430, 00491260, 0048e740 or 00463840,
// and 00490430's target +0xf4 reads (490689, 4906f0) are its indirect block's 0x77 consent.
OrderResult portOnlyGates(const BattleState& state, int attackerIdx, int targetHexId, bool allowEmptyTarget) {
    if (!attackerIndexValid(state, attackerIdx)) return {false, ""};
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    if (attacker.side != state.currentSide) return {false, ""};
    if (attacker.fired) return {false, "This unit has already fired"};
    const std::vector<int>& occupants = state.unitsAt(targetHexId);
    if (occupants.empty()) {
        if (!allowEmptyTarget) return {false, ""};
    } else if (state.units[size_t(occupants[0])].side == attacker.side) {
        return {false, ""};
    }
    return {true, ""};
}

// 00490430 rung 2 (raw 490588, 4905a3): formation 0 and UNITTYPE "Form Change"
// (+0x4c) != 0 -- the same column unitCanChangeFormation reads. Heavy Artillery
// (Form Change 0, corpus-verified) is exempt by data.
bool limbered(const BattleUnit& attacker, const SpreadTable& unitTypes) {
    return attacker.formation == 0 && unitCanChangeFormation(attacker, unitTypes);
}

// The ranged ladder 00490430 (raw 490565..490623, combat.md Q13): the first
// failing rung wins. `fromHexId` is the attacker's own hex (DAT_004f9ed4 there;
// a ranged attack never moves) and `mpRemaining` its live MP.
OrderResult rangedLadder(const BattleState& state, int attackerIdx, int fromHexId, int mpRemaining, int targetHexId,
                         const SpreadTable& unitTypes, const SpreadTable& weapons, const ScenarioMap& map,
                         const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx,
                         const AttackEligibilityOptions& opts) {
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    const int range = weaponIntCol(attacker, weapons, "Range", 0);
    if (opts.night) return attackRefusal(AttackRefusal::kNight);                      // 1: 49056d
    if (limbered(attacker, unitTypes)) return attackRefusal(AttackRefusal::kLimbered);  // 2: 490588/4905a3
    const AttackMpPreview mp = computeAttackMpCostPreview(targetHexId, attacker.formation, mpRemaining,
                                                          attacker.unitTypeIdx, unitTypes, map, tileInfo, terrFx,
                                                          transFx, range);
    if (!mp.ok) return attackRefusal(AttackRefusal::kNoPath);                           // 3: 4905bb mp - Attack < 0
    if (!withinWeaponReach(fromHexId, targetHexId, range))
        return attackRefusal(AttackRefusal::kOutOfReach);                               // 4: 4905c7 distance > Range
    if (attacker.supply <= 0) return attackRefusal(AttackRefusal::kNoSupply);           // 5: 4905d4
    // 6: 4905f0 00464e50(unit, target, DAT_004f9ed4 = own hex) (code 2), every target.
    if (!attackWorthy(state, attackerIdx, targetHexId, fromHexId, unitTypes, weapons, map, tileInfo, terrFx,
                      transFx))
        return attackRefusal(AttackRefusal::kNotWorthy);
    // 7: 490609..49061e -- 0xc when Line of Fire is on and the LOS walk fails. Not
    // final at once (490623 cmp esi,0xc; je 490630): an indirect weapon's block
    // clears it (spotted enemy, 4906c1..4906fa) or replaces it by the
    // 0x77 consent (empty or unspotted target), so it
    // stands only for a direct weapon (490796 jne 490bc9 -> 4911cf).
    if (opts.lineOfFire && !weaponIsIndirect(attacker, weapons) &&
        attackRangeMark(fromHexId, targetHexId, range, /*weaponIndirect=*/false, /*lineOfFire=*/true, map,
                        transFx) == AttackRangeMark::kNone)
        return attackRefusal(AttackRefusal::kLineOfFire);
    return {true, ""};
}

// The melee ladder 00491260 (raw 4912b1..4914b2, combat.md Q1, B): first failing rung
// wins. `fromHexId` is the attack-from hex (DAT_004f9ed4 = path[n-2]: planAttack's
// chosen approach, or the attacker's own hex for an adjacent target) and
// `mpRemaining` the MP left there. Rung 9 (code -1) is planAttack's.
OrderResult meleeLadder(const BattleState& state, int attackerIdx, int fromHexId, int mpRemaining, int targetHexId,
                        const SpreadTable& unitTypes, const SpreadTable& weapons, const ScenarioMap& map,
                        const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx,
                        const AttackEligibilityOptions& opts) {
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    const int range = weaponIntCol(attacker, weapons, "Range", 0);
    if (opts.night) return attackRefusal(AttackRefusal::kNight);  // 1: 4912b1
    // 2: no path (4912da..491379). Reach from the chosen attack-from hex; planAttack's
    // approach search stands in for state_ComputeMovePath.
    if (!withinWeaponReach(fromHexId, targetHexId, range)) return attackRefusal(AttackRefusal::kNoPath);
    // 3: 00491760 (4913e5..491407, Q2), code 1.
    if (!meleeAttackBudgetFits(attacker, fromHexId, mpRemaining, targetHexId, unitTypes, weapons, map, tileInfo,
                               terrFx, transFx))
        return attackRefusal(AttackRefusal::kNoPath);
    // 4: 004651c0 (491409..491420, Q3), code 2. u7/u8 are 0044aed0's clamped slots.
    if (!orderDifficultyGatePasses(state, attacker, opts.difficulty))
        return attackRefusal(AttackRefusal::kNotWorthy);
    // 5: 00464e50(unit, target, DAT_004f9ed4 = attack-from hex) (491429..491447), code 2.
    if (!attackWorthy(state, attackerIdx, targetHexId, fromHexId, unitTypes, weapons, map, tileInfo, terrFx, transFx))
        return attackRefusal(AttackRefusal::kNotWorthy);
    // 6: 00464a70 while a Charge is armed (491450..491477): a non-zero return is the code
    // and clears the flag; 0 (paid or free) keeps it. planCharge is that gate.
    if (opts.charge == ChargeIntent::kArmed) {
        const ChargePlan charge = planCharge(state, attackerIdx, targetHexId, fromHexId, unitTypes, weapons, terrFx,
                                             transFx, tileInfo, map);
        if (charge.refusal == ChargeRefusal::kLosingHeart) return attackRefusal(AttackRefusal::kChargeLosingHeart);
        if (charge.refusal == ChargeRefusal::kInsufficientMorale)  // string 36 is 00464a70's own modal
            return {false, kChargeInsufficientMoraleText, AttackRefusal::kChargeRefused};
    }
    // Past rung 6 an armed Charge is still armed (kArmed passed 00464a70; kAccepted already had).
    const bool chargeStillArmed = opts.charge != ChargeIntent::kNone;
    // 7: supply - 1 < 0 (491485..491494), code 3.
    if (attacker.supply <= 0) return attackRefusal(AttackRefusal::kNoSupply);
    // 8: supply - DAT_004f4924 - 1 < 0 (49149d..4914b2), code 6: rung 7 again for an ordinary
    // attack, supply <= 1 for an armed Charge. The port's only copy of this rule.
    // PORT BOUND (ledger WATCH): the shell plans an armed paid Charge with this rung
    // BEFORE asking the 0x70 confirm, so supply 1 shows string 44 alone; the original asks
    // 0x70 inside rung 6 and shows string 44 after a Yes.
    if (attacker.supply - (chargeStillArmed ? 1 : 0) - 1 < 0) return attackRefusal(AttackRefusal::kChargeNoSupply);
    return {true, ""};
}

}  // namespace

bool meleeAttackBudgetFits(const BattleUnit& attacker, int fromHexId, int mpRemaining, int targetHexId,
                           const SpreadTable& unitTypes, const SpreadTable& weapons, const ScenarioMap& map,
                           const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx) {
    const AttackFormationPreview form = computeAttackFormationPreview(
        fromHexId, attacker.formation, mpRemaining, attacker.unitTypeIdx, attacker.weaponIdx, unitTypes, weapons, map,
        tileInfo, terrFx, transFx);
    if (form.needsReform && !form.ok) return false;
    return computeAttackMpCostPreview(targetHexId, form.resultFormation, form.resultMp, attacker.unitTypeIdx,
                                      unitTypes, map, tileInfo, terrFx, transFx,
                                      weaponIntCol(attacker, weapons, "Range", 0))
        .ok;
}

bool attackUsesRangedLadder(const BattleUnit& unit, const SpreadTable& weapons) {
    return weaponIntCol(unit, weapons, "Range", 0) >= 2;  // 416c48..416c52: cmp ebx,2; jl melee
}

bool refusalDisarmsCharge(LadderKind ladder, AttackRefusal code) {
    if (ladder != LadderKind::kMelee) return false;  // 00490430 never writes DAT_004f4924
    switch (code) {
        case AttackRefusal::kNight:               // 4912c9
        case AttackRefusal::kNotWorthy:           // 491416 (004651c0), 49143d (00464e50)
        case AttackRefusal::kChargeRefused:       // 491477 (00464a70 != 0)
        case AttackRefusal::kChargeLosingHeart:   // 491477
            return true;
        default:
            return false;
    }
}

OrderResult attackRefusal(AttackRefusal code) {
    const AttackRefusalFeedback feedback = attackRefusalFeedback(code);
    return {false, feedback.text ? feedback.text : "", code};
}

double worthinessThreshold(int weaponRange, int unitClass, int formation) {
    // 0x3ff199999999999a / 0x3ff3333333333333
    return (weaponRange > 1 || (unitClass == 5 && formation == 0)) ? 1.1 : 1.2;
}

bool worthinessPasses(double attackNumber, double threshold, int effectiveStrength, int troopsInHex) {
    if (attackNumber > threshold) return true;  // 464f2a..: strict
    if (troopsInHex == 0) return false;         // 004694d0 == 0
    return double(effectiveStrength) / double(troopsInHex) > 4.0;  // 4ea230, strict
}

bool attackWorthy(const BattleState& state, int attackerIdx, int targetHexId, int fromHexId,
                  const SpreadTable& unitTypes, const SpreadTable& weapons, const ScenarioMap& map,
                  const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx) {
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    const double threshold =
        worthinessThreshold(weaponIntCol(attacker, weapons, "Range", 0), unitClassOf(attacker, unitTypes),
                            attacker.formation);
    const double attackNumber = calcAttackNumberAtHex(state, attackerIdx, targetHexId, fromHexId, unitTypes, weapons,
                                                      terrFx, transFx, tileInfo, map);
    return worthinessPasses(attackNumber, threshold, effectiveStrength(attacker), sumTroopsInHex(state, targetHexId));
}

bool attackNumberClears(const BattleState& state, int unitIdx, double margin, const SpreadTable& unitTypes,
                        const SpreadTable& weapons) {
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    const double base =
        worthinessThreshold(weaponIntCol(unit, weapons, "Range", 0), unitClassOf(unit, unitTypes), unit.formation);
    return attackNumberInPlace(state, unitIdx) > margin + base;  // fld p; fadd base, as computed at run time
}

bool orderDifficultyGatePasses(const BattleState& state, const BattleUnit& unit, int difficulty) {
    return meleeDifficultyGatePasses(difficulty, unit.stat7, unit.stat8, unit.stat9, unit.stat10, unit.stat11,
                                     leaderInfluenceValue(state, unit, LeaderInfluenceSlot::kSeverityBias),
                                     leaderInfluenceValue(state, unit, LeaderInfluenceSlot::kBreakpoint));
}

bool meleeDifficultyGatePasses(int difficulty, int stat7, int stat8, int stat9, int stat10, int stat11, double u7,
                               double u8) {
    switch (difficulty) {
        case 0:  // 4651e8..465234: cmp 0x18; jg, in order stat7, stat8, stat9
            return stat7 > 24 && stat8 > 24 && stat9 > 24;
        case 1:  // 465235..4652aa: then (160 - stat8 - stat9 - stat7) < u8 (0xa0; setl)
            return stat7 > 24 && stat8 > 24 && stat9 > 24 && double(160 - stat8 - stat9 - stat7) < u8;
        case 2: {  // 4652ab..465367: 4ea230 4.0, 4ea310 1/6, 4ea318 70.0, 4ea320 -1/3, 4ea328 24.0
            const double t = ((u7 * 4.0 + stat10 + stat11) * (1.0 / 6.0) - 70.0) * (-1.0 / 3.0) + 24.0;
            return stat7 > t && stat8 > t && stat9 > t && double(170 - stat7 - stat9 - stat8) < u8;  // 0xaa; setl
        }
        default:  // 4651df
            return false;
    }
}

// The Attack-MP preview, keyed off HYPOTHETICAL fields: a scratch
// unit carries only what terrainEffectSum's class/formation resolution needs; the
// "Attack" column is read at `targetHexId` (the defender's hex).
AttackMpPreview computeAttackMpCostPreview(int targetHexId, int formation, int mpRemaining, int unitTypeIdx,
                                           const SpreadTable& unitTypes, const ScenarioMap& map,
                                           const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                           const TransFxTable& transFx, int weaponRange) {
    BattleUnit scratch;
    scratch.formation = formation;
    scratch.unitTypeIdx = unitTypeIdx;
    const TerrainEffectSum cost = terrainEffectSum(scratch, unitTypes, map, tileInfo, terrFx, transFx, targetHexId,
                                                   &TerrFxRow::attack, TerrainModContext{weaponRange});
    // Unresolved terrain ALLOWS (combat_eligibility.h's computeAttackMpCostPreview citation).
    if (!cost.resolved) return {true, false, 0};
    return {cost.total <= mpRemaining, true, cost.total};
}

OrderResult attackEligibilityFrom(const BattleState& state, int attackerIdx, int fromHexId, int mpRemainingAtFrom,
                                  int targetHexId, const SpreadTable& unitTypes, const SpreadTable& weapons,
                                  const ScenarioMap& map, const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                  const TransFxTable& transFx, const AttackEligibilityOptions& opts) {
    const OrderResult gates = portOnlyGates(state, attackerIdx, targetHexId, /*allowEmptyTarget=*/false);
    if (!gates.ok) return gates;
    const auto ladder = attackUsesRangedLadder(state.units[size_t(attackerIdx)], weapons) ? rangedLadder : meleeLadder;
    return ladder(state, attackerIdx, fromHexId, mpRemainingAtFrom, targetHexId, unitTypes, weapons, map, tileInfo,
                  terrFx, transFx, opts);
}

OrderResult indirectTargetEligibility(const BattleState& state, int attackerIdx, int aimedHexId,
                                      const SpreadTable& unitTypes, const SpreadTable& weapons,
                                      const ScenarioMap& map, const TileInfoTable& tileInfo,
                                      const TerrFxTable& terrFx, const TransFxTable& transFx,
                                      const AttackEligibilityOptions& opts) {
    if (!attackerIndexValid(state, attackerIdx) || !hexAt(map, aimedHexId)) return {false, ""};
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    if (!weaponIsIndirect(attacker, weapons)) return {false, ""};
    const OrderResult gates = portOnlyGates(state, attackerIdx, aimedHexId, /*allowEmptyTarget=*/true);
    if (!gates.ok) return gates;
    return rangedLadder(state, attackerIdx, attacker.hexId, attacker.mp, aimedHexId, unitTypes, weapons, map,
                        tileInfo, terrFx, transFx, opts);
}

std::optional<LadderNotice> orderLadderNotice(const BattleState& state, int fromHexId, int targetHexId,
                                              LadderKind ladder, const SpreadTable& unitTypes,
                                              const SpreadTable& weapons, const ScenarioMap& map) {
    const int dir = hexFacingDirection(targetHexId, fromHexId, map);  // 463892
    for (const int occ : state.unitsAt(targetHexId)) {
        const BattleUnit& occupant = state.units[size_t(occ)];
        switch (meleeDispatchReasonFor(occupant, dir, unitTypes)) {
            case MeleeDispatchReason::kRear: return LadderNotice{kNoticeTitleId, kAttackFromBehindId};
            case MeleeDispatchReason::kSurprise:
                return LadderNotice{kSurpriseAttackTitleId,
                                    ladder == LadderKind::kMelee && weaponIntCol(occupant, weapons, "Range", 0) > 1
                                        ? kCaughtLimberedUpId
                                        : kCaughtBritchesDownId};
            case MeleeDispatchReason::kOrdinary: break;
        }
    }
    return std::nullopt;
}

std::optional<LadderNotice> orderAmmunitionNotice(const BattleState& state, const BattleUnit& attacker,
                                                 int targetHexId, const SpreadTable& weapons) {
    if (attackUsesRangedLadder(attacker, weapons)) return std::nullopt;
    for (const int occ : state.unitsAt(targetHexId)) {
        const BattleUnit& defender = state.units[size_t(occ)];
        if (defender.supply <= 0)
            return LadderNotice{kNoticeTitleId, weaponIntCol(defender, weapons, "Range", 0) > 1
                                                   ? kNoShellsId : kNoAmmunitionId};
    }
    return std::nullopt;
}

}  // namespace cwg2
