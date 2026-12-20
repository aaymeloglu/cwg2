#pragma once

// The Engineer's river cases (#333; re/notes/engineering.md "River work"): building a pontoon bridge
// on a river hex (00410550) and taking one down (00410760).

#include <cstdint>

#include "gamedata/game_set.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"
#include "rules/battle_state.h"

namespace cwg2 {

inline constexpr uint32_t kRiverTerrFxBit = 0x40;
inline constexpr uint32_t kPontoonTerrFxBit = 0x2000;

// 00410550 with rebuild 0, on `hex`, a copy of its cell: refused when TRANSFX has no row for u2 | 0x2000
// (00414700). Otherwise sets 0x2000 in u2, places a Pontoon tile (00410980) and retiles the hex
// (004995a0). On false `hex` is part-built and the caller drops it, as 00499cb0 puts the cells back.
bool buildPontoon(const ScenarioMap& map, MapHex& hex, const TileInfoTable& tiles, const TransFxTable& trans);

// 00410760 with rebuild 0, on a copy: refused without 0x2000; otherwise clears the bit, empties every
// slot whose tile has it (00499a90) and retiles the hex. False as above.
bool dismantlePontoon(const ScenarioMap& map, MapHex& hex, const TileInfoTable& tiles,
                      const TransFxTable& trans);

// 00410550 or 00410760 on the live cell `hexId` with rebuild 1, chosen by its 0x2000 bit. Both write
// only the centre cell before 00499cb0 can put the seven cells back, so a refusal leaves the map as it
// was. On success the centre is committed and 00412950 runs on all seven cells: the terrain word
// (overlay::rebuildTerrainWord) and, given a state, each cell's occupants in roster order with the
// owner byte. A success is appended to state->pontoonEdits.
bool workRiver(BattleState* state, ScenarioMap& map, const TileInfoTable& tiles, const TransFxTable& trans,
               int hexId);

}  // namespace cwg2
