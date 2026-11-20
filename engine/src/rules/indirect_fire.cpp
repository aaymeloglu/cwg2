#include "rules/indirect_fire.h"

#include "rules/combat_basics.h"
#include "rules/los.h"
#include "rules/movement.h"

namespace cwg2 {

bool originalHexOnMap(const ScenarioMap& map, int col, int row) {
    if (col < 0 || row < 0) return false;
    if (row > map.info.ysize - 2 || col > map.info.xsize - 2) return false;
    return !((col & 1) != 0 && row < 1);
}

std::vector<int> indirectScatterCandidates(const BattleState& state, int attackerIdx, int targetHexId,
                                           const SpreadTable& weapons, const ScenarioMap& map) {
    std::vector<int> out;
    if (attackerIdx < 0 || size_t(attackerIdx) >= state.units.size()) return out;
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    const int range = weaponIntCol(attacker, weapons, "Range", 0);
    const auto [targetCol, targetRow] = hexColRow(targetHexId);
    for (const auto& [col, row] : hexNeighbors(targetCol, targetRow)) {
        if (!originalHexOnMap(map, col, row)) continue;  // 004747e0 -1 / 00475620
        const int hex = hexIdOf(col, row);
        if (hexDistance(attacker.hexId, hex) > range || hex == attacker.hexId) continue;
        out.push_back(hex);
    }
    return out;
}

IndirectShot rollIndirectShot(const BattleState& state, int attackerIdx, int targetHexId, const SpreadTable& weapons,
                              const ScenarioMap& map, const TransFxTable& transFx, Rng& rng) {
    IndirectShot shot;
    shot.aimedHexId = shot.finalHexId = targetHexId;
    if (attackerIdx < 0 || size_t(attackerIdx) >= state.units.size()) return shot;
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    shot.los = losUnitToHex(state, attackerIdx, targetHexId, map, transFx);
    const int pct = weaponIntCol(attacker, weapons, shot.los ? "CanSee" : "Can't See", 0);  // +0x94 / +0x98
    ++shot.draws;
    shot.hit = rng.roll(0, 99) < pct;  // rand() % 100 < pct
    if (shot.hit) return shot;
    const std::vector<int> candidates = indirectScatterCandidates(state, attackerIdx, targetHexId, weapons, map);
    if (candidates.empty()) return shot;  // P-3 bound (unreachable on shipped maps): no draw, aimed hex stands
    ++shot.draws;
    shot.finalHexId = candidates[size_t(rng.roll(0, int(candidates.size()) - 1))];  // rand() % n
    return shot;
}

double indirectFireMultiplier(bool hit, bool spotted, bool los) {
    if (!hit) return 0.3;                  // _DAT_004ea4b0
    if (spotted) return los ? 1.0 : 0.7;   // _DAT_004ea4b8
    return los ? 0.55 : 0.4;               // _DAT_004ea4c8 / _DAT_004ea4c0
}

}  // namespace cwg2
