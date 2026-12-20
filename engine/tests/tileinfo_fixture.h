#pragma once

// Hand-built TILEINFO and TRANSFX tables and a small grass board for the overlay tests (#333).

#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

#include "combat_test_util.h"  // makeUniformMap, hexRef
#include "gamedata/game_set.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"

namespace cwg2::tile_test {

using rules_test::hexRef;
using rules_test::makeUniformMap;

// One TILEINFO row; every pattern column defaults to all wildcards and BasePat to 0 (any base).
struct Row {
    int id;
    unsigned mask;
    int overlay = 1;
    const char* pattern = "9999999";
    const char* base = "0";
    const char* road = "9999999";
    const char* coast = "9999999";
    const char* stream = "9999999";
    const char* rail = "9999999";
    const char* wall = "9999999";
    const char* fort = "9999999";
};

inline TileInfoTable table(std::initializer_list<Row> rows) {
    std::string tsv =
        "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
        "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n";
    for (const Row& r : rows)
        tsv += std::to_string(r.id) + '\t' + std::to_string(r.mask) + "\tRow\t0\t0\t0\t" + r.pattern + '\t' +
               r.base + '\t' + std::to_string(r.overlay) + '\t' + r.road + '\t' + r.coast + '\t' + r.stream + '\t' +
               r.rail + '\t' + r.wall + '\t' + r.fort + "\t0\r\n";
    return parseTileInfo(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TILEINFO.TXT");
}

// TRANSFX rows for the given terrain words (00414700 finds a row or answers 99999).
inline TransFxTable words(std::initializer_list<unsigned> values) {
    std::string tsv = "TerrFX ID\tIndex\tGraphic id\tLOS Block?\tName\t\tComment\r\n";
    for (unsigned v : values) tsv += std::to_string(v) + "\t1\t0\t0\tWord\t\t\r\n";
    return parseTransFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TRANSFX.TXT");
}

constexpr int kNone = kNoOverlayId;
using Slots = std::vector<int>;

// A 3x3 grass map; the tests work on hex 101 (column 1, row 1).
struct Board {
    ScenarioMap map = makeUniformMap(3, 3);
    MapHex& hex = hexRef(map, 101);
};

}  // namespace cwg2::tile_test
