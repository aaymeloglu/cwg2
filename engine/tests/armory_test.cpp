// Stage 42 (docs/superpowers/plans/2026-12-05-stage42-armory.md), lane A: the Armory's logic
// (re/export/stage42-evidence/pins-armory-logic.md, "AL").
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <filesystem>
#include <string>
#include <vector>

#include "combat_test_util.h"
#include "corpus_util.h"
#include "rules_test_util.h"
#include "spread_fixture_text.h"

#include "gamedata/game_set.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/scenario.h"
#include "gamedata/turn_schedule.h"
#include "rules/armory.h"
#include "rules/battle_state.h"
#include "rules/campaign_army.h"
#include "rules/campaign_growth.h"
#include "rules/campaign_run.h"
#include "rules/campaign_writeback.h"

using namespace cwg2;
using namespace cwg2::rules_test;

namespace {

std::filesystem::path corpusRoot() { return test::corpusDataRoot() / "CWG2DATA"; }
bool haveCorpus() { return std::filesystem::exists(corpusRoot()); }

}  // namespace

// --- A1: 004704a0's year (AL §3) -----------------------------------------------------------------

TEST_CASE("yearIndexAtTurn walks STONES across Dec 31 1862 and keeps BULL1 in 1861", "[stage42][corpus]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());
    const GameDataPaths paths{corpusRoot()};
    // Every STONES .SCF: fmonth=11 fday=30 fyear=1 ftime=4 (Dec 31 1862, slot 4) over TURNTIME's 29
    // slots, 81 turns. Turn t sits at slot 4 + t - 1, so the first day boundary is turn 26: slot 29
    // wraps, day 31 reaches December's 31 and the month passes 11.
    for (const char* stem : {"STONES1", "STONES2", "STONES3H", "STONES4", "STONES5"}) {
        INFO(stem);
        const ScenarioInfo info = loadScenarioInfo(paths.scenarioDir() / (std::string(stem) + ".SCF"));
        REQUIRE(battleTurnCount(paths, info) == 81);
        CHECK(yearIndexAtTurn(paths, info, 1) == 1);
        CHECK(yearIndexAtTurn(paths, info, 25) == 1);
        CHECK(yearIndexAtTurn(paths, info, 26) == 2);
        CHECK(yearIndexAtTurn(paths, info, 81) == 2);
    }
    // BULL1: July 21 1861, ftime 8, 48 turns, one day boundary and no month end.
    const ScenarioInfo bull = loadScenarioInfo(paths.scenarioDir() / "BULL1.SCF");
    for (const int turn : {1, 22, 48}) CHECK(yearIndexAtTurn(paths, bull, turn) == 0);
}

// --- A3: the stock, lists, cards and prices against capture 47 (AL §12) ----------------------------

namespace {

struct Bull1 {
    ScenarioSet set;
    SpreadTable weaponTable, unitTypes;
    std::vector<CompactWeapon> weapons;
};

Bull1 loadBull1(const GameDataPaths& paths) {
    Bull1 b;
    b.set = loadScenarioSet(paths, findScenarioManifestByStem(paths, "BULL1"));
    b.weaponTable = loadSpreadTable(paths.spreadDir() / "WEAPON.TXT");
    b.unitTypes = loadSpreadTable(paths.spreadDir() / "UNITTYPE.TXT");
    b.weapons = compactWeapons(b.weaponTable);
    return b;
}

// Every .UDT row's org (+0x08, the last org with the id), as 004ae240 walks the whole unit table.
std::vector<int> unitOrgIndices(const Roster& roster) {
    const auto last = lastOrgIndexById(roster.orgs);
    std::vector<int> out;
    for (const UnitRecord& u : roster.units) {
        const auto it = last.find(u.orgNodeId);
        out.push_back(it == last.end() ? -1 : it->second);
    }
    return out;
}

int orgNamed(const std::vector<OrgRecord>& orgs, const std::string& name) {
    for (size_t i = 0; i < orgs.size(); ++i)
        if (orgs[i].name == name) return int(i);
    return -1;
}

// Capture 47 (BULL1, Confederate, 1861, Bonham's Bde): the twelve cards' "Avail:" in grid order, the
// trade-in for US '55-Hrprs Ferry (card 10, $188518 in red) and its full supply ($14883).
void checkCapture47(const Bull1& b, const std::vector<OrgRecord>& orgs) {
    const std::vector<int> stock = armoryStock(orgs, b.weapons, b.unitTypes, /*side=*/0, /*yearIndex=*/0);
    const int bonham = orgNamed(orgs, "Bonham's Bde");
    REQUIRE(bonham >= 0);
    const OrgRecord& brigade = orgs[size_t(bonham)];
    const std::vector<int> cards = armoryCards(brigade, stock, b.weapons);
    REQUIRE(cards.size() >= 12);
    std::vector<int> avail;
    for (size_t k = 0; k < 12; ++k) avail.push_back(stock[size_t(cards[k])]);
    CHECK(avail == std::vector<int>{13, 10, 8, 1, 10, 2, 2, 6, 5, 4, 7, 10});
    CHECK(cards[0] == armoryCurrentWeapon(brigade, b.weapons));  // .69 Farmer SB Musket
    const int us55 = cards[10];
    CHECK(cellStringAt(b.weaponTable, b.weapons[size_t(us55)].tableRow, findColumn(b.weaponTable, "Weapon Name"), "") ==
          "US '55-Hrprs Ferry");
    CHECK(armoryTradeIn(brigade, us55, b.weapons) == -188518);
    CHECK(armoryFullSupplyCost(brigade, us55, b.weapons) == 14883);
}

}  // namespace

TEST_CASE("the Armory reproduces capture 47 from BULL1's own files", "[stage42][corpus]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());
    const GameDataPaths paths{corpusRoot()};
    const Bull1 b = loadBull1(paths);
    REQUIRE(b.set.info.level == 2);

    SECTION("004ae240's marks over the .UDT") {
        std::vector<OrgRecord> orgs = b.set.roster.orgs;
        armoryFightMarks(orgs, unitOrgIndices(b.set.roster), b.set.info.level);
        checkCapture47(b, orgs);
        // The chain of command reaches Bonham's Bde, and the infantry filter lists the 13 brigades.
        const int bonham = orgNamed(orgs, "Bonham's Bde");
        const std::vector<int> infantry = armoryBrigades(orgs, b.unitTypes, 0, -1, ArmoryFilter::kInfantry);
        CHECK(infantry.size() == 13);
        CHECK(std::find(infantry.begin(), infantry.end(), bonham) != infantry.end());
        bool reached = false;
        for (const int corps : armoryCorps(orgs, 0))
            for (const int div : armoryDivisions(orgs, corps)) {
                const auto chain = armoryBrigades(orgs, b.unitTypes, 0, div, ArmoryFilter::kChain);
                reached = reached || std::find(chain.begin(), chain.end(), bonham) != chain.end();
            }
        CHECK(reached);
    }
    SECTION("rebuildFightFlags over the built battle gives the same marks") {
        std::vector<OrgRecord> orgs = b.set.roster.orgs;
        rebuildFightFlags(orgs, buildBattleState(b.set), b.set.info.level);
        checkCapture47(b, orgs);
    }
}

namespace {

// UNITTYPE ids by class: 1001 Infantry (1), 1003 Specialist (3), 1004 Cavalry (5), 1006 Artillery (7).
SpreadTable listUnitTypes() {
    SpreadTable t;
    t.header = {"ID", "Description", "class"};
    t.rows = {{"1001", "Infantry", "1"}, {"1003", "Specialist", "3"}, {"1004", "Cavalry", "5"},
              {"1006", "Artillery", "7"}};
    return t;
}

OrgRecord listOrg(int id, int level, std::array<int, 3> ancestors, int f24 = 0, int type = 1001, int side = 0) {
    OrgRecord o;
    o.id = id;
    o.orgLevel = level;
    o.corpsOrgId = ancestors[0];
    o.divisionOrgId = ancestors[1];
    o.brigadeOrgId = ancestors[2];
    o.f24 = f24;
    o.unitTypeId = type;
    o.side = side;
    o.men = 100;
    return o;
}

// Corps 100 -> division 110 -> brigades 120 (fought), 130 (not), 140 (artillery, fought); corps 200
// -> division 210 -> brigade 220 (not fought); a Union corps 300 -> 310 -> 320 (fought); then fought
// cavalry 150 and specialist 160 brigades under division 110.
std::vector<OrgRecord> listOrgs() {
    return {listOrg(100, 0, {100, kNoneId, kNoneId}),
            listOrg(110, 1, {100, 110, kNoneId}),
            listOrg(120, 2, {100, 110, 120}, 1),
            listOrg(130, 2, {100, 110, 130}, 0),
            listOrg(140, 2, {100, 110, 140}, 1, 1006),
            listOrg(200, 0, {200, kNoneId, kNoneId}),
            listOrg(210, 1, {200, 210, kNoneId}),
            listOrg(220, 2, {200, 210, 220}, 0),
            listOrg(300, 0, {300, kNoneId, kNoneId}, 0, 1001, 1),
            listOrg(310, 1, {300, 310, kNoneId}, 0, 1001, 1),
            listOrg(320, 2, {300, 310, 320}, 1, 1001, 1),
            listOrg(150, 2, {100, 110, 150}, 1, 1004),
            listOrg(160, 2, {100, 110, 160}, 1, 1003)};
}

CompactWeapon weapon(int id, int side, int type, int cost, int bulletCost, int avail1861) {
    CompactWeapon w;
    w.id = id;
    w.side = side;
    w.unitTypeId = type;
    w.cost = cost;
    w.bulletCost = bulletCost;
    w.avail = {avail1861, 0, 0, 0, 0};
    return w;
}

}  // namespace

TEST_CASE("the org lists keep only the side's fought brigades and their chain (004ae6f0/790/830)", "[stage42]") {
    const std::vector<OrgRecord> orgs = listOrgs();
    const SpreadTable types = listUnitTypes();
    CHECK(armoryCorps(orgs, 0) == std::vector<int>{0});  // corps 200 has no fought brigade
    CHECK(armoryCorps(orgs, 1) == std::vector<int>{8});
    CHECK(armoryDivisions(orgs, 0) == std::vector<int>{1});
    CHECK(armoryDivisions(orgs, 5).empty());
    CHECK(armoryBrigades(orgs, types, 0, 1, ArmoryFilter::kChain) == std::vector<int>{2, 4, 11, 12});
    CHECK(armoryBrigades(orgs, types, 0, 6, ArmoryFilter::kChain).empty());
    // The filters by class (jump table 0x4ae928): infantry 1, cavalry 5, specialist 3, artillery 7.
    CHECK(armoryBrigades(orgs, types, 0, -1, ArmoryFilter::kInfantry) == std::vector<int>{2});
    CHECK(armoryBrigades(orgs, types, 0, -1, ArmoryFilter::kCavalry) == std::vector<int>{11});
    CHECK(armoryBrigades(orgs, types, 0, -1, ArmoryFilter::kSpecialist) == std::vector<int>{12});
    CHECK(armoryBrigades(orgs, types, 0, -1, ArmoryFilter::kArtillery) == std::vector<int>{4});
    CHECK(armoryBrigades(orgs, types, 1, -1, ArmoryFilter::kInfantry) == std::vector<int>{10});
}

TEST_CASE("004ae240's marks: zeroed, then the unit's org at brigade scale or its brigade at regiment scale",
          "[stage42]") {
    // Brigade 120 with regiments 121 and 122; brigade 130 with regiment 131 and a unit of its own.
    std::vector<OrgRecord> orgs{listOrg(120, 2, {100, 110, 120}, 1), listOrg(121, 3, {100, 110, 120}, 1),
                                listOrg(122, 3, {100, 110, 120}, 1), listOrg(130, 2, {100, 110, 130}, 0),
                                listOrg(131, 3, {100, 110, 130}, 0), listOrg(140, 2, {100, 110, 140}, 1)};
    const std::vector<int> units{1, 4, 3, -1, 99};
    SECTION("brigade scale") {
        armoryFightMarks(orgs, units, 2);
        std::vector<int> f24;
        for (const OrgRecord& o : orgs) f24.push_back(o.f24);
        CHECK(f24 == std::vector<int>{0, 1, 0, 1, 1, 0});
    }
    SECTION("regiment scale") {
        armoryFightMarks(orgs, units, 3);
        std::vector<int> f24;
        for (const OrgRecord& o : orgs) f24.push_back(o.f24);
        CHECK(f24 == std::vector<int>{1, 0, 0, 1, 0, 0});  // 130's own unit marks nothing
    }
}

TEST_CASE("stock counts the side's fought brigades by type and takes the ceiling (004ae460)", "[stage42]") {
    const std::vector<OrgRecord> orgs = listOrgs();
    const SpreadTable types = listUnitTypes();
    // One fought Confederate brigade each of infantry (120), artillery (140) and cavalry (150); 130 and
    // 220 sat out.
    const std::vector<CompactWeapon> weapons{weapon(1, 0, 1001, 8, 1, 70), weapon(2, 0, 1006, 50, 5, 150),
                                             weapon(3, 1, 1001, 8, 1, 100), weapon(4, 0, 1004, 9, 1, 100),
                                             weapon(5, 0, 1001, 9, 1, 0)};
    CHECK(armoryStock(orgs, weapons, types, 0, 0) == std::vector<int>{1, 2, 0, 1, 0});  // 0.7 -> 1, 1.5 -> 2
    CHECK(armoryStock(orgs, weapons, types, 1, 0) == std::vector<int>{0, 0, 1, 0, 0});
    CHECK(armoryStock(orgs, weapons, types, 0, 1) == std::vector<int>{0, 0, 0, 0, 0});  // 1862 column 0
}

TEST_CASE("the cards list the type's weapons in stock, and the current weapon at any stock (004cde90)",
          "[stage42]") {
    OrgRecord brigade = listOrg(120, 2, {100, 110, 120}, 1);
    brigade.weaponId = 5;
    const std::vector<CompactWeapon> weapons{weapon(1, 0, 1001, 8, 1, 70), weapon(2, 0, 1006, 50, 5, 150),
                                             weapon(3, 1, 1001, 8, 1, 100), weapon(4, 0, 1001, 9, 1, 100),
                                             weapon(5, 0, 1001, 9, 1, 0)};
    // Weapon 3 is Union, 2 another type, 4 out of stock; 5, the current one, has none either.
    CHECK(armoryCards(brigade, {1, 2, 4, 0, 0}, weapons) == std::vector<int>{0, 4});
    CHECK(armoryCurrentWeapon(brigade, weapons) == 4);
}

TEST_CASE("a purchase: 681 mid-battle, 220 below zero, exactly zero allowed; f4 and the stock move (004cf560)",
          "[stage42]") {
    const std::vector<CompactWeapon> weapons{weapon(1, 0, 1001, 8, 1, 70), weapon(2, 0, 1001, 20, 2, 70)};
    OrgRecord brigade = listOrg(120, 2, {100, 110, 120}, 1);
    brigade.weaponId = 1;
    brigade.men = 100;  // trade-in to weapon 2: (8 - 20) x 100 = -1200
    std::vector<int> stock{3, 2};
    REQUIRE(armoryTradeIn(brigade, 1, weapons) == -1200);
    CHECK(armoryFullSupplyCost(brigade, 1, weapons) == 200);

    int money = 5000;
    CHECK(armoryPurchase(brigade, 1, stock, money, weapons, /*midBattle=*/true) == ArmoryPurchase::kRefusedMidBattle);
    money = 1199;
    CHECK(armoryPurchase(brigade, 1, stock, money, weapons, false) == ArmoryPurchase::kRefusedFunds);
    CHECK(money == 1199);
    CHECK(brigade.weaponId == 1);
    CHECK(stock == std::vector<int>{3, 2});

    money = 1200;
    CHECK(armoryPurchase(brigade, 1, stock, money, weapons, false) == ArmoryPurchase::kDone);
    CHECK(money == 0);
    CHECK(brigade.weaponId == 2);
    CHECK(stock == std::vector<int>{4, 1});
    // Back to weapon 1: a refund of 1200, and buying the current weapon nets the stock to itself.
    CHECK(armoryPurchase(brigade, 0, stock, money, weapons, false) == ArmoryPurchase::kDone);
    CHECK(money == 1200);
    CHECK(stock == std::vector<int>{3, 2});
    CHECK(armoryPurchase(brigade, 0, stock, money, weapons, false) == ArmoryPurchase::kDone);
    CHECK(money == 1200);
    CHECK(stock == std::vector<int>{3, 2});
}

// --- A4: dismissal (AL §6, plan ruling 3) ----------------------------------------------------------

namespace {

SpreadTable dismissUnitTypes() {
    SpreadTable t;
    t.header = {"ID", "class", "Branch"};
    t.rows = {{"1001", "1", "1001"}};
    return t;
}

LeaderRecord dismissLeader(int id, int rankId) {
    LeaderRecord l;
    l.id = id;
    l.rankId = rankId;
    l.branchId = 1001;
    l.u6 = l.u7 = l.u8 = 60;
    return l;
}

OrgRecord dismissOrg(int id, int level, std::array<int, 3> ancestors, int commander) {
    OrgRecord o = listOrg(id, level, ancestors, 1);
    o.leaderId = o.u18 = commander;
    o.weaponId = 501;
    return o;
}

// A parked battle over hand-built orgs and leaders, the army seeded from the same records (army index
// == state index), one unit in each brigade.
// One unit in each org of `unitOrgIds`, at scenario level `level`.
CampaignRun parkedRunWithUnits(std::vector<OrgRecord> orgs, std::vector<LeaderRecord> leaders,
                               const std::vector<int>& unitOrgIds, int level, uint32_t seed = 7) {
    std::vector<UnitRecord> units;
    int id = 1;
    for (const int orgId : unitOrgIds) {
        const auto o = std::find_if(orgs.begin(), orgs.end(), [&](const OrgRecord& r) { return r.id == orgId; });
        REQUIRE(o != orgs.end());
        UnitRecord u = makeUnit(id, 0, 100 + id, 0, 1001);
        u.orgNodeId = orgId;
        u.leaderId = o->leaderId;
        u.weaponId = 501;
        units.push_back(u);
        ++id;
    }
    ScenarioSet set;
    set.roster = resolveRoster(units, leaders, orgs, dismissUnitTypes(), makeWeapons());
    set.branches = test::infantryBranchTable();
    set.ranks = test::shippedRankTable();
    set.info.level = level;
    CampaignRun run;
    run.army = seedArmy(set.roster);
    run.endedBattle = EndedBattle{buildBattleState(set), StdRng(seed),
                                  InterludeInputs{level, set.branches, set.ranks, 0, 0}, {}, 0};
    return run;
}

CampaignRun parkedRun(std::vector<OrgRecord> orgs, std::vector<LeaderRecord> leaders, uint32_t seed = 7,
                      int unitlessOrgId = kNoneId) {
    std::vector<int> unitOrgIds;
    for (const OrgRecord& o : orgs)
        if (o.orgLevel == 2 && o.id != unitlessOrgId) unitOrgIds.push_back(o.id);
    return parkedRunWithUnits(std::move(orgs), std::move(leaders), unitOrgIds, 2, seed);
}

// Corps 100 (5100, a General: inside the Confederate corps band 1005..1007, so tier 5 would take
// him were he free) over brigade 120 (5120). No pool, no division: the chain reaches the mint.
CampaignRun lonelyCorps(uint32_t seed = 7) {
    return parkedRun({dismissOrg(100, 0, {100, kNoneId, kNoneId}, 5100), dismissOrg(120, 2, {100, kNoneId, 120}, 5120)},
                     {dismissLeader(5100, 1006), dismissLeader(5120, 1008)}, seed);
}

}  // namespace

TEST_CASE("a dismissal that reaches the mint: never the incumbent, one roll(0,19) from the parked Rng, f18 kept",
          "[stage42]") {
    CampaignRun run = lonelyCorps();
    StdRng expected = run.endedBattle->rng;
    const int portrait = expected.roll(0, 19);
    REQUIRE(armoryCanDismiss(run, 0, /*midBattle=*/false));
    CHECK_FALSE(armoryCanDismiss(run, 0, /*midBattle=*/true));
    REQUIRE(armoryDismiss(run, 0));

    REQUIRE(run.army.leaders.size() == 3);
    const LeaderRecord& mint = run.army.leaders[2];
    CHECK(mint.minted);
    CHECK(mint.portraitGfxId == portrait);
    CHECK(run.endedBattle->rng.serializeState() == expected.serializeState());
    CHECK(run.army.orgs[0].leaderId == mint.id);  // tier 5 skipped 5100: his commander slot references him
    CHECK(run.army.orgs[0].u18 == 5100);          // 00463600 never writes f18
    CHECK(run.army.orgs[1].leaderId == 5120);
    CHECK(run.report.orgDeltas.size() == 2);
    CHECK(run.report.orgDeltas[0].dismissed);
    CHECK(run.report.leaderDeltas.size() == 3);  // the ratings box indexes the mint's row

    // The gate: once per org per interlude, and never without a parked battle.
    CHECK_FALSE(armoryCanDismiss(run, 0, false));
    CHECK_FALSE(armoryDismiss(run, 0));
    CHECK(run.army.leaders.size() == 3);
    CHECK(armoryCanDismiss(run, 1, false));
    CHECK_FALSE(armoryCanDismiss(run, -1, false));
    CHECK_FALSE(armoryCanDismiss(run, 2, false));
    run.endedBattle.reset();
    CHECK_FALSE(armoryCanDismiss(run, 1, false));
    CHECK_FALSE(armoryDismiss(run, 1));
}

TEST_CASE("a dismissal from the pool draws nothing, and leaves an empty f18 empty", "[stage42]") {
    std::vector<OrgRecord> orgs{dismissOrg(100, 0, {100, kNoneId, kNoneId}, 5100),
                                dismissOrg(120, 2, {100, kNoneId, 120}, 5120)};
    orgs[0].leaderPool = {5101, kNoneId, kNoneId, kNoneId};
    const bool emptyF18 = GENERATE(false, true);
    if (emptyF18) orgs[0].u18 = kNoneId;
    CampaignRun run =
        parkedRun(orgs, {dismissLeader(5100, 1006), dismissLeader(5101, 1007), dismissLeader(5120, 1008)});
    const std::string before = run.endedBattle->rng.serializeState();
    REQUIRE(armoryDismiss(run, 0));
    CHECK(run.endedBattle->rng.serializeState() == before);
    CHECK(run.army.orgs[0].leaderId == 5101);
    CHECK(run.army.orgs[0].leaderPool[0] == kNoneId);
    CHECK(run.army.orgs[0].u18 == (emptyF18 ? kNoneId : 5100));  // 00463600 never writes f18
    CHECK(run.army.leaders.size() == 3);
}

TEST_CASE("a dismissal skips the incumbent at tier 2 too: his home org is the dismissing org (4635ba)",
          "[stage42]") {
    // 5110 commands division 110 and, listed earlier, brigade 120 under it: the last naming org,
    // 110, is his home, so tier 2 does not promote him from 120 into 110.
    CampaignRun run = parkedRun(
        {dismissOrg(120, 2, {100, 110, 120}, 5110), dismissOrg(110, 1, {100, 110, kNoneId}, 5110)},
        {dismissLeader(5110, 1007)});
    REQUIRE(armoryDismiss(run, 1));
    CHECK(run.army.orgs[1].leaderId != 5110);
    CHECK(run.army.leaders.size() == 2);
    CHECK(run.army.leaders[1].minted);
}

namespace {

// Battle 1 of LEES2ND (Chance2h), parked with every unit's combat counter and its org's f23 at 10, so
// growth rolls, then the battle end and growth.
CampaignRun grownLees(const GameDataPaths& paths) {
    const ScenarioSet set = loadScenarioSet(paths, findScenarioManifestByStem(paths, "Chance2h"));
    CampaignRun run;
    run.army = seedArmy(set.roster);
    EndedBattle ended{buildBattleState(set), StdRng(1), InterludeInputs{set.info.level, set.branches, set.ranks, 0, 0},
                      {}, 0};
    for (auto* units : {&ended.state.units, &ended.state.pendingReinforcements})
        for (BattleUnit& u : *units) {
            u.combatCounter = 10;
            if (u.orgIdx >= 0 && size_t(u.orgIdx) < run.army.orgs.size()) run.army.orgs[size_t(u.orgIdx)].f23 = 10;
        }
    run.endedBattle = std::move(ended);
    closeEndedBattle(run);
    growEndedBattle(run);
    return run;
}

bool anyLeaderGrew(const InterludeReport& r) {
    return std::any_of(r.leaderDeltas.begin(), r.leaderDeltas.end(),
                       [](const LeaderDelta& d) { return d.u6 != 0 || d.u7 != 0 || d.u8 != 0; });
}

}  // namespace

TEST_CASE("growth's u6..u8 are mirrored into the parked state, so a re-fold changes nothing", "[stage42][corpus]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());
    CampaignRun run = grownLees(GameDataPaths{corpusRoot()});
    REQUIRE(anyLeaderGrew(run.report));  // otherwise the re-fold could not tell
    const CampaignArmy grown = run.army;
    foldBattleIntoArmy(run.army, run.endedBattle->state);
    CHECK(run.army == grown);
}

TEST_CASE("a dismissal after growth keeps growth's u6..u8", "[stage42][corpus]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());
    CampaignRun run = grownLees(GameDataPaths{corpusRoot()});
    REQUIRE(anyLeaderGrew(run.report));
    const CampaignArmy grown = run.army;
    // The first commanded corps on the run's side.
    int corps = -1;
    for (size_t i = 0; i < run.army.orgs.size() && corps < 0; ++i)
        if (run.army.orgs[i].orgLevel == 0 && run.army.orgs[i].side == run.side && run.army.orgs[i].leaderId != kNoneId)
            corps = int(i);
    REQUIRE(corps >= 0);
    REQUIRE(armoryDismiss(run, corps));
    CHECK(run.army.orgs[size_t(corps)].leaderId != grown.orgs[size_t(corps)].leaderId);
    for (size_t i = 0; i < grown.leaders.size(); ++i) {
        INFO(i);
        CHECK(run.army.leaders[i].u6 == grown.leaders[i].u6);
        CHECK(run.army.leaders[i].u7 == grown.leaders[i].u7);
        CHECK(run.army.leaders[i].u8 == grown.leaders[i].u8);
    }
}

// --- A2: the fight flags are rebuilt for the Armory between battles (AL §7) ------------------------

TEST_CASE("the battle end rebuilds the army's fight flags at brigade scale: a brigade that sat this battle "
          "out is unlisted",
          "[stage42]") {
    // Brigade 130 fought an earlier battle (its carried f24 is 1) but has no unit in this one.
    CampaignRun run = parkedRun({dismissOrg(100, 0, {100, kNoneId, kNoneId}, 5100),
                                 dismissOrg(120, 2, {100, kNoneId, 120}, 5120),
                                 dismissOrg(130, 2, {100, kNoneId, 130}, 5130)},
                                {dismissLeader(5100, 1006), dismissLeader(5120, 1008), dismissLeader(5130, 1008)}, 7,
                                /*unitlessOrgId=*/130);
    REQUIRE(run.army.orgs[2].f24 == 1);
    closeEndedBattle(run);
    CHECK(run.army.orgs[0].f24 == 0);
    CHECK(run.army.orgs[1].f24 == 1);
    CHECK(run.army.orgs[2].f24 == 0);
    CHECK(armoryBrigades(run.army.orgs, dismissUnitTypes(), 0, -1, ArmoryFilter::kInfantry) == std::vector<int>{1});
}

TEST_CASE("the battle end at regiment scale: zero, marks, 004ae1d0, then the brigade OR, in that order",
          "[stage42]") {
    // Brigade 120's unit is in regiment 121. Brigade 130 has a unit of its own and a regiment 131 with
    // none, which carries a stale f24 = 1. Brigade 140 fought an earlier battle and has no unit now.
    // - 120: the mark (its regiment's brigade) and the OR of 121 (004ae1d0 set it) give 1.
    // - 130: 004ae1d0 sets it for its own unit, then the OR of 131 (zeroed, unmarked) overwrites it with
    //   0, as 004ae0a0 does; with the OR first, or without the zeroing, it would read 1.
    // - 140: zeroed, nothing marks it.
    // A rebuild run after the write-back is caught on 121: the late zeroing wipes 004ae1d0's mark on it.
    CampaignRun run = parkedRunWithUnits(
        {dismissOrg(100, 0, {100, kNoneId, kNoneId}, 5100), dismissOrg(120, 2, {100, kNoneId, 120}, 5120),
         dismissOrg(121, 3, {100, kNoneId, 120}, 5121), dismissOrg(130, 2, {100, kNoneId, 130}, 5130),
         dismissOrg(131, 3, {100, kNoneId, 130}, 5131), dismissOrg(140, 2, {100, kNoneId, 140}, 5140)},
        {dismissLeader(5100, 1006), dismissLeader(5120, 1008), dismissLeader(5121, 1009), dismissLeader(5130, 1008),
         dismissLeader(5131, 1009), dismissLeader(5140, 1008)},
        /*unitOrgIds=*/{121, 130}, /*level=*/3);
    REQUIRE(run.army.orgs[4].f24 == 1);
    REQUIRE(run.army.orgs[5].f24 == 1);
    closeEndedBattle(run);
    std::vector<int> f24;
    for (const OrgRecord& o : run.army.orgs) f24.push_back(o.f24);
    CHECK(f24 == std::vector<int>{0, 1, 1, 0, 0, 0});
    CHECK(armoryBrigades(run.army.orgs, dismissUnitTypes(), 0, -1, ArmoryFilter::kInfantry) == std::vector<int>{1});
}

TEST_CASE("the mid-battle Armory's copy holds 0046c670's 004ae1d0 stores for a unit deleted in play (audit S1)",
          "[stage42]") {
    // Brigades 120 and 130 each have a unit. 120's leaves the board with 37 men (the port zeroes men and
    // keeps menAtRemoval, #172); 130's stays. The original's delete wrote 120's f14 = 37, f23 and f24
    // at the delete, which the Armory's strip and expanded block read.
    CampaignRun run = parkedRun({dismissOrg(100, 0, {100, kNoneId, kNoneId}, 5100),
                                 dismissOrg(120, 2, {100, kNoneId, 120}, 5120),
                                 dismissOrg(130, 2, {100, kNoneId, 130}, 5130)},
                                {dismissLeader(5100, 1006), dismissLeader(5120, 1008), dismissLeader(5130, 1008)});
    BattleState& state = run.endedBattle->state;
    REQUIRE(state.units.size() == 2);
    BattleUnit& gone = state.units[0];
    REQUIRE(gone.orgIdx == 1);
    gone.menAtRemoval = 37;
    gone.men = 0;
    gone.combatCounter = 6;
    gone.outcomeCode = kOutcomeExited;
    std::vector<OrgRecord> orgs = run.army.orgs;
    for (OrgRecord& o : orgs) o.f14 = 999;  // build-time values the stores must replace
    rebuildFightFlags(orgs, state, 2);
    recordMidBattleDeletes(orgs, state);
    CHECK(orgs[1].f14 == 37);
    CHECK(orgs[1].f23 == 6);
    CHECK(orgs[1].f24 == 1);
    CHECK(orgs[2].f14 == 999);  // still in play: no delete-time store
    CHECK(orgs[2].f24 == 1);    // 004ae240's mark
}
