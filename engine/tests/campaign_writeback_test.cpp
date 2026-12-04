// Stage 40 (docs/superpowers/plans/2026-12-04-stage40-army-carryover.md), lane C: the battle-end
// vacate and fold (re/export/stage40-evidence/pins-writeback.md §1, §6).
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <map>
#include <stdexcept>
#include <string>

#include "corpus_util.h"
#include "gamedata/game_set.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/spread.h"
#include "rules/campaign_army.h"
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

// --- Stage 41 lane C: the unit pass 004ae1d0 and the brigade aggregate 004ae0a0 -----------------

namespace {

OrgRecord orgRec(int id, int level, int brigadeId = kNoneId, int f13 = 0, int f14 = 0, int f23 = 0, int f24 = 0) {
    OrgRecord o;
    o.id = id;
    o.orgLevel = level;
    o.brigadeOrgId = brigadeId;
    o.men = f13;
    o.f14 = f14;
    o.f23 = f23;
    o.f24 = f24;
    return o;
}

BattleUnit unitOn(int orgIdx, int men, int counter, int menAtStart, int outcome = kOutcomeActive,
                  int menAtRemoval = -1) {
    BattleUnit u;
    u.orgIdx = orgIdx;
    u.men = men;
    u.combatCounter = counter;
    u.menAtStart = menAtStart;
    u.outcomeCode = outcome;
    u.menAtRemoval = menAtRemoval;
    return u;
}

}  // namespace

TEST_CASE("the write-back records each unit's men, counter and fought flag in its org (004ae1d0)",
          "[stage41][writeback]") {
    CampaignArmy army;
    army.orgs = {orgRec(10, 2, kNoneId, 800, 800, 0, 0), orgRec(11, 2, kNoneId, 500, 500, 0, 0),
                 orgRec(12, 2, kNoneId, 900, 900, 0, 0)};
    BattleState s;
    s.units.push_back(unitOn(0, 600, 7, 800));
    s.units.push_back(unitOn(-1, 100, 1, 100));  // an unresolved org: skipped
    s.units.push_back(unitOn(99, 100, 1, 100));  // out of range: skipped
    s.pendingReinforcements.push_back(unitOn(1, 500, 0, 500));  // unarrived: still written (§1)

    const std::vector<OrgGrowthMen> pair = writeBackUnits(army, s, 2);
    REQUIRE(pair.size() == 3);
    CHECK(army.orgs[0].men == 800);  // f13 is untouched
    CHECK(army.orgs[0].f14 == 600);
    CHECK(army.orgs[0].f23 == 7);
    CHECK(army.orgs[0].f24 == 1);
    CHECK(pair[0] == OrgGrowthMen{800, 600});
    CHECK(army.orgs[1].f14 == 500);
    CHECK(army.orgs[1].f24 == 1);
    CHECK(pair[1] == OrgGrowthMen{500, 500});
    CHECK(army.orgs[2].f14 == 900);
    CHECK(army.orgs[2].f24 == 0);
    CHECK(pair[2] == OrgGrowthMen{});
}

TEST_CASE("a unit the battle deleted with its men reports them: the exit and the attacker-5 delete (#172)",
          "[stage41][writeback]") {
    CampaignArmy army;
    army.orgs = {orgRec(10, 2, kNoneId, 500, 500), orgRec(11, 2, kNoneId, 400, 400)};
    BattleState s;
    s.units.push_back(unitOn(0, 0, 2, 500, kOutcomeExited, 450));   // 44d075, men zeroed at the exit
    s.units.push_back(unitOn(1, 0, 4, 400, kOutcomeRemoved, 380));  // 48cd74, not trapped
    const std::vector<OrgGrowthMen> pair = writeBackUnits(army, s, 2);
    CHECK(army.orgs[0].f14 == 450);
    CHECK(army.orgs[0].f23 == 2);
    CHECK(pair[0] == OrgGrowthMen{500, 450});
    CHECK(army.orgs[1].f14 == 380);
    CHECK(army.orgs[1].f23 == 4);
    CHECK(pair[1] == OrgGrowthMen{400, 380});
}

TEST_CASE("a trapped unit reports 0 men to its org (DEVIATION #191)", "[stage41][writeback]") {
    // retreat.cpp's trap zeroes men and stores no menAtRemoval (DEVIATION #64); the original records
    // the full men (pins-writeback §4).
    CampaignArmy army;
    army.orgs = {orgRec(10, 2, kNoneId, 700, 700)};
    BattleState s;
    s.units.push_back(unitOn(0, 0, 4, 700, kOutcomeRemoved));
    const std::vector<OrgGrowthMen> pair = writeBackUnits(army, s, 2);
    CHECK(army.orgs[0].f14 == 0);
    CHECK(army.orgs[0].f23 == 4);
    CHECK(army.orgs[0].f24 == 1);
    CHECK(pair[0] == OrgGrowthMen{700, 0});
}

TEST_CASE("an org no unit names has its combat count zeroed, and nothing else (DEVIATION #190)",
          "[stage41][writeback]") {
    CampaignArmy army;
    army.orgs = {orgRec(10, 2, kNoneId, 500, 400, 9, 1), orgRec(11, 2, kNoneId, 500, 500, 6, 0),
                 orgRec(12, 2, kNoneId, 500, 500, 5, 0)};
    BattleState s;
    s.units.push_back(unitOn(1, 500, 3, 500));
    s.pendingReinforcements.push_back(unitOn(2, 500, 8, 500));
    writeBackUnits(army, s, 2);
    CHECK(army.orgs[0].f23 == 0);  // sat out: its stale 9 is gone
    CHECK(army.orgs[0].men == 500);
    CHECK(army.orgs[0].f14 == 400);
    CHECK(army.orgs[0].f24 == 1);
    CHECK(army.orgs[1].f23 == 3);
    CHECK(army.orgs[2].f23 == 8);  // named by an unarrived reinforcement
}

TEST_CASE("an org two units name: removed slots write first, the pair sums both", "[stage41][writeback]") {
    // Slot 0 stayed; slot 1 exited. The exit wrote at its delete, before the end pass (46c6f3), so
    // slot 0's end-pass write is the last: f14 and f23 are slot 0's.
    CampaignArmy army;
    army.orgs = {orgRec(10, 2, kNoneId, 800, 800)};
    BattleState s;
    s.units.push_back(unitOn(0, 400, 3, 500));
    s.units.push_back(unitOn(0, 0, 6, 300, kOutcomeExited, 250));
    const std::vector<OrgGrowthMen> pair = writeBackUnits(army, s, 2);
    CHECK(army.orgs[0].f14 == 400);
    CHECK(army.orgs[0].f23 == 3);
    CHECK(pair[0] == OrgGrowthMen{800, 650});
}

TEST_CASE("at scale 3 a brigade takes its regiments' sums, rounded mean and OR (004ae0a0)", "[stage41][writeback]") {
    CampaignArmy army;
    army.orgs = {
        orgRec(50, 2, 50, 2000, 2000, 0, 0),    // 0: brigade, self-inclusive f17; its own unit
        orgRec(51, 3, 50, 600, 600, 0, 0),      // 1: regiment with a unit
        orgRec(52, 3, 50, 700, 700, 0, 0),      // 2: regiment with a unit
        orgRec(53, 3, 50, 300, 250, 11, 0),     // 3: unit-less regiment, stale f23 (zeroed by #190)
        orgRec(54, 3, 60, 999, 999, 0, 0),      // 4: another brigade's regiment
        orgRec(60, 2, 60, 5000, 5000, 0, 0),    // 5: brigade with one regiment
        orgRec(70, 2, 70, 1200, 1200, 0, 0),    // 6: brigade with no regiments, a unit
        orgRec(80, 2, 80, 0, 0, 0, 0),          // 7: brigade: mean 2.5
        orgRec(81, 3, 80, 100, 100, 0, 0),      // 8
        orgRec(82, 3, 80, 100, 100, 0, 0),      // 9
    };
    BattleState s;
    s.units.push_back(unitOn(0, 1000, 9, 1400));
    s.units.push_back(unitOn(1, 500, 3, 600));
    s.units.push_back(unitOn(2, 650, 4, 700));
    s.units.push_back(unitOn(6, 1100, 5, 1200));
    s.units.push_back(unitOn(8, 90, 2, 100));
    s.units.push_back(unitOn(9, 80, 3, 100));
    CampaignArmy level2 = army;
    const std::vector<OrgGrowthMen> pair = writeBackUnits(army, s, 3);

    // f13 600+700+300, f14 500+650+250, f23 round((3+4+0)/3) = 2, f24 OR = 1. Its own unit's 1000
    // men and counter 9 never reach it (pins-writeback §3).
    CHECK(army.orgs[0].men == 1600);
    CHECK(army.orgs[0].f14 == 1400);
    CHECK(army.orgs[0].f23 == 2);
    CHECK(army.orgs[0].f24 == 1);
    // DEVIATION (#206): the pair covers the same rows as f13/f14: the regiments' sum replaces its
    // own unit's (the unit-less regiment adds 0).
    CHECK(pair[0] == OrgGrowthMen{600 + 700, 500 + 650});
    CHECK(pair[1] == OrgGrowthMen{600, 500});
    CHECK(pair[3] == OrgGrowthMen{});
    // Brigade 60: its one unit-less regiment.
    CHECK(army.orgs[5].men == 999);
    CHECK(army.orgs[5].f14 == 999);
    CHECK(army.orgs[5].f23 == 0);
    CHECK(army.orgs[5].f24 == 0);
    CHECK(pair[5] == OrgGrowthMen{});
    // Brigade 70: no regiments, untouched after its unit's write.
    CHECK(army.orgs[6].men == 1200);
    CHECK(army.orgs[6].f14 == 1100);
    CHECK(army.orgs[6].f23 == 5);
    CHECK(army.orgs[6].f24 == 1);
    CHECK(pair[6] == OrgGrowthMen{1200, 1100});
    // Brigade 80: (2 + 3) / 2 = 2.5 rounds away from zero (00475250).
    CHECK(army.orgs[7].f23 == 3);
    CHECK(army.orgs[7].f14 == 170);
    CHECK(pair[7] == OrgGrowthMen{200, 170});

    // At scale 2 nothing aggregates.
    const std::vector<OrgGrowthMen> pair2 = writeBackUnits(level2, s, 2);
    CHECK(level2.orgs[0].men == 2000);
    CHECK(level2.orgs[0].f14 == 1000);
    CHECK(level2.orgs[0].f23 == 9);
    CHECK(pair2[0] == OrgGrowthMen{1400, 1000});
}

TEST_CASE("corpus: an unplayed McDl battle's write-back matches writeback_corpus.py --model",
          "[stage41][writeback][corpus]") {
    // writeback_corpus.py --model (2026-12-04): against the file, MCDL1 changes f24 on 42 orgs and
    // MCDL4H (5 reinforcements) on 34; no f13, f14 or f23 changes. Brigade 1095 (Campbell's, unit 1008,
    // 1400 men) takes its four regiments' sums and OR: their units 1006, 1007, 1009 and 1014 hold
    // 296 + 337 + 323 + 167 = 1123 men, as their f13 (MCDL1.UDT; pins-writeback §3 says the regiments
    // have no unit, which the file contradicts). Unit 1008's men are lost to f13/f14 (§3, §9), and
    // to the pair, which covers the same rows (DEVIATION #206).
    const std::filesystem::path root = test::corpusDataRoot() / "CWG2DATA";
    if (!std::filesystem::exists(root)) SKIP("game data not present at " + root.string());
    const GameDataPaths paths{root};
    for (const auto& [stem, f24Changes] : {std::pair<std::string, int>{"MCDL1", 42}, {"MCDL4H", 34}}) {
        CAPTURE(stem);
        const ScenarioSet set = loadScenarioSet(paths, paths.scenarioDir() / (stem + ".NSC"));
        REQUIRE(set.info.level == 3);
        BattleState state = buildBattleState(set);
        for (BattleUnit& u : state.units) u.menAtStart = u.men;  // lane A's seed (A1)
        for (BattleUnit& u : state.pendingReinforcements) u.menAtStart = u.men;
        const CampaignArmy file = seedArmy(set.roster);
        CampaignArmy army = file;
        const std::vector<OrgGrowthMen> pair = writeBackUnits(army, state, set.info.level);
        std::map<std::string, int> changed;
        for (size_t i = 0; i < army.orgs.size(); ++i) {
            changed["f13"] += army.orgs[i].men != file.orgs[i].men;
            changed["f14"] += army.orgs[i].f14 != file.orgs[i].f14;
            changed["f23"] += army.orgs[i].f23 != file.orgs[i].f23;
            changed["f24"] += army.orgs[i].f24 != file.orgs[i].f24;
        }
        CHECK(changed == std::map<std::string, int>{{"f13", 0}, {"f14", 0}, {"f23", 0}, {"f24", f24Changes}});
        if (stem != "MCDL1") continue;
        size_t b = 0;
        while (b < army.orgs.size() && army.orgs[b].id != 1095) ++b;
        REQUIRE(b < army.orgs.size());
        CHECK(army.orgs[b].men == 1123);
        CHECK(army.orgs[b].f14 == 1123);
        CHECK(army.orgs[b].f23 == 0);
        CHECK(army.orgs[b].f24 == 1);  // the file's is 0
        CHECK(file.orgs[b].f24 == 0);
        CHECK(pair[b] == OrgGrowthMen{1123, 1123});
    }
}
