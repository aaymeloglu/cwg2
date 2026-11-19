#include "rules/attack_plan.h"

#include <tuple>
#include <utility>

namespace cwg2 {

AttackPlanResult planAttack(const BattleState& state, int attackerIdx, int targetHexId,
    const SpreadTable& unitTypes, const SpreadTable& weapons, const ScenarioMap& map,
    const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx, const AttackEligibilityOptions& opts) {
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
    // could afford reform. Range>1 always remains direct-only.
    if (withinWeaponReach(attacker.hexId, targetHexId, range) || range > 1) return result;

    // Bounded port ordering: cheapest fully feasible endpoint, then hex ID.
    // This replaces original path-to-enemy/penultimate fallback machinery;
    // complete Range1 budgets deliberately fix its target-Attack-only check.
    for (const auto& [from, cost] : legalMoves(state, attackerIdx, unitTypes, map, tileInfo, terrFx, transFx)) {
        (void)cost; // rank the exact path preview, not a separate flood label
        if (from == attacker.hexId || !withinWeaponReach(from, targetHexId, range)) continue;
        const auto path = computeMovePath(state, attackerIdx, unitTypes, map, tileInfo, terrFx, transFx, from);
        auto movement = previewMovePath(state, attackerIdx, path, unitTypes, map, tileInfo, terrFx, transFx);
        if (!movement.result.ok) continue;
        auto feasible = candidate(std::move(movement));
        if (!feasible.result.ok) continue;
        const auto& p = *feasible.plan;
        if (!result.plan || std::tie(p.movement.terrainCost, p.fromHexId) <
                            std::tie(result.plan->movement.terrainCost, result.plan->fromHexId))
            result = std::move(feasible);
    }
    return result;
}

bool equivalentAttackPlan(const AttackPlan& a, const AttackPlan& b) {
    const auto fields = [](const AttackPlan& p) {
        return std::tie(p.attackerIdx, p.targetHexId, p.fromHexId,
            p.movement.originHexId, p.movement.destinationHexId, p.movement.path,
            p.movement.terrainCost, p.movement.executionDebit, p.movement.resultMp,
            p.needsReform, p.formationCost, p.resultFormation, p.mpAfterFormation,
            p.attackCostResolved, p.attackCost, p.mpAfterAttackBudget, p.finalAttackMp);
    };
    return fields(a) == fields(b);
}

} // namespace cwg2
