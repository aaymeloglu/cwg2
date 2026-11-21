// Stage 16 T2a: the owner's oracle capture of HARDEE1 melee attacks a2-a5 (melee_oracle_fixture.h).
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <iterator>
#include <optional>
#include <string_view>
#include <vector>

#include "battle/battle_model.h"
#include "corpus_util.h"
#include "gamedata/game_set.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/scenario.h"
#include "gamedata/spread.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"
#include "melee_oracle_fixture.h"
#include "rules/battle_state.h"
#include "rules/combat.h"
#include "rules/presentation.h"
#include "rules/rng.h"
#include "shell/attack_grind.h"

using namespace cwg2;
using namespace cwg2::oracle;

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

// The unit's state at the start of `attack`: the before dump, except a3's defender (kA3InferredStart).
const OracleUnitRow& startRow(int attack, int rosterId) {
    if (attack == 3 && rosterId == kA3InferredStart.rosterId) return kA3InferredStart;
    return dumpRow(beforeDump(attack), rosterId);
}

int statOf(const OracleUnitRow& row, int stat) { return stat == 7 ? row.stat7 : row.stat8; }

// The fixture's calls of `attack`, in call order; `exchangeOneOnly` drops a5's found branch.
std::vector<OracleDecrementRow> callsOf(int attack, bool exchangeOneOnly) {
    std::vector<OracleDecrementRow> rows;
    for (const OracleDecrementRow& row : kOracleDecrements)
        if (row.attack == attack && !(exchangeOneOnly && row.source == DecrementSource::kFoundBranch))
            rows.push_back(row);
    return rows;
}

// One oracle attack replayed on the HARDEE1 corpus map: every unit on its hex at that instant
// (kOracleBoard), the two participants from their start rows, and the seam injecting the raw DF then AF
// (the 0048aba0 firing order: defenders first) and no leader hit. Not from the dumps (test setup): the
// attacker's move points, fired flag and the current side are the loaded scenario's / the attacker's,
// as the grind sets them; the scenario's reinforcements are placed (all had arrived); defensesThisTurn has
// no port field before T2d; leaderIdx is not applied (the dump's leader reference is not the port's index).
struct OracleReplay {
    GameDataPaths paths;
    BattleModel model;
    SpreadTable unitTypes, weapons;
    TerrFxTable terrFx;
    TransFxTable transFx;
    TileInfoTable tileInfo;
    int attackerIdx = -1, defenderIdx = -1;
    BattleUnit attackerBefore, defenderBefore;
    AttackResult result;

    explicit OracleReplay(const std::filesystem::path& root)
        : paths{root / "CWG2DATA"},
          model(loadScenarioSet(paths, paths.scenarioDir() / "HARDEE1.NSC")),
          unitTypes(loadSpreadTable(paths.spreadDir() / "UNITTYPE.TXT")),
          weapons(loadSpreadTable(paths.spreadDir() / "WEAPON.TXT")),
          terrFx(loadTerrFx(paths.spreadDir() / "TERRFX.TXT")),
          transFx(loadTransFx(paths.spreadDir() / "TRANSFX.TXT")),
          tileInfo(loadTileInfo(paths.spreadDir() / "TILEINFO.TXT")) {}

    int indexOf(int rosterId) const {
        INFO("roster id " << rosterId);
        const std::optional<int> idx = findByRosterId(model, rosterId);
        REQUIRE(idx.has_value());
        return *idx;
    }
    int rosterIdOf(int unitIdx) const {
        for (const OracleBoardRow& row : kOracleBoard)
            if (findByRosterId(model, row.rosterId) == unitIdx) return row.rosterId;
        return -1;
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
    u.historyStat = row.historyStat;
}

// In the session's roster (the dumps hold 49 units) but not in the shipped HARDEE1.UDT (46): three Union
// units at 6850, 7050 and 7251, nine rows or more from the fight at 6959; the replay leaves them out.
constexpr int kNotInShippedScenario[] = {2011, 2013, 2025};

OracleReplay replayAttack(int attack) {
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
            CHECK_FALSE(findByRosterId(r.model, row.rosterId).has_value());
            continue;
        }
        const int idx = r.indexOf(row.rosterId);
        const int hex = row.hexAtAttack[size_t(attack - 2)];
        if (st.units[size_t(idx)].hexId != hex) st.moveUnit(idx, hex);
    }
    const OracleComboRow& combo = comboOf(attack);
    r.attackerIdx = r.indexOf(combo.attacker[0]);
    r.defenderIdx = r.indexOf(combo.defender[0]);
    applyRow(st.units[size_t(r.attackerIdx)], startRow(attack, combo.attacker[0]));
    applyRow(st.units[size_t(r.defenderIdx)], startRow(attack, combo.defender[0]));
    st.units[size_t(r.attackerIdx)].fired = false;
    st.currentSide = st.units[size_t(r.attackerIdx)].side;
    r.attackerBefore = r.unit(r.attackerIdx);
    r.defenderBefore = r.unit(r.defenderIdx);

    AttackTestSeam seam;
    seam.firePower = {combo.firePower[0], combo.firePower[2]};
    seam.noLeaderHit = kOracleNoLeaderHit;
    AttackOptions opts;
    opts.eligibility.difficulty = 0;  // Beginner: p = 65
    opts.timeOfDayBonus = 0;          // day phase
    opts.testSeam = &seam;
    StdRng rng(1);
    r.result = resolveAttack(st, r.attackerIdx, combo.defenderHex, r.unitTypes, r.weapons, r.terrFx, r.transFx,
                             r.tileInfo, r.model.set.map, rng, /*undo=*/nullptr, opts);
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
        CHECK(r.rosterIdOf(rec.unitIdx) == row.rosterId);
        CHECK(rec.source == row.source);
        CHECK(rec.kind == row.kind);
        CHECK(rec.stat == row.stat);
        CHECK(rec.n == row.n);
        CHECK(rec.p == kOracleP);
        CHECK(rec.before == row.before);
        CHECK(rec.after == row.after);
    }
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

// Enabled by T5 (defenders-first order, 00464330, the victim multiplier, the supply positions): the
// exchange-1 calls of every attack. Until T7 the port's exchange 2 still follows, so the comparison is
// over the log's first calls.
TEST_CASE("[corpus] Stage 16 replay: exchange 1's decrement calls of a2-a5 (N, p, before, after)",
          "[.][stage16][oracle-replay-t5][corpus]") {
    for (int attack = 2; attack <= 5; ++attack) {
        INFO("a" << attack);
        const OracleReplay r = replayAttack(attack);
        const OracleComboRow& combo = comboOf(attack);
        const std::vector<OracleDecrementRow> rows = callsOf(attack, /*exchangeOneOnly=*/true);
        const DecrementLog& log = r.result.decrementLog;
        checkCalls(r, DecrementLog(log.begin(), log.begin() + std::ptrdiff_t(std::min(log.size(), rows.size()))),
                   rows);
        CHECK(r.result.attackerCasualties == combo.menLost[2]);  // 67 / 48 / 24 / 2
        CHECK(r.result.defenderCasualties == combo.menLost[0]);  // 81 / 75 / 53 / 31
        CHECK(r.unit(r.attackerIdx).supply == r.attackerBefore.supply - 1);
        CHECK(r.result.defenderSupplyCost == 1);
        CHECK(r.result.defenderPreFireOutcome[0] == combo.slotOutcome[0]);  // 1 in a5 (00464330: retreat)
        CHECK(r.result.attackerSlotOutcome == combo.slotOutcome[2]);        // 0
    }
}

// Enabled by T6: a5's defender reaches the found branch (00498be0) from its pre-fire 1.
TEST_CASE("[corpus] Stage 16 replay: a5's defender resolution", "[.][stage16][oracle-replay-t6][corpus]") {
    const OracleReplay r = replayAttack(5);
    const OracleUnitRow& after = dumpRow("after-attack-5", 2021);
    const BattleUnit& defender = r.unit(r.defenderIdx);
    CHECK(r.result.defenderPreFireOutcome[0] == 1);
    CHECK(r.defenderBefore.supply == 5);
    CHECK(defender.supply == after.supply);  // 5 -> 2: the exchange's -1, the found branch's -2
    CHECK(defender.stat8 == 1);              // the floor
    CHECK(defender.hexId == after.hexId);    // 6959 -> 6958
    std::vector<DecrementRecord> found;
    for (const DecrementRecord& rec : r.result.decrementLog)
        if (rec.source == DecrementSource::kFoundBranch) found.push_back(rec);
    std::vector<OracleDecrementRow> rows;
    for (const OracleDecrementRow& row : callsOf(5, /*exchangeOneOnly=*/false))
        if (row.source == DecrementSource::kFoundBranch) rows.push_back(row);
    checkCalls(r, found, rows);
}

// Enabled by T7 (green in the commit that deletes secondExchangeFires): every attack reproduces the dumps.
TEST_CASE("[corpus] Stage 16 replay: a2-a5 reproduce the dumps exactly under the faithful sequence",
          "[.][stage16][oracle-replay][corpus]") {
    for (int attack = 2; attack <= 5; ++attack) {
        INFO("a" << attack);
        const OracleReplay r = replayAttack(attack);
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
        }
        CHECK(r.result.attackerFinalHexId == dumpRow(combo.dump, combo.attacker[0]).hexId);
        CHECK(r.result.captured == (attack == 5));
        CHECK(r.result.defenderPreFireOutcome[0] == combo.slotOutcome[0]);
        CHECK(r.result.attackerSlotOutcome == combo.slotOutcome[2]);
        CHECK(r.result.exchanges == 1);
        checkCalls(r, r.result.decrementLog, callsOf(attack, /*exchangeOneOnly=*/false));
    }
}
