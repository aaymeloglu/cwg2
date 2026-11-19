// Stage 15 Lane B: the original retreat search 0048a490 (mode 0), its admission
// gate 004dca30, 00498be0's trapped rule and the wrappers' rout collapse. Facts:
// re/notes/combat.md "Stage 15 T1 pins" Q5, Q6, Q8, Q13. Literals were derived by
// hand from the probe order and cross-checked with
// re/export/stage15-evidence/retreat_sim.py (orig) and t1/dir434230_model.py (the
// 00434230 line rule) on the same 40x40 geometry.
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <initializer_list>
#include <optional>
#include <utility>
#include <vector>

#include "combat_test_util.h"
#include "corpus_util.h"
#include "gamedata/game_set.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/spread.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"
#include "rules/battle_state.h"
#include "rules/combat.h"
#include "rules/movement.h"
#include "rules_test_util.h"

using namespace cwg2;
using namespace cwg2::rules_test;

namespace {
constexpr int kInfantry = 0;   // makeUnitTypes() idx 0: 9001, class 1, Stack 1
constexpr int kArtillery = 4;  // idx 4: 9007, class 7, Stack 2 -- stack-compatible with infantry

// A uniform Grass board, 40x40 by default (xsize 40, the geometry the research
// models use), so (20,20) = 2020 has its whole neighbourhood on the map.
struct SearchBoard {
    SpreadTable types = makeUnitTypes();
    SpreadTable weapons = makeWeapons();
    ScenarioMap map = makeUniformMap(40, 40);
    TileInfoTable tiles = makeUniformTileInfo();
    TerrFxTable terrain = makeUniformTerrFx();
    TransFxTable trans = makeUniformTransFx();
    BattleState state;

    int add(int typeIdx, int hexId, int side, int formation = 1) {
        BattleUnit u;
        u.rosterIndex = int(state.units.size());
        u.side = side;
        u.hexId = hexId;
        u.unitTypeIdx = typeIdx;
        u.formation = formation;
        u.men = u.origMen = 100;
        u.supply = 6;
        return state.addUnit(u);
    }
    bool onMap(int hexId) const {
        const int c = hexId / 100, r = hexId % 100;
        return c >= 0 && c < map.info.xsize && r >= 0 && r < map.info.ysize;
    }
    // Unresolved terrain (u2 0): retreatAdmits refuses it, and an EMPTY blocked hex
    // is never a fallback root (occupancy 0).
    void block(int hexId) { setHexTerrain(hexRef(map, hexId), -1, tiles); }
    void block(std::initializer_list<int> ids) {
        for (int id : ids) block(id);
    }
    void open(int hexId) { setHexTerrain(hexRef(map, hexId), 1, tiles); }
    void blockNeighbours(int hexId) {
        for (const auto& [c, r] : hexNeighbors(hexId / 100, hexId % 100))
            if (onMap(c * 100 + r)) block(c * 100 + r);
    }
    void blockAllExcept(std::initializer_list<int> keep) {
        for (auto& h : map.hexes) setHexTerrain(h, -1, tiles);
        for (int id : keep) open(id);
    }
    std::optional<int> search(int unitIdx, int awayHex) const {
        return findRetreatHex(state, unitIdx, awayHex, types, map, tiles, terrain, trans);
    }
    bool admits(int unitIdx, int hexId) const {
        return retreatHexAdmits(state, unitIdx, hexId, types, map, tiles, terrain, trans);
    }
};

// A unit routCheck sends to kRout without reading terrain or weapons (the
// combat_morale_test.cpp "routCheck ... routs at the ratio gate" shape). Hand
// trace of combat.cpp routCheck: no leader -> breakPoint round(200*0.2-10) = 30;
// stat7 = stat8 = 10 < 30; combinedScore 0 + stat9 0 - 20 - 20 = -40 <= 89;
// class 1; organizationStrength(50,50,1000) = 391 over (10,10,100) = 11 -> 35.5 > 4.
void makeRouter(SearchBoard& b, int unitIdx, int opponentIdx) {
    b.state.units[size_t(unitIdx)].stat7 = b.state.units[size_t(unitIdx)].stat8 = 10;
    b.state.units[size_t(opponentIdx)].men = b.state.units[size_t(opponentIdx)].origMen = 1000;
    b.state.units[size_t(opponentIdx)].stat7 = b.state.units[size_t(opponentIdx)].stat8 = 50;
}
}  // namespace

TEST_CASE("0048a490 mode 0, open field: d+3 (straight back) wins for all six attacker directions, both "
          "column parities", "[stage15][retreat-search]") {
    // Q13: probe rows d+3, d+2, d+4, d+1, d+5. retreat_sim.py section 1, "orig".
    struct Row {
        int origin, d, attacker, expected;
    };
    const std::vector<Row> rows = {
        {2020, 0, 2019, 2021}, {2020, 1, 2120, 1921}, {2020, 2, 2121, 1920},
        {2020, 3, 2021, 2019}, {2020, 4, 1921, 2120}, {2020, 5, 1920, 2121},
        {2120, 0, 2119, 2121}, {2120, 1, 2219, 2020}, {2120, 2, 2220, 2019},
        {2120, 3, 2121, 2119}, {2120, 4, 2020, 2219}, {2120, 5, 2019, 2220},
    };
    for (const Row& r : rows) {
        INFO("origin=" << r.origin << " d=" << r.d);
        SearchBoard b;
        const int u = b.add(kInfantry, r.origin, 1);
        b.add(kInfantry, r.attacker, 0);
        REQUIRE(directionToward(r.origin, r.attacker) == std::optional<int>{r.d});
        CHECK(b.search(u, r.attacker) == std::optional<int>{r.expected});
    }
}

TEST_CASE("0048a490 mode 0, blocked ring: d+3, d+2, d+4, d+1, d+5 in turn, then trapped",
          "[stage15][retreat-search]") {
    // Attacker NE (d = 1) of an even origin: probes 1921 (SW), 2021 (S), 1920 (NW),
    // 2121 (SE), 2019 (N). The two distance-1 hexes 2121 and 2019 are taken in probe
    // order (SE before N), not by direction index.
    SearchBoard b;
    const int u = b.add(kInfantry, 2020, 1);
    b.add(kInfantry, 2120, 0);
    const std::vector<std::pair<int, std::optional<int>>> steps = {
        {1921, 2021}, {2021, 1920}, {1920, 2121}, {2121, 2019}, {2019, std::nullopt}};
    for (const auto& [blocked, expected] : steps) {
        b.block(blocked);
        INFO("after blocking " << blocked);
        CHECK(b.search(u, 2120) == expected);
    }
}

TEST_CASE("0048a490 fallback: a lone stack-incompatible friend is a root; a lone compatible friend is "
          "itself the destination", "[stage15][retreat-search]") {
    // research example E2b / E2c. Attacker N (d = 0); every other neighbour blocked.
    SECTION("incompatible friend (infantry on infantry): root, its own d+3 admits") {
        SearchBoard b;
        const int u = b.add(kInfantry, 2020, 1);
        b.add(kInfantry, 2019, 0);
        b.blockNeighbours(2020);
        b.add(kInfantry, 2021, 1);
        // Root 2021 is searched with away = 2020, so its d = 0 and its first probe is
        // 2022 (S).
        CHECK(b.search(u, 2019) == std::optional<int>{2022});
    }
    SECTION("compatible friend (artillery, Stack 2): 004dca30 admits it, no recursion") {
        SearchBoard b;
        const int u = b.add(kInfantry, 2020, 1);
        b.add(kInfantry, 2019, 0);
        b.blockNeighbours(2020);
        b.open(2021);
        b.add(kArtillery, 2021, 1);
        CHECK(b.search(u, 2019) == std::optional<int>{2021});
    }
}

TEST_CASE("0048a490 fallback: a two-unit friendly stack is never a root", "[stage15][retreat-search]") {
    // research example E2: occupancy 2 fails 004dca30 (4dcaa5) and the occupancy == 1
    // root test, so the only way out is closed.
    SearchBoard b;
    const int u = b.add(kInfantry, 2020, 1);
    b.add(kInfantry, 2019, 0);
    b.blockNeighbours(2020);
    b.add(kInfantry, 2021, 1);
    b.add(kArtillery, 2021, 1);
    CHECK(b.search(u, 2019) == std::nullopt);
    const RetreatResolution r =
        resolveRetreatOrDestroy(b.state, u, 2019, MoraleOutcome::kRetreat, b.types, b.map, b.tiles, b.terrain, b.trans);
    CHECK(r.destroyed);
}

TEST_CASE("0048a490 own-hex loop: the search returns the unit's own hex and 00498be0 treats it as trapped, "
          "even though a later root had an exit", "[stage15][retreat-search]") {
    // research example E3. Friends F1 2021 (S) and F2 2121 (SE) are O's roots in that
    // order; F3 2221 is F2's. Root F1 (d 0) has only F2 as a root; F2 searched with
    // away = F1 (d 4) probes 2220 (blocked), 2120 (blocked), 2221 (F3, root), then 2020
    // = O, whose lone occupant is the mover (4dcae8..4dcaf4) -> returns O. O's second
    // root F2 -> F3 -> 2322 is never reached.
    SECTION("loop back to the origin") {
        SearchBoard b;
        const int u = b.add(kInfantry, 2020, 1);
        b.add(kInfantry, 2019, 0);
        b.blockNeighbours(2020);
        b.blockNeighbours(2021);
        b.blockNeighbours(2121);
        b.add(kInfantry, 2021, 1);
        b.add(kInfantry, 2121, 1);
        b.add(kInfantry, 2221, 1);
        CHECK(b.search(u, 2019) == std::optional<int>{2020});
        const RetreatResolution r = resolveRetreatOrDestroy(b.state, u, 2019, MoraleOutcome::kRetreat, b.types,
                                                            b.map, b.tiles, b.terrain, b.trans);
        CHECK(r.destroyed);
        CHECK_FALSE(r.retreated);
        CHECK(b.state.units[size_t(u)].men == 0);
        CHECK(b.state.units[size_t(u)].outcomeCode == 5);  // 498e1f
        CHECK(b.state.unitsAt(2020).empty());
        CHECK(b.state.losses.eliminated[1] == 100);
    }
    SECTION("E3b: without F1 the same board exits through F2 and F3 at 2322") {
        SearchBoard b;
        const int u = b.add(kInfantry, 2020, 1);
        b.add(kInfantry, 2019, 0);
        b.blockNeighbours(2020);
        b.blockNeighbours(2021);
        b.blockNeighbours(2121);
        b.add(kInfantry, 2121, 1);
        b.add(kInfantry, 2221, 1);
        CHECK(b.search(u, 2019) == std::optional<int>{2322});
    }
}

TEST_CASE("0048a490 depth budget: entry budget 10 at the origin, an exit beside the 10th friend is found and "
          "beside the 11th is not", "[stage15][retreat-search]") {
    // A straight chain of lone friends south of O, everything else blocked. Friend k
    // (hex 2020 + k) is entered with budget 10 - k; budget 0 still probes (48a53f
    // tests < 0), budget -1 returns -1 at entry.
    SECTION("10 friends, exit 2031 below friend 10 (budget 0)") {
        SearchBoard b;
        b.blockAllExcept({2031});
        const int u = b.add(kInfantry, 2020, 1);
        b.add(kInfantry, 2019, 0);
        for (int k = 1; k <= 10; ++k) b.add(kInfantry, 2020 + k, 1);
        CHECK(b.search(u, 2019) == std::optional<int>{2031});
    }
    SECTION("11 friends, exit 2032 below friend 11 (entered with budget -1)") {
        SearchBoard b;
        b.blockAllExcept({2032});
        const int u = b.add(kInfantry, 2020, 1);
        b.add(kInfantry, 2019, 0);
        for (int k = 1; k <= 11; ++k) b.add(kInfantry, 2020 + k, 1);
        CHECK(b.search(u, 2019) == std::nullopt);
    }
}

TEST_CASE("0048a490 below the root: a fallback can land beside the attacker (research example E4)",
          "[stage15][retreat-search]") {
    // Only O's d+1 flank 2120 holds a (lone, incompatible) friend. Root 2120 is
    // searched with away = O, so its d = 4: first probe 2219 (blocked), second 2119,
    // which neighbours the attacker. Faithful.
    SearchBoard b;
    const int u = b.add(kInfantry, 2020, 1);
    b.add(kInfantry, 2019, 0);
    b.blockNeighbours(2020);
    b.add(kInfantry, 2120, 1);
    b.block(2219);
    CHECK(b.search(u, 2019) == std::optional<int>{2119});
    CHECK(hexDistance(2119, 2019) == 1);
}

TEST_CASE("0048a490: the attacker hex stays excluded below the root even when empty and admissible",
          "[stage15][retreat-search]") {
    // The melee attacker is lifted off its hex before the defender loop (004974c0,
    // Q6), so g_ComboAttackerHex can be empty. Root 2120 (d 4) probes 2219, 2119, 2220
    // (blocked), then 2019 = the attacker hex: skipped, not admitted; then 2121
    // (blocked). Without the exclusion the result would be 2019.
    SearchBoard b;
    const int u = b.add(kInfantry, 2020, 1);
    b.blockNeighbours(2020);
    b.blockNeighbours(2120);
    b.open(2019);
    b.add(kInfantry, 2120, 1);
    CHECK(b.search(u, 2019) == std::nullopt);
}

TEST_CASE("00434230 for a non-adjacent attacker: d comes from the LOS line; the facing hex is never probed",
          "[stage15][retreat-search]") {
    // Q5. 2020 -> 2122 (dc = da = 1, a same-sign vertex line): the first buildLosLine
    // entry that neighbours 2020 is the spine entry (20,21), so d = 3 (S) even though
    // SE 2121 is equally close (a lowest-index tie-break would pick d = 2). Probes:
    // 2019, 1920, 2120, 1921, 2121. dir434230_model.py and retreat_sim.py (d0 = 3)
    // agree.
    SECTION("open field: first probe N") {
        SearchBoard b;
        const int u = b.add(kInfantry, 2020, 1);
        b.add(kInfantry, 2122, 0);
        CHECK(b.search(u, 2122) == std::optional<int>{2019});
    }
    SECTION("N, NW, NE, SW blocked: d+5 = SE 2121 (d = 2 would give 2021)") {
        SearchBoard b;
        const int u = b.add(kInfantry, 2020, 1);
        b.add(kInfantry, 2122, 0);
        b.block({2019, 1920, 2120, 1921});
        CHECK(b.search(u, 2122) == std::optional<int>{2121});
    }
    SECTION("only the facing hex S is open: never probed, trapped") {
        SearchBoard b;
        const int u = b.add(kInfantry, 2020, 1);
        b.add(kInfantry, 2122, 0);
        b.block({2019, 1920, 2120, 1921, 2121});
        CHECK(b.search(u, 2122) == std::nullopt);
    }
}

// The single "004dca30 order" case (coordinator ruling C5); part A's mutants 16/17
// and Part B's M13 name it.
TEST_CASE("retreatHexAdmits ports 004dca30 flag 1", "[stage15][retreat-search]") {
    SearchBoard b;
    b.map = makeUniformMap(5, 5);
    const int u = b.add(kInfantry, 202, 0);
    b.block(202);
    CHECK(b.admits(u, 202));            // 4dcae8..4dcaf4: own occupant, terrain never read
    CHECK(b.admits(u, 203));            // empty, Flee 3
    b.block(103);
    CHECK_FALSE(b.admits(u, 103));      // empty, unresolved terrain
    b.add(kInfantry, 302, 1);
    CHECK_FALSE(b.admits(u, 302));      // 4dcb05: lone enemy
    b.add(kInfantry, 201, 0);
    CHECK_FALSE(b.admits(u, 201));      // same Stack
    b.add(kArtillery, 102, 0);
    CHECK(b.admits(u, 102));            // compatible friend on Flee-3 ground
    b.add(kArtillery, 303, 0);
    b.block(303);
    CHECK_FALSE(b.admits(u, 303));      // compatible friend, but 00415680 refuses
    b.add(kInfantry, 101, 0);
    b.add(kArtillery, 101, 0);
    CHECK_FALSE(b.admits(u, 101));      // 4dcaa5: occupancy 2
    CHECK_FALSE(b.admits(u, 502));      // off the 5-wide map: no units, no terrain
}

TEST_CASE("Rout collapse precedes the search: formation 0 changes which neighbour admits",
          "[stage15][retreat-search]") {
    // Q6: formation <- 0 and outcome code <- 2 BEFORE 00498be0. Class 1 Grass: Flee 3
    // in formation 0, Flee 0 in formation 1; hex 203 carries a TMD Flee +1, so it
    // admits in both formations. Attacker E (d = 1): d+3 = 103 admits only after the
    // collapse; without it the search would take d+2 = 203.
    SearchBoard b;
    b.map = makeUniformMap(5, 5);
    b.terrain = fleeTerrain({{1, 1, 0, 3, 3}, {1, 1, 1, 3, 0}});
    b.map.terrainMods = {TerrainMod{{0, 1, 0, 0, 0}}};
    for (MapHex& h : b.map.hexes) h.terrModIdx = 99999;  // MapHex defaults to mod 0: only 203 carries it
    hexRef(b.map, 203).terrModIdx = 0;
    const int u = b.add(kInfantry, 202, 0, /*formation=*/1);
    const int opp = b.add(kInfantry, 302, 1);
    makeRouter(b, u, opp);
    REQUIRE(routCheck(b.state, u, opp, b.types) == MoraleOutcome::kRout);
    REQUIRE_FALSE(retreatAdmits(b.state.units[size_t(u)], b.types, b.map, b.tiles, b.terrain, b.trans, 103));
    REQUIRE(retreatAdmits(b.state.units[size_t(u)], b.types, b.map, b.tiles, b.terrain, b.trans, 203));

    const MoraleOutcomeResult out =
        resolveMoraleOutcome(b.state, u, opp, 302, b.types, b.weapons, b.terrain, b.trans, b.tiles, b.map);
    CHECK(out.kind == CombatOutcomeKind::kRout);
    CHECK(out.retreatHexId == 103);
    CHECK(b.state.units[size_t(u)].hexId == 103);
    CHECK(b.state.units[size_t(u)].formation == 0);
    CHECK(b.state.units[size_t(u)].outcomeCode == 2);
}

TEST_CASE("Trapped defender: removed with outcome code 5; a rout still collapses first, a retreat does not",
          "[stage15][retreat-search]") {
    SECTION("rout: formation-0 Flee is unresolved, so the collapsed unit is trapped") {
        SearchBoard b;
        b.map = makeUniformMap(5, 5);
        b.terrain = fleeTerrain({{1, 1, 1, 3, 3}});  // no formation-0 row: unresolved after the collapse
        const int u = b.add(kInfantry, 202, 0, /*formation=*/1);
        const int opp = b.add(kInfantry, 302, 1);
        makeRouter(b, u, opp);
        const MoraleOutcomeResult out =
            resolveMoraleOutcome(b.state, u, opp, 302, b.types, b.weapons, b.terrain, b.trans, b.tiles, b.map);
        CHECK(out.kind == CombatOutcomeKind::kSurrenderDestroy);
        CHECK(out.retreat.destroyed);
        CHECK(b.state.units[size_t(u)].formation == 0);    // the collapse ran (it is before the search)
        CHECK(b.state.units[size_t(u)].outcomeCode == 5);  // 498e1f overwrites the 2
        CHECK(b.state.units[size_t(u)].men == 0);
        CHECK(b.state.unitsAt(202).empty());
        CHECK(b.state.losses.eliminated[0] == 100);
    }
    SECTION("retreat: no collapse, still code 5 on removal") {
        SearchBoard b;
        b.map = makeUniformMap(5, 5);
        b.terrain = fleeTerrain({{1, 1, 1, 3, 0}});
        const int u = b.add(kInfantry, 202, 0, /*formation=*/1);
        b.add(kInfantry, 302, 1);
        const RetreatResolution r = resolveRetreatOrDestroy(b.state, u, 302, MoraleOutcome::kRetreat, b.types,
                                                            b.map, b.tiles, b.terrain, b.trans);
        CHECK(r.destroyed);
        CHECK(b.state.units[size_t(u)].formation == 1);
        CHECK(b.state.units[size_t(u)].outcomeCode == 5);
    }
}

TEST_CASE("00475620 before 004dca30 (ruling C5): a hex in the port's map but outside the original's playable "
          "area (last column, last row, odd column row 0) is neither a destination nor a root",
          "[stage15][retreat-search]") {
    // originalHexOnMap: col <= W-2, row <= H-2, odd col => row >= 1. On 40x40 the
    // last column is 39 and the last row 39. Without the check the first literal of
    // each section would be the rejected hex.
    SECTION("last column: origin 3820, attacker NW 3720 (d 5); 3921 and 3920 skipped -> S 3821") {
        SearchBoard b;
        const int u = b.add(kInfantry, 3820, 1);
        b.add(kInfantry, 3720, 0);
        CHECK(b.search(u, 3720) == std::optional<int>{3821});
    }
    SECTION("last row: origin 2038, attacker N 2037 (d 0); 2039, 2139, 1939 skipped -> NE 2138") {
        SearchBoard b;
        const int u = b.add(kInfantry, 2038, 1);
        b.add(kInfantry, 2037, 0);
        CHECK(b.search(u, 2037) == std::optional<int>{2138});
    }
    SECTION("odd column row 0: origin 2000, attacker S 2001 (d 3); N off map, 1900 and 2100 skipped -> SW 1901") {
        SearchBoard b;
        const int u = b.add(kInfantry, 2000, 1);
        b.add(kInfantry, 2001, 0);
        CHECK(b.search(u, 2001) == std::optional<int>{1901});
    }
    SECTION("a lone friend on 2100 (odd column row 0) is not a root") {
        // Without the check 2100 would be a root (lone same-side, same Stack) and its
        // d+4 probe 2200 would admit.
        SearchBoard b;
        const int u = b.add(kInfantry, 2000, 1);
        b.add(kInfantry, 2001, 0);
        b.block({1900, 1901, 2101});
        b.add(kInfantry, 2100, 1);
        CHECK(b.search(u, 2001) == std::nullopt);
    }
}

TEST_CASE("Away hex == origin (the half-start forced retreat): d = 0, so N is never probed",
          "[stage15][retreat-search]") {
    // PORT BOUND (DRAFTING DECISION 4, WATCH S15-B5): sweepRoutedUnitsForRally
    // (orders.cpp) stands in for the unported 00497760 and passes the unit's own
    // hex; the port then uses Q5's count == 0 value d = 0. Not an original behaviour.
    // Probes: 2021, 2121, 1921, 2120, 1920.
    SECTION("open field: S") {
        SearchBoard b;
        const int u = b.add(kInfantry, 2020, 1);
        CHECK(b.search(u, 2020) == std::optional<int>{2021});
    }
    SECTION("only N open: trapped") {
        SearchBoard b;
        const int u = b.add(kInfantry, 2020, 1);
        b.block({2021, 2121, 1921, 2120, 1920});
        CHECK(b.search(u, 2020) == std::nullopt);
    }
}

TEST_CASE("HARDEE1 Hall's Bde (2021) at 6856 retreats straight back from 6855 to 6857",
          "[corpus][stage15][retreat-search]") {
    // The HARDEE1 grind teleports Vaughn's Bde (1015, at 6658) to the first empty
    // neighbour of 6856 in direction order (attack_grind.cpp): 6855 (N), so d = 0 and
    // the first probe is 6857 (S): u2 33025 = Grass+Road+Tree, Flee 3+0+2 = 5 for
    // class 1 formation 1. Both 6857 and SE 6957 have elevation 5 and terrain Morale
    // 0, so the grind's printed attackNumber does not depend on which one is taken
    // (attack_grind.cpp re-reads the moved hex).
    const auto root = test::corpusDataRoot();
    if (!std::filesystem::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const auto types = loadSpreadTable(paths.spreadDir() / "UNITTYPE.TXT");
    const auto tiles = loadTileInfo(paths.spreadDir() / "TILEINFO.TXT");
    const auto terrain = loadTerrFx(paths.spreadDir() / "TERRFX.TXT");
    const auto trans = loadTransFx(paths.spreadDir() / "TRANSFX.TXT");
    const ScenarioSet set = loadScenarioSet(paths, findScenarioManifestByStem(paths, "HARDEE1"));
    BattleState state = buildBattleState(set);
    const auto byRoster = [&](int id) {
        for (size_t i = 0; i < state.units.size(); ++i)
            if (set.roster.units[size_t(state.units[i].rosterIndex)].id == id) return int(i);
        return -1;
    };
    const int hall = byRoster(2021);
    const int vaughn = byRoster(1015);
    REQUIRE(hall >= 0);
    REQUIRE(vaughn >= 0);
    REQUIRE(state.units[size_t(hall)].hexId == 6856);
    REQUIRE(state.units[size_t(hall)].formation == 1);
    REQUIRE(state.unitsAt(6855).empty());
    state.moveUnit(vaughn, 6855);
    CHECK(findRetreatHex(state, hall, 6855, types, set.map, tiles, terrain, trans) == std::optional<int>{6857});
}
