// Stage 16 T2d: 0044aed0's attached-org commander override (leaderInfluenceValue).
// Stage 28 (#54 part 1): 0044b8b0's health rescale of the copied record.
#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <vector>

#include "battle/battle_model.h"
#include "corpus_util.h"
#include "gamedata/game_set.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/scenario.h"
#include "rules/battle_state.h"
#include "rules/combat.h"
#include "combat_test_util.h"
#include "rules_test_util.h"

using namespace cwg2;
using namespace cwg2::rules_test;

namespace {

LeaderState leaderWith(int u6, int u7, int u8) {
    LeaderState l;
    l.u6 = u6;
    l.u7 = u7;
    l.u8 = u8;
    return l;
}

// Own leader 0 (10/20/30), commanders 1 (70/80/90) and 2 (40/45/50); org 0 led by leader 1.
BattleState attachedState() {
    BattleState st;
    st.leaders = {leaderWith(10, 20, 30), leaderWith(70, 80, 90), leaderWith(40, 45, 50)};
    OrgState org;
    org.commanderIdx = 1;
    st.orgs = {org};
    return st;
}

}  // namespace

TEST_CASE("leaderInfluenceValue: an attached org's commander replaces the own leader in every slot, "
          "re-resolved on each call [RE 0044aed0 44af19..44af54]",
          "[stage16][attached-org]") {
    BattleState st = attachedState();
    BattleUnit unit;
    unit.leaderIdx = 0;
    using S = LeaderInfluenceSlot;

    // Not attached: the own leader.
    CHECK(leaderInfluenceValue(st, unit, S::kMoraleBlend) == 10.0);
    CHECK(leaderInfluenceValue(st, unit, S::kSeverityBias) == 20.0);
    CHECK(leaderInfluenceValue(st, unit, S::kBreakpoint) == 30.0);

    // Attached: the whole commander record (u6, u7 and u8 all move).
    unit.attachedOrgIdx = 0;
    CHECK(leaderInfluenceValue(st, unit, S::kMoraleBlend) == 70.0);
    CHECK(leaderInfluenceValue(st, unit, S::kSeverityBias) == 80.0);
    CHECK(leaderInfluenceValue(st, unit, S::kBreakpoint) == 90.0);
    CHECK(leaderU7For(st, unit) == 80);  // the u7 reader of statDamageSuccessProbability's difficulty-2 arm

    // 00463600 replaces the org's commander: the next read follows it (no caching).
    st.orgs[0].commanderIdx = 2;
    CHECK(leaderInfluenceValue(st, unit, S::kMoraleBlend) == 40.0);
    CHECK(leaderInfluenceValue(st, unit, S::kBreakpoint) == 50.0);

    // A commanderless attached org reads as no leader (1 after the clamp), not the own leader.
    st.orgs[0].commanderIdx = -1;
    for (const auto slot : {S::kMoraleBlend, S::kSeverityBias, S::kBreakpoint})
        CHECK(leaderInfluenceValue(st, unit, slot) == 1.0);
}

TEST_CASE("routCheck's breakpoint reads the attached commander's u8 [RE 00463df0, 0044aed0 44af19]",
          "[stage16][attached-org]") {
    // breakPoint = round((200 - u8) * 0.2 - 10): own u8 30 -> 24, commander u8 90 -> 12. With stat7 =
    // stat8 = 20 the own leader leaves both under the breakpoint and the 10:1 opponent routs the unit;
    // the commander's breakpoint 12 lets stat7 stand it fast.
    BattleState st = attachedState();
    BattleUnit unit;
    unit.leaderIdx = 0;
    unit.stat7 = 20;
    unit.stat8 = 20;
    unit.stat9 = 10;
    unit.men = 100;
    unit.origMen = 100;
    unit.hexId = 101;
    BattleUnit opponent;
    opponent.side = 1;
    opponent.stat7 = 50;
    opponent.stat8 = 50;
    opponent.men = 1000;
    opponent.origMen = 1000;
    opponent.hexId = 102;
    const int u = st.addUnit(unit);
    const int o = st.addUnit(opponent);
    const SpreadTable noTypes;

    CHECK(routCheck(st, u, o, noTypes) == MoraleOutcome::kRout);
    st.units[size_t(u)].attachedOrgIdx = 0;
    CHECK(routCheck(st, u, o, noTypes) == MoraleOutcome::kStandFast);
}

TEST_CASE("HARDEE1 oracle dumps a3/a4: refreshUnitMorale with the attached-org override reproduces every "
          "dumped stat9 [RE 0044aed0 44af19..44af54, 00467860]",
          "[stage16][attached-org][corpus]") {
    namespace fs = std::filesystem;
    const fs::path root = cwg2::test::corpusDataRoot();
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const cwg2::test::CorpusRuleTables tables = cwg2::test::loadCorpusRuleTables(paths);

    // The dump's roster holds 49 units (meta.json unit_count; records past that are unused slots).
    // Oracle units 2011, 2013 and 2025 are in the dumps but not in the port's HARDEE1 roster, so 46
    // of the 49 are compared. The dump's +0xc4 must equal the port's attachedOrgIdx (the port's org
    // order is the original's), and +0xc0 the .UDT f22 the field is built from.
    constexpr int kDumpUnits = 49;
    const fs::path dumps = fs::path(CWG2_REPO_ROOT) / "re" / "dumps" / "dyntrace-oracle-w3";
    for (const char* dump : {"20260731T105914_after-attack-3", "20260731T110030_after-attack-4"}) {
        CAPTURE(dump);
        std::ifstream f(dumps / (std::string(dump) + ".roster.bin"), std::ios::binary);
        REQUIRE(f);
        const std::vector<char> d((std::istreambuf_iterator<char>(f)), {});
        REQUIRE(d.size() >= size_t(kDumpUnits) * 0xf8);
        const auto field = [&](int rec, int off) {
            int v;
            std::memcpy(&v, d.data() + rec * 0xf8 + off, 4);
            return v;
        };

        BattleModel model(loadScenarioSet(paths, paths.scenarioDir() / "HARDEE1.NSC"));
        struct Row {
            int idx, id, stat9;
        };
        std::vector<Row> rows;
        std::set<int> absent;
        for (int r = 0; r < kDumpUnits; ++r) {
            const int id = field(r, 0);
            const auto idx = unitIndexByRosterId(model.state, model.set.roster, id);
            if (!idx) {
                absent.insert(id);
                continue;
            }
            BattleUnit& u = model.state.units[size_t(*idx)];
            CAPTURE(id);
            CHECK(u.attachedOrgIdx == (field(r, 0xc0) == 99999 ? -1 : field(r, 0xc4)));
            u.stat7 = field(r, 0x74);
            u.stat8 = field(r, 0x78);
            u.stat10 = field(r, 0x84);
            u.stat11 = field(r, 0x88);
            u.origMen = field(r, 0xb8);
            u.men = field(r, 0xbc);
            u.historyStat = field(r, 0xd8);
            u.formation = field(r, 0xb0);
            u.dugIn = field(r, 0xd0) != 0;
            u.supply = field(r, 0x9c);
            if (u.hexId != field(r, 0x8c)) model.state.moveUnit(*idx, field(r, 0x8c));
            rows.push_back({*idx, id, field(r, 0x7c)});
        }
        CHECK(absent == std::set<int>{2011, 2013, 2025});
        REQUIRE(rows.size() == 46);
        for (const Row& row : rows) {
            CAPTURE(row.id);
            BattleState st = model.state;
            CHECK(refreshUnitMorale(st, row.idx, tables.view(model.set.map)) == row.stat9);
        }
    }
}

TEST_CASE("leaderHealthRescale: stat * (100 + (health - 99) / 2) / 100, both divisions truncating "
          "[RE 0044b8f0 44b8f0..44b90d]",
          "[stage28][leader-health]") {
    CHECK(leaderHealthRescale(99, 100) == 99);  // (100 - 99) / 2 truncates to 0
    CHECK(leaderHealthRescale(99, 99) == 99);
    CHECK(leaderHealthRescale(99, 98) == 99);  // -1 / 2 truncates to 0 (a floor gives 98; so does "- 100")
    CHECK(leaderHealthRescale(99, 97) == 98);  // factor 99: 9801 / 100
    CHECK(leaderHealthRescale(99, 80) == 90);  // -19 / 2 = -9, factor 91 (a floor gives 90 -> 89)
    CHECK(leaderHealthRescale(99, 0) == 50);   // -99 / 2 = -49, factor 51 (a factor of 50 gives 49)
    CHECK(leaderHealthRescale(1, 80) == 0);    // not clamped here
}

TEST_CASE("leaderInfluenceValue rescales the copied record by its own health, before the clamp "
          "[RE 0044aed0 44af5e..44af63, 44b197..44b209]",
          "[stage28][leader-health]") {
    using S = LeaderInfluenceSlot;
    BattleState st = attachedState();  // own leader 0 (10/20/30), commander 1 (70/80/90)
    st.leaders[0] = leaderWith(99, 60, 1);
    st.leaders[0].health = 80;
    st.leaders[1].health = 59;  // (59 - 99) / 2 = -20: factor 80
    BattleUnit unit;
    unit.leaderIdx = 0;

    // Own leader at health 80 (factor 91): every slot, u8 = 1 -> 0 -> clamped back to 1.
    CHECK(leaderInfluenceValue(st, unit, S::kMoraleBlend) == 90.0);
    CHECK(leaderInfluenceValue(st, unit, S::kSeverityBias) == 54.0);  // 60 * 91 / 100 = 54.6
    CHECK(leaderU7For(st, unit) == 54);
    CHECK(leaderInfluenceValue(st, unit, S::kBreakpoint) == 1.0);

    // Attached: the commander's ratings by the commander's health, not the own leader's.
    unit.attachedOrgIdx = 0;
    CHECK(leaderInfluenceValue(st, unit, S::kMoraleBlend) == 56.0);
    CHECK(leaderInfluenceValue(st, unit, S::kSeverityBias) == 64.0);
    CHECK(leaderInfluenceValue(st, unit, S::kBreakpoint) == 72.0);

    // The rescale acts on a copy (44aef7..44af17 refills the scratch on every call): the stored
    // ratings are unchanged and a second read gives the same value.
    CHECK(st.leaders[1].u6 == 70);
    CHECK(leaderInfluenceValue(st, unit, S::kMoraleBlend) == 56.0);

    // A healthy record at the top of the range is still clamped to 99 afterwards.
    st.leaders[1] = leaderWith(120, 120, 120);
    st.leaders[1].health = 80;  // 120 * 91 / 100 = 109
    CHECK(leaderInfluenceValue(st, unit, S::kMoraleBlend) == 99.0);
}

TEST_CASE("a leader's wound lowers the unit's refreshed stat9 through the +0x68 slot "
          "[RE 00467860, 0044aed0 44af63]",
          "[stage28][leader-health]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(2, 2);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();
    const RuleTables tables{unitTypes, weapons, map, tileInfo, terrFx, transFx};

    LeaderRecord leader;
    leader.id = 5000;
    leader.u6 = 80;
    UnitRecord rec = makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/100, /*origMen=*/100);
    rec.weaponId = 501;
    rec.leaderId = 5000;
    ScenarioSet set;
    set.roster = resolveRoster({rec}, {leader}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    REQUIRE(st.units[0].leaderIdx == 0);
    REQUIRE(st.leaders[0].health == 99);
    for (int BattleUnit::* stat : {&BattleUnit::stat7, &BattleUnit::stat8, &BattleUnit::stat10, &BattleUnit::stat11})
        st.units[0].*stat = 40;

    // weightedAvg = round(0.85 * 40 + 0.15 * slot): slot 80 -> 46; at health 59 the slot is
    // 80 * 80 / 100 = 64 -> round(43.6) = 44. The other terms do not read the leader.
    const int healthy = refreshUnitMorale(st, 0, tables);
    st.leaders[0].health = 59;
    const int wounded = refreshUnitMorale(st, 0, tables);
    CHECK(healthy - wounded == 2);
    CHECK(wounded == expectedRefreshedMorale(st.units[0], unitTypes, map, tileInfo, terrFx, transFx, 64.0));
}

TEST_CASE("STONES1 unit 2035 reads its attached commander S.S. Fry (80/80/80 at health 80) as 72 "
          "[RE 0044aed0 44af19..44af63]",
          "[stage28][leader-health][corpus]") {
    namespace fs = std::filesystem;
    const fs::path root = cwg2::test::corpusDataRoot();
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    BattleModel model(loadScenarioSet(paths, paths.scenarioDir() / "STONES1.NSC"));
    const auto idx = unitIndexByRosterId(model.state, model.set.roster, 2035);
    REQUIRE(idx);
    const BattleUnit& unit = model.state.units[size_t(*idx)];
    REQUIRE(unit.attachedOrgIdx >= 0);
    const int commander = model.state.orgs[size_t(unit.attachedOrgIdx)].commanderIdx;
    REQUIRE(commander >= 0);
    const LeaderState& fry = model.state.leaders[size_t(commander)];
    CHECK(fry.u6 == 80);
    CHECK(fry.u7 == 80);
    CHECK(fry.u8 == 80);
    CHECK(fry.health == 80);
    // 80 * (100 + (80 - 99) / 2) / 100 = 80 * 91 / 100 = 72 in every slot (80 without the rescale).
    using S = LeaderInfluenceSlot;
    for (const auto slot : {S::kMoraleBlend, S::kSeverityBias, S::kBreakpoint})
        CHECK(leaderInfluenceValue(model.state, unit, slot) == 72.0);
}
