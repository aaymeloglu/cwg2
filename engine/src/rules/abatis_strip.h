#pragma once

// The Abatis half of 0040c920 (#61; re/notes/combat.md "Stage 21"): a captured hex, or the hex of a side
// whose every slot broke, loses its Abatis.

#include <cstdint>

#include "gamedata/game_set.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"
#include "rules/battle_state.h"

namespace cwg2 {

inline constexpr uint32_t kAbatisTerrFxBit = 0x80000;  // TERRFX/TILEINFO "Abatis" (TILEINFO ids 1096..1102)

// 004102b0 on one hex: clears u2 bit 0x80000 (00474140) and, through 00499a90, every list3 overlay
// slot whose TILEINFO TerrFx has the bit (it becomes 99999). Returns false, changing nothing, when u2
// lacks the bit. The 00412950 u2 recompute that follows is not modelled: on every shipped abatis hex
// it equals the bit clear (the pin's corpus check).
bool clearAbatis(MapHex& hex, const TileInfoTable& tileInfo);

// A 0040c920 call site: when the hex has the bit, clears it on the live map, records the hex in
// state.abatisStrippedHexes, and repeats 00412950's cell rebuild (roster order and the owner byte,
// placeUnitInRosterOrder).
void stripAbatisAt(BattleState& state, ScenarioMap& liveMap, const TileInfoTable& tileInfo, int hexId);

// 0040c920, also shared by the engineer's fort and abatis removal cases.
void captureWorks(BattleState&, ScenarioMap&, const TileInfoTable&, const TransFxTable&, int hexId);

// The Engineer's works on its own hex, as 004bbbc0, 004bbf30 and 004bc390 classify it (the case numbers
// are theirs): a river first, then a fort, then the Abatis. Only a build consumes the Engineer.
enum class EngineerWork { kBuildPontoon = 0, kDismantlePontoon = 1, kBuildAbatis = 2, kClearAbatis = 3, kRuinFort = 4 };
EngineerWork engineerWorkCase(const MapHex& hex);
// 004bbf30's probe: the case's operation would succeed. The map is left as it was (00499cb0).
bool canWorkAt(const ScenarioMap&, const TileInfoTable&, const TransFxTable&, int hexId);
// 004bc390's operation with rebuild 1, recorded in the state's terrain edits.
bool engineerWorkAt(BattleState&, ScenarioMap&, const TileInfoTable&, const TransFxTable&, int hexId);

// Replay the net terrain edits on a fresh scenario. Discard the map on failure.
bool applyTerrainChanges(ScenarioMap& map, const TileInfoTable& tileInfo, const BattleState& state,
                         const TransFxTable& trans = {});

}  // namespace cwg2
