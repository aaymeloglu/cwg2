#include "rules/abatis_strip.h"

#include <algorithm>

#include "rules/movement.h"  // hexAt

namespace cwg2 {

namespace {
constexpr int kNoOverlayId = 99999;  // .MHX list3 sentinel (mhx.md field 3)
}  // namespace

bool clearAbatis(MapHex& hex, const TileInfoTable& tileInfo) {
    if ((uint32_t(hex.u2) & kAbatisTerrFxBit) == 0) return false;  // 004102b0's own entry test
    hex.u2 = int(uint32_t(hex.u2) & ~kAbatisTerrFxBit);
    // 00499a90 reads the overlay's cached TILEINFO row (+0x20 + 4i); rowForId is the same resolution.
    for (int& overlayId : hex.list3) {
        if (overlayId == kNoOverlayId) continue;
        const int row = tileInfo.rowForId(overlayId);
        if (row >= 0 && (tileInfo.rows[size_t(row)].terrFx & kAbatisTerrFxBit) != 0) overlayId = kNoOverlayId;
    }
    return true;
}

void stripAbatisAt(BattleState& state, ScenarioMap& liveMap, const TileInfoTable& tileInfo, int hexId) {
    MapHex* hex = hexAt(liveMap, hexId);
    if (!hex || !clearAbatis(*hex, tileInfo)) return;
    auto& record = state.abatisStrippedHexes;
    const auto at = std::lower_bound(record.begin(), record.end(), hexId);
    if (at == record.end() || *at != hexId) record.insert(at, hexId);
    // 004102b0 -> 00412950 on the captured hex: the occupant list in roster order, the owner byte from
    // each occupant (412b1d). An empty cell keeps its owner.
    if (const auto& occupants = state.unitsAt(hexId); !occupants.empty()) {
        const int first = occupants.front();
        state.placeUnitInRosterOrder(first, hexId);
    }
}

bool applyAbatisStrips(ScenarioMap& map, const TileInfoTable& tileInfo, const BattleState& state) {
    for (const int hexId : state.abatisStrippedHexes) {
        MapHex* hex = hexAt(map, hexId);
        if (!hex || !clearAbatis(*hex, tileInfo)) return false;
    }
    return true;
}

}  // namespace cwg2
