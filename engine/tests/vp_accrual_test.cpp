// Tests for rules/vp_accrual.h (#108): the per-half held-hex accrual 0045a8a0, the drift 0045a960, the
// enemy scan 0045aa70, and the report's live scan 00430c70 (re/export/stage38-evidence/pins-vp.md §2-§4);
// their place in TurnController's half end (closeHalf, before the flip and the end check).
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <vector>

#include "gamedata/game_set.h"
#include "gamedata/turn_schedule.h"
#include "rules/battle_state.h"
#include "rules/los.h"
#include "rules/movement.h"
#include "rules/turn.h"
#include "rules/vp_accrual.h"
#include "rules_test_util.h"

namespace fs = std::filesystem;
using namespace cwg2;
using cwg2::rules_test::hexRef;
using cwg2::rules_test::makeSet;
using cwg2::rules_test::makeUniformMap;
using cwg2::rules_test::makeUnit;
using cwg2::rules_test::TempDir;
using cwg2::rules_test::writeTextFile;

namespace {

constexpr int kVpHex = 1005;      // col 10, row 5
constexpr int kNear = 1010;       // col 10, row 10: distance 5
constexpr int kFar = 1011;        // col 10, row 11: distance 6
constexpr int kElsewhere = 1818;  // far from everything

// A 20x20 Grass map; `kVpHex` carries `pair`, owned by `owner` (field 7).
struct VpBoard {
    ScenarioMap map = makeUniformMap(20, 20);
    VpBoard(std::array<int, 2> pair, int owner) {
        MapHex& h = hexRef(map, kVpHex);
        h.list8 = {pair[0], pair[1]};
        h.u7 = owner;
    }
    // One unit per (side, hex), in roster order; the shipped VP_hold.
    BattleState build(const std::vector<std::pair<int, int>>& units) const {
        std::vector<UnitRecord> recs;
        int id = 1;
        for (const auto& [side, hex] : units) recs.push_back(makeUnit(id++, side, hex, 0, 0));
        ScenarioSet set = makeSet(recs);
        set.map = map;
        set.vpRules.hold = 0.025f;
        return buildBattleState(set);
    }
};

// The drift of `kVpHex` owned by side 0 holding {v, 0}, an enemy at distance 5, a day half.
int grownValue(int v) {
    const VpBoard b({v, 0}, 0);
    BattleState st = b.build({{1, kNear}});
    driftHexVp(st, b.map, kVpHex, 0, /*dayHalf=*/true);
    return st.vpValueAt(b.map, kVpHex, 0);
}

}  // namespace

TEST_CASE("0045aa70: an enemy first occupant within 5 is near; at 6 it is not") {
    const VpBoard b({10, 0}, 0);
    REQUIRE(colRowDistance(10, 5, 10, 10, 20) == 5);
    REQUIRE(colRowDistance(10, 5, 10, 11, 20) == 6);
    CHECK(enemyOccupantWithin(b.build({{1, kNear}}), b.map, 0, kVpHex, 5));
    CHECK_FALSE(enemyOccupantWithin(b.build({{1, kFar}}), b.map, 0, kVpHex, 5));
    CHECK_FALSE(enemyOccupantWithin(b.build({{0, kNear}}), b.map, 0, kVpHex, 5));  // friendly
    CHECK_FALSE(enemyOccupantWithin(b.build({}), b.map, 0, kVpHex, 5));            // nobody
}

TEST_CASE("0045aa70 reads the cell's first occupant: friendly first, enemy second is not near") {
    const VpBoard b({10, 0}, 0);
    const BattleState friendlyFirst = b.build({{0, kNear}, {1, kNear}});
    REQUIRE(friendlyFirst.units[size_t(friendlyFirst.unitsAt(kNear).front())].side == 0);
    CHECK_FALSE(enemyOccupantWithin(friendlyFirst, b.map, 0, kVpHex, 5));
    const BattleState enemyFirst = b.build({{1, kNear}, {0, kNear}});
    CHECK(enemyOccupantWithin(enemyFirst, b.map, 0, kVpHex, 5));
}

TEST_CASE("0045a960 increment: min(5, ceilAwaySlack(v * double(0.025f))), v = 40 gives 2") {
    CHECK(grownValue(0) == 0);
    CHECK(grownValue(1) == 1 + 1);
    CHECK(grownValue(39) == 39 + 1);
    CHECK(grownValue(40) == 40 + 2);  // float(0.025) > 0.025: 40 x it passes 1 by more than the slack
    CHECK(grownValue(79) == 79 + 2);
    CHECK(grownValue(80) == 80 + 3);
    CHECK(grownValue(95) == 95 + 3);
    CHECK(grownValue(97) == 100);  // +3 lands on 100: kept
}

TEST_CASE("0045a960: a slot passing 100 drops to 50; the increment caps at 5") {
    CHECK(grownValue(98) == 50);  // 98 + 3 = 101
    // At the shipped hold the cap only binds from v = 160, which already passes 100; a hold of 1.0
    // makes v = 7 ask for 7.
    VpBoard b({0, 0}, 0);
    BattleState st = b.build({{1, kNear}});
    st.vpRules.hold = 1.0f;
    st.setVpPair(kVpHex, {7, 0});
    driftHexVp(st, b.map, kVpHex, 0, true);
    CHECK(st.vpPairAt(b.map, kVpHex) == std::array<int, 2>{12, 0});
}

TEST_CASE("0045a960 with an enemy near grows only the owner's slot") {
    const VpBoard b({40, 30}, 0);
    BattleState st = b.build({{1, kNear}});
    driftHexVp(st, b.map, kVpHex, 0, true);
    CHECK(st.vpPairAt(b.map, kVpHex) == std::array<int, 2>{42, 30});
}

TEST_CASE("0045a960's 100 test reads the grown slot, not the pair's sum") {
    const VpBoard b({60, 50}, 0);
    BattleState st = b.build({{1, kNear}});
    driftHexVp(st, b.map, kVpHex, 0, true);
    CHECK(st.vpPairAt(b.map, kVpHex) == std::array<int, 2>{62, 50});  // 45aa20 cmp eax (the slot), 0x64
}

TEST_CASE("0045a960 with no enemy near decrements both slots, floored at 0") {
    const VpBoard b({3, 0}, 0);
    BattleState st = b.build({{1, kFar}});
    driftHexVp(st, b.map, kVpHex, 0, true);
    CHECK(st.vpPairAt(b.map, kVpHex) == std::array<int, 2>{2, 0});
    driftHexVp(st, b.map, kVpHex, 0, true);
    driftHexVp(st, b.map, kVpHex, 0, true);
    CHECK(st.vpPairAt(b.map, kVpHex) == std::array<int, 2>{0, 0});
    driftHexVp(st, b.map, kVpHex, 0, true);  // sum 0: the drift returns before the scan
    CHECK(st.vpPairAt(b.map, kVpHex) == std::array<int, 2>{0, 0});
}

TEST_CASE("0045a960 changes nothing on dawn, dusk or night halves") {
    for (bool nearEnemy : {true, false}) {
        const VpBoard b({40, 5}, 0);
        BattleState st = b.build({{1, nearEnemy ? kNear : kFar}});
        driftHexVp(st, b.map, kVpHex, 0, /*dayHalf=*/false);
        CHECK(st.vpPairAt(b.map, kVpHex) == std::array<int, 2>{40, 5});
        CHECK(st.vpPairs.empty());
    }
}

TEST_CASE("0045a960 skips supply hexes, unowned hexes, zero-sum pairs and the other side's hexes") {
    for (bool nearEnemy : {true, false}) {
        const int enemyHex = nearEnemy ? kNear : kFar;
        {
            VpBoard b({40, 5}, 0);
            hexRef(b.map, kVpHex).list18 = {0, 1};  // field-18 pair sum != 0
            BattleState st = b.build({{1, enemyHex}});
            driftHexVp(st, b.map, kVpHex, 0, true);
            CHECK(st.vpPairAt(b.map, kVpHex) == std::array<int, 2>{40, 5});
        }
        {
            const VpBoard b({40, 5}, kUnownedHex);
            BattleState st = b.build({{1, enemyHex}});
            driftHexVp(st, b.map, kVpHex, 0, true);
            CHECK(st.vpPairAt(b.map, kVpHex) == std::array<int, 2>{40, 5});
        }
        for (const std::array<int, 2> pair : {std::array<int, 2>{5, -5}, std::array<int, 2>{3, -5}}) {
            const VpBoard b(pair, 0);  // sum 0, then sum < 0
            BattleState st = b.build({{1, enemyHex}});
            driftHexVp(st, b.map, kVpHex, 0, true);
            CHECK(st.vpPairAt(b.map, kVpHex) == pair);
        }
        {
            // Owned by side 1 while side 0's half ends: neither branch touches it.
            const VpBoard b({40, 40}, 1);
            BattleState st = b.build({{0, enemyHex}});
            driftHexVp(st, b.map, kVpHex, 0, true);
            CHECK(st.vpPairAt(b.map, kVpHex) == std::array<int, 2>{40, 40});
        }
    }
}

TEST_CASE("0045a8a0 adds the post-drift value of every owned non-supply hex to all three accumulators") {
    VpBoard b({40, 0}, 0);
    MapHex& second = hexRef(b.map, 202);
    second.list8 = {7, 0};
    second.u7 = 0;
    MapHex& supply = hexRef(b.map, 303);  // a supply hex the side owns: no accrual
    supply.list8 = {100, 0};
    supply.u7 = 0;
    supply.list18 = {1, 0};
    MapHex& enemyHeld = hexRef(b.map, 404);  // side 1's: no accrual for side 0
    enemyHeld.list8 = {50, 50};
    enemyHeld.u7 = 1;
    BattleState st = b.build({{1, kNear}, {0, kElsewhere}});
    st.vpAccrued = st.vpHexValue = {200, 0};  // the .SCF seed
    accrueHeldHexVp(st, b.map, 0, /*dayHalf=*/true);
    // kVpHex grows to 42 (enemy near) before it is added; 202 has no enemy within 5 and drops to 6.
    CHECK(st.vpPairAt(b.map, kVpHex) == std::array<int, 2>{42, 0});
    CHECK(st.vpPairAt(b.map, 202) == std::array<int, 2>{6, 0});
    CHECK(st.vpAccrued == std::array<int, 2>{200 + 48, 0});
    CHECK(st.vpHexValue == std::array<int, 2>{200 + 48, 0});
    CHECK(st.vpFromHexes == std::array<int, 2>{48, 0});
    CHECK(st.vpPairAt(b.map, 404) == std::array<int, 2>{50, 50});
}

TEST_CASE("0045a8a0 on a night half adds the unchanged values") {
    const VpBoard b({40, 0}, 0);
    BattleState st = b.build({{1, kNear}});
    accrueHeldHexVp(st, b.map, 0, /*dayHalf=*/false);
    CHECK(st.vpFromHexes == std::array<int, 2>{40, 0});
    CHECK(st.vpPairAt(b.map, kVpHex) == std::array<int, 2>{40, 0});
}

TEST_CASE("buildBattleState accrues nothing: the seed stands and pts_from_VPs starts at 0") {
    const VpBoard b({40, 0}, 0);
    std::vector<UnitRecord> recs{makeUnit(1, 1, kNear, 0, 0)};
    ScenarioSet set = makeSet(recs);
    set.map = b.map;
    set.info.vp = {200, 0};
    const BattleState st = buildBattleState(set);
    CHECK(st.vpAccrued == std::array<int, 2>{200, 0});
    CHECK(st.vpFromHexes == std::array<int, 2>{0, 0});
    CHECK(st.vpPairs.empty());
}

TEST_CASE("00430c70: own non-supply hexes with a positive pair sum, list8[side] summed") {
    VpBoard b({40, 10}, 0);
    MapHex& zeroSum = hexRef(b.map, 202);
    zeroSum.list8 = {5, -5};
    zeroSum.u7 = 0;
    MapHex& negativeSum = hexRef(b.map, 203);
    negativeSum.list8 = {3, -5};
    negativeSum.u7 = 0;
    MapHex& supply = hexRef(b.map, 303);
    supply.list8 = {100, 0};
    supply.u7 = 0;
    supply.list18 = {0, 1};
    MapHex& unionHex = hexRef(b.map, 404);
    unionHex.list8 = {3, 9};
    unionHex.u7 = 1;
    BattleState st = b.build({});
    CHECK(controlledVpHexValue(st, b.map, 0) == 40);
    CHECK(controlledVpHexValue(st, b.map, 1) == 9);
    st.setVpPair(kVpHex, {44, 10});  // reads the live pair
    CHECK(controlledVpHexValue(st, b.map, 0) == 44);
}

// --- the half end ---------------------------------------------------------

TEST_CASE("closeHalf: the ending side's arrival takes a VP hex and accrues it that half") {
    const VpBoard b({30, 0}, kUnownedHex);
    std::vector<UnitRecord> recs{makeUnit(1, 0, kElsewhere, 0, 9001), makeUnit(2, 1, 101, 0, 9001),
                                 makeUnit(3, 0, kVpHex, /*arrivalTurn=*/1, 9001)};
    SpreadTable unitTypes;
    unitTypes.header = {"ID", "MP", "Class"};
    unitTypes.rows = {{"9001", "12", "1"}};
    ScenarioSet set = makeSet(recs, unitTypes);
    set.map = b.map;
    BattleState st = buildBattleState(set);
    REQUIRE(st.ownerAt(kVpHex) == kUnownedHex);
    REQUIRE(st.pendingReinforcements.size() == 1);
    const TileInfoTable tileInfo = cwg2::rules_test::makeUniformTileInfo();
    const TerrFxTable terrFx = cwg2::rules_test::makeUniformTerrFx();
    const TransFxTable transFx = cwg2::rules_test::makeUniformTransFx();
    const SpreadTable weapons = cwg2::rules_test::idOnlyTable();
    const std::vector<ArrivalInfo> arrived =
        TurnController::closeHalf(st, {unitTypes, weapons, b.map, tileInfo, terrFx, transFx}, false);
    REQUIRE(arrived.size() == 1);
    CHECK(st.ownerAt(kVpHex) == 0);
    CHECK(st.vpFromHexes == std::array<int, 2>{30, 0});
    CHECK(st.currentSide == 0);  // closeHalf does not flip
}

TEST_CASE("closeHalf then checkBattleEnd: the last half's accrual is in the totals the end grades") {
    const VpBoard b({0, 25}, 1);
    BattleState st = b.build({{0, kElsewhere}, {1, kFar}});
    st.firstPlayer = 0;
    st.currentSide = 1;  // the second half
    st.turn = 3;
    const SpreadTable ids = cwg2::rules_test::idOnlyTable();
    const TileInfoTable tileInfo = cwg2::rules_test::makeUniformTileInfo();
    const TerrFxTable terrFx = cwg2::rules_test::makeUniformTerrFx();
    const TransFxTable transFx = cwg2::rules_test::makeUniformTransFx();
    TurnController::closeHalf(st, {ids, ids, b.map, tileInfo, terrFx, transFx}, false);
    const BattleEndResult end = TurnController::checkBattleEnd(st, /*totalTurns=*/3);
    REQUIRE(end.over);
    CHECK(end.reason == BattleEndReason::kTurnLimit);
    CHECK(st.vpAccrued == std::array<int, 2>{0, 25});
}

TEST_CASE("TurnController::isDayHalf is TURNTIME column 2 == 0 at the ending half's row") {
    TempDir dir{"turn_isdayhalf"};
    fs::create_directories(dir / "SPREAD");
    writeTextFile(dir / "SPREAD" / "TURNTIME.TXT", "6:00\t2\r\n7:00\t0\r\n19:00\t3\r\n20:00\t1\r\n");
    const GameDataPaths paths{dir.path()};
    ScenarioInfo info;
    info.firstTurn.hour = 0;
    BattleState st;
    st.turn = 1;
    CHECK_FALSE(TurnController::isDayHalf(paths, info, st));  // dawn
    st.turn = 2;
    CHECK(TurnController::isDayHalf(paths, info, st));  // day
    st.turn = 3;
    CHECK_FALSE(TurnController::isDayHalf(paths, info, st));  // dusk
    st.turn = 4;
    CHECK_FALSE(TurnController::isDayHalf(paths, info, st));  // night
    CHECK(turnSchedulePeriod(paths, 4) == std::nullopt);
}
