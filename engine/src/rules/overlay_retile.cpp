#include "rules/overlay_retile.h"

#include <algorithm>

#include "rules/movement.h"  // hexAt, hexNeighbors, inMapBounds, mhxCodeDigits

namespace cwg2 {
namespace overlay {
namespace {

constexpr unsigned kCity = 0x2, kSwamp = 0x8, kFort = 0x10, kStream = 0x20, kRiver = 0x40, kCoast = 0x80,
                   kRoad = 0x100, kMajorRoad = 0x200, kRail = 0x400, kUnbuiltRail = 0x800, kWall = 0x1000,
                   kPontoon = 0x2000, kSunkenRoad = 0x4000, kTrees = 0x8000, kRuin = 0x20000,
                   kSwampTrees = 0x40000, kAbatis = 0x80000;
constexpr unsigned kRoads = kRoad | kMajorRoad | kSunkenRoad;  // 004a2c50, 004a2d30, 00499570, 00499b00
// The overlays that keep trees as an overlay rather than the base tile (00411380, 00411660).
constexpr unsigned kTreeNeighbours = kRoads | kStream | kRail | kRiver | kUnbuiltRail | kWall;

unsigned bits(const MapHex& hex) { return unsigned(hex.u2); }
void clearBits(MapHex& hex, unsigned mask) { hex.u2 = int(bits(hex) & ~mask); }  // 00474140
bool admitted(const TransFxTable& trans, unsigned u2) { return trans.find(u2) != nullptr; }  // 00414700

// The six-side test at the head of the code selectors: no neighbour is connected.
bool noSides(const Digits& d) { return std::all_of(d.begin() + 1, d.end(), [](int v) { return v == 0; }); }

// The trees test after the bit clear: trees as the hex's only remaining overlay or none.
bool treesAlone(const MapHex& hex) { return (bits(hex) & kTrees) && count(hex) < 2; }

// 00411a40(.., 0): the swamp-trees base tile when the hex has no overlay; otherwise the swamp-trees
// overlays go.
void swampTreeBase(MapHex& hex, const TileInfoTable& tiles) {
    if (count(hex) >= 1) {
        drop(hex, kSwampTrees, tiles);
        return;
    }
    if (!(bits(hex) & kSwampTrees)) return;
    for (const auto& tile : tiles.rows)
        if ((baseListed(tile, hex) || hex.u4 != 0) && matches(tile.pattern, hex.u4) &&
            matches(tile.coastPattern, hex.u12) && (tile.terrFx & 0x1)) {
            hex.tileId = tile.id;
            return;
        }
}

// The tail of the code selectors when trees were alone: 00411660 then 00411380, both with 0.
bool retileTrees(MapHex& hex, const TileInfoTable& tiles, const TransFxTable& trans) {
    treeBase(hex, tiles);
    return placeTrees(hex, tiles, trans);
}

}  // namespace

unsigned maskOf(int tileId, const TileInfoTable& tiles) {
    const int row = tiles.rowForId(tileId);
    return row < 0 ? 0u : tiles.rows[size_t(row)].terrFx;
}

int count(const MapHex& hex) {
    return int(std::count_if(hex.list3.begin(), hex.list3.end(), [](int id) { return id != kNoOverlayId; }));
}

namespace {
void sortSlots(MapHex& hex, const TileInfoTable& tiles) {  // 00499bf0
    const auto key = [&](int id) { return id == kNoOverlayId ? 9999999u : maskOf(id, tiles); };
    std::sort(hex.list3.begin(), hex.list3.end(), [&](int a, int b) { return key(a) < key(b); });
}
}  // namespace

bool place(MapHex& hex, const TileInfoRow& tile, const TileInfoTable& tiles) {
    if (hex.list3.size() > 4) return false;
    hex.list3.resize(4, kNoOverlayId);
    for (int& id : hex.list3) {
        if (id != kNoOverlayId && !(maskOf(id, tiles) & tile.terrFx)) continue;
        id = tile.id;
        sortSlots(hex, tiles);
        return true;
    }
    return false;
}

void drop(MapHex& hex, unsigned mask, const TileInfoTable& tiles) {
    bool dropped = false;
    for (int& id : hex.list3)
        if (id != kNoOverlayId && (maskOf(id, tiles) & mask)) {
            id = kNoOverlayId;
            dropped = true;
        }
    if (dropped) sortSlots(hex, tiles);
}

bool baseListed(const TileInfoRow& tile, const MapHex& hex) {
    const auto& p = tile.basePatterns;
    return std::find(p.begin(), p.end(), hex.u5 & 255) != p.end();
}

bool baseMatches(const TileInfoRow& tile, const MapHex& hex) {
    return tile.basePatterns.front() == 0 || baseListed(tile, hex);
}

bool matches(int pattern, int actual, bool decrement, bool tileOnly) {
    const auto p = mhxCodeDigits(pattern), a = mhxCodeDigits(actual);
    for (size_t i = 0; i < p.size(); ++i) {
        const int value = a[i] - int(decrement);
        if (p[i] != 9 && (tileOnly || value != 9) && p[i] != value) return false;
    }
    return true;
}

bool anyMatches(const std::array<int, 4>& patterns, int actual) {
    return std::any_of(patterns.begin(), patterns.end(), [&](int pattern) { return matches(pattern, actual); });
}

bool streamMatches(const std::array<int, 4>& patterns, int code, unsigned u2) {
    // 004990e0 first looks for a pattern whose sides 1..6 match and answers 0 without one. Every
    // full-code try below also compares those sides, so that pass needs no code of its own.
    auto digits = mhxCodeDigits(code);
    const auto withCentre = [&](int centre) {
        digits[0] = centre;
        return anyMatches(patterns, encode(digits));
    };
    const bool stream = u2 & kStream, river = u2 & kRiver;
    if (stream && withCentre(1)) return true;
    if (river && withCentre(2)) return true;
    if ((stream || river) && withCentre(3)) return true;
    if ((stream || !river) && withCentre(4)) return true;
    if (stream || river) return false;
    return withCentre(0);
}

int encode(const Digits& digits) {
    int code = 0;
    for (int digit : digits) code = code * 10 + digit;
    return code;
}

bool placeStream(MapHex& hex, const TileInfoTable& tiles, const TransFxTable& trans, Digits d) {
    if (!admitted(trans, bits(hex) | kStream)) return false;
    if (noSides(d)) {
        d[0] = 0;
        clearBits(hex, kStream);
        drop(hex, kStream, tiles);
        hex.u13 = encode(d);
        return true;
    }
    const bool alone = treesAlone(hex);
    const int code = encode(d);
    for (const auto& tile : tiles.rows) {
        if (!(tile.terrFx & kStream) || !baseMatches(tile, hex) || !matches(tile.pattern, hex.u4) ||
            !anyMatches(tile.streamPatterns, code) || !matches(tile.coastPattern, hex.u12))
            continue;
        if (!place(hex, tile, tiles)) return false;
        hex.u13 = code;
        return !alone || retileTrees(hex, tiles, trans);
    }
    return false;
}

bool placeRiver(MapHex& hex, const TileInfoTable& tiles, const TransFxTable& trans, Digits d) {
    if (!admitted(trans, bits(hex) | kRiver)) return false;
    bool asOverlay = true;
    if (noSides(d)) {  // no connection: a river base tile, any class
        d[0] = 0;
        asOverlay = false;
        clearBits(hex, kRiver);
    }
    const bool alone = treesAlone(hex);
    const int code = encode(d);
    for (const auto& tile : tiles.rows) {
        if ((asOverlay && !(tile.terrFx & kRiver)) || !baseMatches(tile, hex) || !matches(tile.pattern, hex.u4) ||
            !streamMatches(tile.streamPatterns, code, bits(hex)) || !anyMatches(tile.streamPatterns, code))
            continue;
        if (asOverlay) {
            if (!place(hex, tile, tiles)) return false;
            hex.u13 = code;
        } else {
            hex.tileId = tile.id;
            hex.u13 = code;
            drop(hex, kRiver, tiles);
        }
        return !alone || retileTrees(hex, tiles, trans);
    }
    return false;
}

bool placeRoad(MapHex& hex, const TileInfoTable& tiles, const TransFxTable& trans, Digits d) {
    if (!admitted(trans, bits(hex))) return false;
    bool asOverlay = true;
    if (noSides(d)) {
        asOverlay = false;
        d[0] = 0;
        clearBits(hex, kRoads);  // 00499570
    }
    const bool trees = bits(hex) & kTrees;
    const bool fortified = bits(hex) & (kFort | kRuin);
    const int code = encode(d);
    for (const auto& tile : tiles.rows) {
        // 004a2c50 || 004a2d30 || !asOverlay: on a road hex only road rows, unless placing a base.
        if (asOverlay && (bits(hex) & kRoads) && !(tile.terrFx & kRoads)) continue;
        if (!baseMatches(tile, hex) || !matches(tile.pattern, hex.u4) || !anyMatches(tile.roadPatterns, code) ||
            !matches(tile.coastPattern, hex.u12) || !matches(tile.wallPattern, hex.u15) ||
            (fortified && !matches(tile.fortPattern, hex.u17)) ||
            !streamMatches(tile.streamPatterns, hex.u13, bits(hex)))
            continue;
        if (asOverlay) {
            if (!place(hex, tile, tiles)) return false;
            hex.roadCode = code;
        } else {
            hex.tileId = tile.id;
            hex.roadCode = code;
            drop(hex, kRoads, tiles);  // 00499b00
        }
        return !trees || retileTrees(hex, tiles, trans);
    }
    return false;
}

bool placeCityRoad(const ScenarioMap& map, MapHex& hex, const TileInfoTable& tiles, Digits d) {
    if (bits(hex) & (kMajorRoad | kSunkenRoad)) return false;
    const bool fortified = bits(hex) & (kFort | kRuin);
    if (d[0] != 0) d[0] = 5;
    const auto around = hexNeighbors(hex.hexId / 100, hex.hexId % 100);  // 00474650
    for (size_t side = 0; side < around.size(); ++side) {
        const auto [col, row] = around[side];
        if (!inMapBounds(map, col, row) || d[side + 1] != 1) continue;
        if (const auto* next = hexAt(map, hexIdOf(col, row)); next && (bits(*next) & kCity)) d[side + 1] = 3;
    }
    const int code = encode(d);
    for (const auto& tile : tiles.rows) {
        if (!(tile.terrFx & kRoad) || !baseMatches(tile, hex) || !anyMatches(tile.roadPatterns, code) ||
            !matches(tile.coastPattern, hex.u12) || (fortified && !matches(tile.fortPattern, hex.u17)) ||
            !streamMatches(tile.streamPatterns, hex.u13, bits(hex)))
            continue;
        return place(hex, tile, tiles);  // the code is not written back
    }
    return false;
}

bool placeCoast(MapHex& hex, const TileInfoTable& tiles, const TransFxTable& trans, const Digits& d) {
    if (!admitted(trans, bits(hex) | kCoast)) return false;
    const int code = encode(d);
    for (const auto& tile : tiles.rows) {
        if (!baseMatches(tile, hex) || !(tile.terrFx & kCoast)) continue;
        if (!matches(tile.pattern, hex.u4) && !matches(tile.pattern, hex.u4, true)) continue;
        if (!anyMatches(tile.roadPatterns, hex.roadCode) || !streamMatches(tile.streamPatterns, hex.u13, bits(hex)) ||
            !anyMatches(tile.railPatterns, hex.railCode) || !matches(tile.wallPattern, hex.u15) ||
            !matches(tile.coastPattern, code, false, true))
            continue;
        if (!place(hex, tile, tiles)) return false;
        hex.u12 = code;
        return true;
    }
    return false;
}

bool placeRail(MapHex& hex, const TileInfoTable& tiles, const TransFxTable& trans, Digits d) {
    if (!admitted(trans, bits(hex) | kRail)) return false;
    if (noSides(d)) {
        d[0] = 0;
        clearBits(hex, kRail);
        drop(hex, kRail, tiles);
        hex.railCode = encode(d);
        return true;
    }
    const bool alone = treesAlone(hex);
    const int code = encode(d);
    for (const auto& tile : tiles.rows) {
        if (!(tile.terrFx & kRail) || !baseMatches(tile, hex) || !matches(tile.pattern, hex.u4) ||
            !matches(tile.coastPattern, hex.u12) || !anyMatches(tile.roadPatterns, hex.roadCode) ||
            !streamMatches(tile.streamPatterns, hex.u13, bits(hex)) || !anyMatches(tile.railPatterns, code))
            continue;
        if (!place(hex, tile, tiles)) return false;
        hex.railCode = code;
        return !alone || retileTrees(hex, tiles, trans);
    }
    return false;
}

bool placeUnbuiltRail(MapHex& hex, const TileInfoTable& tiles, const TransFxTable& trans, Digits d) {
    if (!admitted(trans, bits(hex) | kUnbuiltRail)) return false;
    bool asOverlay = true;
    if (noSides(d)) {
        d[0] = 0;
        asOverlay = false;
        clearBits(hex, kUnbuiltRail);
    }
    const bool alone = treesAlone(hex);
    const int code = encode(d);
    for (const auto& tile : tiles.rows) {
        if ((asOverlay && !(tile.terrFx & kUnbuiltRail)) || !baseMatches(tile, hex) ||
            !matches(tile.pattern, hex.u4) || !streamMatches(tile.streamPatterns, hex.u13, bits(hex)) ||
            !anyMatches(tile.roadPatterns, hex.roadCode) || !anyMatches(tile.railPatterns, code))
            continue;
        if (asOverlay) {
            if (!place(hex, tile, tiles)) return false;
            hex.railCode = code;
        } else {
            hex.tileId = tile.id;
            hex.railCode = code;
            drop(hex, kUnbuiltRail, tiles);
        }
        return !alone || retileTrees(hex, tiles, trans);
    }
    return false;
}

bool placeWall(MapHex& hex, const TileInfoTable& tiles, const TransFxTable& trans, Digits d) {
    if (!admitted(trans, bits(hex) | kWall)) return false;
    bool asOverlay = true;
    if (noSides(d)) {
        d[0] = 0;
        asOverlay = false;
        clearBits(hex, kWall);
    }
    const bool alone = treesAlone(hex);
    const int code = encode(d);
    for (const auto& tile : tiles.rows) {
        if ((asOverlay && !(tile.terrFx & kWall)) || !baseMatches(tile, hex) || !matches(tile.pattern, hex.u4) ||
            !anyMatches(tile.roadPatterns, hex.roadCode) || !streamMatches(tile.streamPatterns, hex.u13, bits(hex)) ||
            !anyMatches(tile.railPatterns, hex.railCode) || !matches(tile.coastPattern, hex.u12) ||
            !matches(tile.wallPattern, code))  // 004994d0
            continue;
        if (asOverlay) {
            if (!place(hex, tile, tiles)) return false;
            hex.u15 = code;
        } else {
            hex.tileId = tile.id;
            hex.u15 = code;
            drop(hex, kWall, tiles);
        }
        return !alone || retileTrees(hex, tiles, trans);
    }
    return false;
}

bool placePontoon(MapHex& hex, const TileInfoTable& tiles) {
    for (const auto& tile : tiles.rows)
        if ((tile.terrFx & kPontoon) && baseMatches(tile, hex) && streamMatches(tile.streamPatterns, hex.u13, bits(hex)))
            return place(hex, tile, tiles);
    return false;
}

bool placeTrees(MapHex& hex, const TileInfoTable& tiles, const TransFxTable& trans) {
    if (bits(hex) & kSwamp) return placeSwampTrees(hex, tiles, trans);
    if (!admitted(trans, bits(hex) | kTrees)) return false;
    const bool asOverlay = bits(hex) & kTreeNeighbours;
    for (const auto& tile : tiles.rows) {
        if ((asOverlay && tile.overlayClass == 0) || !(tile.terrFx & kTrees) ||
            !admitted(trans, bits(hex) | tile.terrFx) || !(baseListed(tile, hex) || hex.u4 != 0) ||
            !matches(tile.pattern, hex.u4) || !matches(tile.coastPattern, hex.u12))
            continue;
        if (!asOverlay) {
            hex.tileId = tile.id;
            return true;
        }
        return place(hex, tile, tiles);
    }
    return false;
}

bool placeSwampTrees(MapHex& hex, const TileInfoTable& tiles, const TransFxTable& trans) {
    clearBits(hex, kSwamp);
    if (!admitted(trans, bits(hex) | kSwampTrees)) return false;
    for (const auto& tile : tiles.rows) {
        if (tile.overlayClass == 0 || !(tile.terrFx & kSwampTrees) || !admitted(trans, bits(hex) | tile.terrFx) ||
            !(baseListed(tile, hex) || hex.u4 != 0) || !matches(tile.pattern, hex.u4))
            continue;
        return place(hex, tile, tiles);
    }
    return false;
}

void treeBase(MapHex& hex, const TileInfoTable& tiles) {
    if (bits(hex) & kSwampTrees) return swampTreeBase(hex, tiles);
    if ((bits(hex) & kTreeNeighbours) && count(hex) > 1) drop(hex, kTrees, tiles);
    if (!(bits(hex) & kTrees)) return;
    for (const auto& tile : tiles.rows)
        if ((baseListed(tile, hex) || hex.u4 != 0) && matches(tile.pattern, hex.u4) &&
            matches(tile.coastPattern, hex.u12) && (tile.terrFx & 0x1)) {
            hex.tileId = tile.id;
            return;
        }
}

bool placeFort(MapHex& hex, const TileInfoTable& tiles, const TransFxTable& trans, const Digits& d, unsigned bit) {
    const int code = encode(d);
    if (code == 0)
        drop(hex, bit, tiles);
    else if (!admitted(trans, bits(hex) | bit))
        return false;
    for (const auto& tile : tiles.rows) {
        if (!baseMatches(tile, hex) || (d[0] != 0 && !(tile.terrFx & bit))) continue;
        if (!matches(tile.pattern, hex.u4) && !matches(tile.pattern, hex.u4, true)) continue;
        if (!anyMatches(tile.roadPatterns, hex.roadCode) || !matches(tile.fortPattern, code, false, true)) continue;
        return place(hex, tile, tiles);
    }
    return false;
}

bool placeAbatis(MapHex& hex, const TileInfoTable& tiles) {
    for (const auto& tile : tiles.rows)
        if ((tile.terrFx & kAbatis) && baseMatches(tile, hex)) return place(hex, tile, tiles);
    return false;
}

void rebuildTerrainWord(MapHex& hex, const TileInfoTable& tiles) {
    bool baseSeen = false;
    for (const auto& tile : tiles.rows) {
        if (tile.id == hex.tileId) {  // 4129cc..4129fe: every matching row, not only the first
            hex.u2 = tile.terrFx == kTrees ? hex.u2 | int(kTrees) : int(tile.terrFx);
            baseSeen = true;
        }
        if (baseSeen && (hex.list3.empty() || hex.list3[0] == kNoOverlayId)) break;  // 412a04..412a15
        if (tile.overlayClass == 0) continue;  // 412a17..412a5f
        if (std::find(hex.list3.begin(), hex.list3.end(), tile.id) != hex.list3.end()) hex.u2 |= int(tile.terrFx);
    }
}

}  // namespace overlay

bool retileOverlays(ScenarioMap& map, const TileInfoTable& tiles, const TransFxTable& trans, int hexId) {
    MapHex* hex = hexAt(map, hexId);
    return hex && retileOverlays(map, *hex, tiles, trans);
}

bool retileOverlays(const ScenarioMap& map, MapHex& cell, const TileInfoTable& tiles, const TransFxTable& trans) {
    using namespace overlay;
    MapHex* hex = &cell;
    const int overlays = count(*hex);
    if (overlays < 1) return true;
    const MapHex before = *hex;  // the selectors' codes come from this copy
    hex->list3.assign(4, kNoOverlayId);  // 00499550
    bool cityRoad = false;  // set by the first road tile whose first road pattern leads with 5; never reset
    for (int slot = 0; slot < overlays && slot < int(before.list3.size()); ++slot) {
        // The original reads the slot's cached row (+0x20); an empty or unknown slot has none.
        const int row = tiles.rowForId(before.list3[size_t(slot)]);
        if (row < 0) continue;
        const TileInfoRow& tile = tiles.rows[size_t(row)];
        bool placed = true;
        switch (tile.terrFx) {
        case kStream: {
            auto d = mhxCodeDigits(before.u13);
            if (bits(*hex) & kCity) d[0] = 5;
            placed = placeStream(*hex, tiles, trans, d);
            break;
        }
        case kFort: placed = placeFort(*hex, tiles, trans, mhxCodeDigits(before.u17), kFort); break;
        case kCoast: placed = placeCoast(*hex, tiles, trans, mhxCodeDigits(before.u12)); break;
        case kRiver: placed = placeRiver(*hex, tiles, trans, mhxCodeDigits(before.u13)); break;
        case kRoad:
        case kMajorRoad:
        case kSunkenRoad: {
            if (mhxCodeDigits(tile.roadPatterns[0])[0] == 5) cityRoad = true;
            const auto d = mhxCodeDigits(before.roadCode);
            placed = cityRoad && tile.terrFx == kRoad ? placeCityRoad(map, *hex, tiles, d)
                                                      : placeRoad(*hex, tiles, trans, d);
            break;
        }
        case kUnbuiltRail: placed = placeUnbuiltRail(*hex, tiles, trans, mhxCodeDigits(before.railCode)); break;
        case kRail: {
            auto d = mhxCodeDigits(before.railCode);
            if (bits(*hex) & kCity) d[0] = 3;
            placed = placeRail(*hex, tiles, trans, d);
            break;
        }
        case kPontoon: placed = placePontoon(*hex, tiles); break;
        case kWall: placed = placeWall(*hex, tiles, trans, mhxCodeDigits(before.u15)); break;
        case kTrees: placed = placeTrees(*hex, tiles, trans); break;
        case kRuin: placed = placeFort(*hex, tiles, trans, mhxCodeDigits(before.u17), kRuin); break;
        case kAbatis: placed = placeAbatis(*hex, tiles); break;
        default: break;  // Rocky Knoll, swamp trees and base classes have no case: the overlay is not put back
        }
        if (!placed) return false;
    }
    return true;
}

}  // namespace cwg2
