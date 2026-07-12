// Corpus test for the battle-rendering game-data layer (Stage 5). Same
// CWG2_DATA/SKIP convention as corpus_gamedata_test.cpp; later Stage 5 tasks
// append their own corpus cases to this file.
#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <filesystem>
#include <set>

#include "battle/tile_set.h"
#include "gamedata/game_set.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/tileinfo.h"
#include "rules/battle_state.h"

namespace fs = std::filesystem;
using namespace cwg2;

namespace {

fs::path dataRoot() {
    if (const char* env = std::getenv("CWG2_DATA")) return fs::path(env);
    return fs::path(CWG2_REPO_ROOT) / "iso";
}

}  // namespace

TEST_CASE("corpus: TILEINFO loads with the documented shape", "[corpus]") {
    const fs::path root = dataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const TileInfoTable t = loadTileInfo(paths.spreadDir() / "TILEINFO.TXT");
    std::set<int> ids;
    for (auto& r : t.rows) ids.insert(r.id);
    REQUIRE(ids.size() == 1311);             // docs/formats/tileinfo.md corpus count
    auto check = [&](int id, int page, int x, int y) {
        int row = t.rowForId(id);
        REQUIRE(row >= 0);
        REQUIRE(t.rows[row].page == page);
        REQUIRE(t.rows[row].cellX == x);
        REQUIRE(t.rows[row].cellY == y);
    };
    check(440, 6, 0, 0);
    check(472, 6, 4, 0);
    check(880, 12, 1, 0);
    check(1160, 16, 0, 0);
    // the embedded stray header loads as the sole id-479 record, degenerate 0/0/0
    int r479 = t.rowForId(479);
    REQUIRE(r479 >= 0);
    REQUIRE(t.rows[r479].page == 0);
}

TEST_CASE("corpus: TileSet resolves the pixel-verified tileinfo.md rows to real sprites", "[corpus]") {
    const fs::path root = dataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const TileInfoTable tileInfo = loadTileInfo(paths.spreadDir() / "TILEINFO.TXT");
    TileSet tiles = TileSet::load(paths, tileInfo, /*night=*/false);

    // docs/formats/tileinfo.md "Pixel verification": these four rows were
    // eyeballed as complete, coherent sprites at exactly this rect.
    for (int id : {440, 472, 880, 1160}) {
        INFO("tile id " + std::to_string(id));
        auto cell = tiles.cellForTileId(id);
        REQUIRE(cell.has_value());
        REQUIRE(cell->w == 70);
        REQUIRE(cell->h == 60);
        REQUIRE(cell->sheet != nullptr);

        const auto first = cell->sheet->pixels[cell->srcY * cell->sheet->width + cell->srcX];
        bool allSame = true;
        for (int y = 0; y < cell->h && allSame; ++y) {
            for (int x = 0; x < cell->w; ++x) {
                if (cell->sheet->pixels[(cell->srcY + y) * cell->sheet->width + (cell->srcX + x)] != first) {
                    allSame = false;
                    break;
                }
            }
        }
        REQUIRE_FALSE(allSame);  // a real sprite, not a blank/degenerate cell
    }
}

TEST_CASE("corpus: every scenario full-loads with roster, placement, and tiles", "[corpus]") {
    const fs::path root = dataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const auto list = listScenarios(paths);
    REQUIRE(list.entries.size() == 213);
    REQUIRE(list.problems.empty());

    // Tile-id resolution is a corpus fact, not a load-time guarantee: loadScenarioSet
    // deliberately does NOT throw on an unresolved tileId/list3 (that's a render-time
    // skip, Task 7), so this test proves the fact directly against every hex in every
    // scenario, loaded once here (shared across all scenarios — SPREAD/TILEINFO.TXT is
    // not per-scenario data).
    const TileInfoTable tileInfo = loadTileInfo(paths.spreadDir() / "TILEINFO.TXT");
    static constexpr int kNoOverlay = 99999;

    size_t loadFailures = 0;
    size_t hexOutOfBounds = 0;
    size_t unresolvedTileId = 0, unresolvedOverlayId = 0;
    for (const auto& e : list.entries) {
        INFO(e.manifestPath.string());
        try {
            const ScenarioSet set = loadScenarioSet(paths, e.manifestPath);
            for (const auto& u : set.roster.units) {
                if (u.hexId == 99999 || u.arrivalTurn != 0) continue;  // not at-start
                const int col = u.hexId / 100;
                const int row = u.hexId % 100;
                if (col < 0 || col >= set.map.info.xsize || row < 0 || row >= set.map.info.ysize) {
                    INFO("unit " + std::to_string(u.id) + " hexId " + std::to_string(u.hexId));
                    ++hexOutOfBounds;
                }
            }
            for (const auto& h : set.map.hexes) {
                if (tileInfo.rowForId(h.tileId) < 0) ++unresolvedTileId;
                for (int overlayId : h.list3)
                    if (overlayId != kNoOverlay && tileInfo.rowForId(overlayId) < 0)
                        ++unresolvedOverlayId;
            }
        } catch (const std::exception& ex) {
            INFO(ex.what());
            ++loadFailures;
        }
    }
    CHECK(loadFailures == 0);
    CHECK(hexOutOfBounds == 0);
    CHECK(unresolvedTileId == 0);
    CHECK(unresolvedOverlayId == 0);
}

TEST_CASE("corpus: buildBattleState over every scenario -- no throw, counts, stat ranges (Stage 6 Task 5)",
         "[corpus]") {
    const fs::path root = dataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const auto list = listScenarios(paths);
    REQUIRE(list.entries.size() == 213);
    REQUIRE(list.problems.empty());

    static constexpr int kOffBoard = 99999;
    // udt.md's corpus-wide col 7-11 ranges are individually tighter (e.g.
    // col 9 is 4-99, col 10 is 50-88), but those figures come from a Stage 3
    // statistical pass, not a guaranteed per-scenario bound; this test uses
    // the plan's own "[0,100]-ish" blanket bound (Read_Arm.wri: these are
    // percentage-shaped stats) rather than assert a tighter figure udt.md
    // itself doesn't claim is exhaustive.
    static constexpr int kStatLo = 0, kStatHi = 100;

    size_t buildFailures = 0, countMismatches = 0, statOutOfRange = 0, supplyPoolMismatches = 0;
    for (const auto& e : list.entries) {
        INFO(e.manifestPath.string());
        try {
            const ScenarioSet set = loadScenarioSet(paths, e.manifestPath);
            const BattleState st = buildBattleState(set);

            size_t expectedPlaced = 0;
            for (const auto& u : set.roster.units)
                if (u.hexId != kOffBoard && u.arrivalTurn == 0) ++expectedPlaced;
            if (st.units.size() != expectedPlaced) ++countMismatches;

            for (const auto& u : st.units) {
                if (u.stat7 < kStatLo || u.stat7 > kStatHi || u.stat8 < kStatLo || u.stat8 > kStatHi ||
                    u.stat9 < kStatLo || u.stat9 > kStatHi || u.stat10 < kStatLo || u.stat10 > kStatHi ||
                    u.stat11 < kStatLo || u.stat11 > kStatHi) {
                    INFO("unit rosterIndex " + std::to_string(u.rosterIndex));
                    ++statOutOfRange;
                }
            }
            // supplyPool: RESOLVED (Stage 6 dyntrace 2026-07-12, orders.md
            // §9/battle_state.h's own citations) -- buildBattleState wires
            // this straight from the sibling `.SCF`'s own `supply=
            // [Confed,Union]` key (scf.md's already-parsed
            // `ScenarioInfo::supply`), so every scenario's pool must match
            // its own file's value exactly, corpus-wide.
            if (set.info.supply.size() >= 2) {
                if (st.supplyPool[0] != set.info.supply[0] || st.supplyPool[1] != set.info.supply[1])
                    ++supplyPoolMismatches;
            }
        } catch (const std::exception& ex) {
            INFO(ex.what());
            ++buildFailures;
        }
    }
    CHECK(buildFailures == 0);
    CHECK(countMismatches == 0);
    CHECK(statOutOfRange == 0);
    CHECK(supplyPoolMismatches == 0);
}

TEST_CASE("corpus: BULL1's supplyPool matches its own .SCF supply key exactly (10000/40000)",
         "[corpus]") {
    const fs::path root = dataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const ScenarioSet set = loadScenarioSet(paths, paths.scenarioDir() / "BULL1.NSC");
    const BattleState st = buildBattleState(set);
    // Stage 6 dyntrace 2026-07-12: a pristine-turn-1 read of
    // g_SupplyPoolConfederate/g_SupplyPoolUnion against real BULL1 gave
    // exactly these two values -- the explicit regression pin for the
    // corpus-wide loop above.
    CHECK(st.supplyPool == std::array<int, 2>{10000, 40000});
}
