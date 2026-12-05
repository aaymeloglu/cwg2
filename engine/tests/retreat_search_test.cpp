// The original retreat search 0048a490 (mode 0), its admission gate 004dca30,
// 00498be0's trapped rule and the wrappers' rout collapse. Literals were derived by
// hand from the probe order and cross-checked against an independent model of the
// search and of the 00434230 line rule on the same 40x40 geometry.
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <filesystem>
#include <initializer_list>
#include <optional>
#include <random>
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
#include "rules/retreat.h"
#include "rules/indirect_fire.h"
#include "rules/los.h"
#include "rules/movement.h"
#include "rules/stat_roller.h"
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
    RuleTables tables() const { return {types, weapons, map, tiles, terrain, trans}; }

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
        const auto [c, r] = hexColRow(hexId);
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
        const auto [col, row] = hexColRow(hexId);
        for (const auto& [c, r] : hexNeighbors(col, row))
            if (onMap(hexIdOf(c, r))) block(hexIdOf(c, r));
    }
    void blockAllExcept(std::initializer_list<int> keep) {
        for (auto& h : map.hexes) setHexTerrain(h, -1, tiles);
        for (int id : keep) open(id);
    }
    std::optional<int> search(int unitIdx, int awayHex) const {
        return findRetreatHex(state, unitIdx, awayHex, tables());
    }
    bool admits(int unitIdx, int hexId) const {
        return admitsOnOriginalMap(state, unitIdx, hexId, tables());
    }
    RetreatResolution resolve(int unitIdx, int awayHex, MoraleOutcome outcome) {
        return resolveRetreatOrDestroy(state, unitIdx, awayHex, outcome, tables());
    }
    // Difficulty 0, day phase, no decrement record, unless a test passes its own rolls.
    MoraleOutcomeResult resolveMorale(int unitIdx, int opponentIdx, int awayHex) {
        return resolveMorale(unitIdx, opponentIdx, awayHex, kBeginnerNoLog);
    }
    MoraleOutcomeResult resolveMorale(int unitIdx, int opponentIdx, int awayHex, const StatRollInputs& rolls) {
        FixedRng rng(50);
        return resolveMoraleOutcome(state, unitIdx, opponentIdx, awayHex, tables(), rolls, rng);
    }
    AttackerRelocation relocation(int attacker, int defenderHex) const {
        return chooseAttackerRelocation(state, attacker, state.units[size_t(attacker)].hexId, defenderHex, tables());
    }
    // 0048e740's caller of 00498990 (resolveAttack): slot outcome 0 skips (48f434), a rout collapses first
    // (48f450, 48f46c); the attacker hex is the unit's own (0048e740 never lifts it).
    MoraleOutcomeResult relocate(int attacker, MoraleOutcome outcome, int defenderHex) {
        if (outcome == MoraleOutcome::kStandFast) return {};
        if (outcome == MoraleOutcome::kRout) collapseRoutedUnit(state.units[size_t(attacker)]);
        return relocateBrokenAttacker(state, attacker, static_cast<int>(outcome), state.units[size_t(attacker)].hexId,
                                      defenderHex, tables());
    }
    // 00498990 boards: the attacker (side 0) and a stack-compatible artillery partner on
    // 2020 (occupancy 2, so the own hex never admits), the defender on 2220. The
    // neighbours of 2020 beside 2220 are d 1 = 2120 and d 2 = 2121. Returns the attacker.
    int stackedAttackerAt2020(int formation = 1) {
        const int a = add(kInfantry, 2020, 0, formation);
        add(kArtillery, 2020, 0);
        add(kInfantry, 2220, 1);
        return a;
    }
    // The common start: the mover on 2020, the attacker N on 2019 (d = 0),
    // every neighbour of 2020 blocked. Returns the mover.
    int enclosedAt2020() {
        const int u = add(0, 2020, 1);
        add(0, 2019, 0);
        blockNeighbours(2020);
        return u;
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
    // Attacker N (d = 0); every other neighbour blocked.
    SECTION("incompatible friend (infantry on infantry): root, its own d+3 admits") {
        SearchBoard b;
        const int u = b.enclosedAt2020();
        b.add(kInfantry, 2021, 1);
        // Root 2021 is searched with away = 2020, so its d = 0 and its first probe is
        // 2022 (S).
        CHECK(b.search(u, 2019) == std::optional<int>{2022});
    }
    SECTION("compatible friend (artillery, Stack 2): 004dca30 admits it, no recursion") {
        SearchBoard b;
        const int u = b.enclosedAt2020();
        b.open(2021);
        b.add(kArtillery, 2021, 1);
        CHECK(b.search(u, 2019) == std::optional<int>{2021});
    }
}

TEST_CASE("0048a490 fallback: a two-unit friendly stack is never a root", "[stage15][retreat-search]") {
    // Occupancy 2 fails 004dca30 (4dcaa5) and the occupancy == 1
    // root test, so the only way out is closed.
    SearchBoard b;
    const int u = b.enclosedAt2020();
    b.add(kInfantry, 2021, 1);
    b.add(kArtillery, 2021, 1);
    CHECK(b.search(u, 2019) == std::nullopt);
    const RetreatResolution r = b.resolve(u, 2019, MoraleOutcome::kRetreat);
    CHECK(r.destroyed);
}

TEST_CASE("0048a490 own-hex loop: the search returns the unit's own hex and 00498be0 treats it as trapped, "
          "even though a later root had an exit", "[stage15][retreat-search]") {
    // Friends F1 2021 (S) and F2 2121 (SE) are O's roots in that
    // order; F3 2221 is F2's. Root F1 (d 0) has only F2 as a root; F2 searched with
    // away = F1 (d 4) probes 2220 (blocked), 2120 (blocked), 2221 (F3, root), then 2020
    // = O, whose lone occupant is the mover (4dcae8..4dcaf4) -> returns O. O's second
    // root F2 -> F3 -> 2322 is never reached.
    SECTION("loop back to the origin") {
        SearchBoard b;
        const int u = b.enclosedAt2020();
        b.blockNeighbours(2021);
        b.blockNeighbours(2121);
        b.add(kInfantry, 2021, 1);
        b.add(kInfantry, 2121, 1);
        b.add(kInfantry, 2221, 1);
        CHECK(b.search(u, 2019) == std::optional<int>{2020});
        const RetreatResolution r = b.resolve(u, 2019, MoraleOutcome::kRetreat);
        CHECK(r.destroyed);
        CHECK_FALSE(r.retreated);
        CHECK(b.state.units[size_t(u)].men == 0);
        CHECK(b.state.units[size_t(u)].outcomeCode == 5);  // 498e1f
        CHECK(b.state.unitsAt(2020).empty());
        CHECK(b.state.losses.eliminated[1] == 100);
    }
    SECTION("E3b: without F1 the same board exits through F2 and F3 at 2322") {
        SearchBoard b;
        const int u = b.enclosedAt2020();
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

TEST_CASE("0048a490 below the root: a fallback can land beside the attacker",
          "[stage15][retreat-search]") {
    // Only O's d+1 flank 2120 holds a (lone, incompatible) friend. Root 2120 is
    // searched with away = O, so its d = 4: first probe 2219 (blocked), second 2119,
    // which neighbours the attacker. Faithful.
    SearchBoard b;
    const int u = b.enclosedAt2020();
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

namespace {
// A memo-free transcription of the 0048a490 mode-0 recursion and of 00434230, used
// only to check that findRetreatHex's per-call memo changes no result.
int referenceFacing(int origin, int away, const ScenarioMap& map) {
    if (const std::optional<int> adjacent = directionToward(origin, away)) return *adjacent;
    if (origin == away) return 0;
    const auto neighbours = hexNeighbors(origin / 100, origin % 100);
    for (const LosLineEntry& e : buildLosLine(origin, away, map.info.xsize))
        for (int d = 0; d < 6; ++d) {
            const auto [nc, nr] = neighbours[size_t(d)];
            if (originalHexOnMap(map, nc, nr) && nc * 100 + nr == e.col * 100 + e.row) return d;
        }
    return 0;
}
std::optional<int> referenceSearch(const SearchBoard& b, int u, int origin, int away, int excluded, int budget) {
    if (budget < 0) return std::nullopt;
    const int d = referenceFacing(origin, away, b.map);
    const auto neighbours = hexNeighbors(origin / 100, origin % 100);
    std::vector<int> roots;
    for (int k : {3, 2, 4, 1, 5}) {
        const auto [nc, nr] = neighbours[size_t((d + k) % 6)];
        if (nc < 0 || nc >= b.map.info.xsize || nr < 0 || nr >= b.map.info.ysize) continue;
        const int hex = nc * 100 + nr;
        if (hex == excluded) continue;
        if (originalHexOnMap(b.map, nc, nr) && b.admits(u, hex)) return hex;
        const std::vector<int>& occ = b.state.unitsAt(hex);
        if (occ.size() == 1 && b.state.units[size_t(occ[0])].side == b.state.units[size_t(u)].side &&
            originalHexOnMap(b.map, nc, nr))
            roots.push_back(hex);
    }
    for (int root : roots)
        if (const std::optional<int> found = referenceSearch(b, u, root, origin, excluded, budget - 1)) return found;
    return std::nullopt;
}

// The enclosed-stack board: the mover shares 2020 with a stack-compatible artillery
// (occupancy 2: never admitted or rooted on a loop back), the attacker is N on 2019,
// every other hex within `radius` of 2020 holds one same-Stack friend (a root), and
// everything farther is blocked. No probe ever admits.
SearchBoard enclosedStack(int radius) {
    SearchBoard b;
    b.add(kInfantry, 2020, 1);
    b.add(kArtillery, 2020, 1);
    b.add(kInfantry, 2019, 0);
    for (int c = 0; c < 40; ++c)
        for (int r = 0; r < 40; ++r) {
            const int h = c * 100 + r;
            if (hexDistance(2020, h) > radius)
                b.block(h);
            else if (h != 2020 && h != 2019)
                b.add(kInfantry, h, 1);
        }
    return b;
}
}  // namespace

TEST_CASE("0048a490 memo: an exit-less blob of lone friends around a two-unit origin stack is trapped",
          "[stage15][retreat-search]") {
    // Radius 4: 59 friends. Without the per-call memo the faithful recursion walks
    // ~5^11 frames here (seconds); with it each (origin, away, budget) frame runs once.
    SearchBoard b = enclosedStack(4);
    CHECK(b.state.units.size() == 62);
    CHECK(b.search(0, 2019) == std::nullopt);
    CHECK(b.resolve(0, 2019, MoraleOutcome::kRetreat).destroyed);
}

TEST_CASE("0048a490 memo: findRetreatHex equals a memo-free reference on 300 pseudo-random boards",
          "[stage15][retreat-search]") {
    std::mt19937 rng(20261119);
    const auto pick = [&](int n) { return int(rng() % unsigned(n)); };
    int found = 0, trapped = 0, deep = 0;
    for (int i = 0; i < 300; ++i) {
        INFO("board " << i);
        SearchBoard b;
        b.map = makeUniformMap(14, 14);
        const int oc = 4 + pick(6), orow = 4 + pick(6);  // both column parities
        const int origin = oc * 100 + orow;
        const int u = b.add(kInfantry, origin, 1);
        if (pick(2) == 0) b.add(kArtillery, origin, 1);  // half the boards: no loop back to the origin
        const auto ring = hexNeighbors(oc, orow);
        int attacker;
        if (pick(3) == 0) {  // non-adjacent attacker: two steps out
            const auto [mc, mr] = ring[size_t(pick(6))];
            const auto [ac, ar] = hexNeighbors(mc, mr)[size_t(pick(6))];
            attacker = ac * 100 + ar;
            if (attacker == origin) attacker = mc * 100 + mr;
        } else {
            const auto [ac, ar] = ring[size_t(pick(6))];
            attacker = ac * 100 + ar;
        }
        if (pick(2) == 0) b.add(kInfantry, attacker, 0);  // sometimes the melee attacker has left its hex
        const int friendPct = 40 + pick(35), openPct = 1 + pick(10);
        for (int c = 0; c < 14; ++c)
            for (int r = 0; r < 14; ++r) {
                const int h = c * 100 + r;
                if (h == origin || h == attacker) continue;
                const int roll = pick(100), extra = pick(100);
                if (pick(100) >= openPct) b.block(h);  // most hexes refuse on terrain
                if (roll < friendPct) {
                    b.add(kInfantry, h, 1);                    // lone same-Stack friend: a root
                    if (extra < 6) b.add(kArtillery, h, 1);    // two-unit stack: never a root
                } else if (extra < 5) {
                    b.add(kInfantry, h, 0);                    // enemy
                } else if (extra < 8) {
                    b.add(kArtillery, h, 1);                   // compatible friend (admits on open terrain)
                }
            }
        const std::optional<int> expected = referenceSearch(b, u, origin, attacker, attacker, 10);
        CHECK(b.search(u, attacker) == expected);
        if (!expected) ++trapped;
        else if (*expected == origin) ++deep;
        else ++found;
    }
    INFO("found " << found << ", own hex " << deep << ", none " << trapped);
    CHECK(found > 30);
    CHECK(trapped > 30);
    CHECK(deep > 10);
}

// The single "004dca30 order" case.
TEST_CASE("admitsOnOriginalMap ports 004dca30 flag 1", "[stage15][retreat-search]") {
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

    const MoraleOutcomeResult out = b.resolveMorale(u, opp, 302);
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
        const MoraleOutcomeResult out = b.resolveMorale(u, opp, 302);
        CHECK(out.kind == CombatOutcomeKind::kSurrenderDestroy);
        CHECK(out.retreat.destroyed);
        CHECK(b.state.units[size_t(u)].formation == 0);    // the collapse ran (it is before the search)
        CHECK(b.state.units[size_t(u)].outcomeCode == 5);  // 498e1f overwrites the 2
        CHECK(b.state.units[size_t(u)].men == 0);
        CHECK(b.state.unitsAt(202).empty());
        CHECK(b.state.losses.eliminated[0] == 100);
        // A wrapper's trapped unit is deleted only at the wrapper tail (0046c670), which
        // resolveAttack models by clearing this list at its end.
        CHECK(b.state.removalsPendingThisAttack == std::vector<int>{u});
    }
    SECTION("retreat: no collapse, still code 5 on removal") {
        SearchBoard b;
        b.map = makeUniformMap(5, 5);
        b.terrain = fleeTerrain({{1, 1, 1, 3, 0}});
        const int u = b.add(kInfantry, 202, 0, /*formation=*/1);
        b.add(kInfantry, 302, 1);
        const RetreatResolution r = b.resolve(u, 302, MoraleOutcome::kRetreat);
        CHECK(r.destroyed);
        CHECK(b.state.units[size_t(u)].formation == 1);
        CHECK(b.state.units[size_t(u)].outcomeCode == 5);
        CHECK(b.state.removalsPendingThisAttack.empty());  // the half-start stand-in has no wrapper tail
    }
}

TEST_CASE("00475620 before 004dca30: a hex in the port's map but outside the original's playable "
          "area (last column, last row, odd column row 0) is neither a destination nor a root",
          "[stage15][retreat-search]") {
    // On 40x40 the last column is 39 and the last row 39. Without the check the first literal of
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
    SECTION("00434230 line rule: origin 3820, attacker 3919 (distance 2); the first line entry beside the "
            "origin is in column 39, so it does not set d (d 0, first probe S 3821)") {
        // 004747e0 returns -1 for that neighbour (00475620); counting it would give d 1
        // and the first probe SW 3721.
        SearchBoard b;
        const int u = b.add(kInfantry, 3820, 1);
        b.add(kInfantry, 3919, 0);
        REQUIRE(hexDistance(3820, 3919) == 2);
        CHECK(b.search(u, 3919) == std::optional<int>{3821});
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
    // PORT BOUND (WATCH S15-B5): sweepRoutedUnitsForRally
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
    const test::CorpusRuleTables tables = test::loadCorpusRuleTables(paths);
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
    CHECK(findRetreatHex(state, hall, 6855, tables.view(set.map)) == std::optional<int>{6857});
}

TEST_CASE("00498990 step 1: a lone attacker keeps its own hex, even on refused terrain",
          "[stage15][relocation]") {
    // 4989d9: 004dca30(attackerHex, attacker, 1); the lone occupant is the attacker, so
    // it admits before any terrain test (Q6: a routed or retreating ranged attacker
    // alone in its hex is not moved by the relocation step).
    SECTION("open field") {
        SearchBoard b;
        const int a = b.add(kInfantry, 2020, 0);
        b.add(kInfantry, 2220, 1);
        const AttackerRelocation r = b.relocation(a, 2220);
        CHECK(r.hexId == 2020);
        CHECK_FALSE(r.searched);
    }
    SECTION("own hex and every neighbour unresolved") {
        SearchBoard b;
        const int a = b.add(kInfantry, 2020, 0);
        b.add(kInfantry, 2220, 1);
        b.block(2020);
        b.blockNeighbours(2020);
        const AttackerRelocation r = b.relocation(a, 2220);
        CHECK(r.hexId == 2020);
        CHECK_FALSE(r.searched);
    }
    SECTION("own hex in the last column (off 00475620's map): step 1 refuses, step 2 takes SW 3820") {
        // 004dca30 runs 00475620 first (4dca49), so a lone attacker on column 39 of a
        // 40-wide map fails step 1. Neighbours of 3920 in direction order: 3919 (not
        // beside 3720), 4019 and 4020 (off the map), 3921 (not beside), 3820 (beside).
        SearchBoard b;
        const int a = b.add(kInfantry, 3920, 0);
        b.add(kInfantry, 3720, 1);
        const AttackerRelocation r = b.relocation(a, 3720);
        CHECK(r.hexId == 3820);
        CHECK_FALSE(r.searched);
    }
}

TEST_CASE("00498990 step 2: a stacked attacker takes the first neighbour, in direction order, that is "
          "adjacent to the defender and admits", "[stage15][relocation]") {
    // 4989eb..498a55: d 1 = 2120 first, then d 2 = 2121.
    SearchBoard b;
    const int a = b.stackedAttackerAt2020();
    AttackerRelocation r = b.relocation(a, 2220);
    CHECK(r.hexId == 2120);
    CHECK_FALSE(r.searched);
    b.block(2120);
    r = b.relocation(a, 2220);
    CHECK(r.hexId == 2121);
    CHECK_FALSE(r.searched);
}

TEST_CASE("00498990 step 3: the mode-0 search runs unchecked and forces outcome 2 without a formation write",
          "[stage15][relocation]") {
    // Both defender-adjacent neighbours blocked. 498a5c..498a9a: +0xac <- 2, slot <- 2,
    // then 0048ab80(attacker, 2020, 2220, 0). d = 00434230(2020, 2220) = 1 (line entry
    // (21,20), the first one, neighbours 2020), so the first probe is d+3 = SW 1921.
    SearchBoard b;
    const int a = b.stackedAttackerAt2020();
    b.block({2120, 2121});
    const AttackerRelocation r = b.relocation(a, 2220);
    CHECK(r.hexId == 1921);
    CHECK(r.searched);

    b.state.vpOwner[1921] = 1;  // enemy-owned before the re-place
    const MoraleOutcomeResult out = b.relocate(a, MoraleOutcome::kRetreat, 2220);
    CHECK(b.state.vpOwner.at(1921) == 0);  // 00497550 -> 00412950 (412b1d), #63
    CHECK(out.kind == CombatOutcomeKind::kRout);  // a retreat became a rout at 498a70
    CHECK(out.retreatHexId == 1921);
    CHECK(b.state.units[size_t(a)].hexId == 1921);
    CHECK(b.state.units[size_t(a)].outcomeCode == 2);
    CHECK(b.state.units[size_t(a)].formation == 1);  // no formation write on this path
}

TEST_CASE("00498990 step 3 finds nothing: port bound keeps the attacker on its hex, never destroyed",
          "[stage15][relocation]") {
    // The original fails the 004dca30 re-check, asserts (combatrl.c 0xc35, 498af8) and
    // reaches 00497550 with hex -1; the port keeps the hex (ledger WATCH S15-B1).
    SearchBoard b;
    b.blockAllExcept({});
    const int a = b.stackedAttackerAt2020();
    const AttackerRelocation r = b.relocation(a, 2220);
    CHECK(r.searched);
    CHECK(r.hexId == 2020);

    const MoraleOutcomeResult out = b.relocate(a, MoraleOutcome::kRetreat, 2220);
    CHECK(out.kind == CombatOutcomeKind::kRout);  // 498a70 ran before the search
    CHECK(b.state.units[size_t(a)].hexId == 2020);
    CHECK(b.state.units[size_t(a)].men == 100);
    CHECK(b.state.unitsAt(2020).size() == 2);
    CHECK(b.state.units[size_t(a)].outcomeCode == 2);
}

TEST_CASE("0048e740 attacker slot: a rout collapses before 00498990 (48f450, 48f46c); stand fast is a no-op",
          "[stage15][relocation]") {
    SECTION("rout: formation 0, code 2, stays on its own hex") {
        SearchBoard b;
        const int a = b.add(kInfantry, 2020, 0, /*formation=*/1);
        b.add(kInfantry, 2220, 1);
        const MoraleOutcomeResult out = b.relocate(a, MoraleOutcome::kRout, 2220);
        CHECK(out.kind == CombatOutcomeKind::kRout);
        CHECK(out.retreatHexId == 2020);
        CHECK(b.state.units[size_t(a)].hexId == 2020);
        CHECK(b.state.units[size_t(a)].formation == 0);
        CHECK(b.state.units[size_t(a)].outcomeCode == 2);
    }
    SECTION("rout, stacked attacker: the collapse comes before the relocation, so the formation-0 Flee "
            "admits the step-2 neighbour 2120") {
        // Class 1 Grass: Flee 3 in formation 0, Flee 0 (refused) in formation 1. With the
        // collapse after 00498990 no hex would admit and step 3 would fail on 2020.
        SearchBoard b;
        b.terrain = fleeTerrain({{1, 1, 0, 3, 3}, {1, 1, 1, 3, 0}});
        const int a = b.stackedAttackerAt2020();
        const MoraleOutcomeResult out = b.relocate(a, MoraleOutcome::kRout, 2220);
        CHECK(out.kind == CombatOutcomeKind::kRout);
        CHECK(out.retreatHexId == 2120);
        CHECK(b.state.units[size_t(a)].hexId == 2120);
        CHECK(b.state.units[size_t(a)].formation == 0);
    }
    SECTION("facing history: a withdrawal keeps it (00498990/00497550 never write +0xa4..+0xa9), a rout "
            "loses it (stand-in for 00497760 497d71)") {
        SearchBoard b;
        const int a = b.add(kInfantry, 2020, 0);
        const int c = b.add(kInfantry, 1820, 0);
        b.add(kInfantry, 2220, 1);
        b.state.units[size_t(a)].attackedFromDir[2] = true;
        b.state.units[size_t(c)].attackedFromDir[2] = true;
        b.relocate(a, MoraleOutcome::kRetreat, 2220);
        CHECK(b.state.units[size_t(a)].attackedFromDir[2]);
        b.relocate(c, MoraleOutcome::kRout, 2220);
        CHECK_FALSE(b.state.units[size_t(c)].attackedFromDir[2]);
    }
    SECTION("stand fast") {
        SearchBoard b;
        const int a = b.add(kInfantry, 2020, 0, /*formation=*/1);
        b.add(kInfantry, 2220, 1);
        const MoraleOutcomeResult out = b.relocate(a, MoraleOutcome::kStandFast, 2220);
        CHECK(out.kind == CombatOutcomeKind::kNone);
        CHECK(out.retreatHexId == -1);
        CHECK(b.state.units[size_t(a)].formation == 1);
        CHECK(b.state.units[size_t(a)].outcomeCode == 0);
    }
}

namespace {
// The attacker's captured supply (00494750's supply arm, captureSupply) goes to the defender's side 1: WEAPON
// 501 (Supply Cost 1, Full Supply 8) x 100 men x the count / 8, truncated.
void checkAttackerSupplyCredited(const SearchBoard& b, const MoraleOutcomeResult& out, int count) {
    const int credit = 100 * count / 8;
    CHECK(out.supplyCaptured == credit);
    CHECK(b.state.supplyPool == std::array<int, 2>{0, credit});
    CHECK(b.state.losses.supplyCaptured == std::array<int, 2>{0, credit});
}
}  // namespace

TEST_CASE("00498990 outcome 1 (498b21..498bac): a withdrawing attacker loses 2 supply, floored at 0, to the "
          "defender's side; a rout or a forced step-3 rout loses all of it (the 00497760 stand-in, 497dad)",
          "[stage15][relocation][stage43]") {
    SECTION("lone attacker keeps its hex: cmp eax,2; jl -- supply >= 2 loses 2, else 0; the amount taken is "
            "credited (498bac)") {
        for (const auto& [before, after] : std::vector<std::pair<int, int>>{{5, 3}, {2, 0}, {1, 0}, {0, 0}}) {
            INFO("supply before=" << before);
            SearchBoard b;
            const int a = b.add(kInfantry, 2020, 0);
            b.add(kInfantry, 2220, 1);
            b.state.units[size_t(a)].supply = before;
            b.state.units[size_t(a)].weaponIdx = 0;
            const MoraleOutcomeResult out = b.relocate(a, MoraleOutcome::kRetreat, 2220);
            CHECK(out.kind == CombatOutcomeKind::kRetreat);  // the shell's string-29 condition
            CHECK(b.state.units[size_t(a)].supply == after);
            checkAttackerSupplyCredited(b, out, before - after);
        }
    }
    SECTION("rout (slot outcome 2): all of it") {
        SearchBoard b;
        const int a = b.add(kInfantry, 2020, 0);
        b.add(kInfantry, 2220, 1);
        b.state.units[size_t(a)].supply = 5;
        b.state.units[size_t(a)].weaponIdx = 0;
        const MoraleOutcomeResult out = b.relocate(a, MoraleOutcome::kRout, 2220);
        CHECK(b.state.units[size_t(a)].supply == 0);
        checkAttackerSupplyCredited(b, out, 5);  // 62, not 62.5
    }
    SECTION("retreat forced to rout by step 3 (498a7b): all of it, not the withdrawal's 2") {
        SearchBoard b;
        const int a = b.stackedAttackerAt2020();
        b.block({2120, 2121});
        b.state.units[size_t(a)].supply = 5;
        b.state.units[size_t(a)].weaponIdx = 0;
        const MoraleOutcomeResult out = b.relocate(a, MoraleOutcome::kRetreat, 2220);
        CHECK(out.kind == CombatOutcomeKind::kRout);
        CHECK(b.state.units[size_t(a)].supply == 0);
        checkAttackerSupplyCredited(b, out, 5);
    }
    SECTION("step-2 neighbour: still outcome 1, supply - 2") {
        SearchBoard b;
        const int a = b.stackedAttackerAt2020();
        b.state.units[size_t(a)].supply = 5;
        b.state.units[size_t(a)].weaponIdx = 0;
        const MoraleOutcomeResult out = b.relocate(a, MoraleOutcome::kRetreat, 2220);
        CHECK(out.kind == CombatOutcomeKind::kRetreat);
        CHECK(out.retreatHexId == 2120);
        CHECK(b.state.units[size_t(a)].supply == 3);
        checkAttackerSupplyCredited(b, out, 2);
    }
}

TEST_CASE("00498990 by slot outcome: a value other than 1 or 2 runs steps 1-3 with no tail; the attacker hex is "
          "the argument, so a lifted attacker relocates from its setup hex",
          "[stage16][relocation]") {
    SECTION("slot 37 (a 48cd74 quirk value): kind kNone, no supply or facing change, step 1's hex") {
        SearchBoard b;
        const int a = b.add(kInfantry, 2020, 0);
        b.add(kInfantry, 2220, 1);
        b.state.units[size_t(a)].attackedFromDir[2] = true;
        const MoraleOutcomeResult out = relocateBrokenAttacker(b.state, a, 37, 2020, 2220, b.tables());
        CHECK(out.kind == CombatOutcomeKind::kNone);
        CHECK(out.retreatHexId == 2020);
        CHECK(b.state.units[size_t(a)].supply == 6);
        CHECK(b.state.units[size_t(a)].attackedFromDir[2]);
    }
    SECTION("slot 0, step 3 forced (498a70 / 498a7b): the slot becomes 2 and the rout tail runs") {
        SearchBoard b;
        const int a = b.stackedAttackerAt2020();
        b.block({2120, 2121});
        const MoraleOutcomeResult out = relocateBrokenAttacker(b.state, a, 0, 2020, 2220, b.tables());
        CHECK(out.kind == CombatOutcomeKind::kRout);
        CHECK(b.state.units[size_t(a)].outcomeCode == 2);
        CHECK(b.state.units[size_t(a)].hexId == 1921);
    }
    SECTION("a lifted attacker (off the board) is re-placed on the attacker hex step 1 admits") {
        // With the attacker out of its cell, step 1's 004dca30 sees an empty hex and only the Flee test
        // decides (lane B Q-B1 b).
        SearchBoard b;
        const int a = b.add(kInfantry, 2020, 0);
        b.add(kInfantry, 2220, 1);
        b.state.moveUnit(a, -1);
        const AttackerRelocation where = chooseAttackerRelocation(b.state, a, 2020, 2220, b.tables());
        CHECK(where.hexId == 2020);
        CHECK_FALSE(where.searched);
        const MoraleOutcomeResult out = relocateBrokenAttacker(b.state, a, 1, 2020, 2220, b.tables());
        CHECK(out.kind == CombatOutcomeKind::kRetreat);
        CHECK(b.state.units[size_t(a)].hexId == 2020);
        CHECK(b.state.unitsAt(2020) == std::vector<int>{a});
        CHECK(b.state.units[size_t(a)].supply == 4);
    }
}

TEST_CASE("resolveDefenderSlotOutcome: slot 0 is a no-op, slot 2 collapses before the search, a trapped defender "
          "returns slot 5", "[stage16][relocation]") {
    SECTION("slot 0") {
        SearchBoard b;
        const int d = b.add(kInfantry, 2020, 1);
        b.add(kInfantry, 2019, 0);
        const DefenderSlotResolution r = resolveDefenderSlotOutcome(b.state, d, 0, 2019, 2020, b.tables(), kBeginnerNoLog);
        CHECK(r.slotOutcome == 0);
        CHECK(r.morale.kind == CombatOutcomeKind::kNone);
        CHECK(b.state.units[size_t(d)].hexId == 2020);
        CHECK(b.state.units[size_t(d)].formation == 1);
    }
    SECTION("slot 2 with an open retreat: formation 0 and outcome code 2, moved, kind kRout") {
        SearchBoard b;
        const int d = b.add(kInfantry, 2020, 1);
        b.add(kInfantry, 2019, 0);
        const DefenderSlotResolution r = resolveDefenderSlotOutcome(b.state, d, 2, 2019, 2020, b.tables(), kBeginnerNoLog);
        CHECK(r.slotOutcome == 2);
        CHECK(r.morale.kind == CombatOutcomeKind::kRout);
        CHECK(r.morale.retreatHexId != 2020);
        CHECK(b.state.units[size_t(d)].hexId == r.morale.retreatHexId);
        CHECK(b.state.units[size_t(d)].formation == 0);
        CHECK(b.state.units[size_t(d)].outcomeCode == 2);
    }
    SECTION("slot 1 with every exit closed: removed, outcome code 5, slot 5 (498e1f, 498e3b)") {
        SearchBoard b;
        const int d = b.enclosedAt2020();
        const DefenderSlotResolution r = resolveDefenderSlotOutcome(b.state, d, 1, 2019, 2020, b.tables(), kBeginnerNoLog);
        CHECK(r.slotOutcome == 5);
        CHECK(r.morale.kind == CombatOutcomeKind::kSurrenderDestroy);
        CHECK(b.state.units[size_t(d)].outcomeCode == kOutcomeRemoved);
        CHECK(b.state.unitsAt(2020).empty());
    }
    SECTION("a defender that already left the target hex searches from the target hex (498c6b..498c87; audit F5)") {
        // Exchange 2 resolves an unflagged defender again after it retreated in exchange 1. The search
        // starts at g_ComboDefenderHex (2020), so the destination is the one found from 2020, not a hex
        // beside the unit's own (2030).
        SearchBoard fresh;
        const int f = fresh.add(kInfantry, 2020, 1);
        fresh.add(kInfantry, 2019, 0);
        const int fromTarget = resolveDefenderSlotOutcome(fresh.state, f, 1, 2019, 2020, fresh.tables(),
                                                          kBeginnerNoLog).morale.retreatHexId;
        REQUIRE(fromTarget != -1);
        SearchBoard b;
        const int d = b.add(kInfantry, 2030, 1);
        b.add(kInfantry, 2019, 0);
        const DefenderSlotResolution r = resolveDefenderSlotOutcome(b.state, d, 1, 2019, 2020, b.tables(),
                                                                    kBeginnerNoLog);
        CHECK(r.morale.kind == CombatOutcomeKind::kRetreat);
        CHECK(r.morale.retreatHexId == fromTarget);
        CHECK(b.state.units[size_t(d)].hexId == fromTarget);
    }
    SECTION("a search result equal to the target hex traps it too (498ca1..498cab, mode 0)") {
        // Everything is closed but the empty target hex 2020 and two lone stack-incompatible friends on two
        // of its neighbours that touch each other. From 2020 both are roots; from one, the other is a root;
        // from that one the empty 2020 admits, so the search from 2020 ends on 2020.
        SearchBoard b;
        const auto [col, row] = hexColRow(2020);
        const auto around = hexNeighbors(col, row);
        int first = -1;
        for (size_t k = 0; k < 6 && first < 0; ++k) {
            const int a = hexIdOf(around[k].first, around[k].second);
            const int c = hexIdOf(around[(k + 1) % 6].first, around[(k + 1) % 6].second);
            if (a != 2019 && c != 2019) first = int(k);
        }
        REQUIRE(first >= 0);
        const int f1 = hexIdOf(around[size_t(first)].first, around[size_t(first)].second);
        const int f2 = hexIdOf(around[size_t(first + 1) % 6].first, around[size_t(first + 1) % 6].second);
        b.blockAllExcept({2020, f1, f2, 2030});
        const int d = b.add(kInfantry, 2030, 1);
        b.add(kInfantry, 2019, 0);
        b.add(kInfantry, f1, 1);
        b.add(kInfantry, f2, 1);
        const DefenderSlotResolution r = resolveDefenderSlotOutcome(b.state, d, 1, 2019, 2020, b.tables(),
                                                                    kBeginnerNoLog);
        CHECK(r.slotOutcome == 5);
        CHECK(r.morale.kind == CombatOutcomeKind::kSurrenderDestroy);
        CHECK(b.state.unitsAt(2020).empty());
    }
    SECTION("a search result equal to the unit's own hex traps it (498c99)") {
        SearchBoard fresh;
        const int f = fresh.add(kInfantry, 2020, 1);
        fresh.add(kInfantry, 2019, 0);
        const int fromTarget = resolveDefenderSlotOutcome(fresh.state, f, 1, 2019, 2020, fresh.tables(),
                                                          kBeginnerNoLog).morale.retreatHexId;
        REQUIRE(fromTarget != -1);
        SearchBoard b;
        const int d = b.add(kInfantry, fromTarget, 1);  // already where the search from 2020 leads
        b.add(kInfantry, 2019, 0);
        const DefenderSlotResolution r = resolveDefenderSlotOutcome(b.state, d, 1, 2019, 2020, b.tables(),
                                                                    kBeginnerNoLog);
        CHECK(r.slotOutcome == 5);
        CHECK(r.morale.kind == CombatOutcomeKind::kSurrenderDestroy);
    }
}


namespace {
// {id, class, formation, Flee, Morale, O-Defend, H-Defend}: the fleeTerrain shape plus
// TERRFX cols 16, 25 and 26.
TerrFxTable fleeMoraleTerrain(const std::vector<std::array<int, 7>>& rows) {
    std::string tsv = kTerrFxHeader;
    for (const auto& r : rows) {
        std::vector<std::string> cells(29, "0");
        cells[0] = std::to_string(r[0]);
        cells[1] = cells[4] = cells[27] = cells[28] = "T";
        cells[2] = std::to_string(r[1]);
        cells[3] = std::to_string(r[2]);
        cells[6] = cells[8] = cells[11] = "1";
        cells[9] = std::to_string(r[3]);
        cells[16] = std::to_string(r[4]);
        cells[25] = std::to_string(r[5]);
        cells[26] = std::to_string(r[6]);
        for (size_t i = 0; i < cells.size(); ++i) tsv += (i ? "\t" : "") + cells[i];
        tsv += "\r\n";
    }
    return parseTerrFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TERRFX.TXT");
}

// The 00498be0 found-branch board: a 5x5 map, Grass Flee 3 for every class of
// foundBranchTypes() in both formations; the origin 202 also carries a Tree bit (TRANSFX
// 32768 -> TERRFX 4: Flee 0, Morale 6, O-Defend -4, H-Defend 7) so its terrain Morale and
// Defend columns differ from every neighbour's (Grass: 0). The mover (side 0) is on 202,
// its opponent on 302 (d = 1), so a retreat takes d+3 = 103. stat7/stat8 40 and stat9 54
// make moraleCheckWithRoutStore return kRetreat (routCheck stands fast at the 30 breakpoint).
SpreadTable foundBranchTypes() {
    SpreadTable t = makeUnitTypes();  // idx 0..5: classes 1, 1, 4, 5, 7, 3
    t.rows.push_back({"9020", "5", "2", "1"});  // idx 6: class 2 (Engineer)
    t.rows.push_back({"9080", "5", "8", "1"});  // idx 7: class 8
    t.rows.push_back({"9090", "5", "9", "1"});  // idx 8: class 9 (Heavy Artillery)
    return t;
}
constexpr int kEngineer = 6;
constexpr int kClass8 = 7;
constexpr int kHq = 2;
constexpr int kHeavyArtillery = 8;

std::vector<std::array<int, 7>> foundBranchTerrainRows(int treeODefend, int treeHDefend) {
    std::vector<std::array<int, 7>> rows;
    for (const int cls : {1, 2, 4, 7, 8, 9})
        for (const int formation : {0, 1}) {
            rows.push_back({1, cls, formation, 3, 0, 0, 0});
            rows.push_back({4, cls, formation, 0, 6, treeODefend, treeHDefend});
        }
    return rows;
}

struct FoundBranchBoard {
    SearchBoard b;
    int unit = -1, opp = -1;
    explicit FoundBranchBoard(int typeIdx, int treeODefend = -4, int treeHDefend = 7) {
        b.types = foundBranchTypes();
        b.map = makeUniformMap(5, 5);
        b.trans = treeTransFx();
        b.terrain = fleeMoraleTerrain(foundBranchTerrainRows(treeODefend, treeHDefend));
        hexRef(b.map, 202).u2 = 1 | 32768;
        unit = b.add(typeIdx, 202, 0, /*formation=*/1);
        opp = b.add(kInfantry, 302, 1);
        BattleUnit& u = b.state.units[size_t(unit)];
        u.stat7 = u.stat8 = 40;
        u.stat9 = 54;
        BattleUnit& o = b.state.units[size_t(opp)];
        o.men = o.origMen = 1000;
        o.stat7 = o.stat8 = 50;
    }
    MoraleOutcomeResult resolve(int difficulty, int timeOfDayBonus, DecrementLog* log) {
        return b.resolveMorale(unit, opp, 302, StatRollInputs{difficulty, timeOfDayBonus, log});
    }
    MoraleOutcomeResult resolve() { return b.resolveMorale(unit, opp, 302); }
    BattleUnit& u() { return b.state.units[size_t(unit)]; }
};
}  // namespace

TEST_CASE("00498be0 found branch (498ec4..498fc0): supply -2 floored at 0, morale recomputed, dug-in cleared, "
          "formation 0 for classes 2/4/7/8, then the move, which stores stat9 at the destination",
          "[stage15][retreat-search][stage28]") {
    SECTION("supply: > 2 loses 2, else 0 (498ee4 cmp ecx,2; jle); 498f0d credits the amount taken to the "
            "enemy: WEAPON 501, Supply Cost 1 x 100 men x the count / Full Supply 8, truncated") {
        for (const auto& [before, after] : std::vector<std::pair<int, int>>{{5, 3}, {3, 1}, {2, 0}, {1, 0}}) {
            INFO("supply before=" << before);
            FoundBranchBoard f(kInfantry);
            f.u().supply = before;
            f.u().weaponIdx = 0;
            const MoraleOutcomeResult out = f.resolve();
            REQUIRE(out.kind == CombatOutcomeKind::kRetreat);
            CHECK(out.retreatHexId == 103);
            CHECK(f.u().supply == after);
            const int credit = 100 * (before - after) / 8;  // 25, or 12 for the 1 taken
            CHECK(out.supplyCaptured == credit);
            CHECK(out.retreat.supplyCaptured == credit);
            CHECK(f.b.state.supplyPool == std::array<int, 2>{0, credit});
            CHECK(f.b.state.losses.supplyCaptured == std::array<int, 2>{0, credit});
        }
    }
    SECTION("a rout takes the same branch (every wrapper passes mode 0, flag 1); the 00497760 stand-in (497dad) "
            "then hands the enemy the rest") {
        FoundBranchBoard f(kInfantry);
        makeRouter(f.b, f.unit, f.opp);
        f.u().supply = 5;
        f.u().weaponIdx = 0;
        const MoraleOutcomeResult out = f.resolve();
        REQUIRE(out.kind == CombatOutcomeKind::kRout);
        CHECK(f.u().supply == 0);
        CHECK(out.retreat.supplyCaptured == 100 * 2 / 8);
        CHECK(out.supplyCaptured == 100 * 2 / 8 + 100 * 3 / 8);  // 25 + 37, each truncated
        CHECK(f.b.state.supplyPool == std::array<int, 2>{0, 62});
        CHECK(f.b.state.losses.supplyCaptured == std::array<int, 2>{0, 62});
    }
    SECTION("trapped: none of it (498cb8 takes the other branch); 498dc8 credits the whole supply and leaves it") {
        FoundBranchBoard f(kInfantry);
        f.b.blockNeighbours(202);
        f.u().supply = 5;
        f.u().weaponIdx = 0;
        f.u().dugIn = true;
        const MoraleOutcomeResult out = f.resolve();
        REQUIRE(out.kind == CombatOutcomeKind::kSurrenderDestroy);
        CHECK(f.u().supply == 5);
        CHECK(out.supplyCaptured == 100 * 5 / 8);  // on the men before the removal's zero
        CHECK(f.b.state.supplyPool == std::array<int, 2>{0, 62});
        CHECK(f.u().dugIn);
        CHECK(f.u().stat9 == 54);
    }
    SECTION("morale: the 44d710 move's tail store (0045c1e0 45cbc7, #104) at the destination, with the rolled "
            "stats (Tree Morale 6 at 202 only)") {
        // 498f90 stores 467860 at the origin first; the move's own store at the hex the unit ends on
        // then replaces it with nothing reading stat9 in between, so only the second is visible here
        // (before #104 this section pinned the first, 6 higher).
        FoundBranchBoard f(kInfantry);
        BattleState atDestination = f.b.state;
        atDestination.units[size_t(f.unit)].stat8 = 36;  // the found branch's rolls come first: f(4, 65), f(2, 65)
        atDestination.units[size_t(f.unit)].stat7 = 38;
        BattleState atOrigin = atDestination;
        atDestination.moveUnit(f.unit, 103);
        const int expected = refreshUnitMorale(atDestination, f.unit, f.b.tables());
        REQUIRE(refreshUnitMorale(atOrigin, f.unit, f.b.tables()) == expected + 6);
        REQUIRE(expected != 54);
        REQUIRE(f.resolve().kind == CombatOutcomeKind::kRetreat);
        CHECK(f.u().stat9 == expected);
    }
    SECTION("44d710: dug-in (+0xd0) cleared for every class; formation 0 for classes 2, 4, 7, 8 (44d75b..44d76f), "
            "kept for 1 and 9 (classes 3, 5, 6 rout on this board)") {
        const std::vector<std::pair<int, int>> classes = {{kEngineer, 0}, {kHq, 0},       {kArtillery, 0},
                                                          {kClass8, 0},   {kInfantry, 1}, {kHeavyArtillery, 1}};
        for (const auto& [typeIdx, formation] : classes) {
            INFO("unit type idx " << typeIdx);
            FoundBranchBoard f(typeIdx);
            f.u().dugIn = true;
            REQUIRE(f.resolve().kind == CombatOutcomeKind::kRetreat);
            CHECK_FALSE(f.u().dugIn);
            CHECK(f.u().formation == formation);
        }
    }
    SECTION("the half-start stand-in (resolveRetreatOrDestroy) moves the unit and runs none of it; the move "
            "itself stores stat9 (0045c1e0 from 497d68, #104)") {
        FoundBranchBoard f(kArtillery);
        f.u().supply = 5;
        f.u().dugIn = true;
        BattleState atDestination = f.b.state;
        atDestination.moveUnit(f.unit, 103);
        const int refreshed = refreshUnitMorale(atDestination, f.unit, f.b.tables());  // stats unrolled
        REQUIRE(refreshed != 54);
        const RetreatResolution r = f.b.resolve(f.unit, 302, MoraleOutcome::kRout);
        REQUIRE(r.retreated);
        CHECK(f.u().hexId == 103);
        CHECK(f.u().supply == 5);
        CHECK(f.u().dugIn);
        CHECK(f.u().formation == 1);
        CHECK(f.u().stat7 == 40);
        CHECK(f.u().stat8 == 40);
        CHECK(f.u().stat9 == refreshed);
    }
}

TEST_CASE("resolveAttack hands its difficulty to the found-branch rolls (AttackOptions -> StatRollInputs)",
          "[stage15][retreat-search]") {
    // The found-branch board as a real melee attack (opponent on 302 attacks the unit on
    // 202) at difficulty 1: the found branch's two records carry p 50 (65 at difficulty 0).
    FoundBranchBoard f(kInfantry);
    BattleUnit& att = f.b.state.units[size_t(f.opp)];
    att.weaponIdx = 0;  // makeWeapons 501, melee
    att.supply = 8;
    att.mp = 5;
    passMeleeLadder(att);
    f.u().weaponIdx = 0;
    f.b.state.currentSide = 1;
    AttackOptions opts;
    opts.eligibility.difficulty = 1;
    FixedRng r55(55);
    const AttackResult r = resolveAttack(f.b.state, f.opp, 202,
                                         {f.b.types, f.b.weapons, f.b.map, f.b.tiles, f.b.terrain, f.b.trans},
                                         r55, nullptr, opts);
    REQUIRE(r.ok);
    REQUIRE(r.defenderRetreated);
    REQUIRE(f.u().hexId == 103);
    std::vector<DecrementRecord> found;
    for (const DecrementRecord& rec : r.decrementLog)
        if (rec.source == DecrementSource::kFoundBranch) found.push_back(rec);
    REQUIRE(found.size() == 2);
    for (const DecrementRecord& rec : found) CHECK(rec.p == 50);
}

TEST_CASE("resolveAttack hands its time-of-day boost to the found-branch rolls (AttackOptions -> StatRollInputs)",
          "[stage15][retreat-search]") {
    // A Range-1 attack (kShortNoReturn: no return fire, no second exchange). The defender's
    // stat8 losses are the hex decrement, the hot-lead rolls, (on a routCheck rout) the
    // 004671a0(D, 0, 6) roll and, when it finds a hex, the found branch; a twin board whose neighbours
    // are unresolved traps it instead, so the stat8 difference is the found branch alone: f(N8), N8 =
    // round((7 + b) * 0.5) -- 4 (loss 4) with no boost, 6 (loss f(6, 65) = 5) with boost 4. With no
    // boost the defender retreats through retreatCheck (no store); the boost's extra hex losses make
    // routCheck fire, whose store (#52) leaves stat7 at 1 before the found branch. So the stat7 roll
    // is read from its record: N7 = round((4 + b) * 0.5) = 2, then 4.
    struct Losses {
        int stat8 = 0;
        int stat7 = 0;
        int foundN7 = -1;
    };
    const auto lossesAt = [](int boost, bool trapped) {
        FoundBranchBoard f(kInfantry);
        if (trapped) {
            f.b.blockNeighbours(202);
            f.b.open(302);
        }
        BattleUnit& att = f.b.state.units[size_t(f.opp)];
        att.weaponIdx = 1;  // makeWeapons 502, Range 1
        att.supply = 8;
        att.mp = 5;
        passWorthiness(att);
        f.b.state.currentSide = 1;
        AttackOptions opts;
        opts.timeOfDayBonus = boost;
        FixedRng combatDraws(0);  // firepower, leader and kind-6 rolls; the found-branch rolls draw nothing (T2b)
        const AttackResult r = resolveAttack(f.b.state, f.opp, 202,
                                             {f.b.types, f.b.weapons, f.b.map, f.b.tiles, f.b.terrain, f.b.trans},
                                             combatDraws, nullptr, opts);
        REQUIRE(r.ok);
        REQUIRE(r.dispatch == CombatDispatch::kShortNoReturn);
        REQUIRE((trapped ? r.defenderTrappedDestroyed : r.defenderRetreated));
        Losses out{.stat8 = f.u().stat8, .stat7 = f.u().stat7};
        for (const DecrementRecord& rec : r.decrementLog)
            if (rec.source == DecrementSource::kFoundBranch && rec.stat == 7) out.foundN7 = rec.n;
        return out;
    };
    for (const auto& [boost, n8, n7, routStore] : std::vector<std::array<int, 4>>{{0, 4, 2, 0}, {4, 5, 4, 1}}) {
        INFO("boost " << boost);
        const Losses found = lossesAt(boost, false);
        const Losses trapped = lossesAt(boost, true);
        CHECK(trapped.stat8 - found.stat8 == n8);
        CHECK(found.foundN7 == n7);
        CHECK(trapped.foundN7 == -1);
        CHECK((trapped.stat7 == 1) == bool(routStore));
    }
}

TEST_CASE("#56 00498be0 found-branch rolls at difficulty 2: flag 1, so the +15 applies with the commanding HQ "
          "near in formation 1 (a larger drop)", "[retreat-search]") {
    const auto ps = [](int hqHex, int hqFormation) {
        FoundBranchBoard f(kInfantry);
        addCommandingHq(f.b.state, f.unit, hqHex, hqFormation, /*pending=*/true);
        DecrementLog log;
        REQUIRE(f.resolve(2, 0, &log).kind == CombatOutcomeKind::kRetreat);
        REQUIRE(log.size() == 2);
        CHECK(log[0].p == log[1].p);
        return log[0].p;
    };
    const int far = ps(206, 1);  // 4 hexes from 202
    CHECK(ps(205, 1) == far + 15);
    CHECK(ps(205, 0) == far);
}

TEST_CASE("00498be0 found-branch stat rolls: 004671a0 (stat8, H-Defend) then 00467340 (stat7, O-Defend) through "
          "00466b80, before the 00467860 refresh", "[stage15][retreat-search]") {
    // Tree H-Defend 7, O-Defend -4 at the origin: N = round((|v| + boost if |v| > 0) * 0.5) =
    // 4 and 2 with no boost; each stat drops by f(N, p) (00466b80, srand(0) per call), floored at
    // 1. p = 65 at difficulty 0, 50 at 1.
    SECTION("difficulty 0: stat8 -f(4) = -4, then stat7 -f(2) = -2, recorded health first") {
        FoundBranchBoard f(kInfantry);
        DecrementLog log;
        REQUIRE(f.resolve(0, 0, &log).kind == CombatOutcomeKind::kRetreat);
        CHECK(f.u().stat8 == 36);
        CHECK(f.u().stat7 == 38);
        CHECK(log == DecrementLog{{f.unit, DecrementSource::kFoundBranch, 5, 8, 4, 65, 40, 36},
                                  {f.unit, DecrementSource::kFoundBranch, 5, 7, 2, 65, 40, 38}});
    }
    SECTION("difficulty: N 5 (boost 2) loses f(5, 65) = 5 at p 65 and f(5, 50) = 4 at p 50") {
        FoundBranchBoard easy(kInfantry);
        REQUIRE(easy.resolve(0, 2, nullptr).kind == CombatOutcomeKind::kRetreat);
        CHECK(easy.u().stat8 == 35);
        FoundBranchBoard normal(kInfantry);
        REQUIRE(normal.resolve(1, 2, nullptr).kind == CombatOutcomeKind::kRetreat);
        CHECK(normal.u().stat8 == 36);
    }
    SECTION("00466610 boost 2 before the halving: N = round(9 * 0.5) = 5 and round(6 * 0.5) = 3") {
        FoundBranchBoard f(kInfantry);
        DecrementLog log;
        REQUIRE(f.resolve(0, 2, &log).kind == CombatOutcomeKind::kRetreat);
        CHECK(f.u().stat8 == 35);
        CHECK(f.u().stat7 == 37);
        REQUIRE(log.size() == 2);
        CHECK(log[0].n == 5);
        CHECK(log[1].n == 3);
    }
    SECTION("a zero field takes no boost (467429 jle): H-Defend 0 gives N 0 for stat8") {
        FoundBranchBoard f(kInfantry, /*treeODefend=*/-4, /*treeHDefend=*/0);
        DecrementLog log;
        REQUIRE(f.resolve(0, 2, &log).kind == CombatOutcomeKind::kRetreat);
        CHECK(f.u().stat8 == 40);
        CHECK(f.u().stat7 == 37);
        REQUIRE(log.size() == 2);
        CHECK(log[0].n == 0);
        CHECK(log[1].n == 3);
    }
    SECTION("floored at 1 (467307, 4674a7)") {
        FoundBranchBoard f(kInfantry);
        f.u().stat8 = 2;
        f.u().stat7 = 1;
        // stat7/stat8 below the 30 breakpoint: routCheck's other gates decide, so only
        // the found branch matters here, whatever the kind.
        const MoraleOutcomeResult out = f.resolve(0, 0, nullptr);
        REQUIRE(out.retreat.retreated);
        CHECK(f.u().stat8 == 1);
        CHECK(f.u().stat7 == 1);
    }
    SECTION("the 00467860 refresh reads the rolled stats") {
        // The visible store is the retreat move's (45cbc7, at the destination 103, #104); the found
        // branch's own at 498f90 reads the same rolled stats at the origin and is replaced by it.
        FoundBranchBoard f(kInfantry);
        BattleState rolled = f.b.state;
        rolled.moveUnit(f.unit, 103);
        BattleState unrolled = rolled;
        rolled.units[size_t(f.unit)].stat8 = 36;
        rolled.units[size_t(f.unit)].stat7 = 38;
        const int expected =
            refreshUnitMorale(rolled, f.unit, f.b.tables());
        REQUIRE(refreshUnitMorale(unrolled, f.unit, f.b.tables()) != expected);
        REQUIRE(f.resolve(0, 0, nullptr).kind == CombatOutcomeKind::kRetreat);
        CHECK(f.u().stat9 == expected);
    }
}

TEST_CASE("00498990 re-places the attacker with 00497550, which rebuilds the destination cell in roster order "
          "(task-time pin B9)",
          "[stage16][relocation]") {
    // A lifted attacker (index 0) whose own hex refuses it (unresolved terrain): step 2 takes 2120, where a
    // stack-compatible friend with a HIGHER index already stands. Appending would list [1, 0]; 00412950 lists
    // roster order, [0, 1].
    SearchBoard b;
    const int a = b.add(kInfantry, 2020, 0);
    const int gun = b.add(kArtillery, 2120, 0);
    b.add(kInfantry, 2220, 1);
    REQUIRE(gun > a);
    b.block(2020);
    b.state.moveUnit(a, -1);
    const MoraleOutcomeResult out = relocateBrokenAttacker(b.state, a, 1, 2020, 2220, b.tables());
    CHECK(out.retreatHexId == 2120);
    CHECK(b.state.unitsAt(2120) == std::vector<int>{a, gun});
}

TEST_CASE("A retreat onto an enemy-owned empty hex takes its ownership and awards no VP (#63)",
          "[stage19][retreat-search]") {
    // 0044d710 -> 0045c1e0 writes the owner byte on the stepped hex (45c7b1/45c951). Its VP
    // capture (44c260 at 45caf3) needs modal 0x76's answer, asked only when fleeing_unit == 0;
    // a retreat passes 1 (44d78b). The open-field search sends 2020 straight back to 2021.
    SearchBoard b;
    const int u = b.add(kInfantry, 2020, 1);
    b.add(kInfantry, 2019, 0);
    hexRef(b.map, 2021).list8 = {5, 7};
    b.state.vpOwner[2021] = 0;
    const RetreatResolution r = b.resolve(u, 2019, MoraleOutcome::kRetreat);
    REQUIRE(r.retreated);
    REQUIRE(r.destinationHexId == 2021);
    CHECK(b.state.vpOwner.at(2021) == 1);
    CHECK(b.state.vpAccrued == std::array<int, 2>{0, 0});
    CHECK(b.state.vpHexValue == std::array<int, 2>{0, 0});
}
