#include "rules/fire_terms.h"

#include <algorithm>
#include <string>

#include "rules/combat.h"  // leaderInfluenceValue
#include "rules/combat_basics.h"

namespace cwg2 {

double fireEstimateBaseTerm(const BattleState& state, const BattleUnit& u, int difficulty) {
    if (difficulty == 0) return (u.stat9 + 210.0) * 0.01;  // 4661ae..4661b8
    const int u6 = int(leaderInfluenceValue(state, u, LeaderInfluenceSlot::kMoraleBlend));  // 4661cc..4661d9
    return (u6 + u.stat10 + u.stat11 + u.stat9) * 0.01;                                     // 4661e7..4661fe
}

double weaponPowerTerm(const BattleUnit& u, const SpreadTable& weapons) {
    return weaponIntCol(u, weapons, "Power", 0) * 0.01;
}

// fire_terms.h has the full FUN_00466350 pin. Unresolved distance
// column (a fixture/corpus gap -- every real WEAPON.TXT row carries all 16
// "0".."15" columns for its own Range<=15) falls back to the SAME raw Power
// reading the distance>Range branch already uses, not the Range<=1 case's
// *0.01 -- both real "no exact distance-band data" outcomes in FUN_00466350
// return the flat Power column unscaled, so an unresolved column degrading
// to that same reading is the pin-faithful choice, not an arbitrary pick.
double rangedWeaponPowerTerm(const BattleUnit& attacker, const SpreadTable& weapons, int distance) {
    const int range = weaponIntCol(attacker, weapons, "Range", 0);
    const int power = weaponIntCol(attacker, weapons, "Power", 0);
    if (range <= 1) return power * 0.01;
    if (distance <= range) {
        const int col = findColumn(weapons, std::to_string(distance).c_str());
        return cellIntAt(weapons, attacker.weaponIdx, col, power);
    }
    return power;
}

bool unitIsComputers(const BattleState& state, const BattleUnit& u) {
    const bool autoPlay = state.aiControlled[size_t(state.currentSide)];  // [0x5f4e58]
    return (u.side == state.currentSide) == autoPlay;                       // 475703, 47570b / 475722
}

double defensesThisTurnTerm(const BattleState& state, const BattleUnit& u, int difficulty) {
    const double slope = difficulty != 0 && unitIsComputers(state, u) ? -0.125 : -0.25;  // 4665b6..4665ca
    return 1.0 + std::min(u.defensesThisTurn, 3) * slope;                                 // 4665ac..4665fb
}

}  // namespace cwg2
