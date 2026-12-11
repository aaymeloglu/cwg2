// Stage 40 (docs/superpowers/plans/2026-12-04-stage40-army-carryover.md), lane A: the carried army and
// the next battle's reload (re/export/stage40-evidence/pins-reload.md).
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "corpus_util.h"
#include "spread_fixture_text.h"

#include "gamedata/game_set.h"
#include "rules/campaign_army.h"
#include "rules/combat_basics.h"
#include "rules/leader_replacement.h"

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
        // Org 1 is the first holder, so here the original's literal-1 clear lands on the same org; the next
        // section is the one where they differ.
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
    SECTION("a pool hit appending org index 1 (a one-org army) matches 4ada8c: nothing taken or installed") {
        CampaignArmy a = armyOf({org(100, 5000, {5003, kNoneId, kNoneId, kNoneId})}, 4);
        OrgRecord n = org(300, 5003);
        n.u18 = 5002;
        ReloadCounts c;
        mergeOrgs(a, {n}, 0, &c);
        CHECK(c.cmdrSelf == 1);
        CHECK(c.appendPoolHit == 0);
        REQUIRE(a.orgs.size() == 2);
        CHECK(a.orgs[1].leaderId == 5003);  // the file's +0x64 and +0xa8, as copied
        CHECK(a.orgs[1].u18 == 5002);
        CHECK(a.orgs[0].leaderPool[0] == 5003);  // no clear, #192 or otherwise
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

namespace {

// Records each roll's bounds and answers from a script (lo when the script runs out).
class ScriptRng final : public Rng {
public:
    explicit ScriptRng(std::vector<int> answers = {}) : answers_(std::move(answers)) {}
    int roll(int lo, int hi) override {
        calls.push_back({lo, hi});
        return next_ < answers_.size() ? answers_[next_++] : lo;
    }
    std::vector<std::pair<int, int>> calls;

private:
    std::vector<int> answers_;
    size_t next_ = 0;
};

// Weapon rows 0..3: row 0 and 1 of type 1001, row 2 of 1002, row 3 of 1001 (supply 6).
std::vector<CompactWeapon> weaponRows() {
    return {{101, 0, 1001, 8}, {102, 0, 1001, 8}, {201, 0, 1002, 8}, {103, 0, 1001, 6}};
}

// Brigade 100 (level 2, side `side`) with `n` regiments 101.. (level 3, f17 = 100).
CampaignArmy brigadeOf(int n, int side = 0) {
    CampaignArmy a;
    OrgRecord b = org(100, 5000, kEmptyPool, 1001, side);
    b.orgLevel = 2;
    b.brigadeOrgId = 100;
    b.weaponId = 102;  // row 1
    b.f6 = 70;
    b.f7 = 60;
    b.f8 = 90;
    b.f9 = 50;
    b.f10 = 40;
    b.f11 = 8;
    b.men = 1000;
    b.f14 = 900;
    a.orgs.push_back(b);
    for (int k = 0; k < n; ++k) {
        OrgRecord r = org(101 + k, 5001 + k, kEmptyPool, 1001, side);
        r.orgLevel = 3;
        r.brigadeOrgId = 100;
        r.f8 = 33;
        a.orgs.push_back(r);
    }
    return a;
}

}  // namespace

TEST_CASE("compactWeapons keeps WEAPON.TXT's rows with atoi 1..9999, in file order (00406960)",
          "[stage40][army][regen]") {
    SpreadTable t;
    t.header = {"ID", "Side", "UnitType", "Weapon Name", "Nickname", "Power", "HandtoHand", "Morale effect",
                "Full Supply"};
    t.rows = {{"Confederate Infantry", "", "", "", "", "", "", "", ""},
              {"101", "0", "1001", "a", "a", "1", "1", "1", "8"},
              {";", ";", ";", "b", "b", "1", "1", "1", "8"},
              {"550", "1", "2002", "c", "c", "1", "1", "1", "6"},
              {"10000", "1", "2002", "d", "d", "1", "1", "1", "6"}};
    const std::vector<CompactWeapon> w = compactWeapons(t);
    REQUIRE(w.size() == 2);
    CHECK(w[0].id == 101);
    CHECK(w[0].unitTypeId == 1001);
    CHECK(w[0].fullSupply == 8);
    CHECK(w[1].id == 550);
    CHECK(w[1].side == 1);
    CHECK(w[1].unitTypeId == 2002);
    CHECK(w[1].fullSupply == 6);
}

TEST_CASE("resolveOrgWeapons joins f4 by first match", "[stage40][army][regen]") {
    CampaignArmy a = brigadeOf(0);
    a.orgs.push_back(org(300, 5000));
    a.orgs.back().weaponId = 999;
    const std::vector<CompactWeapon> w = {{101, 0, 1001, 8}, {102, 0, 1001, 8}, {102, 0, 1002, 8}};
    CHECK(resolveOrgWeapons(a, w) == std::vector<int>{1, -1});
}

TEST_CASE("regeneration's one-regiment brigade is a straight copy with f8 := 99 and no draws (4ace6e)",
          "[stage40][army][regen]") {
    CampaignArmy a = brigadeOf(1);
    a.orgs[1].unitTypeId = 1002;
    const auto weapons = weaponRows();
    std::vector<int> orgWeapons = resolveOrgWeapons(a, weapons);
    CrtRng rng(1);
    const std::vector<int> regs = regenerateRegiments(a, weapons, orgWeapons, rng);
    CHECK(regs == std::vector<int>{1});
    CHECK(rng.draws() == 0);
    const OrgRecord& b = a.orgs[0];
    const OrgRecord& r = a.orgs[1];
    CHECK(r.f8 == 99);
    CHECK(r.f6 == b.f6);
    CHECK(r.f7 == b.f7);
    CHECK(r.f9 == b.f9);
    CHECK(r.f10 == b.f10);
    CHECK(r.f11 == b.f11);
    CHECK(r.men == b.men);
    CHECK(r.f14 == b.f14);
    CHECK(r.unitTypeId == b.unitTypeId);
    CHECK(r.weaponId == b.weaponId);
    CHECK(orgWeapons[1] == orgWeapons[0]);
    CHECK(r.leaderId == 5001);  // not copied
}

TEST_CASE("regeneration draws f6, f7, f9, f10, weapon, men per regiment; the last draws no men (004acd40)",
          "[stage40][army][regen]") {
    for (const int side : {0, 1}) {
        CampaignArmy a = brigadeOf(3, side);
        const auto weapons = weaponRows();
        std::vector<int> orgWeapons = resolveOrgWeapons(a, weapons);
        ScriptRng rng;  // answers lo: every symmetric draw lands at base - spread, every signed one at +0
        ReloadCounts c;
        const std::vector<int> regs = regenerateRegiments(a, weapons, orgWeapons, rng, &c);
        CHECK(regs == std::vector<int>{1, 2, 3});
        CHECK(c.draws == 17);
        REQUIRE(rng.calls.size() == 17);  // 6n - 1
        const int s6 = side == 0 ? 10 : 5, s9 = side == 0 ? 4 : 2, sw = side == 0 ? 2 : 1;
        const int share = 333, m = side == 0 ? 167 : 83;  // round(1000 / 3), round(1000 / 3 * 0.5|0.25)
        using P = std::pair<int, int>;
        // Regiment 0: every draw symmetric.
        CHECK(rng.calls[0] == P{70 - s6, 70 + s6});
        CHECK(rng.calls[1] == P{60 - s6, 60 + s6});
        CHECK(rng.calls[2] == P{50 - s9, 50 + s9});
        CHECK(rng.calls[3] == P{40 - s9, 40 + s9});
        CHECK(rng.calls[4] == P{1 - sw, 1 + sw});
        CHECK(rng.calls[5] == P{share - m, share + m});
        // Regiment 1: running sums exist, so the stat and men draws are rand() % spread; the weapon
        // draw stays symmetric.
        CHECK(rng.calls[6] == P{0, s6 - 1});
        CHECK(rng.calls[7] == P{0, s6 - 1});
        CHECK(rng.calls[8] == P{0, s9 - 1});
        CHECK(rng.calls[9] == P{0, s9 - 1});
        CHECK(rng.calls[10] == P{1 - sw, 1 + sw});
        CHECK(rng.calls[11] == P{0, m - 1});
        // Regiment 2 (last): no men draw.
        CHECK(rng.calls[16] == P{1 - sw, 1 + sw});
        // Regiment 0 sits at base - spread; the running mean is then below the base, so regiment 1
        // goes up (+0 here) to the base.
        CHECK(a.orgs[1].f6 == 70 - s6);
        CHECK(a.orgs[2].f6 == 70);
        CHECK(a.orgs[1].men == share - m);
        CHECK(a.orgs[2].men == share);
        CHECK(a.orgs[3].men == 1000 - (share - m) - share);  // the remainder
        CHECK(a.orgs[1].f14 == roundHalfAway(900.0 / 1000 * (share - m)));
        // f8 is not written for n >= 2; the type is the brigade's.
        CHECK(a.orgs[1].f8 == 33);
        CHECK(a.orgs[1].unitTypeId == 1001);
    }
}

TEST_CASE("regeneration's sums take values before the clamp, and the sign follows the running mean",
          "[stage40][army][regen]") {
    CampaignArmy a = brigadeOf(2);
    a.orgs[0].f6 = 95;
    const auto weapons = weaponRows();
    std::vector<int> orgWeapons = resolveOrgWeapons(a, weapons);
    // Regiment 0's f6 draws 105 (clamped to 99, summed as 105): the mean is above 95, so regiment 1
    // goes down by its draw (3).
    ScriptRng rng({105, 60, 50, 40, 1, 500, 3});
    regenerateRegiments(a, weapons, orgWeapons, rng);
    CHECK(a.orgs[1].f6 == 99);
    CHECK(a.orgs[2].f6 == 92);
    // At base 100 only the pre-clamp sum (105, not 99) is above the base: regiment 1 goes down.
    CampaignArmy high = brigadeOf(2);
    high.orgs[0].f6 = 100;
    std::vector<int> highWeapons = resolveOrgWeapons(high, weapons);
    ScriptRng highRng({105, 60, 50, 40, 1, 500, 3});
    regenerateRegiments(high, weapons, highWeapons, highRng);
    CHECK(high.orgs[1].f6 == 99);
    CHECK(high.orgs[2].f6 == 97);
}

TEST_CASE("regeneration keeps a drawn weapon row only inside the table and of the brigade's type",
          "[stage40][army][regen]") {
    const auto weapons = weaponRows();
    const auto weaponAfter = [&](int drawn) {
        CampaignArmy a = brigadeOf(2);
        std::vector<int> orgWeapons = resolveOrgWeapons(a, weapons);
        ScriptRng rng({70, 60, 50, 40, drawn});
        regenerateRegiments(a, weapons, orgWeapons, rng);
        return std::pair{orgWeapons[1], a.orgs[1].weaponId};
    };
    CHECK(weaponAfter(3) == std::pair{3, 103});  // type 1001: taken
    CHECK(weaponAfter(2) == std::pair{1, 102});  // type 1002: the brigade's
    CHECK(weaponAfter(0) == std::pair{1, 102});  // row 0 is never taken
    CHECK(weaponAfter(4) == std::pair{1, 102});  // past the table
    // f11 is capped at the regiment's own row's Full Supply.
    CampaignArmy a = brigadeOf(2);
    std::vector<int> orgWeapons = resolveOrgWeapons(a, weapons);
    ScriptRng rng({70, 60, 50, 40, 3});
    regenerateRegiments(a, weapons, orgWeapons, rng);
    CHECK(a.orgs[1].f11 == 6);
    CHECK(a.orgs[2].f11 == 8);
}

TEST_CASE("regeneration walks brigades in table order and leaves childless ones alone", "[stage40][army][regen]") {
    CampaignArmy a = brigadeOf(2);
    OrgRecord lone = org(400, 5009);
    lone.orgLevel = 2;
    a.orgs.push_back(lone);
    const auto weapons = weaponRows();
    std::vector<int> orgWeapons = resolveOrgWeapons(a, weapons);
    CrtRng rng(7);
    ReloadCounts c;
    CHECK(regenerateRegiments(a, weapons, orgWeapons, rng, &c) == std::vector<int>{1, 2});
    CHECK(c.brigades == 2);
    CHECK(c.brigN0 == 1);
    CHECK(c.brigN2plus == 1);
    CHECK(rng.draws() == 11);
}

TEST_CASE("copyOrgToUnits gives each unit its org's weapon, leader, f6/f7, f9/f10 and Full Supply (004ad3b0)",
          "[stage40][army][regen]") {
    CampaignArmy a = brigadeOf(1);
    a.orgs[1].weaponId = 103;
    a.orgs[1].leaderId = 5555;
    a.orgs[1].f6 = 11;
    a.orgs[1].f7 = 12;
    a.orgs[1].f9 = 13;
    a.orgs[1].f10 = 14;
    const auto weapons = weaponRows();
    std::vector<int> orgWeapons = resolveOrgWeapons(a, weapons);
    UnitRecord u;
    u.orgNodeId = 101;
    u.men = 321;
    u.formation = 1;
    u.supply = 2;
    std::vector<UnitRecord> units{u};
    ReloadCounts c;
    copyOrgToUnits(a, orgWeapons, units, weapons, &c);
    CHECK(units[0].weaponId == 103);
    CHECK(units[0].leaderId == 5555);
    CHECK(units[0].u7 == 11);
    CHECK(units[0].u8 == 12);
    CHECK(units[0].stat10 == 13);
    CHECK(units[0].stat11 == 14);
    CHECK(units[0].supply == 6);
    CHECK(units[0].men == 321);  // men, formation and position stay .UDT's
    CHECK(units[0].formation == 1);
    CHECK(c.unitsOnLevel3 == 1);
}

TEST_CASE("copyOrgToUnits: a unit whose org id resolves nowhere copies org 0 (unit +0x08 stays 0)",
          "[stage40][army][regen]") {
    CampaignArmy a = brigadeOf(1);
    a.orgs[0].leaderId = 5100;
    const auto weapons = weaponRows();
    std::vector<int> orgWeapons = resolveOrgWeapons(a, weapons);
    UnitRecord u;
    u.orgNodeId = 999;  // no org has this id
    std::vector<UnitRecord> units{u};
    ReloadCounts c;
    copyOrgToUnits(a, orgWeapons, units, weapons, &c);
    CHECK(c.unitOrgUnresolved == 1);
    CHECK(units[0].weaponId == 102);
    CHECK(units[0].leaderId == 5100);
    CHECK(units[0].u7 == 70);
    CHECK(units[0].stat10 == 50);
    CHECK(units[0].supply == 8);  // org 0's weapon row's Full Supply
}

namespace {

// WEAPON.TXT's four columns the reload reads, over weaponRows().
SpreadTable weaponTable() {
    SpreadTable t;
    t.header = {"ID", "Side", "UnitType", "Full Supply"};
    for (const CompactWeapon& w : weaponRows())
        t.rows.push_back({std::to_string(w.id), std::to_string(w.side), std::to_string(w.unitTypeId),
                          std::to_string(w.fullSupply)});
    return t;
}

// The SPREAD tables a hand-built reload needs: WEAPON's rows above and an empty UNITTYPE.
ArmyTables armyTables() {
    ArmyTables t;
    t.unitTypes.header = {"ID", "Branch"};
    t.weapons = weaponTable();
    return t;
}

}  // namespace

TEST_CASE("reloadRoster runs 004aa7d0's steps in order (pins-reload §1)", "[stage40][army]") {
    CampaignArmy a = brigadeOf(2);
    a.leaders = {leader(5000), leader(5001), leader(5002)};
    RosterRecords next;
    next.orgs = a.orgs;
    // A commander new to the campaign: the org relink reads the leader table before the leader
    // merge, so he is installed although his .LDR row (merged after) is unavailable.
    next.orgs[1].leaderId = 6000;
    next.leaders = {leader(5000), leader(6000, /*available=*/false)};
    UnitRecord u;
    u.id = 1;
    u.orgNodeId = 101;
    next.units = {u};
    CrtRng rng(1);
    const std::vector<UnitRecord> units = reloadRoster(a, next, 0, armyTables(), rng);
    CHECK(a.orgs[1].leaderId == 6000);
    REQUIRE(a.leaders.size() == 4);
    CHECK(a.leaders[3].id == 6000);
    CHECK(rng.draws() == 11);  // one two-regiment brigade, no vacancy
    REQUIRE(units.size() == 1);
    CHECK(units[0].leaderId == 6000);
    CHECK(units[0].u7 == a.orgs[1].f6);
    CHECK(units[0].stat10 == a.orgs[1].f9);
}

namespace {

// SHA-1 (FIPS 180-1), for reload_corpus.py --vector's digests.
class Sha1 {
public:
    void update(const std::string& s) {
        for (const char ch : s) {
            block_[blockLen_++] = uint8_t(ch);
            bits_ += 8;
            if (blockLen_ == 64) compress();
        }
    }
    std::string hex() {
        const uint64_t bits = bits_;
        update(std::string(1, char(0x80)));
        while (blockLen_ != 56) update(std::string(1, char(0)));
        for (int k = 7; k >= 0; --k) {
            block_[blockLen_++] = uint8_t(bits >> (8 * k));
        }
        compress();
        std::string out;
        char buf[9];
        for (const uint32_t v : h_) {
            std::snprintf(buf, sizeof buf, "%08x", v);
            out += buf;
        }
        return out;
    }

private:
    static uint32_t rol(uint32_t v, int n) { return (v << n) | (v >> (32 - n)); }
    void compress() {
        uint32_t w[80];
        for (int t = 0; t < 16; ++t)
            w[t] = uint32_t(block_[4 * t]) << 24 | uint32_t(block_[4 * t + 1]) << 16 |
                   uint32_t(block_[4 * t + 2]) << 8 | uint32_t(block_[4 * t + 3]);
        for (int t = 16; t < 80; ++t) w[t] = rol(w[t - 3] ^ w[t - 8] ^ w[t - 14] ^ w[t - 16], 1);
        uint32_t a = h_[0], b = h_[1], c = h_[2], d = h_[3], e = h_[4];
        for (int t = 0; t < 80; ++t) {
            const uint32_t f = t < 20 ? (b & c) | (~b & d) : t < 40 ? b ^ c ^ d : t < 60 ? (b & c) | (b & d) | (c & d) : b ^ c ^ d;
            const uint32_t k = t < 20 ? 0x5a827999u : t < 40 ? 0x6ed9eba1u : t < 60 ? 0x8f1bbcdcu : 0xca62c1d6u;
            const uint32_t tmp = rol(a, 5) + f + e + k + w[t];
            e = d;
            d = c;
            c = rol(b, 30);
            b = a;
            a = tmp;
        }
        h_[0] += a;
        h_[1] += b;
        h_[2] += c;
        h_[3] += d;
        h_[4] += e;
        blockLen_ = 0;
    }
    uint32_t h_[5] = {0x67452301u, 0xefcdab89u, 0x98badcfeu, 0x10325476u, 0xc3d2e1f0u};
    uint8_t block_[64] = {};
    size_t blockLen_ = 0;
    uint64_t bits_ = 0;
};

// Python's repr of a tuple of ints, None for nullopt.
std::string pyTuple(std::initializer_list<std::optional<int>> values) {
    std::string out = "(";
    bool first = true;
    for (const std::optional<int>& v : values) {
        if (!first) out += ", ";
        first = false;
        out += v ? std::to_string(*v) : "None";
    }
    return out + ")";
}

std::optional<int> rowOrNone(int w) { return w >= 0 ? std::optional<int>(w) : std::nullopt; }

}  // namespace

TEST_CASE("the SHA-1 helper matches FIPS 180-1's vectors", "[stage40][army]") {
    Sha1 empty;
    CHECK(empty.hex() == "da39a3ee5e6b4b0d3255bfef95601890afd80709");
    Sha1 abc;
    abc.update("abc");
    CHECK(abc.hex() == "a9993e364706816aba3e25717850c26c9cd0d89d");
    Sha1 two;
    two.update("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq");
    CHECK(two.hex() == "84983e441c3bd26ebaae4aa1f95129e5e54670f1");
}

TEST_CASE("KernH -> McDl1 matches reload_corpus.py's counts and --vector digests (pins-reload §10)",
          "[stage40][army][corpus]") {
    namespace fs = std::filesystem;
    const fs::path root = test::corpusDataRoot() / "CWG2DATA";
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const GameDataPaths paths{root};
    const RosterRecords prev = loadRosterRecords(findScenarioManifestByStem(paths, "KernH"));
    const RosterRecords next = loadRosterRecords(findScenarioManifestByStem(paths, "McDl1"));

    // The pair model: KernH's files stand in for the campaign table; side 0.
    CampaignArmy army{prev.orgs, prev.leaders};
    ReloadCounts c;
    mergeOrgs(army, next.orgs, 0, &c);
    mergeLeaders(army, next.leaders, &c);
    CHECK(c.orgUpdate == 231);
    CHECK(c.orgReplace == 0);
    CHECK(c.orgAppend == 35);
    CHECK(c.cmdrSelf == 226);
    CHECK(c.cmdrNewLeader == 4 + 34);
    CHECK(c.cmdrFree == 1);
    CHECK(c.appendFree == 1);
    CHECK(c.cmdrPoolHit + c.appendPoolHit + c.appendTake + c.cmdrOtherKept + c.cmdrUnavailable == 0);
    CHECK(c.poolAdd == 6);
    CHECK(c.poolDup == 1);
    CHECK(c.ldrKept == 249);
    CHECK(c.ldrAppend == 44);
    // No vacancy, so the fill mints nothing and draws nothing: the digests need no tier chain.
    int vacant = 0;
    for (const OrgRecord& o : army.orgs) vacant += o.leaderId == kNoneId;
    CHECK(vacant == 0);

    const ArmyTables tables = loadArmyTables(paths);
    const std::vector<CompactWeapon> weapons = compactWeapons(tables.weapons);
    CHECK(weapons.size() == 182);
    std::vector<int> orgWeapons = resolveOrgWeapons(army, weapons);
    CrtRng rng(1);
    const std::vector<int> regs = regenerateRegiments(army, weapons, orgWeapons, rng, &c);
    CHECK(c.brigades == 57);
    CHECK(c.brigN1 == 11);
    CHECK(c.brigN2plus == 46);
    CHECK(rng.draws() == 1010);
    CHECK(c.draws == 1010);
    REQUIRE(regs.size() == 187);
    Sha1 regDigest;
    for (const int j : regs) {
        const OrgRecord& r = army.orgs[size_t(j)];
        regDigest.update(pyTuple({r.id, r.unitTypeId, r.weaponId, rowOrNone(orgWeapons[size_t(j)]), r.f6, r.f7, r.f8,
                                  r.f9, r.f10, r.f11, r.men, r.f14}));
    }
    CHECK(regDigest.hex() == "ecd16e5fabe19f20837b52f2a678f29f584f470c");

    std::vector<UnitRecord> units = next.units;
    copyOrgToUnits(army, orgWeapons, units, weapons, &c);
    CHECK(c.units == 32);
    CHECK(c.unitsOnLevel3 == 29);
    const auto unitDigest = [](const std::vector<UnitRecord>& us) {
        std::string list = "[";
        for (size_t k = 0; k < us.size(); ++k) {
            const UnitRecord& u = us[k];
            if (k) list += ", ";
            list += pyTuple({u.id, u.weaponId, u.leaderId, u.u7, u.u8, u.stat10, u.stat11, u.supply});
        }
        Sha1 h;
        h.update(list + "]");
        return h.hex();
    };
    CHECK(unitDigest(units) == "a821eb64bcde5830ec22e8fd26c4d4c7fb42a48f");

    // The driver gives the same units from the same seed.
    CampaignArmy driven{prev.orgs, prev.leaders};
    CrtRng driverRng(1);
    CHECK(unitDigest(reloadRoster(driven, next, 0, tables, driverRng)) == "a821eb64bcde5830ec22e8fd26c4d4c7fb42a48f");
    CHECK(driverRng.draws() == 1010);
    // The driver's fill folds +0x84 back as the resolve (4aa937) leaves it; the manual path above skips
    // the fill, so the leaders differ there only.
    CHECK(driven.orgs == army.orgs);
    for (size_t k = 0; k < army.leaders.size(); ++k) army.leaders[k].commandId = driven.leaders[k].commandId;
    CHECK(driven == army);
}

namespace {

// [stage40-merge]: fillOrgCommand is lane B's; until the lanes merge its seam body is a no-op that
// returns false. A test that needs a real fill SKIPs on that body.
bool tierEntryPresent() {
    BattleState s;
    s.orgs.resize(1);
    s.orgs[0].side = 0;
    FixedRng rng(0);
    return fillOrgCommand(s, 0, rng);
}

}  // namespace

TEST_CASE("fillVacancies leaves an army with no vacant post alone, drawing nothing (pins-reload §4)",
          "[stage40][army][fill]") {
    CampaignArmy a = brigadeOf(2);
    a.leaders = {leader(5000), leader(5001), leader(5002)};
    a.orgs[1].leaderPool = {5002, kNoneId, kNoneId, 0};  // a slot naming no leader row stays as it is
    a.orgs[2].leaderId = 4242;  // an id naming no leader row is not vacant (004ad4d0 tests the id)
    a.orgs[2].u18 = 4343;
    // +0x84 as 00408b70's resolve leaves it (the last org naming each leader); the fold writes it back.
    a.leaders[0].commandId = 100;
    a.leaders[1].commandId = 101;
    a.leaders[2].commandId = 101;  // org 1's pool
    const CampaignArmy before = a;
    CrtRng rng(1);
    fillVacancies(a, armyTables(), rng);
    CHECK(a == before);
    CHECK(rng.draws() == 0);
}

TEST_CASE("[stage40-merge] fillVacancies mints for vacant posts in table order, one draw each",
          "[stage40][army][fill][stage40-merge]") {
    if (!tierEntryPresent()) SKIP("[stage40-merge] fillOrgCommand is lane B's seam no-op until the lanes merge");
    CampaignArmy a = brigadeOf(2);
    a.leaders = {leader(5000)};
    for (const int i : {1, 2}) {
        a.orgs[size_t(i)].leaderId = kNoneId;
        a.orgs[size_t(i)].u18 = kNoneId;
    }
    CrtRng rng(1);
    fillVacancies(a, armyTables(), rng);
    CHECK(rng.draws() == 2);  // rand() % 20 per mint (463084)
    REQUIRE(a.leaders.size() == 3);
    CHECK(a.orgs[1].leaderId == 40001);  // 0041de30: above max(40000, the side's largest id)
    CHECK(a.orgs[2].leaderId == 40002);
    CHECK(a.orgs[1].u18 == 40001);  // 004ad510: f18 takes him only if it was empty
    CHECK(a.leaders[1].id == 40001);
    CHECK(a.leaders[1].minted);
    CHECK(a.leaders[1].f9 == 99);
    CHECK(a.orgs[0].leaderId == 5000);
}

TEST_CASE("[stage40-merge] fillVacancies keeps an f18 id that names no leader row (004ad510 tests the id)",
          "[stage40][army][fill][stage40-merge]") {
    if (!tierEntryPresent()) SKIP("[stage40-merge] fillOrgCommand is lane B's seam no-op until the lanes merge");
    CampaignArmy a = brigadeOf(1);
    a.leaders = {leader(5000)};
    a.orgs[1].leaderId = kNoneId;
    a.orgs[1].u18 = 4343;  // occupied for 004ad510; the state reads it as -1
    CrtRng rng(1);
    fillVacancies(a, armyTables(), rng);
    CHECK(a.orgs[1].leaderId == 40001);
    CHECK(a.orgs[1].u18 == 4343);
}

namespace {

// #201's worked example (pins-s56-rules.md, ALLWEST side 0 into VNav3h), in miniature: brigade 100
// under Raith (5000); regiment 101 under Smith (5001) with Wood (5003) still its f18; regiment 102
// under 5002. Wood, a Confederate infantry colonel, commands nothing and is in no pool.
constexpr int kRaith = 5000, kSmith = 5001, kWood = 5003;

CampaignArmy benchedWood() {
    CampaignArmy a = brigadeOf(2);
    for (int id = 5000; id <= 5003; ++id) {
        LeaderRecord l = leader(id);
        l.branchId = 1001;
        l.rankId = 1009;  // Colonel: inside the Confederate regiment band (Brig Gen .. Lieutenant)
        a.leaders.push_back(l);
    }
    a.orgs[1].u18 = kWood;
    return a;
}

// The tables a real tier 5 needs: org type 1001 is Infantry, with the shipped BRANCH and RANK rows.
ArmyTables bandTables() {
    ArmyTables t = armyTables();
    t.unitTypes.header = {"ID", "Branch"};
    t.unitTypes.rows = {{"1001", "1001"}};
    t.branches = test::infantryBranchTable();
    t.ranks = test::shippedRankTable();
    return t;
}

}  // namespace

TEST_CASE("releaseBenchedF18: a benched f18 goes to the org's commander, and the fill places the leader (#201)",
          "[stage57][army][fill]") {
    CampaignArmy a = benchedWood();
    a.orgs[2].leaderId = kNoneId;  // a vacant regiment: 5002 fell
    a.orgs[2].u18 = kNoneId;
    a.leaders[2].health = 0;
    releaseBenchedF18(a);
    CHECK(a.orgs[1].leaderId == kSmith);
    CHECK(a.orgs[1].u18 == kSmith);
    CHECK(a.orgs[2].u18 == kNoneId);
    CrtRng rng(1);
    fillVacancies(a, bandTables(), rng);
    CHECK(a.orgs[2].leaderId == kWood);  // tier 5: the first free in-band leader, no mint
    CHECK(a.orgs[2].u18 == kWood);       // 004ad510 fills the empty f18
    CHECK(a.leaders.size() == 4);
    CHECK(rng.draws() == 0);
    CHECK(a.orgs[0].leaderId == kRaith);
}

TEST_CASE("releaseBenchedF18: a vacant org's benched f18 becomes 99999, and the fill gives the org back (#201)",
          "[stage57][army][fill]") {
    CampaignArmy a = benchedWood();
    a.orgs[1].leaderId = kNoneId;  // Smith fell
    a.leaders[1].health = 0;
    releaseBenchedF18(a);
    CHECK(a.orgs[1].u18 == kNoneId);
    CrtRng rng(1);
    fillVacancies(a, bandTables(), rng);
    CHECK(a.orgs[1].leaderId == kWood);
    CHECK(a.orgs[1].u18 == kWood);
    CHECK(a.leaders.size() == 4);
    CHECK(rng.draws() == 0);
}

TEST_CASE("releaseBenchedF18 keeps an f18 whose leader serves, waits, is unavailable or names no row (#201)",
          "[stage57][army][fill]") {
    const auto kept = [](CampaignArmy a) {
        const CampaignArmy before = a;
        releaseBenchedF18(a);
        return a == before;
    };
    CampaignArmy commands = benchedWood();
    commands.orgs[2].leaderId = kWood;  // commands another org
    commands.orgs[2].u18 = kWood;
    CHECK(kept(commands));
    CampaignArmy pooled = benchedWood();
    pooled.orgs[2].leaderPool = {kNoneId, kNoneId, kWood, kNoneId};  // waits in a pool
    CHECK(kept(pooled));
    CampaignArmy dead = benchedWood();
    dead.leaders[3].health = 0;
    CHECK(kept(dead));
    CampaignArmy wounded = benchedWood();
    wounded.leaders[3].outOfAction = true;  // the interlude's return reads his f18 when he recovers
    CHECK(kept(wounded));
    CampaignArmy unresolved = benchedWood();
    unresolved.orgs[1].u18 = 4343;  // names no leader row
    CHECK(kept(unresolved));
    CampaignArmy own = benchedWood();
    own.orgs[1].u18 = kSmith;  // the usual case: the commander is his own org's f18
    CHECK(kept(own));
}

TEST_CASE("reloadRoster releases a benched f18 between the leader merge and the fill (#201)", "[stage57][army]") {
    CampaignArmy a = benchedWood();
    a.orgs[2].leaderId = kNoneId;
    a.orgs[2].u18 = kNoneId;
    RosterRecords next;
    next.orgs = a.orgs;
    next.orgs[1].u18 = kSmith;  // the file names Smith; the update arm keeps the army's f18 (Wood)
    next.orgs[2].leaderId = 5002;  // the vacant regiment's file commander is unavailable: still vacant
    next.orgs[2].u18 = 5002;
    a.leaders[2].health = 0;
    next.leaders = a.leaders;
    CrtRng rng(1);
    reloadRoster(a, next, 0, bandTables(), rng);
    CHECK(a.orgs[1].u18 == kSmith);
    CHECK(a.orgs[2].leaderId == kWood);
    CHECK(a.leaders.size() == 4);
}
