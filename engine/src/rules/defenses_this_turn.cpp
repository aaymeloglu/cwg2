#include "rules/defenses_this_turn.h"

#include "rules/combat.h"  // effectiveStrength (00475180)
#include "rules/combat_basics.h"

namespace cwg2 {

namespace {

// The s_def / s_att <= 2.0 test both strength arms share (00461fd0 4620a5..4620da,
// 46210c..462141): a zero attacker strength refuses before dividing.
enum class RatioTest { kRefuse, kPass, kFallThrough };
RatioTest strengthRatioTest(int defenderStrength, int attackerStrength) {
    if (attackerStrength == 0) return RatioTest::kRefuse;
    return double(defenderStrength) / double(attackerStrength) <= 2.0 ? RatioTest::kPass : RatioTest::kFallThrough;
}

bool lineClass(int cls) { return cls == 1 || cls == 5; }  // Infantry, Cavalry

}  // namespace

bool defenseCountsThisTurn(const BattleState& state, int defenderIdx, int attackerIdx, const SpreadTable& unitTypes,
                           const SpreadTable& weapons) {
    if (attackerIdx < 0 || size_t(attackerIdx) >= state.units.size()) return false;
    const BattleUnit& defender = state.units[size_t(defenderIdx)];
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    const int defenderClass = unitClassOf(defender, unitTypes);
    const int attackerClass = unitClassOf(attacker, unitTypes);
    const int defenderStrength = effectiveStrength(defender);
    const int attackerStrength = effectiveStrength(attacker);

    if (lineClass(defenderClass) && lineClass(attackerClass)) {
        const RatioTest r = strengthRatioTest(defenderStrength, attackerStrength);
        if (r != RatioTest::kFallThrough) return r == RatioTest::kPass;
    }
    if (weaponIntCol(defender, weapons, "Range", 0) > 1) {
        if (attackerClass == 3) return false;  // Specialist
        const RatioTest r = strengthRatioTest(defenderStrength, attackerStrength);
        if (r != RatioTest::kFallThrough) return r == RatioTest::kPass;
    }
    return defenderClass == 2 || defenderClass == 3 || defenderClass == 4 || defenderClass == 6;
}

void recordDefensesThisTurn(BattleState& state, int attackerIdx, const std::vector<int>& defenders,
                            const SpreadTable& unitTypes, const SpreadTable& weapons) {
    for (const int defenderIdx : defenders)
        if (defenseCountsThisTurn(state, defenderIdx, attackerIdx, unitTypes, weapons))
            ++state.units[size_t(defenderIdx)].defensesThisTurn;
}

}  // namespace cwg2
