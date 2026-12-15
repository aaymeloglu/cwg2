// Stage 38 A1: Civilwar.ini's VP constants (0045ab90), the .SCF VP= seed, the live per-hex VP accessors and
// 00475280. Facts: re/export/stage38-evidence/pins-vp.md §1, §3, §4.2, §7.
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <filesystem>
#include <fstream>
#include <string>

#include "corpus_util.h"
#include "gamedata/game_set.h"
#include "gamedata/vp_rules.h"
#include "rules/battle_state.h"
#include "rules/combat_basics.h"
#include "rules_test_util.h"
#include "shell_test_util.h"

using namespace cwg2;
using cwg2::rules_test::makeSet;
using cwg2::rules_test::makeUnitWithStats;
using cwg2::test::TempDir;

namespace {

void writeIni(const std::filesystem::path& dir, const std::string& name, const std::string& text) {
    std::ofstream(dir / name, std::ios::binary) << text;
}

const std::filesystem::path kShippedExecDir = std::filesystem::path(CWG2_REPO_ROOT) / "engine" / "data";

}  // namespace

TEST_CASE("the shipped Civilwar.ini gives 3/3/6, creation halved to 5/10, hold 0.025f [RE 0045ab90]",
          "[stage38][vp]") {
    const VpRules r = loadVpRules(kShippedExecDir);
    CHECK(r.attacksToCreate == 3);
    CHECK(r.attackRegiment == 3);
    CHECK(r.attackBrigade == 6);
    CHECK(r.creationRegiment == 5);  // 10 / 2 (45acb5..45acc6)
    CHECK(r.creationBrigade == 10);  // 20 / 2 (45accb..45ace0)
    CHECK(r.hold == 0.025f);         // .05 x 0.5f stored as float (45acac..45acd1)
}

TEST_CASE("a missing Civilwar.ini, section or key gives 0 [RE 0045ab90 default \"error\" -> atoi 0]",
          "[stage38][vp]") {
    TempDir tmp{"vp_rules"};
    CHECK(loadVpRules(tmp.path()) == VpRules{});

    writeIni(tmp.path(), "civilwar.ini", "[other]\nVP_attack_brigade=6\n");
    CHECK(loadVpRules(tmp.path()) == VpRules{});

    writeIni(tmp.path(), "civilwar.ini", "[MAIN]\nvp_attack_brigade= 7x\nVP_creation_brigade=-3\nVP_creation_regiment=11\n"
                                         "VP_hold=0.3junk\nVP_attacks_to_create=\n");
    const VpRules r = loadVpRules(tmp.path());
    CHECK(r.attackBrigade == 7);        // atoi: leading digits; key and section match case-insensitively
    CHECK(r.attackRegiment == 0);       // absent
    CHECK(r.attacksToCreate == 0);      // empty value
    CHECK(r.creationRegiment == 5);     // 11 / 2 truncates
    CHECK(r.creationBrigade == -1);     // -3 / 2 truncates toward zero (cdq; sub; sar 1)
    CHECK(r.hold == float(0.3 * 0.5));  // atof prefix, then x 0.5 rounded to float
}

TEST_CASE("the file name is matched case-insensitively; an unparsable file gives 0", "[stage38][vp]") {
    TempDir tmp{"vp_rules_case"};
    writeIni(tmp.path(), "CIVILWAR.INI", "[main]\nVP_attack_regiment=4\n");
    CHECK(loadVpRules(tmp.path()).attackRegiment == 4);
    writeIni(tmp.path(), "CIVILWAR.INI", "[main]\nVP_attack_regiment=4\nnot a key value line\n");
    CHECK(loadVpRules(tmp.path()) == VpRules{});  // port bound: the INI parser rejects the file
}

TEST_CASE("loadScenarioSet carries the exec dir's VpRules and buildBattleState copies them", "[stage38][vp][corpus]") {
    const std::filesystem::path root = cwg2::test::corpusDataRoot();
    if (!std::filesystem::exists(root / "CWG2DATA")) SKIP("game data not present");
    const GameDataPaths paths{root / "CWG2DATA", kShippedExecDir};
    const ScenarioSet set = loadScenarioSet(paths, paths.scenarioDir() / "BULL1.NSC");
    CHECK(set.vpRules == loadVpRules(kShippedExecDir));
    const BattleState st = buildBattleState(set);
    CHECK(st.vpRules == set.vpRules);
    // BULL1.SCF VP=0,200 seeds both accumulators (405512..405522); pts_from_VPs starts 0 (4054fc..405510).
    CHECK(st.vpAccrued == std::array<int, 2>{0, 200});
    CHECK(st.vpHexValue == std::array<int, 2>{0, 200});
    CHECK(st.vpFromHexes == std::array<int, 2>{0, 0});
}

TEST_CASE("buildBattleState seeds vpAccrued and vpHexValue from .SCF VP= [RE 00405080 405512]", "[stage38][vp]") {
    ScenarioSet set = makeSet({makeUnitWithStats(1000, 0, 101, 0, 50, 50)});
    set.info.vp = {197, 271};
    set.vpRules.attackBrigade = 6;
    BattleState st = buildBattleState(set);
    CHECK(st.vpAccrued == std::array<int, 2>{197, 271});
    CHECK(st.vpHexValue == std::array<int, 2>{197, 271});
    CHECK(st.origVp == std::array<int, 2>{197, 271});
    CHECK(st.vpFromHexes == std::array<int, 2>{0, 0});
    CHECK(st.vpRules.attackBrigade == 6);

    set.info.vp = {40};  // a short list leaves the missing side 0
    st = buildBattleState(set);
    CHECK(st.vpAccrued == std::array<int, 2>{40, 0});
    CHECK(st.vpHexValue == std::array<int, 2>{40, 0});
}

TEST_CASE("the live per-hex VP reads the map until the battle sets it [pins-vp.md §7]", "[stage38][vp]") {
    ScenarioMap map;
    map.info.xsize = 3;
    map.info.ysize = 3;
    map.hexes.resize(9);
    for (size_t i = 0; i < map.hexes.size(); ++i) map.hexes[i].hexId = int(i / 3) * 100 + int(i % 3);
    map.hexes[1 * 3 + 2].list8 = {15, 5};   // hex 102
    map.hexes[2 * 3 + 0].list8 = {7};       // hex 200: one slot parsed
    map.hexes[1 * 3 + 2].meleeVpCount = 2;  // hex 102, field 20

    BattleState st;
    CHECK(st.vpPairAt(map, 102) == std::array<int, 2>{15, 5});
    CHECK(st.vpPairAt(map, 200) == std::array<int, 2>{7, 0});
    CHECK(st.vpPairAt(map, 0) == std::array<int, 2>{0, 0});
    CHECK(st.vpPairAt(map, 900) == std::array<int, 2>{0, 0});  // off the map
    CHECK(st.vpValueAt(map, 102, 0) == 15);
    CHECK(st.vpValueAt(map, 102, 1) == 5);
    CHECK(st.vpValueAt(map, 102, 2) == 0);
    CHECK(st.vpValueAt(map, 102, -1) == 0);
    CHECK(st.meleeVpCountAt(map, 102) == 2);
    CHECK(st.meleeVpCountAt(map, 0) == 0);
    CHECK(st.meleeVpCountAt(map, 900) == 0);

    st.setVpPair(102, {18, 8});
    st.setMeleeVpCount(0, 1);
    CHECK(st.vpPairAt(map, 102) == std::array<int, 2>{18, 8});
    CHECK(st.vpValueAt(map, 102, 1) == 8);
    CHECK(st.meleeVpCountAt(map, 0) == 1);
    CHECK(map.hexes[1 * 3 + 2].list8 == std::vector<int>{15, 5});  // the map is not written
}

TEST_CASE("ceilAwaySlack is 00475280: ceiling away from zero with a 1e-9 slack [pins-vp.md §3]", "[stage38][vp]") {
    CHECK(ceilAwaySlack(0.0) == 0);
    CHECK(ceilAwaySlack(0.2) == 1);
    CHECK(ceilAwaySlack(1.0) == 1);
    CHECK(ceilAwaySlack(1.0 + 1e-8) == 2);    // past the slack
    CHECK(ceilAwaySlack(1.0 + 1e-10) == 1);   // inside the slack
    CHECK(ceilAwaySlack(-0.2) == -1);
    CHECK(ceilAwaySlack(-1.0) == -1);
    CHECK(ceilAwaySlack(2.5) == 3);           // not roundHalfAway's 3 by coincidence: 2.1 below
    CHECK(ceilAwaySlack(2.1) == 3);
    CHECK(roundHalfAway(2.1) == 2);
    // The drift's product v x double(0.025f) (§3): 40, 80, 120 land just past an integer.
    const double hold = double(0.025f);
    const auto inc = [&](int v) { return ceilAwaySlack(double(v) * hold); };
    CHECK(inc(1) == 1);
    CHECK(inc(39) == 1);
    CHECK(inc(40) == 2);
    CHECK(inc(79) == 2);
    CHECK(inc(80) == 3);
    CHECK(inc(120) == 4);
    CHECK(inc(159) == 4);
    CHECK(inc(160) == 5);
    CHECK(ceilAwaySlack(40 * 0.025) == 1);  // a plain double 0.025 gives one less
}
