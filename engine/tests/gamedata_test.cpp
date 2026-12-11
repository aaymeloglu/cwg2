#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <string>
#include <vector>

#include "gamedata/campaign.h"
#include "gamedata/map.h"
#include "gamedata/roster.h"
#include "gamedata/scenario.h"
#include "gamedata/spread.h"

using namespace cwg2;
using Catch::Matchers::ContainsSubstring;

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
    REQUIRE_THROWS_WITH(parseScenarioManifest(b.data(), b.size(), "t.nsc"),
                        ContainsSubstring("maplabel"));
}

TEST_CASE("parses SCF metadata: names, wrapped description, dates, sides") {
    auto b = bytes(
        "full_filename=Test Battle\r\ndescription=one \r\ndescription=two\r\n"
        "text=long one \r\ntext= long two \r\n"
        "first_player=0\r\nf_historical=1\r\nlevel=1\r\n"
        "fmonth=4\r\nfday=2\r\nfyear=2\r\nftime=10\r\n"
        "lmonth=4\r\nlday=2\r\nlyear=2\r\nltime=18\r\n"
        "VP=0,100,\r\nsupply=5000,4000,\r\nmorale=80,90,\r\n"
        "r_leader_name=Lee\r\nr_leader_gfx_id=38\r\n"
        "u_leader_name=Hooker\r\nu_leader_gfx_id=12\r\n");
    ScenarioInfo s = parseScenarioInfo(b.data(), b.size(), "t.scf");
    CHECK(s.fullName == "Test Battle");
    CHECK(s.shortDescription == "one two");
    CHECK(s.fullDescription == " long two ");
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
    auto b = bytes("xsize=30\r\nysize=40\r\ndescription=old\r\ndescription= SECOND FREDERICKSBURG \r\n");
    MapInfo m = parseMapInfo(b.data(), b.size(), "t.mpf");
    CHECK(m.xsize == 30);
    CHECK(m.ysize == 40);
    CHECK(m.description == " SECOND FREDERICKSBURG ");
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
    REQUIRE_THROWS_WITH(parseMapHexes(b.data(), b.size(), "short.mhx"),
                        ContainsSubstring("short.mhx") && ContainsSubstring("21"));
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

TEST_CASE("parses UDT unit rows: 35 canonical fields") {
    std::string row =
        "1000\t10077\t13th GA Reg\t2nd/Early's/Gordon's Bde\t1001\t106\t10636\t86\t99"
        "\t90\t63\t65\t923\t0\t8\t13\t000000\t0\t1\t0\t623\t623\t10076\t328504\t0\t1"
        "\t0\t0\t0\t0\t0\t0\t0\t0\t99999\t\r\n";
    std::vector<uint8_t> b(row.begin(), row.end());
    std::vector<UnitRecord> units = parseUnits(b.data(), b.size(), "t.udt");
    REQUIRE(units.size() == 1);
    const UnitRecord& u = units[0];
    CHECK(u.id == 1000);
    CHECK(u.orgNodeId == 10077);
    CHECK(u.name == "13th GA Reg");
    CHECK(u.commandStructure == "2nd/Early's/Gordon's Bde");
    CHECK(u.unitTypeId == 1001);
    CHECK(u.weaponId == 106);
    CHECK(u.leaderId == 10636);
    CHECK(u.u7 == 86);   // field 7 -- Task 13's strength-formula multiplicand
    CHECK(u.u8 == 99);   // field 8 -- ditto
    CHECK(u.hexId == 923);
    CHECK(u.arrivalTurn == 0);
    CHECK(u.movePoints == 13);
    CHECK(u.side == 0);
    CHECK(u.men == 623);
    CHECK(u.origMen == 623);
    // Stage 40 typed columns (pins-reload §11): 10, 11 and 14.
    CHECK(u.stat10 == 63);
    CHECK(u.stat11 == 65);
    CHECK(u.supply == 8);
    CHECK(u.raw.size() == 35);
}

TEST_CASE("UDT skips a leading blank line (present in some corpus files)") {
    std::string rows =
        "\r\n1000\t1\tA\tB\t1\t1\t1\t1\t1\t1\t1\t1\t1\t0\t1\t1\t0\t0\t1\t0\t10\t10\t1"
        "\t1\t0\t1\t0\t0\t0\t0\t0\t0\t0\t0\t9\t\r\n";
    std::vector<uint8_t> b(rows.begin(), rows.end());
    CHECK(parseUnits(b.data(), b.size(), "t.udt").size() == 1);
}

TEST_CASE("parses LDR leader rows: 19 canonical fields") {
    std::string row =
        "1121\tB.D. Bearpaw\tBearpaw's Division\t0\t1001\t1013\t75\t75\t75\t99\t99"
        "\t0\t10006\t0\t0\t0\t0\t0\t2\t\r\n";
    std::vector<uint8_t> b(row.begin(), row.end());
    std::vector<LeaderRecord> leaders = parseLeaders(b.data(), b.size(), "t.ldr");
    REQUIRE(leaders.size() == 1);
    const LeaderRecord& l = leaders[0];
    CHECK(l.id == 1121);
    CHECK(l.name == "B.D. Bearpaw");
    CHECK(l.unitName == "Bearpaw's Division");
    CHECK(l.branchId == 1001);
    CHECK(l.rankId == 1013);
    CHECK(l.commandId == 10006);
    CHECK(l.f9 == 99);
    CHECK(l.f13 == 0);
    CHECK_FALSE(l.woundedThisBattle);
    CHECK_FALSE(l.minted);
    CHECK(l.raw.size() == 19);
}

TEST_CASE("LDR f15 and f16 keep 0/1 and read any other value as 0 (00407040)", "[stage40]") {
    // f9 = 80, f13 = 7, f15 = 1, f16 = 1; then f15 = 2, f16 = -1.
    std::string rows =
        "1121\tA\tB\t0\t1001\t1013\t75\t75\t75\t80\t99\t0\t10006\t7\t0\t1\t1\t0\t2\t\r\n"
        "1122\tA\tB\t0\t1001\t1013\t75\t75\t75\t99\t99\t0\t10006\t0\t0\t2\t-1\t0\t2\t\r\n";
    std::vector<uint8_t> b(rows.begin(), rows.end());
    std::vector<LeaderRecord> leaders = parseLeaders(b.data(), b.size(), "t.ldr");
    REQUIRE(leaders.size() == 2);
    CHECK(leaders[0].f9 == 80);
    CHECK(leaders[0].f13 == 7);
    CHECK(leaders[0].woundedThisBattle);
    CHECK(leaders[0].minted);
    CHECK_FALSE(leaders[1].woundedThisBattle);
    CHECK_FALSE(leaders[1].minted);
}

TEST_CASE("parses ORG rows: 25 canonical fields with one sub-list") {
    std::string row =
        "1000\tPotomac Army\tbull1st Corps\t2001\t151\t1000\t80\t79\t90\t81\t64\t6"
        "\t0\t43\t43\t1000\t99999\t99999\t1000\t99999,99999,99999,99999,\t0\t0\t0\t0"
        "\t0\t\r\n";
    std::vector<uint8_t> b(row.begin(), row.end());
    std::vector<OrgRecord> orgs = parseOrgs(b.data(), b.size(), "t.org");
    REQUIRE(orgs.size() == 1);
    CHECK(orgs[0].id == 1000);
    CHECK(orgs[0].name == "Potomac Army");
    CHECK(orgs[0].unitTypeId == 2001);
    CHECK(orgs[0].weaponId == 151);
    CHECK(orgs[0].leaderId == 1000);
    // Real BULL1.ORG row (org id 1000, "Potomac Army"): Task 13 pin --
    // field 12 (side) == 0 (Confederate), field 15 (corpsOrgId) == 1000
    // (self-inclusive, this IS the corps), field 20 (orgLevel) == 0 (Corps).
    CHECK(orgs[0].side == 0);
    CHECK(orgs[0].corpsOrgId == 1000);
    CHECK(orgs[0].orgLevel == 0);
    CHECK(orgs[0].leaderPool == std::array<int, 4>{99999, 99999, 99999, 99999});
    // Stage 40 typed fields (pins-reload §11).
    CHECK(orgs[0].f6 == 80);
    CHECK(orgs[0].f7 == 79);
    CHECK(orgs[0].f8 == 90);
    CHECK(orgs[0].f9 == 81);
    CHECK(orgs[0].f10 == 64);
    CHECK(orgs[0].f11 == 6);
    CHECK(orgs[0].men == 43);
    CHECK(orgs[0].f14 == 43);
    CHECK(orgs[0].f21 == 0);
    CHECK(orgs[0].f22 == 0);
    CHECK(orgs[0].f23 == 0);
    CHECK(orgs[0].f24 == 0);
    CHECK(orgs[0].raw.size() == 25);
}

TEST_CASE("ORG f23 and f24 store 0 outside their ranges (00406580 cases 0x17, 0x18)", "[stage40]") {
    const auto org = [](const std::string& f21to24) {
        const std::string row = "1000\tA\tB\t2001\t151\t1000\t80\t79\t90\t81\t64\t6\t0\t43\t43\t1000"
                                "\t99999\t99999\t1000\t99999,99999,99999,99999\t0\t" + f21to24 + "\t\r\n";
        std::vector<uint8_t> b(row.begin(), row.end());
        return parseOrgs(b.data(), b.size(), "t.org").at(0);
    };
    const OrgRecord kept = org("55\t1866668334\t40\t1");
    CHECK(kept.f21 == 55);
    CHECK(kept.f22 == 1866668334);
    CHECK(kept.f23 == 40);
    CHECK(kept.f24 == 1);
    const OrgRecord cleared = org("0\t0\t41\t2");
    CHECK(cleared.f23 == 0);
    CHECK(cleared.f24 == 0);
    CHECK(org("0\t0\t-1\t-1").f23 == 0);
}

TEST_CASE("ORG pool slots read loader_GetSubField's rule (00475560)", "[stage40]") {
    const auto pool = [](const std::string& f19) {
        const std::string row = "1000\tA\tB\t2001\t151\t1000\t80\t79\t90\t81\t64\t6\t0\t43\t43\t1000"
                                "\t99999\t99999\t1000\t" + f19 + "\t0\t0\t0\t0\t0\t\r\n";
        std::vector<uint8_t> b(row.begin(), row.end());
        return parseOrgs(b.data(), b.size(), "t.org").at(0).leaderPool;
    };
    // A short list: the missing parts read 0, not 99999.
    CHECK(pool("20008,99999") == std::array<int, 4>{20008, 99999, 0, 0});
    // A long list keeps its first four.
    CHECK(pool("1,2,3,4,5") == std::array<int, 4>{1, 2, 3, 4});
    // Only digits and '-' survive in a part, then atoi.
    CHECK(pool("x12y,-7z,,9 9") == std::array<int, 4>{12, -7, 0, 99});
}

TEST_CASE("ORG leader-pool sub-list may be wrapped in a literal quote pair") {
    // Real row from 2VICKS1.ORG: field 19 is '"20008,99999,99999,99999,"' —
    // the whole comma sub-list wrapped in a literal leading/trailing '"'.
    // Measured across the corpus: 149,921 of 234,923 ORG rows (117 of 215
    // files) show this, always both-or-neither (never a partial quote).
    std::string row =
        "20004\t11th LA Reg \tx/1st/Russell's Bde\t1001\t105\t20007\t85\t80\t90"
        "\t74\t54\t8\t0\t243\t243\t20001\t20002\t20003\t20007"
        "\t\"20008,99999,99999,99999,\"\t3\t0\t1866668334\t0\t0\r\n";
    std::vector<uint8_t> b(row.begin(), row.end());
    std::vector<OrgRecord> orgs = parseOrgs(b.data(), b.size(), "t.org");
    REQUIRE(orgs.size() == 1);
    CHECK(orgs[0].leaderPool == std::array<int, 4>{20008, 99999, 99999, 99999});
}

TEST_CASE("parses CMP campaign metadata") {
    std::string s =
        "campaign=62_East.cmp\r\nr_leader_name=Robert E Lee\r\nu_leader_name=George "
        "McClellan\r\nr_leader_gfx_id=38\r\nu_leader_gfx_id=37\t\r\nfullname=1862 "
        "Eastern Campaign\r\ndatabase=62_EAST.BTL\r\nportrait=62_EAST.MRT\r\n"
        "description=d1 \r\ndescription=d2\r\ntext=t\r\ntext= final.ftd \r\nEnd_battle_text=e\r\n";
    std::vector<uint8_t> b(s.begin(), s.end());
    CampaignInfo c = parseCampaignInfo(b.data(), b.size(), "t.cmp");
    CHECK(c.fullName == "1862 Eastern Campaign");
    CHECK(c.database == "62_EAST.BTL");
    CHECK(c.portrait == "62_EAST.MRT");
    CHECK(c.rebLeaderName == "Robert E Lee");
    CHECK(c.description == "d1 d2");
    CHECK(c.text == " final.ftd ");
}

TEST_CASE("parses BTL branching table with validated header") {
    std::string s =
        "Current Battle\tConfed Major\tCM text\tConfed Minor\tCm text\tDraw\tDraw "
        "text\tUnion Minor\tUm text\tUnion Major\tUM text\r\n"
        "#Battle1\t\t\t\t\t\t\t\t\t\t\r\n"
        "KernH\tMcDl1\t99999\tMcDl2\t99999\tMcDl3\t99999\tMcDl4H\t99999\tMcDl5\t99999\r\n";
    std::vector<uint8_t> b(s.begin(), s.end());
    BattleTable t = parseBattleTable(b.data(), b.size(), "t.btl");
    REQUIRE(t.rows.size() == 1);  // comment rows (#...) skipped
    CHECK(t.rows[0].current == "KernH");
    CHECK(t.rows[0].outcome[0].next == "McDl1");   // Confed Major
    CHECK(t.rows[0].outcome[2].next == "McDl3");   // Draw
    CHECK(t.rows[0].outcome[4].next == "McDl5");   // Union Major
}

TEST_CASE("BTL with wrong header is rejected") {
    std::string s = "Wrong\theader\r\n";
    std::vector<uint8_t> b(s.begin(), s.end());
    REQUIRE_THROWS_WITH(parseBattleTable(b.data(), b.size(), "bad.btl"),
                        ContainsSubstring("header"));
}

TEST_CASE("parses a SPREAD table: header-keyed column access") {
    std::string s =
        "Branch ID\tName\tsuffix 1\r\n1001\tInfantry\tCorps\r\n1002\tCavalry\tCorps\r\n";
    std::vector<uint8_t> b(s.begin(), s.end());
    SpreadTable t = parseSpreadTable(b.data(), b.size(), "BRANCH.TXT");
    CHECK(t.header == std::vector<std::string>{"Branch ID", "Name", "suffix 1"});
    REQUIRE(t.rows.size() == 2);
    CHECK(t.cell(0, "Name") == "Infantry");
    CHECK(t.cellInt(1, "Branch ID") == 1002);
    REQUIRE_THROWS_WITH(t.cell(0, "Nope"), ContainsSubstring("Nope"));
}
