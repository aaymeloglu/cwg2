#include "rules/attack_plan.h"

#include <optional>
#include <tuple>
#include <utility>

#include "rules/indirect_fire.h"  // originalHexOnMap -- 004dca30's 00475620 entry test

namespace cwg2 {

namespace {

// 00491260 rung 2 (4912da..49137a, combat.md Q1, B): state_ComputeMovePath runs first
// with the strict-stacking flag DAT_004f40f8 = 1 and the unit's live MP (0045e520,
// param_3 = -1); only when that finds no path does the relaxed retry run, and a
// relaxed success sets local_4 = 1, the flank probe's precondition. The path ends on
// the enemy hex: 0045e900 prices that last step with 00415420's +0x10 (D: TERRFX Attack
// at the target, or, below 1 for a Form Change type, Form at the from hex plus Attack in
// formation 1), inside the same MP budget. The port's analog: some hex the strict flood
// reaches lies within weapon reach of the target AND can still afford the attack from
// there with its remaining MP (meleeAttackBudgetFits, the port's rung-3 budget). The
// relaxed half is the caller's (it holds a feasible approach).
// APPROXIMATION (QUALITY-LEDGER WATCH S15-A1), the remaining bounds:
// (a) the entry step is priced with the port's rung-3 budget (Form when a reform is due,
//     then Attack), not 00415420's "Attack, else Form + Attack(1)"; a non-positive cost,
//     which 0045e900 refuses (99999) on both probes, is free here as on the relaxed side;
//     the flood's MP collapses a remainder of 1 to 0, 0045e520's does not;
// (b) the flank probe's origin is the port's own approach (Stage 13), not the relaxed
//     path's path[n-2], so fromHexId and the d+1 / d+5 flank hexes can differ;
// (c) an approach-dependent rung (3, 5 or 6) can fail at the original's strict path end
//     while the port picks another approach: the original refuses (code 1, 2, 5 or 7)
//     where the port attacks, unwarned.
bool strictApproachExists(const BattleState& state, int attackerIdx, int targetHexId, int range,
                          const SpreadTable& unitTypes, const SpreadTable& weapons, const ScenarioMap& map,
                          const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx) {
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    for (const auto& [hexId, mpLeft] :
         strictStackingMoveRange(state, attackerIdx, unitTypes, map, tileInfo, terrFx, transFx)) {
        if (withinWeaponReach(hexId, targetHexId, range) &&
            meleeAttackBudgetFits(attacker, hexId, mpLeft, targetHexId, unitTypes, weapons, map, tileInfo, terrFx,
                                  transFx))
            return true;
    }
    return false;
}

// 004dca30 flag 1 as the flank probe calls it: the 00475620 on-map test at its entry
// (4dca49) -- which retreatHexAdmits leaves to its callers -- then
// retreatHexAdmits.
bool flankHexAdmits(const BattleState& state, int attackerIdx, int col, int row, const SpreadTable& unitTypes,
                    const ScenarioMap& map, const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                    const TransFxTable& transFx) {
    return originalHexOnMap(map, col, row) &&
           retreatHexAdmits(state, attackerIdx, col * 100 + row, unitTypes, map, tileInfo, terrFx, transFx);
}

// 00491260 rung 9 (4914b7..4914e7, combat.md Q4, B): 0048ab80(unit, DAT_004f9ed4, target, 1),
// 0048a490 mode 1 from the attack-from hex toward the target: the target itself (48a5cf),
// then the origin's neighbours d+1 (48a5ed, +0x38) and d+5 (48a636, +0x50); the first that
// admits is a safe fallback. An enemy-held target never admits and its same-side recursion
// (48a67f) never applies, so none admitting is -1. 004748a0(r, target) holds for any found
// r (both flank hexes border the target).
bool flankFallbackExists(const BattleState& state, int attackerIdx, int fromHexId, int targetHexId,
                         const SpreadTable& unitTypes, const ScenarioMap& map, const TileInfoTable& tileInfo,
                         const TerrFxTable& terrFx, const TransFxTable& transFx) {
    if (flankHexAdmits(state, attackerIdx, targetHexId / 100, targetHexId % 100, unitTypes, map, tileInfo, terrFx,
                       transFx))
        return true;
    // 00434230 is exact for an adjacent target; a melee attack-from hex always is one
    // (the original asserts path[n-1] == target, 4913c6).
    const std::optional<int> d = directionToward(fromHexId, targetHexId);
    if (!d) return true;
    const auto neighbours = hexNeighbors(fromHexId / 100, fromHexId % 100);
    for (int step : {1, 5}) {
        const auto [c, r] = neighbours[size_t((*d + step) % 6)];
        if (flankHexAdmits(state, attackerIdx, c, r, unitTypes, map, tileInfo, terrFx, transFx)) return true;
    }
    return false;
}

}  // namespace

AttackPlanResult planAttack(const BattleState& state, int attackerIdx, int targetHexId,
    const SpreadTable& unitTypes, const SpreadTable& weapons, const ScenarioMap& map,
    const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx,
    const AttackEligibilityOptions& opts) {
    if (attackerIdx < 0 || size_t(attackerIdx) >= state.units.size() || !hexAt(map, targetHexId))
        return {{false, ""}, std::nullopt};
    const auto& attacker = state.units[size_t(attackerIdx)];
    if (!BattleState::occupiesBoard(attacker) || !hexAt(map, attacker.hexId))
        return {{false, ""}, std::nullopt};
    const int range = weaponIntCol(attacker, weapons, "Range", 0);

    // Every candidate uses complete eligibility with its actual post-move MP.
    // Numeric fields come from the same owners as that eligibility check.
    const auto candidate = [&](MovePathPreview movement) -> AttackPlanResult {
        const int from = movement.destinationHexId;
        const auto eligibility = attackEligibilityFrom(state, attackerIdx, from, movement.resultMp,
            targetHexId, unitTypes, weapons, map, tileInfo, terrFx, transFx, opts);
        if (!eligibility.ok) return {eligibility, std::nullopt};
        const auto form = computeAttackFormationPreview(from, attacker.formation, movement.resultMp,
            attacker.unitTypeIdx, attacker.weaponIdx, unitTypes, weapons, map, tileInfo, terrFx, transFx);
        const auto attack = computeAttackMpCostPreview(targetHexId, form.resultFormation, form.resultMp,
            attacker.unitTypeIdx, unitTypes, map, tileInfo, terrFx, transFx, range);
        AttackPlan plan;
        plan.attackerIdx = attackerIdx;
        plan.targetHexId = targetHexId;
        plan.fromHexId = from;
        plan.movement = std::move(movement);
        plan.needsReform = form.needsReform;
        plan.formationCost = form.cost;
        plan.resultFormation = form.resultFormation;
        plan.mpAfterFormation = form.resultMp;
        plan.attackCostResolved = attack.resolved;
        plan.attackCost = attack.cost;
        // 00491760 budgets raw Attack. Successful combat still ends at MP0;
        // neither that final debit nor movement's MP1 collapse belongs here.
        plan.mpAfterAttackBudget = form.resultMp - attack.cost;
        return {{true, ""}, std::move(plan)};
    };

    MovePathPreview direct;
    direct.result = {true, ""};
    direct.originHexId = direct.destinationHexId = attacker.hexId;
    direct.resultMp = attacker.mp;
    auto result = candidate(std::move(direct));
    // An in-reach attack considers only the current hex, even if another hex
    // could afford reform; its strict probe trivially succeeds (no rung 9).
    // Range>1 always remains direct-only.
    if (withinWeaponReach(attacker.hexId, targetHexId, range) || range > 1) return result;

    // Bounded port ordering: cheapest fully feasible endpoint, then hex ID.
    // This replaces original path-to-enemy/penultimate fallback machinery;
    // complete Range1 budgets deliberately fix its target-Attack-only check.
    // When none is feasible, the cheapest reachable endpoint's own refusal is
    // reported, so its first failing 00491260 rung (codes 1/2/5/7/3/6)
    // surfaces instead of the direct hex's "no path".
    std::optional<std::tuple<int, int, OrderResult>> cheapestRefusal;
    for (const auto& [from, cost] : legalMoves(state, attackerIdx, unitTypes, map, tileInfo, terrFx, transFx)) {
        (void)cost; // rank the exact path preview, not a separate flood label
        if (from == attacker.hexId || !withinWeaponReach(from, targetHexId, range)) continue;
        const auto path = computeMovePath(state, attackerIdx, unitTypes, map, tileInfo, terrFx, transFx, from);
        auto movement = previewMovePath(state, attackerIdx, path, unitTypes, map, tileInfo, terrFx, transFx);
        if (!movement.result.ok) continue;
        const int pathCost = movement.terrainCost;
        auto feasible = candidate(std::move(movement));
        if (!feasible.result.ok) {
            if (!cheapestRefusal || std::tie(pathCost, from) < std::tie(std::get<0>(*cheapestRefusal),
                                                                        std::get<1>(*cheapestRefusal)))
                cheapestRefusal.emplace(pathCost, from, feasible.result);
            continue;
        }
        const auto& p = *feasible.plan;
        if (!result.plan || std::tie(p.movement.terrainCost, p.fromHexId) <
                            std::tie(result.plan->movement.terrainCost, result.plan->fromHexId))
            result = std::move(feasible);
    }
    if (!result.plan) {
        if (cheapestRefusal) result.result = std::get<2>(*cheapestRefusal);
        return result;
    }
    // Rung 9 runs only once every earlier rung passed (4914be test esi,esi) and only
    // when the strict probe failed (local_4 == 1); the cheap flank test is evaluated
    // first, the strict flood only when no flank admits (same result).
    result.plan->flankWarning =
        !flankFallbackExists(state, attackerIdx, result.plan->fromHexId, targetHexId, unitTypes, map, tileInfo,
                             terrFx, transFx) &&
        !strictApproachExists(state, attackerIdx, targetHexId, range, unitTypes, weapons, map, tileInfo, terrFx,
                              transFx);
    return result;
}

bool equivalentAttackPlan(const AttackPlan& a, const AttackPlan& b) {
    const auto fields = [](const AttackPlan& p) {
        return std::tie(p.attackerIdx, p.targetHexId, p.fromHexId,
            p.movement.originHexId, p.movement.destinationHexId, p.movement.path,
            p.movement.terrainCost, p.movement.executionDebit, p.movement.resultMp,
            p.needsReform, p.formationCost, p.resultFormation, p.mpAfterFormation,
            p.attackCostResolved, p.attackCost, p.mpAfterAttackBudget, p.finalAttackMp, p.flankWarning);
    };
    return fields(a) == fields(b);
}

} // namespace cwg2
