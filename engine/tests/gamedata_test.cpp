#include <catch2/catch_test_macros.hpp>
#include <string>
#include <vector>

#include "gamedata/map.h"
#include "gamedata/scenario.h"

using namespace cwg2;

namespace {
std::vector<uint8_t> bytes(const std::string& s) { return {s.begin(), s.end()}; }
}  // namespace

TEST_CASE("parses an NSC manifest") {
    auto b = bytes(
        "scenario=2Fred1.scf\r\nmaplabel=2Fred1.mlb\r\nterrmod=2Fred1.tmd\r\n"
        "maphex=2Fred1.mhx\r\nmapdesc=2Fred1.mpf\r\nleader=2Fred1.ldr\r\n"
        "unitdata=2Fred1.udt\r\norg=2Fred1.org\r\n");
    ScenarioManifest m = parseScenarioManifest(b.data(), b.size(), "t.nsc");
    CHECK(m.scenario == "2Fred1.scf");
    CHECK(m.maphex == "2Fred1.mhx");
    CHECK(m.org == "2Fred1.org");
}

TEST_CASE("manifest with a missing entry throws naming the key") {
    auto b = bytes("scenario=x.scf\r\n");
    try {
        parseScenarioManifest(b.data(), b.size(), "t.nsc");
        FAIL("expected throw");
    } catch (const std::exception& e) {
        CHECK(std::string(e.what()).find("maplabel") != std::string::npos);
    }
}

TEST_CASE("parses SCF metadata: names, wrapped description, dates, sides") {
    auto b = bytes(
        "full_filename=Test Battle\r\ndescription=one \r\ndescription=two\r\n"
        "text=long one \r\ntext=long two\r\n"
        "first_player=0\r\nf_historical=1\r\nlevel=1\r\n"
        "fmonth=4\r\nfday=2\r\nfyear=2\r\nftime=10\r\n"
        "lmonth=4\r\nlday=2\r\nlyear=2\r\nltime=18\r\n"
        "VP=0,100,\r\nsupply=5000,4000,\r\nmorale=80,90,\r\n"
        "r_leader_name=Lee\r\nr_leader_gfx_id=38\r\n"
        "u_leader_name=Hooker\r\nu_leader_gfx_id=12\r\n");
    ScenarioInfo s = parseScenarioInfo(b.data(), b.size(), "t.scf");
    CHECK(s.fullName == "Test Battle");
    CHECK(s.shortDescription == "one two");
    CHECK(s.fullDescription == "long one long two");
    CHECK(s.firstPlayer == 0);
    CHECK(s.historical == 1);
    CHECK(s.firstTurn.month == 5);
    CHECK(s.firstTurn.day == 3);
    CHECK(s.firstTurn.year == 1863);
    CHECK(s.firstTurn.hour == 10);
    CHECK(s.lastTurn.hour == 18);
    CHECK(s.lastTurn.year == 1863);
    CHECK(s.vp == std::vector<int>{0, 100});
    CHECK(s.rebLeaderName == "Lee");
    CHECK(s.unionLeaderGfxId == 12);
}

TEST_CASE("parses MPF map metadata; xsize/ysize/description") {
    auto b = bytes("xsize=30\r\nysize=40\r\ndescription=SECOND FREDERICKSBURG\r\n");
    MapInfo m = parseMapInfo(b.data(), b.size(), "t.mpf");
    CHECK(m.xsize == 30);
    CHECK(m.ysize == 40);
    CHECK(m.description == "SECOND FREDERICKSBURG");
}

TEST_CASE("parses MHX hex rows: 21 canonical fields, comma sub-lists split") {
    // One real-shaped row (2FRED1.MHX row 0), fields at 0-based indices
    // 3/8/10/18 are comma sub-lists.
    std::string row =
        "0\t46\t1\t99999,99999,99999,99999,\t1001110\t1\t6\t2\t0,0,\t99999\t0,0,"
        "\t0\t0\t0\t0\t0\t99999\t0\t0,0,\t0\t0\t\r\n";
    std::vector<uint8_t> b(row.begin(), row.end());
    std::vector<MapHex> hexes = parseMapHexes(b.data(), b.size(), "t.mhx");
    REQUIRE(hexes.size() == 1);
    const MapHex& h = hexes[0];
    CHECK(h.hexId == 0);
    CHECK(h.tileId == 46);
    CHECK(h.u2 == 1);
    CHECK(h.list3 == std::vector<int>{99999, 99999, 99999, 99999});
    CHECK(h.u4 == 1001110);
    CHECK(h.raw.size() == 21);
}

TEST_CASE("MHX row with wrong field count throws naming the row") {
    std::string row = "0\t46\t1\r\n";
    std::vector<uint8_t> b(row.begin(), row.end());
    try {
        parseMapHexes(b.data(), b.size(), "short.mhx");
        FAIL("expected throw");
    } catch (const std::exception& e) {
        std::string msg = e.what();
        CHECK(msg.find("short.mhx") != std::string::npos);
        CHECK(msg.find("21") != std::string::npos);
    }
}

TEST_CASE("parses TMD terrain-modifier rows (5 canonical fields)") {
    std::string row = "0\t1\t1\t1\t2\t\r\n";
    std::vector<uint8_t> b(row.begin(), row.end());
    std::vector<TerrainMod> mods = parseTerrainMods(b.data(), b.size(), "t.tmd");
    REQUIRE(mods.size() == 1);
    CHECK(mods[0].raw == std::vector<int>{0, 1, 1, 1, 2});
}

TEST_CASE("parses MLB labels") {
    std::string rows = "1000\tStone House\t\r\n1001\tToll House\t\r\n";
    std::vector<uint8_t> b(rows.begin(), rows.end());
    std::vector<MapLabel> labels = parseMapLabels(b.data(), b.size(), "t.mlb");
    REQUIRE(labels.size() == 2);
    CHECK(labels[0].id == 1000);
    CHECK(labels[0].text == "Stone House");
}

TEST_CASE("MLB row with empty text (bare id, single trailing tab) parses with empty text") {
    // Corpus finding: when a label's text is empty, the row has only one tab
    // ("id\t\r\n"); the generic trailing-empty-field strip in parseTable then
    // collapses it to a single field. Seen in ~6.7k rows across 35 of 213
    // corpus MLB files.
    std::string rows = "1011\t\r\n1012\tCiticoCreek\t\r\n";
    std::vector<uint8_t> b(rows.begin(), rows.end());
    std::vector<MapLabel> labels = parseMapLabels(b.data(), b.size(), "t.mlb");
    REQUIRE(labels.size() == 2);
    CHECK(labels[0].id == 1011);
    CHECK(labels[0].text == "");
    CHECK(labels[1].id == 1012);
}
