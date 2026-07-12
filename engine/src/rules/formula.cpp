#include "rules/formula.h"

#include <algorithm>

#include "rules/movement.h"

namespace cwg2 {

int effectiveMen(int health, int strength) {
    int men = (health * strength) / 100;
    if (strength > 0 && men < 1) men = 1;
    return men;
}

int myRandomPercent(Rng& rng) {
    // `idx = (roll*10)/32768`, INTEGER truncating division -- combat.md's
    // "round(roll*10/32768)" wording describes this exact compiler idiom
    // (verified this task against `combat_LeaderDeathCheck`'s own
    // instruction stream, formula.h's own citation), not a genuine
    // round-to-nearest. `roll` must be the raw 0..32767 value (matching
    // `rng_RandGame`'s own range) -- NOT `rng.roll(0,9)` directly, which
    // would ask `Rng` for a UNIFORM 0..9 value and silently lose the
    // idiom's own truncation bias (`StdRng`'s `uniform_int_distribution`
    // does not reproduce it).
    const int roll = rng.roll(0, 32767);
    int idx = (roll * 10) / 32768;
    idx = std::clamp(idx, 0, int(kMyRandomTable.size()) - 1);
    return kMyRandomTable[size_t(idx)];
}

namespace {

// Shared resolution core for both cover functions below -- the only
// difference between `coverForCasualty`/`coverForFirepower` is WHICH
// boolean condition selects Prepared vs Natural (formula.h's own citation
// on why these are two functions, not one taking `unit.dugIn` alone).
int resolveCover(const BattleUnit& unit, bool preferPrepared, const SpreadTable& unitTypes,
                 const ScenarioMap& map, const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                 const TransFxTable& transFx) {
    int TerrFxRow::*const field = preferPrepared ? &TerrFxRow::coverPrepared : &TerrFxRow::coverNatural;
    const TerrainEffectSum s =
        terrainEffectSum(unit, unitTypes, map, tileInfo, terrFx, transFx, unit.hexId, field);
    return s.resolved ? s.total : 0;
}

}  // namespace

int coverForCasualty(const BattleUnit& unit, bool defenderIsBeingShot, int combatType,
                     const SpreadTable& unitTypes, const ScenarioMap& map,
                     const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                     const TransFxTable& transFx) {
    // Prepared ONLY when the defender is being shot AND combatType!=10 AND
    // dugIn -- Natural on any of the other three conditions (formula.h's
    // own citation, `combat_TakeEffectOfBeingShot`/`00493a80`).
    const bool preferPrepared = defenderIsBeingShot && combatType != 10 && unit.dugIn;
    return resolveCover(unit, preferPrepared, unitTypes, map, tileInfo, terrFx, transFx);
}

int coverForFirepower(const BattleUnit& unit, bool rearAttack, const SpreadTable& unitTypes,
                      const ScenarioMap& map, const TileInfoTable& tileInfo,
                      const TerrFxTable& terrFx, const TransFxTable& transFx) {
    // Prepared ONLY when dugIn AND NOT a rear attack (formula.h's own
    // citation, `combat_FpInfDefendAndCavalry`/`FUN_00468eb0`).
    const bool preferPrepared = !rearAttack && unit.dugIn;
    return resolveCover(unit, preferPrepared, unitTypes, map, tileInfo, terrFx, transFx);
}

// ---- The four firepower variants ----
//
// Positional stat assignment shared by all four (formula.h's own citation
// on `fpInfDefendAndCavalry`): stat7=experience, stat8=quality,
// stat9=health, stat10=organization, stat11=morale -- the on-board struct's
// own byte ORDER (+0x60..+0x64) applied to the roster's five consecutive
// slots, the only hypothesis either note offers.

namespace {

// `statTerm = (leaderInfl+experience+quality+morale) * kStatSumPercentScale`
// -- byte-identical across all four firepower variants (combat.md's own
// citation: "reused ~4-5x per variant, always the same constant"; here it's
// the same FOUR-OPERAND SUM, not just the same scale constant, that repeats
// verbatim). Pure extraction, zero reassociation -- the multiply order and
// operand grouping are unchanged from what each call site had inline
// (quality review fold-in, Task 9).
double statSum(const BattleUnit& unit, const FirepowerInputs& in) {
    return double(in.leaderInfluence + unit.stat7 + unit.stat8 + unit.stat11) * kStatSumPercentScale;
}

}  // namespace

int fpInfDefendAndCavalry(const BattleUnit& unit, const FirepowerInputs& in) {
    const double statTerm = statSum(unit, in);
    const double coverTerm = double(in.cover) * kCoverScale + kCoverBias;
    const double weaponTerm = double(in.weaponPower) * kStatSumPercentScale;
    const double bodyTerm = (((double(unit.stat9) * kStatSumPercentScale) * double(unit.men)) *
                             kBodyScaleDefend) *
                            (double(unit.stat10) * kStatSumPercentScale);
    return int(bodyTerm * weaponTerm * coverTerm * statTerm);
}

int fpInfAttackAndCavalry(const BattleUnit& unit, const FirepowerInputs& in, int heightDelta) {
    // `(10 - abs(heightDelta)*heightDelta) * 10`, INTEGER arithmetic
    // throughout (combat.md's own citation: the signed-quadratic term is
    // computed as an int, THEN cast to double and scaled -- not folded into
    // a single double expression).
    const int heightIntTerm = (10 - std::abs(heightDelta) * heightDelta) * 10;
    const double heightFactor = double(heightIntTerm) * kStatSumPercentScale;
    const double statTerm = statSum(unit, in);
    const double weaponTerm = double(in.weaponPower) * kStatSumPercentScale;
    const double bodyTerm = ((double(unit.stat10) * kStatSumPercentScale) * kBodyScaleAttack *
                             (double(unit.stat9) * kStatSumPercentScale)) *
                            double(unit.men);
    return int(bodyTerm * heightFactor * weaponTerm * statTerm);
}

int fpCavDismountedAttack(const BattleUnit& unit, const FirepowerInputs& in, Rng& rng) {
    const double rollTerm = double(myRandomPercent(rng)) * kStatSumPercentScale;
    const double statTerm = statSum(unit, in);
    const double bodyTerm = ((double(unit.stat10) * kStatSumPercentScale) * kBodyScaleAttack *
                             (double(unit.stat9) * kStatSumPercentScale)) *
                            (double(unit.men) * kMenCountScale);
    const double weaponTerm = double(in.weaponPower) * kStatSumPercentScale;
    return int(rollTerm * statTerm * bodyTerm * weaponTerm);
}

int fpInfCharge(const BattleUnit& unit, const FirepowerInputs& in, int menBeingAttacked, Rng& rng) {
    const double menRatio =
        menBeingAttacked == 0 ? 1.0 : double(int(double(unit.men) / double(menBeingAttacked)));
    const int rollFactor = myRandomPercent(rng) / 100;  // trunc(combat_MyRandom()/100) -> {0,1}
    const double statTerm = statSum(unit, in);
    const double bodyTerm = ((double(unit.stat10) * kStatSumPercentScale) * kBodyScaleAttack *
                             (double(unit.stat9) * kStatSumPercentScale)) *
                            (double(unit.men) * kMenCountScale);
    const double weaponTerm = double(in.weaponHthcf) * kStatSumPercentScale;
    return int(statTerm * bodyTerm * weaponTerm * double(rollFactor) * menRatio);
}

// ---- Casualty formula + killed/wounded split ----

CasualtyResult applyCasualties(int firePower, int cover, int numThem, int origMen, Rng& rng) {
    const double cover8 = double(cover) * 8.0;
    const double x = double(firePower) - cover8 * double(firePower) * kCasualtyK1;
    const double raw = x / (double(numThem) * kCasualtyK2);
    double pct = raw * kCasualtyK1;
    // Only the UPPER bound is a real clamp in the original
    // (`combat_TakeEffectOfBeingShot` 004231c0, lines ~139-148, Task 9 fix
    // round): `if (1.0 < local_24) local_24 = 1.0;` is the only value-
    // MODIFYING statement in that whole span. The LOWER-bound check
    // (`if (local_24 < 0.0) ...`) calls the same soft-assert helper
    // (`FUN_00484270`) the upper-bound check ALSO calls -- both are
    // diagnostics, neither writes `local_24`. Porting a defensive
    // lower-bound clamp here (an earlier pass of this port did exactly
    // that) is an UNCITED deviation: a negative `pct` is possible in
    // principle (when the cover term dominates and `X` goes negative) but
    // never occurs with real corpus TERRFX.TXT cover ranges (Prepared in
    // [-2,5], Natural in [-6,4] -- reviewer-verified, Task 9 fix round) --
    // a real but practically-unreachable original behavior, not a bug this
    // port should paper over.
    if (pct > 1.0) pct = 1.0;

    const double rawMenKilled = double(origMen) * pct * kCasualtyMenKilledAmplifier;
    const int menKilled = std::min(origMen, int(rawMenKilled));

    // The 6-way split: ONE roll drives both fractions (combat.md "Killed-vs-
    // wounded split"). `rollIdx = (roll*6)/32768`, the same truncating
    // idiom `myRandomPercent` uses -- NOT genuine rounding (formula.h's own
    // citation).
    const int roll = rng.roll(0, 32767);
    const int rollIdx = (roll * 6) / 32768;
    const int killedFrac = 28 + rollIdx;
    const int woundedFrac = 72 - rollIdx;
    const int killed = int(double(menKilled) * double(killedFrac) * kCasualtyK1);
    const int wounded = int(double(menKilled) * double(woundedFrac) * kCasualtyK1);

    return CasualtyResult{menKilled, killed, wounded};
}

// ---- Surrender/desertion ----

bool surrenderOrDesertionCheck(int numUs, int numThem, int leaderLoyalty, int morale, int organization,
                               int health) {
    const int orgOffset = organization < 17 ? 17 - organization : 0;
    const int hltOffset = health < 17 ? 17 - health : 0;
    if (leaderLoyalty + morale > orgOffset + hltOffset + 110) return false;
    if (numUs <= 0) return false;
    // Integer division, matching `(double)(numThem/numUs)` in the original
    // (combat.md: "trunc(numThem/numUs) > 2 -- integer division").
    return kSurrenderRatioThreshold < double(numThem / numUs);
}

// ---- Leader-death check ----

double leaderDeathChanceWounded(LeaderDeathContext ctx, double pctCasualties) {
    double baseFactor = kLeaderDeathBaseFactorNormal;
    if (ctx == LeaderDeathContext::kHigh) baseFactor = kLeaderDeathBaseFactorHigh;
    else if (ctx == LeaderDeathContext::kOther) baseFactor = kLeaderDeathBaseFactorOther;

    const double chance = baseFactor * pctCasualties * kLeaderDeathChancePercentScale;
    return std::clamp(chance, 0.0, kLeaderDeathChancePercentScale);
}

bool leaderDeathRoll(double chanceWounded, Rng& rng) {
    // `roll = (rawRoll*100)/32768`, the truncating idiom again -- the raw
    // 0..32767 roll must come from `rng.roll(0,32767)`, not `rng.roll(0,99)`
    // (same reasoning as `myRandomPercent`).
    const int rawRoll = rng.roll(0, 32767);
    const int roll = (rawRoll * 100) / 32768;
    return roll < int(chanceWounded);
}

int leaderWoundAmount(Rng& rng) {
    const int rawRoll = rng.roll(0, 32767);
    return (rawRoll * kLeaderWoundRollScale) / 32768;
}

// ---- Morale-value formula ----

double moraleCheckValue(int leaderStat, int morale, int heightDelta, int terrainModMoraleBoost,
                        bool isArtillery) {
    double val;
    if (isArtillery) {
        val = double(leaderStat + morale * 3) * kMoraleStatScale;
    } else {
        const int sign = heightDelta < 0 ? -1 : 1;
        val = double(leaderStat + morale * 3) * kMoraleStatScale -
              double(heightDelta * heightDelta * sign);
        val -= double(terrainModMoraleBoost);
    }
    return val * kMoraleFinalScale;
}

MoraleOutcome moraleOutcome(double value, double threshold) {
    if (value > threshold) return MoraleOutcome::kNoEvent;
    if (value < threshold && value > 1.0) return MoraleOutcome::kMustRetreat;
    return MoraleOutcome::kCritical;
}

}  // namespace cwg2
