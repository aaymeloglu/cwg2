// Stage 16 T2 (plan part A, Task 2): the measuring instruments for melee resolution --
// the pure 00463840 predicate (meleeDispatchReasonFor), the AttackResult melee
// diagnostics, the per-call stat-decrement record, and the MELEE| / DEC| /
// GRIND-MELEE| / GRIND-DEC| lines with --grind-charge. Every test here is neutral:
// it pins what the port does today, so later tasks' predictions can cite the fields.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <string>
#include <tuple>
#include <vector>

#include "battle/battle_model.h"
#include "combat_test_util.h"
#include "gamedata/roster.h"
#include "rules/battle_state.h"
#include "rules/combat.h"
#include "rules/melee_resolution.h"
#include "rules/retreat.h"
#include "rules/rng.h"
#include "rules/stat_roller.h"
#include "rules_test_util.h"
#include "shell/attack_grind.h"
#include "shell/combat_log.h"
#include "shell_test_util.h"

using namespace cwg2;
using namespace cwg2::rules_test;
using cwg2::test::linesWithPrefix;
using cwg2::test::readLines;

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

BattleState buildState(const CombatFixture& fx, const std::vector<CombatUnitSpec>& specs) {
    return healthyCombatModel(fx, specs).state;
}

AttackResult attack(BattleState& st, const CombatFixture& t, int attackerIdx, int targetHexId,
                    const AttackOptions& opts = {}) {
    FixedRng rng(40);
    return resolveAttack(st, attackerIdx, targetHexId, {t.unitTypes, t.weapons, t.map, t.tileInfo, t.terrFx, t.transFx},
                         rng, nullptr, opts);
}

// Attacker 1000 (infantry, melee 501) at 202 against defender 2000 (infantry) at 203.
constexpr int kAttackerHex = 202;
constexpr int kDefenderHex = 203;

// The synthetic melee grind: attacker 9 (2000 men) beside defender 38 (50000 men, in line),
// both with a zero-power melee weapon, so each exchange costs one man a side and the
// defender stands for every attack.
struct MeleeGrind {
    CombatFixture t;
    MeleeGrind() { t.weapons = weaponsWithZeroMeleePower(); }
    GrindRunResult run(const GrindRequest& request) const {
        BattleModel model =
            healthyCombatModel(t, {{9, 0, kAttackerHex, 9001, 501, 2000}, {38, 1, kDefenderHex, 9001, 501, 50000}});
        standInLine(model.state.units[1]);
        return runAttackGrind(std::move(model), t.unitTypes, t.weapons, t.terrFx, t.transFx, t.tileInfo, request);
    }
};

// The stat-decrement calls of one ordinary melee exchange on one standing defender (the call-order
// test below): the attacker's hot-lead pair (the defenders' volley), the defender's terrain pair, the
// defender's hot-lead pair (the attacker's volley), the attacker's terrain pair.
constexpr size_t kCallsPerMeleeAttack = 8;

// The lines CombatLog writes for one logAttack(turn, half, "A", "B", "C", result, 70, 55) call.
std::vector<std::string> loggedLines(int turn, int half, const AttackResult& result) {
    TempDir dir("melee_log_test");
    CombatLog log;
    REQUIRE(log.open(dir / "combat.log", "# header"));
    log.logAttack(turn, half, "A", "B", "C", result, 70, 55);
    return readLines(dir / "combat.log");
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
// for that unit and stat, and the last value of each equals the unit's stat in `after`. A kind-6
// rout roll follows 00463df0's stat7 <- 1 store (T6), which the replay applies first.
void checkChained(const DecrementLog& log, const BattleState& before, const BattleState& after) {
    BattleState replay = before;
    for (const DecrementRecord& d : log) {
        if (d.source == DecrementSource::kRoutHealth) replay.units[size_t(d.unitIdx)].stat7 = 1;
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

TEST_CASE("resolveAttack: meleeReason and meleeReasonOriginal are the first occupant's 00463840 value before "
          "marking (they agree from T4 on)",
          "[stage16][dispatch-reason]") {
    const CombatFixture t;
    SECTION("(a) a lone infantry defender in formation 0") {
        BattleState st =
            buildState(t, {{1000, 0, kAttackerHex, 9001, 501, 2000}, {2000, 1, kDefenderHex, 9001, 501, 2000}});
        const AttackResult r = attack(st, t, 0, kDefenderHex);
        REQUIRE(r.ok);
        CHECK(r.dispatch == CombatDispatch::kRearAttack);  // 0048c510 (48ac97)
        CHECK(r.meleeReason == MeleeDispatchReason::kSurprise);
        CHECK(r.meleeReasonOriginal == MeleeDispatchReason::kSurprise);
        CHECK_FALSE(r.rearAttack);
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
        CHECK(r.dispatch == CombatDispatch::kMelee);
        CHECK(r.meleeReason == MeleeDispatchReason::kOrdinary);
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

TEST_CASE("resolveAttack fills the Stage 16 melee result fields", "[stage16][log]") {
    // A dismounted cavalry attacker (class 5, formation 0: melee worthiness threshold 1.1, 00464e50) at
    // stat9 72 has an attack number in [1.1, 1.2), so the ladder accepts it while the ratchet (00464760,
    // retreat constant 1.2, after the defenders' volley) breaks it against a 50000-man defender: the attacker
    // slot is non-zero, so the attacker relocates (00498990) instead of capturing.
    const CombatFixture t;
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
        CHECK(r.attackerSlotOutcome != 0);
        CHECK(r.attackerOutcomeKind == (r.attackerSlotOutcome == 1 ? CombatOutcomeKind::kRetreat
                                                                    : CombatOutcomeKind::kRout));
        CHECK(r.exchanges == 1);
        CHECK_FALSE(r.captured);
        CHECK(r.attackerFinalHexId == st.units[0].hexId);
        CHECK(r.attackerFinalHexId == r.attackerHexIdAtStart);  // 00498990 step 1: a lone attacker stays
        CHECK(r.defenderSupplyCost == 1);  // T5: the defender's -1 (48afd9)
        // 00464330 for the one defender slot (a 50000-man fresh defender stands), -1 for the empty one.
        CHECK(r.defenderPreFireOutcome[0] ==
              static_cast<int>(predictDefenderPreFire(before, 1, 0, {t.unitTypes, t.weapons, t.map, t.tileInfo,
                                                                     t.terrFx, t.transFx},
                                                      kBeginner, false, false)));
        CHECK(r.defenderPreFireOutcome[1] == -1);
        CHECK(r.defenderCount == 1);
        CHECK_FALSE(r.charged);
    }
    SECTION("a Charge the defender stands against: one exchange here, since the broken attacker relocates") {
        BattleState st = standingFixture();
        AttackOptions opts;
        opts.eligibility.charge = ChargeIntent::kAccepted;
        const AttackResult r = attack(st, t, 0, kDefenderHex, opts);
        REQUIRE(r.ok);
        REQUIRE(r.defenderOutcomeKind == CombatOutcomeKind::kNone);
        CHECK(r.charged);
        CHECK(r.exchanges == 1);
    }
}

TEST_CASE("The decrement helpers append one record per call, an N = 0 call included", "[stage16][log]") {
    CombatFixture t;
    t.terrFx = healthOnlyDefendTerrFx();
    BattleState st =
        buildState(t, {{2000, 1, kDefenderHex, 9001, 501, 2000}, {1000, 0, kAttackerHex, 9001, 501, 2000}});
    SECTION("terrain, kind 3: health N 4 (8 x 0.5) first, then org N 0 unchanged") {
        DecrementLog log;
        applyTerrainStatDamage(st, 0, TerrainDamageClass::kDefend, t.unitTypes, t.map, t.tileInfo, t.terrFx,
                               t.transFx, StatRollInputs{0, 0, &log});
        CHECK(log == DecrementLog{{0, DecrementSource::kTerrain, 3, 8, 4, 65, 99, 95},
                                  {0, DecrementSource::kTerrain, 3, 7, 0, 65, 99, 99}});
    }
    SECTION("hot-lead, severity 0: two N 0 records, health then org") {
        DecrementLog log;
        applyHotLeadStatDamage(st, 0, TerrainDamageClass::kDefend, 0.0, StatRollInputs{0, 0, &log});
        CHECK(log == DecrementLog{{0, DecrementSource::kHotLead, 3, 8, 0, 65, 99, 99},
                                  {0, DecrementSource::kHotLead, 3, 7, 0, 65, 99, 99}});
    }
    SECTION("the found branch through resolveMoraleOutcome: stat 8 then stat 7, kind 5") {
        st.units[0].stat9 = 1;  // the stat9 < 2 escape: a rout, which takes the found branch
        DecrementLog log;
        FixedRng rng(50);
        const MoraleOutcomeResult out =
            resolveMoraleOutcome(st, 0, 1, kAttackerHex, {t.unitTypes, t.weapons, t.map, t.tileInfo, t.terrFx, t.transFx},
                                 StatRollInputs{0, 0, &log}, rng);
        REQUIRE(out.kind == CombatOutcomeKind::kRout);
        REQUIRE(out.retreatHexId >= 0);
        CHECK(log == DecrementLog{{0, DecrementSource::kFoundBranch, 5, 8, 4, 65, 99, 95},
                                  {0, DecrementSource::kFoundBranch, 5, 7, 0, 65, 99, 99}});
    }
    SECTION("a null log records nothing and changes nothing else") {
        BattleState logged = st;
        DecrementLog log;
        applyTerrainStatDamage(logged, 0, TerrainDamageClass::kDefend, t.unitTypes, t.map, t.tileInfo, t.terrFx,
                               t.transFx, StatRollInputs{0, 0, &log});
        applyTerrainStatDamage(st, 0, TerrainDamageClass::kDefend, t.unitTypes, t.map, t.tileInfo, t.terrFx,
                               t.transFx, kBeginnerNoLog);
        CHECK(log.size() == 2);
        CHECK(st.units[0].stat7 == logged.units[0].stat7);
        CHECK(st.units[0].stat8 == logged.units[0].stat8);
    }
}

TEST_CASE("resolveAttack's decrementLog lists every stat-decrement call in call order, for every dispatch",
          "[stage16][log]") {
    const CombatFixture t;
    const DecrementSource terrain = DecrementSource::kTerrain, hotLead = DecrementSource::kHotLead;
    SECTION("melee, one standing defender: kCallsPerMeleeAttack calls in 0048aba0's order") {
        BattleState st =
            buildState(t, {{1000, 0, kAttackerHex, 9001, 501, 2000}, {2000, 1, kDefenderHex, 9001, 501, 50000}});
        st.units[0].formation = 1;
        standInLine(st.units[1]);
        const BattleState before = st;
        const AttackResult r = attack(st, t, 0, kDefenderHex);
        REQUIRE(r.ok);
        REQUIRE(r.dispatch == CombatDispatch::kMelee);
        REQUIRE(r.defenderOutcomeKind == CombatOutcomeKind::kNone);
        REQUIRE(r.exchanges == 1);
        CHECK(callKeys(r.decrementLog) == std::vector<CallKey>{
                                              {0, hotLead, 4, 8}, {0, hotLead, 4, 7},  // the defenders' volley
                                              {1, terrain, 3, 8}, {1, terrain, 3, 7},  // defender terrain
                                              {1, hotLead, 3, 8}, {1, hotLead, 3, 7},  // the attacker's volley
                                              {0, terrain, 4, 8}, {0, terrain, 4, 7}});  // attacker terrain
        REQUIRE(r.decrementLog.size() == kCallsPerMeleeAttack);
        checkChained(r.decrementLog, before, st);
    }
    SECTION("melee, the defender routs: 00463df0's kind-6 roll, then the found-branch pair, follow exchange 1's "
            "pairs") {
        BattleState st =
            buildState(t, {{1000, 0, kAttackerHex, 9001, 501, 2000}, {2000, 1, kDefenderHex, 9001, 501, 2000}});
        st.units[0].formation = 1;
        standInLine(st.units[1]);
        BattleUnit& weak = st.units[1];
        weak.stat7 = weak.stat8 = weak.stat10 = weak.stat11 = 30;
        const BattleState before = st;
        const AttackResult r = attack(st, t, 0, kDefenderHex);
        REQUIRE(r.ok);
        REQUIRE(r.defenderRetreated);
        REQUIRE(r.decrementLog.size() >= 11);
        CHECK(callKeys({r.decrementLog.begin(), r.decrementLog.begin() + 11}) ==
              std::vector<CallKey>{{0, hotLead, 4, 8}, {0, hotLead, 4, 7}, {1, terrain, 3, 8}, {1, terrain, 3, 7},
                                   {1, hotLead, 3, 8}, {1, hotLead, 3, 7}, {0, terrain, 4, 8}, {0, terrain, 4, 7},
                                   {1, DecrementSource::kRoutHealth, 6, 8},
                                   {1, DecrementSource::kFoundBranch, 5, 8}, {1, DecrementSource::kFoundBranch, 5, 7}});
        CHECK(st.units[1].stat7 == 1);  // 00463df0's store, then the found branch's floor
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
        CHECK(callKeys(r.decrementLog) == std::vector<CallKey>{{1, terrain, 3, 8}, {1, terrain, 3, 7},
                                                               {1, hotLead, 3, 8}, {1, hotLead, 3, 7},
                                                               {0, terrain, 4, 8}, {0, terrain, 4, 7}});
        checkChained(r.decrementLog, before, st);
    }
    SECTION("a melee attacker that reforms first: the formation-fatigue pair leads") {
        CombatFixture reform;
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
              std::vector<CallKey>{{0, DecrementSource::kFormFatigue, 2, 8}, {0, DecrementSource::kFormFatigue, 2, 7}});
        checkChained(r.decrementLog, before, st);
    }
}

TEST_CASE("CombatLog writes one MELEE line right after a melee ATK line, field for field", "[stage16][log]") {
    const std::vector<std::string> lines = loggedLines(3, 1, handBuiltMeleeResult());
    REQUIRE(lines.size() == 4);
    CHECK(lines[0] == "# header");
    CHECK(lines[1].starts_with("ATK|t3h1|"));
    CHECK(lines[2] == "MELEE|t3h1|reason=2|reasonOriginal=2|preFire=d0:2,d1:-|ao=1|exch=1|captured=1|"
                      "attHex=3108->3208|defSupply=1|n=1|charge=1");
    CHECK(lines[3].starts_with("BRK|t3h1|side=def|"));
}

TEST_CASE("CombatLog's ATK line keeps its Stage 15 text, and short or ranged attacks get no MELEE line but "
          "their DEC lines",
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
    r.attackerLeadersKilled = 1;
    r.defenderLeadersKilled = 2;
    r.defenderOutcomeKind = CombatOutcomeKind::kRetreat;
    r.decrementLog = {{1, DecrementSource::kTerrain, 3, 7, 2, 65, 85, 84}};
    for (const CombatDispatch dispatch : {CombatDispatch::kRangedMutual, CombatDispatch::kShortNoReturn}) {
        r.dispatch = dispatch;
        const std::vector<std::string> lines = loggedLines(2, 0, r);
        REQUIRE(lines.size() == 4);
        if (dispatch == CombatDispatch::kRangedMutual)
            CHECK(lines[1] == "ATK|t2h0|att=0(A) def=1(B)|kind=rangedMutual|cas=att:4/def:17|fp=att:-1/def:0|"
                              "morale=att:+3/def:-2|supply=1|leaders=att:1/def:2|out=att:none/def:retreat|"
                              "stat9=att:70/def:55");
        CHECK(lines[2] == "DEC|t2h0|unit=1|src=terrain|kind=3|stat=7|n=2|p=65|85->84");
        CHECK(lines[3].starts_with("BRK|"));
    }
}

TEST_CASE("CombatLog writes A1's own BRK line, after A0's and before the defender's, from its 00498990 entry "
          "(#11)",
          "[a1shell][log]") {
    AttackResult r;
    r.ok = true;
    r.attackerIdx = 0;
    r.defenderIdx = 1;
    r.dispatch = CombatDispatch::kRangedMutual;
    r.attackerOutcomeKind = CombatOutcomeKind::kRetreat;
    r.attackerRetreatHexId = 101;
    r.defenderOutcomeKind = CombatOutcomeKind::kRetreat;
    r.defenderRetreatHexId = 104;
    r.attackerBreaks = {{0, CombatOutcomeKind::kRetreat, 101}, {2, CombatOutcomeKind::kRout, 103, false, true}};
    // Without A1 the extra entry is nobody's: A0's line stays the only attacker line.
    std::vector<std::string> lines = loggedLines(4, 1, r);
    REQUIRE(lines.size() == 4);
    CHECK(lines[2] == "BRK|t4h1|side=att|unit=0(A)|outcome=retreat|toHex=101");
    CHECK(lines[3] == "BRK|t4h1|side=def|unit=1(B)|outcome=retreat|toHex=104");
    r.secondAttackerIdx = 2;
    lines = loggedLines(4, 1, r);
    REQUIRE(lines.size() == 5);
    CHECK(lines[2] == "BRK|t4h1|side=att|unit=0(A)|outcome=retreat|toHex=101");
    CHECK(lines[3] == "BRK|t4h1|side=att|unit=2(C)|outcome=rout|toHex=103");
    CHECK(lines[4] == "BRK|t4h1|side=def|unit=1(B)|outcome=retreat|toHex=104");
    // The battery held: A1's line alone.
    r.attackerOutcomeKind = CombatOutcomeKind::kNone;
    r.attackerBreaks.erase(r.attackerBreaks.begin());
    lines = loggedLines(4, 1, r);
    REQUIRE(lines.size() == 4);
    CHECK(lines[2] == "BRK|t4h1|side=att|unit=2(C)|outcome=rout|toHex=103");
    // The duel destroyed A1: no 00498990 entry, its own kind (secondAttackerOutcomeKind).
    r.attackerBreaks.clear();
    r.secondAttackerOutcomeKind = CombatOutcomeKind::kSurrenderDestroy;
    lines = loggedLines(4, 1, r);
    REQUIRE(lines.size() == 4);
    CHECK(lines[2] == "BRK|t4h1|side=att|unit=2(C)|outcome=destroy|toHex=-1");
}

TEST_CASE("CombatLog writes A0's BRK line from its 00498990 entry: 0048dee0's seeded-2 attacker's flight shows "
          "while attackerOutcomeKind stays none (48e549, #11)",
          "[a1shell][log]") {
    AttackResult r;
    r.ok = true;
    r.attackerIdx = 0;
    r.defenderIdx = 1;
    r.dispatch = CombatDispatch::kShortNoReturn;
    r.attackerBreaks = {{0, CombatOutcomeKind::kRout, 101, false, true}};
    std::vector<std::string> lines = loggedLines(4, 1, r);
    REQUIRE(lines.size() == 3);
    CHECK(lines[1].find("|out=att:none/") != std::string::npos);
    CHECK(lines[2] == "BRK|t4h1|side=att|unit=0(A)|outcome=rout|toHex=101");
    // Casualties zeroed it: its kind, with no hex.
    r.attackerBreaks.clear();
    r.attackerOutcomeKind = CombatOutcomeKind::kSurrenderDestroy;
    lines = loggedLines(4, 1, r);
    REQUIRE(lines.size() == 3);
    CHECK(lines[2] == "BRK|t4h1|side=att|unit=0(A)|outcome=destroy|toHex=-1");
}

TEST_CASE("runAttackGrind prints one GRIND-MELEE line after each melee GRIND line and none for a ranged grind",
          "[stage16][log]") {
    const GrindRunResult r =
        MeleeGrind().run(GrindRequest{.defenderRosterId = 38, .attackerRosterId = 9, .attacks = 3});
    REQUIRE(r.ok);
    CHECK_FALSE(r.lines[0].ends_with(" charge=1"));
    const std::vector<std::string> grind = linesWithPrefix(r.lines, "GRIND|");
    const std::vector<std::string> melee = linesWithPrefix(r.lines, "GRIND-MELEE|");
    REQUIRE(grind.size() == 3);
    REQUIRE(melee.size() == 3);
    // The GRIND| text before T2 (captured from runAttackGrind at the T2 base); Stage 16 T2b re-captured it
    // (the fixed roller), and T7 again: one exchange, so neither side takes the old exchange-2 re-roll
    // (defender stat7 94, attacker stat8 95), and the audit's F1 fix: the tail's CR 0x1c refreshes the
    // attacker's stat9 after its own terrain pair (87 -> 86).
    CHECK(grind[0] == "GRIND|i=1|def=38() men=49999/50000 stat7=94 stat8=99 stat9=86 outcome=none|att=9() "
                      "men=1999/2000 stat7=99 stat8=95 stat9=86 outcome=none|cas=att:1/def:1|attackNumber=1.32 "
                      "vs retreat=1.15 rout=0.85|morale=att:0/def:0");
    for (size_t k = 0; k < 3; ++k) {
        CAPTURE(k);
        const auto at = std::find(r.lines.begin(), r.lines.end(), grind[k]);
        REQUIRE(at + 1 < r.lines.end());
        CHECK(*(at + 1) == melee[k]);  // right after its GRIND| line
        CHECK(melee[k].starts_with("GRIND-MELEE|i=" + std::to_string(k + 1) + "|reason=0|reasonOriginal=0|"));
        CHECK(melee[k].ends_with("|charge=0"));
    }
    CHECK(r.lines.back().starts_with("GRIND-SUMMARY|"));

    // The ranged grind: no GRIND-MELEE line, and each attack's six calls (the defender's
    // terrain and hot-lead pairs, the gun's terrain pair) right after its GRIND| line.
    const CombatFixture fx;
    const GrindRunResult rr = runAttackGrind(rangedGrindModel(fx), fx.unitTypes, fx.weapons, fx.terrFx, fx.transFx,
                                             fx.tileInfo,
                                             GrindRequest{.defenderRosterId = 38, .attackerRosterId = 9, .attacks = 3});
    REQUIRE(rr.ok);
    CHECK_FALSE(rr.lines[0].ends_with(" charge=1"));
    CHECK(linesWithPrefix(rr.lines, "GRIND-MELEE|").empty());
    const std::vector<std::string> rangedGrind = linesWithPrefix(rr.lines, "GRIND|");
    REQUIRE(rangedGrind.size() == 3);
    CHECK(linesWithPrefix(rr.lines, "GRIND-DEC|").size() == 3 * 6);
    for (size_t k = 0; k < 3; ++k) {
        CAPTURE(k);
        const auto at = std::find(rr.lines.begin(), rr.lines.end(), rangedGrind[k]);
        REQUIRE(at + 1 < rr.lines.end());
        CHECK((at + 1)->starts_with("GRIND-DEC|i=" + std::to_string(k + 1) + "|unit=1|src=terrain|kind=3|stat=8|"));
    }
}

// (The name cannot start with "--": ctest passes it to Catch2 as an argument.)
TEST_CASE("GrindRequest::charge (--grind-charge) reaches resolveAttack as a Charge", "[stage16][log]") {
    const MeleeGrind melee;
    for (const bool charge : {true, false}) {
        CAPTURE(charge);
        const GrindRunResult r = melee.run(
            GrindRequest{.defenderRosterId = 38, .attackerRosterId = 9, .attacks = 2, .seed = 1, .charge = charge});
        REQUIRE(r.ok);
        CHECK(r.lines[0].ends_with(" charge=1") == charge);
        int meleeLines = 0;
        for (const std::string& l : r.lines) {
            if (!l.starts_with("GRIND-MELEE|")) continue;
            ++meleeLines;
            CHECK(l.ends_with(charge ? "|charge=1" : "|charge=0"));
            // A held Charge on a still-held hex fights exchange 2 (spec B10, T8); an ordinary melee never does.
            CHECK(l.find(charge ? "|exch=2|" : "|exch=1|") != std::string::npos);
        }
        CHECK(meleeLines == 2);
        CHECK(linesWithPrefix(r.lines, "GRIND-CHARGE|").empty());
    }
}

TEST_CASE("A seeded paid Charge grind prices each attack from unit zero", "[log][charge]") {
    const GrindRunResult r = MeleeGrind().run(GrindRequest{
        .defenderRosterId = 38, .attackerRosterId = 9, .attacks = 2, .seed = 1, .charge = true, .chargeRolls = 3});
    REQUIRE(r.ok);
    // Price the first attack at 2000 * 3 / 5 and the second from the survivors of the first.
    const auto prices = linesWithPrefix(r.lines, "GRIND-CHARGE|");
    REQUIRE(prices.size() == 2);
    CHECK(prices[0] == "GRIND-CHARGE|i=1|rolls=3|cost=1200");
    CHECK(prices[1] == "GRIND-CHARGE|i=2|rolls=3|cost=1198");
}

TEST_CASE("CombatLog and the grind print DEC| and GRIND-DEC| lines field for field, after MELEE| and before BRK|",
          "[stage16][log]") {
    AttackResult r = handBuiltMeleeResult();
    r.decrementLog = {{1, DecrementSource::kTerrain, 3, 8, 4, 65, 62, 58},
                      {0, DecrementSource::kFormFatigue, 2, 7, 0, 65, 40, 40}};
    const std::vector<std::string> lines = loggedLines(3, 1, r);
    REQUIRE(lines.size() == 6);
    CHECK(lines[2].starts_with("MELEE|t3h1|"));
    CHECK(lines[3] == "DEC|t3h1|unit=1|src=terrain|kind=3|stat=8|n=4|p=65|62->58");
    CHECK(lines[4] == "DEC|t3h1|unit=0|src=form|kind=2|stat=7|n=0|p=65|40->40");
    CHECK(lines[5].starts_with("BRK|t3h1|"));

    // The grind: each attack's kCallsPerMeleeAttack GRIND-DEC| lines sit between its
    // GRIND-MELEE| line and the next GRIND| line.
    const GrindRunResult g =
        MeleeGrind().run(GrindRequest{.defenderRosterId = 38, .attackerRosterId = 9, .attacks = 2});
    REQUIRE(g.ok);
    constexpr size_t kLinesPerAttack = 2 + kCallsPerMeleeAttack;  // GRIND|, GRIND-MELEE|, the calls
    REQUIRE(g.lines.size() == 1 + 2 * kLinesPerAttack + 1);
    for (size_t k = 1; k <= 2; ++k) {
        CAPTURE(k);
        const size_t first = 1 + (k - 1) * kLinesPerAttack;
        const std::string i = "|i=" + std::to_string(k) + "|";
        CHECK(g.lines[first].starts_with("GRIND" + i));
        CHECK(g.lines[first + 1].starts_with("GRIND-MELEE" + i));
        for (size_t j = first + 2; j < first + kLinesPerAttack; ++j) CHECK(g.lines[j].starts_with("GRIND-DEC" + i));
    }
    CHECK(g.lines[3].starts_with("GRIND-DEC|i=1|unit=0|src=hotlead|kind=4|stat=8|"));  // the defenders' volley
}
