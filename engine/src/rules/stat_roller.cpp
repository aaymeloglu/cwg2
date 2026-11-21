#include "rules/stat_roller.h"

#include "rules/combat_basics.h"  // roundHalfAway

namespace cwg2 {

// stat_roller.h's own citation has the full derivation. difficulty 2's own
// rearAttackBonus term is a `mode != kSubtract` (add/restore-direction-only)
// gate in the real bytes -- structurally 0 for every kSubtract caller
// (this task's own decrement package) regardless of `rearAttackEligible`.
int statDamageSuccessProbability(int difficulty, StatDamageMode mode, bool rearAttackEligible, int stat10,
                                 int stat11, int leaderU7) {
    switch (difficulty) {
        case 1:
            return 50;
        case 2: {
            const int rearAttackBonus = (mode != StatDamageMode::kSubtract && rearAttackEligible) ? 15 : 0;
            constexpr double kSeverityRatioBias = 2.0;   // g_FormulaSeverityRatioBias, 004ea1c0
            constexpr double kSeverityRatioScale = 0.25;  // g_FormulaSeverityRatioScale, 004ea238
            const double weighted = (double(leaderU7) * kSeverityRatioBias + stat10 + stat11) * kSeverityRatioScale;
            return rearAttackBonus - 20 + roundHalfAway(weighted);
        }
        default:
            return 65;  // difficulty 0 (Beginner, the owner's own confirmed setting)
    }
}

namespace {
int applyGain(int currentValue, int gain, StatDamageMode mode) {
    if (mode == StatDamageMode::kSubtract) {
        const int result = currentValue - gain;
        return result < 1 ? 1 : result;  // floor-clamp 1, combat.md's own port-rule
    }
    return currentValue + gain;
}
}  // namespace

int rollStatDamage(int currentValue, int n, int p, StatDamageMode mode, Rng& rng) {
    int gain = 0;
    for (int i = 0; i < n; ++i)
        if (rng.roll(0, 99) < p) ++gain;
    return applyGain(currentValue, gain, mode);
}

namespace {
// 004df000 (rand): the MSVC LCG step and its 15-bit result (4df005..4df026).
int nextRand(unsigned& seed) {
    seed = seed * 0x343fdu + 0x269ec3u;
    return int((seed >> 16) & 0x7fffu);
}
}  // namespace

int statRollValue(int i) {
    unsigned seed = 0;  // srand(0), 466cb3
    int value = 0;
    for (int k = 0; k <= i; ++k) value = nextRand(seed);
    return value;
}

int statRollSuccesses(int n, int p) {
    unsigned seed = 0;  // srand(0), 466cb3: every call starts the same sequence
    int successes = 0;
    for (int i = 0; i < n; ++i)
        if (nextRand(seed) % 100 < p) ++successes;  // 466cd4: strict
    return successes;
}

int rollStatDamage(int currentValue, int n, int p, StatDamageMode mode) {
    return applyGain(currentValue, statRollSuccesses(n, p), mode);
}

void rollStatRecorded(BattleUnit& unit, int unitIdx, int BattleUnit::*stat, int n, int p, DecrementSource source,
                      int kind, DecrementLog* log, Rng& rng) {
    const int before = unit.*stat;
    unit.*stat = rollStatDamage(before, n, p, StatDamageMode::kSubtract, rng);
    if (log) log->push_back({unitIdx, source, kind, stat == &BattleUnit::stat8 ? 8 : 7, n, p, before, unit.*stat});
}

}  // namespace cwg2
