// Stage 16 T2a: the owner's oracle capture of HARDEE1 melee attacks a2-a5 (melee_oracle_fixture.h).
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <filesystem>
#include <iterator>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "battle/battle_model.h"
#include "combat_test_util.h"
#include "corpus_util.h"
#include "gamedata/game_set.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/scenario.h"
#include "melee_oracle_fixture.h"
#include "rules/attack_steps.h"
#include "rules/attack_test_seam.h"
#include "rules/battle_state.h"
#include "rules/combat.h"
#include "rules/melee_resolution.h"
#include "rules/orders.h"  // weaponSupplyInfo
#include "rules/presentation.h"
#include "rules/rng.h"
#include "rules/stat_roller.h"
#include "rules_test_util.h"

using namespace cwg2;
using namespace cwg2::oracle;
using cwg2::rules_test::CombatFixture;
using cwg2::rules_test::healthyCombatModel;
using cwg2::rules_test::ScriptedRng;
using cwg2::rules_test::standInLine;
using cwg2::rules_test::stateAtSetup;
using cwg2::test::CorpusRuleTables;
using cwg2::test::loadCorpusRuleTables;

namespace {

const OracleUnitRow& dumpRow(std::string_view dump, int rosterId) {
    for (const OracleUnitRow& row : kOracleUnits)
        if (row.dump == dump && row.rosterId == rosterId) return row;
    FAIL("no fixture row for " << rosterId << " in " << dump);
    return kOracleUnits[0];
}

// a2's before dump is after-attack-1; attack k's (k = 3..5) is the previous attack's own dump.
std::string_view beforeDump(int attack) {
    return attack == 2 ? std::string_view("after-attack-1") : std::string_view(kOracleCombos[attack - 3].dump);
}

const OracleComboRow& comboOf(int attack) { return kOracleCombos[attack - 2]; }

int dumpedCounter(std::string_view dump, int rosterId) {
    for (const OracleCounterRow& row : kOracleCombatCounter)
        if (row.dump == dump && row.rosterId == rosterId) return row.combatCounter;
    FAIL("no counter row for " << rosterId << " in " << dump);
    return -1;
}

// The unit's state at the start of `attack`: the before dump, except a3's defender (kA3InferredStart).
const OracleUnitRow& startRow(int attack, int rosterId) {
    if (attack == 3 && rosterId == kA3InferredStart.rosterId) return kA3InferredStart;
    return dumpRow(beforeDump(attack), rosterId);
}

int statOf(const OracleUnitRow& row, int stat) { return stat == 7 ? row.stat7 : row.stat8; }

// The report's Firepower sums of a1-a5 as dumped (0x6026ac / b0 before, 0x6026b4 / b8 after): the session's
// scratch dumps 0x6026a0..dc (re/notes/orders.md "Stage 26"), which are not in re/dumps.
struct OracleFirepowerRow {
    int beforeAttacker, beforeDefender, afterAttacker, afterDefender;
};
constexpr OracleFirepowerRow kOracleFirepower[] = {
    {3, 13, 3, 11}, {26, 11, 22, 7}, {24, 8, 21, 5}, {22, 5, 19, 3}, {17, 3, 17, 1}};
// The report's Supply row of a1-a5 as dumped from the same scratch: [0x6026cc] / [0x6026d0] after each attack
// (re/export/stage43-evidence/scratch_supply.py). a5's 552 is 00494750's supply arm at 498f0d: Supply Cost 3
// (".58 US 1855") x the defender's 737 men after casualties x the 2 taken / Full Supply 8 = 552.75, truncated.
constexpr std::array<int, 2> kOracleSupplyCells[] = {{0, 0}, {0, 0}, {0, 0}, {0, 0}, {552, 0}};
// a1's participants as the session's baseline dump holds them (20260731T105448_baseline, roster records 42
// and 38; same source as the scratch dumps): the attacker, then the defender.
constexpr OracleUnitRow kA1Start[] = {
    {"baseline", 1018, 116, 84, 79, 90, 70, 62, 12, 1, false, 6762, 0, 20183,
     {false, false, false, false, false, false}, 0, 0},
    {"baseline", 2021, 999, 83, 81, 90, 71, 63, 8, 1, false, 6959, 0, 60008,
     {false, false, false, false, false, false}, 0, 0},
};

// The fixture's calls of `attack`, in call order; `exchangeOneOnly` drops a5's found branch.
std::vector<OracleDecrementRow> callsOf(int attack, bool exchangeOneOnly) {
    std::vector<OracleDecrementRow> rows;
    for (const OracleDecrementRow& row : kOracleDecrements)
        if (row.attack == attack && !(exchangeOneOnly && row.source == DecrementSource::kFoundBranch))
            rows.push_back(row);
    return rows;
}

// One oracle attack replayed on the HARDEE1 corpus map: every unit on its hex at that instant
// (kOracleBoard), the two participants from their start rows, and the seam injecting the raw DF and AF by
// role and no leader hit. Not from the dumps (test setup): the
// attacker's move points, fired flag and the current side are the loaded scenario's / the attacker's,
// as the grind sets them; the scenario's reinforcements are placed (all had arrived); leaderIdx is not
// applied (the dump's leader reference is not the port's index).
struct OracleReplay {
    GameDataPaths paths;
    BattleModel model;
    CorpusRuleTables tables;
    int attackerIdx = -1, defenderIdx = -1;
    BattleUnit attackerBefore, defenderBefore;
    std::array<int, 2> poolBefore{}, supplyCapturedBefore{};
    AttackResult result;

    explicit OracleReplay(const std::filesystem::path& root)
        : paths{root / "CWG2DATA", cwg2::test::bundledGamePaths().execDir},
          model(loadScenarioSet(paths, paths.scenarioDir() / "HARDEE1.NSC")),
          tables(loadCorpusRuleTables(paths)) {}

    std::optional<int> find(int rosterId) const {
        return unitIndexByRosterId(model.state, model.set.roster, rosterId);
    }
    int indexOf(int rosterId) const {
        INFO("roster id " << rosterId);
        const std::optional<int> idx = find(rosterId);
        REQUIRE(idx.has_value());
        return *idx;
    }
    const BattleUnit& unit(int idx) const { return model.state.units[size_t(idx)]; }
};

void applyRow(BattleUnit& u, const OracleUnitRow& row) {
    u.men = row.men;
    u.stat7 = row.stat7;
    u.stat8 = row.stat8;
    u.stat9 = row.stat9;
    u.stat10 = row.stat10;
    u.stat11 = row.stat11;
    u.supply = row.supply;
    u.formation = row.formation;
    u.dugIn = row.dugIn;
    u.outcomeCode = row.outcomeCode;
    u.attackedFromDir = row.attackedFrom;
    u.defensesThisTurn = row.defensesThisTurn;  // 00466590 term5 input (T2d)
    u.historyStat = row.historyStat;
}

// In the session's roster (the dumps hold 49 units) but not in the shipped HARDEE1.UDT (46): three Union
// units at 6850, 7050 and 7251, none adjacent to any hex the four attacks touch (the nearest, 2025, is hex
// distance 8 from 6958). Leaving them out is safe: the resolution reads only the target stack, the six
// neighbours of the hexes involved (the retreat search) and the attacker-defender distance, and the
// side-wide leader scans are stubbed by noLeaderHit (re/notes/combat.md "Stage 16 T2a").
constexpr int kNotInShippedScenario[] = {2011, 2013, 2025};

// The board at the instant of `attack`, before it resolves: every unit on its hex (kOracleBoard) and the two
// participants from their start rows.
OracleReplay boardAt(int attack) {
    const std::filesystem::path root = cwg2::test::corpusDataRoot();
    if (!std::filesystem::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    OracleReplay r(root);
    BattleState& st = r.model.state;
    // Every reinforcement of the session had arrived by a2 (the dumps hold all 49 units on the board).
    std::vector<BattleUnit> pending = std::move(st.pendingReinforcements);
    st.pendingReinforcements.clear();
    for (BattleUnit& bu : pending) {
        bu.arrivalTurn = 0;
        st.addUnit(std::move(bu));
    }
    for (const OracleBoardRow& row : kOracleBoard) {
        if (std::find(std::begin(kNotInShippedScenario), std::end(kNotInShippedScenario), row.rosterId) !=
            std::end(kNotInShippedScenario)) {
            CHECK_FALSE(r.find(row.rosterId).has_value());
            continue;
        }
        const int idx = r.indexOf(row.rosterId);
        const int hex = row.hexAtAttack[size_t(attack - 2)];
        if (st.units[size_t(idx)].hexId != hex) st.moveUnit(idx, hex);
    }
    // Rebuild the live objective. Shots a2, a3 and a4 are three melees
    // at 6959, enough to create a VP hex under the shipped Civilwar.ini.
    for (int prior = 2; prior < attack; ++prior)
        addMeleeAttackVp(st, r.model.set.map, comboOf(prior).defenderHex);
    if (attack == 5) {
        REQUIRE(st.vpPairAt(r.model.set.map, 6959)[0] > 0);
        for (int id : {1009, 1010})
            st.units[size_t(r.indexOf(id))].historyStat = dumpRow(beforeDump(attack), id).historyStat;
    }
    const OracleComboRow& combo = comboOf(attack);
    r.attackerIdx = r.indexOf(combo.attacker[0]);
    r.defenderIdx = r.indexOf(combo.defender[0]);
    applyRow(st.units[size_t(r.attackerIdx)], startRow(attack, combo.attacker[0]));
    applyRow(st.units[size_t(r.defenderIdx)], startRow(attack, combo.defender[0]));
    st.units[size_t(r.attackerIdx)].combatCounter = dumpedCounter(beforeDump(attack), combo.attacker[0]);
    st.units[size_t(r.defenderIdx)].combatCounter = dumpedCounter(beforeDump(attack), combo.defender[0]);
    st.units[size_t(r.attackerIdx)].fired = false;
    st.currentSide = st.units[size_t(r.attackerIdx)].side;
    r.attackerBefore = r.unit(r.attackerIdx);
    r.defenderBefore = r.unit(r.defenderIdx);
    return r;
}

// `originalRead`: the original's lifted-attacker retreat check (AttackTestSeam::originalLiftedRetreatCheck,
// the read the #125 DEVIATION replaces).
OracleReplay replayAttack(int attack, bool originalRead = false) {
    OracleReplay r = boardAt(attack);
    BattleState& st = r.model.state;
    const OracleComboRow& combo = comboOf(attack);
    AttackTestSeam seam;
    seam.defenderFirePower = {combo.firePower[0]};
    seam.attackerFirePower = {combo.firePower[2]};
    seam.noLeaderHit = kOracleNoLeaderHit;
    seam.originalLiftedRetreatCheck = originalRead;
    AttackOptions opts;
    opts.eligibility.difficulty = 0;  // Beginner: p = 65
    opts.timeOfDayBonus = 0;          // day phase
    opts.testSeam = &seam;
    StdRng rng(1);
    const CorpusRuleTables& t = r.tables;
    r.poolBefore = st.supplyPool;
    r.supplyCapturedBefore = st.losses.supplyCaptured;
    r.result = resolveAttack(st, r.attackerIdx, combo.defenderHex,
                             {t.unitTypes, t.weapons, r.model.set.map, t.tileInfo, t.terrFx, t.transFx},
                             rng, /*undo=*/nullptr, opts);
    // Preconditions, so that a red replay is red on the oracle's values: the attack ran as one melee on one
    // defender from the combo block's hexes.
    REQUIRE(r.result.ok);
    REQUIRE(isMeleeDispatch(r.result.dispatch));
    REQUIRE(r.result.defenderCount == combo.defenderCount);
    return r;
}

// The replay's decrement records against the fixture's calls, one by one, in order.
void checkCalls(const OracleReplay& r, const DecrementLog& log, const std::vector<OracleDecrementRow>& rows) {
    CHECK(log.size() == rows.size());
    for (size_t i = 0; i < std::min(log.size(), rows.size()); ++i) {
        const DecrementRecord& rec = log[i];
        const OracleDecrementRow& row = rows[i];
        INFO("call " << i << ": a" << row.attack << " unit " << row.rosterId << " stat" << row.stat);
        CHECK(rec.unitIdx == r.indexOf(row.rosterId));
        CHECK(rec.source == row.source);
        CHECK(rec.kind == row.kind);
        CHECK(rec.stat == row.stat);
        CHECK(rec.n == row.n);
        CHECK(rec.p == kOracleP);
        CHECK(rec.before == row.before);
        CHECK(rec.after == row.after);
    }
}

// One synthetic melee (combat_test_util's fixture): attacker 9 (2000 men) at 202 against defender 38
// (50000 men, in line) at 203, both with a leader, on a ScriptedRng that always returns 0 (so every leader
// roll hits and the values never depend on the stream position; only the recorded draws do).
struct SeamRun {
    AttackResult result;
    std::vector<std::pair<int, int>> draws;
};
long firePowerDraws(const SeamRun& run) {
    return std::count(run.draws.begin(), run.draws.end(), std::pair{0, 39});
}
SeamRun runSeamAttack(const AttackTestSeam* seam) {
    CombatFixture t;
    BattleModel model = healthyCombatModel(t, {{9, 0, 202, 9001, 501, 2000}, {38, 1, 203, 9001, 501, 50000}});
    standInLine(model.state.units[1]);
    model.state.leaders.assign(2, LeaderState{});
    model.state.units[0].leaderIdx = 0;
    model.state.units[1].leaderIdx = 1;
    ScriptedRng rng({0});
    AttackOptions opts;
    opts.testSeam = seam;
    SeamRun run;
    run.result = resolveAttack(model.state, 0, 203, {t.unitTypes, t.weapons, t.map, t.tileInfo, t.terrFx, t.transFx},
                               rng, /*undo=*/nullptr, opts);
    REQUIRE(run.result.ok);
    REQUIRE(isMeleeDispatch(run.result.dispatch));
    run.draws = rng.calls;
    return run;
}

}  // namespace

TEST_CASE("[corpus] Stage 16 T2a: f(N, 65) and the oracle table's N reproduce every observed stat delta of a2-a5",
          "[stage16][oracle][corpus]") {
    // Each call: 00466b80 returns f(N) (srand(0) per call), the stat writer floors at 1.
    for (const OracleDecrementRow& row : kOracleDecrements) {
        INFO("a" << row.attack << " unit " << row.rosterId << " stat" << row.stat << " N " << row.n);
        REQUIRE(row.n >= 0);
        REQUIRE(size_t(row.n) < kOracleF65.size());
        CHECK(row.after == std::max(1, row.before - kOracleF65[size_t(row.n)]));
    }

    for (int attack = 2; attack <= 5; ++attack) {
        const OracleComboRow& combo = comboOf(attack);
        for (const int rosterId : {combo.defender[0], combo.attacker[0]}) {
            const OracleUnitRow& start = startRow(attack, rosterId);
            const OracleUnitRow& end = dumpRow(combo.dump, rosterId);
            // The men lost in the combo block take the dump's men to the next dump's.
            const int slotMenLost = rosterId == combo.defender[0] ? combo.menLost[0] : combo.menLost[2];
            CHECK(start.men - slotMenLost == end.men);
            // The chained calls take the before value to the dump's after value, stat by stat.
            for (const int stat : {7, 8}) {
                INFO("a" << attack << " unit " << rosterId << " stat" << stat);
                int value = statOf(start, stat);
                int calls = 0;
                for (const OracleDecrementRow& row : kOracleDecrements) {
                    if (row.attack != attack || row.rosterId != rosterId || row.stat != stat) continue;
                    CHECK(row.before == value);
                    value = row.after;
                    ++calls;
                }
                CHECK(calls > 0);
                CHECK(value == statOf(end, stat));
            }
        }

        // One exchange per attack: 0048aba0 exchange 1 makes 8 calls (hot-lead and terrain pair on each of
        // the two units); the port's two-exchange sequence would make 16. a5 adds the two found-branch
        // calls (00498be0, its defender's pre-fire retreat).
        const auto inAttack = [attack](DecrementSource source) {
            return std::count_if(std::begin(kOracleDecrements), std::end(kOracleDecrements),
                                 [&](const OracleDecrementRow& r) { return r.attack == attack && r.source == source; });
        };
        INFO("a" << attack);
        CHECK(inAttack(DecrementSource::kHotLead) == 4);
        CHECK(inAttack(DecrementSource::kTerrain) == 4);
        CHECK(inAttack(DecrementSource::kFoundBranch) == (attack == 5 ? 2 : 0));
        CHECK(inAttack(DecrementSource::kFormFatigue) == 0);
    }
}

// Enabled at T5 (the defenders-first order, 00464330, the victim multiplier and the supply positions).
TEST_CASE("[corpus] Stage 16 replay: exchange 1's decrement calls of a2-a5 (N, p, before, after)",
          "[stage16][oracle-replay-t5][corpus]") {
    const int attack = GENERATE(2, 3, 4, 5);
    INFO("a" << attack);
    const OracleReplay r = replayAttack(attack);
    const OracleComboRow& combo = comboOf(attack);
    const std::vector<OracleDecrementRow> rows = callsOf(attack, /*exchangeOneOnly=*/true);
    DecrementLog exchangeOne;  // the same filter as callsOf: a5's found-branch pair belongs to T6's case
    for (const DecrementRecord& rec : r.result.decrementLog)
        if (rec.source != DecrementSource::kFoundBranch) exchangeOne.push_back(rec);
    checkCalls(r, exchangeOne, rows);
    CHECK(r.result.attackerCasualties == combo.menLost[2]);  // 67 / 48 / 24 / 2
    CHECK(r.result.defenderCasualties == combo.menLost[0]);  // 81 / 75 / 53 / 31
    CHECK(r.unit(r.attackerIdx).supply == r.attackerBefore.supply - 1);
    CHECK(r.result.defenderSupplyCost == 1);
    CHECK(r.result.defenderPreFireOutcome[0] == combo.slotOutcome[0]);  // 1 in a5 (00464330: retreat)
    CHECK(r.result.attackerSlotOutcome == combo.slotOutcome[2]);        // 0
}

// Enabled at T6: a5's defender reaches the found branch (00498be0) from its pre-fire 1.
TEST_CASE("[corpus] Stage 16 replay: a5's defender resolution", "[stage16][oracle-replay-t6][corpus]") {
    const OracleReplay r = replayAttack(5);
    const OracleUnitRow& after = dumpRow("after-attack-5", 2021);
    const BattleUnit& defender = r.unit(r.defenderIdx);
    CHECK(r.result.defenderPreFireOutcome[0] == 1);
    CHECK(r.result.defenderSupplyCost == 1);                // the exchange's -1 ...
    CHECK(r.defenderBefore.supply - defender.supply == 3);  // ... and the found branch's -2 (498edb..498ef7)
    CHECK(defender.supply == after.supply);                 // 5 -> 2
    CHECK(defender.stat8 == 1);                             // the floor
    CHECK(defender.hexId == after.hexId);                   // 6959 -> 6958
    std::vector<DecrementRecord> found;
    for (const DecrementRecord& rec : r.result.decrementLog)
        if (rec.source == DecrementSource::kFoundBranch) found.push_back(rec);
    std::vector<OracleDecrementRow> rows;
    for (const OracleDecrementRow& row : callsOf(5, /*exchangeOneOnly=*/false))
        if (row.source == DecrementSource::kFoundBranch) rows.push_back(row);
    checkCalls(r, found, rows);
}

// Enabled at T7 (one exchange, the capture): every attack reproduces the dumps.
TEST_CASE("[corpus] Stage 16 replay: a2-a5 reproduce the dumps exactly under the faithful sequence",
          "[stage16][oracle-replay][corpus]") {
    const int attack = GENERATE(2, 3, 4, 5);
    INFO("a" << attack);
    // With the original's lifted-attacker read (#125): the port's own read differs in a4 (the next case).
    const OracleReplay r = replayAttack(attack, /*originalRead=*/true);
    const OracleComboRow& combo = comboOf(attack);
    for (const int rosterId : {combo.attacker[0], combo.defender[0]}) {
        INFO("unit " << rosterId);
        const OracleUnitRow& after = dumpRow(combo.dump, rosterId);
        const BattleUnit& u = r.unit(r.indexOf(rosterId));
        CHECK(u.men == after.men);
        CHECK(u.stat7 == after.stat7);
        CHECK(u.stat8 == after.stat8);
        CHECK(u.supply == after.supply);
        CHECK(u.hexId == after.hexId);  // a5: the attacker 6859 -> 6959 (capture), the defender -> 6958
        CHECK(u.outcomeCode == after.outcomeCode);
        CHECK(u.defensesThisTurn == after.defensesThisTurn);  // the tail's 00461fd0 increment (T2d)
        CHECK(u.combatCounter == dumpedCounter(combo.dump, rosterId));  // the tail's +0xd4 +2 each (#140)
        CHECK(u.formation == after.formation);
        CHECK(u.dugIn == after.dugIn);
        CHECK(u.attackedFromDir == after.attackedFrom);
        CHECK(u.stat10 == after.stat10);
        CHECK(u.stat11 == after.stat11);
        // a5 includes the objective capture and the retreat store on hex 6958.
        CHECK(u.historyStat == after.historyStat);
        CHECK(u.stat9 == after.stat9);
    }
    CHECK(r.result.attackerFinalHexId == dumpRow(combo.dump, combo.attacker[0]).hexId);
    CHECK(r.result.captured == (attack == 5));
    // a5's capture strips hex 6959 (Grass + Abatis overlay) and records it (#61); a2-a4 strip nothing.
    CHECK(r.model.state.abatisStrippedHexes == (attack == 5 ? std::vector<int>{6959} : std::vector<int>{}));
    if (attack == 5) {
        // Both nonparticipants share only the attacker's corps (+1, +3, +2).
        for (int id : {1009, 1010})
            CHECK(r.unit(r.indexOf(id)).historyStat == dumpRow(combo.dump, id).historyStat);
        const MapHex* captured = hexAt(r.model.set.map, 6959);
        REQUIRE(captured);
        CHECK(captured->u2 == 1);  // 524289 & ~0x80000: Grass
        CHECK(std::find(captured->list3.begin(), captured->list3.end(), 1096) == captured->list3.end());
    }
    CHECK(r.result.defenderPreFireOutcome[0] == combo.slotOutcome[0]);
    CHECK(r.result.attackerSlotOutcome == combo.slotOutcome[2]);
    CHECK(r.result.exchanges == 1);
    checkCalls(r, r.result.decrementLog, callsOf(attack, /*exchangeOneOnly=*/false));
    // The report's Firepower row as dumped, after - before: -4/-4, -3/-3, -3/-2, 0/-2. The "before" sums
    // need CR 1 setup's stat9 refresh (#99): without it a2 reads -6/-4 (its attacker 1010 starts from the
    // unrefreshed 90; the replay skips the move that refreshed it in the session).
    const OracleFirepowerRow& row = kOracleFirepower[attack - 1];
    CHECK(r.result.attackerFirePowerDelta == row.afterAttacker - row.beforeAttacker);
    CHECK(r.result.defenderFirePowerDelta == row.afterDefender - row.beforeDefender);
    // The Supply row as dumped (#210): a2-a4 capture nothing (their defenders hold), a5's defender retreats.
    CHECK(r.result.supplyCaptured == kOracleSupplyCells[attack - 1]);
}

// #210: a5's 552 lands in the attacker's side's pool and Supply Captured as well as the report cell
// (00494750 4947a8 / 4947af / 4947cd). The dumps hold neither total, so this is the arm's other two stores on
// the dumped value. Side 0 is the attacker's (1013); the replay's port read gives the same a5 (#125 case).
TEST_CASE("[corpus] Stage 43 replay: a5's found branch credits 552 captured supply to the attacker's side "
          "(498f0d)",
          "[stage43][oracle-replay][corpus]") {
    for (const bool originalRead : {true, false}) {
        INFO("originalRead " << originalRead);
        const OracleReplay r = replayAttack(5, originalRead);
        const int side = r.unit(r.attackerIdx).side;
        REQUIRE(side == 0);
        CHECK(r.result.supplyCaptured == std::array<int, 2>{552, 0});
        CHECK(r.model.state.supplyPool[0] - r.poolBefore[0] == 552);
        CHECK(r.model.state.supplyPool[1] == r.poolBefore[1]);
        CHECK(r.model.state.losses.supplyCaptured[0] - r.supplyCapturedBefore[0] == 552);
        CHECK(r.model.state.losses.supplyCaptured[1] == r.supplyCapturedBefore[1]);
    }
}

// #125 DEVIATION: the port's retreat check sees the attacker on its own hex. In a2, a3 and a5 that gives the
// same attack as the original's lifted read (above). In a4 the original's defender 2021 holds 6959 (the
// attacker read at elevation 0 on a zeroed cell); against the attacker's real hex it retreats to 6958 and the
// attacker 1010 captures 6959.
TEST_CASE("[corpus] Stage 16 replay: the attacker's real hex in the retreat check changes a4 only (#125)",
          "[stage16][oracle-replay][corpus]") {
    for (const int attack : {2, 3, 5}) {
        INFO("a" << attack);
        const OracleReplay port = replayAttack(attack);
        const OracleReplay original = replayAttack(attack, /*originalRead=*/true);
        for (const int idx : {port.attackerIdx, port.defenderIdx}) {
            CHECK(port.unit(idx).men == original.unit(idx).men);
            CHECK(port.unit(idx).hexId == original.unit(idx).hexId);
            CHECK(port.unit(idx).stat7 == original.unit(idx).stat7);
            CHECK(port.unit(idx).stat8 == original.unit(idx).stat8);
            CHECK(port.unit(idx).outcomeCode == original.unit(idx).outcomeCode);
        }
        CHECK(port.result.captured == original.result.captured);
    }
    const OracleReplay original = replayAttack(4, /*originalRead=*/true);
    const OracleReplay port = replayAttack(4);
    CHECK(original.unit(original.defenderIdx).hexId == 6959);
    CHECK_FALSE(original.result.captured);
    CHECK(port.unit(port.defenderIdx).hexId == 6958);
    CHECK(port.unit(port.attackerIdx).hexId == 6959);
    CHECK(port.result.captured);
    // The fire before the check is the same: both units lose the dumped men.
    CHECK(port.unit(port.defenderIdx).men == original.unit(original.defenderIdx).men);
    CHECK(port.unit(port.attackerIdx).men == original.unit(original.attackerIdx).men);
    // #210: the port's retreat credits the found branch's take (498f0d), and the rest too if it routed
    // (00497760's 497dad), on the men after casualties. The original's a4 captures nothing (the dump).
    CHECK(original.result.supplyCaptured == kOracleSupplyCells[3]);
    const BattleUnit& d = port.unit(port.defenderIdx);
    const WeaponSupplyInfo w = weaponSupplyInfo(d, port.tables.weapons);
    const int atBranch = port.defenderBefore.supply - port.result.defenderSupplyCost;
    const int taken = std::min(atBranch, 2);
    const int rest = port.result.defenderOutcomeKind == CombatOutcomeKind::kRout ? atBranch - taken : 0;
    REQUIRE(w.fullSupply > 0);
    CHECK(port.result.supplyCaptured ==
          std::array<int, 2>{w.supplyCost * d.men * taken / w.fullSupply + w.supplyCost * d.men * rest / w.fullSupply,
                             0});
    CHECK(port.result.supplyCaptured[0] > 0);
}

// #99: 00495ea0 refreshes each slot's stat9 (00467860 at 49618a defenders, 49620f attackers) just ahead of
// its "before" term. On each attack's start state the port's refresh gives the dumped sums, 10 of 10. The
// dumps are consistent with the setup store, not proof of it: other stores can refresh an attacker before
// its attack (the move, 0045c1e0 45c22d / 45cbc7, which 1010 made before a2; the unit panel, 49d31b).
TEST_CASE("[corpus] #99: CR 1 setup's stat9 refresh gives the dumped Firepower before sums of a1-a5 "
          "(00495ea0 49618a / 49620f)",
          "[stage27][oracle-replay][corpus]") {
    const int attack = GENERATE(1, 2, 3, 4, 5);
    INFO("a" << attack);
    // a1 (0048e740: battery 1018 at 6762 on 2021 at 6959) is before the replay's a2-a5: a2's board, the two
    // participants from the baseline dump. Its attacker is at 6762 in every dump.
    OracleReplay r = boardAt(std::max(attack, 2));
    BattleState& st = r.model.state;
    if (attack == 1) {
        r.attackerIdx = r.indexOf(kA1Start[0].rosterId);
        REQUIRE(r.unit(r.attackerIdx).hexId == kA1Start[0].hexId);
        applyRow(st.units[size_t(r.attackerIdx)], kA1Start[0]);
        applyRow(st.units[size_t(r.defenderIdx)], kA1Start[1]);
    }
    const OracleFirepowerRow& row = kOracleFirepower[attack - 1];
    const CorpusRuleTables& t = r.tables;
    const LiveRuleTables live{t.unitTypes, t.weapons, r.model.set.map, t.tileInfo, t.terrFx, t.transFx};
    StdRng rng(1);
    const StatRollInputs rolls{0, 0, nullptr};
    const AttackStepInputs in{st, live, rng, rolls, r.attackerIdx, nullptr, {}, {}, {}};
    const FirepowerRowSums carried = reportFirepowerSums(in, {r.defenderIdx});
    st = stateAtSetup(st, live, {r.defenderIdx, r.attackerIdx});
    const FirepowerRowSums atSetup = reportFirepowerSums(in, {r.defenderIdx});
    CHECK(atSetup.attacker == row.beforeAttacker);
    CHECK(atSetup.defenders == row.beforeDefender);
    // The start rows' carried stat9 misses where it is not the setup value: the two attackers still at the
    // load-time 90 (1018 in a1, 1010 in a2).
    CHECK(carried.attacker == row.beforeAttacker + (attack == 1 ? 1 : attack == 2 ? 2 : 0));
    CHECK(carried.defenders == row.beforeDefender);
    // a1's attacker 1018 (baseline 90) is 76 at setup; its dumped 75 is the tail's panel store (next case).
    if (attack == 1) CHECK(st.units[size_t(r.attackerIdx)].stat9 == 76);
}

// #103: a1 (0048e740, battery 1018 at 6762 on 2021 at 6959) through resolveAttack. 0048e740 has no tail
// CR 0x1c and, against a Range 0 defender, no attacker check (48f251), so the dumped 75 is the tail's
// selection of A0 (48f738 -> 0044a790 -> 0049de60) and its panel store (0049d120 49d31b) at the post-attack
// stat7 / stat8 82 / 76. Setup's store gave 76 (previous case). The baseline -> after-attack-1 dumps change
// only 1018's stat7, stat8, stat9, supply, MP and +0xd4.
TEST_CASE("[corpus] #103: a1's battery ends with the dumped stat9 75, the wrapper tail's panel store "
          "(0048e740 48f738 -> 49d31b)",
          "[stage37][oracle-replay][corpus]") {
    OracleReplay r = boardAt(2);
    BattleState& st = r.model.state;
    r.attackerIdx = r.indexOf(kA1Start[0].rosterId);
    REQUIRE(r.unit(r.attackerIdx).hexId == kA1Start[0].hexId);
    applyRow(st.units[size_t(r.attackerIdx)], kA1Start[0]);
    applyRow(st.units[size_t(r.defenderIdx)], kA1Start[1]);
    st.units[size_t(r.attackerIdx)].fired = false;
    st.currentSide = st.units[size_t(r.attackerIdx)].side;
    AttackTestSeam seam;
    seam.noLeaderHit = kOracleNoLeaderHit;
    AttackOptions opts;
    opts.testSeam = &seam;
    StdRng rng(1);
    const CorpusRuleTables& t = r.tables;
    r.result = resolveAttack(st, r.attackerIdx, kA1Start[1].hexId,
                             {t.unitTypes, t.weapons, r.model.set.map, t.tileInfo, t.terrFx, t.transFx}, rng,
                             /*undo=*/nullptr, opts);
    REQUIRE(r.result.ok);
    REQUIRE(r.result.dispatch == CombatDispatch::kRangedMutual);
    // after-attack-1.roster.bin record 42 (1018): men (+0xbc) 116, stat7 82, stat8 76, stat9 75.
    const BattleUnit& battery = r.unit(r.attackerIdx);
    CHECK(battery.men == 116);
    CHECK(battery.stat7 == 82);
    CHECK(battery.stat8 == 76);
    CHECK(battery.stat9 == 75);
    // +0xd4 (#140): 0048e740's A0 +1 (48f677); 2021 (Range 0) is no L18 and stays 0 (dump_d4.py). Both start at
    // the f26 seed 0 (the counter only rises, and after-attack-1 still holds 2021 at 0).
    CHECK(battery.combatCounter == dumpedCounter("after-attack-1", 1018));
    CHECK(r.unit(r.defenderIdx).combatCounter == dumpedCounter("after-attack-1", 2021));
    CHECK(r.result.supplyCaptured == kOracleSupplyCells[0]);  // #210: the dumped 0 / 0
}


// T2b's per-call check (plan T2b test 3): the terrain and hot-lead helpers, called on the oracle's units on
// their hexes with each pair's before values (and, for hot-lead, the shot's severity), produce the
// fixture's records: N, p, before, after, health before org.
TEST_CASE("[corpus] The decrement helpers reproduce the oracle table call by call", "[stage16][roller][corpus]") {
    for (int attack = 2; attack <= 5; ++attack) {
        OracleReplay r = boardAt(attack);
        BattleState& st = r.model.state;
        const CorpusRuleTables& t = r.tables;
        const std::vector<OracleDecrementRow> rows = callsOf(attack, /*exchangeOneOnly=*/true);
        REQUIRE(rows.size() == 8);
        for (size_t i = 0; i < rows.size(); i += 2) {
            const OracleDecrementRow& health = rows[i];
            const OracleDecrementRow& org = rows[i + 1];
            INFO("a" << attack << " pair " << i / 2 << " unit " << health.rosterId);
            REQUIRE(health.stat == 8);
            REQUIRE(org.stat == 7);
            REQUIRE(org.rosterId == health.rosterId);
            const int idx = r.indexOf(health.rosterId);
            st.units[size_t(idx)].stat8 = health.before;
            st.units[size_t(idx)].stat7 = org.before;
            DecrementLog log;
            const StatRollInputs rolls{/*difficulty=*/0, /*timeOfDayBonus=*/0, &log};
            const auto cls = static_cast<TerrainDamageClass>(health.kind);
            if (health.source == DecrementSource::kTerrain)
                applyTerrainStatDamage(st, idx, cls, t.unitTypes, r.model.set.map, t.tileInfo, t.terrFx, t.transFx,
                                       rolls);
            else
                applyHotLeadStatDamage(st, idx, cls, health.severity, rolls);
            checkCalls(r, log, {health, org});
        }
    }
}

TEST_CASE("AttackTestSeam: a null or empty seam changes nothing, firepower overrides are consumed by shooter role "
          "with the real call still made, and noLeaderHit skips the leader rolls",
          "[stage16][oracle]") {
    const SeamRun base = runSeamAttack(nullptr);
    REQUIRE(base.result.leadersCasualty > 0);  // the leader rolls run (and hit) without a seam

    // An empty seam is the null seam: same results, same draws.
    const AttackTestSeam empty;
    const SeamRun none = runSeamAttack(&empty);
    CHECK(none.result.attackerCasualties == base.result.attackerCasualties);
    CHECK(none.result.defenderCasualties == base.result.defenderCasualties);
    CHECK(none.result.leadersCasualty == base.result.leadersCasualty);
    CHECK(none.result.decrementLog == base.result.decrementLog);
    CHECK(none.draws == base.draws);

    // noLeaderHit: no leader roll, no draw for it, nothing counted; the casualties are unchanged.
    AttackTestSeam skip;
    skip.noLeaderHit = true;
    const SeamRun skipped = runSeamAttack(&skip);
    CHECK(skipped.result.leadersCasualty == 0);
    CHECK(skipped.draws.size() < base.draws.size());
    CHECK(skipped.result.attackerCasualties == base.result.attackerCasualties);
    CHECK(skipped.result.defenderCasualties == base.result.defenderCasualties);

    // Overrides by role: the attacker's list feeds the attacker's shots, the defenders' list the defenders'
    // shots, whatever the firing order. The computed attackFirePowerTotal call is still made: the whole draw
    // stream is the one without overrides (the stat decrements draw nothing since T2b's fixed roller, so the
    // overridden amounts change no draw).
    AttackTestSeam heavyAttacker;
    heavyAttacker.attackerFirePower = {9000};
    heavyAttacker.defenderFirePower = {1};
    heavyAttacker.noLeaderHit = true;
    AttackTestSeam heavyDefender;
    heavyDefender.attackerFirePower = {1};
    heavyDefender.defenderFirePower = {9000};
    heavyDefender.noLeaderHit = true;
    const SeamRun heavy = runSeamAttack(&heavyAttacker);
    const SeamRun light = runSeamAttack(&heavyDefender);
    CHECK(heavy.result.defenderCasualties > light.result.defenderCasualties);
    CHECK(heavy.result.attackerCasualties < light.result.attackerCasualties);
    CHECK(heavy.draws == skipped.draws);
    CHECK(light.draws == skipped.draws);
    CHECK(firePowerDraws(skipped) == 2);
}

TEST_CASE("[corpus] #456: the dumped DF0 of a2-a5 fits the noise term only without the x1/3 for the line defender",
          "[duel456][corpus]") {
    // 48adc4 passes the scale-down flag. Hall's Bde (class 1) stands in line, so 4656c0 skips the x1/3: each
    // dumped DF0 ([0x519e60]) over the deterministic amount lies in 00466490's (rand() % 40 + 80) * 0.01 range,
    // and over the amount with the x1/3 it lies near 3.
    for (int attack = 2; attack <= 5; ++attack) {
        CAPTURE(attack);
        OracleReplay r = boardAt(attack);
        const CorpusRuleTables& t = r.tables;
        BattleState st = stateAtSetup(r.model.state, {t.unitTypes, t.weapons, r.model.set.map, t.tileInfo, t.terrFx,
                                                      t.transFx},
                                      {r.defenderIdx, r.attackerIdx});
        REQUIRE(st.units[size_t(r.defenderIdx)].formation == 1);
        const FirePowerContext fire{.scaleDownFlag = true, .coverMode = FirePowerCoverMode::kPreparedOrNatural};
        const auto amount = [&] {
            return firePowerDeterministic(st, r.defenderIdx, r.attackerIdx, t.unitTypes, t.weapons, t.terrFx,
                                          t.transFx, t.tileInfo, r.model.set.map, fire, 0);
        };
        const double dumped = comboOf(attack).firePower[0];
        const double noise = dumped / amount();
        CHECK(noise >= 0.80);
        CHECK(noise <= 1.20);
        st.units[size_t(r.defenderIdx)].formation = 0;  // what the x1/3 would need
        CHECK(dumped / amount() > 2.5);
    }
}
