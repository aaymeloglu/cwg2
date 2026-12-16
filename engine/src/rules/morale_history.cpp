#include "rules/morale_history.h"

#include <algorithm>

#include "rules/org_chart.h"

namespace cwg2 {

// 00467a60 for events with only a unit term. 00467bb0 clamps every
// arrived member of the side, even when its own increment is zero.
void applyOrderHistory(BattleState& state, const BattleUnit& actor, int amount) {
    const int side = validOrg(state, actor.orgIdx) ? state.orgs[size_t(actor.orgIdx)].side : actor.side;
    for (BattleUnit& unit : state.units) {
        if (unit.side != side || unit.arrivalTurn != 0 || state.removedFromRoster(unit)) continue;
        const long long delta = &unit == &actor ? amount : 0;
        unit.historyStat = int(std::clamp<long long>(unit.historyStat + delta, -100, 100));
    }
}

// 44d572 runs after the executor even when the computer stops in place.
void applyMoveHistory(BattleState& state, int unitIdx, const StatRollInputs& rolls) {
    applyOrderHistory(state, state.units[size_t(unitIdx)], rolls.timeOfDayBonus == 4 ? -16 : 0);
}

}  // namespace cwg2
