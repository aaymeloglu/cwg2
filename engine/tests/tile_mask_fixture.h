#pragma once

#include "gamedata/terrfx.h"

namespace cwg2 {

// Test fixtures only. The live map reads u2, which can include bits absent from its tiles.
inline std::optional<uint32_t> effectiveTerrFxMask(const MapHex& hex, const TileInfoTable& tileInfo) {
    const int baseRow = tileInfo.rowForId(hex.tileId);
    if (baseRow < 0) return std::nullopt;
    uint32_t mask = tileInfo.rows[size_t(baseRow)].terrFx;
    for (const int overlayId : hex.list3) {
        if (overlayId == kNoOverlayId) continue;
        const int row = tileInfo.rowForId(overlayId);
        if (row >= 0) mask |= tileInfo.rows[size_t(row)].terrFx;
    }
    return mask;
}

}  // namespace cwg2
