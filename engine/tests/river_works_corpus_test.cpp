// #333: the Engineer's river cases and 00412950's terrain word over every shipped scenario.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "corpus_util.h"
#include "gamedata/game_set.h"
#include "rules/abatis_strip.h"
#include "rules/movement.h"
#include "rules/overlay_retile.h"
#include "rules/river_works.h"

using namespace cwg2;
namespace fs = std::filesystem;

namespace {

struct Corpus {
    GameDataPaths paths;
    TileInfoTable tiles;
    TransFxTable trans;
};

std::optional<Corpus> loadCorpus() {
    const fs::path root = test::corpusDataRoot();
    if (!fs::exists(root / "CWG2DATA")) return std::nullopt;
    const GameDataPaths paths{root / "CWG2DATA"};
    return Corpus{paths, loadTileInfo(paths.spreadDir() / "TILEINFO.TXT"),
                  loadTransFx(paths.spreadDir() / "TRANSFX.TXT")};
}

bool sameCell(const MapHex& a, const MapHex& b) {
    return a.tileId == b.tileId && a.list3 == b.list3 && a.u2 == b.u2 && a.roadCode == b.roadCode &&
           a.u12 == b.u12 && a.u13 == b.u13 && a.railCode == b.railCode && a.u15 == b.u15 && a.u17 == b.u17;
}

// The cell and its on-map neighbours, the seven 00499cb0 puts back.
std::vector<int> sevenCells(const ScenarioMap& map, int id) {
    std::vector<int> ids{id};
    for (const auto& [col, row] : hexNeighbors(id / 100, id % 100))
        if (inMapBounds(map, col, row)) ids.push_back(hexIdOf(col, row));
    return ids;
}

}  // namespace

// The load runs 00412950 on every cell, so the .MHX terrain word must already be its rebuild; the port
// keeps field 2 and rebuilds only edited cells. re/export/pontoon-evidence/terrain_word_rebuild.py
// is the same check in Python.
TEST_CASE("corpus: 00412950's terrain word is the authored .MHX field 2 on all 615462 hexes "
          "[RE 00412950 4129cc..412a5f]",
          "[corpus][stage333]") {
    const auto corpus = loadCorpus();
    if (!corpus) SKIP("game data not present");
    int hexes = 0, differ = 0;
    for (const auto& entry : listScenarios(corpus->paths).entries) {
        const ScenarioSet set = loadScenarioMap(corpus->paths, entry.manifestPath);
        for (MapHex hex : set.map.hexes) {
            const int authored = hex.u2;
            overlay::rebuildTerrainWord(hex, corpus->tiles);
            ++hexes;
            differ += hex.u2 != authored;
        }
    }
    CHECK(hexes == 615462);
    CHECK(differ == 0);
}

// Each river hex worked once on the authored map, then worked again (the reverse case) on the result.
// The refusals are the pins' survey counts (re/notes/engineering.md "River work": 952 with no TRANSFX
// row, 1836 with no pontoon tile under 004990e0); the retile refuses none of the other 11494, nor any of
// the 62 authored bridges. The probe agrees with the operation, and no neighbour changes.
TEST_CASE("corpus: building or dismantling a pontoon on every river hex of every scenario "
          "[RE 00410550, 00410760, 004995a0]",
          "[corpus][stage333]") {
    const auto corpus = loadCorpus();
    if (!corpus) SKIP("game data not present");
    const auto& [paths, tiles, trans] = *corpus;
    std::map<std::string, int> buckets;
    for (const auto& entry : listScenarios(paths).entries) {
        ScenarioSet set = loadScenarioMap(paths, entry.manifestPath);
        for (const MapHex& authored : std::vector<MapHex>(set.map.hexes)) {
            if (!(unsigned(authored.u2) & kRiverTerrFxBit)) continue;
            const int id = authored.hexId;
            const bool bridged = unsigned(authored.u2) & kPontoonTerrFxBit;
            MapHex probe = authored;
            std::string kind;
            if (!bridged && !trans.find(unsigned(authored.u2) | kPontoonTerrFxBit)) {
                kind = "build: no TRANSFX row";
            } else if (!bridged && (probe.u2 |= int(kPontoonTerrFxBit), !overlay::placePontoon(probe, tiles))) {
                kind = "build: no pontoon tile";
            } else {
                const bool probed = canWorkAt(set.map, tiles, trans, id);
                const std::vector<int> cells = sevenCells(set.map, id);
                std::vector<MapHex> before;
                for (int cell : cells) before.push_back(*hexAt(set.map, cell));
                const bool worked = workRiver(nullptr, set.map, tiles, trans, id);
                REQUIRE(probed == worked);
                for (size_t i = 1; i < cells.size(); ++i)  // the neighbours' terrain words rebuild to themselves
                    REQUIRE(sameCell(*hexAt(set.map, cells[i]), before[i]));
                if (!worked) {
                    REQUIRE(sameCell(*hexAt(set.map, id), authored));  // a refusal leaves the cells as they were
                    kind = bridged ? "dismantle: retile failed" : "build: retile failed";
                } else {
                    const bool reversed = workRiver(nullptr, set.map, tiles, trans, id);
                    const bool same = reversed && sameCell(*hexAt(set.map, id), authored);
                    kind = std::string(bridged ? "dismantled" : "built") +
                           (!reversed ? ", reverse refused" : same ? ", reverse restores the cell" : ", reverse differs");
                }
                for (size_t i = 0; i < cells.size(); ++i) *hexAt(set.map, cells[i]) = before[i];
            }
            ++buckets[kind];
        }
    }
    for (const auto& [kind, n] : buckets) UNSCOPED_INFO(kind << ": " << n);
    // The 20 that differ are McDowell's hexes 306, 1000, 1001 and 1006 in its five scenarios: the retile
    // puts back a different River row of the same class (786 -> 774, 783 -> 799, 799 -> 783, 798 -> 783),
    // the first in file order that its selector accepts, as with PR A's "variant" cells.
    CHECK(buckets == std::map<std::string, int>{{"build: no TRANSFX row", 952},
                                                {"build: no pontoon tile", 1836},
                                                {"built, reverse differs", 20},
                                                {"built, reverse restores the cell", 11474},
                                                {"dismantled, reverse restores the cell", 62}});
}

// The bridge rebuilds its six neighbours' words with 00412950, so a neighbour edited by the port's other
// works must already hold its rebuild: the Abatis and fort paths keep u2 by hand (abatis_strip.cpp).
TEST_CASE("corpus: after an Abatis build, an Abatis clear or a fort ruin, every changed cell's word is its "
          "00412950 rebuild [RE 00412950, 004102b0, 0040d150]",
          "[corpus][stage333]") {
    const auto corpus = loadCorpus();
    if (!corpus) SKIP("game data not present");
    std::map<EngineerWork, int> worked;
    int changed = 0;
    std::vector<std::string> differ;
    for (const auto& entry : listScenarios(corpus->paths).entries) {
        ScenarioSet set = loadScenarioMap(corpus->paths, entry.manifestPath);
        const ScenarioMap authored = set.map;
        BattleState st;
        std::map<EngineerWork, int> here;
        std::vector<int> done;
        for (const MapHex& cell : authored.hexes) {
            const EngineerWork kind = engineerWorkCase(cell);
            if (kind == EngineerWork::kBuildPontoon || kind == EngineerWork::kDismantlePontoon || here[kind] >= 8)
                continue;
            const bool apart = std::none_of(done.begin(), done.end(), [&](int id) {
                return std::abs(id / 100 - cell.hexId / 100) < 6 && std::abs(id % 100 - cell.hexId % 100) < 6;
            });
            if (!apart || !engineerWorkAt(st, set.map, corpus->tiles, corpus->trans, cell.hexId)) continue;
            ++here[kind];
            ++worked[kind];
            done.push_back(cell.hexId);
        }
        for (size_t i = 0; i < set.map.hexes.size(); ++i) {
            const MapHex& now = set.map.hexes[i];
            if (sameCell(now, authored.hexes[i])) continue;
            ++changed;
            MapHex rebuilt = now;
            overlay::rebuildTerrainWord(rebuilt, corpus->tiles);
            if (rebuilt.u2 != now.u2 && differ.size() < 20)
                differ.push_back(entry.manifestPath.stem().string() + " " + std::to_string(now.hexId) + " u2 " + std::to_string(now.u2) +
                                 " rebuild " + std::to_string(rebuilt.u2));
        }
    }
    for (const auto& line : differ) UNSCOPED_INFO(line);
    INFO("built " << worked[EngineerWork::kBuildAbatis] << ", cleared " << worked[EngineerWork::kClearAbatis]
                  << ", ruined " << worked[EngineerWork::kRuinFort] << ", cells changed " << changed);
    // Up to eight of each per scenario, at least six columns or rows apart.
    CHECK(worked[EngineerWork::kBuildAbatis] == 1704);
    CHECK(worked[EngineerWork::kClearAbatis] == 482);
    CHECK(worked[EngineerWork::kRuinFort] == 339);
    CHECK(differ.empty());
}
