// Stage 40 (docs/superpowers/plans/2026-12-04-stage40-army-carryover.md), lane A: the carried army and
// the next battle's reload (re/export/stage40-evidence/pins-reload.md).
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <utility>
#include <vector>

#include "gamedata/game_set.h"
#include "rules/campaign_army.h"

using namespace cwg2;

TEST_CASE("seedArmy takes battle 1's org and leader records in file order", "[stage40][army]") {
    Roster roster;
    roster.orgs.resize(2);
    roster.orgs[0].id = 1000;
    roster.orgs[1].id = 2000;
    roster.leaders.resize(1);
    roster.leaders[0].id = 5000;
    const CampaignArmy army = seedArmy(roster);
    CHECK(army.orgs == roster.orgs);
    CHECK(army.leaders == roster.leaders);
}

namespace {

using Pool = std::array<int, 4>;
constexpr Pool kEmptyPool{kNoneId, kNoneId, kNoneId, kNoneId};

OrgRecord org(int id, int leaderId, Pool pool = kEmptyPool, int type = 1001, int side = 0) {
    OrgRecord o;
    o.id = id;
    o.unitTypeId = type;
    o.side = side;
    o.leaderId = leaderId;
    o.u18 = leaderId;
    o.leaderPool = pool;
    return o;
}

LeaderRecord leader(int id, bool available = true) {
    LeaderRecord l;
    l.id = id;
    l.health = available ? 99 : 0;
    return l;
}

// An army of orgs and the leaders 5000..5000+n-1.
CampaignArmy armyOf(std::vector<OrgRecord> orgs, int leaders) {
    CampaignArmy a;
    a.orgs = std::move(orgs);
    for (int k = 0; k < leaders; ++k) a.leaders.push_back(leader(5000 + k));
    return a;
}

}  // namespace

TEST_CASE("mergeOrgs' update arm refreshes exactly 4ad802..4ad8d2's set", "[stage40][army][merge]") {
    for (const int side : {0, 1}) {
        OrgRecord camp = org(100, 5000);
        camp.side = side;
        camp.name = "Campaign";
        camp.weaponId = 101;
        camp.f6 = camp.f7 = camp.f8 = camp.f9 = camp.f10 = camp.f11 = 50;
        camp.men = camp.f14 = 500;
        camp.f21 = camp.f22 = camp.f23 = camp.f24 = 1;
        camp.corpsOrgId = camp.divisionOrgId = camp.brigadeOrgId = 100;
        camp.orgLevel = 2;
        OrgRecord file = camp;  // same id and type: the update arm
        file.name = "File";
        file.weaponId = 102;
        file.side = 1 - side;
        file.f6 = file.f7 = file.f8 = file.f9 = file.f10 = file.f11 = 60;
        file.men = file.f14 = 600;
        file.f21 = file.f22 = file.f23 = 2;
        file.f24 = 0;
        file.corpsOrgId = file.divisionOrgId = file.brigadeOrgId = 200;
        file.orgLevel = 3;
        CampaignArmy a = armyOf({camp}, 1);
        ReloadCounts c;
        mergeOrgs(a, {file}, /*playerSide=*/0, &c);
        CHECK(c.orgUpdate == 1);
        const OrgRecord& o = a.orgs.at(0);
        // Refreshed.
        CHECK(o.f6 == 60);
        CHECK(o.f7 == 60);
        CHECK(o.men == 600);
        CHECK(o.f14 == 600);
        CHECK(o.f21 == 2);
        CHECK(o.corpsOrgId == 200);
        CHECK(o.divisionOrgId == 200);
        CHECK(o.brigadeOrgId == 200);
        // f4 only on the side that is not g_CampaignSideFlag.
        CHECK(o.weaponId == (side == 0 ? 101 : 102));
        // Kept.
        CHECK(o.name == "Campaign");
        CHECK(o.side == side);
        CHECK(o.f8 == 50);
        CHECK(o.f9 == 50);
        CHECK(o.f10 == 50);
        CHECK(o.f11 == 50);
        CHECK(o.f22 == 1);
        CHECK(o.f23 == 1);
        CHECK(o.f24 == 1);
        CHECK(o.orgLevel == 2);
    }
}

TEST_CASE("mergeOrgs' replace and append arms copy the file's record", "[stage40][army][merge]") {
    CampaignArmy a = armyOf({org(100, 5000)}, 2);
    a.orgs[0].name = "Campaign";
    OrgRecord retyped = org(100, 5000, kEmptyPool, /*type=*/1002);
    retyped.name = "File";
    retyped.f8 = 77;
    OrgRecord added = org(300, 5001);
    added.name = "New";
    ReloadCounts c;
    mergeOrgs(a, {retyped, added}, 0, &c);
    CHECK(c.orgReplace == 1);
    CHECK(c.orgAppend == 1);
    REQUIRE(a.orgs.size() == 2);
    CHECK(a.orgs[0].name == "File");
    CHECK(a.orgs[0].unitTypeId == 1002);
    CHECK(a.orgs[0].f8 == 77);
    CHECK(a.orgs[1].name == "New");
    CHECK(a.orgs[1].id == 300);
}

TEST_CASE("mergeOrgs' update/replace commander relink (pins-reload §2.2)", "[stage40][army][merge]") {
    SECTION("a leader new to the campaign is installed, with f18") {
        CampaignArmy a = armyOf({org(100, 5000)}, 1);
        mergeOrgs(a, {org(100, 7777)}, 0);
        CHECK(a.orgs[0].leaderId == 7777);
        CHECK(a.orgs[0].u18 == 7777);
    }
    SECTION("an unavailable leader leaves the post vacant, f18 too") {
        CampaignArmy a = armyOf({org(100, 5000), org(200, 5001)}, 2);
        a.leaders[1].outOfAction = true;
        ReloadCounts c;
        mergeOrgs(a, {org(100, 5001)}, 0, &c);
        CHECK(c.cmdrUnavailable == 1);
        CHECK(a.orgs[0].leaderId == kNoneId);
        CHECK(a.orgs[0].u18 == kNoneId);
    }
    SECTION("health 0 is unavailable too (004adbf0)") {
        CampaignArmy a = armyOf({org(100, 5000)}, 2);
        a.leaders[1].health = 0;
        mergeOrgs(a, {org(100, 5001)}, 0);
        CHECK(a.orgs[0].leaderId == kNoneId);
    }
    SECTION("the campaign's own commander stays") {
        CampaignArmy a = armyOf({org(100, 5000)}, 1);
        ReloadCounts c;
        mergeOrgs(a, {org(100, 5000)}, 0, &c);
        CHECK(c.cmdrSelf == 1);
        CHECK(a.orgs[0].leaderId == 5000);
    }
    SECTION("a free leader is installed; f18 follows") {
        CampaignArmy a = armyOf({org(100, 5000)}, 2);
        ReloadCounts c;
        mergeOrgs(a, {org(100, 5001)}, 0, &c);
        CHECK(c.cmdrFree == 1);
        CHECK(a.orgs[0].leaderId == 5001);
        CHECK(a.orgs[0].u18 == 5001);
    }
    SECTION("a leader commanding another org: the update keeps the campaign's commander") {
        CampaignArmy a = armyOf({org(100, 5000), org(200, 5001)}, 2);
        ReloadCounts c;
        mergeOrgs(a, {org(100, 5001)}, 0, &c);
        CHECK(c.cmdrOtherKept == 1);
        CHECK(a.orgs[0].leaderId == 5000);
        CHECK(a.orgs[1].leaderId == 5001);
    }
    SECTION("an f18 hit counts as a command") {
        CampaignArmy a = armyOf({org(100, 5000), org(200, 5002)}, 3);
        a.orgs[1].u18 = 5001;
        mergeOrgs(a, {org(100, 5001)}, 0);
        CHECK(a.orgs[0].leaderId == 5000);
    }
    SECTION("a replace keeps the file's commander when the leader holds another org") {
        CampaignArmy a = armyOf({org(100, 5000), org(200, 5001)}, 2);
        mergeOrgs(a, {org(100, 5001, kEmptyPool, 1002)}, 0);
        CHECK(a.orgs[0].leaderId == 5001);  // the copied record's value
        CHECK(a.orgs[1].leaderId == 5001);
    }
    SECTION("DEVIATION (#192): a pool hit clears the leader from the holder's pool, then installs") {
        // Orgs 0..2; org 2 holds 5003 in its pool. The original would clear org 1 instead.
        CampaignArmy a = armyOf({org(100, 5000), org(200, 5001, {kNoneId, 5003, kNoneId, kNoneId}),
                                 org(300, 5002, {5004, 5003, kNoneId, kNoneId})},
                                5);
        a.orgs[1].leaderPool = {5003, kNoneId, kNoneId, kNoneId};  // org 1 is the first holder
        a.orgs[2].leaderPool = {5004, kNoneId, kNoneId, kNoneId};
        ReloadCounts c;
        mergeOrgs(a, {org(100, 5003)}, 0, &c);
        CHECK(c.cmdrPoolHit == 1);
        CHECK(a.orgs[0].leaderId == 5003);
        CHECK(a.orgs[0].u18 == 5003);
        CHECK(a.orgs[1].leaderPool == Pool{kNoneId, kNoneId, kNoneId, kNoneId});
        CHECK(a.orgs[1].leaderId == 5001);  // the holder keeps its commander
    }
    SECTION("DEVIATION (#192): the holder need not be org 1") {
        CampaignArmy a = armyOf({org(100, 5000), org(200, 5001), org(300, 5002, {5004, 5003, kNoneId, kNoneId})},
                                5);
        mergeOrgs(a, {org(100, 5003)}, 0);
        CHECK(a.orgs[0].leaderId == 5003);
        CHECK(a.orgs[2].leaderPool == Pool{5004, kNoneId, kNoneId, kNoneId});
        CHECK(a.orgs[1].leaderId == 5001);
        CHECK(a.orgs[1].u18 == 5001);
    }
    SECTION("a pool hit for org index 1 matches 004addd0's literal 1: nothing happens") {
        CampaignArmy a = armyOf({org(100, 5000, {5003, kNoneId, kNoneId, kNoneId}), org(200, 5001)}, 4);
        ReloadCounts c;
        mergeOrgs(a, {org(200, 5003)}, 0, &c);
        CHECK(c.cmdrSelf == 1);
        CHECK(a.orgs[1].leaderId == 5001);
        CHECK(a.orgs[0].leaderPool[0] == 5003);
    }
}

TEST_CASE("mergeOrgs' append arm takes a commander from his org (pins-reload §2.2)", "[stage40][army][merge]") {
    SECTION("a take vacates the old org") {
        CampaignArmy a = armyOf({org(100, 5000), org(200, 5001)}, 2);
        ReloadCounts c;
        mergeOrgs(a, {org(300, 5001)}, 0, &c);
        CHECK(c.appendTake == 1);
        REQUIRE(a.orgs.size() == 3);
        CHECK(a.orgs[2].leaderId == 5001);
        CHECK(a.orgs[2].u18 == 5001);
        CHECK(a.orgs[1].leaderId == kNoneId);
        CHECK(a.orgs[1].u18 == kNoneId);
    }
    SECTION("a free leader is installed") {
        CampaignArmy a = armyOf({org(100, 5000)}, 2);
        ReloadCounts c;
        mergeOrgs(a, {org(300, 5001)}, 0, &c);
        CHECK(c.appendFree == 1);
        CHECK(a.orgs[1].leaderId == 5001);
    }
    SECTION("an unavailable leader leaves the new org vacant") {
        CampaignArmy a = armyOf({org(100, 5000)}, 2);
        a.leaders[1].outOfAction = true;
        mergeOrgs(a, {org(300, 5001)}, 0);
        CHECK(a.orgs[1].leaderId == kNoneId);
        CHECK(a.orgs[1].u18 == kNoneId);
    }
    SECTION("DEVIATION (#192): a pool hit clears the holder's slot") {
        CampaignArmy a = armyOf({org(100, 5000), org(200, 5001), org(250, 5002, {5003, kNoneId, kNoneId, kNoneId})},
                                4);
        ReloadCounts c;
        mergeOrgs(a, {org(300, 5003)}, 0, &c);
        CHECK(c.appendPoolHit == 1);
        CHECK(a.orgs[3].leaderId == 5003);
        CHECK(a.orgs[2].leaderPool[0] == kNoneId);
    }
    SECTION("a later row sees the appended org: g_NumOrgs is raised after the relinks") {
        CampaignArmy a = armyOf({org(100, 5000)}, 2);
        mergeOrgs(a, {org(300, 5001), org(400, 5001)}, 0);
        REQUIRE(a.orgs.size() == 3);
        CHECK(a.orgs[1].leaderId == kNoneId);  // taken by the second append
        CHECK(a.orgs[2].leaderId == 5001);
    }
}

TEST_CASE("mergeOrgs' pool relink (pins-reload §2.3)", "[stage40][army][merge]") {
    SECTION("the update arm appends a new or unnamed leader to the campaign pool, in slot order") {
        CampaignArmy a = armyOf({org(100, 5000, {5001, kNoneId, kNoneId, kNoneId}), org(200, 5002)}, 4);
        // 7777 is new; 5003 is available and named nowhere; 5002 commands org 1; 5001 is already ours.
        ReloadCounts c;
        mergeOrgs(a, {org(100, 5000, {5002, 7777, 5003, 5001})}, 0, &c);
        CHECK(a.orgs[0].leaderPool == Pool{5001, 7777, 5003, kNoneId});
        CHECK(c.poolAdd == 2);
    }
    SECTION("an unavailable leader is not appended") {
        CampaignArmy a = armyOf({org(100, 5000)}, 2);
        a.leaders[1].health = 0;
        mergeOrgs(a, {org(100, 5000, {5001, kNoneId, kNoneId, kNoneId})}, 0);
        CHECK(a.orgs[0].leaderPool == kEmptyPool);
    }
    SECTION("a full pool drops the leader") {
        CampaignArmy a = armyOf({org(100, 5000, {1, 2, 3, 4})}, 1);
        ReloadCounts c;
        mergeOrgs(a, {org(100, 5000, {7777, kNoneId, kNoneId, kNoneId})}, 0, &c);
        CHECK(a.orgs[0].leaderPool == Pool{1, 2, 3, 4});
        CHECK(c.poolFull == 1);
    }
    SECTION("the append arm writes a passing leader a second time (the duplicate entry)") {
        CampaignArmy a = armyOf({org(100, 5000)}, 1);
        ReloadCounts c;
        mergeOrgs(a, {org(300, 7000, {7777, kNoneId, kNoneId, kNoneId})}, 0, &c);
        CHECK(a.orgs[1].leaderPool == Pool{7777, 7777, kNoneId, kNoneId});
        CHECK(c.poolDup == 1);
    }
}

TEST_CASE("mergeLeaders: first match; kept whole, minted replaced, new appended (pins-reload §3)",
          "[stage40][army][merge]") {
    CampaignArmy a = armyOf({}, 2);
    a.leaders[0].health = 40;  // carried state
    a.leaders[1].minted = true;
    a.leaders[1].name = "Minted";
    LeaderRecord file0 = leader(5000);
    LeaderRecord file1 = leader(5001);
    file1.name = "File";
    LeaderRecord added = leader(6000);
    added.name = "First";
    LeaderRecord repeated = leader(6000);
    repeated.name = "Second";
    ReloadCounts c;
    mergeLeaders(a, {file0, file1, added, repeated}, &c);
    CHECK(c.ldrKept == 2);  // 5000, and the repeated 6000 finds its own append
    CHECK(c.ldrReplaceMinted == 1);
    CHECK(c.ldrAppend == 1);
    REQUIRE(a.leaders.size() == 3);
    CHECK(a.leaders[0].health == 40);
    CHECK(a.leaders[1] == file1);
    CHECK(a.leaders[2].name == "First");
}
