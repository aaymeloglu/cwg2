// Stage 40 (docs/superpowers/plans/2026-12-04-stage40-army-carryover.md), lane C: the battle-end
// vacate and fold (re/export/stage40-evidence/pins-writeback.md §1, §6).
#include <catch2/catch_test_macros.hpp>

#include <stdexcept>

#include "gamedata/game_set.h"
#include "gamedata/spread.h"
#include "rules/campaign_writeback.h"

using namespace cwg2;

namespace {

LeaderState leader(int id, bool minted = false) {
    LeaderState l;
    l.id = id;
    l.minted = minted;
    return l;
}

OrgState org(int id, int commander, int u18, std::array<int, 4> pool) {
    OrgState o;
    o.id = id;
    o.commanderIdx = commander;
    o.u18LeaderIdx = u18;
    o.poolIdx = pool;
    return o;
}

}  // namespace

TEST_CASE("folding an empty battle into an empty army leaves it empty", "[stage40-c][writeback]") {
    CampaignArmy army;
    foldBattleIntoArmy(army, BattleState{});
    CHECK(army.orgs.empty());
    CHECK(army.leaders.empty());
}

TEST_CASE("the vacate empties every post a minted leader holds, and only those", "[stage40-c][writeback]") {
    BattleState s;
    s.leaders = {leader(1000), leader(1001), leader(40001, true), leader(40002, true)};
    s.leaders[2].homeOrgId = 7;
    s.orgs = {org(7, 2, 2, {1, 2, -1, 3}),  // a mint commands, holds f18 and two pool slots
              org(8, 0, 1, {0, 1, -1, -1}),  // file leaders only
              org(9, 3, 0, {-1, -1, -1, -1})};
    const std::vector<LeaderState> leadersBefore = s.leaders;
    vacateStandIns(s);

    CHECK(s.orgs[0].commanderIdx == -1);
    CHECK(s.orgs[0].u18LeaderIdx == -1);
    CHECK(s.orgs[0].poolIdx == std::array<int, 4>{1, -1, -1, -1});
    CHECK(s.orgs[1].commanderIdx == 0);
    CHECK(s.orgs[1].u18LeaderIdx == 1);
    CHECK(s.orgs[1].poolIdx == std::array<int, 4>{0, 1, -1, -1});
    CHECK(s.orgs[2].commanderIdx == -1);
    CHECK(s.orgs[2].u18LeaderIdx == 0);
    // The leaders are untouched; the mint keeps its +0x84 (pins-writeback §1).
    CHECK(s.leaders == leadersBefore);
}

TEST_CASE("the vacate ignores out-of-range indices", "[stage40-c][writeback]") {
    BattleState s;
    s.leaders = {leader(40001, true)};
    s.orgs = {org(7, 5, -1, {9, -1, -1, -1})};
    vacateStandIns(s);
    CHECK(s.orgs[0].commanderIdx == 5);
    CHECK(s.orgs[0].poolIdx[0] == 9);
}

TEST_CASE("the fold copies the battle's leader and org fields index for index", "[stage40-c][writeback]") {
    CampaignArmy army;
    army.leaders.resize(2);
    army.leaders[0].id = 1000;
    army.leaders[0].name = "Jackson";
    army.leaders[0].unitName = "1st Bde";
    army.leaders[0].portraitGfxId = 12;
    army.leaders[0].f9 = 97;
    army.leaders[1].id = 1001;
    army.leaders[1].name = "Lee";
    army.orgs.resize(2);
    army.orgs[0].id = 7;
    army.orgs[0].name = "Old Name";
    army.orgs[0].f23 = 5;
    army.orgs[1].id = 8;
    army.orgs[1].leaderId = 1001;

    BattleState s;
    LeaderState a = leader(1000);
    a.health = 41;
    a.side = 1;
    a.u6 = 61;
    a.u7 = 62;
    a.u8 = 63;
    a.branchId = 3;
    a.rankId = 4004;
    a.outOfAction = true;
    a.woundedThisBattle = true;
    a.homeOrgId = 8;
    s.leaders = {a, leader(1001)};
    s.orgs = {org(7, 1, 0, {1, -1, 0, -1}), org(8, -1, -1, {-1, -1, -1, -1})};
    s.orgs[0].name = "Lee's Bde";
    s.orgs[1].name = "";

    foldBattleIntoArmy(army, s);

    REQUIRE(army.leaders.size() == 2);
    const LeaderRecord& r = army.leaders[0];
    CHECK(r.id == 1000);
    CHECK(r.health == 41);
    CHECK(r.side == 1);
    CHECK(r.u6 == 61);
    CHECK(r.u7 == 62);
    CHECK(r.u8 == 63);
    CHECK(r.branchId == 3);
    CHECK(r.rankId == 4004);
    CHECK(r.outOfAction);
    CHECK(r.woundedThisBattle);
    CHECK_FALSE(r.minted);
    CHECK(r.commandId == 8);  // +0x84
    // Columns the battle does not hold keep the record's; a file leader keeps its name.
    CHECK(r.name == "Jackson");
    CHECK(r.unitName == "1st Bde");
    CHECK(r.portraitGfxId == 12);
    CHECK(r.f9 == 97);

    // Posts become ids; a vacant post is 99999. The name is the battle's (the 640 rename).
    CHECK(army.orgs[0].leaderId == 1001);
    CHECK(army.orgs[0].u18 == 1000);
    CHECK(army.orgs[0].leaderPool == std::array<int, 4>{1001, kNoneId, 1000, kNoneId});
    CHECK(army.orgs[0].name == "Lee's Bde");
    CHECK(army.orgs[0].f23 == 5);  // not a battle field (PR 2b)
    CHECK(army.orgs[1].leaderId == kNoneId);
    CHECK(army.orgs[1].u18 == kNoneId);
}

TEST_CASE("the fold appends the battle's mints with their built names", "[stage40-c][writeback]") {
    CampaignArmy army;
    army.leaders.resize(1);
    army.leaders[0].id = 1000;
    army.orgs.resize(1);
    army.orgs[0].id = 7;

    BattleState s;
    LeaderState mint = leader(40001, true);
    mint.name = "Bde Leader #0";
    mint.side = 0;
    mint.rankId = 4001;
    mint.u6 = mint.u7 = mint.u8 = 50;
    mint.homeOrgId = 7;
    mint.portraitGfxId = 13;  // 00462f90's rand()%20
    s.leaders = {leader(1000), mint};
    s.orgs = {org(7, 1, -1, {-1, -1, -1, -1})};

    foldBattleIntoArmy(army, s);
    REQUIRE(army.leaders.size() == 2);
    const LeaderRecord& r = army.leaders[1];
    CHECK(r.id == 40001);
    CHECK(r.name == "Bde Leader #0");
    CHECK(r.minted);
    CHECK(r.rankId == 4001);
    CHECK(r.u6 == 50);
    CHECK(r.commandId == 7);
    CHECK(r.f9 == 99);  // the mint's +0x74
    CHECK(r.f13 == 0);
    CHECK(r.portraitGfxId == 13);  // the HUD draws it in his next battle
    CHECK(army.orgs[0].leaderId == 40001);

    // A second fold of the same battle appends nothing more.
    foldBattleIntoArmy(army, s);
    CHECK(army.leaders.size() == 2);
}

TEST_CASE("the fold refuses a battle that was not built over the army", "[stage40-c][writeback]") {
    CampaignArmy army;
    army.orgs.resize(2);
    BattleState s;
    s.orgs.resize(1);
    CHECK_THROWS_AS(foldBattleIntoArmy(army, s), std::logic_error);
    army.orgs.resize(1);
    army.leaders.resize(1);
    CHECK_THROWS_AS(foldBattleIntoArmy(army, s), std::logic_error);
}

namespace {

// A battle built over the army the way the campaign builds one (resolveRoster, buildBattleState).
BattleState builtOver(const CampaignArmy& army) {
    ScenarioSet set;
    const std::string unitTypeText = "ID\tGfx id#\r\n9001\t1\r\n";
    const std::string weaponText = "ID\tFull Supply\r\n501\t8\r\n";
    const auto table = [](const std::string& text, const char* name) {
        return parseSpreadTable(reinterpret_cast<const uint8_t*>(text.data()), text.size(), name);
    };
    set.roster = resolveRoster({}, army.leaders, army.orgs, table(unitTypeText, "UNITTYPE.TXT"),
                               table(weaponText, "WEAPON.TXT"));
    return buildBattleState(set);
}

}  // namespace

TEST_CASE("build then fold with no change in between leaves the army as it was", "[stage40-c][writeback]") {
    // Lane A's vacancy fill folds back through the fold: an id that never resolved survives. Each
    // named leader's f12 is already the resolve's (the last org naming him, 408d58/408d80/408dac).
    CampaignArmy army;
    army.leaders.resize(4);
    army.leaders[0].id = 1000;
    army.leaders[0].commandId = 7;
    army.leaders[1].id = 1001;
    army.leaders[1].commandId = 8;
    army.leaders[2].id = 1002;
    army.leaders[2].commandId = 9;     // org 8's pool and org 9's f18: the last, 9
    army.leaders[3].id = 1003;
    army.leaders[3].commandId = 5555;  // named by no org: f12 as read
    army.orgs.resize(3);
    army.orgs[0].id = 7;
    army.orgs[0].leaderId = 1000;
    army.orgs[0].u18 = 31337;                         // names no leader row
    army.orgs[0].leaderPool = {1000, 0, kNoneId, 0};  // a missing pool part reads 0
    army.orgs[1].id = 8;
    army.orgs[1].leaderId = 1001;
    army.orgs[1].leaderPool = {1001, 1002, 1001, kNoneId};
    army.orgs[2].id = 9;
    army.orgs[2].leaderId = 77777;                    // a commander id with no leader row
    army.orgs[2].u18 = 1002;

    const BattleState state = builtOver(army);
    REQUIRE(state.orgs[2].commanderIdx == -1);
    REQUIRE(state.orgs[0].u18LeaderIdx == -1);
    REQUIRE(state.orgs[0].poolIdx[1] == -1);

    CampaignArmy folded = army;
    foldBattleIntoArmy(folded, state);
    CHECK(folded == army);

    // A changed post is written: the unresolved commander replaced, and a resolved slot vacated.
    // The unchanged unresolved ids stay.
    BattleState changed = state;
    changed.orgs[2].commanderIdx = 3;
    changed.orgs[1].poolIdx[1] = -1;
    foldBattleIntoArmy(folded, changed);
    CHECK(folded.orgs[2].leaderId == 1003);
    CHECK(folded.orgs[1].leaderPool == std::array<int, 4>{1001, kNoneId, 1001, kNoneId});
    CHECK(folded.orgs[0].u18 == 31337);
    CHECK(folded.orgs[0].leaderPool == std::array<int, 4>{1000, 0, kNoneId, 0});
    CHECK(folded.orgs[2].u18 == 1002);
}

TEST_CASE("the fold carries +0x84 as the resolve left it, so an unnamed leader keeps his home org",
          "[stage40-c][writeback]") {
    // 00408b70 stores the last naming org's id into +0x84 (408d58, 408d80, 408dac) and nothing resets
    // it once no org names him (pins-writeback finding 9). 57,080 named campaign leader rows have
    // f12 = 99999 (homeorg_corpus.py), e.g. BlackH's 1038 in org 1023's pool. Once replaced, such a
    // leader's next build must still give 1023, which 004ac790's return to duty looks up.
    CampaignArmy army;
    army.leaders.resize(2);
    army.leaders[0].id = 1000;
    army.leaders[0].commandId = 1023;
    army.leaders[1].id = 1038;
    army.leaders[1].commandId = kNoneId;
    army.orgs.resize(1);
    army.orgs[0].id = 1023;
    army.orgs[0].leaderId = 1000;
    army.orgs[0].leaderPool = {1038, kNoneId, kNoneId, kNoneId};

    BattleState state = builtOver(army);
    REQUIRE(state.leaders[1].homeOrgId == 1023);
    state.orgs[0].poolIdx[0] = -1;  // hospitalised and replaced; his +0x84 stays

    foldBattleIntoArmy(army, state);
    CHECK(army.leaders[1].commandId == 1023);
    CHECK(army.orgs[0].leaderPool[0] == kNoneId);
    CHECK(builtOver(army).leaders[1].homeOrgId == 1023);
}
