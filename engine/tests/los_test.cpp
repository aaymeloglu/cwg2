#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>
#include <tuple>
#include <vector>

#include "combat_test_util.h"
#include "corpus_util.h"
#include "gamedata/game_set.h"
#include "gamedata/gamedata_paths.h"
#include "rules/los.h"
#include "rules/movement.h"

using namespace cwg2;
using namespace cwg2::rules_test;

namespace {
// P-9/X-1: LOS keys MapHex::u2 (MHX field 2), so no TILEINFO is involved; a
// blocking hex is made by setting u2 = 32768 (TRANSFX "Tree", LOS Block? 1).
constexpr int kTreeU2 = 32768;
struct LosFixture {
    ScenarioMap map;
    TransFxTable trans;
};
LosFixture losFixture(int cols, int rows) {
    LosFixture f;
    f.map = makeUniformMap(cols, rows);  // post-T2B: every hex already carries u2 = 1 (Grass)
    const std::string transTsv = kTransFxHeader + "1\t1\t0\t0\tGrass\t\t\r\n" + "32768\t4\t1\t1\tTree\t\t\r\n";
    f.trans = parseTransFx(reinterpret_cast<const uint8_t*>(transTsv.data()), transTsv.size(), "TRANSFX.TXT");
    return f;
}
bool sees(const LosFixture& f, int from, int to) { return losHexToHex(from, to, f.map, f.trans); }
}  // namespace

TEST_CASE("Line builder: straight row 202->602 adds spine pairs at odd steps (W=10 and W=9)", "[stage14][los]") {
    const std::vector<LosLineEntry> expected = {
        {3, 2, false, true}, {4, 2, false, false}, {5, 2, false, true}, {6, 2, false, false},
        {3, 2, true, false}, {3, 3, true, false},  {5, 2, true, false}, {5, 3, true, false}};
    for (int width : {10, 9}) {
        INFO("map width=" << width);
        CHECK(buildLosLine(202, 602, width) == expected);
    }
}

TEST_CASE("Line builder: vertical line has no extra entries", "[stage14][los]") {
    const std::vector<LosLineEntry> expected = {
        {2, 2, false, false}, {2, 3, false, false}, {2, 4, false, false}, {2, 5, false, false}};
    CHECK(buildLosLine(201, 205, 10) == expected);
}

TEST_CASE("Line builder: crossing branch 202->306 (dc=1, da=3, N=4, g=1)", "[stage14][los]") {
    // P-7 hand derivation: main entries (2,3) (3,5) (3,5) (3,6); k=1, i=2 skips entry 2 and
    // adds (col idx 2, axial idx 1) = (3,4) and (col idx 1, axial idx 2) = (2,4).
    const std::vector<LosLineEntry> expected = {
        {2, 3, false, false}, {3, 5, false, true}, {3, 5, false, false}, {3, 6, false, false},
        {3, 4, false, false}, {2, 4, false, false}};
    for (int width : {10, 9}) {
        INFO("map width=" << width);
        CHECK(buildLosLine(202, 306, width) == expected);
    }
}

TEST_CASE("Line builder: N = hexDistance main entries, the Nth is the target (even and odd widths)", "[stage14][los]") {
    for (int width : {9, 10})
        for (int a = 0; a < width * 100; a += 100)
            for (int ar = 0; ar < 9; ++ar)
                for (int b = 0; b < width * 100; b += 100)
                    for (int br = 0; br < 9; ++br) {
                        const int from = a + ar, to = b + br, n = hexDistance(from, to);
                        INFO("width=" << width << " from=" << from << " to=" << to);
                        const std::vector<LosLineEntry> line = buildLosLine(from, to, width);
                        if (n == 0) {
                            CHECK(line.empty());
                            continue;
                        }
                        REQUIRE(line.size() >= size_t(n));  // N main entries, then any added ones
                        CHECK(line[size_t(n - 1)].col * 100 + line[size_t(n - 1)].row == to);
                        CHECK_FALSE(line[size_t(n - 1)].spine);
                    }
}

TEST_CASE("Flat ground: only blocking terrain blocks; a spine pair blocks only if both block", "[stage14][los]") {
    auto f = losFixture(10, 10);
    CHECK(sees(f, 202, 602));
    hexRef(f.map, 302).u2 = kTreeU2;  // one side of the 302/303 spine pair
    CHECK(sees(f, 202, 602));
    hexRef(f.map, 303).u2 = kTreeU2;  // both sides
    CHECK_FALSE(sees(f, 202, 602));
    auto g = losFixture(10, 10);
    hexRef(g.map, 402).u2 = kTreeU2;  // ordinary interior entry
    CHECK_FALSE(sees(g, 202, 602));
    auto h = losFixture(10, 10);
    hexRef(h.map, 602).u2 = kTreeU2;  // the target itself never blocks
    CHECK(sees(h, 202, 602));
    CHECK(sees(h, 202, 203));        // distance < 2 always visible
}

TEST_CASE("Elevation block-rule matrix on a vertical line 201->205", "[stage14][los]") {
    // {elev(201)=H, elev(205)=L, hex, elev(hex), visible}; all other hexes at L.
    for (const auto& [H, L, hex, e, visible] : std::vector<std::tuple<int, int, int, int, bool>>{
             {5, 1, 203, 6, false},  // B > H
             {2, 1, 202, 2, true},   // B == H: d2=3 > (H-L)*d1=1
             {4, 1, 202, 4, false},  // B == H: d2=3 <= (H-L)*d1=3
             {5, 1, 204, 2, true},   // interior: (B-L)*d1=3 == (H-B)*d2=3 -> visible
             {5, 1, 204, 3, false},  // interior: 6 > 2
             {5, 1, 202, 4, true}}) {// interior: 3 == 3 -> visible
        INFO("H=" << H << " L=" << L << " hex=" << hex << " elev=" << e);
        auto f = losFixture(10, 10);
        for (auto& x : f.map.hexes) x.elevGrid = L;
        hexRef(f.map, 201).elevGrid = H;
        hexRef(f.map, hex).elevGrid = e;
        CHECK(sees(f, 201, 205) == visible);
        CHECK(sees(f, 205, 201) == visible);  // endpoint order by elevation, not argument order
    }
}

TEST_CASE("Unit wrapper sorts hex ids low-first", "[stage14][los]") {
    auto f = losFixture(10, 10);
    hexRef(f.map, 402).u2 = kTreeU2;
    BattleState state;
    BattleUnit u;
    u.hexId = 602;
    state.addUnit(u);
    CHECK(losUnitToHex(state, 0, 202, f.map, f.trans) == losHexToHex(202, 602, f.map, f.trans));
    // P-7: no forward/reverse pair differs (5.49M pairs checked), so the 00433350 sort is
    // observationally neutral -- kept for fidelity; its mutation is a recorded equivalent mutant.
}

TEST_CASE("TRANSFX LOS Block? parses for every shipped row", "[corpus][stage14][los]") {
    const auto root = test::corpusDataRoot();
    if (!std::filesystem::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const auto trans = loadTransFx(paths.spreadDir() / "TRANSFX.TXT");
    int blocking = 0;
    for (const TransFxRow& r : trans.rows) blocking += r.losBlock ? 1 : 0;
    CHECK(blocking == 34);  // P-9 corpus count
    REQUIRE(trans.find(32768));
    CHECK(trans.find(32768)->losBlock);
    REQUIRE(trans.find(1));
    CHECK_FALSE(trans.find(1)->losBlock);
}

TEST_CASE("LOS keys MapHex::u2 (MHX field 2), never the tile-derived mask", "[stage14][los]") {
    auto f = losFixture(10, 10);
    hexRef(f.map, 402).u2 = 32769;  // Grass|Tree: absent from this fixture's TRANSFX -> never blocks
    CHECK(sees(f, 202, 602));
    auto g = losFixture(10, 10);
    hexRef(g.map, 402).list3 = {2, 99999, 99999, 99999};  // a tree overlay tile id; u2 stays Grass
    CHECK(sees(g, 202, 602));
    hexRef(g.map, 402).u2 = kTreeU2;
    CHECK_FALSE(sees(g, 202, 602));
}

TEST_CASE("Off-map line entries read the reset grid record: elevation 5, never blocking", "[stage14][los]") {
    // 100->500 on W=9, R=6 runs along the top edge: its two spine pairs are (2,-1)/(2,0) and
    // (4,-1)/(4,0). 00433440 reads (col, -1) as g_MapHexGrid[col*100-1] = (col-1, 99), a record
    // 0049a090 left at elevation 5 (49a193). Flat ground at elevation 0: the off-map first entry
    // (B = 5 > H) blocks, so each pair blocks iff its on-map partner blocks.
    auto f = losFixture(9, 6);
    CHECK(buildLosLine(100, 500, 9) == std::vector<LosLineEntry>{{2, -1, false, true}, {3, 0, false, false},
                                                                  {4, -1, false, true}, {5, 0, false, false},
                                                                  {2, -1, true, false},  {2, 0, true, false},
                                                                  {4, -1, true, false},  {4, 0, true, false}});
    CHECK(sees(f, 100, 500));
    hexRef(f.map, 200).u2 = kTreeU2;  // partner of the first pair: pair 1 blocks (skipping the
    CHECK_FALSE(sees(f, 100, 500));   // off-map entry instead would leave the line visible)
    auto g = losFixture(9, 6);
    hexRef(g.map, 400).u2 = kTreeU2;  // partner of the second pair
    CHECK_FALSE(sees(g, 100, 500));
    // The reset elevation is exactly 5: with every hex at 5 the off-map entry (B == H == L) is
    // visible, so the tree at 200 alone cannot close the pair; at 4 the same line is blocked.
    for (const auto& [elev, visible] : std::vector<std::pair<int, bool>>{{5, true}, {4, false}}) {
        INFO("flat elevation " << elev);
        auto h = losFixture(9, 6);
        for (auto& x : h.map.hexes) x.elevGrid = elev;
        hexRef(h.map, 200).u2 = kTreeU2;
        CHECK(sees(h, 100, 500) == visible);
    }
}

TEST_CASE("Map-edge LOS on shipped maps matches the original's reset-record reads", "[corpus][stage14][los]") {
    // Pairs from the T3 edge probe (all 213 maps, 170M pairs at distance 2..10: 0 differences from
    // the original model; skipping off-map entries instead differed on 2,128 pairs). Every
    // "blocked" pair below was visible under the skip.
    const auto root = test::corpusDataRoot();
    if (!std::filesystem::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const auto trans = loadTransFx(paths.spreadDir() / "TRANSFX.TXT");
    struct Case {
        const char* stem;
        int from, to;
        bool visible;
    };
    const std::vector<Case> cases = {
        {"2MAN3", 5300, 6100, false}, {"2MAN3", 5500, 6100, false}, {"2MAN3", 5700, 5900, false},
        {"2MAN3", 5900, 5700, false}, {"2MAN3", 5900, 6500, false}, {"2MAN3", 6100, 6300, false},
        {"2MAN3", 54, 254, true},     {"2MAN3", 100, 300, true},    {"WASH2", 47, 1047, false},
        {"WASH2", 100, 300, false},   {"WASH2", 100, 500, false},   {"WASH2", 247, 847, false},
        {"WASH2", 300, 500, false},   {"WASH2", 47, 247, true},     {"WASH2", 447, 647, true}};
    for (const char* stem : {"2MAN3", "WASH2"}) {
        const ScenarioSet set = loadScenarioSet(paths, findScenarioManifestByStem(paths, stem));
        for (const Case& c : cases) {
            if (std::string(c.stem) != stem) continue;
            INFO(stem << " " << c.from << "->" << c.to);
            CHECK(losHexToHex(c.from, c.to, set.map, trans) == c.visible);
        }
    }
}
