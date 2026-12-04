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

// 00434100 on raw (col, row) pairs; mapCols = g_MapInfo columns. hexDistance takes col*100+row ids,
// which cannot carry the line builder's off-map row -1 entries (such an id decodes to (col-1, 99)),
// so the walk measures line entries with the original's own col/row form. The VP drift's enemy scan
// (0045aa70) calls it too.
int colRowDistance(int c0, int r0, int c1, int r1, int mapCols);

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

// 00433150's per-hex mark for a Range >= 2 weapon: 0 none, 1 attackable, 2 an
// indirect weapon's no-LOS hex. Line of Fire off marks every in-range hex 1.
enum class AttackRangeMark { kNone = 0, kVisible = 1, kIndirectBlind = 2 };
AttackRangeMark attackRangeMark(int fromHexId, int hexId, int weaponRange, bool weaponIndirect, bool lineOfFire,
                                const ScenarioMap& map, const TransFxTable& transFx);

}  // namespace cwg2
