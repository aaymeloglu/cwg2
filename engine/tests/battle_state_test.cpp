#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <filesystem>
#include <stdexcept>
#include <functional>
#include <utility>
#include <string>
#include <vector>

#include "battle/battle_model.h"
#include "corpus_util.h"
#include "gamedata/game_set.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/roster.h"
#include "rules/battle_state.h"
#include "rules/rng.h"
#include "rules/rout_flight.h"
#include "rules_test_util.h"
#include "spread_fixture_text.h"

using namespace cwg2;
using cwg2::rules_test::makeSet;
using cwg2::rules_test::makeUnitWithStats;

TEST_CASE("Stage 40: makeBattleUnit prefers the typed cols 10, 11 and 14 when set, else raw") {
    UnitRecord typed = makeUnitWithStats(1000, 1, 512, 0, 100, 100, 11, 22, 33, /*stat10=*/77,
                                         /*stat11=*/88, /*supply=*/9);
    typed.stat10 = 0;    // the reload's 004ad3b0 copy can write 0; set beats raw
    typed.stat11 = 41;
    // supply left unset: raw col 14
    const BattleState st = buildBattleState(makeSet({typed}));
    REQUIRE(st.units.size() == 1);
    CHECK(st.units[0].stat10 == 0);
    CHECK(st.units[0].stat11 == 41);
    CHECK(st.units[0].supply == 9);
}

TEST_CASE("buildBattleState copies placed units only, raw .UDT order") {
    ScenarioSet set = makeSet({
        makeUnitWithStats(/*id=*/1000, /*side=*/0, /*hexId=*/101, /*arrivalTurn=*/0, /*men=*/50, /*origMen=*/50),
        makeUnitWithStats(/*id=*/1001, /*side=*/0, /*hexId=*/99999, /*arrivalTurn=*/0, 40, 40),  // off-board
        makeUnitWithStats(/*id=*/2000, /*side=*/1, /*hexId=*/303, /*arrivalTurn=*/0, 60, 60),
        makeUnitWithStats(/*id=*/2001, /*side=*/1, /*hexId=*/404, /*arrivalTurn=*/3, 70, 70),  // reinforcement
    });
    BattleState st = buildBattleState(set);
    REQUIRE(st.units.size() == 2);            // placed only
    REQUIRE(st.pendingReinforcements.size() == 1);
    REQUIRE(st.currentSide == 0);             // Confederate opens (orders.md §5a)
    REQUIRE(st.turn == 1);

    CHECK(st.units[0].rosterIndex == 0);
    CHECK(st.units[1].rosterIndex == 2);
    CHECK(st.pendingReinforcements[0].rosterIndex == 3);
}

TEST_CASE("#56 buildBattleState carries the scenario's level= key (0044acf0's [0x4ec18c])") {
    for (const int level : {2, 3}) {
        ScenarioSet set = makeSet({makeUnitWithStats(1000, 0, 101, 0, 50, 50)});
        set.info.level = level;
        CHECK(buildBattleState(set).scenarioLevel == level);
    }
}

TEST_CASE("BattleUnit fields map the pinned roster columns") {
    ScenarioSet set = makeSet({
        makeUnitWithStats(/*id=*/1000, /*side=*/1, /*hexId=*/512, /*arrivalTurn=*/0, /*men=*/123,
                /*origMen=*/456, /*stat7=*/11, /*stat8=*/22, /*stat9=*/33, /*stat10=*/77,
                /*stat11=*/88, /*supply=*/9, /*dugIn=*/true, /*movePoints=*/14),
    });
    BattleState st = buildBattleState(set);
    REQUIRE(st.units.size() == 1);
    const BattleUnit& u = st.units[0];
    CHECK(u.side == 1);
    CHECK(u.hexId == 512);
    CHECK(u.men == 123);
    CHECK(u.origMen == 456);
    CHECK(u.stat7 == 11);
    CHECK(u.stat8 == 22);
    CHECK(u.stat9 == 33);
    CHECK(u.stat10 == 77);
    CHECK(u.stat11 == 88);
    CHECK(u.supply == 9);       // .UDT col 14 -> roster +0x9c
    CHECK(u.mp == 14);          // .UDT col 15 -> roster +0xa0
    CHECK(u.dugIn == true);     // raw field 25 -> roster +0xd0 (00405ff0 case 0x19; #205)
    CHECK(u.formation == 0);
    CHECK(u.fleeMode == 0);                   // .UDT f30 -> +0xe4
    CHECK(u.fleeTargetHexId == kNoFleeTarget);  // .UDT f34 -> +0xe8
    CHECK(u.fired == false);    // always false at build (pre half-start-reset postcondition)
}

TEST_CASE("buildBattleState reads the flee state from .UDT f30 and f34 with 00405ff0's clamps "
          "[RE pins-rout-target.md headline 1]",
          "[stage44]") {
    // f30 -> +0xe4 kept in 0..2, else 0; f34 -> +0xe8 kept in 0..9999, else 99999.
    const std::vector<std::pair<std::string, std::string>> rows = {
        {"2", "1923"}, {"1", "0"}, {"3", "9999"}, {"-1", "10000"}, {"0", "10025464"}, {"0", "-5"}};
    std::vector<UnitRecord> units;
    for (size_t i = 0; i < rows.size(); ++i) {
        UnitRecord u = makeUnitWithStats(1000 + int(i), 0, 101 + int(i), 0, 100, 100);
        u.raw[30] = rows[i].first;
        u.raw[34] = rows[i].second;
        units.push_back(u);
    }
    // A reinforcement takes the same build.
    UnitRecord pending = makeUnitWithStats(1100, 1, 99999, /*arrivalTurn=*/3, 100, 100);
    pending.raw[30] = "2";
    pending.raw[34] = "707";
    units.push_back(pending);
    const BattleState st = buildBattleState(makeSet(units));
    REQUIRE(st.units.size() == rows.size());
    const std::vector<std::pair<int, int>> want = {{2, 1923}, {1, 0},        {0, 9999},
                                                   {0, 99999}, {0, 99999}, {0, 99999}};
    for (size_t i = 0; i < want.size(); ++i) {
        CAPTURE(i);
        CHECK(st.units[i].fleeMode == want[i].first);
        CHECK(st.units[i].fleeTargetHexId == want[i].second);
    }
    REQUIRE(st.pendingReinforcements.size() == 1);
    CHECK(st.pendingReinforcements[0].fleeMode == 2);
    CHECK(st.pendingReinforcements[0].fleeTargetHexId == 707);
}

TEST_CASE("[corpus] TUTOR2.UDT row 23 (unit 1002, routed) loads flee mode 2 toward supply hex 1923 "
          "[RE pins-rout-target.md headline 10]",
          "[stage44][corpus]") {
    const std::filesystem::path udt = cwg2::test::corpusDataRoot() / "CWG2DATA" / "SAVEGAME" / "TUTOR2.UDT";
    if (!std::filesystem::exists(udt)) SKIP("corpus not present");
    const std::vector<UnitRecord> units = loadUnits(udt);
    // File line 23 (the file opens with a blank line).
    const auto rec = std::find_if(units.begin(), units.end(), [](const UnitRecord& u) { return u.id == 1002; });
    REQUIRE(rec != units.end());
    const int rosterIdx = int(rec - units.begin());
    const BattleState st = buildBattleState(makeSet(units));
    const auto it = std::find_if(st.units.begin(), st.units.end(),
                                 [&](const BattleUnit& u) { return u.rosterIndex == rosterIdx; });
    REQUIRE(it != st.units.end());
    CHECK(it->hexId == 1105);
    CHECK(it->fleeMode == 2);
    CHECK(it->fleeTargetHexId == 1923);
    // Every other unit holds mode 0; f34's shipped 0 survives the clamp as 0, 99999 as none.
    for (const BattleUnit& u : st.units) {
        if (u.rosterIndex == rosterIdx) continue;
        CAPTURE(u.rosterIndex);
        CHECK(u.fleeMode == 0);
        CHECK((u.fleeTargetHexId == 0 || u.fleeTargetHexId == kNoFleeTarget));
    }
}

TEST_CASE("buildBattleState seeds dug-in from .UDT field 25, not field 26 [RE 00405ff0 case 0x19; #205]",
          "[stage41]") {
    // Field 25 -> +0xd0 (40633c); field 26 is the combat counter +0xd4 (40634a), not dug-in.
    UnitRecord only25 = makeUnitWithStats(1000, 0, 512, 0, 100, 100);
    only25.raw[25] = "1";
    UnitRecord only26 = makeUnitWithStats(1001, 0, 513, 0, 100, 100);
    only26.raw[26] = "7";
    const BattleState st = buildBattleState(makeSet({only25, only26}));
    REQUIRE(st.units.size() == 2);
    CHECK(st.units[0].dugIn == true);
    CHECK(st.units[1].dugIn == false);
}

TEST_CASE("buildBattleState seeds the combat counter from .UDT field 26, unclamped, and menAtStart from men, "
          "reinforcements included [RE 00405ff0 case 0x1a, 40634a]",
          "[stage41]") {
    UnitRecord onBoard = makeUnitWithStats(1000, 0, 512, 0, /*men=*/321, /*origMen=*/400);
    onBoard.raw[26] = "7";
    onBoard.raw[25] = "0";
    // 40634a is a plain atoi store: a value past the tails' cap of 40 loads as is.
    UnitRecord pending = makeUnitWithStats(1001, 1, 99999, /*arrivalTurn=*/3, /*men=*/650, /*origMen=*/700);
    pending.raw[26] = "55";
    const BattleState st = buildBattleState(makeSet({onBoard, pending}));
    REQUIRE(st.units.size() == 1);
    REQUIRE(st.pendingReinforcements.size() == 1);
    CHECK(st.units[0].combatCounter == 7);
    CHECK_FALSE(st.units[0].dugIn);
    CHECK(st.units[0].menAtStart == 321);
    CHECK(st.units[0].menAtRemoval == -1);
    CHECK(st.pendingReinforcements[0].combatCounter == 55);
    CHECK(st.pendingReinforcements[0].menAtStart == 650);
}

TEST_CASE("corpus: BULL1's Boone's Sharpshooters start dug in, as the oracle shows [RE 00405ff0; #205]",
          "[stage41][corpus]") {
    const std::filesystem::path root = cwg2::test::corpusDataRoot();
    if (!std::filesystem::exists(root / "CWG2DATA")) SKIP("game data not present");
    const GameDataPaths paths{root / "CWG2DATA"};
    const ScenarioSet set = loadScenarioSet(paths, paths.scenarioDir() / "BULL1.NSC");
    const BattleState st = buildBattleState(set);
    // The 2026-07-11 dyntrace reads +0xd0 = 1 for id 2006 before its first attack
    // (re/notes/combat.md, "+0xd0 dugInFlags"); its .UDT row has f25 = 1, f26 = 0.
    int boone = 0, dug = 0, f25 = 0;
    for (const auto* list : {&st.units, &st.pendingReinforcements})
        for (const BattleUnit& u : *list) {
            const UnitRecord& r = set.roster.units[size_t(u.rosterIndex)];
            if (r.id == 2006) {
                ++boone;
                CHECK(u.dugIn);
            }
            dug += u.dugIn ? 1 : 0;
            f25 += (r.raw.size() > 25 && r.raw[25] == "1") ? 1 : 0;
        }
    CHECK(boone == 1);
    CHECK(dug == f25);
    CHECK(dug > 0);
}

TEST_CASE("buildBattleState seeds formation from the pinned .UDT column (field 18, roster +0xb0)") {
    ScenarioSet set = makeSet({
        makeUnitWithStats(/*id=*/1000, 0, /*hexId=*/101, 0, 50, 50, 10, 20, 30, 60, 65, 8,
                          /*dugIn=*/false, /*movePoints=*/18, /*formation=*/1),
        makeUnitWithStats(/*id=*/1001, 0, /*hexId=*/202, 0, 50, 50, 10, 20, 30, 60, 65, 8,
                          /*dugIn=*/false, /*movePoints=*/18, /*formation=*/0),
    });
    BattleState st = buildBattleState(set);
    REQUIRE(st.units.size() == 2);
    CHECK(st.units[0].formation == 1);  // [RE roster.h: field 18 == 1]
    CHECK(st.units[1].formation == 0);  // [RE roster.h: field 18 == 0]
}

TEST_CASE("buildBattleState seeds moralePool from Scenario::morale[0..1] in [Confederate, Union] "
          "order -- Stage 10 Task 7/8 pin (battle_state.h's own moralePool citation), mirrors "
          "supplyPool's own seed shape exactly") {
    ScenarioSet set = makeSet({makeUnitWithStats(/*id=*/1000, /*side=*/0, /*hexId=*/101, /*arrivalTurn=*/0,
                                                 /*men=*/50, /*origMen=*/50)});
    set.info.morale = {800, 500};
    BattleState st = buildBattleState(set);
    CHECK(st.moralePool == std::array<int, 2>{800, 500});
}

TEST_CASE("buildBattleState leaves moralePool at 0/0 when Scenario::morale is missing or short -- "
          "disclosed, not fabricated (Task 7's own corpus check: never fires on real .SCF content, "
          "all 213 shipped files carry morale= with exactly 2 fields)") {
    ScenarioSet emptySet = makeSet({makeUnitWithStats(1000, 0, 101, 0, 50, 50)});
    REQUIRE(emptySet.info.morale.empty());  // [INV] makeSet's own default -- no morale key set
    CHECK(buildBattleState(emptySet).moralePool == std::array<int, 2>{0, 0});

    ScenarioSet shortSet = makeSet({makeUnitWithStats(1000, 0, 101, 0, 50, 50)});
    shortSet.info.morale = {900};  // only one field -- the "short" case
    CHECK(buildBattleState(shortSet).moralePool == std::array<int, 2>{0, 0});
}

TEST_CASE("stacking cap: third unit in a hex is rejected at build") {
    ScenarioSet set = makeSet({
        makeUnitWithStats(1000, 0, /*hexId=*/707, 0, 50, 50),
        makeUnitWithStats(1001, 0, /*hexId=*/707, 0, 50, 50),
        makeUnitWithStats(1002, 0, /*hexId=*/707, 0, 50, 50),  // third unit, same hex -- 00405ff0's cap
    });
    REQUIRE_THROWS_AS(buildBattleState(set), std::runtime_error);
}

TEST_CASE("unitsAt starts in roster order at load, matching Placement's contract") {
    ScenarioSet set = makeSet({
        makeUnitWithStats(1000, 0, /*hexId=*/707, 0, 50, 50),
        makeUnitWithStats(1001, 0, /*hexId=*/808, 0, 50, 50),
        makeUnitWithStats(1002, 0, /*hexId=*/707, 0, 50, 50),
    });
    BattleState st = buildBattleState(set);
    REQUIRE(st.units.size() == 3);
    CHECK(st.unitsAt(707) == std::vector<int>{0, 2});
    CHECK(st.unitsAt(808) == std::vector<int>{1});
    CHECK(st.unitsAt(99999).empty());  // never null, per Placement's own contract
}

TEST_CASE("fixed-roll Rng override forces the pinned value") {
    FixedRng rng(100);  // the g_fixed_random hook
    REQUIRE(rng.roll(0, 32767) == 100);
}

TEST_CASE("StdRng stays within the requested inclusive range") {
    StdRng rng(12345);
    for (int i = 0; i < 200; ++i) {
        const int v = rng.roll(3, 9);
        CHECK(v >= 3);
        CHECK(v <= 9);
    }
}

TEST_CASE("StdRng::serializeState/deserializeState round-trip: a fresh, "
          "differently-seeded engine reproduces the serialized engine's "
          "exact next 100 rolls") {
    StdRng source(777);
    for (int i = 0; i < 37; ++i) source.roll(0, 32767);  // advance the stream some
    const std::string state = source.serializeState();

    std::vector<int> expected;
    for (int i = 0; i < 100; ++i) expected.push_back(source.roll(1, 6000));

    StdRng restored(999999);  // deliberately a DIFFERENT seed than source's
    REQUIRE(restored.deserializeState(state));
    std::vector<int> actual;
    for (int i = 0; i < 100; ++i) actual.push_back(restored.roll(1, 6000));

    CHECK(actual == expected);
}

TEST_CASE("StdRng::deserializeState on garbage text fails and leaves the "
          "engine unchanged") {
    StdRng rng(42);
    for (int i = 0; i < 10; ++i) rng.roll(0, 100);
    const std::string before = [&] {
        StdRng probe(42);
        for (int i = 0; i < 10; ++i) probe.roll(0, 100);
        return probe.serializeState();
    }();
    CHECK(rng.serializeState() == before);

    REQUIRE_FALSE(rng.deserializeState("not a valid mt19937 state at all"));
    CHECK(rng.serializeState() == before);  // untouched by the failed parse
}

TEST_CASE("rebuildUnitIndex reconstructs occupancy of live units, "
          "matching a from-scratch buildBattleState equivalent") {
    ScenarioSet set = makeSet({
        makeUnitWithStats(1000, 0, /*hexId=*/707, 0, 50, 50),
        makeUnitWithStats(1001, 0, /*hexId=*/808, 0, 50, 50),
        makeUnitWithStats(1002, 0, /*hexId=*/707, 0, 50, 50),
    });
    const BattleState reference = buildBattleState(set);  // the ground truth

    BattleState scrambled;
    scrambled.units = reference.units;
    REQUIRE(scrambled.unitsAt(707).empty());  // stale before the rebuild

    scrambled.rebuildUnitIndex();

    CHECK(scrambled.unitsAt(707) == reference.unitsAt(707));
    CHECK(scrambled.unitsAt(808) == reference.unitsAt(808));
    CHECK(scrambled.unitsAt(99999).empty());

    scrambled.moveUnit(0, 909);
    CHECK(scrambled.unitsAt(707) == std::vector<int>{2});
    CHECK(scrambled.unitsAt(909) == std::vector<int>{0});
}

TEST_CASE("applyHexOrder restores a movement-formed (non-ascending) stack's lived "
          "order; multiOccupantHexOrders captures exactly the multi-occupant hexes") {
    ScenarioSet set = makeSet({
        makeUnitWithStats(1000, 0, /*hexId=*/707, 0, 50, 50),
        makeUnitWithStats(1001, 0, /*hexId=*/808, 0, 50, 50),
        makeUnitWithStats(1002, 0, /*hexId=*/909, 0, 50, 50),
    });
    BattleState st = buildBattleState(set);
    REQUIRE(st.units.size() == 3);
    st.moveUnit(0, 909);  // slot 0 (built at 707) arrives at 909 AFTER slot 2 was already there
    REQUIRE(st.unitsAt(909) == std::vector<int>{2, 0});  // lived order: 2 first, 0 second -- non-ascending

    const auto orders = st.multiOccupantHexOrders();
    REQUIRE(orders.size() == 1);
    CHECK(orders[0].first == 909);
    CHECK(orders[0].second == std::vector<int>{2, 0});

    st.rebuildUnitIndex();  // the load path's own membership-only rebuild -- LOSES the lived order
    REQUIRE(st.unitsAt(909) == std::vector<int>{0, 2});  // now ascending, NOT the lived order anymore

    REQUIRE(st.applyHexOrder(909, orders[0].second));  // restore the lived order
    CHECK(st.unitsAt(909) == std::vector<int>{2, 0});  // back to non-ascending -- the mutation tooth
}

TEST_CASE("applyHexOrder rejects a non-permutation and leaves the hex untouched [INV]") {
    ScenarioSet set = makeSet({
        makeUnitWithStats(1000, 0, /*hexId=*/707, 0, 50, 50),
        makeUnitWithStats(1001, 0, /*hexId=*/707, 0, 50, 50),
    });
    BattleState st = buildBattleState(set);
    REQUIRE(st.unitsAt(707) == std::vector<int>{0, 1});

    CHECK_FALSE(st.applyHexOrder(707, {0}));         // missing an occupant
    CHECK_FALSE(st.applyHexOrder(707, {0, 1, 5}));   // extra/unknown index
    CHECK_FALSE(st.applyHexOrder(707, {0, 0}));      // duplicate, not a real permutation
    CHECK(st.unitsAt(707) == std::vector<int>{0, 1});  // untouched by every rejected call

    CHECK(st.applyHexOrder(707, {1, 0}));  // a genuine permutation IS accepted
    CHECK(st.unitsAt(707) == std::vector<int>{1, 0});
}

TEST_CASE("BattleModel's restore constructor splices a BattleState in place of "
          "buildBattleState AND leaves unitsAt() consistent") {
    ScenarioSet set = makeSet({
        makeUnitWithStats(1000, 0, /*hexId=*/707, 0, 50, 50),
        makeUnitWithStats(1001, 0, /*hexId=*/808, 0, 50, 50),
        makeUnitWithStats(1002, 0, /*hexId=*/707, 0, 50, 50),
    });
    BattleState restored = buildBattleState(set);
    restored.turn = 9;
    restored.currentSide = 1;
    BattleState bulkRestored;
    bulkRestored.turn = restored.turn;
    bulkRestored.currentSide = restored.currentSide;
    bulkRestored.units = restored.units;

    REQUIRE_THROWS_AS(BattleModel(set, bulkRestored), std::runtime_error);
    bulkRestored.rebuildUnitIndex();
    BattleModel m(set, std::move(bulkRestored));

    CHECK(m.state.turn == 9);
    CHECK(m.state.currentSide == 1);
    CHECK(m.state.unitsAt(707) == restored.unitsAt(707));
    CHECK(m.state.unitsAt(808) == restored.unitsAt(808));
}

TEST_CASE("BattleModel load restores roster order across the board (#101)") {
    ScenarioSet set = makeSet({
        makeUnitWithStats(1000, 0, 101, 0, 50, 50),
        makeUnitWithStats(1001, 0, 202, 0, 50, 50),
        makeUnitWithStats(1002, 0, 303, 0, 50, 50),
    });
    BattleState state = buildBattleState(set);
    state.moveUnit(0, 303);
    REQUIRE(state.unitsAt(303) == std::vector<int>{2, 0});
    const BattleModel model(set, state);
    CHECK(model.state.unitsAt(303) == std::vector<int>{0, 2});
    REQUIRE(state.applyHexOrder(303, {0, 2}));
    CHECK(model.state == state);
}

TEST_CASE("full state equality observes future-gameplay fields and ignores vacated hex history") {
    BattleState base = buildBattleState(makeSet({
        makeUnitWithStats(1000, 0, 101, 0, 50, 50),
        makeUnitWithStats(1001, 0, 101, 0, 50, 50),
        makeUnitWithStats(1002, 1, 202, 3, 50, 50),
    }));
    base.leaders.emplace_back();
    const std::vector<std::function<void(BattleState&)>> changes = {
        [](auto& s) { ++s.units[0].stat7; },
        [](auto& s) { ++s.units[0].stat8; },
        [](auto& s) { ++s.units[0].stat9; },
        [](auto& s) { ++s.units[0].stat10; },
        [](auto& s) { ++s.units[0].stat11; },
        [](auto& s) { --s.units[0].mp; },
        [](auto& s) { s.units[0].attackedFromDir[2] = true; },
        [](auto& s) { s.units[0].outcomeCode = 2; },
        [](auto& s) { ++s.units[0].historyStat; },
        [](auto& s) { ++s.pendingReinforcements[0].arrivalTurn; },
        [](auto& s) { ++s.leaders[0].u7; },
        [](auto& s) { s.vpOwner[101] = 1; },
        [](auto& s) { s.applyHexOrder(101, {1, 0}); },
        [](auto& s) { s.evictUnit(0); }, // detects stale/missing membership too
    };
    for (size_t i = 0; i < changes.size(); ++i) {
        INFO("state difference " << i);
        BattleState changed = base;
        changes[i](changed);
        CHECK(changed != base);
    }
    BattleState moved = base;
    moved.moveUnit(1, 303);
    moved.moveUnit(1, 101);
    CHECK(moved == base);
    CHECK(moved.hasValidUnitIndex());
}

TEST_CASE("occupancy rebuild excludes destroyed, off-board and pending units") {
    BattleState state;
    BattleUnit live;
    live.men = 50;
    live.hexId = 505;
    state.addUnit(live);
    state.addUnit(live);
    state.units[0].men = 0;
    state.evictUnit(0);
    BattleUnit offBoard = live;
    offBoard.hexId = 99999;
    state.addUnit(offBoard);
    BattleUnit pending = live;
    pending.arrivalTurn = 2;
    state.pendingReinforcements.push_back(pending);
    REQUIRE(state.unitsAt(505) == std::vector<int>{1});
    REQUIRE(state.hasValidUnitIndex());
    const BattleState before = state;
    state.rebuildUnitIndex();
    CHECK(state == before);
    state.moveUnit(0, 606); // a destroyed slot cannot re-enter occupancy
    CHECK(state.unitsAt(606).empty());
    CHECK(state.hasValidUnitIndex());
}

namespace {

// UNITTYPE rows with the Branch column (+0x44, spread.md): 9001 -> branch 1001.
SpreadTable unitTypesWithBranch() {
    SpreadTable t;
    t.header = {"ID", "MP", "class", "Stack", "Branch"};
    t.rows = {{"9001", "5", "1", "1", "1001"}};
    return t;
}

}  // namespace

TEST_CASE("buildBattleState snapshots the org table the leader chain reads [RE 00408b70]", "[stage15][leader-data]") {
    LeaderRecord commander;
    commander.id = 5000;
    commander.branchId = 1001;
    commander.rankId = 1008;
    commander.outOfAction = true;
    LeaderRecord reserve;
    reserve.id = 5001;
    reserve.rankId = 1009;

    OrgRecord brigade;
    brigade.id = 120;
    brigade.side = 0;
    brigade.orgLevel = 2;
    brigade.unitTypeId = 9001;  // .ORG f3 = unit-type id (org.md)
    brigade.corpsOrgId = 100;
    brigade.divisionOrgId = 110;
    brigade.brigadeOrgId = 120;
    brigade.leaderId = 5000;
    brigade.u18 = 5001;  // .ORG f18 differs from f5 here
    brigade.leaderPool = {99999, 5001, 99999, 99999};
    OrgRecord orphan = brigade;  // no unit names it
    orphan.id = 130;
    orphan.brigadeOrgId = 130;
    orphan.leaderId = 5001;
    orphan.u18 = 99999;
    orphan.leaderPool = {99999, 99999, 99999, 99999};

    UnitRecord u = cwg2::rules_test::makeUnit(1, 0, 101, 0, 9001);
    u.orgNodeId = 120;
    u.leaderId = 5000;

    ScenarioSet set;
    set.roster = resolveRoster({u}, {commander, reserve}, {brigade, orphan}, unitTypesWithBranch(),
                               cwg2::rules_test::idOnlyTable());
    set.branches = cwg2::test::infantryBranchTable();
    set.ranks = cwg2::test::shippedRankTable();
    const BattleState st = buildBattleState(set);

    REQUIRE(st.orgs.size() == 2);
    const OrgState& o = st.orgs[0];
    CHECK(o.id == 120);
    CHECK(o.side == 0);
    CHECK(o.level == 2);
    CHECK(o.ancestorIds == std::array<int, 3>{100, 110, 120});
    CHECK(o.branchId == 1001);
    CHECK(o.hasUnit);                       // the unit's .UDT f1 names it (408c05)
    CHECK_FALSE(st.orgs[1].hasUnit);
    CHECK(o.u18LeaderIdx == 1);
    CHECK(o.commanderIdx == 0);
    CHECK(o.poolIdx == std::array<int, 4>{-1, 1, -1, -1});  // 99999 slots stay empty
    // Brigade level 2: Confederate slot 2 -> RANK idx 6..8, Union slot 6 -> 7..9.
    CHECK(o.bandMaxRankIdx == std::array<int, 2>{6, 7});
    CHECK(o.bandMinRankIdx == std::array<int, 2>{8, 9});
    CHECK(o.mintRankId == 1009);            // Confederate brigade min rank (00462ff3)

    REQUIRE(st.units.size() == 1);
    CHECK(st.units[0].orgIdx == 0);
    CHECK(st.leaders[0].branchId == 1001);
    CHECK(st.leaders[0].rankId == 1008);
    CHECK(st.leaders[0].rankIdx == 7);
    CHECK(st.leaders[0].outOfAction);
    CHECK(st.leaders[1].rankIdx == 8);
}

TEST_CASE("Stage 40: buildBattleState seeds names, the minted and wounded flags, and home org ids "
          "[RE 00408b70 org pass]", "[stage40]") {
    LeaderRecord commander;  // named only by org 120's commander slot
    commander.id = 5000;
    commander.commandId = 777;  // .LDR f12; the org pass overwrites it
    commander.woundedThisBattle = true;
    commander.name = "John Gordon";
    commander.portraitGfxId = 9;
    LeaderRecord reserve;  // org 120's f18 and pool, then org 130's commander: the last naming org is 130
    reserve.id = 5001;
    reserve.commandId = 120;
    reserve.minted = true;
    reserve.name = "Bde Leader #0";  // a carried mint: 00462f90 built this name
    reserve.portraitGfxId = 13;      // and drew this portrait
    LeaderRecord unnamed;  // no org names him: keeps .LDR f12
    unnamed.id = 5002;
    unnamed.commandId = 4242;

    OrgRecord brigade;
    brigade.id = 120;
    brigade.name = "Gordon's Bde";
    brigade.leaderId = 5000;
    brigade.u18 = 5001;
    brigade.leaderPool = {99999, 5001, 99999, 99999};
    OrgRecord other = brigade;
    other.id = 130;
    other.name = "Early's Bde";
    other.leaderId = 5001;
    other.u18 = 99999;
    other.leaderPool = {99999, 99999, 99999, 99999};

    ScenarioSet set;
    set.roster = resolveRoster({}, {commander, reserve, unnamed}, {brigade, other}, unitTypesWithBranch(),
                               cwg2::rules_test::idOnlyTable());
    const BattleState st = buildBattleState(set);

    REQUIRE(st.orgs.size() == 2);
    CHECK(st.orgs[0].name == "Gordon's Bde");
    CHECK(st.orgs[1].name == "Early's Bde");
    REQUIRE(st.leaders.size() == 3);
    CHECK(st.leaders[0].homeOrgId == 120);
    CHECK(st.leaders[1].homeOrgId == 130);
    CHECK(st.leaders[2].homeOrgId == 4242);
    CHECK(st.leaders[0].woundedThisBattle);
    CHECK_FALSE(st.leaders[0].minted);
    CHECK(st.leaders[1].minted);
    CHECK_FALSE(st.leaders[1].woundedThisBattle);
    CHECK(st.leaders[0].name.empty());  // a file leader's name is its record's
    CHECK(st.leaders[1].name == "Bde Leader #0");  // a carried mint's is seeded (0041d5a0 reads it)
    CHECK(st.leaders[0].portraitGfxId == 0);  // a file leader's portrait is its record's
    CHECK(st.leaders[1].portraitGfxId == 13);  // a carried mint's goes back to his record at the fold
}

TEST_CASE("an org named only by a unit's attached-org field still has a unit [RE 408c1b]", "[stage15][leader-data]") {
    OrgRecord host;
    host.id = 120;
    OrgRecord attached;
    attached.id = 300;
    UnitRecord u = cwg2::rules_test::makeUnit(1, 0, 101, 0, 9001);
    u.orgNodeId = 120;
    u.attachedOrgId = 300;  // .UDT f22
    ScenarioSet set;
    set.roster = resolveRoster({u}, {}, {host, attached}, cwg2::rules_test::idOnlyTable(),
                               cwg2::rules_test::idOnlyTable());
    const BattleState st = buildBattleState(set);
    REQUIRE(st.orgs.size() == 2);
    CHECK(st.orgs[0].hasUnit);
    CHECK(st.orgs[1].hasUnit);
}

TEST_CASE("an org whose branch has no BRANCH row gets no rank band and the sentinel mint rank",
          "[stage15][leader-data]") {
    OrgRecord o;
    o.id = 120;
    o.orgLevel = 2;
    o.unitTypeId = 9001;
    ScenarioSet set;  // no BRANCH/RANK rows: a hand-built fixture
    set.roster = resolveRoster({}, {}, {o}, unitTypesWithBranch(), cwg2::rules_test::idOnlyTable());
    const BattleState st = buildBattleState(set);
    REQUIRE(st.orgs.size() == 1);
    CHECK(st.orgs[0].branchId == 1001);
    CHECK(st.orgs[0].bandMaxRankIdx == std::array<int, 2>{-1, -1});
    CHECK(st.orgs[0].bandMinRankIdx == std::array<int, 2>{-1, -1});
    CHECK(st.orgs[0].mintRankId == 99999);
}

TEST_CASE("corpus: BULL1's org 0 and its commander snapshot [RE 00408b70]", "[stage15][leader-data][corpus]") {
    const std::filesystem::path root = cwg2::test::corpusDataRoot();
    if (!std::filesystem::exists(root / "CWG2DATA")) SKIP("game data not present");
    const GameDataPaths paths{root / "CWG2DATA"};
    const ScenarioSet set = loadScenarioSet(paths, paths.scenarioDir() / "BULL1.NSC");
    const BattleState st = buildBattleState(set);
    REQUIRE(st.orgs.size() == 178);
    REQUIRE(st.leaders.size() == 193);
    int withUnit = 0, withPool = 0;
    for (const OrgState& o : st.orgs) {
        withUnit += o.hasUnit ? 1 : 0;
        withPool += (o.poolIdx != std::array<int, 4>{-1, -1, -1, -1}) ? 1 : 0;
    }
    CHECK(withUnit == 47);
    CHECK(withPool == 9);
    const OrgState& bonham = st.orgs[0];  // "Bonham's Bde"
    CHECK(bonham.id == 1002);
    CHECK(bonham.level == 2);
    CHECK(bonham.ancestorIds == std::array<int, 3>{1000, 1001, 1002});
    CHECK(bonham.branchId == 1001);
    CHECK(bonham.commanderIdx == 2);
    CHECK(bonham.u18LeaderIdx == 2);
    CHECK(bonham.bandMaxRankIdx == std::array<int, 2>{6, 7});
    CHECK(bonham.bandMinRankIdx == std::array<int, 2>{8, 9});
    CHECK(bonham.mintRankId == 1009);
    CHECK(st.leaders[2].branchId == 1001);
    CHECK(st.leaders[2].rankId == 1008);
    CHECK(st.leaders[2].rankIdx == 7);
    CHECK_FALSE(st.leaders[2].outOfAction);
}

TEST_CASE("leader health and side come from .LDR fields 10 and 3 [RE 00407040 +0x78/+0x54]",
          "[stage15][leader-data]") {
    LeaderRecord commander;
    commander.id = 5000;
    commander.health = 59;  // a scenario-authored wound
    commander.side = 0;
    LeaderRecord unionReserve;
    unionReserve.id = 5001;
    unionReserve.health = 99;
    unionReserve.side = 1;  // named by no unit or pool
    UnitRecord u = cwg2::rules_test::makeUnit(1, 0, 101, 0, 9001);
    u.leaderId = 5000;
    ScenarioSet set;
    set.roster = resolveRoster({u}, {commander, unionReserve}, {}, cwg2::rules_test::idOnlyTable(),
                               cwg2::rules_test::idOnlyTable());
    const BattleState st = buildBattleState(set);
    REQUIRE(st.leaders.size() == 2);
    CHECK(st.leaders[0].health == 59);
    CHECK(st.leaders[1].health == 99);
    CHECK(st.leaders[0].side == 0);
    CHECK(st.leaders[1].side == 1);
}

TEST_CASE("corpus: every leader's starting health is its .LDR field 10 (HARDEE1, WASH2) [RE combat.md Q10]",
          "[stage15][leader-data][corpus]") {
    const std::filesystem::path root = cwg2::test::corpusDataRoot();
    if (!std::filesystem::exists(root / "CWG2DATA")) SKIP("game data not present");
    const GameDataPaths paths{root / "CWG2DATA"};
    for (const char* stem : {"HARDEE1", "WASH2"}) {
        INFO(stem);
        const ScenarioSet set = loadScenarioSet(paths, paths.scenarioDir() / (std::string(stem) + ".NSC"));
        const BattleState st = buildBattleState(set);
        REQUIRE(st.leaders.size() == set.roster.leaders.size());
        int not99 = 0;
        for (size_t i = 0; i < st.leaders.size(); ++i) {
            CHECK(st.leaders[i].health == std::stoi(set.roster.leaders[i].raw.at(10)));
            CHECK(st.leaders[i].side == std::stoi(set.roster.leaders[i].raw.at(3)));
            not99 += st.leaders[i].health != 99 ? 1 : 0;
        }
        CHECK(not99 == 1);  // HARDEE1 one leader at 80, WASH2 one at 59
    }
}

TEST_CASE("org leader joins take the LAST leader row with a duplicated id [RE 00408b70 408d3e/408d60/408d93]",
          "[stage15][leader-data]") {
    LeaderRecord first;
    first.id = 5000;
    LeaderRecord second = first;  // the same .LDR id on a later row
    OrgRecord o;
    o.id = 120;
    o.leaderId = 5000;
    o.u18 = 5000;
    o.leaderPool = {5000, 99999, 99999, 99999};
    ScenarioSet set;
    set.roster = resolveRoster({}, {first, second}, {o}, cwg2::rules_test::idOnlyTable(),
                               cwg2::rules_test::idOnlyTable());
    const BattleState st = buildBattleState(set);
    REQUIRE(st.orgs.size() == 1);
    CHECK(st.orgs[0].commanderIdx == 1);
    CHECK(st.orgs[0].u18LeaderIdx == 1);
    CHECK(st.orgs[0].poolIdx == std::array<int, 4>{1, -1, -1, -1});
}

TEST_CASE("#218 a unit's org and attached-org joins take the LAST org row with a duplicated id "
          "[RE 00408b70 408bfc..408c2e]",
          "[stage56]") {
    OrgRecord first;
    first.id = 120;
    OrgRecord second = first;  // the same .ORG id on a later row
    UnitRecord u;
    u.orgNodeId = 120;      // .UDT f1 -> unit +8 (408c02)
    u.attachedOrgId = 120;  // .UDT f22 -> unit +0xc4 (408c15)
    const Roster roster = resolveRoster({u}, {}, {first, second}, cwg2::rules_test::idOnlyTable(),
                                        cwg2::rules_test::idOnlyTable());
    CHECK(roster.orgIndex(roster.units[0]) == 1);
    CHECK(roster.orgIndexById(120) == 1);
}

TEST_CASE("corpus: CHAMP1 org 98's pool resolves the duplicated .LDR id 21012 to its last row [RE 00408b70 408d93]",
          "[stage15][leader-data][corpus]") {
    const std::filesystem::path root = cwg2::test::corpusDataRoot();
    if (!std::filesystem::exists(root / "CWG2DATA")) SKIP("game data not present");
    const GameDataPaths paths{root / "CWG2DATA"};
    const ScenarioSet set = loadScenarioSet(paths, paths.scenarioDir() / "CHAMP1.NSC");
    REQUIRE(set.roster.leaders.size() > 1039);
    CHECK(set.roster.leaders[340].id == 21012);   // J.W. Estes
    CHECK(set.roster.leaders[1039].id == 21012);  // W.H. Scales
    const BattleState st = buildBattleState(set);
    REQUIRE(st.orgs.size() > 98);
    CHECK(st.orgs[98].id == 20110);
    CHECK(st.orgs[98].poolIdx == std::array<int, 4>{726, 1039, -1, -1});
}

// #77 (pins-77.md §7): the owner byte at load is .MHX field 7 where it is 0 or 1 (413fa1), then each
// at-start unit's side on its hex (00412950's occupant loop, 412b1d). Field 7 == 2 is unowned (no
// entry). A pending reinforcement, an off-board unit and a unit off the map stamp nothing.
TEST_CASE("#77 buildBattleState seeds the owner byte from field 7, then each placed unit's hex") {
    ScenarioSet set = makeSet({
        makeUnitWithStats(/*id=*/1, /*side=*/1, /*hexId=*/0, /*arrivalTurn=*/0, 50, 50),     // over field 7 == 0
        makeUnitWithStats(/*id=*/2, /*side=*/0, /*hexId=*/1, /*arrivalTurn=*/0, 50, 50),     // over field 7 == 2
        makeUnitWithStats(/*id=*/3, /*side=*/1, /*hexId=*/102, /*arrivalTurn=*/3, 50, 50),   // pending
        makeUnitWithStats(/*id=*/4, /*side=*/1, /*hexId=*/99999, /*arrivalTurn=*/0, 50, 50), // off-board
        makeUnitWithStats(/*id=*/5, /*side=*/1, /*hexId=*/505, /*arrivalTurn=*/0, 50, 50),   // off the 2x3 map
    });
    set.map.info.xsize = 2;
    set.map.info.ysize = 3;
    const std::array<int, 6> field7 = {0, 2, 1, 0, 2, 0};  // hexes 0, 1, 2, 100, 101, 102
    for (int col = 0; col < 2; ++col)
        for (int row = 0; row < 3; ++row) {
            MapHex hex;
            hex.hexId = col * 100 + row;
            hex.u7 = field7[size_t(col * 3 + row)];
            set.map.hexes.push_back(hex);
        }
    const BattleState st = buildBattleState(set);
    CHECK(st.ownerAt(0) == 1);    // the occupant over field 7
    CHECK(st.ownerAt(1) == 0);    // the occupant over unowned
    CHECK(st.ownerAt(2) == 1);    // empty: field 7
    CHECK(st.ownerAt(100) == 0);  // empty: field 7
    CHECK(st.ownerAt(101) == kUnownedHex);
    CHECK(st.vpOwner.count(101) == 0);
    CHECK(st.ownerAt(102) == 0);  // the pending reinforcement does not stamp
    CHECK(st.vpOwner.count(505) == 0);
    CHECK(st.vpOwner.size() == 5);
}

TEST_CASE("#77 MapHex::u7 defaults to 2 (0049a090's reset value), so a hand-built map seeds no owner") {
    CHECK(MapHex{}.u7 == kUnownedHex);
}
