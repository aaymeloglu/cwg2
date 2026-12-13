#include "rules/board_exit.h"

#include "rules/turn.h"  // sideHasLivingUnits

namespace cwg2 {

std::optional<int> boardExitOffer(const BattleState& state, int unitIdx, std::span<const int> path,
                                  const RuleTables& tables) {
    if (unitIdx < 0 || size_t(unitIdx) >= state.units.size() || path.empty()) return std::nullopt;
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    const int dest = path.back();
    if (unit.hexId != dest) return std::nullopt;
    const int value = state.vpValueAt(tables.map, dest, unit.side);
    const MapHex* hex = hexAt(tables.map, dest);
    if (value == 0 || !hex || !isSupplyHex(*hex, unit.side) || unit.outcomeCode != kOutcomeActive)
        return std::nullopt;
    return value;
}

BoardExitResult applyBoardExit(BattleState& state, int unitIdx, const ScenarioMap& map, UndoStack* undo) {
    BoardExitResult result;
    if (unitIdx < 0 || size_t(unitIdx) >= state.units.size()) return result;
    const int side = state.units[size_t(unitIdx)].side;
    result.unitIdx = unitIdx;
    result.side = side;
    result.vp = state.vpValueAt(map, state.units[size_t(unitIdx)].hexId, side);
    awardVp(state, side, result.vp);
    state.evictUnit(unitIdx);
    BattleUnit& unit = state.units[size_t(unitIdx)];
    unit.outcomeCode = kOutcomeExited;
    // The exit's delete (44d075 -> 0046c670) records the unit's men in its org (004ae1d0, #172) before the
    // shift; the port zeroes men instead, so it keeps them here for the battle-end write-back.
    unit.menAtRemoval = unit.men;
    unit.men = 0;
    state.sortStacksByRoster();  // 44d075 -> 46c7d0
    if (undo) undo->clear();
    result.sideEliminated = !sideHasLivingUnits(state, side);
    return result;
}

}  // namespace cwg2
