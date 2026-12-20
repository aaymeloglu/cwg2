#include "rules/river_works.h"

#include "rules/movement.h"  // hexAt, hexNeighbors
#include "rules/overlay_retile.h"

namespace cwg2 {

bool buildPontoon(const ScenarioMap& map, MapHex& hex, const TileInfoTable& tiles, const TransFxTable& trans) {
    if (!trans.find(uint32_t(hex.u2) | kPontoonTerrFxBit)) return false;  // 410564..410597
    hex.u2 |= int(kPontoonTerrFxBit);                                     // 410648..410679
    return overlay::placePontoon(hex, tiles) && retileOverlays(map, hex, tiles, trans);  // 410684, 4106b5
}

bool dismantlePontoon(const ScenarioMap& map, MapHex& hex, const TileInfoTable& tiles,
                      const TransFxTable& trans) {
    if (!(uint32_t(hex.u2) & kPontoonTerrFxBit)) return false;  // 410791
    hex.u2 &= ~int(kPontoonTerrFxBit);                          // 41086e
    overlay::drop(hex, kPontoonTerrFxBit, tiles);               // 4108a2
    return retileOverlays(map, hex, tiles, trans);              // 4108cf
}

bool workRiver(BattleState* state, ScenarioMap& map, const TileInfoTable& tiles, const TransFxTable& trans,
               int hexId) {
    MapHex* live = hexAt(map, hexId);
    if (!live || !(uint32_t(live->u2) & kRiverTerrFxBit)) return false;
    MapHex cell = *live;
    const bool done = (uint32_t(cell.u2) & kPontoonTerrFxBit) ? dismantlePontoon(map, cell, tiles, trans)
                                                                : buildPontoon(map, cell, tiles, trans);
    if (!done) return false;
    *live = std::move(cell);
    // The rebuild loops (4106f9..41074e, 410913..410968) visit the centre and the six snapshots. An
    // off-map side leaves its snapshot unwritten, and 00412950's range test turns most such ids away;
    // the rebuild is the identity on an unchanged cell, so the port visits on-map cells only.
    const auto rebuild = [&](int id) {
        MapHex* hex = hexAt(map, id);
        if (!hex || hex->hexId != id) return;
        overlay::rebuildTerrainWord(*hex, tiles);
        if (state && !state->unitsAt(id).empty()) state->placeUnitInRosterOrder(state->unitsAt(id).front(), id);
    };
    rebuild(hexId);
    for (const auto& [col, row] : hexNeighbors(hexId / 100, hexId % 100))
        if (inMapBounds(map, col, row)) rebuild(hexIdOf(col, row));
    if (state) state->pontoonEdits.push_back(hexId);
    return true;
}

}  // namespace cwg2
