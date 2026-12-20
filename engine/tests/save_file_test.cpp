#include <catch2/catch_test_macros.hpp>

#include <array>
#include <filesystem>
#include <functional>
#include <fstream>
#include <sstream>
#include <string>
#include <unordered_map>

#include "battle/battle_model.h"
#include "battle/battle_names.h"
#include "corpus_util.h"
#include "gamedata/roster.h"
#include "rules/ai_planner.h"
#include "rules/battle_state.h"
#include "rules_test_util.h"
#include "spread_fixture_text.h"
#include "shell/save_file.h"
#include "shell/battle_restore.h"
#include "rules/combat.h"
#include "rules/leader_replacement.h"
#include "rules/rng.h"

using namespace cwg2;
using cwg2::rules_test::idOnlyTable;
using cwg2::rules_test::makeUnit;
using cwg2::test::corpusDataRoot;

namespace {

// `sharedPoolLeader`: a third leader (7000) in both orgs' pools, with the lowest rank id. Org 200 is
// the last org naming him, so the scenario's +0x84 for him is 200.
ScenarioSet makeFixtureScenarioSet(bool sharedPoolLeader = false) {
    LeaderRecord commander;
    commander.id = 5000;
    commander.u6 = 11;
    commander.u7 = 22;
    commander.u8 = 33;
    commander.branchId = 1001;
    commander.rankId = 1008;
    LeaderRecord reserve;
    reserve.id = 6000;
    reserve.rankId = 1009;
    reserve.outOfAction = true;
    reserve.health = 80;  // a scenario-authored wound (.LDR f10)

    OrgRecord confedOrg;
    confedOrg.id = 100;
    confedOrg.side = 0;
    confedOrg.orgLevel = 2;
    confedOrg.unitTypeId = 9100;  // .ORG f3: a unit type no unit uses, Branch 1001
    confedOrg.corpsOrgId = 100;
    confedOrg.leaderId = 5000;
    confedOrg.u18 = 5000;
    confedOrg.leaderPool = {99999, 6000, 99999, 99999};
    OrgRecord unionOrg;
    unionOrg.id = 200;
    unionOrg.side = 1;
    unionOrg.orgLevel = 0;
    unionOrg.corpsOrgId = 200;
    std::vector<LeaderRecord> leaders{commander, reserve};
    if (sharedPoolLeader) {
        LeaderRecord shared;
        shared.id = 7000;
        shared.rankId = 1007;
        leaders.push_back(shared);
        confedOrg.leaderPool[0] = shared.id;
        unionOrg.leaderPool[0] = shared.id;
    }

    UnitRecord confed = makeUnit(/*id=*/1, /*side=*/0, /*hexId=*/505, /*arrivalTurn=*/0,
                                  /*unitTypeId=*/9001, /*movePoints=*/6, /*men=*/100, /*origMen=*/100);
    confed.orgNodeId = confedOrg.id;
    confed.leaderId = 5000;

    UnitRecord unionUnit = makeUnit(/*id=*/2, /*side=*/1, /*hexId=*/1010, /*arrivalTurn=*/0,
                                     /*unitTypeId=*/9001, /*movePoints=*/6, /*men=*/100, /*origMen=*/100);
    unionUnit.orgNodeId = unionOrg.id;

    UnitRecord reinforcement = makeUnit(/*id=*/3, /*side=*/1, /*hexId=*/1010, /*arrivalTurn=*/1,
                                         /*unitTypeId=*/9001, /*movePoints=*/6, /*men=*/50, /*origMen=*/50);
    reinforcement.orgNodeId = unionOrg.id;

    UnitRecord confed2 = makeUnit(/*id=*/4, /*side=*/0, /*hexId=*/606, /*arrivalTurn=*/0,
                                   /*unitTypeId=*/9001, /*movePoints=*/6, /*men=*/80, /*origMen=*/80);
    confed2.orgNodeId = confedOrg.id;
    confed2.attachedOrgId = confedOrg.id;  // .UDT f22: confedOrg's commander rides with it (T2d)

    ScenarioSet set;
    set.info.firstPlayer = 1;
    set.map.info.xsize = 12;
    set.map.info.ysize = 12;
    set.map.hexes.resize(144);
    SpreadTable unitTypes;
    unitTypes.header = {"ID", "Branch"};
    unitTypes.rows = {{"9100", "1001"}};
    set.roster = resolveRoster({confed, unionUnit, reinforcement, confed2}, leaders, {confedOrg, unionOrg},
                                unitTypes, idOnlyTable());
    set.branches = cwg2::test::infantryBranchTable();
    set.ranks = cwg2::test::shippedRankTable();
    return set;
}

BattleState makeFixtureState() { return buildBattleState(makeFixtureScenarioSet()); }

// restoreBattle's TILEINFO (the fixture map's uniform Grass tiles).
const TileInfoTable kFixtureTileInfo = rules_test::makeUniformTileInfo();

SaveGame makeFixtureSave() {
    SaveGame sg;
    sg.version = kSaveFormatVersion;
    sg.scenarioStem = "BULL1";
    sg.displayName = "MYSAVE1";
    sg.state = makeFixtureState();

    BattleUnit& confedUnit = sg.state.units[0];
    confedUnit.stat9 = 77;
    confedUnit.mp = 3;
    confedUnit.dugIn = true;
    confedUnit.fleeMode = 2;            // +0xe4 (Stage 44)
    confedUnit.fleeTargetHexId = 1923;  // +0xe8
    confedUnit.fired = true;
    confedUnit.outcomeCode = 2;
    confedUnit.historyStat = -6;
    confedUnit.attackedFromDir = {true, false, true, false, false, true};
    confedUnit.attachedOrgIdx = 1;    // not the scenario's (-1): version 3 stores it
    confedUnit.defensesThisTurn = 2;  // roster +0xcc

    sg.state.pendingReinforcements[0].men = 37;
    sg.state.pendingReinforcements[0].mp = 4;

    sg.state.moveUnit(0, 606);
    REQUIRE(sg.state.unitsAt(606) == std::vector<int>{2, 0});

    LossTotals& loss = sg.state.losses;
    loss.killed = {5, 3};
    loss.wounded = {2, 1};
    loss.surrendered = {1, 0};
    loss.deserted = {4, 2};
    loss.leadersLost = {1, 0};
    loss.supplyCaptured = {100, 50};
    loss.weaponCostCaptured = {200, 75};
    loss.leadersKilled = {1, 0};
    loss.leadersWounded = {0, 1};

    sg.state.turn = 3;
    sg.state.currentSide = 1;
    sg.state.firstPlayer = 1;
    sg.state.vpOwner[505] = 0;
    sg.state.vpOwner[1010] = 1;
    sg.state.origVp = {10, 0};
    sg.state.vpAccrued = {40, 25};
    sg.state.vpHexValue = {40, 25};
    sg.state.supplyPool = {9000, 3800};
    sg.state.moralePool = {7, -3};  // non-default, exercises a NEGATIVE value too (Task 8)
    sg.state.leaders[0].health = 42;
    sg.state.leaders[1].health = 50;
    sg.state.leaders[1].woundedThisBattle = true;  // a 0x67 No: 41..60, still in command, +0x90 clear (#48)
    sg.state.orgs[0].commanderIdx = 1;           // 00463600 moved the command to the reserve
    sg.state.orgs[0].poolIdx = {-1, -1, -1, -1};  // 004637e0 cleared his pool slot
    sg.state.leaders[1].outOfAction = false;      // mutable +0x90, flipped from its .LDR value
    sg.state.leaders[0].outOfAction = true;       // 00462cf0 set it when he was replaced
    sg.state.orgs[1].poolIdx = {0, -1, -1, -1};   // a saved pool that is not the scenario's
    deriveHomeOrgIds(sg.state);                   // +0x84, as the port's writers keep it (pins-writeback §6)

    sg.playerSide = 1;
    sg.night = true;
    sg.selectedUnit = 0;
    sg.state.aiControlled = {false, true};
    sg.rngState = StdRng(42).serializeState();
    sg.aiRngState = StdRng(43).serializeState();

    AiPlan plan;
    plan.globalStrategy = 1;
    AiOrder order1;
    order1.unitNum = 1;
    order1.action = AiAction::kAttack;
    order1.targetHex = 505;
    order1.groupIndex = 0;
    AiOrder order2;
    order2.unitNum = -1;
    order2.action = AiAction::kTerminator;
    order2.skipFlag = true;
    plan.orders = {order1, order2};
    AiGroup group;
    group.active = true;
    group.objectiveHex = 1010;
    group.posture = AiPosture::kRanged;
    group.order = AiGroupOrder::kAttack;
    group.phase0 = {1};
    plan.groups = {group};
    sg.aiPlans[1] = plan;  // side 0's plan stays nullopt -- exercises the optional path too

    return sg;
}

}  // namespace

TEST_CASE("round-trip fixpoint: write(parse(write(sg))) == write(sg) [INV]") {
    const SaveGame sg = makeFixtureSave();
    const std::string text1 = writeSaveText(sg);

    std::string err;
    const std::optional<SaveGame> parsed = parseSaveText(text1, &err);
    REQUIRE(parsed.has_value());
    CHECK(err.empty());

    const std::string text2 = writeSaveText(*parsed);
    CHECK(text1 == text2);  // [INV] the fixpoint tooth

    CHECK(*parsed == sg);
    // Per-side morale pool (Stage 10 Task 8, battle_state.h's own moralePool
    // citation): its own `moralepool=` key in the `[vp]` section, explicit
    // text check alongside the struct-equality check above (a NEGATIVE
    // fixture value, {7,-3}, so a writer that clamped to >=0 would fail here
    // too).
    CHECK(text1.find("moralepool=7,-3\n") != std::string::npos);
    CHECK(parsed->state.moralePool == std::array<int, 2>{7, -3});

    REQUIRE(parsed->state.units.size() == 3);
    REQUIRE(parsed->state.pendingReinforcements.size() == 1);
    REQUIRE(parsed->state.leaders.size() == 2);
    CHECK(parsed->state.units[0].stat9 == 77);
    REQUIRE_FALSE(parsed->aiPlans[0].has_value());
    REQUIRE(parsed->aiPlans[1].has_value());
    CHECK(parsed->aiPlans[1]->groups[0].posture == AiPosture::kRanged);

    REQUIRE(parsed->state.multiOccupantHexOrders().size() == 1);
    CHECK(parsed->state.multiOccupantHexOrders()[0].first == 606);
    CHECK(parsed->state.multiOccupantHexOrders()[0].second == std::vector<int>{2, 0});
    CHECK(parsed->state.unitsAt(606) == std::vector<int>{2, 0});
}

TEST_CASE("a selectedUnit of nullopt round-trips as unset, not 0 [INV]") {
    SaveGame sg = makeFixtureSave();
    sg.selectedUnit = std::nullopt;
    const std::string text = writeSaveText(sg);
    std::string err;
    const std::optional<SaveGame> parsed = parseSaveText(text, &err);
    REQUIRE(parsed.has_value());
    CHECK_FALSE(parsed->selectedUnit.has_value());
}

TEST_CASE("restore the opening VP independently of live totals", "[strategy171]") {
    ScenarioSet scenario = makeFixtureScenarioSet();
    scenario.info.vp = {0, 200};
    SaveGame save = makeFixtureSave();
    for (bool older : {false, true}) {
        CAPTURE(older);
        std::string text = writeSaveText(save);
        const std::string key = "orig_VP=10,0\n";
        const auto start = text.find(key);
        REQUIRE(start != std::string::npos);
        if (older) text.erase(start, key.size());
        std::string err;
        const auto parsed = parseSaveText(text, &err);
        INFO(err);
        REQUIRE(parsed);
        const auto restored = restoreBattle(*parsed, scenario, kFixtureTileInfo);
        CHECK(restored.model.state.vpHexValue == save.state.vpHexValue);
        CHECK(restored.model.state.origVp == (older ? std::array{0, 200} : save.state.origVp));
    }
}

TEST_CASE("the AI seats live in BattleState and survive save then restore under the same key and bytes") {
    for (const std::array<bool, 2> seats :
         {std::array{false, false}, std::array{false, true}, std::array{true, false}, std::array{true, true}}) {
        CAPTURE(seats[0], seats[1]);
        SaveGame sg = makeFixtureSave();
        sg.state.aiControlled = seats;
        const std::string text = writeSaveText(sg);
        // The pre-move writer's line, byte for byte: "aicontrolled=<0|1>,<0|1>".
        const std::string line = std::string("aicontrolled=") + (seats[0] ? "1" : "0") + "," + (seats[1] ? "1" : "0") + "\n";
        CHECK(text.find(line) != std::string::npos);
        std::string err;
        const auto parsed = parseSaveText(text, &err);
        INFO(err);
        REQUIRE(parsed);
        CHECK(parsed->state.aiControlled == seats);
        const auto restored = restoreBattle(*parsed, makeFixtureScenarioSet(), kFixtureTileInfo);
        CHECK(restored.model.state.aiControlled == seats);
    }
}

TEST_CASE("combat destruction stays off-board through save, restore and subsequent moves") {
    SaveGame save = makeFixtureSave();
    FixedRng rng(32767);
    // 00462a60 casualty resolution removes the zero-strength unit from its hex.
    save.state.units[0].men = 1;
    save.state.units[0].stat7 = 99;
    save.state.units[0].stat8 = 99;
    applyCasualtySeverity(save.state, 0, 0.5, nullptr, -1, false, {}, {}, rng);
    REQUIRE(save.state.units[0].men == 0);
    REQUIRE(save.state.unitsAt(606) == std::vector<int>{2});
    REQUIRE(save.state.hasValidUnitIndex());
    save.selectedUnit = 2;
    std::string err;
    const auto parsed = parseSaveText(writeSaveText(save), &err);
    INFO(err);
    REQUIRE(parsed);
    REQUIRE(*parsed == save);
    auto restored = restoreBattle(*parsed, makeFixtureScenarioSet(), kFixtureTileInfo);
    CHECK(restored.model.state == save.state);
    save.state.moveUnit(2, 707);
    restored.model.state.moveUnit(2, 707);
    CHECK(restored.model.state == save.state);
    CHECK(restored.model.state.unitsAt(606).empty());
}

TEST_CASE("save parsing rejects invalid versions, counts and runtime domains") {
    const auto source = writeSaveText(makeFixtureSave());
    const std::vector<std::pair<std::string, std::string>> corruptions = {
        {"version=10", "version=999"},
        {"currentplayer=1", "currentplayer=7"},
        {"first_player=1", "first_player=-4"},
        {"humanside=1", "humanside=8"},
        {"selectedunit=0", "selectedunit=99"},
        {"units=3", "units=-1"},
        {"units=3", "units=2147483647"},
        {"currentturn=3", "currentturn=garbage"},
        {"currentturn=3", "currentturn=0"},
        {"formation=0", "formation=9"},
        {"scenario=BULL1", "scenario=../BULL1"},
        {"name=MYSAVE1", "name=../OTHER"},
        {"orgs=2", "orgs=-1"},
        {"commanderidx=1", "commanderidx=9999"},
        {"orgidx=0", "orgidx=9999"},
        {"orgidx=0", "orgidx=2"},                          // one past the org table
        {"commanderidx=1", "commanderidx=2"},              // one past the leader table
        {"u18leaderidx=0", "u18leaderidx=2"},
        {"poolidx=0,-1,-1,-1", "poolidx=2,-1,-1,-1"},
        {"attachedorgidx=1", "attachedorgidx=2"},          // one past the org table
        {"defensesthisturn=2", "defensesthisturn=-1"},
    };
    for (const auto& [from, to] : corruptions) {
        INFO(to);
        auto text = source;
        const auto pos = text.find(from);
        REQUIRE(pos != std::string::npos);
        text.replace(pos, from.size(), to);
        std::string error;
        CHECK_FALSE(parseSaveText(text, &error));
        CHECK_FALSE(error.empty());
    }
}

// Stage 45: the numbered sections ("[unit 1]") are looked up through one index per record kind, not a
// scan of the file per record (a late-campaign load was quadratic). The lookup keeps IniDoc::section's
// answers: headers match without case, and a missing record is refused. A duplicate never reaches it.
TEST_CASE("numbered save sections: case-blind headers; a duplicate or a missing one is refused") {
    const SaveGame sg = makeFixtureSave();
    const std::string source = writeSaveText(sg);
    std::string error;

    std::string upper = source;
    const auto unit1 = upper.find("[unit 1]");
    REQUIRE(unit1 != std::string::npos);
    upper.replace(unit1, 8, "[UNIT 1]");
    const auto fromUpper = parseSaveText(upper, &error);
    INFO(error);
    REQUIRE(fromUpper.has_value());
    CHECK(*fromUpper == sg);

    // A second [unit 1] is refused before the lookup (the parser's duplicate-section check).
    const auto unit0 = source.find("[unit 0]");
    REQUIRE(unit0 != std::string::npos);
    const std::string body0 = source.substr(unit0 + 8, unit1 - (unit0 + 8));
    CHECK_FALSE(parseSaveText(source + "\n[unit 1]" + body0, &error));
    CHECK(error.find("duplicate") != std::string::npos);

    std::string missing = source;
    missing.replace(unit1, 8, "[unix 1]");
    CHECK_FALSE(parseSaveText(missing, &error));
    CHECK(error.find("unit 1") != std::string::npos);
}

TEST_CASE("shared restore validates references and complete RNG before publishing a battle") {
    const SaveGame valid = makeFixtureSave();
    REQUIRE_NOTHROW(restoreBattle(valid, makeFixtureScenarioSet(), kFixtureTileInfo));
    const std::vector<std::function<void(SaveGame&)>> corruptions = {
        [](auto& s) { s.state.units[0].rosterIndex = 9999; },
        [](auto& s) { s.state.units[0].rosterIndex = s.state.units[1].rosterIndex; },
        [](auto& s) { s.state.units[0].leaderIdx = 9999; },
        [](auto& s) { s.state.orgs[0].poolIdx[0] = 9999; },
        [](auto& s) { s.state.units[0].weaponIdx = 9999; },
        [](auto& s) { s.state.units[0].unitTypeIdx = 9999; },
        [](auto& s) { s.state.moveUnit(0, 9999); },
        [](auto& s) { s.state.pendingReinforcements.clear(); },
        [](auto& s) { s.aiPlans[1]->groups[0].phase0 = {9999}; },
        [](auto& s) { s.aiPlans[1]->orders[0].groupIndex = 9999; },
        [](auto& s) { s.rngState.clear(); },
        [](auto& s) { s.aiRngState = "garbage"; },
        [](auto& s) { s.rngState += " trailing junk"; },
        [](auto& s) { s.state.orgs[0].side = 1; },          // an authored org fact changed
        [](auto& s) { s.state.orgs[0].hasUnit = false; },   // another authored org fact
        [](auto& s) { s.state.orgs.pop_back(); },            // org table does not match the scenario
        [](auto& s) { s.state.units[0].orgIdx = 1; },        // unit moved to another org
        [](auto& s) { s.state.leaders[0].rankId = 1009; },   // an authored leader fact changed
        [](auto& s) { s.state.leaders[1].side ^= 1; },       // side is a load-time fact, not mutable
        [](auto& s) { s.state.leaders[0].u7 += 1; },         // play never writes u6/u7/u8 on a .LDR row
        [](auto& s) { s.state.leaders[0].id = 5001; },       // a stored id is a load-time fact
        [](auto& s) { s.state.leaders[0].id = kNoneId; },    // a version-2 leader carries its id
        [](auto& s) {                                        // a minted id the counter never gave
            LeaderState minted;
            minted.id = 40002;
            s.state.leaders.push_back(minted);
        },
    };
    for (size_t i = 0; i < corruptions.size(); ++i) {
        INFO("restore corruption " << i);
        SaveGame save = valid;
        corruptions[i](save);
        REQUIRE_THROWS_AS(restoreBattle(save, makeFixtureScenarioSet(), kFixtureTileInfo), std::runtime_error);
        CHECK(valid == makeFixtureSave());
    }
}

TEST_CASE("truncated save text fails to parse with a non-empty error [INV]") {
    const SaveGame sg = makeFixtureSave();
    const std::string full = writeSaveText(sg);
    const size_t cut = full.find("[unit 1]");
    REQUIRE(cut != std::string::npos);
    const std::string truncated = full.substr(0, cut);

    std::string err;
    const std::optional<SaveGame> parsed = parseSaveText(truncated, &err);
    CHECK_FALSE(parsed.has_value());
    CHECK_FALSE(err.empty());
}

TEST_CASE("a [stacks] entry naming a unit that isn't actually on that hex fails to "
          "parse with a non-empty error [INV]") {
    const SaveGame sg = makeFixtureSave();
    std::string text = writeSaveText(sg);

    const std::string original = "hex606=2,0";
    const std::string corrupted = "hex606=2,5";
    const size_t pos = text.find(original);
    REQUIRE(pos != std::string::npos);
    text.replace(pos, original.size(), corrupted);

    std::string err;
    const std::optional<SaveGame> parsed = parseSaveText(text, &err);
    CHECK_FALSE(parsed.has_value());
    CHECK_FALSE(err.empty());
}

TEST_CASE("an unknown key inside an existing section is tolerated (forward-compat) [INV]") {
    const SaveGame sg = makeFixtureSave();
    std::string text = writeSaveText(sg);
    const std::string marker = "\n[save]\n";
    const size_t pos = text.find(marker);
    REQUIRE(pos != std::string::npos);
    text.insert(pos + marker.size(), "afutureaddedkey=some value\n");

    std::string err;
    const std::optional<SaveGame> parsed = parseSaveText(text, &err);
    REQUIRE(parsed.has_value());
    CHECK(err.empty());
    CHECK(parsed->scenarioStem == sg.scenarioStem);
    CHECK(parsed->version == sg.version);
}

TEST_CASE("missing [save] section fails to parse [INV]") {
    const std::string text = "[session]\ncurrentturn=1\n";
    std::string err;
    const std::optional<SaveGame> parsed = parseSaveText(text, &err);
    CHECK_FALSE(parsed.has_value());
    CHECK_FALSE(err.empty());
}

TEST_CASE("looksLikeOriginalSav") {
    CHECK(looksLikeOriginalSav("savegame=tutor1.saf\nmaphex=tutor1.mhx\n"));
    CHECK_FALSE(looksLikeOriginalSav(writeSaveText(makeFixtureSave())));
    CHECK_FALSE(looksLikeOriginalSav("not even valid ini = this line has two equals = signs\n"));
    CHECK_FALSE(looksLikeOriginalSav(""));
}

TEST_CASE("[corpus] the real TUTOR1.SAV is recognized as an original save") {
    const std::filesystem::path root = corpusDataRoot();
    if (!std::filesystem::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const std::filesystem::path savPath = root / "CWG2DATA" / "SAVEGAME" / "TUTOR1.SAV";
    if (!std::filesystem::exists(savPath)) SKIP("no TUTOR1.SAV at " + savPath.string());

    std::ifstream in(savPath, std::ios::binary);
    REQUIRE(in.good());
    std::ostringstream buf;
    buf << in.rdbuf();

    CHECK(looksLikeOriginalSav(buf.str()));
}

TEST_CASE("writeSaveFile/loadSaveFile round-trip through the filesystem, Prefs::save's idiom") {
    const rules_test::TempDir tmp{"save_file"};
    const std::filesystem::path path = tmp / "sub" / "MYSAVE1.sav";  // exercises create_directories
    const SaveGame sg = makeFixtureSave();

    REQUIRE(writeSaveFile(path, sg));
    REQUIRE(std::filesystem::exists(path));

    std::string err;
    const std::optional<SaveGame> loaded = loadSaveFile(path, &err);
    REQUIRE(loaded.has_value());
    CHECK(err.empty());
    CHECK(writeSaveText(*loaded) == writeSaveText(sg));
}

TEST_CASE("Load validates movement order in the save and restores roster order in battle", "[stack101]") {
    const SaveGame sg = makeFixtureSave();
    REQUIRE(sg.state.unitsAt(606) == std::vector<int>{2, 0});  // [INV] fixture precondition

    const std::string text = writeSaveText(sg);
    std::string err;
    const std::optional<SaveGame> parsed = parseSaveText(text, &err);
    REQUIRE(parsed.has_value());

    ScenarioSet set = makeFixtureScenarioSet();
    CHECK(parsed->state.unitsAt(606) == std::vector<int>{2, 0});
    const BattleModel restored(std::move(set), parsed->state);
    CHECK(restored.state.unitsAt(606) == std::vector<int>{0, 2});
}

TEST_CASE("loadSaveFile on a missing path fails without throwing") {
    const rules_test::TempDir tmp{"save_file_missing"};
    std::string err;
    std::optional<SaveGame> loaded;
    REQUIRE_NOTHROW(loaded = loadSaveFile(tmp / "does_not_exist.sav", &err));
    CHECK_FALSE(loaded.has_value());
    CHECK_FALSE(err.empty());
}

namespace {
// The per-unit keys version 3 added (Stage 16 T2d); no version-1 or -2 writer emitted them.
bool isVersion3Key(const std::string& line) {
    return line.rfind("attachedorgidx=", 0) == 0 || line.rfind("defensesthisturn=", 0) == 0;
}

// A version-1 file as a pre-Stage-15 writer emitted it: no [org N] sections and none
// of the orgs=/orgidx=/id=/branchid=/rankid=/rankidx=/outofaction= keys.
std::string withoutStage15LeaderKeys(const std::string& text) {
    std::istringstream in(text);
    std::string line, out;
    bool inOrg = false;
    while (std::getline(in, line)) {
        if (!line.empty() && line.front() == '[') inOrg = line.rfind("[org ", 0) == 0;
        if (inOrg) continue;
        if (line == "version=" + std::to_string(kSaveFormatVersion)) line = "version=1";
        bool dropped = isVersion3Key(line);
        for (const char* key : {"orgs=", "orgidx=", "id=", "branchid=", "rankid=", "rankidx=", "outofaction="})
            dropped = dropped || line.rfind(key, 0) == 0;
        if (!dropped) out += line + "\n";
    }
    return out;
}

// A version-1 file as the interim Stage 15 writer emitted it: the org table, but no
// leader id= and the since-removed leaderpoolidx= (per unit) and assigned= (per leader).
std::string asInterimVersion1(const std::string& text) {
    std::istringstream in(text);
    std::string line, out, section;
    while (std::getline(in, line)) {
        if (!line.empty() && line.front() == '[') section = line;
        if (line == "version=" + std::to_string(kSaveFormatVersion)) line = "version=1";
        const bool leader = section.rfind("[leader ", 0) == 0;
        if ((leader && line.rfind("id=", 0) == 0) || isVersion3Key(line)) continue;
        out += line + "\n";
        if (line.rfind("orgidx=", 0) == 0) out += "leaderpoolidx=1,0\n";
        if (leader && line.rfind("health=", 0) == 0) out += "assigned=1\n";
    }
    return out;
}
}  // namespace

TEST_CASE("org table, unit org and leader chain fields round-trip [INV]", "[stage15][save]") {
    const SaveGame sg = makeFixtureSave();
    const std::string text = writeSaveText(sg);
    CHECK(text.find("orgs=2\n") != std::string::npos);
    CHECK(text.find("[org 0]\n") != std::string::npos);
    CHECK(text.find("commanderidx=1\n") != std::string::npos);
    CHECK(text.find("poolidx=-1,-1,-1,-1\n") != std::string::npos);
    CHECK(text.find("orgidx=0\n") != std::string::npos);
    CHECK(text.find("rankidx=7\n") != std::string::npos);
    std::string err;
    const auto parsed = parseSaveText(text, &err);
    INFO(err);
    REQUIRE(parsed);
    CHECK(*parsed == sg);
    CHECK(parsed->state.orgs == sg.state.orgs);
    CHECK(parsed->state.leaders[0].rankId == 1008);
    CHECK(parsed->state.leaders[1].rankIdx == 8);
    CHECK(parsed->state.leaders[1].id == 6000);
    const RestoredBattle restored = restoreBattle(*parsed, makeFixtureScenarioSet(), kFixtureTileInfo);
    CHECK(restored.model.state.orgs == sg.state.orgs);
    CHECK(restored.model.state.units[0].orgIdx == sg.state.units[0].orgIdx);
    for (size_t i = 0; i < sg.state.leaders.size(); ++i) {
        INFO("leader " << i);
        CHECK(restored.model.state.leaders[i].outOfAction == sg.state.leaders[i].outOfAction);
        CHECK(restored.model.state.leaders[i].health == sg.state.leaders[i].health);
        CHECK(restored.model.state.leaders[i].woundedThisBattle == sg.state.leaders[i].woundedThisBattle);
    }
}

TEST_CASE("a save holding a minted leader restores [RE 00462f90 appends to g_LeaderTable]", "[stage15][save]") {
    SaveGame sg = makeFixtureSave();
    LeaderState minted;
    minted.id = 40001;  // 0041de30: side 0's counter, max(40000, 6000) + 1
    // Not the mint's 50/50/50: a re-saved version-1 file keeps the old port's copied values.
    minted.u6 = 11;
    minted.u7 = 22;
    minted.u8 = 33;
    sg.state.leaders.push_back(minted);
    sg.state.units[0].leaderIdx = int(sg.state.leaders.size()) - 1;
    std::string err;
    const auto parsed = parseSaveText(writeSaveText(sg), &err);
    INFO(err);
    REQUIRE(parsed);
    const RestoredBattle restored = restoreBattle(*parsed, makeFixtureScenarioSet(), kFixtureTileInfo);
    CHECK(restored.model.state.leaders.size() == 3);
}

TEST_CASE("a version-1 save without leader ids takes the scenario's ids and replays the mint counter "
          "[RE 0041de30]", "[stage15][save]") {
    SaveGame sg = makeFixtureSave();
    sg.version = 1;
    LeaderState minted;
    sg.state.leaders.push_back(minted);
    sg.state.leaders.push_back(minted);
    for (LeaderState& l : sg.state.leaders) l.id = kNoneId;  // no id= key in the file
    const RestoredBattle restored = restoreBattle(sg, makeFixtureScenarioSet(), kFixtureTileInfo);
    const auto& leaders = restored.model.state.leaders;
    REQUIRE(leaders.size() == 4);
    CHECK(leaders[0].id == 5000);
    CHECK(leaders[1].id == 6000);
    CHECK(leaders[2].id == 40001);  // side 0: max(40000, 6000) + 1
    CHECK(leaders[3].id == 40002);
}

TEST_CASE("a version-1 save with an org table loads unseeded; its removed keys are ignored", "[stage15][save]") {
    const SaveGame sg = makeFixtureSave();
    const std::string text = asInterimVersion1(writeSaveText(sg));
    REQUIRE(text.find("version=1\n") != std::string::npos);
    REQUIRE(text.find("leaderpoolidx=1,0\n") != std::string::npos);
    REQUIRE(text.find("assigned=1\n") != std::string::npos);
    std::string err;
    const auto parsed = parseSaveText(text, &err);
    INFO(err);
    REQUIRE(parsed);
    CHECK(parsed->version == 1);
    CHECK(parsed->state.leaders[0].id == kNoneId);
    const RestoredBattle restored = restoreBattle(*parsed, makeFixtureScenarioSet(), kFixtureTileInfo);
    CHECK(restored.model.state.orgs == sg.state.orgs);  // the saved org table, not the scenario's
    CHECK(restored.model.state.leaders == sg.state.leaders);
    std::vector<BattleUnit> expected = sg.state.units;  // a version-1 unit: the scenario's attached org, 0 defenses
    for (size_t i = 0; i < expected.size(); ++i) {
        expected[i].attachedOrgIdx = makeFixtureState().units[i].attachedOrgIdx;
        expected[i].defensesThisTurn = 0;
    }
    CHECK(restored.model.state.units == expected);
}

TEST_CASE("a version-2 save without an org table is not seeded and is rejected", "[stage15][save]") {
    std::string noOrgs = withoutStage15LeaderKeys(writeSaveText(makeFixtureSave()));
    noOrgs.replace(noOrgs.find("version=1\n"), 10, "version=2\n");
    std::string err;
    const auto parsed = parseSaveText(noOrgs, &err);
    INFO(err);
    REQUIRE(parsed);
    CHECK_THROWS_AS(restoreBattle(*parsed, makeFixtureScenarioSet(), kFixtureTileInfo), std::runtime_error);
}

TEST_CASE("a version-2 save that keeps its leader ids but has no org table is rejected for the org table",
          "[stage15][save]") {
    std::istringstream in(writeSaveText(makeFixtureSave()));
    std::string line, noOrgs;
    bool inOrg = false;
    while (std::getline(in, line)) {
        if (!line.empty() && line.front() == '[') inOrg = line.rfind("[org ", 0) == 0;
        if (inOrg || line.rfind("orgs=", 0) == 0 || line.rfind("orgidx=", 0) == 0 || isVersion3Key(line)) continue;
        noOrgs += line + "\n";
    }
    noOrgs.replace(noOrgs.find("version=10\n"), 11, "version=2\n");
    std::string err;
    const auto parsed = parseSaveText(noOrgs, &err);
    INFO(err);
    REQUIRE(parsed);
    REQUIRE(parsed->state.orgs.empty());
    REQUIRE(parsed->state.leaders[0].id == 5000);
    std::string message;
    try {
        restoreBattle(*parsed, makeFixtureScenarioSet(), kFixtureTileInfo);
    } catch (const std::runtime_error& e) {
        message = e.what();
    }
    CHECK(message == "save org table does not match the scenario");  // seeding is for version 1 only
}

TEST_CASE("the transient removalsPendingThisAttack is never saved, and a state holding one is refused",
          "[stage15][save]") {
    const SaveGame sg = makeFixtureSave();
    SaveGame mid = sg;
    mid.state.removalsPendingThisAttack = {0};  // only ever non-empty inside resolveAttack
    CHECK(writeSaveText(mid) == writeSaveText(sg));  // the writer has no key for it
    std::string err;
    const auto parsed = parseSaveText(writeSaveText(sg), &err);
    INFO(err);
    REQUIRE(parsed);
    CHECK(parsed->state.removalsPendingThisAttack.empty());
    CHECK(*parsed == sg);  // equal across the round trip: empty on both sides
    CHECK_THROWS_AS(validateSaveState(mid), std::runtime_error);
    CHECK_THROWS_AS(restoreBattle(mid, makeFixtureScenarioSet(), kFixtureTileInfo), std::runtime_error);
}

TEST_CASE("save versions outside the supported range are rejected at parse", "[stage15][save]") {
    const std::string text = writeSaveText(makeFixtureSave());
    REQUIRE(text.find("version=10\n") != std::string::npos);
    std::string err;
    for (const char* version : {"version=0\n", "version=11\n"}) {
        INFO(version);
        std::string bad = text;
        bad.replace(bad.find("version=10\n"), 11, version);
        CHECK_FALSE(parseSaveText(bad, &err));
        CHECK(err.find("unsupported save version") != std::string::npos);
    }
}

namespace {
// A pre-Stage-15 file seeded on restore: the fixture with the scenario's org table and
// +0x90 flags (the old port changed neither), written without the Stage 15 keys.
RestoredBattle restoreSeeded(SaveGame sg) {
    const BattleState authored = buildBattleState(makeFixtureScenarioSet());
    sg.state.orgs = authored.orgs;
    for (size_t i = 0; i < authored.leaders.size(); ++i)
        sg.state.leaders[i].outOfAction = authored.leaders[i].outOfAction;
    std::string err;
    const auto parsed = parseSaveText(withoutStage15LeaderKeys(writeSaveText(sg)), &err);
    INFO(err);
    REQUIRE(parsed);
    return restoreBattle(*parsed, makeFixtureScenarioSet(), kFixtureTileInfo);
}
}  // namespace

TEST_CASE("seeding marks a leader the old port replaced out of action: saved health 1..60 "
          "[RE 00462cf0 462d71/462e4f]",
          "[stage15][save]") {
    // The old port replaced every leader whose health fell to 60 or below (100 scale);
    // the original sets +0x90 on such a replacement except at health 0.
    SaveGame sg = makeFixtureSave();
    const auto outOfActionAt = [&](int savedHealth) {
        sg.state.leaders[0].health = savedHealth;
        return restoreSeeded(sg).model.state.leaders[0].outOfAction;
    };
    CHECK(outOfActionAt(1));
    CHECK(outOfActionAt(42));
    CHECK(outOfActionAt(60));
    CHECK_FALSE(outOfActionAt(0));
    CHECK_FALSE(outOfActionAt(61));
    CHECK_FALSE(outOfActionAt(100));
}

TEST_CASE("seeding empties the pool slot of a leader the old port moved onto a unit [RE 004637e0 46382b]",
          "[stage15][save]") {
    SaveGame sg = makeFixtureSave();
    sg.state.leaders[0].health = 100;
    sg.state.units[2].leaderIdx = 1;  // the reserve in org 0's pool slot 1 now leads a unit
    const RestoredBattle restored = restoreSeeded(sg);
    CHECK(restored.model.state.orgs[0].poolIdx == std::array<int, 4>{-1, -1, -1, -1});
    CHECK(restored.model.state.orgs[1].poolIdx == buildBattleState(makeFixtureScenarioSet()).orgs[1].poolIdx);
}

TEST_CASE("a pre-Stage-15 save is seeded with the scenario's org table on restore", "[stage15][save]") {
    SaveGame sg = makeFixtureSave();
    const BattleState authored = buildBattleState(makeFixtureScenarioSet());
    sg.state.orgs = authored.orgs;  // the old port never mutated orgs
    sg.state.leaders[0].outOfAction = authored.leaders[0].outOfAction;  // nor +0x90
    sg.state.leaders[1].outOfAction = authored.leaders[1].outOfAction;
    sg.state.leaders[1].side = 1 - authored.leaders[1].side;  // the old derived side, not .LDR f3
    sg.state.leaders[0].health = 42;   // hit for 58 under the old port's 100 start
    sg.state.leaders[1].health = 100;  // never hit under the old port's 100 start
    std::string err;
    const auto parsed = parseSaveText(withoutStage15LeaderKeys(writeSaveText(sg)), &err);
    INFO(err);
    REQUIRE(parsed);
    CHECK(parsed->state.orgs.empty());
    CHECK(parsed->state.units[0].orgIdx == -1);
    const RestoredBattle restored = restoreBattle(*parsed, makeFixtureScenarioSet(), kFixtureTileInfo);
    CHECK(restored.model.state.orgs == sg.state.orgs);
    CHECK(restored.model.state.units[0].orgIdx == sg.state.units[0].orgIdx);
    CHECK(restored.model.state.leaders[0].rankIdx == 7);
    CHECK(restored.model.state.leaders[1].outOfAction);
    CHECK(restored.model.state.leaders[1].side == authored.leaders[1].side);
    // Damage taken is kept against the .LDR f10 start: max(0, f10 - (100 - saved)).
    CHECK(restored.model.state.leaders[0].health == 99 - 58);
    CHECK(restored.model.state.leaders[1].health == 80);
}

TEST_CASE("version 3: the attached org and defenses this turn round-trip; a version-2 file takes the scenario's "
          "attached org and 0 defenses [RE roster +0xc4, +0xcc]",
          "[stage16][save]") {
    const SaveGame sg = makeFixtureSave();
    const std::string text = writeSaveText(sg);
    CHECK(text.find("version=10\n") != std::string::npos);  // later versions keep the version-3 keys
    CHECK(text.find("attachedorgidx=1\n") != std::string::npos);
    CHECK(text.find("defensesthisturn=2\n") != std::string::npos);
    std::string err;
    const auto parsed = parseSaveText(text, &err);
    INFO(err);
    REQUIRE(parsed);
    CHECK(*parsed == sg);
    const RestoredBattle restored = restoreBattle(*parsed, makeFixtureScenarioSet(), kFixtureTileInfo);
    CHECK(restored.model.state.units == sg.state.units);  // a version-3 file keeps both fields

    // The same file as a version-2 writer emitted it: no attachedorgidx= or defensesthisturn=.
    std::istringstream in(text);
    std::string line, v2;
    while (std::getline(in, line)) {
        if (line == "version=10") line = "version=2";
        if (isVersion3Key(line)) continue;
        v2 += line + "\n";
    }
    const auto old = parseSaveText(v2, &err);
    INFO(err);
    REQUIRE(old);
    REQUIRE(old->version == 2);
    const BattleState scenario = makeFixtureState();
    const RestoredBattle oldRestored = restoreBattle(*old, makeFixtureScenarioSet(), kFixtureTileInfo);
    const BattleState& st = oldRestored.model.state;
    REQUIRE(st.units.size() == scenario.units.size());
    CHECK(scenario.units[2].attachedOrgIdx == 0);  // confed2's .UDT f22
    for (size_t i = 0; i < st.units.size(); ++i) {
        CAPTURE(i);
        CHECK(st.units[i].attachedOrgIdx == scenario.units[i].attachedOrgIdx);
        CHECK(st.units[i].defensesThisTurn == 0);
    }
    for (const BattleUnit& u : st.pendingReinforcements) CHECK(u.defensesThisTurn == 0);
}

TEST_CASE("Odd attacker outcome codes (Stage 16 T7, the 48cd74 quirk) round-trip through the save text") {
    for (const int code : {1, 37}) {
        CAPTURE(code);
        SaveGame sg = makeFixtureSave();
        sg.state.units[0].outcomeCode = code;
        std::string err;
        const std::optional<SaveGame> parsed = parseSaveText(writeSaveText(sg), &err);
        REQUIRE(parsed.has_value());
        CHECK(parsed->state.units[0].outcomeCode == code);
    }
}

using rules_test::abatisTileInfo, rules_test::hexRef, rules_test::kGrassAbatisU2, rules_test::kGrassOverlayTileId,
    rules_test::placeAbatis;

TEST_CASE("version 4: the stripped Abatis hexes round-trip and restoreBattle strips them from the scenario map; a "
          "version-3 file has none [#61]",
          "[stage21][abatis][save]") {
    SaveGame sg = makeFixtureSave();
    sg.state.abatisStrippedHexes = {303, 505};
    const std::string text = writeSaveText(sg);
    CHECK(text.find("\n[map]\nabatisstripped=303,505\n") != std::string::npos);
    std::string err;
    const auto parsed = parseSaveText(text, &err);
    INFO(err);
    REQUIRE(parsed);
    CHECK(*parsed == sg);

    const auto abatisScenario = [] {
        ScenarioSet scenario = makeFixtureScenarioSet();
        for (int hex : {303, 505, 707}) placeAbatis(scenario.map, hex);
        return scenario;
    };
    const RestoredBattle restored = restoreBattle(*parsed, abatisScenario(), abatisTileInfo());
    sg.state.sortStacksByRoster();
    CHECK(restored.model.state == sg.state);
    ScenarioMap map = restored.model.set.map;
    for (int hex : {303, 505}) {
        INFO("hex " << hex);
        CHECK(hexRef(map, hex).u2 == 1);
        CHECK(hexRef(map, hex).list3 == std::vector<int>{kGrassOverlayTileId, 99999, 99999, 99999});
    }
    CHECK(hexRef(map, 707).u2 == kGrassAbatisU2);  // never stripped

    // A record the scenario's map cannot back (no Abatis there) is refused.
    CHECK_THROWS_AS(restoreBattle(*parsed, makeFixtureScenarioSet(), abatisTileInfo()), std::runtime_error);

    // The same file as a version-3 writer emitted it: no [map] section.
    std::istringstream in(text);
    std::string line, v3;
    while (std::getline(in, line)) {
        if (line == "version=10") line = "version=3";
        if (line == "[map]" || line.rfind("abatisstripped=", 0) == 0) continue;
        v3 += line + "\n";
    }
    const auto old = parseSaveText(v3, &err);
    INFO(err);
    REQUIRE(old);
    REQUIRE(old->version == 3);
    CHECK(old->state.abatisStrippedHexes.empty());
    const RestoredBattle oldRestored = restoreBattle(*old, abatisScenario(), abatisTileInfo());
    ScenarioMap oldMap = oldRestored.model.set.map;
    CHECK(hexRef(oldMap, 303).u2 == kGrassAbatisU2);
}

TEST_CASE("save parsing rejects a stripped-Abatis list that is unsorted, repeated or off the board [#61]",
          "[stage21][abatis][save]") {
    for (const std::vector<int>& bad : {std::vector<int>{505, 303}, {303, 303}, {10000}, {-1}}) {
        SaveGame sg = makeFixtureSave();
        sg.state.abatisStrippedHexes = bad;
        std::string err;
        CHECK_FALSE(parseSaveText(writeSaveText(sg), &err));
        CHECK(err.find("invalid stripped abatis hexes") != std::string::npos);
    }
}

// #77 (pins-77.md §5): restore builds the owner byte as .MHX field 7, then the saved entries, then each
// on-board unit's hex. A save written since the load seed holds every owned hex, so restore is the
// identity on it; an older save (stepped hexes only) gets field 7 back on the hexes it never touched.
TEST_CASE("#77 restore: owner = field 7, overlaid by the saved entries, then each on-board unit's hex",
          "[save]") {
    ScenarioSet scenario = makeFixtureScenarioSet();
    for (size_t i = 0; i < scenario.map.hexes.size(); ++i)
        scenario.map.hexes[i].hexId = int(i / 12) * 100 + int(i % 12);
    auto at = [&](int hexId) -> MapHex& { return scenario.map.hexes[size_t(hexId / 100 * 12 + hexId % 100)]; };
    at(303).u7 = 1;  // only field 7 knows it
    at(304).u7 = 1;  // the save says 0
    at(505).u7 = 1;  // the confed unit's start hex, vacated in the save
    at(606).u7 = 1;  // side 0 units stand here

    SECTION("an old save: only the hexes it stepped on") {
        SaveGame save = makeFixtureSave();
        save.state.vpOwner = {{304, 0}};
        const auto restored = restoreBattle(save, scenario, kFixtureTileInfo);
        CHECK(restored.model.state.vpOwner ==
              std::unordered_map<int, int>{{303, 1}, {304, 0}, {505, 1}, {606, 0}, {1010, 1}});
    }
    SECTION("a seeded save round-trips unchanged") {
        SaveGame save = makeFixtureSave();
        save.state.vpOwner.clear();
        seedOwnersFromMap(save.state, scenario.map);
        save.state.vpOwner[505] = 0;  // the confed unit's start hex stays its side's after it left
        stampOccupantOwners(save.state, scenario.map);
        REQUIRE(save.state.vpOwner ==
                std::unordered_map<int, int>{{303, 1}, {304, 1}, {505, 0}, {606, 0}, {1010, 1}});
        std::string err;
        const auto parsed = parseSaveText(writeSaveText(save), &err);
        INFO(err);
        REQUIRE(parsed);
        save.state.sortStacksByRoster();
        CHECK(restoreBattle(*parsed, scenario, kFixtureTileInfo).model.state == save.state);
    }
}

// Version 5 (Stage 38): the live per-hex VP state (list8 pairs, the +0xa4 counters) and pts_from_VPs.
TEST_CASE("version 5: hex VP pairs, melee VP counters and pts_from_VPs round-trip; a version-4 file has none",
          "[stage38][vp][save]") {
    SaveGame sg = makeFixtureSave();
    sg.state.vpPairs = {{505, {0, 0}}, {303, {18, 8}}};  // an entry equal to the map is kept too
    sg.state.meleeVpCounts = {{404, 2}};
    sg.state.vpFromHexes = {7, 9};
    const std::string text = writeSaveText(sg);
    CHECK(text.find("\npts_from_VPs=7,9\n") != std::string::npos);
    CHECK(text.find("\nhexvp=303:18:8,505:0:0\n") != std::string::npos);
    CHECK(text.find("\nmeleevpcount=404:2\n") != std::string::npos);
    std::string err;
    const auto parsed = parseSaveText(text, &err);
    INFO(err);
    REQUIRE(parsed);
    CHECK(*parsed == sg);
    const RestoredBattle restored = restoreBattle(*parsed, makeFixtureScenarioSet(), kFixtureTileInfo);
    sg.state.sortStacksByRoster();
    CHECK(restored.model.state == sg.state);
    CHECK(restored.model.state.vpPairAt(restored.model.set.map, 303) == std::array<int, 2>{18, 8});
    CHECK(restored.model.state.meleeVpCountAt(restored.model.set.map, 404) == 2);

    // The same file as a version-4 writer emitted it.
    std::istringstream in(text);
    std::string line, v4;
    while (std::getline(in, line)) {
        if (line == "version=10") line = "version=4";
        if (line.rfind("hexvp=", 0) == 0 || line.rfind("meleevpcount=", 0) == 0 || line.rfind("pts_from_VPs=", 0) == 0)
            continue;
        v4 += line + "\n";
    }
    const auto old = parseSaveText(v4, &err);
    INFO(err);
    REQUIRE(old);
    CHECK(old->version == 4);
    CHECK(old->state.vpPairs.empty());
    CHECK(old->state.meleeVpCounts.empty());
    CHECK(old->state.vpFromHexes == std::array<int, 2>{0, 0});
    CHECK_NOTHROW(restoreBattle(*old, makeFixtureScenarioSet(), kFixtureTileInfo));
}

TEST_CASE("save parsing and restore reject malformed, repeated or off-map hex VP entries", "[stage38][vp][save]") {
    const std::string source = writeSaveText(makeFixtureSave());
    std::string err;
    for (const char* bad : {"hexvp=303:1", "hexvp=303:1:2:3", "hexvp=303:x:2", "hexvp=303:1:2,303:3:4",
                            "meleevpcount=404", "meleevpcount=404:1,404:2"}) {
        INFO(bad);
        std::string text = source;
        const std::string key = std::string(bad).substr(0, std::string(bad).find('=') + 1);
        const size_t at = text.find("\n" + key);
        REQUIRE(at != std::string::npos);
        text.replace(at + 1, key.size(), std::string(bad));
        CHECK_FALSE(parseSaveText(text, &err));
    }
    for (const bool counter : {false, true}) {
        SaveGame sg = makeFixtureSave();
        if (counter) sg.state.meleeVpCounts = {{1300, 1}};  // column 13 of a 12-column map
        else sg.state.vpPairs = {{1300, {1, 1}}};
        const auto parsed = parseSaveText(writeSaveText(sg), &err);
        REQUIRE(parsed);
        CHECK_THROWS_AS(restoreBattle(*parsed, makeFixtureScenarioSet(), kFixtureTileInfo), std::runtime_error);
    }
}

TEST_CASE("restoreBattle takes the scenario's VpRules, not the saved state's (a load-time fact, not saved)",
          "[stage38][vp][save]") {
    SaveGame sg = makeFixtureSave();
    sg.state.vpRules.attackBrigade = 7331;  // never written
    const std::string text = writeSaveText(sg);
    CHECK(text.find("7331") == std::string::npos);
    std::string err;
    const auto parsed = parseSaveText(text, &err);
    INFO(err);
    REQUIRE(parsed);
    CHECK(parsed->state.vpRules == VpRules{});
    ScenarioSet scenario = makeFixtureScenarioSet();
    scenario.vpRules = {.attacksToCreate = 3, .attackRegiment = 3, .attackBrigade = 6, .creationRegiment = 5,
                        .creationBrigade = 10, .hold = 0.025f};
    const VpRules expected = scenario.vpRules;
    CHECK(restoreBattle(*parsed, std::move(scenario), kFixtureTileInfo).model.state.vpRules == expected);
}

namespace {
// Every typed field of an army record at a value of its own (the defaults are kept by none).
CampaignArmy makeArmy() {
    CampaignArmy army;
    OrgRecord o;
    o.id = 1095;
    o.name = "11th LA Reg ";  // a trailing space (VICKS3), kept by the quotes
    o.unitTypeId = 9100;
    o.weaponId = 152;
    o.leaderId = 40001;
    o.side = 1;
    o.corpsOrgId = 1000;
    o.divisionOrgId = 1050;
    o.brigadeOrgId = 1090;
    o.u18 = 5000;
    o.orgLevel = 3;
    o.leaderPool = {6000, kNoneId, 7000, 8000};
    o.f6 = 6;
    o.f7 = 7;
    o.f8 = 8;
    o.f9 = 9;
    o.f10 = 10;
    o.f11 = 11;
    o.men = 413;
    o.f14 = 14;
    o.f21 = 21;
    o.f22 = 22;
    o.f23 = 23;
    o.f24 = 1;
    OrgRecord vacant;
    vacant.id = 1096;
    vacant.name = "Gordon's Bde";
    vacant.leaderId = kNoneId;
    army.orgs = {o, vacant};
    LeaderRecord l;
    l.id = 40001;
    l.name = "Bde Leader #3";
    l.unitName = " 1st Bde";
    l.branchId = 1001;
    l.rankId = 1008;
    l.side = 1;
    l.commandId = 1095;
    l.portraitGfxId = 17;
    l.u6 = 51;
    l.u7 = 52;
    l.u8 = 53;
    l.f9 = 98;
    l.health = 41;
    l.f13 = 13;
    l.outOfAction = true;
    l.woundedThisBattle = true;
    l.minted = true;
    LeaderRecord file;
    file.id = 5000;
    file.name = "T. J. \"Stonewall\" Jackson";
    army.leaders = {l, file};
    return army;
}

SaveGame makeCampaignSave() {
    SaveGame sg = makeFixtureSave();
    sg.campaign = CampaignSave{"AllWest.cmp", 1, 9, "2Vicks5",
                               {{"Shiloh, Day 1", 5}, {"Vicksburg: the Siege", 3}}, {100, 200}, {30, 40}, {7, -2}};
    sg.campaign->army = makeArmy();
    // 004ab480's text has tabs and line breaks; the rest are the INI reader's hazards (trim, comment and
    // section lines, '=', quotes, a backslash, a high-bit byte).
    sg.campaign->reportText = {"Name\tHealth\tCondition\n\n; [x] a=b \"q\" C:\\dir\\ \xe9 \n  trailing  ", ""};
    return sg;
}
}  // namespace

TEST_CASE("the campaign block carries both sides' hospital report text, escaped; absent reads empty (#193)",
          "[stage51][save]") {
    const SaveGame sg = makeCampaignSave();
    const std::string text = writeSaveText(sg);
    CHECK(text.find("\nreporttext1=\"\"\n") != std::string::npos);
    const size_t at = text.find("\nreporttext0=");
    REQUIRE(at != std::string::npos);
    CHECK(text.find('\n', at + 1) == text.find("\nreporttext1="));  // one line
    std::string err;
    const auto parsed = parseSaveText(text, &err);
    INFO(err);
    REQUIRE(parsed);
    CHECK(parsed->campaign->reportText == sg.campaign->reportText);

    // An older version-7 save has neither key (Stage 51 added them with no bump).
    std::string old = text;
    for (const char* key : {"reporttext0=", "reporttext1="}) {
        const size_t b = old.find(key);
        old.erase(b, old.find('\n', b) + 1 - b);
    }
    const auto older = parseSaveText(old, &err);
    REQUIRE(older);
    CHECK(older->campaign->reportText == std::array<std::string, 2>{});
}

TEST_CASE("version 7: the campaign block and its army round-trip; no block, no campaign",
          "[stage39][save][stage40-c]") {
    const SaveGame sg = makeCampaignSave();
    const std::string text = writeSaveText(sg);
    CHECK(text.find("\n[campaign]\n") != std::string::npos);
    CHECK(text.find("\n[armyorg 0]\nid=1095\nname=\"11th LA Reg \"\n") != std::string::npos);
    CHECK(text.find("\n[armyleader 1]\nid=5000\n") != std::string::npos);
    CHECK(text.find("\n[campaignbattle 1]\nname=Vicksburg: the Siege\ncolumn=3\n") != std::string::npos);
    std::string err;
    const auto parsed = parseSaveText(text, &err);
    INFO(err);
    REQUIRE(parsed);
    CHECK(*parsed == sg);
    CHECK(writeSaveText(*parsed) == text);

    const auto standalone = parseSaveText(writeSaveText(makeFixtureSave()), &err);
    REQUIRE(standalone);
    CHECK_FALSE(standalone->campaign.has_value());
}

TEST_CASE("the campaign block's atbattleend= round-trips and defaults to false when absent", "[stage39][save]") {
    SaveGame sg = makeCampaignSave();
    sg.campaign->atBattleEnd = true;
    const std::string text = writeSaveText(sg);
    CHECK(text.find("\natbattleend=1\n") != std::string::npos);
    std::string err;
    const auto parsed = parseSaveText(text, &err);
    INFO(err);
    REQUIRE(parsed);
    CHECK(parsed->campaign->atBattleEnd);
    CHECK(*parsed == sg);

    std::string absent = text;
    absent.erase(absent.find("atbattleend=1\n"), 14);
    const auto old = parseSaveText(absent, &err);
    REQUIRE(old);
    CHECK_FALSE(old->campaign->atBattleEnd);
    std::string bad = text;
    bad.replace(bad.find("atbattleend=1"), 13, "atbattleend=2");
    CHECK_FALSE(parseSaveText(bad, &err));
}

TEST_CASE("a save older than version 6 loads as standalone even with a [campaign] section", "[stage39][save]") {
    std::string text = writeSaveText(makeCampaignSave());
    text.replace(text.find("version=10\n"), 11, "version=5\n");
    std::string err;
    const auto parsed = parseSaveText(text, &err);
    INFO(err);
    REQUIRE(parsed);
    CHECK(parsed->version == 5);
    CHECK_FALSE(parsed->campaign.has_value());
}

TEST_CASE("the campaign block's domains are validated", "[stage39][save]") {
    const std::string source = writeSaveText(makeCampaignSave());
    for (const auto& [from, to] : std::vector<std::pair<std::string, std::string>>{
             {"armyorgs=2", "armyorgs=999"},
             {"armyleaders=2", "armyleaders=-1"},
             {"pool=6000,99999,7000,8000", "pool=6000,7000"},
             {"\nside=1\n", "\nside=2\n"},
             {"battlenum=9", "battlenum=-1"},
             {"column=5", "column=0"},
             {"column=3", "column=6"},
             {"cmp=AllWest.cmp", "cmp=../AllWest.cmp"},
             {"current=2Vicks5", "current="},
             {"battles=2", "battles=9"},
         }) {
        INFO(to);
        std::string text = source;
        const size_t at = text.find(from);
        REQUIRE(at != std::string::npos);
        text.replace(at, from.size(), to);
        std::string err;
        CHECK_FALSE(parseSaveText(text, &err));
    }
}

TEST_CASE("corpus: restoreCampaign re-reads the .CMP and .BTL and keeps the saved state", "[stage39][corpus]") {
    const std::filesystem::path root = corpusDataRoot();
    if (!std::filesystem::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const CampaignSave saved = *makeCampaignSave().campaign;
    const CampaignRun run = restoreCampaign(paths, saved);
    CHECK(campaignSaveOf(run) == saved);
    CHECK(run.info.database == "AllWest.btl");
    CHECK(firstBattleStem(run.table) == "ShiloD1");
    CHECK(run.pendingChoices.empty());
    CHECK_FALSE(run.resumeAtResult);
    CampaignSave atEnd = saved;
    atEnd.atBattleEnd = true;
    const CampaignRun ended = restoreCampaign(paths, atEnd);
    CHECK(ended.resumeAtResult);
    CHECK_FALSE(campaignSaveOf(ended).atBattleEnd);  // the 651 path sets it, not campaignSaveOf
    CampaignSave missing = saved;
    missing.cmpFile = "NoSuch.cmp";
    CHECK_THROWS_AS(restoreCampaign(paths, missing), std::runtime_error);
}

// --- Stage 40: save version 7 (the army, the new leader fields) --------------------------------

TEST_CASE("a version-6 campaign save is refused: it holds no army", "[stage40-c][save]") {
    std::string text = writeSaveText(makeCampaignSave());
    text.replace(text.find("version=10\n"), 11, "version=6\n");
    std::string err;
    CHECK_FALSE(parseSaveText(text, &err));
    CHECK(err.find("predates the army") != std::string::npos);
    // A version-6 standalone save still loads.
    std::string standalone = writeSaveText(makeFixtureSave());
    standalone.replace(standalone.find("version=10\n"), 11, "version=6\n");
    const auto parsed = parseSaveText(standalone, &err);
    INFO(err);
    REQUIRE(parsed);
    CHECK_FALSE(parsed->campaign.has_value());
}

TEST_CASE("version 7 keeps the saved leader fields and checks the load-time ones", "[stage40-c][save]") {
    SaveGame sg = makeFixtureSave();
    sg.state.leaders[0].woundedThisBattle = true;  // 00462cf0
    sg.state.leaders[1].homeOrgId = 200;           // a writer moved him
    LeaderState minted;
    minted.id = 40001;
    minted.minted = true;
    minted.name = "Bde Leader #0";
    minted.homeOrgId = 100;
    minted.portraitGfxId = 13;
    sg.state.leaders.push_back(minted);
    std::string err;
    const auto parsed = parseSaveText(writeSaveText(sg), &err);
    INFO(err);
    REQUIRE(parsed);
    CHECK(parsed->state.leaders == sg.state.leaders);
    const RestoredBattle restored = restoreBattle(*parsed, makeFixtureScenarioSet(), kFixtureTileInfo);
    CHECK(restored.model.state.leaders == sg.state.leaders);

    // Unmarked name changes and changes to an authored leader's minted flag are invalid.
    SaveGame renamed = sg;
    renamed.state.orgs[0].name = "Jackson's Bde";
    CHECK_THROWS_AS(restoreBattle(renamed, makeFixtureScenarioSet(), kFixtureTileInfo), std::runtime_error);
    SaveGame flagged = sg;
    flagged.state.leaders[0].minted = true;
    CHECK_THROWS_AS(restoreBattle(flagged, makeFixtureScenarioSet(), kFixtureTileInfo), std::runtime_error);
}

namespace {

// A version-6 file as written before the Stage 40 seam: no minted=, woundedthisbattle=, homeorgid=,
// name= or portrait= in a [leader <i>] or [org <i>] section.
std::string withoutStage40Keys(const std::string& text) {
    std::istringstream in(text);
    std::string out, line;
    bool inRow = false;
    while (std::getline(in, line)) {
        if (!line.empty() && line[0] == '[') inRow = line.rfind("[leader ", 0) == 0 || line.rfind("[org ", 0) == 0;
        const bool stage40Key = line.rfind("minted=", 0) == 0 || line.rfind("woundedthisbattle=", 0) == 0 ||
                                line.rfind("homeorgid=", 0) == 0 || line.rfind("name=", 0) == 0 ||
                                line.rfind("portrait=", 0) == 0;
        if (!(inRow && stage40Key)) out += line + "\n";
    }
    return out;
}

std::string asVersion6(std::string text) {
    text.replace(text.find("version=10\n"), 11, "version=6\n");
    return text;
}

}  // namespace

TEST_CASE("a version-6 save that carries the Stage 40 keys keeps them", "[stage40-c][save]") {
    // The seam wrote them at version 6. A homeOrgId written in battle is not the scenario's.
    SaveGame sg = makeFixtureSave();
    sg.state.leaders[0].woundedThisBattle = true;
    sg.state.leaders[1].homeOrgId = 4242;
    std::string err;
    const auto parsed = parseSaveText(asVersion6(writeSaveText(sg)), &err);
    INFO(err);
    REQUIRE(parsed);
    CHECK(parsed->leaderFieldsSaved);
    const RestoredBattle restored = restoreBattle(*parsed, makeFixtureScenarioSet(), kFixtureTileInfo);
    CHECK(restored.model.state.leaders == sg.state.leaders);
}

TEST_CASE("a leader replaced in battle keeps the homeOrgId the battle wrote across save and load",
          "[stage40-c][save]") {
    // Leader 7000 is in both orgs' pools; org 200 names him last, so his scenario +0x84 is 200.
    const ScenarioSet set = makeFixtureScenarioSet(/*sharedPoolLeader=*/true);
    SaveGame sg = makeFixtureSave();
    sg.state = buildBattleState(set);
    REQUIRE(sg.state.leaders.size() == 3);
    REQUIRE(sg.state.leaders[2].id == 7000);
    REQUIRE(sg.state.leaders[2].homeOrgId == 200);
    // The Confederate commander is killed; tier 1 takes 7000 from org 100's pool (the lowest rank).
    // 004637e0 empties the pool slot of the org at his +0x88 (org 200's), and the apply's re-resolve
    // moves his +0x84 to org 100, which now names him as commander and in its pool.
    sg.state.leaders[0].health = 0;
    StdRng rng(1);
    REQUIRE(selectAndReplaceLeader(sg.state, 0, rng));
    REQUIRE(sg.state.orgs[0].commanderIdx == 2);
    REQUIRE(sg.state.leaders[2].homeOrgId == 100);
    std::string err;
    const auto parsed = parseSaveText(writeSaveText(sg), &err);
    INFO(err);
    REQUIRE(parsed);
    const RestoredBattle restored = restoreBattle(*parsed, set, kFixtureTileInfo);
    CHECK(restored.model.state.leaders[2].homeOrgId == 100);  // the battle's, not the scenario's 200
    CHECK(restored.model.state.leaders == sg.state.leaders);
    CHECK(restored.model.state.orgs == sg.state.orgs);
}

TEST_CASE("a standalone save older than version 7 takes pins-writeback §9 (a)'s defaults", "[stage40-c][save]") {
    SaveGame sg = makeFixtureSave();
    LeaderState minted;
    minted.id = 40001;
    sg.state.leaders.push_back(minted);
    sg.state.orgs[1].commanderIdx = 2;  // the mint commands the Union org
    // A file written before the seam: none of the Stage 40 keys.
    sg.state.leaders[0].woundedThisBattle = true;
    sg.state.leaders[0].homeOrgId = 12345;
    sg.state.orgs[0].name = "Renamed";
    const std::string text = withoutStage40Keys(asVersion6(writeSaveText(sg)));
    REQUIRE(text.find("homeorgid=") == std::string::npos);
    std::string err;
    const auto parsed = parseSaveText(text, &err);
    INFO(err);
    REQUIRE(parsed);
    CHECK_FALSE(parsed->leaderFieldsSaved);
    const RestoredBattle restored = restoreBattle(*parsed, makeFixtureScenarioSet(), kFixtureTileInfo);
    const BattleState& st = restored.model.state;
    REQUIRE(st.leaders.size() == 3);
    CHECK_FALSE(st.leaders[0].minted);
    CHECK_FALSE(st.leaders[0].woundedThisBattle);
    CHECK(st.leaders[2].minted);  // past the scenario's rows
    CHECK(st.orgs[0].name == makeFixtureState().orgs[0].name);
    // +0x84: the last org naming the leader in the saved table, else the scenario's.
    CHECK(st.leaders[0].homeOrgId == 200);  // the Union org's pool holds him (makeFixtureSave)
    CHECK(st.leaders[1].homeOrgId == 100);  // he commands the Confederate org
    CHECK(st.leaders[2].homeOrgId == 200);
}

TEST_CASE("corpus: a campaign's real army round-trips through the save", "[stage40-c][save][corpus]") {
    const std::filesystem::path root = corpusDataRoot();
    if (!std::filesystem::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    // The org->unit copy's and the leaders' every column, as the loaders fill them (lane A): a field
    // the save does not write comes back at its default and fails the comparison.
    CampaignArmy army = seedArmy(loadScenarioSet(paths, findScenarioManifestByStem(paths, "Vicks3")).roster);
    REQUIRE(army.orgs.size() > 10);
    for (OrgRecord& o : army.orgs) o.raw.clear();  // the file row is not saved
    for (LeaderRecord& l : army.leaders) l.raw.clear();
    SaveGame sg = makeCampaignSave();
    sg.campaign->army = army;
    std::string err;
    const auto parsed = parseSaveText(writeSaveText(sg), &err);
    INFO(err);
    REQUIRE(parsed);
    CHECK(parsed->campaign->army == army);
}

// --- Stage 41: the combat counter and the recorded men (plan choice 6) ------

namespace {
bool isStage41UnitKey(const std::string& line) {
    for (const char* key : {"combatcounter=", "menatremoval=", "menatstart="})
        if (line.rfind(key, 0) == 0) return true;
    return false;
}

// The fixture save with every Stage 41 unit field off its default and, for menAtStart, off men.
SaveGame stage41Save() {
    SaveGame sg = makeFixtureSave();
    BattleUnit& u = sg.state.units[0];
    u.combatCounter = 7;  // +0xd4
    u.menAtRemoval = 55;
    u.menAtStart = 140;
    REQUIRE(u.men != u.menAtStart);
    BattleUnit& r = sg.state.pendingReinforcements[0];
    r.combatCounter = 3;
    r.menAtStart = 50;  // saved men 37
    return sg;
}
}  // namespace

TEST_CASE("version 7: combatcounter=, menatremoval= and menatstart= round-trip, reinforcements too, and "
          "restoreBattle keeps them over the scenario's",
          "[stage41][save]") {
    const SaveGame sg = stage41Save();
    const std::string text = writeSaveText(sg);
    CHECK(text.find("version=10\n") != std::string::npos);
    for (const char* line : {"combatcounter=7\n", "menatremoval=55\n", "menatstart=140\n", "combatcounter=3\n",
                             "menatstart=50\n"})
        CHECK(text.find(line) != std::string::npos);
    std::string err;
    const auto parsed = parseSaveText(text, &err);
    INFO(err);
    REQUIRE(parsed);
    CHECK(*parsed == sg);
    const RestoredBattle restored = restoreBattle(*parsed, makeFixtureScenarioSet(), kFixtureTileInfo);
    CHECK(restored.model.state.units == sg.state.units);
    CHECK(restored.model.state.pendingReinforcements == sg.state.pendingReinforcements);
}

TEST_CASE("a version-7 file without the Stage 41 keys reads counter 0, no removal (-1) and the saved men as "
          "the start",
          "[stage41][save]") {
    std::istringstream in(writeSaveText(stage41Save()));
    std::string line, old;
    while (std::getline(in, line))
        if (!isStage41UnitKey(line)) old += line + "\n";
    std::string err;
    const auto parsed = parseSaveText(old, &err);
    INFO(err);
    REQUIRE(parsed);
    REQUIRE(parsed->version == kSaveFormatVersion);
    const RestoredBattle restored = restoreBattle(*parsed, makeFixtureScenarioSet(), kFixtureTileInfo);
    const BattleState& st = restored.model.state;
    REQUIRE_FALSE(st.pendingReinforcements.empty());
    for (const auto* units : {&st.units, &st.pendingReinforcements})
        for (const BattleUnit& u : *units) {
            CAPTURE(u.rosterIndex);
            CHECK(u.combatCounter == 0);
            CHECK(u.menAtRemoval == -1);
            CHECK(u.menAtStart == u.men);
        }
    CHECK(st.pendingReinforcements[0].menAtStart == 37);  // the saved men, not the scenario's 50
}

TEST_CASE("save parsing rejects a negative combat counter or recorded men; menatremoval=-1 is none",
          "[stage41][save]") {
    const std::string source = writeSaveText(stage41Save());
    for (const auto& [from, to] : std::vector<std::pair<std::string, std::string>>{
             {"combatcounter=7\n", "combatcounter=-1\n"},
             {"menatremoval=55\n", "menatremoval=-2\n"},
             {"menatstart=140\n", "menatstart=-1\n"}}) {
        INFO(to);
        std::string text = source;
        const auto pos = text.find(from);
        REQUIRE(pos != std::string::npos);
        text.replace(pos, from.size(), to);
        std::string err;
        CHECK_FALSE(parseSaveText(text, &err));
        CHECK_FALSE(err.empty());
    }
    std::string text = source;
    text.replace(text.find("menatremoval=55\n"), 16, "menatremoval=-1\n");
    std::string err;
    const auto parsed = parseSaveText(text, &err);
    INFO(err);
    REQUIRE(parsed);
    CHECK(parsed->state.units[0].menAtRemoval == -1);
}

TEST_CASE("Stage 44: fleemode= and fleetarget= round-trip, reinforcements too, and restoreBattle keeps them; "
          "fleeing= is gone",
          "[stage44][save]") {
    SaveGame sg = makeFixtureSave();
    sg.state.pendingReinforcements[0].fleeMode = 1;
    sg.state.pendingReinforcements[0].fleeTargetHexId = 0;  // hex 0000 is in 0..9999
    const std::string text = writeSaveText(sg);
    CHECK(text.find("version=10\n") != std::string::npos);
    for (const char* line : {"fleemode=2\nfleetarget=1923\n", "fleemode=1\nfleetarget=0\n",
                             "fleemode=0\nfleetarget=99999\n"})
        CHECK(text.find(line) != std::string::npos);
    CHECK(text.find("fleeing=") == std::string::npos);
    std::string err;
    const auto parsed = parseSaveText(text, &err);
    INFO(err);
    REQUIRE(parsed);
    CHECK(*parsed == sg);
    const RestoredBattle restored = restoreBattle(*parsed, makeFixtureScenarioSet(), kFixtureTileInfo);
    CHECK(restored.model.state.units[0].fleeMode == 2);
    CHECK(restored.model.state.units[0].fleeTargetHexId == 1923);
    CHECK(restored.model.state.pendingReinforcements[0].fleeMode == 1);
    CHECK(restored.model.state.pendingReinforcements[0].fleeTargetHexId == 0);
}

TEST_CASE("Stage 44: a file without fleemode=/fleetarget= reads (0, 99999); an old fleeing=1 is ignored",
          "[stage44][save]") {
    std::istringstream in(writeSaveText(makeFixtureSave()));
    std::string line, old;
    while (std::getline(in, line)) {
        if (line.rfind("fleemode=", 0) == 0 || line.rfind("fleetarget=", 0) == 0) continue;
        old += line + "\n";
        if (line.rfind("dugin=", 0) == 0) old += "fleeing=1\n";  // what a pre-Stage-44 file carried
    }
    std::string err;
    const auto parsed = parseSaveText(old, &err);
    INFO(err);
    REQUIRE(parsed);
    const RestoredBattle restored = restoreBattle(*parsed, makeFixtureScenarioSet(), kFixtureTileInfo);
    const BattleState& st = restored.model.state;
    REQUIRE_FALSE(st.pendingReinforcements.empty());
    for (const auto* units : {&st.units, &st.pendingReinforcements})
        for (const BattleUnit& u : *units) {
            CAPTURE(u.rosterIndex);
            CHECK(u.fleeMode == 0);
            CHECK(u.fleeTargetHexId == kNoFleeTarget);
        }
}

TEST_CASE("Stage 44: save parsing rejects a flee mode outside 0..2 or a target outside 0..9999 and 99999",
          "[stage44][save]") {
    const std::string source = writeSaveText(makeFixtureSave());
    for (const auto& [from, to] : std::vector<std::pair<std::string, std::string>>{
             {"fleemode=2\n", "fleemode=3\n"},
             {"fleemode=2\n", "fleemode=-1\n"},
             {"fleetarget=1923\n", "fleetarget=10000\n"},
             {"fleetarget=1923\n", "fleetarget=-1\n"}}) {
        INFO(to);
        std::string text = source;
        const auto pos = text.find(from);
        REQUIRE(pos != std::string::npos);
        text.replace(pos, from.size(), to);
        std::string err;
        CHECK_FALSE(parseSaveText(text, &err));
        CHECK_FALSE(err.empty());
    }
    for (const char* edge : {"fleetarget=9999\n", "fleetarget=0\n"}) {
        INFO(edge);
        std::string text = source;
        text.replace(text.find("fleetarget=1923\n"), 16, edge);
        std::string err;
        CHECK(parseSaveText(text, &err));
    }
}

TEST_CASE("Native saves retain visibility settings and discoveries", "[spotting]") {
    SaveGame sg = makeFixtureSave();
    sg.state.fogOfWar = true;
    sg.state.lineOfSight = true;
    sg.state.units[0].spotted = false;
    sg.state.pendingReinforcements[0].spotted = true;  // pre-Display save
    std::string err;
    const auto parsed = parseSaveText(writeSaveText(sg), &err);
    INFO(err);
    REQUIRE(parsed);
    const auto restored = restoreBattle(*parsed, makeFixtureScenarioSet(), kFixtureTileInfo);
    CHECK(restored.model.state.fogOfWar);
    CHECK(restored.model.state.lineOfSight);
    CHECK_FALSE(restored.model.state.units[0].spotted);
    CHECK(restored.model.state.units[1].spotted);
    CHECK_FALSE(restored.model.state.pendingReinforcements[0].spotted);
}

TEST_CASE("Engineering edits survive a native save and reject conflicting changes", "[engineering]") {
    auto save = makeFixtureSave();
    save.state.abatisBuiltHexes = {303};
    save.state.ruinedFortHexes = {505};
    auto text = writeSaveText(save);
    std::string error;
    auto parsed = parseSaveText(text, &error);
    INFO(error);
    REQUIRE(parsed);
    CHECK(*parsed == save);
    text.insert(text.find("abatisbuilt"), "abatisstripped=303\n");
    CHECK_FALSE(parseSaveText(text, &error));
}

TEST_CASE("Version 10: the bridge edits round trip in order with repeats; an older version may not carry "
          "them, and restoreBattle refuses edits its map cannot replay [#333]",
          "[stage333][river]") {
    auto save = makeFixtureSave();
    save.state.pontoonEdits = {505, 303, 505};
    auto text = writeSaveText(save);
    REQUIRE(text.find("pontoonedits=505,303,505\n") != std::string::npos);
    std::string error;
    const auto parsed = parseSaveText(text, &error);
    INFO(error);
    REQUIRE(parsed);
    CHECK(parsed->state.pontoonEdits == save.state.pontoonEdits);
    // The fixture map has no river: the replay fails and the load is refused.
    CHECK_THROWS_AS(restoreBattle(*parsed, makeFixtureScenarioSet(), kFixtureTileInfo), std::runtime_error);
    text.replace(text.find("version=10\n"), 11, "version=9\n");
    CHECK_FALSE(parseSaveText(text, &error));
    save.state.pontoonEdits = {10000};
    CHECK_THROWS_AS(validateSaveState(save), std::runtime_error);
}

TEST_CASE("Panel names round trip independently of roster order", "[namesave149]") {
    SaveGame sg = makeFixtureSave();
    BattleModel m(makeFixtureScenarioSet(), sg.state);
    REQUIRE(renameBattleLeader(m, 2, " Lt. \"X\" "));
    REQUIRE(renameBattleUnit(m, 2, "First"));
    REQUIRE(renameBattleUnit(m, 0, ""));
    sg.state = m.state;
    std::string err;
    const auto parsed = parseSaveText(writeSaveText(sg), &err);
    INFO(err);
    REQUIRE(parsed);
    const auto restored = restoreBattle(*parsed, makeFixtureScenarioSet(), kFixtureTileInfo);
    const auto& model = restored.model;
    CHECK(battleLeaderName(model, 2) == " Lt. \"X\" ");
    CHECK(model.state.leaders[1].renamed);
    CHECK(battleUnitName(model, 2) == "First");
    CHECK(model.state.units[2].nameEdit == "First");
    CHECK(battleUnitName(model, 0) == "");
    CHECK(model.state.units[0].nameEdit == "");
    CHECK(model.set.roster.orgs[0].name == "");
    CHECK(model.state.orgs[0].name == "");
    REQUIRE(renameBattleLeader(m, 2, ""));
    REQUIRE(renameBattleUnit(m, 0, " Last "));
    sg.state = m.state;
    const auto edited = parseSaveText(writeSaveText(sg), &err);
    REQUIRE(edited);
    auto source = makeFixtureScenarioSet();
    source.roster.leaders[1].name = "Reserve";
    const auto again = restoreBattle(*edited, std::move(source), kFixtureTileInfo);
    CHECK(battleLeaderName(again.model, 2) == "");
    CHECK(again.model.state.leaders[1].renamed);
    CHECK(again.model.set.roster.orgs[0].name == " Last ");
    CHECK(again.model.state.orgs[0].name == " Last ");
    sg.state.orgs[0].name = "";
    CHECK_THROWS_AS(restoreBattle(sg, makeFixtureScenarioSet(), kFixtureTileInfo), std::runtime_error);
    sg.state.orgs[0].name = "Unrelated";
    CHECK_THROWS_AS(restoreBattle(sg, makeFixtureScenarioSet(), kFixtureTileInfo), std::runtime_error);
}

TEST_CASE("Save version 9 validates edits and reads version 8 defaults", "[namesave149]") {
    SaveGame sg = makeFixtureSave();
    std::string err;
    std::string legacy = writeSaveText(sg);
    legacy.replace(legacy.find("version=10\n"), 11, "version=8\n");
    for (auto pos = legacy.find("renamed=0\n"); pos != std::string::npos; pos = legacy.find("renamed=0\n"))
        legacy.erase(pos, 10);
    const auto parsed = parseSaveText(legacy, &err);
    INFO(err);
    REQUIRE(parsed);
    CHECK_FALSE(parsed->state.leaders[0].renamed);
    CHECK_FALSE(parsed->state.units[0].nameEdit);
    CHECK_NOTHROW(restoreBattle(*parsed, makeFixtureScenarioSet(), kFixtureTileInfo));
    sg.state.units[0].nameEdit = std::string(30, 'u');
    CHECK_THROWS_AS(validateSaveState(sg), std::runtime_error);
    sg.state.units[0].nameEdit = "";
    sg.version = 8;
    CHECK_THROWS_AS(validateSaveState(sg), std::runtime_error);
    sg.version = 9;
    sg.state.leaders[0].name = "Smith";
    CHECK_THROWS_AS(restoreBattle(sg, makeFixtureScenarioSet(), kFixtureTileInfo), std::runtime_error);
    sg.state.leaders[0].renamed = true;
    sg.state.leaders[0].name = std::string(19, 'l');
    CHECK_THROWS_AS(validateSaveState(sg), std::runtime_error);
    sg.state.leaders[0].name = "bad\nname";
    CHECK_THROWS_AS(validateSaveState(sg), std::runtime_error);
}
