#pragma once

#include <unistd.h>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "battle/battle_model.h"
#include "combat_test_util.h"  // makeUniformMap -- shared uniform-map builder
#include "gamedata/game_set.h"
#include "gamedata/roster.h"
#include "rules/retreat.h"
#include "rules/stat_roller.h"
#include "gamedata/scenario.h"
#include "gamedata/spread.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"

namespace cwg2::rules_test {

// DAT_005f3df8 = 0 (Beginner): the difficulty argument of the rules tests that do not test difficulty.
inline constexpr int kBeginner = 0;

// The 00466b80 inputs of a Beginner (difficulty 0, p = 65), day-phase (boost 0) roll that records
// nothing: the common case of the rules tests (Stage 16 T2b).
inline constexpr StatRollInputs kBeginnerNoLog{kBeginner, /*timeOfDayBonus=*/0, /*log=*/nullptr};

// 00498be0 for a retreating (slot 1) unit, as the wrappers run it: the search from the unit's hex, away from
// and excluding `awayHex`, then the found branch or the trapped removal.
inline RetreatResolution resolveRetreat(BattleState& state, int unitIdx, int awayHex, const RuleTables& tables) {
    return resolveDefenderSlotOutcome(state, unitIdx, /*slotOutcome=*/1, awayHex, state.units[size_t(unitIdx)].hexId,
                                      tables, kBeginnerNoLog)
        .morale.retreat;
}

// Shared scaffolding for the rules-layer tests (battle_state_test.cpp,
// turn_test.cpp, movement_test.cpp) -- Stage 6 Task 8's own quality-review
// duty: these carried near-duplicate TempDir/writeTextFile/idOnlyTable/
// makeSet-via-resolveRoster copies, plus two DIVERGED `makeUnit` builders
// (battle_state_test.cpp's stat-cluster-focused one, turn_test.cpp's
// unitType/MP-focused one). Both builders survive here under distinct
// names rather than forcing one signature to cover both jobs -- see
// makeUnitWithStats/makeUnit below. Deliberately NOT `shell_test_util.h`
// (that header drags in shell/screen_manager.h, a layering violation for
// these pure rules-layer tests -- matches turn_test.cpp's own original
// citation for why it didn't reuse that header either), and deliberately
// NOT a `.cpp` (every symbol here is `inline`/a class defined in-header,
// same shell_test_util.h convention, so this needs no CMakeLists source
// entry).
class TempDir {
public:
    explicit TempDir(const std::string& label) {
        static std::atomic<int> counter{0};
        path_ = std::filesystem::temp_directory_path() /
                ("cwg2_" + label + "_" + std::to_string(::getpid()) + "_" +
                 std::to_string(counter.fetch_add(1)));
        std::filesystem::remove_all(path_);
        std::filesystem::create_directories(path_);
    }
    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path_, ec);
    }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;
    const std::filesystem::path& path() const { return path_; }
    std::filesystem::path operator/(const std::string& child) const { return path_ / child; }

private:
    std::filesystem::path path_;
};

inline void writeTextFile(const std::filesystem::path& p, const std::string& text) {
    std::ofstream f(p, std::ios::binary);
    f << text;
}

// A "SPREAD" table with only an ID column -- the rules-layer tests' stand-in
// for the weapon/org tables resolveRoster needs but never actually joins
// against.
inline SpreadTable idOnlyTable() {
    SpreadTable t;
    t.header = {"ID"};
    return t;
}

// unitTypes/weapons default to idOnlyTable() (battle_state_test.cpp's
// original makeSet never needed a real UNITTYPE.TXT/WEAPON.TXT); callers
// that DO need resolvable rows (turn_test.cpp/movement_test.cpp's own
// unitTypes; orders_test.cpp's own weapons, Task 8.5) pass their own.
inline ScenarioSet makeSet(const std::vector<UnitRecord>& units,
                           const SpreadTable& unitTypes = idOnlyTable(),
                           const SpreadTable& weapons = idOnlyTable()) {
    ScenarioSet set;
    set.roster = resolveRoster(units, {}, {}, unitTypes, weapons);
    return set;
}

// A raw .UDT row wide enough (35 cols) to carry the stat9/10/11/supply/dugIn
// fields buildBattleState reads directly from UnitRecord::raw (roster.h only
// promotes cols 0-8/12/13/15/19-21 to typed columns). Columns not passed in
// stay "0" -- rawIntAt degrades a short/blank/missing field to 0, the same
// tolerance battle/map_renderer.cpp's identical helper applies for synthetic
// fixtures narrower than the real 35-wide corpus.
inline std::vector<std::string> makeRawStats(int stat9, int stat10, int stat11, int supply,
                                             bool dugIn) {
    std::vector<std::string> raw(35, "0");
    raw[9] = std::to_string(stat9);
    raw[10] = std::to_string(stat10);
    raw[11] = std::to_string(stat11);
    raw[14] = std::to_string(supply);
    raw[25] = dugIn ? "1" : "0";  // .UDT f25 -> +0xd0 (#205)
    raw[34] = "99999";            // .UDT f34 -> +0xe8, no flee target: the shipped rows' usual value
    return raw;
}

// Full-stat-cluster unit builder (battle_state_test.cpp's original
// `makeUnit`, renamed here): every field buildBattleState maps is
// independently parameterized so a test can tell which roster column landed
// in which BattleUnit field. No unitTypeId (battle_state_test.cpp's own
// fixtures never resolved one against a real UNITTYPE.TXT).
inline UnitRecord makeUnitWithStats(int id, int side, int hexId, int arrivalTurn, int men,
                                    int origMen, int stat7 = 10, int stat8 = 20, int stat9 = 30,
                                    int stat10 = 60, int stat11 = 65, int supply = 8,
                                    bool dugIn = false, int movePoints = 18, int formation = 0) {
    UnitRecord u;
    u.id = id;
    u.side = side;
    u.hexId = hexId;
    u.arrivalTurn = arrivalTurn;
    u.movePoints = movePoints;
    u.men = men;
    u.origMen = origMen;
    u.u7 = stat7;
    u.u8 = stat8;
    u.formation = formation;
    u.raw = makeRawStats(stat9, stat10, stat11, supply, dugIn);
    return u;
}

// unitType/MP-focused unit builder (turn_test.cpp's original `makeUnit`):
// parameterized by unitTypeId (turn/movement tests need a resolvable
// UNITTYPE.TXT row to read MP/class columns off), men/origMen fixed at 50
// unless overridden -- most turn/movement fixtures don't care about exact
// strength, just that the unit exists and is alive. No stat-cluster fields
// (these fixtures never read them).
inline UnitRecord makeUnit(int id, int side, int hexId, int arrivalTurn, int unitTypeId,
                           int movePoints = 3, int men = 50, int origMen = 50, int formation = 0) {
    UnitRecord u;
    u.id = id;
    u.side = side;
    u.hexId = hexId;
    u.arrivalTurn = arrivalTurn;
    u.unitTypeId = unitTypeId;
    u.movePoints = movePoints;
    u.men = men;
    u.origMen = origMen;
    u.formation = formation;
    return u;
}

// The synthetic combat fixture (combat_test_util.h's superset tables on a uniform Grass map),
// shared by attack_grind_test.cpp and melee_log_test.cpp; combat_harness_test.cpp's local
// copy moves here at its next touch. Here rather than in combat_test_util.h because it builds
// on makeSet/makeUnit above, and this header already includes that one.
struct CombatFixture {
    SpreadTable unitTypes = makeUnitTypes();
    SpreadTable weapons = makeWeapons();
    mutable ScenarioMap map;  // the live map resolveAttack writes (LiveRuleTables, #61), even from a const fixture
    TileInfoTable tileInfo = makeUniformTileInfo();
    TerrFxTable terrFx = makeUniformTerrFx();
    TransFxTable transFx = makeUniformTransFx();
    explicit CombatFixture(int cols = 6, int rows = 6) : map(makeUniformMap(cols, rows)) {}
};

// One synthetic on-board unit; `id` is the roster id.
struct CombatUnitSpec {
    int id;
    int side;
    int hexId;
    int unitTypeId;
    int weaponId;
    int men;
};

// The roster for `specs` (all on-board, so buildBattleState's units[i] is specs[i]) on
// fx.map.
inline ScenarioSet buildCombatSet(const CombatFixture& fx, const std::vector<CombatUnitSpec>& specs) {
    std::vector<UnitRecord> recs;
    for (const CombatUnitSpec& s : specs)
        recs.push_back(makeUnit(s.id, s.side, s.hexId, 0, s.unitTypeId, 5, s.men, s.men));
    ScenarioSet set = makeSet(recs, fx.unitTypes, fx.weapons);
    for (size_t i = 0; i < specs.size(); ++i) set.roster.units[i].weaponId = specs[i].weaponId;
    set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
    set.map = fx.map;
    return set;
}

// Healthy, supplied units (combat_harness_test.cpp's kHealthy shape): stat7..11 99, supply 8.
// Stats this high clear retreatCheck's threshold, so a unit stands unless a test weakens it.
inline void makeHealthy(BattleState& st) {
    for (BattleUnit& u : st.units) {
        u.stat7 = u.stat8 = u.stat9 = u.stat10 = u.stat11 = 99;
        u.supply = 8;
    }
}

// buildCombatSet's battle with every unit healthy.
inline BattleModel healthyCombatModel(const CombatFixture& fx, const std::vector<CombatUnitSpec>& specs) {
    BattleModel model(buildCombatSet(fx, specs));
    makeHealthy(model.state);
    return model;
}

// The ranged grind: roster id 9, a 500-man gun (weapon 505, Range 5) at hex 0, three hexes
// from roster id 38, 50000 men at hex 3 (it never breaks), both healthy. The gun's leader
// (u6, u7, u8 99) holds its refreshed stat9 up and adds 0.396 to its attack number, so
// 00464e50 (ranged rung 6, > 1.1) passes on every attack.
inline BattleModel rangedGrindModel(const CombatFixture& fx) {
    BattleModel model = healthyCombatModel(fx, {{9, 0, 0, 9001, 505, 500}, {38, 1, 3, 9001, 501, 50000}});
    LeaderState leader;
    leader.u6 = leader.u7 = leader.u8 = 99;
    model.state.leaders.push_back(leader);
    model.state.units[0].leaderIdx = 0;
    return model;
}

// A weapon table with no rows, for RuleTables in tests that never read a weapon column: every
// weaponIntCol read falls back to its default (refreshUnitMorale's "Morale effect" term to 0).
inline const SpreadTable& emptyWeaponTable() {
    static const SpreadTable table;
    return table;
}

// A two-row terrain fixture: hexId 1 (col 0, row 1 of a 3x3 uniform map) is
// "Grass" (TerrFx id 1, TileInfo bit 1) overlaid with an UNAUTHORED "Road"
// bit (TerrFx id 6, TileInfo bit 256) -- no TRANSFX.TXT row for the combined
// mask 257, so terrainEffectSum's/moveCost's own tier-2 fallback decomposes
// it into BOTH ids rather than resolving one direct combo row. HOISTED
// (Stage 10 Task 5 quality fold): movement_test.cpp's own "moveCost sums
// the Move cost across EVERY decomposed bit of a multi-bit hex" fixture and
// orders_test.cpp's own Stage 10 Task 5 DigIn/Rest all-rows-boolean-gate
// fixture built byte-identical map/tileInfo/transFx pieces independently --
// one copy now, matching the project's DRY directive. Only each caller's
// own TerrFx table (`terrFxTsv` -- e.g. Move-focused vs Dig In?/Rest-
// focused column values) genuinely differs, so that stays the one
// caller-supplied piece; pass the caller's own complete TERRFX.TXT text
// (header + the id-1/id-6 rows, built however that caller's own tests need
// them -- see either file's own `kTerrFxHeader` citation).
struct TwoRowTerrain {
    ScenarioMap map;
    TileInfoTable tileInfo;
    TerrFxTable terrFx;
    TransFxTable transFx;
};

inline TwoRowTerrain makeTwoRowTerrain(const std::string& terrFxTsv) {
    TwoRowTerrain fx;
    fx.map = makeUniformMap(3, 3);
    fx.map.hexes[1].list3 = {2, 99999, 99999, 99999};  // hexId 1: Grass base + Road overlay

    const std::string tileInfoTsv =
        "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
        "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n"
        "1\t1\tGrass\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n"
        "2\t256\tRoad\t0\t1\t0\t9999999\t99\t1\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n";
    fx.tileInfo =
        parseTileInfo(reinterpret_cast<const uint8_t*>(tileInfoTsv.data()), tileInfoTsv.size(), "TILEINFO.TXT");
    setHexTerrain(fx.map.hexes[1], 1, fx.tileInfo);  // Lane D: u2 = Grass|Road 257

    fx.terrFx = parseTerrFx(reinterpret_cast<const uint8_t*>(terrFxTsv.data()), terrFxTsv.size(), "TERRFX.TXT");

    const std::string transFxTsv = "TerrFX ID\tIndex\tGraphic id\tLOS Block?\tName\t\tComment\r\n"
                                   "1\t1\t0\t0\tGrass\t\t\r\n"
                                   "256\t6\t2\t0\tRoad\t\t\r\n";
    fx.transFx =
        parseTransFx(reinterpret_cast<const uint8_t*>(transFxTsv.data()), transFxTsv.size(), "TRANSFX.TXT");
    return fx;
}

// A two-org chart for the 0044acf0 tests (#56): org 0 a corps (id 100), org 1 a brigade (id 120)
// under it, scenario level 2 (corps ancestor). `unitIdx` joins the brigade; a partner joining the
// corps is added on the board, or pending at its stored hex. Returns the partner's roster index.
inline int addCommandingHq(BattleState& st, int unitIdx, int hexId, int formation, bool pending = false) {
    OrgState corps, brigade;
    corps.id = 100;
    brigade.id = 120;
    brigade.ancestorIds = {100, 110, kNoneId};
    st.orgs = {corps, brigade};
    st.scenarioLevel = 2;
    BattleUnit& unit = st.units[size_t(unitIdx)];
    unit.orgIdx = 1;
    BattleUnit hq = unit;
    hq.rosterIndex = 1000;
    hq.orgIdx = 0;
    hq.attachedOrgIdx = -1;
    hq.hexId = hexId;
    hq.formation = formation;
    hq.outcomeCode = kOutcomeActive;
    if (pending) {
        hq.arrivalTurn = 5;
        st.pendingReinforcements.push_back(hq);
    } else {
        st.addUnit(hq);
    }
    return hq.rosterIndex;
}

}  // namespace cwg2::rules_test
