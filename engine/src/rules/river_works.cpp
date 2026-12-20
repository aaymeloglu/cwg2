#include "rules/river_works.h"

#include "rules/movement.h"  // hexAt
#include "rules/overlay_retile.h"

namespace cwg2 {

bool buildPontoon(const ScenarioMap& map, MapHex& hex, const TileInfoTable& tiles, const TransFxTable& trans) {
    if (!trans.find(uint32_t(hex.u2) | terrain::kPontoon)) return false;  // 410564..410597
    hex.u2 |= int(terrain::kPontoon);                                   // 410648..410679
    return overlay::placePontoon(hex, tiles) && retileOverlays(map, hex, tiles, trans);  // 410684, 4106b5
}

bool dismantlePontoon(const ScenarioMap& map, MapHex& hex, const TileInfoTable& tiles,
                      const TransFxTable& trans) {
    if (!(uint32_t(hex.u2) & terrain::kPontoon)) return false;  // 410791
    hex.u2 &= ~int(terrain::kPontoon);                         // 41086e
    overlay::drop(hex, terrain::kPontoon, tiles);              // 4108a2
    return retileOverlays(map, hex, tiles, trans);             // 4108cf
}

bool workRiver(BattleState* state, ScenarioMap& map, const TileInfoTable& tiles, const TransFxTable& trans,
               int hexId) {
    MapHex* live = hexAt(map, hexId);
    if (!live || !(uint32_t(live->u2) & terrain::kRiver)) return false;
    MapHex cell = *live;
    const bool done = (uint32_t(cell.u2) & terrain::kPontoon) ? dismantlePontoon(map, cell, tiles, trans)
                                                                : buildPontoon(map, cell, tiles, trans);
    if (!done) return false;
    *live = std::move(cell);
    // 00412950 on the centre only. The rebuild loops (4106f5..41074e, 41090f..410968) step over the
    // seven snapshots, but their bound is taken with 0x14 bytes still pushed (`lea ecx,[esp+0xd4]`), so
    // it is the second snapshot and the loop runs once. A harmless quirk: a neighbour's word cannot
    // change, and the build's Engineer delete re-sorts every cell (00412b90).
    overlay::rebuildTerrainWord(*live, tiles);
    if (state && !state->unitsAt(hexId).empty()) state->placeUnitInRosterOrder(state->unitsAt(hexId).front(), hexId);
    if (state) state->pontoonEdits.push_back(hexId);
    return true;
}

}  // namespace cwg2
