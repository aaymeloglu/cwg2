// Stage 16 T2a: the owner's oracle capture of HARDEE1 melee attacks a2-a5 (melee_oracle_fixture.h).
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <string_view>

#include "melee_oracle_fixture.h"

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
