// Corpus test for the battle-rendering game-data layer (Stage 5). Same
// CWG2_DATA/SKIP convention as corpus_gamedata_test.cpp; later Stage 5 tasks
// append their own corpus cases to this file.
#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <filesystem>
#include <set>

#include "gamedata/gamedata_paths.h"
#include "gamedata/tileinfo.h"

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
