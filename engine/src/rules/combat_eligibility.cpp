#include "rules/combat_eligibility.h"

#include <vector>

#include "rules/combat.h"        // weaponIntCol, weaponIsIndirect, unitClassOf, withinWeaponReach, calcAttackNumberAtHex
#include "rules/los.h"           // attackRangeMark -- Line of Fire code 0xc
#include "rules/orders.h"        // unitCanChangeFormation, computeAttackFormationPreview
#include "rules/presentation.h"  // attackRefusalFeedback

namespace cwg2 {

namespace {

// Port-only gates (spec Lane A: no original code, "stay ahead of the ladder,
// unchanged"): attacker index -> side -> already fired -> target occupancy (empty
// refused unless `allowEmptyTarget`, the Stage 14 indirect aimed hex; a friendly
// hex always refused). Supply and the unlimber test are ladder rungs (T3).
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

// Stage 14's private 00464e50 copy (attack number only), kept at ranged rung 6 for
// an EMPTY aimed hex until T4 replaces it with the shared helper on every target.
bool stage14EmptyHexWorthy(const BattleState& state, int attackerIdx, int targetHexId, int range,
                           const SpreadTable& unitTypes, const SpreadTable& weapons, const ScenarioMap& map,
                           const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx) {
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    const bool lowerFloor = range > 1 || (unitClassOf(attacker, unitTypes) == 5 && attacker.formation == 0);
    const double attackNumberFloor = lowerFloor ? 1.1 : 1.2;
    return calcAttackNumberAtHex(state, attackerIdx, targetHexId, unitTypes, weapons, terrFx, transFx, tileInfo,
                                 map) > attackNumberFloor;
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
    // 6: 4905f0 00464e50 (code 2). T4 applies it to every target.
    if (state.unitsAt(targetHexId).empty() &&
        !stage14EmptyHexWorthy(state, attackerIdx, targetHexId, range, unitTypes, weapons, map, tileInfo, terrFx,
                               transFx))
        return attackRefusal(AttackRefusal::kNotWorthy);
    // 7: 490609..49061e -- 0xc when Line of Fire is on and the LOS walk fails. Not
    // final at once (490623 cmp esi,0xc; je 490630): an indirect weapon's block
    // clears it (enemy target kind 2, spotted under the port's all-visible model,
    // 4906c1..4906fa) or replaces it by the 0x77 consent (empty target), so it
    // stands only for a direct weapon (490796 jne 490bc9 -> 4911cf).
    if (opts.lineOfFire && !weaponIsIndirect(attacker, weapons) &&
        attackRangeMark(fromHexId, targetHexId, range, /*weaponIndirect=*/false, /*lineOfFire=*/true, map,
                        transFx) == AttackRangeMark::kNone)
        return attackRefusal(AttackRefusal::kLineOfFire);
    return {true, ""};
}

// The melee ladder 00491260 (combat.md Q1). T3 ports only rung 1 (night, 4912b1);
// T5 replaces the rest with the full pinned order. Until then the pre-Stage-15
// order stands: supply (3), reach (1), reform preview (1), Attack MP (1).
OrderResult meleeLadder(const BattleState& state, int attackerIdx, int fromHexId, int mpRemaining, int targetHexId,
                        const SpreadTable& unitTypes, const SpreadTable& weapons, const ScenarioMap& map,
                        const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx,
                        const AttackEligibilityOptions& opts) {
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    const int range = weaponIntCol(attacker, weapons, "Range", 0);
    if (opts.night) return attackRefusal(AttackRefusal::kNight);  // 1: 4912b1
    if (attacker.supply <= 0) return attackRefusal(AttackRefusal::kNoSupply);
    if (!withinWeaponReach(fromHexId, targetHexId, range)) return attackRefusal(AttackRefusal::kNoPath);
    const AttackFormationPreview form = computeAttackFormationPreview(
        fromHexId, attacker.formation, mpRemaining, attacker.unitTypeIdx, attacker.weaponIdx, unitTypes, weapons, map,
        tileInfo, terrFx, transFx);
    if (form.needsReform && !form.ok) return attackRefusal(AttackRefusal::kNoPath);
    const AttackMpPreview mp = computeAttackMpCostPreview(targetHexId, form.resultFormation, form.resultMp,
                                                          attacker.unitTypeIdx, unitTypes, map, tileInfo, terrFx,
                                                          transFx, range);
    if (!mp.ok) return attackRefusal(AttackRefusal::kNoPath);
    return {true, ""};
}

}  // namespace

bool attackUsesRangedLadder(const BattleUnit& unit, const SpreadTable& weapons) {
    return weaponIntCol(unit, weapons, "Range", 0) >= 2;  // 416c48..416c52: cmp ebx,2; jl melee
}

OrderResult attackRefusal(AttackRefusal code) {
    const AttackRefusalFeedback feedback = attackRefusalFeedback(code);
    return {false, feedback.text ? feedback.text : "", code};
}

OrderResult canAttackHex(const BattleState& state, int attackerIdx, int targetHexId,
                         const SpreadTable& unitTypes, const SpreadTable& weapons, const ScenarioMap& map) {
    (void)map;
    const OrderResult gates = portOnlyGates(state, attackerIdx, targetHexId, /*allowEmptyTarget=*/false);
    if (!gates.ok) return gates;
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    const int range = weaponIntCol(attacker, weapons, "Range", 0);
    if (attackUsesRangedLadder(attacker, weapons)) {
        if (limbered(attacker, unitTypes)) return attackRefusal(AttackRefusal::kLimbered);
        if (!withinWeaponReach(attacker.hexId, targetHexId, range)) return attackRefusal(AttackRefusal::kOutOfReach);
        if (attacker.supply <= 0) return attackRefusal(AttackRefusal::kNoSupply);
        return {true, ""};
    }
    if (attacker.supply <= 0) return attackRefusal(AttackRefusal::kNoSupply);
    if (!withinWeaponReach(attacker.hexId, targetHexId, range)) return attackRefusal(AttackRefusal::kNoPath);
    return {true, ""};
}

// The pure half of checkAttackMpCost, keyed off HYPOTHETICAL fields: a scratch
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
    // Unresolved terrain ALLOWS (combat_eligibility.h's checkAttackMpCost citation).
    if (!cost.resolved) return {true, false, 0};
    return {cost.total <= mpRemaining, true, cost.total};
}

OrderResult checkAttackMpCost(const BattleState& state, int attackerIdx, int targetHexId,
                              const SpreadTable& unitTypes, const SpreadTable& weapons,
                              const ScenarioMap& map, const TileInfoTable& tileInfo,
                              const TerrFxTable& terrFx, const TransFxTable& transFx) {
    if (!attackerIndexValid(state, attackerIdx)) return {false, ""};
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    const AttackMpPreview preview = computeAttackMpCostPreview(
        targetHexId, attacker.formation, attacker.mp, attacker.unitTypeIdx, unitTypes, map, tileInfo, terrFx,
        transFx, weaponIntCol(attacker, weapons, "Range", 0));
    return preview.ok ? OrderResult{true, ""} : attackRefusal(AttackRefusal::kNoPath);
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

AttackEligibilityOptions eligibilityOptionsOf(const AttackOptions& opts) {
    AttackEligibilityOptions eligibility;
    eligibility.lineOfFire = opts.lineOfFire;
    eligibility.night = opts.night;
    return eligibility;
}

}  // namespace cwg2
