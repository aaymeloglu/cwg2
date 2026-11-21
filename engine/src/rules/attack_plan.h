#pragma once

#include <optional>

#include "rules/combat.h"
#include "rules/combat_eligibility.h"
#include "rules/movement.h"
#include "rules/orders.h"

namespace cwg2 {

struct AttackPlan {
    int attackerIdx = -1;
    int targetHexId = -1;
    int fromHexId = -1;
    MovePathPreview movement;
    bool needsReform = false;
    int formationCost = 0;
    int resultFormation = 0;
    int mpAfterFormation = 0;
    bool attackCostResolved = false;
    int attackCost = 0; // raw affordability; NOT port final MP debit
    int mpAfterAttackBudget = 0;
    int finalAttackMp = 0; // existing successful attack policy, always zero
    // 00491260 rung 9 (code -1, combat.md Q1/Q4): no strict-stacking approach reaches
    // and can afford the target, so the approach enters friendly-held ground, and no
    // flank hex beside the attack-from hex admits the attacker. Not a refusal: the shell
    // asks the WARNING modal 0x65 (Yes proceeds); the AI answers No. APPROXIMATION
    // (WATCH S15-A1): attack_plan.cpp's strictApproachExists lists the bounds.
    bool flankWarning = false;
    // 00491260 4915be / 00490430 490817 (Q2): the notice the ladder shows on code 0, evaluated at plan
    // time, before any approach move (the original's ladder runs before the move). Never set with
    // flankWarning (rung 9's -1 skips the notice block).
    std::optional<LadderNotice> ladderNotice;
};
struct AttackPlanResult {
    OrderResult result;
    std::optional<AttackPlan> plan; // iff result.ok
};
// Read-only complete ordinary feasibility. Range <= 1 may approach; direct
// attacks never move away to rescue an unaffordable current-hex attack. When no
// approach is feasible, the cheapest reachable approach's own refusal is reported.
AttackPlanResult planAttack(const BattleState&, int attackerIdx, int targetHexId,
    const SpreadTable& unitTypes, const SpreadTable& weapons, const ScenarioMap&,
    const TileInfoTable&, const TerrFxTable&, const TransFxTable&, const AttackEligibilityOptions& opts);
// Successful plans only; presentation reason strings are not semantic state.
bool equivalentAttackPlan(const AttackPlan&, const AttackPlan&);

} // namespace cwg2
