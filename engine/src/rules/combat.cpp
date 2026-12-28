#include "rules/morale_history.h"
#include "rules/combat.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include "gamedata/roster.h"
#include "rules/abatis_strip.h"
#include "rules/attack_steps.h"
#include "rules/combat_eligibility.h"
#include "rules/indirect_fire.h"
#include "rules/defenses_this_turn.h"
#include "rules/fire_terms.h"
#include "rules/leader_replacement.h"  // rollLeaderCasualty
#include "rules/los.h"  // losUnitToHex -- indirect resolution
#include "rules/melee_resolution.h"
#include "rules/org_chart.h"
#include "rules/orders.h"  // prepareAttackFormation -- attack-time auto-formation-change
#include "rules/retreat.h"
#include "rules/stat_roller.h"

namespace cwg2 {

namespace {

// Opposite-direction table for hexNeighbors' own fixed 6-slot layout, now
// INDEX-FAITHFUL to the original's own direction numbering (Stage 7 Task 9
// hex-parity reconciliation, spec-review fix round -- movement.cpp's own
// citation has the full byte trail). Own derivation, own verification: for
// EVERY direction `d` and BOTH column parities, walking `d` then walking
// `opposite[d]` (evaluated at the landing hex's OWN parity) returns to the
// origin -- confirmed programmatically, not asserted. The result is the
// clean, parity-INDEPENDENT rotation `(d+3)%6` -- notably simpler than the
// prior {1,0,5,4,3,2} (which wasn't a uniform rotation, itself a symptom of
// having been tuned against the WRONG hexNeighbors ordering rather than
// derived from the original's own table).
constexpr std::array<int, 6> kOppositeDir = {3, 4, 5, 0, 1, 2};

}  // namespace

int leaderU7For(const BattleState& state, const BattleUnit& unit) {
    // Stage 9 ledger 8+12 fold: was its own bounds-check copy; now a thin
    // wrapper so the check lives in exactly one place (leaderInfluenceValue's
    // body, below).
    return int(leaderInfluenceValue(state, unit, LeaderInfluenceSlot::kSeverityBias));
}

namespace {
// Terrain-column selector for applyTerrainStatDamage's own severityClass
// (combat.h's own TerrainDamageClass citation).
int TerrFxRow::*terrainDamageColumn(TerrainDamageClass cls, bool healthField) {
    switch (cls) {
        case TerrainDamageClass::kFormFatigue:
            return healthField ? &TerrFxRow::formFatigue8 : &TerrFxRow::formFatigue7;
        case TerrainDamageClass::kAttack:
            return healthField ? &TerrFxRow::attackDamage8 : &TerrFxRow::attackDamage7;
        case TerrainDamageClass::kDefend:
        default:
            return healthField ? &TerrFxRow::defendDamage8 : &TerrFxRow::defendDamage7;
    }
}
}  // namespace

void applyTerrainStatDamage(BattleState& state, int unitIdx, TerrainDamageClass cls, const SpreadTable& unitTypes,
                            const ScenarioMap& map, const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                            const TransFxTable& transFx, const StatRollInputs& rolls) {
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    const int p = statDamageSuccessProbability(rolls.difficulty, StatDamageMode::kSubtract,
                                               /*hqNearInLine=*/false, unit.stat10, unit.stat11,
                                               leaderU7For(state, unit));
    // g_FormulaSeverityCap (0.5) scales the Defend/Attack raw magnitude
    // (combat.md's own citation); the Form-fatigue class reads its column
    // UNSCALED -- neither is documented with the *0.5 term.
    const bool scaled = cls != TerrainDamageClass::kFormFatigue;

    const DecrementSource source =
        cls == TerrainDamageClass::kFormFatigue ? DecrementSource::kFormFatigue : DecrementSource::kTerrain;
    // Health (00466870) before org (00466730) at every call site (48afb4/48afc1, 45de0a/45de15).
    for (const bool healthField : {true, false}) {
        const TerrainEffectSum sum = terrainEffectSum(unit, unitTypes, map, tileInfo, terrFx, transFx, unit.hexId,
                                                      terrainDamageColumn(cls, healthField));
        const int raw = !sum.resolved ? 0
                        : scaled      ? roundHalfAway(double(sum.total) * kFormulaSeverityCap)
                                      : sum.total;
        const int n = raw != 0 ? std::abs(raw) + rolls.timeOfDayBonus : 0;
        rollStatRecorded(state, unitIdx, healthField ? &BattleUnit::stat8 : &BattleUnit::stat7, n, p,
                         StatDamageMode::kSubtract, source, static_cast<int>(cls), rolls.log);
    }
}

void applyHotLeadStatDamage(BattleState& state, int unitIdx, TerrainDamageClass role, double casualtySeverityRatio,
                            const StatRollInputs& rolls) {
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    const int p = statDamageSuccessProbability(rolls.difficulty, StatDamageMode::kSubtract,
                                               /*hqNearInLine=*/false, unit.stat10, unit.stat11,
                                               leaderU7For(state, unit));

    // Shared pct computation (combat.md's own citation, both twins byte-
    // identical up to this point). DAT_004ffe2c's alternate branch
    // (FUN_004de1a7) is uncharacterized (open item 4) -- this port always
    // takes the normal division branch.
    constexpr double kPercentScale = 100.0;             // g_FormulaPercentScale, 004ea298
    constexpr double kOutnumberedRoutRatio = 4.0;       // g_FormulaOutnumberedRoutRatio, 004ea230
    constexpr double kFiftyConstant = 50.0;             // 004ea358
    constexpr double kAttackNumberFinalScale = 0.02;    // g_FormulaAttackNumberFinalScale, 004ea308
    constexpr double kSeveritySatDenomWeight = 3.0;     // g_FormulaSeveritySatDenomWeight, 004ea228
    constexpr double kSeverityLongRangeBonus = 1.5;     // g_FormulaSeverityLongRangeBonus, 004ea258

    double pct = casualtySeverityRatio * kPercentScale;
    pct = pct / (kOutnumberedRoutRatio - (kFiftyConstant - pct) * kAttackNumberFinalScale * kSeveritySatDenomWeight);

    // Health's own final multiplier (3.0) vs org's DIFFERENT one (1.5) --
    // NOT formula-identical, the spec-review catch combat.md's own citation
    // documents byte-for-byte (004674e0 vs 00467640). Health first, then org.
    for (const auto& [multiplier, stat] : {std::pair{kSeveritySatDenomWeight, &BattleUnit::stat8},
                                           std::pair{kSeverityLongRangeBonus, &BattleUnit::stat7}}) {
        const int raw = roundHalfAway(pct * multiplier);
        const int n = raw > 0 ? raw + rolls.timeOfDayBonus : 0;
        rollStatRecorded(state, unitIdx, stat, n, p, StatDamageMode::kSubtract, DecrementSource::kHotLead,
                         static_cast<int>(role), rolls.log);
    }
}

int applyMountedLongRangeScale(int strength, int weaponRange, int unitClass, int formation) {
    if (weaponRange > 1) strength = roundHalfAway(strength * (1.0 / 9.0));          // _DAT_004ea340
    if (unitClass == 5 && formation == 1) strength = roundHalfAway(strength * 0.8);  // _DAT_004ea348
    return strength;
}

int hexDirection(int fromCol, int fromRow, int toCol, int toRow) {
    const auto neighbors = hexNeighbors(fromCol, fromRow);
    for (int i = 0; i < 6; ++i)
        if (neighbors[size_t(i)] == std::pair{toCol, toRow}) return i;
    return -1;
}

int oppositeHexDirection(int direction) {
    if (direction < 0 || direction > 5) return -1;
    return kOppositeDir[size_t(direction)];
}

bool withinWeaponReach(int fromHexId, int targetHexId, int weaponRange) {
    // Range<=1: melee AND "medium"/short (combat.h's own citation --
    // combat_DrlCanWeAttack, 00491260, handles both via a real move-up path
    // that always ends exactly adjacent to the target). Range>1: true
    // long-range/artillery (FUN_00490430, 00490430:58's own `distance<=Range`
    // gate, no movement, no "+1" slack).
    if (weaponRange <= 1) {
        const auto [fromCol, fromRow] = hexColRow(fromHexId);
        const auto [toCol, toRow] = hexColRow(targetHexId);
        return hexDirection(fromCol, fromRow, toCol, toRow) >= 0;
    }
    return hexDistance(fromHexId, targetHexId) <= weaponRange;
}

namespace {
// 490c00 and 004911e0 (490c59): an enemy final hex that holds a Range > 1 unit.
bool enemyHexHoldsGun(const BattleState& state, const BattleUnit& attacker, int hexId, const SpreadTable& weapons) {
    bool hasGun = false;
    for (int idx : state.unitsAt(hexId)) {
        const auto& unit = state.units[size_t(idx)];
        if (unit.side == attacker.side) return false;
        if (attackUsesRangedLadder(unit, weapons)) hasGun = true;
    }
    return hasGun;
}
}  // namespace

bool aiWithdrawArtillery(Rng& rng) {
    // 00477660, question 0x6a at 4776e0. The original compares a truncated CRT percentage.
    return (rng.roll(0, 32767) * 100 >> 15) >= 96;
}

bool canWithdrawArtillery(const BattleState& state, int attackerIdx, int targetHexId,
                          const SpreadTable& unitTypes, const SpreadTable& weapons) {
    if (!attackerIndexValid(state, attackerIdx)) return false;
    const auto& attacker = state.units[size_t(attackerIdx)];
    if (!attackUsesRangedLadder(attacker, weapons) || !enemyHexHoldsGun(state, attacker, targetHexId, weapons))
        return false;
    for (int idx : state.unitsAt(targetHexId)) {
        const int cls = unitClassOf(state.units[size_t(idx)], unitTypes);
        if (cls == 9 || cls == 10) return false;  // 490cc4..490cc9
    }
    return true;
}

bool aiCounterBattery(Rng& rng) {
    // 00477660, question 0x6b at 477711..477733: Yes while the truncated percentage is at most 90.
    return (rng.roll(0, 32767) * 100 >> 15) <= 90;
}

int counterBatteryCandidate(const BattleState& state, int attackerIdx, int aimedHexId, int finalHexId,
                            const SpreadTable& unitTypes, const SpreadTable& weapons) {
    if (!attackerIndexValid(state, attackerIdx)) return -1;
    const auto& attacker = state.units[size_t(attackerIdx)];
    if (!attackUsesRangedLadder(attacker, weapons) || !enemyHexHoldsGun(state, attacker, finalHexId, weapons))
        return -1;
    // 490d54..490dd0: occupant 0, or occupant 1 when its Range is higher. A Range < 2 occupant 0 starts from
    // a flag at 490d8c instead of a unit, but the gun found above then always has the higher Range.
    const auto& occupants = state.unitsAt(finalHexId);
    int candidate = occupants[0];
    int range = weaponIntCol(state.units[size_t(candidate)], weapons, "Range", 0);
    if (occupants.size() == 2) {
        const int second = weaponIntCol(state.units[size_t(occupants[1])], weapons, "Range", 0);
        if (range < second) {
            candidate = occupants[1];
            range = second;
        }
    }
    const auto& gun = state.units[size_t(candidate)];
    const int cls = unitClassOf(gun, unitTypes);
    if (gun.formation != 1 && cls != 11 && cls != 12) return -1;      // 490de2..490e09
    if (hexDistance(attacker.hexId, aimedHexId) > range) return -1;  // 490e0b, distance stored before scatter
    if (!attacker.spotted) return -1;                                 // 490e1a
    if (gun.supply <= 0) return -1;                                   // 490e24
    return candidate;
}

StackChoiceModal stackChoiceRequired(const BattleState& state, int attackerIdx, int targetHexId,
                                     const SpreadTable& unitTypes, const SpreadTable& weapons) {
    if (!attackerIndexValid(state, attackerIdx)) return StackChoiceModal::kNone;
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    const std::vector<int>& occupants = state.unitsAt(targetHexId);  // LIVE, corpse-evicted (Wave 5 Task C)
    if (occupants.size() != 2) return StackChoiceModal::kNone;

    // Arm B first (defensive ordering only -- combat_DrlCanWeAttack's own
    // class==3 gate; mutually exclusive with Arm A in real play since a
    // Specialist's weapon is always Range 1, see this function's own header
    // citation).
    if (unitClassOf(attacker, unitTypes) == 3) return StackChoiceModal::kSpecialistTarget;

    const int range = weaponIntCol(attacker, weapons, "Range", 0);
    if (range >= 2) return StackChoiceModal::kFishInBarrel;

    return StackChoiceModal::kNone;
}

namespace {

// 004664c0 and 00464f70 use the same signed square for Range <= 1.
// Each caller supplies its own hex order. A lifted hex reads as zero.
double combatElevationDelta(const ScenarioMap& map, int first, int second, int weaponRange) {
    const auto* a = hexAt(map, first);
    const auto* b = hexAt(map, second);
    const double d = double(a ? a->elevGrid : 0) - double(b ? b->elevGrid : 0);
    return weaponRange > 1 ? d : std::abs(d) * d;
}

// Shared core between attackFirePowerTotal (rngTerm from a real CRT roll)
// and firePowerDeterministic (Task 11's own preview seam, added Task 10
// polish round -- team-lead's own review item: attackFirePowerTotal always
// consumes a roll, and Task 11's fire-estimate preview reusing it verbatim
// would both perturb the live rng_ stream from a non-committal preview call
// AND fold random noise into a displayed estimate). `rngTerm` is
// MULTIPLICATIVE in the real formula (`strength*term5*rngTerm*term4*term2*
// term3*term1`, unchanged below), so `attackFirePowerTotal` plugs in the
// real roll and `firePowerDeterministic` plugs in `1.0` -- literally
// "everything except rngTerm" (excluded from the product, not replaced by
// an expected value), preserving the SAME multiplication order/rounding
// for the live path as before this split. Whether Task 11's own preview
// wants an expected rngTerm folded back in is that task's own call, made
// at ITS call site, not baked into this shared core.
double firePowerCore(const BattleState& state, int attackerIdx, int defenderIdx, const SpreadTable& unitTypes,
                     const SpreadTable& weapons, const TerrFxTable& terrFx, const TransFxTable& transFx,
                     const TileInfoTable& tileInfo, const ScenarioMap& map, double rngTerm,
                     const FirePowerContext& context, int difficulty) {
    const bool isReturnFire = context.formula == FirePowerFormula::kHandToHand;
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    // Out-of-supply handling DIFFERS between the two live firepower functions
    // (Stage 7 Task 9 Wave 2, Item A -- read in full this pass):
    // FUN_004654d0 (forward round) hard-zeroes; FUN_00465830 (return-fire
    // round, 00465830:49-51) instead multiplies by `_DAT_004ea310` = 1/6
    // (raw-PE-verified this pass, sanity-checked against 3 already-known
    // constants in the same pool before trusting the new read) -- a
    // supplyless defender still fires back at reduced effect, it doesn't go
    // silent. Only the forward round hard-zeroes.
    if (attacker.supply == 0 && !isReturnFire) return 0.0;
    // `defenderIdx` is read by the return-fire gate below, by the separate
    // mode-1 cavalry cover selector, and by weapon distance. FUN_00466220's
    // own main cover term does not read its second unit argument (Stage 12 pin).
    // The param_4-gated block (Wave 5 Task R fix round 2) also needs it during
    // a return-fire call: the
    // caller's OWN calling convention (attackFirePowerTotal(state, shooterIdx,
    // attackerIdx, ..., isReturnFire=true), resolveAttack's return-fire call
    // site) puts the ORIGINAL attacking unit's index in the `defenderIdx`
    // slot when `attackerIdx`/`attacker` here is actually the defender-
    // turned-shooter -- see the block's own citation for why that matters.

    // term1 -- FUN_00466190 (fireEstimateBaseTerm, fire_terms.h has both arms): stat9 + 210 at
    // difficulty 0 (4661ae), the leader/stat sum otherwise (Stage 16 T2c, owner ruling 8a).
    const double term1 = fireEstimateBaseTerm(state, attacker, difficulty);

    const int attackerWeaponRange = weaponIntCol(attacker, weapons, "Range", 0);
    const int attackerClass = unitClassOf(attacker, unitTypes);

    // FUN_00466220, Stage 12 raw-PE pin in re/notes/combat.md: 004ea308 is
    // 0.02, while 004ea1c8=0.1 belongs to the separate cavalry block below.
    // Mode 0 always reads the shooter's terrain, selecting Prepared only when
    // attack-wide rear state is clear and the shooter is dug in. Mode 1 uses
    // Natural only for Range<1, class!=3; other shots get a factor of 1.
    // FUN_00465830 passes literal mode 1 to FUN_00466220 (0046585c..60).
    const bool modeZero = !isReturnFire && context.coverMode == FirePowerCoverMode::kPreparedOrNatural;
    const bool usePrepared = modeZero && !context.coverRearState && attacker.dugIn;
    const bool useCoverTerm = modeZero || (attackerWeaponRange < 1 && attackerClass != 3);
    double coverValue = 0.0;
    if (useCoverTerm) {
        const TerrainEffectSum coverSum = terrainEffectSum(
            attacker, unitTypes, map, tileInfo, terrFx, transFx, attacker.hexId,
            usePrepared ? &TerrFxRow::coverPrepared : &TerrFxRow::coverNatural);
        coverValue = coverSum.resolved ? coverSum.total : 0.0;
    }
    const double term2 = useCoverTerm ? 1.0 + coverValue * 0.02 : 1.0;

    // term3 -- FUN_00466350's weapon-power term, param_3==0 branch
    // (attackFirePowerTotal's own call site always passes 0): short-range
    // (Range<=1) reads the weapon's own "Power" column * 0.01; long-range
    // reads the WEAPON.TXT "0".."15" per-distance accuracy column, indexed by
    // the RAW hex distance to `defenderIdx`, RAW/UNSCALED (Wave 6 Task B [RE
    // FUN_00466350 raw disasm], `rangedWeaponPowerTerm`'s own citation has
    // the full pin -- this REPLACES the prior port's flat Power*0.01-for-
    // every-branch simplification, the root cause of the owner's "port
    // artillery produces ~1-2 casualties regardless of range; original
    // produces ~8-23 over the typical 3-6 hex window" playtest report).
    // "Range"/"Power"/"Indirect?" corpus-verified this task (team-lead's
    // guardrail 2, WEAPON.TXT's own real header names, same rigor as Full
    // Supply/Supply Cost's own corpus pin): every infantry small-arm
    // (muskets/rifles/pistols) shows Range=0, Indirect?=0; every artillery
    // piece (6#/12# Howitzer, 12# Napoleon, Coehorn/10"/13" Mortar) shows
    // Range=5-14; mortars specifically (Coehorn/10"/13") carry Indirect?=1,
    // howitzers Indirect?=2, direct-fire guns/rifles (12# Gun, 3" Ordnance
    // Rifle, James Rifle) Indirect?=0 -- exactly the real-world direct/
    // indirect split these weapon TYPES have, confirming both column
    // identities. The distance is measured to the CURRENT defender
    // (`state.units[defenderIdx].hexId`, both already in scope here) via the
    // SAME `hexDistance` withinWeaponReach (both ladders' reach rung) uses (this
    // file's own top-of-file citation) -- matching FUN_00466350's own
    // internal `FUN_00434080(attacker.currentHex, param_2.currentHex)` call,
    // param_2 being the SAME defenderIdx slot this function's own signature
    // already carries. Extracted to `rangedWeaponPowerTerm` (combat.h) --
    // fire_estimate.cpp's own weapon-power reading keeps the OLDER flat
    // `weaponPowerTerm` simplification (that file's own citation), since its
    // two callers have no live target/distance to index by at all.
    //
    // RETURN-FIRE DIVERGES (Stage 7 Task 9 Wave 2, Item A): FUN_00466350's
    // own `param_3` selects between TWO different weapon-table columns, not
    // one -- `param_3==0` (FUN_004654d0's own internal call, forward round,
    // the branch `rangedWeaponPowerTerm` above ports) reads "Power"/the
    // distance array; `param_3==1` (FUN_00465830's own internal call,
    // return-fire round, hardcoded to 1 -- 00466350:10-12) reads a
    // DIFFERENT, single, always-flat column, +0x60, immediately after
    // "Power" in WEAPON.TXT's own header order -- "HandtoHand" -- no
    // distance branch of its own at all (00466350:10-12 returns immediately).
    // A defender fighting back uses its weapon's close-combat rating, not
    // its firing power -- e.g. the Specialist's Whitworth Sniper carries
    // Power=92 but HandtoHand=35 (corpus-verified), a real, sizeable
    // difference this port's prior reuse of the forward formula missed for
    // every return-fire round.
    const double term3 = isReturnFire
                             ? weaponIntCol(attacker, weapons, "HandtoHand", 0) * 0.01
                             : rangedWeaponPowerTerm(attacker, weapons,
                                                     hexDistance(attacker.hexId, state.units[size_t(defenderIdx)].hexId));

    // 4655d5 and 4658f3 both pass shooter then target to 004664c0 (466508..46657c).
    const double term4 = 1.0 + 0.1 * combatElevationDelta(
        map, attacker.hexId, state.units[size_t(defenderIdx)].hexId, attackerWeaponRange);

    // term5 -- FUN_00466590, the shooter's defenses-this-turn discount (fire_terms.h).
    const double term5 = defensesThisTurnTerm(state, attacker, difficulty);

    // organizationStrength's third arg is CURRENT men (roster +0xbc), NOT
    // origMen (starting TOE, +0xb8) -- combat.md's Task 15 item 10 (2026-07-11
    // dyntrace: FUN_00475180/organizationStrength reads the current-men field;
    // Radford's CavBde 676->646 across combat). Divergent only for already-
    // damaged units; the same reading fire_estimate.cpp's own call already uses.
    int strength = organizationStrength(attacker.stat7, attacker.stat8, attacker.men);
    // mounted/long-range strength scale-ups -- applyMountedLongRangeScale
    // (combat.h, Stage 6 Task 11 quality-review fold-in): the SAME shared
    // helper fire_estimate.cpp's own identical block now calls too.
    //
    // RETURN-FIRE DIVERGES (Stage 7 Task 9 Wave 2, Item A): FUN_00465830 (the
    // return-fire round's own firepower function) has NO long-range/9
    // strength discount at all -- its body goes straight from
    // organizationStrength to the mounted-cavalry 0.8 check (00465830:30-33),
    // skipping the block FUN_004654d0 has right before it (004654d0:39-41).
    // Only the mounted-cavalry scale-down applies on the return-fire round.
    if (isReturnFire) {
        if (attackerClass == 5 && attacker.formation == 1) strength = roundHalfAway(strength * 0.8);
    } else {
        strength = applyMountedLongRangeScale(strength, attackerWeaponRange, attackerClass, attacker.formation);
    }

    // rngTerm -- FUN_00466490's conditional noise term, now a PARAMETER
    // (Task 10 polish round split -- see this function's own header
    // comment): `attackFirePowerTotal` plugs in a real roll,
    // `firePowerDeterministic` plugs in `1.0`. `elevGate` (the caller's own
    // param_5, gating whether this term is rolled at all) IS confirmed
    // always-1 -- raw disasm at all 8 real call sites across the four
    // `do_the_combat` wrappers (Stage 7 Task 9 Wave 2's own audit), no
    // exceptions -- so "always consumed" is the CORRECT reading, not a
    // guess. What WAS wrong (Wave 2 fix round, item #8): the term's own
    // SHAPE -- see `attackFirePowerTotal`'s own citation for the corrected
    // `(rand()%40+80)*0.01` derivation, a decompiler-mangled x87 tail, not a
    // gate-condition question. combat.md's "Task 15 fidelity backlog" item 1
    // is REFRAMED accordingly: the elevGate/always-on question is CLOSED;
    // Stage 12 now threads param_6 through FirePowerCoverMode; the other
    // historic formula gates retain their separate behavior below.
    double firePowerD = strength * term5 * rngTerm * term4 * term2 * term3 * term1;

    // The scale-down block of 004654d0 (465689..4656d4) and 00465830 (decomp :40-47), entered when the call
    // site's literal flag (F's fourth argument, H's third) is set: x0.1 for a Range > 1 shooter, x1/3 for
    // class 1 or 2, each only while the shooter is in formation 0 (465699, 4656c0, read live; #456).
    if (context.scaleDownFlag && attacker.formation == 0) {
        if (attackerWeaponRange > 1) firePowerD *= 0.1;
        if (attackerClass == 1 || attackerClass == 2) firePowerD *= (1.0 / 3.0);
    }

    // FUN_004654d0's own mode-1 cavalry block (Stage 12 raw-PE pin) reads the
    // shooter's terrain but selects Prepared with the OPPONENT's dug-in flag.
    // The HandtoHand family has no such block. Its scale is 004ea1c8=0.1.
    if (!isReturnFire && !modeZero && attackerClass == 5 && attacker.formation == 0) {
        const BattleUnit& opponent = state.units[size_t(defenderIdx)];
        const bool cavalryPrepared = !context.coverRearState && opponent.dugIn;
        const TerrainEffectSum cavalrySum = terrainEffectSum(
            attacker, unitTypes, map, tileInfo, terrFx, transFx, attacker.hexId,
            cavalryPrepared ? &TerrFxRow::coverPrepared : &TerrFxRow::coverNatural);
        const double cavalryCover = cavalrySum.resolved ? cavalrySum.total : 0.0;
        double local30 = 1.2 - (cavalryCover * 50.0 - 50.0) * 0.1;
        local30 = std::clamp(local30, 0.7, 1.3);
        firePowerD *= local30;
    }

    // Out-of-supply return-fire reduction (see this function's own top-of-
    // body citation): a supplyless shooter's return fire is scaled by
    // `_DAT_004ea310` = 1/6 rather than zeroed.
    if (isReturnFire && attacker.supply == 0) firePowerD *= (1.0 / 6.0);

    return firePowerD;
}

double rollFirePowerFactor(Rng& rng) {
    // FIX (Stage 7 Task 9 Wave 2 fix round, item #8 -- THE decompiler-mangled
    // noise term, root cause of the "casualties seem whacked" report):
    // FUN_00466490's decompiled C (`iVar1 = rng_RandCrt(); return iVar1 /
    // 0x28;`) is WRONG -- Ghidra's decompiler dropped the FPU tail entirely
    // (the SAME class of x87-stack elision this codebase's own "double k1"
    // precedent already established as a real risk, combat.md's own
    // standing caution against trusting this decompiler's float rendering).
    // Raw instruction disasm (own verification, `objdump -d -M intel
    // --start-address=0x466490 --stop-address=0x4664b8`), independently
    // re-checked at both of FUN_00466490's own real call sites (0x465659
    // inside FUN_004654d0, 0x465952 inside FUN_00465830 -- both gated on
    // `elevGate!=0`, matching the already-confirmed-always-1 reading):
    //   call 0x4df000 (rng_RandCrt)     ; eax = rand()
    //   cdq ; mov ecx,0x28 ; idiv ecx   ; edx = rand() % 40  (the REMAINDER,
    //                                     not eax the quotient -- the exact
    //                                     bug: the decompiler rendered the
    //                                     DIV's quotient as a plain C `/`,
    //                                     silently discarding the actual
    //                                     consumed register, edx)
    //   inc edx                         ; edx = (rand()%40) + 1  -> [1,40]
    //   fild dword ptr [esp]            ; load as float
    //   fadd qword ptr [0x4ea370]       ; += 79.0 (own address, raw-PE-
    //                                     verified this pass, sanity-checked
    //                                     against 3 already-known constants
    //                                     first)
    //   fmul qword ptr [0x4ea200]       ; *= 0.01 (already-confirmed k1)
    // Real term: ((rand()%40) + 1 + 79) * 0.01 = (rand()%40 + 80) * 0.01,
    // i.e. a value in [0.80, 1.19], mean ~0.995 -- a MILD ~±20% jitter
    // around 1.0, NOT `rand()/40` (an unbounded-feeling 0..819.175
    // multiplicative swing the prior reading produced, which is what made
    // firepower saturate its clamp on the overwhelming majority of rolls
    // regardless of unit size -- see the coordinator report for the full
    // Radford/Boone reconciliation this fix closes). `roll(0, 39)` matches
    // `rand()%40`'s own value range exactly (Rng::roll is inclusive).
    return (double(rng.roll(0, 39)) + 80.0) * 0.01;
}

}  // namespace

int attackFirePowerTotal(const BattleState& state, int attackerIdx, int defenderIdx,
                         const SpreadTable& unitTypes, const SpreadTable& weapons, const TerrFxTable& terrFx,
                         const TransFxTable& transFx, const TileInfoTable& tileInfo, const ScenarioMap& map,
                         Rng& rng, const FirePowerContext& context, int difficulty) {
    const double rngTerm = rollFirePowerFactor(rng);
    const double firePowerD =
        firePowerCore(state, attackerIdx, defenderIdx, unitTypes, weapons, terrFx, transFx, tileInfo, map,
                     rngTerm, context, difficulty);
    int firePower = roundHalfAway(firePowerD);
    // FUN_004654d0/00465830 round first, then cap only values above 9900.
    // There is no lower clamp in the original return tail (Stage 12 pin, re/notes/combat.md).
    firePower = std::min(firePower, 0x26ac);
    return firePower;
}

double firePowerDeterministic(const BattleState& state, int attackerIdx, int defenderIdx,
                              const SpreadTable& unitTypes, const SpreadTable& weapons, const TerrFxTable& terrFx,
                              const TransFxTable& transFx, const TileInfoTable& tileInfo, const ScenarioMap& map,
                              const FirePowerContext& context, int difficulty) {
    // Estimates use the unweighted base with a neutral random factor.
    return firePowerCore(state, attackerIdx, defenderIdx, unitTypes, weapons, terrFx, transFx, tileInfo, map,
                         1.0, context, difficulty);
}

double attackSeverity(const BattleState& state, int defenderIdx, int attackerIdx, int firePower,
                      const SpreadTable& unitTypes, const SpreadTable& weapons, const TerrFxTable& terrFx,
                      const TransFxTable& transFx, const TileInfoTable& tileInfo, const ScenarioMap& map,
                      SeverityInputs inputs) {
    const bool preparedCoverEligible = inputs.preparedCoverEligible;
    const BattleUnit& defender = state.units[size_t(defenderIdx)];
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];

    // Cover gate (Stage 6 Task 15 Batch C2, combat.md backlog item 3 RESOLVED):
    // FUN_00462700 selects Prepared cover iff `param_5==0 && param_6==0 &&
    // victim.dugIn` (combat.md's own FUN_00462700 pseudocode, line 1909). A
    // raw-disasm probe pinned the two rounds' param_5/param_6: the MAIN/forward
    // round (defender is the victim) passes 0/0 at all 6 sites (incl. 0048e740's
    // `xor ebx,ebx`), so a dug-in defender gets Prepared cover; the RETURN-FIRE
    // round (attacker is the victim) passes param_5=1 at all 4 sites, forcing
    // Natural. `preparedCoverEligible` carries that per-round bit (true = main
    // round). This is NOT rear-gated -- attackSeverity tests its own param_5/
    // param_6, not FUN_00427900's rear getter (combat.md line 1916), unlike
    // firePowerCore's separate rear-gated cover term. The prior port forced
    // Natural on BOTH rounds, under-protecting (over-killing) dug-in defenders.
    const bool prepared = preparedCoverEligible && defender.dugIn;
    const TerrainEffectSum coverSum =
        terrainEffectSum(defender, unitTypes, map, tileInfo, terrFx, transFx, defender.hexId,
                         prepared ? &TerrFxRow::coverPrepared : &TerrFxRow::coverNatural);
    int cover = coverSum.resolved ? coverSum.total : 0;
    cover = std::min(cover, 10);

    // WEAPON[attacker].+0x90 == 1 gates cover to 0 -- +0x90 is "Indirect?",
    // CONFIRMED (loader_ReadWeaponTable 00406960 case 0x12, re/notes/combat.md
    // Stage 14 T1 pins).
    // Mortar-only (== 1), deliberately NOT weaponIsIndirect's != 0 (combat.h).
    const bool weaponIndirect = weaponIntCol(attacker, weapons, "Indirect?", 0) == 1;
    if (weaponIndirect && cover > 0) cover = 0;

    // CURRENT men (roster +0xbc), not origMen -- Task 15 item 10 (see
    // firePowerCore's own citation); the ratio below is a current-strength ratio.
    const double strengthDefender = std::max(1, organizationStrength(defender.stat7, defender.stat8, defender.men));
    const double strengthAttacker = organizationStrength(attacker.stat7, attacker.stat8, attacker.men);

    const double fp = firePower;
    const double severity1 = (fp - cover * 8.0 * 0.01 * fp) / (4.0 - (10000.0 - fp) * 0.0001 * 3.0);

    const int attackerClass = unitClassOf(attacker, unitTypes);
    const int defenderClass = unitClassOf(defender, unitTypes);
    const int attackerRange = weaponIntCol(attacker, weapons, "Range", 0);
    const int defenderRange = weaponIntCol(defender, weapons, "Range", 0);
    const bool bothInfantry = attackerClass == 1 && defenderClass == 1;
    const bool bothCavalry = attackerClass == 5 && defenderClass == 5;
    const bool bothLongRange = attackerRange > 1 && defenderRange > 1;
    const bool excluded = bothInfantry || bothCavalry || bothLongRange;

    double ratio = strengthAttacker / strengthDefender;
    // Hoisted (Task 10 polish round, minor cleanup item): both branches
    // below started with the identical "(ratio+2)*0.25, clamped to 3.0"
    // scale-base -- not deliberate disasm-mirroring (the two branches are
    // mutually exclusive, `excluded` vs `attackerClass==1||5`, so this was
    // just the same expression typed twice), one local instead.
    const double scaleBase = std::min((ratio + 2.0) * 0.25, 3.0);
    double scale = 1.0;
    if (excluded) {
        scale = scaleBase;
    } else if (attackerClass == 1 || attackerClass == 5) {
        scale = scaleBase;
        if (scale > 1.0) scale *= 0.75;
    }

    // Supply-tier term: DAT_004ec18c's own "==3" gate has no named source in
    // rules/ yet -- always the default (1.0) reading.
    const double local10 = 1.0;

    double severity = local10 * scale * (severity1 * 0.0001);

    // 4629e6..462a00: 00462700 reads the victim's current combat slot.
    // 00464330 can change this before fire even for a steady roster entry.
    if (inputs.victimSlotOutcome == 1) severity *= 1.25;
    if (inputs.victimSlotOutcome == 2) severity *= 1.5;
    if (defenderRange > 1 && (attackerClass == 1 || attackerClass == 5)) severity *= 1.1;
    if (attackerClass == 3) severity *= 1.25;
    if (attackerRange > 1 && defenderRange > 1) severity *= 1.5;

    severity = std::min(severity, 0.5);
    return std::max(severity, 0.0);
}

namespace {
// 00494750's capturer: the victim's enemy (49476a cmp [esi+0xb4],1; sbb; neg).
size_t capturerOf(const BattleUnit& victim) { return victim.side == 0 ? 1 : 0; }
}  // namespace

void captureWeaponCost(BattleState& state, int unitIdx, int men, WeaponCapture mode, const SpreadTable& weapons) {
    const BattleUnit& victim = state.units[size_t(unitIdx)];
    const int cost = weaponIntCol(victim, weapons, "Weapon Cost", 0);  // W.+0x70, W = g_WeaponTable[+0x68]
    int captured = 0;
    switch (mode) {  // jump table 0x494870
        case WeaponCapture::kHalfMen: captured = cost * (men / 2); break;    // trunc (cdq; sub; sar 1)
        case WeaponCapture::kEighthMen: captured = cost * (men / 8); break;  // trunc (cdq; and edx,7; add; sar 3)
        case WeaponCapture::kMenLost: captured = cost * men; break;
    }
    state.losses.weaponCostCaptured[capturerOf(victim)] += captured;
}

int captureSupply(BattleState& state, int victimIdx, int count, const SpreadTable& weapons) {
    const BattleUnit& victim = state.units[size_t(victimIdx)];
    const WeaponSupplyInfo w = weaponSupplyInfo(victim, weapons);  // W = g_WeaponTable[+0x68]
    if (w.fullSupply <= 0) return 0;
    const int captured = w.supplyCost * victim.men * count / w.fullSupply;  // imul, imul, cdq, idiv
    state.losses.supplyCaptured[capturerOf(victim)] += captured;  // 4947a8
    state.supplyPool[capturerOf(victim)] += captured;             // 4947af
    return captured;
}

CasualtyResult applyCasualtySeverity(BattleState& state, int unitIdx, double severity, int* roleCasualties,
                                     int arrivalHexOrSentinel, bool rearAttack, const SpreadTable& unitTypes,
                                     const SpreadTable& weapons, Rng& rng) {
    BattleUnit& unit = state.units[size_t(unitIdx)];
    // CURRENT men (roster +0xbc), not origMen -- Task 15 item 10 (see
    // firePowerCore's own citation): casualties scale off current strength.
    const int strength = organizationStrength(unit.stat7, unit.stat8, unit.men);
    int menKilled = roundHalfAway(strength * severity);
    if (menKilled == 0 && strength > 1) menKilled = 1;
    // Intentional deviation: clamps menKilled to the unit's OWN remaining
    // strength before both the role accumulator and the killed/wounded
    // split below use it -- the pinned pseudocode doesn't spell out this
    // clamp explicitly, but without it a near-destroyed unit (fewer men
    // left than the formula's raw output) would report/accumulate more
    // casualties than it actually has, and `unit.men -= menKilled` below
    // would need its own separate floor-at-0 anyway. Differs from the
    // literal spec only in this edge case (multi-hit-in-one-attack or a
    // unit already reduced near zero), never in the common case.
    menKilled = std::min(menKilled, unit.men);

    if (roleCasualties) *roleCasualties += menKilled;
    unit.men = std::max(0, unit.men - menKilled);
    // Corpse-eviction fix (Wave 5 Task C, BattleState::evictUnit's own
    // citation): casualties alone reaching 0 men is a kill exactly like
    // 00498be0's trapped branch (retreat.cpp) -- the caller's own
    // `men>0 ? resolveMoraleOutcome : defenderDestroyed=true` branch already
    // treats it as one (kSurrenderDestroy), so it gets the SAME "remove from
    // the board" treatment here, at the write site, rather than depending on
    // every caller to notice and evict itself.
    if (unit.men == 0) state.evictUnit(unitIdx);

    const int killed = roundHalfAway(menKilled * 0.333333);
    const int wounded = roundHalfAway(menKilled * 0.666667);
    state.losses.killed[size_t(unit.side)] += killed;
    state.losses.wounded[size_t(unit.side)] += wounded;
    // 462b3a: 00494750(unit, men lost, 0, 4, 0) -- the clamped menKilled above, the value the role
    // accumulator gets.
    captureWeaponCost(state, unitIdx, menKilled, WeaponCapture::kMenLost, weapons);

    CasualtyResult result;
    result.menKilled = menKilled;
    // 462b46..462b63: 00462b80 rolls whenever arg 4 is 0 or 99999, whatever the casualties, so a shot that
    // kills nobody (a 0-men target included) still draws the leader roll.
    if (arrivalHexOrSentinel == 0 || arrivalHexOrSentinel == 99999) {
        const LeaderCasualtyOutcome outcome = rollLeaderCasualty(state, unitIdx, severity, rearAttack, unitTypes, rng);
        result.leaderRolled = outcome.rolled;
        result.leaderReplaced = outcome.replaced;
        result.leaderCasualty = outcome.casualty;
    }
    return result;
}

namespace {
// combat_DrlAccumulateComboMoraleAndVp's (`00462190`) outcome-class weight
// tables (combat.h's own `comboMoraleAndVp` citation has the full RE trail
// and the raw-PE constant addresses). `high` is exactly 2x `low` for the
// same outcome class -- not which SIDE the unit is on: the raw bytes show
// each write target (attacker's own global vs defender's own global)
// applies the LOW table to THAT SIDE's own data (subtracted) and the HIGH
// table to the OTHER side's own data (added) -- re-verified this pass at
// BOTH function halves after an initial (wrong) "defender table is always
// 2x attacker table" reading didn't survive a full raw-disasm cross-check
// of the second half (house habit: don't stop at one half when a
// SUBTRACT/ADD-vs-side assumption is this load-bearing).
double moraleWeightLow(CombatOutcomeKind outcome) {
    switch (outcome) {
        case CombatOutcomeKind::kRetreat: return 0.1;
        case CombatOutcomeKind::kRout: return 0.15;
        case CombatOutcomeKind::kSurrenderDestroy: return 0.2;
        case CombatOutcomeKind::kNone: return 0.0;
    }
    return 0.0;
}
double moraleWeightHigh(CombatOutcomeKind outcome) {
    switch (outcome) {
        case CombatOutcomeKind::kRetreat: return 0.2;
        case CombatOutcomeKind::kRout: return 0.3;
        case CombatOutcomeKind::kSurrenderDestroy: return 0.4;
        case CombatOutcomeKind::kNone: return 0.0;
    }
    return 0.0;
}

// combat_DrlAccumulateComboMoraleAndVp's own casualty-ratio half (W2-A
// corrected pin, combat.h's own comboMoraleAndVp citation has the full
// raw-disasm trail for why this is live, not dead as W1-B concluded):
// per-unit `round(lifetimeRatio * thisAttackCas) + thisAttackCas`, summed
// over a side's real participating units.
double moraleRatioLifetimeRatio(const CasualtyRatioInput& u) {
    return u.origMen > 0 ? double(u.origMen - u.men) / double(u.origMen) : 0.0;
}
int moraleRatioTerm(const CasualtyRatioInput& u) {
    return roundHalfAway(moraleRatioLifetimeRatio(u) * u.thisAttackCasualties) + u.thisAttackCasualties;
}
int moraleRatioSum(const std::vector<CasualtyRatioInput>& units) {
    int sum = 0;
    for (const CasualtyRatioInput& u : units) sum += moraleRatioTerm(u);
    return sum;
}
// g_FormulaSeverityDampenFactor (`004ea1f0`), the SAME raw-PE-verified 0.75
// constant `predictBreakOutcome`'s own `ratio2<=0.75` well-supported gate
// cites -- reused here for the ratio-sum half's own dampen, per
// `00462190.c:164`/`:263`.
constexpr double kMoraleRatioDampenFactor = 0.75;
}  // namespace

namespace {
// combat_DrlAccumulateComboMoraleAndVp's own VP scale (Stage 10 Task 8,
// combat.h's own comboMoraleAndVp citation): two SEPARATE raw-PE-verified
// multiplies, kept as two named constants (not folded into one) to match
// the original's own two-statement shape (`00462190.c:167-168`, attacker;
// `:268`, defender's single left-associative expression -- both evaluate
// identically, `(delta * 10.0) * 0.01`).
constexpr double kMoraleVpRawScale = 10.0;         // `_DAT_004ea1f8` @ `004ea1f8`
constexpr double kSeverityCoverScale = 0.01;       // `_g_FormulaSeverityCoverScale` @ `004ea200`
}  // namespace

CombatOutcomeKind meleeSlotOutcomeKind(int slotOutcome) {
    switch (slotOutcome) {
        case 1: return CombatOutcomeKind::kRetreat;
        case 2: return CombatOutcomeKind::kRout;
        case 5: return CombatOutcomeKind::kSurrenderDestroy;
        default: return CombatOutcomeKind::kNone;
    }
}

MoraleDelta comboMoraleAndVp(const std::vector<SlotOutcomeInput>& attackerOutcomes,
                            const std::vector<SlotOutcomeInput>& defenderOutcomes,
                            const std::vector<CasualtyRatioInput>& attackerCasualtyRatios,
                            const std::vector<CasualtyRatioInput>& defenderCasualtyRatios,
                            bool attackerDefenderSameSide) {
    // Casualty-ratio half (W2-A): each side's OWN ratioSum dampened by 0.75,
    // the OPPONENT's ratioSum added undampened -- `00462190.c:164-165`
    // (attacker write) / `:263-264` (defender write).
    const int atkRatioSum = moraleRatioSum(attackerCasualtyRatios);
    const int defRatioSum = moraleRatioSum(defenderCasualtyRatios);

    // Outcome-class half (W1-B, unchanged): the OPPONENT's own data at the
    // HIGH weight, minus this side's OWN data at the LOW weight. Each defender slot is rounded on its own
    // (462390..46240e).
    const auto weighed = [](const std::vector<SlotOutcomeInput>& slots, double (*weight)(CombatOutcomeKind)) {
        int sum = 0;
        for (const SlotOutcomeInput& slot : slots) sum += roundHalfAway(slot.men * weight(slot.outcome));
        return sum;
    };
    const int defendersHigh = weighed(defenderOutcomes, moraleWeightHigh);
    const int defendersLow = weighed(defenderOutcomes, moraleWeightLow);
    const int attackerClassAdj = defendersHigh - weighed(attackerOutcomes, moraleWeightLow);
    // NOT `-attackerClassAdj` -- the two halves are not a zero-sum pair (an
    // earlier pass here mistakenly claimed they were; both terms can be
    // positive simultaneously, e.g. a mutual engagement where both sides
    // carry a nonzero outcome class -- matching the oracle screenshot's own
    // Attacker +22 / Defender +24, not a signed opposite pair).
    const int defenderClassAdj = weighed(attackerOutcomes, moraleWeightHigh) - defendersLow;
    MoraleDelta out;
    out.attackerDelta = defRatioSum - roundHalfAway(atkRatioSum * kMoraleRatioDampenFactor) + attackerClassAdj;
    out.defenderDelta = atkRatioSum - roundHalfAway(defRatioSum * kMoraleRatioDampenFactor) + defenderClassAdj;

    // Pool/VP outputs (Task 8, combat.h's own citation has the full pin):
    // the defender pair is unconditional; the attacker pair is gated
    // `attackerDelta<0 || param_1==0` -- `param_1==0` iff the two sides
    // differ (combat.h's own `DAT_004f9ef8` pin), so the gate reduces to
    // `attackerDelta<0 || !attackerDefenderSameSide`.
    out.defenderPoolDelta = out.defenderDelta;
    out.defenderVp = roundHalfAway((out.defenderDelta * kMoraleVpRawScale) * kSeverityCoverScale);
    if (out.attackerDelta < 0 || !attackerDefenderSameSide) {
        out.attackerPoolDelta = out.attackerDelta;
        out.attackerVp = roundHalfAway((out.attackerDelta * kMoraleVpRawScale) * kSeverityCoverScale);
    }
    return out;
}

int leaderHealthRescale(int stat, int health) {
    // 0044b8f0 (44b8f0..44b90d): (health - 99) / 2 by cdq; sub; sar, then * stat, idiv 100. Both
    // divisions truncate toward zero, as C++ int division does.
    return stat * (100 + (health - 99) / 2) / 100;
}

int leaderStatInfluence(int stat, int health) { return std::clamp(leaderHealthRescale(stat, health), 1, 99); }

int unitLeaderRecordIdx(const BattleState& state, const BattleUnit& unit, LeaderPick pick) {
    // 0044aed0: the unit's own leader (44af08..44af17) unless it has an attached org
    // (roster +0xc0 != 99999, 44af19), whose commander's whole record replaces it
    // (44af25..44af54: org[+0xc4].+0x68). Re-resolved on every call, as the original
    // re-reads org +0x68: 00463600 changes commanders in play. No guard on the
    // commander; a commanderless attached org (-1 here) reads as no leader rather than
    // the own leader. 0044b220 / 0044b7a0 add the gate `side == g_CurrentPlayer || flag
    // +0x8c` (0044b220.c:28-31, 0044b805-0044b810); the flag (.LDR f13) is 0 in all
    // shipped data and its only writer, 00427f50, never runs in a battle (#368), so it is the side.
    const bool attached = unit.attachedOrgIdx >= 0 && size_t(unit.attachedOrgIdx) < state.orgs.size() &&
                          (pick == LeaderPick::kAttachedAlways || unit.side == state.currentSide);
    return attached ? state.orgs[size_t(unit.attachedOrgIdx)].commanderIdx : unit.leaderIdx;
}

double leaderInfluenceValue(const BattleState& state, const BattleUnit& unit, LeaderInfluenceSlot slot,
                            LeaderPick pick) {
    const auto rescaled = [&](int idx) {
        const LeaderState& leader = state.leaders[size_t(idx)];
        const int raw = slot == LeaderInfluenceSlot::kMoraleBlend    ? leader.u6
                        : slot == LeaderInfluenceSlot::kSeverityBias ? leader.u7
                                                                      : leader.u8;
        return leaderHealthRescale(raw, leader.health);
    };
    const int leader = unitLeaderRecordIdx(state, unit, pick);
    if (!validLeader(state, leader)) return 1.0;
    int value = rescaled(leader);
    if (state.blendCommanders && validOrg(state, unit.orgIdx)) {
        // 0044aed0 and its panel twin 0044b220. The second blend starts with
        // the first blend's result. Both signed divisions truncate towards zero.
        const bool display = pick == LeaderPick::kAttachedOwnSide;
        const int level = state.orgs[size_t(unit.orgIdx)].level;
        if (unit.hqBand && (!display || level != 0)) {
            const BattleUnit* hq = commandingHqUnit(state, unit);
            if (hq && validLeader(state, hq->leaderIdx) &&
                (hq->formation == 1 || slot == LeaderInfluenceSlot::kSeverityBias))
                value += (rescaled(hq->leaderIdx) - value) / (unit.hqBand == 1 ? 2 : 4);
        }
        const bool attached = validOrg(state, unit.attachedOrgIdx) && (!display || unit.side == state.currentSide);
        if (unit.commanderNear && !attached && (!display || level >= 2)) {
            const BattleUnit* carrier = commandingOfficerUnit(state, unit);
            if (carrier && validOrg(state, carrier->attachedOrgIdx)) {
                const int commander = state.orgs[size_t(carrier->attachedOrgIdx)].commanderIdx;
                if (validLeader(state, commander)) value += (rescaled(commander) - value) / 2;
            }
        }
    }
    return std::clamp(value, 1, 99);  // 44b197..44b209
}

int refreshUnitMorale(BattleState& state, int unitIdx, const RuleTables& tables) {
    BattleUnit& unit = state.units[size_t(unitIdx)];
    const auto& [unitTypes, weapons, map, tileInfo, terrFx, transFx] = tables;

    // Leader-blend term: the +0x68 slot (u6), already clamped to [1, 99] by
    // leaderInfluenceValue.
    const double leaderBlend = leaderInfluenceValue(state, unit, LeaderInfluenceSlot::kMoraleBlend);

    // Weighted stat-cluster average, pinned coefficients summing to 10.0
    // (combat.md's own term table).
    const int weightedAvg = roundHalfAway(0.20 * unit.stat11 + 0.15 * unit.stat10 + 0.25 * unit.stat8 +
                                          0.15 * leaderBlend + 0.25 * unit.stat7);

    // Attrition term -- the load-bearing piece for issue #16: as `men` falls
    // below `origMen`, this subtracts more from the final score, eventually
    // driving stat9 under retreatCheck's own `<2` escape hatch.
    // `origMen<=0` is a defensive fixture guard only (never happens for a
    // real unit): the ratio defaults to 1.0 (no attrition) rather than
    // dividing by zero.
    const double ratio = unit.origMen > 0 ? double(unit.men) / double(unit.origMen) : 1.0;
    const int attritionTerm = roundHalfAway((1.0 - ratio) * 25.0);

    // Terrain support: TerrFxRow::morale (TERRFX.TXT col 16 "Morale") at the
    // unit's OWN hex -- already-ported gamedata (Stage 7 Wave 8 Task H), read
    // via the SAME terrainEffectSum walk moveCost/applyRestDigInStatBuff
    // already use. Unresolved terrain contributes 0 (never invent a value).
    const TerrainEffectSum terrainSum =
        terrainEffectSum(unit, unitTypes, map, tileInfo, terrFx, transFx, unit.hexId, &TerrFxRow::morale);
    const int terrainMorale = terrainSum.resolved ? terrainSum.total : 0;

    // 004ea1d8 = 0.2. Order credits and ending-side decay are in re/notes/history.md.
    const int historyTerm = roundHalfAway(unit.historyStat * 0.2);

    // Weapon "Morale effect" term (Stage 8 W2-E, corpus-named): WEAPON.TXT
    // column 8 "Morale effect" (header row -- iso/CWG2DATA/SPREAD/WEAPON.TXT:1),
    // loader_ReadWeaponTable's (00406960) own case 7 writes it to weapon
    // record +0x64 (param_1[0x19]*4). 00467860's own read
    // (`*(int*)(*(int*)(roster.unk_0x4+0x64 [[the roster's OWN weaponId
    // field, NOT this same-numbered weapon-table offset]) * 0xdc + 100 +
    // g_WeaponTable)`) adds this raw int DIRECTLY into the final sum -- no
    // scale, no round, no gate -- so `weaponIntCol` (this file's own
    // existing WEAPON.TXT-by-header-name reader, used everywhere else in
    // this file) is used unscaled here too. Corpus range -4..+4, median 0
    // (common/obsolete infantry small arms -1..-4, e.g. the Farmer Musket's
    // own -4; standard rifles 0; rare late-war upgrades +1..+4).
    const int weaponTerm = weaponIntCol(unit, weapons, "Morale effect", 0);

    const int result =
        std::clamp(weightedAvg - attritionTerm + terrainMorale + historyTerm + weaponTerm, 1, 99);
    unit.stat9 = result;
    return result;
}

namespace {
// Shared by `chargeReadiness` and `calcAttackNumber` below -- the SAME
// `_g_FormulaAttackNumberFriendlyScale`/`_g_FormulaAttackNumberFinalScale`
// raw globals both `FUN_00465100` and `FUN_00464f70` read (combat.h's own
// citations on both functions have the full trail). Named once here rather
// than re-literaled in each formula (Stage 11 Task 3's own brief).
constexpr double kFormulaAttackNumberFriendlyScale = 0.2;  // g_FormulaAttackNumberFriendlyScale, 004ea1d8
constexpr double kFormulaAttackNumberFinalScale = 0.02;    // g_FormulaAttackNumberFinalScale, 004ea308

// The one expression of 00464f70, 00465100, 00464e00 and 004650b0:
// ((4 stat + leader slot) * 0.2 - terrain - elevation) * 0.02. Subtracting a 0 term is exact, so the
// hex-free forms round as the original's shorter sums do.
double scaledAttackNumber(double stat, double leaderSlot, double terrain, double elevation) {
    return ((stat * 4.0 + leaderSlot) * kFormulaAttackNumberFriendlyScale - terrain - elevation) *
           kFormulaAttackNumberFinalScale;
}
}  // namespace

double chargeReadiness(const BattleState& state, int unitIdx, int targetHexId, int fromHexId,
                       const SpreadTable& unitTypes, const ScenarioMap& map) {
    // Accepted for signature parity with calcAttackNumber/
    // calcAttackNumberThresholds (combat.h's own citation) -- FUN_00465100
    // itself never joins UNITTYPE.TXT; the class/formation threshold
    // selection is planCharge's own separate step (orders.cpp).
    (void)unitTypes;
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    const MapHex* targetHex = hexAt(map, targetHexId);
    const MapHex* fromHex = hexAt(map, fromHexId);
    // Never invent a value -- an unresolvable hex contributes elevation 0
    // for that side, same convention as calcAttackNumber's own elevation
    // term just below.
    const int elev = (targetHex ? targetHex->elevGrid : 0) - (fromHex ? fromHex->elevGrid : 0);
    const double u7 = leaderInfluenceValue(state, unit, LeaderInfluenceSlot::kSeverityBias);
    // abs(elev)*elev -- the SAME signed-magnitude square calcAttackNumber's
    // own elevation term uses (branchless-abs bit trick in the raw disasm),
    // not a plain abs (which would erase the delta's sign).
    const double signedSquare = std::abs(elev) * double(elev);
    return scaledAttackNumber(unit.stat7, u7, /*terrain=*/0.0, signedSquare);
}

double chargeReadinessInPlace(const BattleState& state, int unitIdx) {
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    return scaledAttackNumber(unit.stat7, leaderInfluenceValue(state, unit, LeaderInfluenceSlot::kSeverityBias),
                              0.0, 0.0);
}

double attackNumberInPlace(const BattleState& state, int unitIdx) {
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    return scaledAttackNumber(unit.stat9, leaderInfluenceValue(state, unit, LeaderInfluenceSlot::kBreakpoint),
                              0.0, 0.0);
}

namespace {
// combat_DrlCalcAttackNumber (00464f70) keyed by its param_2 HEX (Stage 14 T6,
// P-10): calcAttackNumber forwards the opponent's hex, calcAttackNumberAtHex
// (00464e50's own read) a target hex (occupied or not) and the caller's own hex -- one body, so both
// stay byte-identical. Every "opponent's hex" below is `targetHexId`.
double attackNumberCore(const BattleState& state, int unitIdx, int targetHexId, const SpreadTable& unitTypes,
                        const SpreadTable& weapons, const TerrFxTable& terrFx, const TransFxTable& transFx,
                        const TileInfoTable& tileInfo, const ScenarioMap& map, bool indirectFire,
                        int rallyRollBonus, int ownHexOverride) {
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    // friendlyCount = unit.stat9 + rallyRollBonus (param_5 -- PORTED, Stage
    // 10 T11 fix round, this file's own header citation has the full
    // raw-byte recovery: 0 at combat_DrlRetreatCheck's own call site per
    // combat.md's own pin, but the Rally ladders' own roll counter
    // elsewhere). BUG FIX (W1-A, issue: attrition
    // never breaks units): `00464f70:30`'s own raw read is
    // `g_UnitDataTable[unitIdx].unk_0x4+0x78` -- an `unk_0x4`-RELATIVE offset,
    // which (per this file's own repeated +0x4 translation, e.g.
    // retreatCheck's own `{stat7,stat9,stat8}` citation just below) is
    // ABSOLUTE roster `+0x7c` = `stat9`, NOT `+0x78` = `stat8`. This is the
    // SAME `stat9` `combat_DrlRecomputeUnitMorale`/`refreshUnitMorale` writes
    // every attack (refreshUnitMorale's own citation) -- i.e. the
    // attrition-carrying, per-attack-refreshed morale term. Reading `stat8`
    // here (a prior-round snapshot never touched by casualties) made this
    // channel of retreatCheck's own attackNumber threshold completely deaf to
    // attrition: a unit ground from 117 men to 1 kept the exact same
    // attackNumber the whole time. `stat9` is what actually falls as `men`
    // drops (refreshUnitMorale's own attrition term), letting attackNumber
    // drift downward and eventually cross retreatConstant/routConstant.
    const double friendlyCount = unit.stat9 + rallyRollBonus;
    // leaderTable stat (Stage 8 W2-D: real u8 data, the own or attached-org
    // commander's record -- combat.h's own leaderInfluenceValue citation):
    // unclamped, matching the real formula's own direct arithmetic use.
    const double leaderStat = leaderInfluenceValue(state, unit, LeaderInfluenceSlot::kBreakpoint);
    // Terrain term (Wave 3 fix, issue #23 terrain half; Wave 3 FIX ROUND,
    // spec-review correction: reads the OPPONENT's hex, not the unit's own
    // -- combat.h's own citation has the full RE trail). `00464f70:16-28`'s
    // own raw reads: `util_HexIdToColRow(param_3, ...)` resolves the UNIT's
    // own hex (param_3) into `local_14/local_8`, `util_HexIdToColRow(param_2,
    // ...)` resolves the OPPONENT's hex (param_2) into `local_10/local_c` --
    // and `state_BuildTerrainEffects(g_UnitDataTable+param_1, g_MapHexGrid +
    // local_10*100+local_c)` uses `local_10/local_c`, i.e. the OPPONENT's
    // hex, not `local_14/local_8`. Both call sites (`00463f20:66-68`
    // retreatCheck, `00464760:45-47` predictBreakOutcome) independently
    // confirm the same param_2==opponent's-currentHex/param_3==unit's-own-
    // currentHex convention, so this isn't an ambiguous call-site read -- the
    // ORIGINAL genuinely resolves this term off the OPPONENT's ground the
    // ACTING unit is fighting on, not its own. (The elevation term just below
    // correctly uses BOTH hexes -- opponent's minus unit's own -- so this is
    // a local-variable mixup isolated to the terrain term specifically,
    // between two different accumulator/grid reads in the same function; the
    // bytes are the behavior this port reproduces, not a bug to "fix
    // straight".) This is DIFFERENT from `refreshUnitMorale`'s own terrain
    // term (combat.h's own citation), which resolves at the unit's OWN hex --
    // two distinct formulas, two distinct hexes, by design-or-bug in the
    // original, both cited. `+0x38` is `TerrFxRow::morale` (TERRFX.TXT col
    // 16 "Morale") -- the SAME already-ported column and SAME
    // terrainEffectSum walk refreshUnitMorale's own terrainMorale term uses,
    // just SUBTRACTED here instead of added, and now at the OPPONENT's hex.
    // Unresolved terrain contributes 0 (never invent a value).
    const TerrainEffectSum terrainSum =
        terrainEffectSum(unit, unitTypes, map, tileInfo, terrFx, transFx, targetHexId, &TerrFxRow::morale);
    const double terrainTerm = terrainSum.resolved ? double(terrainSum.total) : 0.0;
    // 00464f70 subtracts the opponent-minus-acting delta except in mode 7.
    // 00464a70 passes its proposed attack hex before committing the approach.
    const int ownHexId = ownHexOverride >= 0 ? ownHexOverride : unit.hexId;
    const double elevationDelta = indirectFire ? 0.0 : combatElevationDelta(
        map, targetHexId, ownHexId, weaponIntCol(unit, weapons, "Range", 0));
    return scaledAttackNumber(friendlyCount, leaderStat, terrainTerm, elevationDelta);
}
}  // namespace

double calcAttackNumber(const BattleState& state, int unitIdx, int opponentIdx, const SpreadTable& unitTypes,
                        const SpreadTable& weapons, const TerrFxTable& terrFx, const TransFxTable& transFx,
                        const TileInfoTable& tileInfo, const ScenarioMap& map, bool indirectFire,
                        int rallyRollBonus, int ownHexOverride) {
    return attackNumberCore(state, unitIdx, state.units[size_t(opponentIdx)].hexId, unitTypes, weapons, terrFx,
                            transFx, tileInfo, map, indirectFire, rallyRollBonus, ownHexOverride);
}

double calcAttackNumberAtHex(const BattleState& state, int unitIdx, int targetHexId, int fromHexId,
                             const SpreadTable& unitTypes, const SpreadTable& weapons, const TerrFxTable& terrFx,
                             const TransFxTable& transFx, const TileInfoTable& tileInfo, const ScenarioMap& map) {
    // 00464e50: param_4 = 4 (not the indirect-fire mode 7), param_5 = 0, own hex = fromHexId.
    return attackNumberCore(state, unitIdx, targetHexId, unitTypes, weapons, terrFx, transFx, tileInfo, map,
                            /*indirectFire=*/false, /*rallyRollBonus=*/0, /*ownHexOverride=*/fromHexId);
}

bool attemptRally(const BattleState& state, int unitIdx, const SpreadTable& unitTypes, const SpreadTable& weapons,
                  const TerrFxTable& terrFx, const TransFxTable& transFx, const TileInfoTable& tileInfo,
                  const ScenarioMap& map, int roll) {
    const int cls = unitClassOf(state.units[size_t(unitIdx)], unitTypes);
    // FUN_00463a00's own class-keyed threshold table (combat.h's own
    // citation): {4,5,6} -> 0.95, the artillery family {7,8,9,10,11,12} ->
    // 1.1, everything else -> 1.05.
    double threshold = 1.05;
    if (cls == 4 || cls == 5 || cls == 6)
        threshold = 0.95;
    else if (cls == 7 || cls == 8 || cls == 9 || cls == 10 || cls == 11 || cls == 12)
        threshold = 1.1;

    // indirectFire=true (param_4==7) and rallyRollBonus=roll (param_5) --
    // PORTED, Stage 10 T11 fix round, this function's own header citation
    // has the raw-byte push-sequence recovery for both call shapes.
    const double attackNumber = calcAttackNumber(state, unitIdx, /*opponentIdx=*/unitIdx, unitTypes, weapons, terrFx,
                                                 transFx, tileInfo, map, /*indirectFire=*/true, /*rallyRollBonus=*/roll);
    return attackNumber > threshold;
}

MoraleOutcome routCheck(const BattleState& state, int unitIdx, int opponentIdx, const SpreadTable& unitTypes) {
    // GAP 3 CLOSED (Stage 8 W1-A fix round, spec-review correction, bug 8a,
    // combat.md Task 15 backlog). 00463df0's own full raw-disasm has THREE
    // gated parts, in order -- and (spec-review correction, raw-PE-verified)
    // parts (1)/(2) are the PRIMARY gate, not an unmodeled refinement layered
    // on top of (3): control reaches the 4:1 ratio ONLY once a unit's own
    // org stats have ALREADY fallen below a leader-derived breakpoint. A
    // healthy unit (stat7 or stat8 at/above that breakpoint) escapes via (1)
    // regardless of how outmatched it is. This commit's own first pass had
    // this backwards -- treating (1)/(2) as an unmodeled REFINEMENT and
    // defaulting them permissive, which let the ratio alone decide far too
    // often (measured against real BULL1 data: routed ~25.7% of cross-side
    // pairs a healthy unit's own real pre-checks would have protected).
    //
    //   (1) breakPoint = FUN_004677a0(unit) = round((200.0 -
    //       leaderInfluenceValue) * 0.2 - 10.0) -- `combat_DrlOrgHealthBreak
    //       Point`'s own debug string ("OrgHealthBreakPoint_unit") confirms
    //       the framing: a per-unit "how low can your org stats fall before
    //       this matters" line, LOWER for a healthier leader (raw-PE:
    //       _DAT_004ea3a0=200.0, _g_FormulaAttackNumberFriendlyScale=0.2
    //       (reused), _DAT_004ea1f8=10.0). `FUN_004677a0`'s OWN 2nd
    //       parameter (stat7 for one call site below, stat8 for the other)
    //       is used ONLY in a debug trace call, never in the arithmetic --
    //       both calls return the IDENTICAL breakPoint (00463df0:15-16).
    //       if stat7 >= breakPoint: return kStandFast   (00463df0:25-27)
    //       if stat8 >= breakPoint: return kStandFast   (00463df0:28-30)
    //   (2) combinedScore = leaderInfluenceValue (the SAME raw input
    //       breakPoint's own formula subtracts from 200) + stat9 +
    //       min(stat8-breakPoint,0) + min(stat7-breakPoint,0); if
    //       combinedScore > 89: return kStandFast (00463df0:17-24,31-34).
    //       BUG FIX (this pass): a prior reading mis-transcribed this term's
    //       own roster read as `stat8` -- `unk_0x4+0x78` is `stat9` (the SAME
    //       `+0x4` translation this file's own retreatCheck citation already
    //       establishes), not `stat8`. The two `min(...,0)` clamps are
    //       provably no-ops on the only path that reaches this line (both
    //       checks above already established stat7/stat8 < breakPoint, so
    //       each delta is already negative) -- kept for a literal read
    //       against the decompile, not because they still branch anything.
    //   (3) class-exclusion (unitType 0xb/0xc, naval/fixed) + the 4:1
    //       overwhelming-force ratio (00463df0:35-50). BUG FIX (W1-A round
    //       3, spec-review correction -- missed twice before this): the
    //       class-exclusion's own POLARITY is inverted from a naive read.
    //       The ratio-based ESCAPE (`if (ratio<=4.0) return kStandFast`) is
    //       reachable ONLY for classes OTHER than 0xb/0xc (:37-49); a
    //       naval/fixed unit skips that whole branch and falls straight
    //       through to an UNCONDITIONAL `kRout` (:50) -- excluded from the
    //       REPRIEVE, not from routing.
    //
    // 0044aed0's +0x70 is the breakpoint slot (u8), after the attachment
    // override, health rescale and any higher-difficulty blends.
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    const double leaderRaw = leaderInfluenceValue(state, unit, LeaderInfluenceSlot::kBreakpoint);
    const int breakPoint = roundHalfAway((200.0 - leaderRaw) * 0.2 - 10.0);
    if (unit.stat7 >= breakPoint) return MoraleOutcome::kStandFast;
    if (unit.stat8 >= breakPoint) return MoraleOutcome::kStandFast;

    const int deltaStat7 = std::min(unit.stat7 - breakPoint, 0);
    const int deltaStat8 = std::min(unit.stat8 - breakPoint, 0);
    const int combinedScore = int(leaderRaw) + unit.stat9 + deltaStat8 + deltaStat7;
    if (combinedScore > 89) return MoraleOutcome::kStandFast;

    // BUG FIX (Stage 8 W1-A round 3, spec-review correction -- inherited
    // from this function's own first pass and missed twice before catching
    // it here): 00463df0's own polarity is the OPPOSITE of what a naive
    // read suggests. The ratio-based ESCAPE (`if (ratio<=cap) return 0`) is
    // ONLY reachable inside the `class != 0xc && class != 0xb` branch
    // (:37-49) -- naval/fixed classes skip that whole branch and fall
    // straight through to the unconditional `return 2` (:50). They are
    // EXCLUDED FROM THE REPRIEVE, not excluded from routing: once past the
    // pre-checks above, a naval/fixed unit routs unconditionally, while
    // every OTHER class gets a chance to escape via the ratio.
    const int unitClass = unitClassOf(unit, unitTypes);
    if (isNavalClass(unitClass)) return MoraleOutcome::kRout;  // naval/fixed (0xb/0xc): no escape at all

    const BattleUnit& opponent = state.units[size_t(opponentIdx)];
    const int strengthOpponent = organizationStrength(opponent.stat7, opponent.stat8, opponent.men);
    const int hexSupport = sumTroopsInHex(state, unit.hexId);
    const double ratio = double(strengthOpponent) / double(hexSupport);
    if (ratio <= 4.0) return MoraleOutcome::kStandFast;  // _g_FormulaOutnumberedRoutRatio, combat.md's own raw-PE pin
    return MoraleOutcome::kRout;
}

// combat_DrlSumTroopsInHex (`004694d0`): trivially = the sum of
// combat_DrlEffectiveStrength(occupant) over every unit at `hexId`
// (004694d0's own decompile, raw-read this pass: a do-while over
// g_MapHexGrid[...].unitOccupancy, summing combat_DrlEffectiveStrength for
// each). combat_DrlEffectiveStrength (`00475180`) is this port's existing
// pinned `organizationStrength(stat7, stat8, men)` (already reused
// verbatim across this file -- attackFirePowerTotal/attackSeverity/
// applyCasualtySeverity/refreshUnitMorale's own citations). Shared by BOTH
// `retreatCheck`'s own org/strength ratio gate (Stage 8 W1-A gap 2) and
// `routCheck`'s own overwhelming-force ratio gate (Stage 8 W1-A gap 3,
// bug 8a) -- introduced here since gap 2 needed it first.
int sumTroopsInHex(const BattleState& state, int hexId) {
    int total = 0;
    for (int idx : state.unitsAt(hexId)) total += effectiveStrength(state.units[size_t(idx)]);
    return total;
}

namespace {
// The class modifier table 00463f20 and 00464330 share (4643d8..4644c6 / the 00463f20
// equivalent), later assignments winning; each caller adds its own base constants.
struct ThresholdModifiers {
    double rout = 0.0;
    double retreat = 0.0;
};
ThresholdModifiers classThresholdModifiers(const BattleState& state, int unitIdx, int opponentIdx,
                                           const SpreadTable& unitTypes, const SpreadTable& weapons) {
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    const int unitClass = unitClassOf(unit, unitTypes);
    double routMod = 0.0, retreatMod = 0.0;
    if (unitClass == 5) {  // Cavalry
        routMod = 0.1;
        retreatMod = 0.1;
    } else if (unitClass == 3 || unitClass == 6) {  // Specialist, Scout
        routMod = 0.2;
        retreatMod = 0.2;
    } else if (unitClass == 7) {  // Artillery
        routMod = 0.0;
        retreatMod = -0.1;
    } else if (unitClass == 9 || unitClass == 10) {  // Heavy Artillery, Heavy Mortar
        routMod = -0.1;
        retreatMod = -0.2;
    }

    const BattleUnit& opponent = state.units[size_t(opponentIdx)];
    const int opponentClass = unitClassOf(opponent, unitTypes);
    if (opponentClass == 3 && (unitClass != 2 && unitClass != 3 && unitClass != 4 && unitClass != 6)) {
        routMod = -1.0;
        retreatMod = -0.9;
    }
    const int opponentRange = weaponIntCol(opponent, weapons, "Range", 0);
    if (opponentRange < 2 && unitClass == 4) {  // HQ vs short-range attacker
        routMod = 0.0;
        retreatMod = 1.0;
    }
    return {routMod, retreatMod};
}

// 00463f20 (464107..464135) and 00464330 (46453f..46455f) test the checked unit.
bool supplyRaisesThresholds(const BattleUnit& unit) {
    return !isRouted(unit) && unit.supply <= 0;
}
}  // namespace

AttackNumberThresholds calcAttackNumberThresholds(const BattleState& state, int unitIdx, int opponentIdx,
                                                  const SpreadTable& unitTypes, const SpreadTable& weapons,
                                                  const TerrFxTable& terrFx, const TransFxTable& transFx,
                                                  const TileInfoTable& tileInfo, const ScenarioMap& map) {
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    const ThresholdModifiers mods = classThresholdModifiers(state, unitIdx, opponentIdx, unitTypes, weapons);
    AttackNumberThresholds out;
    out.routConstant = mods.rout + 0.85;
    out.retreatConstant = mods.retreat + 1.15;
    if (supplyRaisesThresholds(unit)) {
        out.routConstant += 0.05;
        out.retreatConstant += 0.05;
    }
    out.attackNumber = calcAttackNumber(state, unitIdx, opponentIdx, unitTypes, weapons, terrFx, transFx, tileInfo,
                                        map, false);
    return out;
}

namespace {
// 00465420: each occupant shoots at one supplied target in forward mode 0.
// Its integer result rounds and upper-caps each shot before summation.
int hexFirePowerAgainst(const BattleState& state, int shooterHexId, int targetIdx,
                        const SpreadTable& unitTypes, const SpreadTable& weapons,
                        const TerrFxTable& terrFx, const TransFxTable& transFx,
                        const TileInfoTable& tileInfo, const ScenarioMap& map, int difficulty, bool coverRearState) {
    int total = 0;
    FirePowerContext context;
    context.coverMode = FirePowerCoverMode::kPreparedOrNatural;
    context.coverRearState = coverRearState;
    for (int shooterIdx : state.unitsAt(shooterHexId)) {
        const double fp = firePowerDeterministic(state, shooterIdx, targetIdx, unitTypes, weapons,
                                                 terrFx, transFx, tileInfo, map, context, difficulty);
        total += std::min(roundHalfAway(fp), 0x26ac);
    }
    return total;
}
}  // namespace

namespace {
// 004654d0(shooter, target, 0, 0, 0, 1): the direct shot both morale predictors read, mode 1, no RNG,
// rounded and capped at 0x26ac.
int directFirePower(const BattleState& state, int shooterIdx, int targetIdx, const SpreadTable& unitTypes,
                    const SpreadTable& weapons, const TerrFxTable& terrFx, const TransFxTable& transFx,
                    const TileInfoTable& tileInfo, const ScenarioMap& map, int difficulty, bool coverRearState) {
    FirePowerContext context;
    context.coverMode = FirePowerCoverMode::kNaturalForMelee;
    context.coverRearState = coverRearState;
    return std::min(roundHalfAway(firePowerDeterministic(state, shooterIdx, targetIdx, unitTypes, weapons, terrFx,
                                                         transFx, tileInfo, map, context, difficulty)),
                    0x26ac);
}

// The ratio pair 00463f20 and 00464330 test for the checked unit (QUALITY-LEDGER S8-7): the opponent's
// direct shot at it over its own hex's mode-0 shots at it (> 0.5), and the opponent's strength over its
// hex's troops (> 0.75), each an x87 "strictly greater and ordered" test, so 0/0 admits. True when
// either fails. 00464760 tests the same pair from the attacker's side (predictBreakOutcome).
bool checkedUnitUnsupported(const BattleState& state, int unitIdx, int opponentIdx, const SpreadTable& unitTypes,
                            const SpreadTable& weapons, const TerrFxTable& terrFx, const TransFxTable& transFx,
                            const TileInfoTable& tileInfo, const ScenarioMap& map, int difficulty,
                            bool coverRearState) {
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    const BattleUnit& opp = state.units[size_t(opponentIdx)];
    const int fpOpponent = directFirePower(state, opponentIdx, unitIdx, unitTypes, weapons, terrFx, transFx, tileInfo,
                                           map, difficulty, coverRearState);
    const int fpHexTotal = hexFirePowerAgainst(state, unit.hexId, unitIdx, unitTypes, weapons, terrFx, transFx,
                                               tileInfo, map, difficulty, coverRearState);
    const double ratio1 = double(fpOpponent) / double(fpHexTotal);
    const double ratio2 = double(organizationStrength(opp.stat7, opp.stat8, opp.men)) /
                          double(sumTroopsInHex(state, unit.hexId));
    return ratio1 > 0.5 || ratio2 > 0.75;
}
}  // namespace

MoraleOutcome retreatCheck(const BattleState& state, int unitIdx, int opponentIdx, const SpreadTable& unitTypes,
                           const SpreadTable& weapons, const TerrFxTable& terrFx, const TransFxTable& transFx,
                           const TileInfoTable& tileInfo, const ScenarioMap& map, int difficulty,
                           bool coverRearState) {
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    // Field identity VERIFIED (Task 10 fix round, team-lead's own review
    // item): 00463f20's own raw reads are `unk_0x4+0x74/0x70/0x78`, which
    // translate to ABSOLUTE roster +0x78/+0x74/+0x7c -- stat8/stat7/stat9
    // (combat.md's own citation was written unk_0x4-relative, corrected
    // there too). {stat7, stat9, stat8} below is exactly that set; OR-chain
    // order doesn't matter for correctness.
    if (unit.stat7 < 2 || unit.stat9 < 2 || unit.stat8 < 2) return MoraleOutcome::kRout;

    // Class/opponent-keyed routConstant/retreatConstant + attackNumber
    // (Stage 8, combat.h's own calcAttackNumberThresholds citation): pulled
    // out of this function so main.cpp's --grind-unit harness can read the
    // SAME threshold band without a second copy of the class-modifier table.
    const AttackNumberThresholds th =
        calcAttackNumberThresholds(state, unitIdx, opponentIdx, unitTypes, weapons, terrFx, transFx, tileInfo, map);
    const double routConstant = th.routConstant;
    const double retreatConstant = th.retreatConstant;
    const double attackNumber = th.attackNumber;
    if (attackNumber >= retreatConstant) return MoraleOutcome::kStandFast;

    // 00463f20: the checked unit's support ratios (checkedUnitUnsupported).
    if (!checkedUnitUnsupported(state, unitIdx, opponentIdx, unitTypes, weapons, terrFx, transFx, tileInfo, map,
                                difficulty, coverRearState))
        return MoraleOutcome::kStandFast;
    if (attackNumber >= routConstant) return MoraleOutcome::kRetreat;
    return MoraleOutcome::kRout;
}

MoraleOutcome predictBreakOutcome(const BattleState& state, int attackerIdx, int defenderIdx,
                                  const SpreadTable& unitTypes, const SpreadTable& weapons,
                                  const TerrFxTable& terrFx, const TransFxTable& transFx,
                                  const TileInfoTable& tileInfo, const ScenarioMap& map, int difficulty,
                                  bool coverRearState) {
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    // Escape hatch, attacker's OWN stats (combat.h's own citation -- the
    // SAME {stat7,stat8,stat9}<2 triple retreatCheck already uses, applied
    // to the attacker here instead of "the unit being checked").
    if (attacker.stat8 < 2 || attacker.stat7 < 2 || attacker.stat9 < 2) return MoraleOutcome::kRout;

    const BattleUnit& defender = state.units[size_t(defenderIdx)];
    const int attackerClass = unitClassOf(attacker, unitTypes);
    const int defenderClass = unitClassOf(defender, unitTypes);
    double routConstant = 0.9, retreatConstant = 1.2;
    if (defenderClass == 3 && state.unitsAt(defender.hexId).size() == 1 && attackerClass != 2 &&
        attackerClass != 3 && attackerClass != 4 && attackerClass != 6) {
        routConstant = 0.1;
        retreatConstant = 0.2;
    }

    const double attackNumber =
        calcAttackNumber(state, attackerIdx, defenderIdx, unitTypes, weapons, terrFx, transFx, tileInfo, map,
                         /*indirectFire=*/false);
    if (attackNumber >= retreatConstant) return MoraleOutcome::kStandFast;

    // 00464760: defender-hex occupants shoot at the attacker in mode 0;
    // that aggregate is divided by the attacker's mode-1 shot at defender.
    const int fpDirect = directFirePower(state, attackerIdx, defenderIdx, unitTypes, weapons, terrFx, transFx, tileInfo,
                                         map, difficulty, coverRearState);
    const int fpHexTotal = hexFirePowerAgainst(state, defender.hexId, attackerIdx, unitTypes, weapons,
                                               terrFx, transFx, tileInfo, map, difficulty, coverRearState);
    const double ratio1 = double(fpHexTotal) / double(fpDirect);

    const int strengthAttacker = organizationStrength(attacker.stat7, attacker.stat8, attacker.men);
    const int hexSupport = sumTroopsInHex(state, defender.hexId);
    const double ratio2 = double(hexSupport) / double(strengthAttacker);

    const bool wellSupported = !(ratio1 > 0.5) && !(ratio2 > 0.75);
    if (attackNumber < routConstant && !wellSupported) return MoraleOutcome::kRout;
    if (wellSupported) return MoraleOutcome::kStandFast;
    return MoraleOutcome::kRetreat;
}

MoraleOutcome predictDefenderPreFire(const BattleState& state, int unitIdx, int opponentIdx, const RuleTables& t,
                                     int difficulty, bool charge, bool coverRearState) {
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    if (unit.stat8 <= 1 || unit.stat7 <= 1 || unit.stat9 <= 1) return MoraleOutcome::kRout;  // 464362..46437a
    const ThresholdModifiers mods = classThresholdModifiers(state, unitIdx, opponentIdx, t.unitTypes, t.weapons);
    double retreatThreshold = 1.2 + mods.retreat;  // 4644f5..464517
    double routThreshold = 0.9 + mods.rout;
    if (charge) {  // F (1 at both call sites) and DAT_004ee808 (464504..464532)
        retreatThreshold += 0.05;
        routThreshold += 0.05;
    }
    if (supplyRaisesThresholds(unit)) {
        retreatThreshold += 0.05;
        routThreshold += 0.05;
    }
    // 4645b2: 00464f70(U, O.hex, U.hex, 3, 0), the attack number retreatCheck reads too.
    const double attackNumber = calcAttackNumber(state, unitIdx, opponentIdx, t.unitTypes, t.weapons, t.terrFx,
                                                 t.transFx, t.tileInfo, t.map, /*indirectFire=*/false);
    if (attackNumber >= retreatThreshold) return MoraleOutcome::kStandFast;  // 4645d2..4645e4
    if (!checkedUnitUnsupported(state, unitIdx, opponentIdx, t.unitTypes, t.weapons, t.terrFx, t.transFx, t.tileInfo,
                                t.map, difficulty, coverRearState))
        return MoraleOutcome::kStandFast;
    return attackNumber < routThreshold ? MoraleOutcome::kRout : MoraleOutcome::kRetreat;  // 4646c8..464746
}

namespace {
// resolveAttack's own defender-set-fixup step, extracted (Stage 8 Task 3
// ledger item 16 -- fires because this task already touches resolveAttack):
// the choice-driven collapse region, pulled out of resolveAttack's own body
// verbatim (behavior-neutral, no logic change) so the top-level function
// reads as "snapshot occupants -> fix up the set -> resolve" rather than
// interleaving the fixup's own ~50-line citation block into the middle of
// the per-attack orchestration. Returns the (possibly reordered/collapsed)
// defender set resolveAttack's own per-defender loop, counter-battery block, and
// primaryDefenderIdx selection all key off.
//
// Defender-set fixups (Stage 7 Task 9 Wave 2, owner bug #2, read in full
// this pass off combat_DrlSetupCombatVariables, 00495ea0:26-89):
//
// 1. Slot ordering: a UNITTYPE "Stack"==2 occupant (Artillery/Horse
//    Artillery/Heavy Mortar, corpus-verified) is always sorted to the
//    SECOND slot when the hex holds exactly 2 occupants (00495ea0:37-42),
//    so the FIRST/"primary" defender (this port's own defenders[0] --
//    the return-fire shooter and the result-modal's displayed unit) is
//    the NON-artillery occupant whenever the two are stacked together.
//    This port's occupant order was arbitrary insertion order; sorted
//    here to match, since defenders[0] is behaviorally load-bearing
//    (return-fire shooter selection above, result-modal display).
// 2. Single-defender collapse: when the ATTACKER's own class==3
//    (Specialist), the original ALWAYS resolves against exactly ONE
//    defender (00495ea0:79-89, `DAT_00519e78 = 1` unconditionally), even
//    on a 2-occupant hex -- picking which one via a player-choice modal
//    when it does (combat_DrlCanWeAttack, 00491260:91-98,
//    `FUN_00483e50(0x68,3,0x276a,...)`, gated on `DAT_004f9ee8`). Wave 5
//    Task M wires that modal's own answer through as `choice`:
//    `choice==kJustArtillery` reproduces `DAT_004f9ee8==0`
//    (00495ea0:81's SWAP branch, `DAT_00519e30 = DAT_00519e34` --
//    targets the post-sort SECOND slot, the artillery occupant per
//    fixup 1 above); anything else (kJustCombat/kBothUnits/kNone)
//    reproduces 00495ea0:79-89's own no-swap branch (`DAT_00519e78 = 1`,
//    keeping slot0 -- the NON-artillery occupant), matching
//    `DAT_004f9ee8`'s own default-1 rest state (StackTargetChoice's own
//    citation, combat.h).
//
//    HISTORY (pre-Task-M rest-state note, kept for why the OLD default
//    targeted artillery): before this task, the port didn't
//    implement the modal-answer side effect at all, so the value this
//    port's own control flow actually saw was `DAT_004f9ee8`'s global's
//    RAW, never-touched .data image byte (RVA 0xf9ee8, raw-PE-verified):
//    0x00000000 -- which reads as `==0`, i.e. the SWAP-to-artillery
//    branch, purely by coincidence of that byte being zero in the
//    on-disk image, NOT because 0 is the real modal's own intended
//    default (combat_DrlCanWeAttack's own code always writes 1 FIRST,
//    unconditionally, before conditionally writing back to 0 -- a real
//    click's baseline is 1, matching kJustCombat/kBothUnits's own
//    "stays 1" default, not kJustArtillery). The modal now sets the
//    answer for humans (screen layer) and the AI passes kJustCombat
//    explicitly (ai_turn_driver.cpp) -- this UI-scope gap is closed.
//    Non-Specialist attackers keep hitting every occupant, which
//    00495ea0's own fill loop confirms is faithful for them (the owner's
//    "artillery" framing notwithstanding: the setup function gates this
//    collapse on the ATTACKER's class, not the defender's -- see this
//    file's own report for the full trail).
std::vector<int> fixupDefenderSet(const BattleState& state, int attackerIdx, int targetHexId,
                                  const SpreadTable& unitTypes, StackTargetChoice choice) {
    std::vector<int> defenders = state.unitsAt(targetHexId);  // snapshot -- unitsAt may mutate underneath

    if (defenders.size() == 2 && unitStackOf(state.units[size_t(defenders[0])], unitTypes) == 2 &&
        unitStackOf(state.units[size_t(defenders[1])], unitTypes) != 2) {
        std::swap(defenders[0], defenders[1]);
    }
    if (unitClassOf(state.units[size_t(attackerIdx)], unitTypes) == 3 && defenders.size() > 1) {
        if (choice == StackTargetChoice::kJustArtillery) defenders[0] = defenders[1];
        defenders.resize(1);
    }
    return defenders;
}

// Which sides of a ranged or short exchange had every slot outcome non-zero: the tails' 0040c920 tests
// (0048dee0 48e5aa..48e68c over the defenders; 0048e740 48f4d5..48f4fd over the defenders and
// 48f50d..48f534 over the attacker slots; #61). An empty slot list passes. The attacker slot [0x519e48]
// starts as the attacker's entry +0xac (CR 1 setup 496024/49602a; #86), so a routed attacker passes 48f51b
// even when 0048e740's attacker check (48f251) does not run. With A1 (0x519e3c, #11 ruling B) the attacker
// side passes only when both slots are non-zero (48f50d..48f534).
struct BrokenSides {
    std::vector<SlotOutcomeInput> defenderOutcomes;
    bool defenders = true;
    bool attacker = false;
    int attackerSlot = 0;  // [0x519e48] at the tail: 00462190's attacker input (46231d..46237a)
    // L18 for the counter at 48f5b3 and the break award. -1 represents 99999.
    int attackerOpponentIdx = -1;
};

// [0x4f9ee0] and [0x4f9ee4] are order-time answers (490d20..490e4d); a stale or invented flag is dropped.
bool withdrawArtilleryAnswered(const BattleState& state, int attackerIdx, const AttackOptions& opts,
                               int defenderHexId, const RuleTables& t) {
    return opts.withdrawArtillery && canWithdrawArtillery(state, attackerIdx, defenderHexId, t.unitTypes, t.weapons);
}
bool counterBatteryAnswered(const BattleState& state, int attackerIdx, const AttackOptions& opts,
                            const AttackResult& result, const RuleTables& t) {
    return result.dispatch == CombatDispatch::kRangedMutual && opts.counterBattery &&
           !withdrawArtilleryAnswered(state, attackerIdx, opts, result.defenderHexIdAtStart, t) &&
           counterBatteryCandidate(state, attackerIdx,
                                   opts.indirect ? opts.indirect->aimedHexId : result.defenderHexIdAtStart,
                                   result.defenderHexIdAtStart, t.unitTypes, t.weapons) >= 0;
}

// 0048e740's counter-battery block (48eda6..48f131; combat.md "Counter-battery question and duel"), after the
// attacker's terrain pair and supply -1 and before either side's checks. Every Range > 1 slot fires, whatever
// its men, formation or supply: the order-time gates judged one gun. `predictions` holds DO[] (0x519e40);
// `attackerSlots` / `attackerSlotOutcomes` are [0x519e38 + 4j] / [0x519e48 + 4j]: A0, then A1 when seeded.
void resolveCounterBattery(AttackStepInputs& in, int attackerHex, const std::vector<int>& defenders,
                           const std::vector<MoraleOutcome>& predictions, const std::vector<int>& attackerSlots,
                           const std::vector<int>& attackerSlotOutcomes, AttackResult& result) {
    BattleState& state = in.state;
    const RuleTables t = in.tables;
    const int attackerIdx = attackerSlots[0];
    for (size_t i = 0; i < defenders.size(); ++i) {
        const int gunIdx = defenders[i];
        const BattleUnit& gun = state.units[size_t(gunIdx)];
        if (weaponIntCol(gun, t.weapons, "Range", 0) <= 1) continue;  // 48edbe..48edea
        result.counterBatteryShots.push_back({.gunIdx = gunIdx});      // clip 00403650(D, e70, 0) at 48ee06
        // 48ee24: 004654d0(D, A0, [0x4f9ee4], 1, 1, 0).
        const FirePowerContext fire{.scaleDownFlag = true,
                                    .coverMode = FirePowerCoverMode::kPreparedOrNatural};
        // The victim terms are A0's for every slot (48ee24).
        int amount = scaleBySlotOutcome(shotFirePower(in, gunIdx, attackerIdx, fire),
                                        static_cast<int>(predictions[i]));  // 48ee31..48ee77
        const bool indirect = weaponIntCol(gun, t.weapons, "Indirect?", 0) != 0;
        for (size_t j = 0; j < attackerSlots.size(); ++j) {
            const int victimIdx = attackerSlots[j];
            const BattleUnit& victim = state.units[size_t(victimIdx)];
            // ebx: A1 starts from A0's rounded amount, since 48efde overwrites it with each slot's.
            double power = amount;
            // 48eecb reads the defender outcome array at the attacker slot's index (0x519e40 + 4j). For A1 that is
            // this attack's second defender (DO[1], 48e9cc..48e9e8); against a lone gun the original reads a cell
            // an earlier attack left, which the port reads as empty (DEVIATION #470).
            if (j < predictions.size() && predictions[j] != MoraleOutcome::kStandFast) power *= 0.5;
            power *= rangedTargetMultiplier(attackerSlots.size(), weaponIntCol(victim, t.weapons, "Range", 0),
                                            StackTargetChoice::kJustArtillery);  // 48eee6..48ef36
            if (indirect)  // 48ef3a..48efc8: LOS from the gun to the attacker's hex, the attacker slot's spotting
                power *= indirectFireMultiplier(true, victim.spotted,
                                                losUnitToHex(state, gunIdx, attackerHex, t.map, t.transFx));
            // 00462700(A, D, amount, AO, 0, 0) and 00462a60(A, frac, 1, 99999, 0, ...): Prepared cover
            // eligible, the attacker's casualties, the leader always rolled. Nothing tests the attacker's men
            // (48efcc..48f0ac): a second gun still shoots, rolls and wears an attacker the first destroyed.
            amount = roundHalfAway(power);  // 48efd6..48efde
            // A1's men-lost accumulator is 0x519e5c (48f02a); the Casualties row sums both slots.
            int slotCasualties = 0;
            const ShotResult shot = fireShot(in, gunIdx, victimIdx, amount,
                                             SeverityInputs{.victimSlotOutcome = attackerSlotOutcomes[j]},
                                             /*leaderArg=*/99999, /*leaderRearBonus=*/false, &slotCasualties);
            result.attackerCasualties += slotCasualties;
            if (j == 1) result.secondAttackerCasualties += slotCasualties;
            tallyLeaderCasualty(result, shot.casualties, /*victimIsAttacker=*/true);
            // [esp+0x1c], cleared per gun (48ee79), set on any slot's leader hit (48f078 cmp 99999 -> 48f084),
            // gates the leaderkilled clip after its slot loop (48f0c3), which is A0's for either slot (48f0d9).
            if (shot.casualties.leaderRolled) result.counterBatteryShots.back().attackerLeaderKilled = true;
            applyHotLeadStatDamage(state, victimIdx, TerrainDamageClass::kAttack, shot.severity,
                                   in.rolls);  // 48f05b / 48f070
        }
        // DEVIATION (#470): 48f0e1..48f0fa runs CR 0x1c on [0x519e38 + 4 * slot count], past the slots: the
        // stale 0x519e3c with one slot, and DO[0]'s value (0x519e40) read as a roster unit number with two. Not
        // ported. A0's and A1's own checks refresh them (48f28c).
        payOneSupply(state.units[size_t(gunIdx)]);  // 48f110..48f11e
    }
    // Presentation outcome (AttackResult::attackerOutcomeKind, secondAttackerOutcomeKind): casualties alone
    // destroyed the slot.
    for (size_t j = 0; j < attackerSlots.size(); ++j) {
        if (state.units[size_t(attackerSlots[j])].men > 0) continue;
        (j == 0 ? result.attackerOutcomeKind : result.secondAttackerOutcomeKind) = CombatOutcomeKind::kSurrenderDestroy;
    }
}

// The ranged and short exchange of resolveAttack (kShortNoReturn = 0048dee0, kRangedMutual = 0048e740),
// between its shared prologue and epilogue; the melee exchange is resolveMeleeAttack.
BrokenSides resolveFireExchange(AttackStepInputs& in, const AttackOptions& opts, int attackerIdx, int attackerHexAtStart,
                                const std::vector<int>& defenders, bool indirectLos, bool counterBattery,
                                AttackResult& result, std::vector<std::pair<int, int>>& defenderCasualtiesByIdx) {
    BattleState& state = in.state;
    const RuleTables t = in.tables;
    const int primaryDefenderIdx = defenders.empty() ? -1 : defenders[0];
    const bool shortRange = result.dispatch == CombatDispatch::kShortNoReturn;
    const bool withdraw = withdrawArtilleryAnswered(state, attackerIdx, opts, result.defenderHexIdAtStart, t);
    // The attacker slots [0x519e38 + 4j] and their outcomes [0x519e48 + 4j]: A0, then A1 when setup seeded one.
    // Each outcome starts from its unit's +0xac at CR 1 setup (496024/49602a; A1's 4960a2), as melee seeds A0
    // (MeleeExchange). The order path has no +0xac gate, so a routed (2) unit can open a ranged or short attack
    // (#86; combat.md Stage 29), and a routed stack mate is seeded 2. 0048dee0 never writes the slot; 0048e740
    // only in its check.
    std::vector<int> slotUnits{attackerIdx};
    if (in.secondAttackerIdx >= 0) slotUnits.push_back(in.secondAttackerIdx);
    std::vector<int> slotOutcomes;
    for (int idx : slotUnits) slotOutcomes.push_back(state.units[size_t(idx)].outcomeCode);
    int& attackerSlot = slotOutcomes[0];
    // 48e983..48e9b4 computes one unused defender amount per slot.
    // Only the 00466490 draw survives, before the shared forward shot.
    if (!shortRange)
        for (size_t i = 0; i < defenders.size(); ++i) rollFirePowerFactor(in.rng);

    // 48e0d1 / 48e9e8: snapshot every prediction before terrain or fire changes any unit.
    std::vector<MoraleOutcome> predictions;
    predictions.reserve(defenders.size());
    for (int idx : defenders) {
        const auto prediction = predictDefenderPreFire(state, idx, attackerIdx, t, in.rolls.difficulty,
                                                       /*charge=*/false, /*coverRearState=*/false);
        if (predictions.size() < result.defenderPreFireOutcome.size())
            result.defenderPreFireOutcome[predictions.size()] = static_cast<int>(prediction);
        predictions.push_back(prediction);
    }
    // 0048dee0 runs every defender's terrain pair 00466870/00466730(D, 3) before its forward fire
    // (48e0dc..48e112, no men test), so the shot reads the defenders after it (#70). 0048e740 runs its pair
    // after the fire, beside the hot-lead pair (below).
    if (shortRange)
        for (int defenderIdx : defenders)
            applyRoleDecrement(in, defenderIdx, TerrainDamageClass::kDefend, std::nullopt);
    // 48e129 / 48ea16 compute one forward amount against slot zero. An empty
    // scatter has no victim from which to read the firepower terms.
    int amount = defenders.empty() ? 0 : shotFirePower(in, attackerIdx, primaryDefenderIdx, {});
    if (shortRange) amount = scaleBySlotOutcome(amount, attackerSlot);  // 48e133..48e184
    // 00463840 calls 00434230(target, shooter), also for a non-adjacent shot.
    const int dir = defenders.empty() ? -1 : hexFacingDirection(result.defenderHexIdAtStart, attackerHexAtStart, t.map);
    for (size_t slot = 0; slot < defenders.size(); ++slot) {
        const int defenderIdx = defenders[slot];
        const BattleUnit& defender = state.units[size_t(defenderIdx)];
        if (defender.men <= 0) continue;
        // 48e1ed / 48ea9c classify each slot. Only Range 1 writes the attacked-from bytes.
        const auto reason = classifyAndMarkDefender(state, defenderIdx, dir, t.unitTypes, shortRange);
        if (reason == MeleeDispatchReason::kRear) result.rearAttack = true;
        // 48ea51 reloads the base amount for each long-range defender. Short
        // fire carries EDI (48e21e, 48e2ee) into the next iteration instead.
        double power = amount;
        if (reason != MeleeDispatchReason::kOrdinary) power *= 1.5;
        if (withdraw && attackUsesRangedLadder(defender, t.weapons)) power *= 0.25;  // 48eac0
        if (predictions[slot] != MoraleOutcome::kStandFast) power *= 0.5;
        if (!shortRange) {
            power *= rangedTargetMultiplier(defenders.size(), weaponIntCol(defender, t.weapons, "Range", 0), opts.choice);
            if (opts.indirect) power *= indirectFireMultiplier(opts.indirect->hit, defender.spotted, indirectLos);
        }
        const int rounded = roundHalfAway(power);
        if (shortRange) amount = rounded;
        // 48e26a / 48ec5a: the leader bonus depends only on the wrapper (#72).
        const SeverityInputs severity{.victimSlotOutcome = static_cast<int>(predictions[slot])};
        const ShotResult shot = fireShot(in, attackerIdx, defenderIdx, rounded, severity,
                                         /*leaderArg=*/0, /*leaderRearBonus=*/shortRange, &result.defenderCasualties);
        defenderCasualtiesByIdx.emplace_back(defenderIdx, shot.casualties.menKilled);
        tallyLeaderCasualty(result, shot.casualties, /*victimIsAttacker=*/false);
        // Stage 8 W3 per-attack org/health decrement, DEFENDER role (severityClass 3), in the forward step:
        // both pairs in 0048e740, hot-lead first (48ec7d/48ec92, then terrain 48ec9f/48ecac; the port runs
        // terrain first: same values, since every stat roll reseeds, only the decrement-log order differs);
        // hot-lead only in 0048dee0 (48e28f/48e2a4), whose terrain pair ran before the fire.
        if (state.units[size_t(defenderIdx)].men > 0) {
            if (shortRange)
                applyHotLeadStatDamage(state, defenderIdx, TerrainDamageClass::kDefend, shot.severity, in.rolls);
            else
                applyRoleDecrement(in, defenderIdx, TerrainDamageClass::kDefend, shot.severity);
        }
    }
    // 48ed22..48ed53 and 48e2ee..48e34d refresh after the entire volley.
    // A later leader hit can change an earlier defender's history.
    for (int idx : defenders)
        if (state.units[size_t(idx)].men > 0) refreshUnitMorale(state, idx, t);

    // Flat per-attack ammo cost (CR 0xd, AttackResult::supplyCost): after all forward fire, which reads the
    // pre-cost supply (48ea16, 48e129), and before every morale check and 00498990 (0048e740 48ed75..48ed95;
    // 0048dee0 48e365..48e385; combat.md Stage 16 T1 Q11). The checks read the attacker's supply through
    // 00463f20 (4641cc -> 4657c8) and 00465420, so a supply-1 attacker is seen with 0 (#50).
    BattleUnit& attacker = state.units[size_t(attackerIdx)];
    // Stage 8 W3 per-attack org/health decrement, ATTACKER role, terrain component only: 00466870/00466730(att,
    // 4), once in both wrappers, after all forward fire and before the flat -1 and every morale check (0048e740
    // 48ed5d/48ed6d, 0048dee0 48e34d/48e35d; #73). The defender checks read the attacker after it (routCheck's
    // ratio, checkedUnitUnsupported ratio2, the shooter strength). The attacker takes no fire before here.
    applyRoleDecrement(in, attackerIdx, TerrainDamageClass::kAttack, std::nullopt);
    if (payOneSupply(attacker)) result.supplyCost = 1;

    // 48e387..48e440 checks the whole stack before any short-range retreat.
    // A nonzero attacker seed skips only this pass. A rout replaces either prediction.
    if (shortRange && attackerSlot == 0) {
        for (size_t slot = 0; slot < defenders.size(); ++slot) {
            const int idx = defenders[slot];
            if (state.units[size_t(idx)].men > 0 &&
                checkAndApplyRout(state, idx, attackerIdx, t, in.rolls, in.rng, RoutPass::kRangedDefender))
                predictions[slot] = MoraleOutcome::kRout;
        }
    }
    // 0048e740 has no ordinary return fire (Q16): the attacker is hit only here (#11).
    if (counterBattery)
        resolveCounterBattery(in, attackerHexAtStart, defenders, predictions, slotUnits, slotOutcomes, result);
    // Port bound: a slot the duel destroyed is not checked or resolved (the original has no men test).
    std::vector<bool> slotStands;
    for (int idx : slotUnits) slotStands.push_back(state.units[size_t(idx)].men > 0);

    BrokenSides broken;
    int& attackerOpponentIdx = broken.attackerOpponentIdx;
    bool standingOpponent = false;
    if (!shortRange) {
        // L18 defaults to the last ranged defender (48e8a3..48e8e0). The last one to stand
        // replaces it and enables the attacker check (48f22c..48f251).
        for (size_t slot = 0; slot < defenders.size(); ++slot) {
            const int idx = defenders[slot];
            const auto& unit = state.units[size_t(idx)];
            const bool ranged = weaponIntCol(unit, t.weapons, "Range", 0) > 1;
            if (ranged && !standingOpponent) attackerOpponentIdx = idx;
            if (unit.men <= 0) continue;
            // 48f161 sees preceding rout-check history, before any break awards or moves.
            refreshUnitMorale(state, idx, t);
            const auto held = predictions[slot] == MoraleOutcome::kRout ? MoraleOutcome::kRout
                                                                         : MoraleOutcome::kStandFast;
            predictions[slot] = moraleCheckWithRoutStore(state, idx, attackerIdx, t, in.rolls, in.rng,
                                                        false, held, true, RoutPass::kRangedDefender);
            if (ranged && predictions[slot] == MoraleOutcome::kStandFast) {
                attackerOpponentIdx = idx;
                standingOpponent = true;
            }
        }
    }

    // The attacker check (0048e740 48f251..48f330), kRangedMutual only: it runs iff some defender has Range > 1
    // and stood (48f251), against the last such defender, for A0 and then A1 (48f25b), each after CR 0x1c on
    // that slot (48f28c) -- 00463f20 reads the checked unit's stat9 (463f66). Each starts from its seed: a
    // routCheck rout sets 2 with its store (48f2a7, 48f2be); otherwise a seeded 2 stays 2 and skips 00463f20
    // (48f30e), and any other slot takes 00463f20's result (48f323). The attacker never goes through
    // 00498be0: the rout store and 00498990 follow below.
    for (size_t j = 0; j < slotUnits.size(); ++j) {
        if (!slotStands[j] || !standingOpponent) continue;
        refreshUnitMorale(state, slotUnits[j], t);
        const auto held = slotOutcomes[j] == 2 ? MoraleOutcome::kRout : MoraleOutcome::kStandFast;
        slotOutcomes[j] = static_cast<int>(moraleCheckWithRoutStore(state, slotUnits[j], attackerOpponentIdx, t,
                                                                    in.rolls, in.rng, /*coverRearState=*/false, held,
                                                                    /*routCheckRuns=*/true, RoutPass::kRangedAttacker));
    }

    // 48f336..48f417 resolves all long slots after both sides check. Short fire
    // checks each remaining zero immediately before resolving that slot (48e470).
    for (size_t slot = 0; slot < defenders.size(); ++slot) {
        const int idx = defenders[slot];
        auto outcome = predictions[slot];
        if (shortRange && state.units[size_t(idx)].men > 0 && outcome == MoraleOutcome::kStandFast) {
            // DEVIATION (#51): keep the attacker on its real hex for the check, lift it only for movement.
            outcome = retreatCheck(state, idx, attackerIdx, t.unitTypes, t.weapons, t.terrFx, t.transFx,
                                   t.tileInfo, t.map, in.rolls.difficulty, false);
        }
        CombatOutcomeKind kind;
        if (withdraw && standingOpponent && idx == attackerOpponentIdx) {
            // 48f3dc..48f3f0. A successful voluntary move leaves slot 0 for scoring and works.
            const auto moved = resolveDefenderSlotOutcome(state, idx, 0, attackerHexAtStart,
                                                          result.defenderHexIdAtStart, t, in.rolls,
                                                          false, /*voluntaryWithdrawal=*/true);
            recordDefenderOutcome(in, result, idx, &moved.morale);
            kind = meleeSlotOutcomeKind(moved.slotOutcome);
        } else {
            kind = resolveDefenderMorale(in, result, idx, attackerIdx, attackerHexAtStart, outcome);
        }
        broken.defenderOutcomes.push_back({menHeldAtTail(in, idx), kind});
        if (kind == CombatOutcomeKind::kNone) broken.defenders = false;
    }

    // 48f42f..48f4cf, A0 then A1: a non-zero attacker slot, from the check or the seed when the check did not run.
    // The flat -1 was charged before the morale loop, so a withdrawal takes min(2, what is left). 00498990(j)
    // relocates slot j from the attacker's hex; while both slots are still on it, 004dca30 refuses the own-hex
    // probe (occupancy 2, 4dcaa5). Port bound: the original does not take an A0 the duel destroyed off the hex
    // before this, so it still counts there and A1's own-hex probe is refused; the port evicts every unit at 0
    // men when the casualties land (applyCasualtySeverity), so A1 sees occupancy 1.
    if (result.dispatch == CombatDispatch::kRangedMutual) {
        broken.attacker = true;  // 48f50d..48f534: every attacker slot non-zero
        for (size_t j = 0; j < slotUnits.size(); ++j) {
            const int unitIdx = slotUnits[j];
            const int slot = slotOutcomes[j];
            if (!slotStands[j] || slot == 0) {
                broken.attacker = false;
                continue;
            }
            BattleUnit& unit = state.units[size_t(unitIdx)];
            if (slot == 2) collapseRoutedUnit(unit);  // 48f450, 48f46c
            // 48f481..48f4b4. A seeded break can have no standing opponent.
            applyBreakLoss(state, unit, slot == 2);
            if (attackerOpponentIdx >= 0) applyBreakWin(state, state.units[size_t(attackerOpponentIdx)], slot == 2);
            // g_ComboAttackerHex: 0048e740 never lifts its attacker (Q6), so it is the unit's hex.
            const MoraleOutcomeResult morale = relocateBrokenAttacker(state, unitIdx, slot, attackerHexAtStart,
                                                                      result.defenderHexIdAtStart, t, in.rolls);
            if (j == 0) {
                result.attackerOutcomeKind = morale.kind;
                result.attackerRetreatHexId = morale.retreatHexId;
            } else {
                result.secondAttackerOutcomeKind = morale.kind;
            }
            recordAttackerOutcome(in, result, unitIdx, morale);
        }
    }
    // 0048dee0 has no attacker block, but runs 00498990(0) unconditionally (48e549..48e54c). A seed of 0 re-admits
    // the attacker on its own hex, which never fails on shipped data (#51); a seed of 1 cannot reach 0048dee0
    // (#51, Stage 29). A seeded 2 (#86) re-places it (498b19) and then runs 00497760(A, 1) (498bb4, 498bc6),
    // whose in-attack arm hands the defender's side all its supply (497d98..497dad, counter 1) after the flight.
    // No rout store (the unit is already routed) and no change to the attack's outcome kind.
    if (result.dispatch == CombatDispatch::kShortNoReturn && attackerSlot == 2) {
        const MoraleOutcomeResult morale = relocateBrokenAttacker(state, attackerIdx, attackerSlot, attackerHexAtStart,
                                                                  result.defenderHexIdAtStart, t, in.rolls);
        recordAttackerOutcome(in, result, attackerIdx, morale);
    }
    broken.attackerSlot = attackerSlot;
    return broken;
}
}  // namespace

std::vector<AttackerSlotOutcome> attackerSlotOutcomes(const AttackResult& result) {
    std::vector<AttackerSlotOutcome> out;
    const auto add = [&](int unitIdx, CombatOutcomeKind kind) {
        if (unitIdx < 0) return;
        if (kind == CombatOutcomeKind::kSurrenderDestroy) {
            out.push_back({unitIdx, kind, -1});
            return;
        }
        const auto& breaks = result.attackerBreaks;
        const auto entry = std::find_if(breaks.rbegin(), breaks.rend(), [&](const auto& b) { return b.unitIdx == unitIdx; });
        if (entry != breaks.rend()) out.push_back({unitIdx, entry->kind, entry->retreatHexId});
    };
    add(result.attackerIdx, result.attackerOutcomeKind);
    add(result.secondAttackerIdx, result.secondAttackerOutcomeKind);
    return out;
}

AttackResult resolveAttack(BattleState& state, int attackerIdx, int targetHexId, const LiveRuleTables& liveTables, Rng& rng,
                           UndoStack* undo, const AttackOptions& opts) {
    const LeaderAnswerScope leaderAnswers(state, opts.leaderReplacementAnswers);  // 0x67 (#48)
    const RuleTables tables = liveTables;
    const SpreadTable& unitTypes = tables.unitTypes;
    const SpreadTable& weapons = tables.weapons;
    const TerrFxTable& terrFx = tables.terrFx;
    const TransFxTable& transFx = tables.transFx;
    const TileInfoTable& tileInfo = tables.tileInfo;
    const ScenarioMap& map = tables.map;
    // Same-named locals as the pre-fold three trailing parameters (combat.h's
    // own AttackOptions citation): every existing reader below keeps working
    // unchanged off these, rather than a mechanical `opts.` prefix sweep of
    // the whole function body.
    const StackTargetChoice choice = opts.choice;
    AttackResult result;
    // Every stat-decrement call of this attack: its difficulty, day-phase boost and record.
    const StatRollInputs rolls{opts.eligibility.difficulty, opts.timeOfDayBonus, &result.decrementLog, &rng};
    // Stage 14 #10: an indirect order (already rolled by the caller, rollIndirectShot)
    // is legal per 00490430's ladder at its AIMED hex and resolves at its FINAL hex
    // (0048e740 reads g_ComboDefenderHex, the post-scatter hex); the ordinary gates
    // are never re-run against the final hex (it may be empty or friendly).
    const IndirectShot* const shot = opts.indirect ? &*opts.indirect : nullptr;
    if (shot && shot->aimedHexId != targetHexId) return result;  // mismatched order (AttackOptions::indirect)
    if (!attackerIndexValid(state, attackerIdx)) return result;
    // ONE ladder decides legality and precedence, before any mutation
    // (00416c10 runs 00490430 / 00491260 before it builds the command). An indirect
    // order's ladder runs at its AIMED hex; resolution runs at its final hex.
    // An accepted Charge replays rung 8 (supply minus Charge, code 6) without re-running
    // 00464a70; kArmed (00464a70 not yet run) is refused (AttackOptions).
    if (opts.eligibility.charge == ChargeIntent::kArmed) return result;
    const AttackEligibilityOptions& eligibilityOpts = opts.eligibility;
    const bool charge = opts.chargeAccepted();
    const BattleUnit& attackerBefore = state.units[size_t(attackerIdx)];
    const OrderResult legality = [&] {
        // Only the second eligibility check uses the original stat block.
        // Both 004651c0 and 00464e50 ran before march fatigue (416d70..416ddf).
        BattleUnit& mover = state.units[size_t(attackerIdx)];
        struct RestoreStats {
            BattleUnit& unit;
            ApproachStats after;
            ~RestoreStats() {
                unit.stat7 = after.org;
                unit.stat8 = after.health;
                unit.stat9 = after.morale;
            }
        } restore{mover, {mover.stat7, mover.stat8, mover.stat9}};
        if (opts.beforeApproach) {
            mover.stat7 = opts.beforeApproach->org;
            mover.stat8 = opts.beforeApproach->health;
            mover.stat9 = opts.beforeApproach->morale;
        }
        return shot ? indirectTargetEligibility(state, attackerIdx, shot->aimedHexId, unitTypes, weapons, map,
                                                tileInfo, terrFx, transFx, eligibilityOpts)
                    : attackEligibilityFrom(state, attackerIdx, attackerBefore.hexId, attackerBefore.mp, targetHexId,
                                            unitTypes, weapons, map, tileInfo, terrFx, transFx, eligibilityOpts);
    }();
    if (!legality.ok) {
        result.reason = legality.reason;
        result.refusal = legality.refusal;
        return result;
    }

    // The hex the exchange resolves at. An empty final hex (P-4: 0048e740 with
    // g_ComboDefenderCount == 0) runs the ordinary success path below with an empty
    // defender set -- no defender loop, return fire or morale checks; the attacker's
    // dug-in clear, terrain decrement, fired/moved/MP/supply and undo clear stand.
    const int resolveHexId = shot ? shot->finalHexId : targetHexId;
    result.indirect = opts.indirect;

    // Attack-time auto-formation-change (input_HandleAttackClick 00416c10:128-153,
    // orders.h/prepareAttackFormation citation): the original inserts a
    // formation-change-to-1 ('F') command before the attack ('A') command for a
    // non-cavalry, melee-range attacker that can reform and is not already in
    // formation 1 -- so an infantry unit ALWAYS fires from line, never from
    // march. It never REJECTS on formation; the only formation-driven block is
    // an unaffordable form-toggle MP cost, surfaced here as the ordinary
    // "no chance of attacking at this range" rejection. Ordered AFTER the ladder
    // (the original only inserts the 'F' command once combat_DrlCanWeAttack passes,
    // so an out-of-supply/fired/unreachable unit never reforms) and BEFORE the
    // undo clear below (an unaffordable-reform rejection leaves the prior
    // move-undo intact -- nothing was committed).
    const OrderResult prep =
        prepareAttackFormation(state, attackerIdx, tables, rolls);
    if (!prep.ok) {
        result.reason = prep.reason;
        return result;
    }

    // gameplay.md §5: attacks cannot be undone -- clears whatever the player
    // had queued, matching input_BuildAttackCommand's own non-undoable stamp
    // (combat.md's Dyntrace 2026-07-11 section).
    if (undo) undo->clear();

    // Attacking clears the ATTACKER's dug-in state (Stage 6 playtest pass 5 item
    // 4) -- but NOT for artillery-family or specialist attackers. All four live
    // attack wrappers (0048aba0:51-55, and 0048c510 / 0048dee0 / 0048e740
    // likewise) GATE the `dugInFlags = 0` at entry on the attacker's UNITTYPE
    // class column (+0x2c, the same column unitClassOf reads): the clear runs only
    // when class is NOT in {3, 7, 8, 9, 10} -- 3=Specialist, 7=Artillery, 8=Horse
    // Artillery, 9=Heavy Artillery, 10=Heavy Mortar all KEEP their entrenchment
    // while firing (they fire in place from cover and have no reform path -- Range
    // >1). Cleared here, ahead of the per-defender loop, to match the wrappers'
    // entry ordering: a NON-excluded attacker's own forward-round cover term
    // (firePowerCore's mode-0 selector uses the shooter's dug-in state) then
    // correctly sees the cleared flag if it uses mode 0; the live forward
    // mode-1 melee term reads Natural directly (Stage 12 pin),
    // while an excluded artillery attacker keeps its entrenchment for its
    // other consumers; mode-1 ranged firepower has no cover term. (A
    // move-and-attack in one click already un-dug the unit via executeMove -- but
    // only a class that CAN move-and-attack, never the Range>1 arty classes, so
    // the two paths never disagree.)
    {
        const int atkClass = unitClassOf(state.units[size_t(attackerIdx)], unitTypes);
        if (atkClass != 3 && atkClass != 7 && atkClass != 8 && atkClass != 9 && atkClass != 10)
            state.units[size_t(attackerIdx)].dugIn = false;
    }

    const int attackerHexAtStart = state.units[size_t(attackerIdx)].hexId;
    result.attackerIdx = attackerIdx;
    result.attackerHexIdAtStart = attackerHexAtStart;

    const int range = weaponIntCol(state.units[size_t(attackerIdx)], weapons, "Range", 0);
    if (range <= 0) {
        // 48ac87 checks the first occupant before the slot sort. Rear and surprise both enter 0048c510.
        const auto reason = classifyMeleeDispatch(state, attackerIdx, resolveHexId, unitTypes, weapons, true);
        result.rearAttack = reason == MeleeDispatchReason::kRear;
        result.dispatch = reason == MeleeDispatchReason::kOrdinary ? CombatDispatch::kMelee : CombatDispatch::kRearAttack;
        result.meleeReason = reason;
        result.meleeReasonOriginal = reason;  // diagnostic, kept for the log's field order
    } else {
        result.dispatch = range == 1 ? CombatDispatch::kShortNoReturn : CombatDispatch::kRangedMutual;
    }

    // Charge price is sampled before casualties: input_ApplyAttackCommand
    // reads unit-zero +0xbc at 0044d35e, debits at 0044d36c, then calls the
    // exchange wrapper at 0044d3c2. Movement/reform never change strength.
    const int chargeCost = charge &&
        isMeleeDispatch(result.dispatch)
        ? state.units[0].men * opts.chargeRolls / 5 : 0;
    // Only Range 0 can submit payload[2] == 3 (00416c10, orders.md #114).
    // Range 1 passes through the melee ladder but submits 1 at 416ed3.
    // 44d32a tests the payload before 0048aba0 can redirect to a rear attack,
    // so both ordinary and rear melee dispatches pay the price.
    //
    // Debits `moralePool[attacker.side]` by `units[0].men * opts.chargeRolls
    // / -5` (integer division, truncating toward zero -- the SAME unit-zero
    // pricing quirk `orders::planCharge`'s own citation documents: `units[0]`,
    // NOT the attacker, per the original's own never-written `DAT_005f3168`
    // BSS global always resolving to roster slot 0 in a real session) and
    // credits `units[0].historyStat += opts.chargeRolls` (`payload[8]`, the
    // SAME roll count, `0044d2b0:29-30` -- unclamped, unlike CR 0x18's own
    // `[-20,15]` clamp in exchange 2). `attacker.side`, not a raw
    // `g_CurrentPlayer` read: every reachable resolveAttack call is already
    // gated to the CURRENT side's own units by the ladder's port-only gates
    // (`attacker.side != state.currentSide` rejects first), so the two
    // reads are the same value on every real path. The pre-exchange scalar
    // above preserves original pricing.
    //
    // ORDER (Stage 28, #105): 0044d2b0 reads unit-zero +0xbc (44d35e), debits the pool (44d36c) and
    // credits unit-zero +0xd8 (44d383) before it calls the wrapper (44d3c2 call 0048aba0), so CR 1
    // setup's stat9 refresh (49618a / 49620f, #99) and every later history reader (CR 0x18's clamp in
    // exchange 2, the tail refreshes) see the credited value. Unit zero is roster slot 0
    // (DAT_005f3168 is never stored), not the charger: it reaches the refresh only when it is in the
    // attack's slots.
    if (charge && isMeleeDispatch(result.dispatch)) {
        result.charged = true;
        BattleUnit& pricingUnit = state.units[0];
        result.chargeCost = chargeCost;
        state.moralePool[size_t(state.units[size_t(attackerIdx)].side)] -= chargeCost;
        pricingUnit.historyStat += opts.chargeRolls;
    }

    // Defender-set fixups (slot ordering + Specialist single-defender
    // collapse): extracted to fixupDefenderSet, above (ledger item 16) -- see
    // that function's own citation for the full RE trail.
    std::vector<int> defenders = fixupDefenderSet(state, attackerIdx, resolveHexId, unitTypes, choice);
    result.defenderCount = int(defenders.size());

    const int primaryDefenderIdx = defenders.empty() ? -1 : defenders[0];
    result.defenderIdx = primaryDefenderIdx;
    // Snapshotted BEFORE the per-defender loop below can move (retreat) or
    // zero-out (destroy) the primary defender -- av.md's "e70", the STATIC
    // pre-combat hex the Rout/Surrender/Destroy clips use (AttackResult::
    // defenderHexIdAtStart's own citation).
    result.defenderHexIdAtStart = primaryDefenderIdx >= 0 ? state.units[size_t(primaryDefenderIdx)].hexId : -1;
    // DAT_004f9ef8 (0048e740:50-52, P-12): g_ComboDefenderUnits[0].side == the attacker's
    // side -- reachable only when an indirect miss scatters onto a friendly hex.
    result.friendlyFire = primaryDefenderIdx >= 0 &&
                          state.units[size_t(primaryDefenderIdx)].side == state.units[size_t(attackerIdx)].side;
    // comboMoraleAndVp's own casualty-ratio half (W2-A, combat.h's own citation): needs EACH real defender's
    // own this-attack casualties, not just `result.defenderCasualties`'s aggregate total.
    std::vector<std::pair<int, int>> defenderCasualtiesByIdx;  // (defenderIdx, thisAttackCasualties)
    AttackStepInputs in{state, liveTables, rng, rolls, attackerIdx, opts.testSeam, {}, {}, {}};
    // This attack's own 0x6b Yes, decided at order time (490d20..490e4d) from the state before the attack.
    const bool counterBattery = counterBatteryAnswered(state, attackerIdx, opts, result, tables);
    // 49601e..4960b8: on the Yes, when the attacker's hex holds two units, the other becomes A1 (#11 ruling B).
    // DEVIATION (#470): the original seeds A1 from [0x4f9ee4], which keeps the last ranged order's answer until
    // the next one (416c5e) -- across turns, loads and battles -- in every wrapper, melee and short included.
    // The port seeds it only from this attack's own answer.
    if (counterBattery) {
        const std::vector<int>& occupants = state.unitsAt(attackerHexAtStart);
        if (occupants.size() == 2) in.secondAttackerIdx = occupants[0] == attackerIdx ? occupants[1] : occupants[0];
    }
    // 496142..496166 clears the report counters. Each kill increments both the report and
    // the battle tally (462c8e..462ca4), so their per-attack changes give the same counts.
    const auto killedBefore = state.losses.leadersKilled;
    // CR 1 setup's stat9 refresh (#99), once per attack in all four wrappers (48ad05, 48c64f, 48dffe,
    // 48e841): 00495ea0 stores 00467860 into +0x7c for every defender slot (49618a / 49619f), then every
    // attacker slot, A0 then A1 (49620f / 496224), each just ahead of its own "before" term. No per-slot gate.
    for (int defenderIdx : defenders) refreshUnitMorale(state, defenderIdx, tables);
    refreshUnitMorale(state, attackerIdx, tables);
    if (in.secondAttackerIdx >= 0) refreshUnitMorale(state, in.secondAttackerIdx, tables);
    // The Firepower row's "before" sums: CR 1 setup, every slot, before any exchange step (4961ef, 496274).
    const FirepowerRowSums firepowerBefore = reportFirepowerSums(in, defenders);
    std::vector<int> tailDefenders = defenders;  // the wrapper tail's defender loop (melee may narrow it)
    std::optional<BrokenSides> broken;           // set by the ranged and short exchange only
    if (isMeleeDispatch(result.dispatch)) {
        MeleeContext melee{in,           opts,      meleeWrapperSpecFor(result.dispatch), attackerIdx,
                           attackerHexAtStart,     resolveHexId, defenders, result, defenderCasualtiesByIdx,
                           tailDefenders};
        resolveMeleeAttack(melee);
    } else {
        const bool indirectLos = shot && losUnitToHex(state, attackerIdx, resolveHexId, map, transFx);
        broken = resolveFireExchange(in, opts, attackerIdx, attackerHexAtStart, defenders, indirectLos,
                                     counterBattery, result, defenderCasualtiesByIdx);
    }

    BattleUnit& attacker = state.units[size_t(attackerIdx)];
    attacker.fired = true;
    attacker.movedThisHalf = true;
    // Attacking ENDS the unit's turn: the port zeroes the attacker's MP after a
    // successful attack, so a unit that fires cannot also move that half.
    // CLOSED as behaviorally faithful (owner oracle answer, 2026-07-16, Stage 7
    // Task 3): attacking with a FRESH full-MP unit in the original confirmed the
    // unit cannot move afterwards -- the port's unconditional zero reproduces the
    // observed behavior, and the former "owner-preferred deviation" label no
    // longer applies.
    //
    // RE trivia retained (mechanism, not ported here; Stage 45 ports FUN_0044a670 as
    // unitCanStillAct for the other order tails, movement.h): the original's MP write itself
    // is CONDITIONAL -- input_ApplyAttackCommand (0044d2b0:52-58) zeroes the MP
    // field (unk_0x9c+4 == record +0xa0, the same field state_ValidateMoveOrder
    // 0045bd70:34 reads as the move budget) only when FUN_0044a670 returns 0
    // ("nothing further affordable": no reform, formation change, or neighbor
    // step payable from remaining MP); input_ApplyMoveCommand:27-34 shares the
    // same gated zero as generic post-order housekeeping. NOTE the open tension:
    // that reading implies a surplus-MP attacker keeps MP, yet the observed
    // behavior is no-move-after-attack regardless -- so the original most likely
    // blocks the follow-up move through a separate post-attack state gate (e.g.
    // the fired flag or the unk_0x9c+0x10 slot below), not the MP field. The
    // port's MP=0-always collapses mechanism and behavior into one step;
    // reconciling the original's exact mechanism is NOT needed for fidelity and
    // is deliberately not pursued.
    //
    // (A SECONDARY, distinct hard-block also exists: the attacker's
    // unk_0x9c+0x10 state slot is set to 2 on a specific combat outcome
    // (0048aba0:252, gated on DAT_00519e48==2), and state_ValidateMoveOrder
    // 0045bd70:30 refuses a move outright when that slot reads 2 -- an
    // outcome-conditional block layered on top of the MP gate, not the MP zero
    // itself.)
    //
    // Done AFTER prepareAttackFormation so its reform-affordability check still
    // sees the pre-attack MP, and consistent with item-2's move-and-attack budget
    // (the move spends its MP first, then the attack zeroes the remainder).
    attacker.mp = 0;
    // CR 0x18's melee adjustment runs in resolveMeleeAttack during exchange 2 (48c006).
    // The Firepower row's "after" sums: 0048f7a0, in every tail after 00462190 and before the tail's stat9
    // refresh. The melee wrappers took theirs ahead of that refresh; 0048dee0's refresh is further down.
    const FirepowerRowSums firepowerAfter = in.firepowerAfter.value_or(reportFirepowerSums(in, defenders));
    result.attackerFirePowerDelta = firepowerAfter.attacker - firepowerBefore.attacker;
    result.defenderFirePowerDelta = firepowerAfter.defenders - firepowerBefore.defenders;

    // Men as 00462190's record copies and 0048f7a0 hold them: before the port's early zeroing of a trapped
    // defender or the 48cd74-deleted attacker (the original deletes them only at the tail, 0046c670).
    const auto aggregateMen = [&](int idx) { return menHeldAtTail(in, idx); };
    if (primaryDefenderIdx >= 0) {
        // 00462190's attacker input: for melee the final attacker SLOT outcome (0x519e48), whose
        // weights apply only to 1, 2 and 5 (task-time pin: any other value, the 48cd74 quirk's men count
        // included, weighs 0); for 0048dee0 the slot it never writes, the +0xac seed (46231d..46237a, #86);
        // 0048e740 keeps the attacker's presentation kind.
        const CombatOutcomeKind aggregateAttackerOutcome =
            isMeleeDispatch(result.dispatch)                     ? meleeSlotOutcomeKind(result.attackerSlotOutcome)
            : result.dispatch == CombatDispatch::kShortNoReturn ? meleeSlotOutcomeKind(broken->attackerSlot)
                                                                 : result.attackerOutcomeKind;
        // Casualty-ratio half's inputs (W2-A, combat.h's citation): each attacker slot's post-attack (origMen,
        // men, this attack's losses: A0's 0x519e58 is the Casualties sum less A1's 0x519e5c) plus one entry per
        // defender this loop processed.
        const int attackerMen = aggregateMen(attackerIdx);
        std::vector<SlotOutcomeInput> attackerOutcomes{{attackerMen, aggregateAttackerOutcome}};
        std::vector<CasualtyRatioInput> attackerCasualtyRatios{
            {attacker.origMen, attackerMen, result.attackerCasualties - result.secondAttackerCasualties}};
        // A1's slot (0x519e3c / 0x519e4c / 0x519e5c): 4621b0..4621f8, 46224a..4622a7, 46231d..46238c.
        if (in.secondAttackerIdx >= 0) {
            const int mateMen = aggregateMen(in.secondAttackerIdx);
            attackerOutcomes.push_back({mateMen, result.secondAttackerOutcomeKind});
            attackerCasualtyRatios.push_back(
                {state.units[size_t(in.secondAttackerIdx)].origMen, mateMen, result.secondAttackerCasualties});
        }
        std::vector<CasualtyRatioInput> defenderCasualtyRatios;
        defenderCasualtyRatios.reserve(defenderCasualtiesByIdx.size());
        for (const auto& [defIdx, defCas] : defenderCasualtiesByIdx)
            defenderCasualtyRatios.push_back({state.units[size_t(defIdx)].origMen, aggregateMen(defIdx), defCas});
        const BattleUnit& primaryDefender = state.units[size_t(primaryDefenderIdx)];
        // Side index for the pool/VP writes below (Task 7's own raw-disasm
        // pin, combat.h's own moralePool citation): the attacker's own side
        // and the FIRST stacked defender's own side (`g_ComboAttackerUnit[0]
        // .side` / `g_ComboDefenderUnits[0].side`) -- never `state.
        // currentSide` or any other candidate index. `attackerDefenderSameSide`
        // feeds `comboMoraleAndVp`'s own attacker gate (its citation has the
        // `DAT_004f9ef8` pin) -- true only on friendly fire (an indirect miss
        // scattered onto a friendly-occupied hex, P-12), false for every attack
        // on an enemy-occupied hex.
        // 462390..46240e and 46257c..462668 weigh every slot, including the second
        // defender when only that unit broke. The primary still selects the side.
        std::vector<SlotOutcomeInput> defenderOutcomes;
        if (broken) {
            defenderOutcomes = std::move(broken->defenderOutcomes);
        } else {
            for (size_t i = 0; i < defenders.size() && i < result.defenderSlotOutcome.size(); ++i)
                defenderOutcomes.push_back(
                    {aggregateMen(defenders[i]), meleeSlotOutcomeKind(result.defenderSlotOutcome[i])});
        }
        const MoraleDelta morale = comboMoraleAndVp(attackerOutcomes, defenderOutcomes,
                                                    attackerCasualtyRatios, defenderCasualtyRatios,
                                                    /*attackerDefenderSameSide=*/result.friendlyFire);
        // 00462190:166-175: g_AttackerGlobalMoraleChange (the report's Morale/VPs
        // source, 0048fb20:113 / 00429a10:108) is inside the same-side gate.
        result.attackerMoraleChange = morale.attackerPoolDelta;
        result.defenderMoraleChange = morale.defenderDelta;

        // Pool/VP writes (Task 8, combat.h's own citation): a plain "add
        // these to state" -- the gate is already resolved inside
        // comboMoraleAndVp, so no re-derivation here. awardVp (battle_state.h)
        // is the SAME vpAccrued/vpHexValue pair-write movement.cpp's own
        // hex-capture award uses.
        state.moralePool[size_t(attacker.side)] += morale.attackerPoolDelta;
        awardVp(state, attacker.side, morale.attackerVp);
        state.moralePool[size_t(primaryDefender.side)] += morale.defenderPoolDelta;
        awardVp(state, primaryDefender.side, morale.defenderVp);
    }

    // 0048f7a0 (every wrapper tail, after 00462190: 48b716, 48c30f, 48d0ae, 48dcc2, 48e562, 48f560) adds
    // the effective strength (00475180) of each slot whose +0xac is 5 to the report's Casualties counters
    // (48f87f / 48f891 defenders, the attacker loop likewise). Only the report dialogs (0048fb20,
    // 00429a10) read the counters, so the add is display-only and comes after the 00462190 ratio above.
    // The men are aggregateMen's, held until the tail as in the original.
    const auto trappedStrength = [&](int idx) {
        const BattleUnit& u = state.units[size_t(idx)];
        return u.outcomeCode == kOutcomeRemoved ? organizationStrength(u.stat7, u.stat8, aggregateMen(idx)) : 0;
    };
    for (int defenderIdx : defenders) result.defenderTrappedStrength += trappedStrength(defenderIdx);
    result.attackerTrappedStrength = trappedStrength(attackerIdx);
    if (in.secondAttackerIdx >= 0) result.attackerTrappedStrength += trappedStrength(in.secondAttackerIdx);
    result.defenderCasualties += result.defenderTrappedStrength;
    result.attackerCasualties += result.attackerTrappedStrength;

    // 0048dee0's tail stat9 refresh (48e567..48e596, #71), after 00498990, 00462190 and 0048f7a0:
    // 00496e00(0x1d, 1, ...) runs CR 0x1d on each defender whose out flag is clear (496e4b; the ranged
    // wrappers never set one), then CR 0x1c on the attacker, at their final hexes. A 0-men unit is skipped
    // (the melee tails' port bound 4). 0048e740 has no tail refresh.
    if (result.dispatch == CombatDispatch::kShortNoReturn) {
        for (int defenderIdx : defenders)
            if (state.units[size_t(defenderIdx)].men > 0) refreshUnitMorale(state, defenderIdx, tables);
        if (attacker.men > 0) refreshUnitMorale(state, attackerIdx, tables);
    }

    // The ranged tails' 0040c920 (#61): 0048dee0 48e694 after its refresh, 0048e740 48f505 / 48f53c (it has
    // no refresh). The defender hex (g_ComboDefenderHex, an indirect shot's final hex) when every defender
    // slot broke; then, 0048e740 only, the attacker's setup hex when its slot broke. 0040c920 ruins forts
    // and strips abatis on these hexes.
    if (broken && broken->defenders) captureWorks(state, liveTables.map, tileInfo, liveTables.transFx, resolveHexId);
    if (broken && broken->attacker) captureWorks(state, liveTables.map, tileInfo, liveTables.transFx, attackerHexAtStart);

    // The wrapper tails' +0xcc increment (defenses_this_turn.h), after all fire and resolution, over the
    // tail's defenders: 0048c510's exchange-2 tail (48dd0a) skips a defender whose out flag is set
    // (resolveMeleeAttack narrows tailDefenders); every other tail visits every slot.
    recordDefensesThisTurn(state, attackerIdx, tailDefenders, unitTypes, weapons);
    // The same tails' +0xd4 step (#140), over the same slots: L18 is 0048e740's, friendly fire [0x4f9ef8].
    stepCombatCounters(state, attackerIdx, tailDefenders, result.dispatch, broken ? broken->attackerOpponentIdx : -1,
                       result.friendlyFire);
    // 48f601 visits each friendly victim before the pending roster deletions.
    if (result.dispatch == CombatDispatch::kRangedMutual && result.friendlyFire) {
        for (int idx : tailDefenders) applyFriendlyFireHistory(state, state.units[size_t(idx)]);
    }
    // 0046c670 -> 00412b90 at 46c7d0. Several pending deletes share the
    // same tail, with no intervening stack reads. A lift alone is local.
    if (!state.removalsPendingThisAttack.empty()) {
        state.removalsPendingThisAttack.clear();
        state.sortStacksByRoster();
    }
    // #103: every wrapper tail selects its attacker (DAT_005e1730 = A0, then 004175e0(-1, A0): 48b8f7, 48c4f0,
    // 48d298, 48deae, 48e722, 48f738), and the selection's panel draw stores a refreshed stat9 (0044a790 ->
    // 0049de60 -> 0049d120 49d31b), after the deletions. A removed attacker always has 0 men in the port
    // (retreat.cpp, melee_resolution.cpp), so `men > 0` is the removal guard. A 0-men attacker that was not
    // removed is port bound 4 (evicted): the original would still draw and store it. The defender
    // (D0) is drawn at the next WM_PAINT, represented by the shell in finalizeAttack (#131).
    if (attacker.men > 0) refreshUnitMorale(state, attackerIdx, tables);
    result.secondAttackerIdx = in.secondAttackerIdx;
    const auto killed = [&](int side) { return state.losses.leadersKilled[size_t(side)] - killedBefore[size_t(side)]; };
    result.attackerLeadersKilled = killed(state.currentSide);
    result.defenderLeadersKilled = killed(1 - state.currentSide);
    if (isMeleeDispatch(result.dispatch)) result.attackerFinalHexId = attacker.hexId;
    result.ok = true;
    return result;
}

}  // namespace cwg2
