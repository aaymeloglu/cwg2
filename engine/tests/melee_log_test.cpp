// Stage 16 T2 (plan part A, Task 2): the measuring instruments for melee resolution --
// the pure 00463840 predicate (meleeDispatchReasonFor), the AttackResult melee
// diagnostics, the per-call stat-decrement record, and the MELEE| / DEC| /
// GRIND-MELEE| / GRIND-DEC| lines with --grind-charge. Every test here is neutral:
// it pins what the port does today, so later tasks' predictions can cite the fields.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <fstream>
#include <string>
#include <tuple>
#include <vector>

#include "battle/battle_model.h"
#include "combat_test_util.h"
#include "gamedata/roster.h"
#include "rules/battle_state.h"
#include "rules/combat.h"
#include "rules/rng.h"
#include "rules_test_util.h"
#include "shell/attack_grind.h"
#include "shell/combat_log.h"

using namespace cwg2;
using namespace cwg2::rules_test;

namespace {

// One UNITTYPE row per class 1..12 (row index = class - 1), so the predicate test can
// iterate every class.
SpreadTable unitTypesWithClasses() {
    SpreadTable t;
    t.header = {"ID", "class", "Stack"};
    for (int c = 1; c <= 12; ++c) t.rows.push_back({std::to_string(9100 + c), std::to_string(c), "1"});
    return t;
}

BattleUnit occupantOfClass(int unitClass) {  // formation 0 and outcome code 0 (the defaults)
    BattleUnit u;
    u.unitTypeIdx = unitClass - 1;
    return u;
}

struct Tables {
    SpreadTable unitTypes = makeUnitTypes();
    SpreadTable weapons = makeWeapons();
    ScenarioMap map = makeUniformMap(6, 6);
    TileInfoTable tileInfo = makeUniformTileInfo();
    TerrFxTable terrFx = makeUniformTerrFx();
    TransFxTable transFx = makeUniformTransFx();
};

struct UnitSpec {
    int id;
    int side;
    int hexId;
    int unitTypeId;
    int weaponId;
    int men;
};

// The roster for `specs`, in order (a test's index is its spec's position).
ScenarioSet buildSet(const Tables& t, const std::vector<UnitSpec>& specs) {
    std::vector<UnitRecord> recs;
    for (const UnitSpec& s : specs) recs.push_back(makeUnit(s.id, s.side, s.hexId, 0, s.unitTypeId, 5, s.men, s.men));
    ScenarioSet set = makeSet(recs, t.unitTypes, t.weapons);
    for (size_t i = 0; i < specs.size(); ++i) set.roster.units[i].weaponId = specs[i].weaponId;
    set.roster = resolveRoster(set.roster.units, {}, {}, t.unitTypes, t.weapons);
    set.map = t.map;
    return set;
}

// Healthy, supplied units: stats 99, supply 8.
void makeHealthy(BattleState& st) {
    for (BattleUnit& u : st.units) {
        u.stat7 = u.stat8 = u.stat9 = u.stat10 = u.stat11 = 99;
        u.supply = 8;
    }
}

BattleState buildState(const Tables& t, const std::vector<UnitSpec>& specs) {
    BattleState st = buildBattleState(buildSet(t, specs));
    makeHealthy(st);
    return st;
}

AttackResult attack(BattleState& st, const Tables& t, int attackerIdx, int targetHexId,
                    const AttackOptions& opts = {}) {
    FixedRng rng(40);
    return resolveAttack(st, attackerIdx, targetHexId, t.unitTypes, t.weapons, t.terrFx, t.transFx, t.tileInfo,
                         t.map, rng, nullptr, opts);
}

// Attacker 1000 (infantry, melee 501) at 202 against defender 2000 (infantry) at 203.
constexpr int kAttackerHex = 202;
constexpr int kDefenderHex = 203;

// The synthetic melee grind: attacker 9 (2000 men) beside defender 38 (50000 men, in line),
// both with a zero-power melee weapon, so each exchange costs one man a side and the
// defender stands for every attack.
struct MeleeGrind {
    Tables t;
    MeleeGrind() { t.weapons.rows[0][2] = t.weapons.rows[0][3] = "0"; }  // 501 Power, HandtoHand
    GrindRunResult run(const GrindRequest& request) const {
        BattleModel model(
            buildSet(t, {{9, 0, kAttackerHex, 9001, 501, 2000}, {38, 1, kDefenderHex, 9001, 501, 50000}}));
        makeHealthy(model.state);
        standInLine(model.state.units[1]);
        return runAttackGrind(std::move(model), t.unitTypes, t.weapons, t.terrFx, t.transFx, t.tileInfo, request);
    }
};

bool startsWith(const std::string& s, const std::string& prefix) { return s.rfind(prefix, 0) == 0; }
bool endsWith(const std::string& s, const std::string& suffix) {
    return s.size() >= suffix.size() && s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

std::vector<std::string> linesWithout(const std::vector<std::string>& lines, const std::string& prefix) {
    std::vector<std::string> out;
    for (const std::string& l : lines)
        if (!startsWith(l, prefix)) out.push_back(l);
    return out;
}

// The lines CombatLog writes for one logAttack(turn, half, "A", "B", result, 70, 55) call.
std::vector<std::string> loggedLines(int turn, int half, const AttackResult& result) {
    TempDir dir("melee_log_test");
    CombatLog log;
    REQUIRE(log.open(dir / "combat.log", "# header"));
    log.logAttack(turn, half, "A", "B", result, 70, 55);
    std::ifstream in(dir / "combat.log");
    std::vector<std::string> lines;
    for (std::string line; std::getline(in, line);) lines.push_back(line);
    return lines;
}

// A surprise-dispatched Charge that captured and moved, with every melee field non-default.
AttackResult handBuiltMeleeResult() {
    AttackResult r;
    r.ok = true;
    r.attackerIdx = 0;
    r.defenderIdx = 1;
    r.dispatch = CombatDispatch::kRearAttack;
    r.meleeReason = MeleeDispatchReason::kSurprise;
    r.meleeReasonOriginal = MeleeDispatchReason::kSurprise;
    r.defenderPreFireOutcome = {2, -1};
    r.attackerSlotOutcome = 1;
    r.exchanges = 1;
    r.captured = true;
    r.attackerHexIdAtStart = 3108;
    r.attackerFinalHexId = 3208;
    r.defenderSupplyCost = 1;
    r.defenderCount = 1;
    r.charged = true;
    r.defenderOutcomeKind = CombatOutcomeKind::kRetreat;
    return r;
}

// The uniform Grass row with O-Defend 0 and H-Defend 8 (every other Stage 8 W3 column as
// attrition_test.cpp's table): a defender-role terrain call is N 0 for org, 4 for health.
TerrFxTable healthOnlyDefendTerrFx() {
    const std::string row =
        "1\tGrass\t1\t0\tGrass\t0\t1\t3\t0\t3\t0\t1\t6\t2\t0\t0\t3\t6\t4\t0\t0\t-8\t-8\t10\t20\t0\t8\tGrass\tGrass\r\n";
    const std::string tsv = kTerrFxHeader + row;
    return parseTerrFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TERRFX.TXT");
}

// (unit, src, kind, stat) of every record, for call-order assertions.
using CallKey = std::tuple<int, DecrementSource, int, int>;
std::vector<CallKey> callKeys(const DecrementLog& log) {
    std::vector<CallKey> keys;
    for (const DecrementRecord& d : log) keys.emplace_back(d.unitIdx, d.source, d.kind, d.stat);
    return keys;
}

// Replays `log` from `before`'s stats: each record starts from the previous record's value
// for that unit and stat, and the last value of each equals the unit's stat in `after`.
void checkChained(const DecrementLog& log, const BattleState& before, const BattleState& after) {
    BattleState replay = before;
    for (const DecrementRecord& d : log) {
        int& stat = d.stat == 8 ? replay.units[size_t(d.unitIdx)].stat8 : replay.units[size_t(d.unitIdx)].stat7;
        CHECK(d.before == stat);
        stat = d.after;
    }
    for (size_t i = 0; i < after.units.size(); ++i) {
        CHECK(replay.units[i].stat7 == after.units[i].stat7);
        CHECK(replay.units[i].stat8 == after.units[i].stat8);
    }
}

}  // namespace

TEST_CASE("meleeDispatchReasonFor: classes 1, 2, 7, 8, 9 and 10 in formation 0 with outcome code 0 are a "
          "surprise; every other class is ordinary",
          "[stage16][dispatch-reason]") {
    const SpreadTable unitTypes = unitTypesWithClasses();
    for (int unitClass = 1; unitClass <= 12; ++unitClass) {
        DYNAMIC_SECTION("class " << unitClass) {
            const bool surprise = unitClass == 1 || unitClass == 2 || (unitClass >= 7 && unitClass <= 10);
            CHECK(meleeDispatchReasonFor(occupantOfClass(unitClass), /*dir=*/2, unitTypes) ==
                  (surprise ? MeleeDispatchReason::kSurprise : MeleeDispatchReason::kOrdinary));
        }
    }
}

TEST_CASE("meleeDispatchReasonFor: formation 1 or a non-zero outcome code is ordinary even for infantry",
          "[stage16][dispatch-reason]") {
    const SpreadTable unitTypes = unitTypesWithClasses();
    BattleUnit u = occupantOfClass(1);
    CHECK(meleeDispatchReasonFor(u, 2, unitTypes) == MeleeDispatchReason::kSurprise);  // control
    u.formation = 1;
    CHECK(meleeDispatchReasonFor(u, 2, unitTypes) == MeleeDispatchReason::kOrdinary);  // 4639b1
    u.formation = 0;
    for (const int code : {1, 2, 5, 37}) {
        u.outcomeCode = code;
        CAPTURE(code);
        CHECK(meleeDispatchReasonFor(u, 2, unitTypes) == MeleeDispatchReason::kOrdinary);  // 4639c1
    }
}

TEST_CASE("meleeDispatchReasonFor: the opposite attacked-from byte gives rear and beats surprise; the "
          "same-side byte and a negative dir do not",
          "[stage16][dispatch-reason]") {
    const SpreadTable unitTypes = unitTypesWithClasses();
    BattleUnit u = occupantOfClass(1);  // surprise-qualifying
    u.attackedFromDir[5] = true;        // opp(2) (4638b2), tested before surprise (46398e)
    CHECK(meleeDispatchReasonFor(u, 2, unitTypes) == MeleeDispatchReason::kRear);
    u.attackedFromDir = {};
    u.attackedFromDir[2] = true;  // the attack's own side
    CHECK(meleeDispatchReasonFor(u, 2, unitTypes) == MeleeDispatchReason::kSurprise);
    u.attackedFromDir.fill(true);
    CHECK(meleeDispatchReasonFor(u, -1, unitTypes) == MeleeDispatchReason::kSurprise);  // not adjacent
}

TEST_CASE("resolveAttack: meleeReasonOriginal is the first occupant's 00463840 value before marking, while "
          "meleeReason keeps today's 0/1",
          "[stage16][dispatch-reason]") {
    const Tables t;
    SECTION("(a) a lone infantry defender in formation 0") {
        BattleState st =
            buildState(t, {{1000, 0, kAttackerHex, 9001, 501, 2000}, {2000, 1, kDefenderHex, 9001, 501, 2000}});
        const AttackResult r = attack(st, t, 0, kDefenderHex);
        REQUIRE(r.ok);
        CHECK(r.dispatch == CombatDispatch::kMelee);
        CHECK(r.meleeReason == MeleeDispatchReason::kOrdinary);
        CHECK(r.meleeReasonOriginal == MeleeDispatchReason::kSurprise);
    }
    SECTION("(b) the cell lists artillery in formation 1 first and infantry in formation 0 second "
            "(the 2FRED1 1411 shape)") {
        BattleState st = buildState(t, {{1000, 0, kAttackerHex, 9001, 501, 2000},
                                        {2001, 1, kDefenderHex, 9007, 501, 2000},
                                        {2000, 1, kDefenderHex, 9001, 501, 2000}});
        standInLine(st.units[1]);
        REQUIRE(st.unitsAt(kDefenderHex) == std::vector<int>{1, 2});
        const AttackResult r = attack(st, t, 0, kDefenderHex);
        REQUIRE(r.ok);
        CHECK(r.meleeReasonOriginal == MeleeDispatchReason::kOrdinary);
        CHECK(r.defenderCount == 2);
        CHECK(r.defenderIdx == 2);  // slot 0 after fixupDefenderSet's sort is the infantry
    }
    SECTION("(c) the opposite byte pre-set on the first occupant") {
        BattleState st =
            buildState(t, {{1000, 0, kAttackerHex, 9001, 501, 2000}, {2000, 1, kDefenderHex, 9001, 501, 2000}});
        st.units[1].attackedFromDir.fill(true);
        const AttackResult r = attack(st, t, 0, kDefenderHex);
        REQUIRE(r.ok);
        CHECK(r.dispatch == CombatDispatch::kRearAttack);
        CHECK(r.meleeReason == MeleeDispatchReason::kRear);
        CHECK(r.meleeReasonOriginal == MeleeDispatchReason::kRear);
    }
    SECTION("(d) a ranged attack keeps the defaults") {
        BattleState st =
            buildState(t, {{1000, 0, kAttackerHex, 9001, 505, 2000}, {2000, 1, kDefenderHex, 9001, 501, 2000}});
        const AttackResult r = attack(st, t, 0, kDefenderHex);
        REQUIRE(r.ok);
        REQUIRE(r.dispatch == CombatDispatch::kRangedMutual);
        CHECK(r.meleeReason == MeleeDispatchReason::kOrdinary);
        CHECK(r.meleeReasonOriginal == MeleeDispatchReason::kOrdinary);
        CHECK(r.exchanges == 0);
        CHECK(r.defenderCount == 1);
    }
}

TEST_CASE("resolveAttack fills the Stage 16 melee result fields with today's values", "[stage16][log]") {
    // A dismounted cavalry attacker (class 5, formation 0: melee worthiness threshold 1.1,
    // 00464e50) at stat9 72 has an attack number in [1.1, 1.2), so the ladder accepts it while
    // the early predictBreakOutcome call (retreat constant 1.2) answers kRetreat against a
    // 50000-man defender: attackerSlotOutcome carries a non-default value.
    const Tables t;
    const auto standingFixture = [&] {
        BattleState st =
            buildState(t, {{1000, 0, kAttackerHex, 9005, 501, 2000}, {2000, 1, kDefenderHex, 9001, 501, 50000}});
        st.units[0].stat9 = 72;
        standInLine(st.units[1]);
        return st;
    };
    SECTION("ordinary melee") {
        BattleState st = standingFixture();
        const BattleState before = st;
        const AttackResult r = attack(st, t, 0, kDefenderHex);
        REQUIRE(r.ok);
        REQUIRE(r.dispatch == CombatDispatch::kMelee);
        REQUIRE(r.defenderOutcomeKind == CombatOutcomeKind::kNone);
        const MoraleOutcome predicted =
            predictBreakOutcome(before, 0, 1, t.unitTypes, t.weapons, t.terrFx, t.transFx, t.tileInfo, t.map, false);
        REQUIRE(predicted == MoraleOutcome::kRetreat);
        CHECK(r.attackerSlotOutcome == static_cast<int>(predicted));
        CHECK(r.exchanges == 2);
        CHECK_FALSE(r.captured);
        CHECK(r.attackerFinalHexId == st.units[0].hexId);
        CHECK(r.attackerFinalHexId == r.attackerHexIdAtStart);
        CHECK(r.defenderSupplyCost == 0);
        CHECK(r.defenderPreFireOutcome == std::array<int, 2>{-1, -1});
        CHECK(r.defenderCount == 1);
        CHECK_FALSE(r.charged);
    }
    SECTION("a Charge the defender stands against skips exchange 2 (chargeStandFastSkip)") {
        BattleState st = standingFixture();
        AttackOptions opts;
        opts.charge = true;
        const AttackResult r = attack(st, t, 0, kDefenderHex, opts);
        REQUIRE(r.ok);
        REQUIRE(r.defenderOutcomeKind == CombatOutcomeKind::kNone);
        CHECK(r.charged);
        CHECK(r.exchanges == 1);
    }
}

TEST_CASE("The decrement helpers append one record per call, an N = 0 call included", "[stage16][log]") {
    Tables t;
    t.terrFx = healthOnlyDefendTerrFx();
    BattleState st =
        buildState(t, {{2000, 1, kDefenderHex, 9001, 501, 2000}, {1000, 0, kAttackerHex, 9001, 501, 2000}});
    SECTION("terrain, kind 3: org N 0 unchanged, health N 4 (8 x 0.5)") {
        FixedRng hit(0);
        DecrementLog log;
        applyTerrainStatDamage(st, 0, TerrainDamageClass::kDefend, t.unitTypes, t.map, t.tileInfo, t.terrFx,
                               t.transFx, 0, 0, hit, &log);
        CHECK(log == DecrementLog{{0, DecrementSource::kTerrain, 3, 7, 0, 65, 99, 99},
                                  {0, DecrementSource::kTerrain, 3, 8, 4, 65, 99, 95}});
    }
    SECTION("hot-lead, severity 0: two N 0 records, health then org") {
        FixedRng hit(0);
        DecrementLog log;
        applyHotLeadStatDamage(st, 0, TerrainDamageClass::kDefend, 0.0, 0, 0, hit, &log);
        CHECK(log == DecrementLog{{0, DecrementSource::kHotLead, 3, 8, 0, 65, 99, 99},
                                  {0, DecrementSource::kHotLead, 3, 7, 0, 65, 99, 99}});
    }
    SECTION("the found branch through resolveMoraleOutcome: stat 8 then stat 7, kind 5") {
        st.units[0].stat9 = 1;  // the stat9 < 2 escape: a rout, which takes the found branch
        FixedRng hit(0);
        DecrementLog log;
        const MoraleOutcomeResult out = resolveMoraleOutcome(st, 0, 1, kAttackerHex, t.unitTypes, t.weapons,
                                                             t.terrFx, t.transFx, t.tileInfo, t.map,
                                                             RetreatRollInputs{0, 0, hit, &log});
        REQUIRE(out.kind == CombatOutcomeKind::kRout);
        REQUIRE(out.retreatHexId >= 0);
        CHECK(log == DecrementLog{{0, DecrementSource::kFoundBranch, 5, 8, 4, 65, 99, 95},
                                  {0, DecrementSource::kFoundBranch, 5, 7, 0, 65, 99, 99}});
    }
    SECTION("a null log records nothing and changes nothing else") {
        BattleState logged = st;
        StdRng a(7), b(7);
        DecrementLog log;
        applyTerrainStatDamage(logged, 0, TerrainDamageClass::kDefend, t.unitTypes, t.map, t.tileInfo, t.terrFx,
                               t.transFx, 0, 0, a, &log);
        applyTerrainStatDamage(st, 0, TerrainDamageClass::kDefend, t.unitTypes, t.map, t.tileInfo, t.terrFx,
                               t.transFx, 0, 0, b, nullptr);
        CHECK(log.size() == 2);
        CHECK(st.units[0].stat7 == logged.units[0].stat7);
        CHECK(st.units[0].stat8 == logged.units[0].stat8);
        CHECK(a.roll(0, 99) == b.roll(0, 99));
    }
}

TEST_CASE("resolveAttack's decrementLog lists every stat-decrement call in call order, for every dispatch",
          "[stage16][log]") {
    const Tables t;
    const DecrementSource terrain = DecrementSource::kTerrain, hotLead = DecrementSource::kHotLead;
    SECTION("melee, one standing defender: 16 calls in today's order") {
        BattleState st =
            buildState(t, {{1000, 0, kAttackerHex, 9001, 501, 2000}, {2000, 1, kDefenderHex, 9001, 501, 50000}});
        st.units[0].formation = 1;
        standInLine(st.units[1]);
        const BattleState before = st;
        const AttackResult r = attack(st, t, 0, kDefenderHex);
        REQUIRE(r.ok);
        REQUIRE(r.dispatch == CombatDispatch::kMelee);
        REQUIRE(r.defenderOutcomeKind == CombatOutcomeKind::kNone);
        REQUIRE(r.exchanges == 2);
        CHECK(callKeys(r.decrementLog) == std::vector<CallKey>{
                                              {1, terrain, 3, 7}, {1, terrain, 3, 8},  // defender, forward shot
                                              {1, hotLead, 3, 8}, {1, hotLead, 3, 7},
                                              {0, hotLead, 4, 8}, {0, hotLead, 4, 7},  // attacker, return shot
                                              {0, terrain, 4, 7}, {0, terrain, 4, 8},  // attacker terrain
                                              {1, terrain, 3, 7}, {1, terrain, 3, 8},  // exchange-2 re-rolls
                                              {1, hotLead, 3, 8}, {1, hotLead, 3, 7},
                                              {0, terrain, 4, 7}, {0, terrain, 4, 8},
                                              {0, hotLead, 4, 8}, {0, hotLead, 4, 7}});
        checkChained(r.decrementLog, before, st);
    }
    SECTION("kRangedMutual: the defender's pair twice, then the attacker's terrain pair") {
        BattleState st =
            buildState(t, {{1000, 0, kAttackerHex, 9001, 505, 500}, {2000, 1, kDefenderHex, 9001, 501, 50000}});
        const BattleState before = st;
        const AttackResult r = attack(st, t, 0, kDefenderHex);
        REQUIRE(r.ok);
        REQUIRE(r.dispatch == CombatDispatch::kRangedMutual);
        REQUIRE(r.defenderOutcomeKind == CombatOutcomeKind::kNone);
        CHECK(callKeys(r.decrementLog) == std::vector<CallKey>{{1, terrain, 3, 7}, {1, terrain, 3, 8},
                                                               {1, hotLead, 3, 8}, {1, hotLead, 3, 7},
                                                               {0, terrain, 4, 7}, {0, terrain, 4, 8}});
        checkChained(r.decrementLog, before, st);
    }
    SECTION("a melee attacker that reforms first: the formation-fatigue pair leads") {
        Tables reform;
        reform.unitTypes = formChangeUnitTypes();  // "Form Change" 1: the attack-time reform applies
        BattleState st = buildState(
            reform, {{1000, 0, kAttackerHex, 9001, 501, 2000}, {2000, 1, kDefenderHex, 9001, 501, 50000}});
        standInLine(st.units[1]);
        st.units[0].mp = 5;  // affords the Form cost (3)
        REQUIRE(st.units[0].formation == 0);
        const BattleState before = st;
        const AttackResult r = attack(st, reform, 0, kDefenderHex);
        REQUIRE(r.ok);
        REQUIRE(st.units[0].formation == 1);
        REQUIRE(r.decrementLog.size() >= 2);
        CHECK(callKeys({r.decrementLog[0], r.decrementLog[1]}) ==
              std::vector<CallKey>{{0, DecrementSource::kFormFatigue, 2, 7}, {0, DecrementSource::kFormFatigue, 2, 8}});
        checkChained(r.decrementLog, before, st);
    }
}


TEST_CASE("CombatLog writes one MELEE line right after a melee ATK line, field for field", "[stage16][log]") {
    const std::vector<std::string> lines = loggedLines(3, 1, handBuiltMeleeResult());
    REQUIRE(lines.size() == 4);
    CHECK(lines[0] == "# header");
    CHECK(startsWith(lines[1], "ATK|t3h1|"));
    CHECK(lines[2] == "MELEE|t3h1|reason=2|reasonOriginal=2|preFire=d0:2,d1:-|ao=1|exch=1|captured=1|"
                      "attHex=3108->3208|defSupply=1|n=1|charge=1");
    CHECK(startsWith(lines[3], "BRK|t3h1|side=def|"));
}

TEST_CASE("CombatLog's ATK line keeps its Stage 15 text, and short or ranged attacks get no MELEE line",
          "[stage16][log]") {
    AttackResult r;
    r.ok = true;
    r.attackerIdx = 0;
    r.defenderIdx = 1;
    r.dispatch = CombatDispatch::kRangedMutual;
    r.attackerCasualties = 4;
    r.defenderCasualties = 17;
    r.attackerFirePowerDelta = -1;
    r.defenderFirePowerDelta = 0;
    r.attackerMoraleChange = 3;
    r.defenderMoraleChange = -2;
    r.supplyCost = 1;
    r.defenderLeaderReplaced = true;
    r.defenderOutcomeKind = CombatOutcomeKind::kRetreat;
    for (const CombatDispatch dispatch : {CombatDispatch::kRangedMutual, CombatDispatch::kShortNoReturn}) {
        r.dispatch = dispatch;
        const std::vector<std::string> lines = loggedLines(2, 0, r);
        REQUIRE(lines.size() == 3);
        if (dispatch == CombatDispatch::kRangedMutual)
            CHECK(lines[1] == "ATK|t2h0|att=0(A) def=1(B)|kind=rangedMutual|cas=att:4/def:17|fp=att:-1/def:0|"
                              "morale=att:+3/def:-2|supply=1|leaders=att:0/def:1|out=att:none/def:retreat|"
                              "stat9=att:70/def:55");
        CHECK(startsWith(lines[2], "BRK|"));
    }
}

TEST_CASE("runAttackGrind prints one GRIND-MELEE line after each melee GRIND line and none for a ranged grind",
          "[stage16][log]") {
    const MeleeGrind melee;
    const GrindRunResult r = melee.run(GrindRequest{.defenderRosterId = 38, .attackerRosterId = 9, .attacks = 3});
    REQUIRE(r.ok);
    const std::vector<std::string> lines = linesWithout(r.lines, "GRIND-DEC|");
    REQUIRE(lines.size() == 8);
    CHECK_FALSE(endsWith(lines[0], " charge=1"));
    // The GRIND| text before T2 (captured from runAttackGrind at the T2 base).
    CHECK(lines[1] == "GRIND|i=1|def=38() men=49999/50000 stat7=89 stat8=99 stat9=86 outcome=none|att=9() "
                      "men=1999/2000 stat7=99 stat8=94 stat9=87 outcome=none|cas=att:1/def:1|attackNumber=1.32 "
                      "vs retreat=1.15 rout=0.85|morale=att:0/def:0");
    for (int k = 1; k <= 3; ++k) {
        CAPTURE(k);
        const std::string i = "|i=" + std::to_string(k) + "|";
        CHECK(startsWith(lines[size_t(2 * k - 1)], "GRIND" + i));
        CHECK(startsWith(lines[size_t(2 * k)], "GRIND-MELEE" + i + "reason=0|reasonOriginal=0|"));
        CHECK(endsWith(lines[size_t(2 * k)], "|charge=0"));
    }
    CHECK(startsWith(lines[7], "GRIND-SUMMARY|"));

    // The ranged grind (attack_grind_test.cpp's first case): a 500-man gun three hexes off.
    Tables t;
    BattleModel ranged(buildSet(t, {{9, 0, 200, 9001, 505, 500}, {38, 1, 203, 9001, 501, 50000}}));
    makeHealthy(ranged.state);
    LeaderState leader;
    leader.u6 = leader.u7 = leader.u8 = 99;
    ranged.state.leaders.push_back(leader);
    ranged.state.units[0].leaderIdx = 0;
    const GrindRunResult rr = runAttackGrind(std::move(ranged), t.unitTypes, t.weapons, t.terrFx, t.transFx,
                                             t.tileInfo, GrindRequest{.defenderRosterId = 38, .attackerRosterId = 9,
                                                                      .attacks = 3});
    REQUIRE(rr.ok);
    CHECK_FALSE(endsWith(rr.lines[0], " charge=1"));
    CHECK(std::count_if(rr.lines.begin(), rr.lines.end(),
                        [](const std::string& l) { return startsWith(l, "GRIND|"); }) == 3);
    CHECK(std::none_of(rr.lines.begin(), rr.lines.end(),
                       [](const std::string& l) { return startsWith(l, "GRIND-MELEE|"); }));
}

// (The name cannot start with "--": ctest passes it to Catch2 as an argument.)
TEST_CASE("GrindRequest::charge (--grind-charge) reaches resolveAttack as a Charge", "[stage16][log]") {
    const MeleeGrind melee;
    for (const bool charge : {true, false}) {
        CAPTURE(charge);
        const GrindRunResult r = melee.run(
            GrindRequest{.defenderRosterId = 38, .attackerRosterId = 9, .attacks = 2, .seed = 1, .charge = charge});
        REQUIRE(r.ok);
        CHECK(endsWith(r.lines[0], " charge=1") == charge);
        int meleeLines = 0;
        for (const std::string& l : r.lines) {
            if (!startsWith(l, "GRIND-MELEE|")) continue;
            ++meleeLines;
            CHECK(endsWith(l, charge ? "|charge=1" : "|charge=0"));
            CHECK(l.find(charge ? "|exch=1|" : "|exch=2|") != std::string::npos);  // the defender stands
        }
        CHECK(meleeLines == 2);
    }
}

TEST_CASE("CombatLog and the grind print DEC| and GRIND-DEC| lines field for field, after MELEE| and before BRK|",
          "[stage16][log]") {
    AttackResult r = handBuiltMeleeResult();
    r.decrementLog = {{1, DecrementSource::kTerrain, 3, 8, 4, 65, 62, 58},
                      {0, DecrementSource::kFormFatigue, 2, 7, 0, 65, 40, 40}};
    const std::vector<std::string> lines = loggedLines(3, 1, r);
    REQUIRE(lines.size() == 6);
    CHECK(startsWith(lines[2], "MELEE|t3h1|"));
    CHECK(lines[3] == "DEC|t3h1|unit=1|src=terrain|kind=3|stat=8|n=4|p=65|62->58");
    CHECK(lines[4] == "DEC|t3h1|unit=0|src=form|kind=2|stat=7|n=0|p=65|40->40");
    CHECK(startsWith(lines[5], "BRK|t3h1|"));

    // The grind: today's 16 calls per attack on one standing defender (the call-order test
    // above), each GRIND-DEC| line between its GRIND-MELEE| line and the next GRIND| line.
    const GrindRunResult g =
        MeleeGrind().run(GrindRequest{.defenderRosterId = 38, .attackerRosterId = 9, .attacks = 2});
    REQUIRE(g.ok);
    REQUIRE(g.lines.size() == 1 + 2 * (2 + 16) + 1);
    for (int k = 1; k <= 2; ++k) {
        CAPTURE(k);
        const size_t first = 1 + size_t(k - 1) * 18;
        const std::string i = "|i=" + std::to_string(k) + "|";
        CHECK(startsWith(g.lines[first], "GRIND" + i));
        CHECK(startsWith(g.lines[first + 1], "GRIND-MELEE" + i));
        for (size_t j = first + 2; j < first + 18; ++j) CHECK(startsWith(g.lines[j], "GRIND-DEC" + i));
    }
    CHECK(startsWith(g.lines[3], "GRIND-DEC|i=1|unit=1|src=terrain|kind=3|stat=7|"));
}
