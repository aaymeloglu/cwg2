// #333: 004995a0 run on every overlay hex of every shipped scenario, against the authored .MHX row.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>

#include "corpus_util.h"
#include "gamedata/game_set.h"
#include "rules/overlay_retile.h"

using namespace cwg2;
namespace fs = std::filesystem;

namespace {

// The fields 004995a0 can change: the base tile, the slots, the terrain word and the five codes.
bool sameCell(const MapHex& a, const MapHex& b) {
    return a.tileId == b.tileId && a.list3 == b.list3 && a.u2 == b.u2 && a.roadCode == b.roadCode &&
           a.u12 == b.u12 && a.u13 == b.u13 && a.railCode == b.railCode && a.u15 == b.u15;
}

std::string describe(const MapHex& h) {
    std::ostringstream s;
    s << "tile " << h.tileId << " u2 0x" << std::hex << h.u2 << std::dec << " slots";
    for (int id : h.list3) s << ' ' << id;
    s << " pattern " << h.u4 << " base " << (h.u5 & 255) << " road " << h.roadCode << " coast " << h.u12 << " stream " << h.u13 << " rail " << h.railCode << " wall "
      << h.u15 << " fort " << h.u17;
    return s.str();
}

struct Survey {
    std::map<std::string, int> buckets;
    std::ofstream log;
};

// Which kind of difference: a failed retile, an overlay class with no case, a variant swap (each
// changed slot keeps its mask), or another change.
std::string classify(const MapHex& authored, const MapHex& retiled, bool ok, const TileInfoTable& tiles) {
    if (!ok) return "failed";
    if (overlay::count(retiled) < overlay::count(authored)) {
        for (int id : authored.list3) {
            const unsigned mask = overlay::maskOf(id, tiles);
            if (id != kNoOverlayId && std::find(retiled.list3.begin(), retiled.list3.end(), id) == retiled.list3.end() &&
                mask != 0x10000 && mask != 0x40000)
                return "slot lost";
        }
        return "no case (Rocky Knoll, Tree/Swamp)";
    }
    if (authored.tileId != retiled.tileId) return "base tile changed";
    if (authored.u2 != retiled.u2) return "terrain word changed";
    if (authored.roadCode != retiled.roadCode || authored.u12 != retiled.u12 || authored.u13 != retiled.u13 ||
        authored.railCode != retiled.railCode || authored.u15 != retiled.u15)
        return "code changed";
    for (size_t i = 0; i < authored.list3.size() && i < retiled.list3.size(); ++i)
        if (overlay::maskOf(authored.list3[i], tiles) != overlay::maskOf(retiled.list3[i], tiles)) return "slots moved";
    return "variant";
}

}  // namespace

// Each scenario hex with an overlay, retiled on its own and compared with the .MHX row. The retile is
// only run on an edited hex in the game; on authored hexes it shows where the editor placed tiles
// the selectors would not choose. re/export/pontoon-evidence/retile_diagnose.log gives the reason for
// every differing hex: the authored row fails one of its selector's tests on the authored cell
// (coast pattern or column, stream or road coast, the hex's TRANSFX row), 00411660 puts a grass base
// under a trees overlay, or a row earlier in file order also passes. CWG2_RETILE_LOG writes the cells.
TEST_CASE("corpus: 004995a0 on every overlay hex of every scenario reproduces 202686 of 207007 authored cells "
          "[RE 004995a0 499628..4996db]",
          "[corpus]") {
    const fs::path root = test::corpusDataRoot();
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const TileInfoTable tiles = loadTileInfo(paths.spreadDir() / "TILEINFO.TXT");
    const TransFxTable trans = loadTransFx(paths.spreadDir() / "TRANSFX.TXT");
    Survey survey;
    if (const char* out = std::getenv("CWG2_RETILE_LOG")) survey.log.open(out);
    for (const auto& entry : listScenarios(paths).entries) {
        ScenarioSet set = loadScenarioMap(paths, entry.manifestPath);
        for (auto& hex : set.map.hexes) {
            if (overlay::count(hex) < 1) continue;
            const MapHex authored = hex;
            const bool ok = retileOverlays(set.map, tiles, trans, hex.hexId);
            const std::string kind = sameCell(authored, hex) ? "identical" : classify(authored, hex, ok, tiles);
            ++survey.buckets[kind];
            if (kind != "identical" && survey.log)
                survey.log << entry.manifestPath.stem().string() << ' ' << authored.hexId << ' ' << kind
                           << "\n  authored " << describe(authored) << "\n  retiled  " << describe(hex) << '\n';
            hex = authored;
        }
    }
    if (survey.log)
        for (const auto& [kind, n] : survey.buckets) survey.log << "# " << kind << ' ' << n << '\n';
    // Rocky Knoll (0x10000) and Tree/Swamp (0x40000) have no case in the dispatch, so the original
    // drops them too.
    CHECK(survey.buckets == std::map<std::string, int>{{"identical", 202686},
                                                       {"no case (Rocky Knoll, Tree/Swamp)", 3346},
                                                       {"failed", 651},
                                                       {"variant", 284},
                                                       {"base tile changed", 40}});
}
