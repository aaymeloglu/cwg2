#include "rules/spotting.h"

#include "rules/los.h"
#include "rules/movement.h"
#include "rules/retreat.h"

namespace cwg2 {
namespace {

int spotRange(const BattleUnit& observer, const SpreadTable& types, int column) {
    const int range = cellIntAt(types, observer.unitTypeIdx, column, 0);
    return isRouted(observer) ? range / 2 : range;
}

bool canSee(int from, int to, int range, bool requireLos, const RuleTables& t) {
    return hexDistance(from, to) <= range && (!requireLos || losBetweenSorted(from, to, t.map, t.transFx));
}

// 00434500: only the observer's new sightings, including both members of an enemy stack.
bool reveal(BattleState& state, int side, int from, int range, const RuleTables& t) {
    bool discovered = false;
    for (BattleUnit& target : state.units) {
        if (target.side == side || target.spotted || !BattleState::occupiesBoard(target)) continue;
        if (!canSee(from, target.hexId, range, state.lineOfSight, t)) continue;
        target.spotted = true;
        discovered = true;
    }
    return discovered;
}

}  // namespace

bool initiallySpotted(const BattleState& state, const BattleUnit& unit) {
    return !state.fogOfWar || (state.aiControlled[size_t(state.currentSide)] && unit.side == state.viewerSide());
}

void refreshSpotting(BattleState& state, const RuleTables& t) {
    // 00434300: in autoplay the computer sees every human unit. During a human half both
    // sides get ordinary spot checks, even though the viewer always sees their own troops.
    const bool automatic = state.aiControlled[size_t(state.currentSide)];
    for (BattleUnit& u : state.rosterRecords()) u.spotted = initiallySpotted(state, u);
    if (!state.fogOfWar) return;
    const int column = findColumn(t.unitTypes, "Spot Range");
    for (const BattleUnit& u : state.units) {
        if (!BattleState::occupiesBoard(u) || (automatic && u.side != state.viewerSide())) continue;
        reveal(state, u.side, u.hexId, spotRange(u, t.unitTypes, column), t);
    }
}

bool spottedAt(const BattleState& state, int side, int hex, const RuleTables& t) {
    if (!state.fogOfWar) return true;
    const int column = findColumn(t.unitTypes, "Spot Range");
    for (const BattleUnit& observer : state.units) {
        if (observer.side == side || !BattleState::occupiesBoard(observer)) continue;
        if (canSee(observer.hexId, hex, spotRange(observer, t.unitTypes, column), state.lineOfSight, t))
            return true;
    }
    return false;
}

bool spotOnStep(BattleState& state, int moverIdx, int hex, const RuleTables& t, bool moraleMove) {
    if (!state.fogOfWar) return false;
    BattleUnit& mover = state.units[size_t(moverIdx)];
    if (!moraleMove) mover.spotted = spottedAt(state, mover.side, hex, t);
    const int range = spotRange(mover, t.unitTypes, findColumn(t.unitTypes, "Spot Range"));
    if (!reveal(state, mover.side, hex, range, t)) return false;
    const auto [col, row] = hexColRow(hex);
    return admitsAt(state, moverIdx, col, row, t, /*fleeFlag=*/false);
}

}  // namespace cwg2
