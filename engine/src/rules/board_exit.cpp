#include "rules/board_exit.h"

#include "rules/turn.h"  // sideHasLivingUnits

namespace cwg2 {

std::optional<int> boardExitOffer(const BattleState& state, int unitIdx, int originHexId,
                                  std::span<const int> path, const RuleTables& tables) {
    if (unitIdx < 0 || size_t(unitIdx) >= state.units.size() || path.empty()) return std::nullopt;
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    const int dest = path.back();
    if (unit.hexId != dest) return std::nullopt;
    if (isZocHex(state, unit.side, dest, tables.unitTypes, tables.map)) {
        int from = originHexId;
        for (const int step : path) {
            if (isZocHex(state, unit.side, from, tables.unitTypes, tables.map)) return std::nullopt;
            from = step;
        }
    }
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
    result.vp = state.vpValueAt(map, state.units[size_t(unitIdx)].hexId, side);
    awardVp(state, side, result.vp);
    state.evictUnit(unitIdx);
    BattleUnit& unit = state.units[size_t(unitIdx)];
    unit.outcomeCode = kOutcomeExited;
    unit.men = 0;
    if (undo) undo->clear();
    result.sideEliminated = !sideHasLivingUnits(state, side);
    return result;
}

}  // namespace cwg2
