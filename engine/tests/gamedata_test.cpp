#include <catch2/catch_test_macros.hpp>
#include <string>
#include <vector>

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
