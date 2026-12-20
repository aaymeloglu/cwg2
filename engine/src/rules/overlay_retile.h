#pragma once

// The overlay auto-tiler: 004995a0 and the per-class selectors it calls (re/notes/engineering.md
// "Overlay retile"). The selectors pick the first TILEINFO row, in file order, whose pattern columns
// accept the hex. They read the live hex and write back the code they were given.

#include <array>
#include <cstdint>

#include "gamedata/game_set.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"
#include "rules/terrain_bits.h"

namespace cwg2 {

namespace overlay {

using Digits = std::array<int, 7>;  // 00499de0: centre, then six sides

unsigned maskOf(int tileId, const TileInfoTable& tiles);
int count(const MapHex& hex);  // 00499530: slots that are not 99999
// 00499b40 then 00499bf0: the first empty slot, or the first whose tile shares a mask bit with the
// new one, takes the tile; the slots sort by mask with the empty ones last. u2 is left alone.
bool place(MapHex& hex, const TileInfoRow& tile, const TileInfoTable& tiles);
// 00499a90: empties every slot whose tile has a bit of `mask`, then sorts.
void drop(MapHex& hex, unsigned mask, const TileInfoTable& tiles);
// BasePat holds the hex's +0x34 byte (u5 & 255); baseMatches also accepts a list starting with 0.
bool baseListed(const TileInfoRow& tile, const MapHex& hex);
bool baseMatches(const TileInfoRow& tile, const MapHex& hex);
// 00499010, or 00499070 with `decrement`: every digit equal, 9 matching anything. With `tileOnly`
// only the pattern's 9 is a wildcard (the inline Fort and Coast loops in 0040d150 and 0040eb80).
bool matches(int pattern, int actual, bool decrement = false, bool tileOnly = false);
bool anyMatches(const std::array<int, 4>& patterns, int actual);  // 004993f0, and 00499460 on digits
// 004990e0: some pattern matches `code` with its centre digit tried as 1 (stream), 2 (river), 3 (either),
// 4 (stream or no river) and, without stream or river, 0.
bool streamMatches(const std::array<int, 4>& patterns, int code, unsigned u2);
int encode(const Digits& digits);  // 00499d50

// The selectors, each on the live hex. `d` is the code to place.
bool placeStream(MapHex&, const TileInfoTable&, const TransFxTable&, Digits d);         // 004a4250
bool placeRiver(MapHex&, const TileInfoTable&, const TransFxTable&, Digits d);          // 004a4c10
bool placeRoad(MapHex&, const TileInfoTable&, const TransFxTable&, Digits d);           // 004a25a0
bool placeCityRoad(const ScenarioMap&, MapHex&, const TileInfoTable&, Digits d);        // 004a2920
bool placeCoast(MapHex&, const TileInfoTable&, const TransFxTable&, const Digits& d);   // 0040eb80(.., 1)
bool placeRail(MapHex&, const TileInfoTable&, const TransFxTable&, Digits d);           // 004a5600
bool placeUnbuiltRail(MapHex&, const TileInfoTable&, const TransFxTable&, Digits d);    // 004a6010
bool placeWall(MapHex&, const TileInfoTable&, const TransFxTable&, Digits d);           // 004a3570
bool placePontoon(MapHex&, const TileInfoTable&);                                       // 00410980
bool placeTrees(MapHex&, const TileInfoTable&, const TransFxTable&);                    // 00411380(.., 0)
bool placeSwampTrees(MapHex&, const TileInfoTable&, const TransFxTable&);               // 004118b0(.., 0)
void treeBase(MapHex&, const TileInfoTable&);                                           // 00411660(.., 0)
// 0040d150 (bit 0x10) and 0040dad0 (bit 0x20000).
bool placeFort(MapHex&, const TileInfoTable&, const TransFxTable&, const Digits& d, unsigned bit);
bool placeAbatis(MapHex&, const TileInfoTable&);                                        // 00410470

// 00412950's terrain-word loop (4129cc..412a5f): over the TILEINFO rows in file order, the row of the
// base tile sets u2 to its mask (a Trees base ORs 0x8000 into u2 instead), and an overlay row
// (Overlay class != 0) whose id fills a slot ORs its mask in. The walk stops after the base row once
// slot 0 is empty. A base row after an overlay row overwrites that overlay's bit.
void rebuildTerrainWord(MapHex&, const TileInfoTable&);

}  // namespace overlay

// 004995a0: empties the hex's four overlay slots and places each former overlay again with its
// class's selector, in slot order. Returns false when a selector fails; the hex is then partly
// rebuilt, and the caller puts the cells back (00499cb0). A hex without overlays returns true.
bool retileOverlays(ScenarioMap& map, const TileInfoTable& tiles, const TransFxTable& trans, int hexId);
// The same on `hex`, which may be a copy of its cell: the selectors write only `hex`, and the City road
// selector reads the neighbours' City bit from `map`.
bool retileOverlays(const ScenarioMap& map, MapHex& hex, const TileInfoTable& tiles, const TransFxTable& trans);

}  // namespace cwg2
