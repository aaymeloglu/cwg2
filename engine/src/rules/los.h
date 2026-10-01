#pragma once

#include <vector>

#include "gamedata/game_set.h"
#include "gamedata/terrfx.h"
#include "rules/battle_state.h"

namespace cwg2 {

// One drllos.c line entry (004337d0): +0 col, +4 row, +0xc spine, +0x10 skipped.
struct LosLineEntry {
    int col = 0;
    int row = 0;
    bool spine = false;
    bool skipped = false;
    bool operator==(const LosLineEntry&) const = default;
};

// 00434150 over 00434190 axial coordinates; equals hexDistance (tested).
int losHexDistance(int fromHexId, int toHexId, int mapCols);
// 004337d0 (debug visualizer, DAT_004f1264 path dropped). mapCols = g_MapInfo.
std::vector<LosLineEntry> buildLosLine(int fromHexId, int toHexId, int mapCols);
// 00414750(hex+0xc): exact TRANSFX match of MapHex::u2 (MHX field 2, verbatim) -- NOT
// effectiveTerrFxMask (P-9); unmatched never blocks.
bool losHexBlocks(const MapHex& hex, const TransFxTable& transFx);
// 004333f0 -> 00433440: caller order preserved ('c' save early-out dropped).
bool losHexToHex(int fromHexId, int toHexId, const ScenarioMap& map, const TransFxTable& transFx);
// 00433350's sort: lower hex id first, then losHexToHex (observationally neutral, P-7).
bool losBetweenSorted(int hexA, int hexB, const ScenarioMap& map, const TransFxTable& transFx);
// 00433350: from the unit's current hex.
bool losUnitToHex(const BattleState& state, int unitIdx, int targetHexId, const ScenarioMap& map,
                  const TransFxTable& transFx);

}  // namespace cwg2
