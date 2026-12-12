#include "rules/combat.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include "gamedata/roster.h"
#include "rules/abatis_strip.h"
#include "rules/attack_steps.h"
#include "rules/defenses_this_turn.h"
#include "rules/fire_terms.h"
#include "rules/leader_replacement.h"  // rollLeaderCasualty
#include "rules/los.h"  // losUnitToHex -- indirect resolution
#include "rules/melee_resolution.h"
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
    const bool twoDefenderStack = context.twoDefenderStack;
    const StackTargetChoice stackChoice = context.stackChoice;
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

    // term4 -- the ALREADY-PINNED elevation factor (combat.md "Fire
    // estimate" section): heightDelta between the attacker's and defender's
    // hexes. MapHex::elevGrid exists and calcAttackNumber reads it; this
    // separate firepower elevation factor remains unported and uses 1.0.
    const double term4 = 1.0;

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

    // The "param_4"-gated scale-down (Wave 5 Task R, FIX ROUND 2 --
    // RE-DERIVED from raw disasm after spec review caught the fix-round-1
    // gate's WRONG role assignment; see combat.md's own dated subsection for
    // the full trail, including objdump evidence). FUN_004654d0's block
    // (decomp/004654d0_FUN_004654d0.c:51-59) is entered when `param_4 != 0`.
    // TWELVE real call sites read this round -- eleven fit the single rule
    // below with zero exceptions; the twelfth, 0048e740:204, is the
    // documented deliberate exclusion (unported nested duel block). (Raw C
    // decomp for the eight wrapper-body calls, raw objdump disasm --
    // register-level, since the decompiler elides these functions' own
    // arguments -- for the four "round 2"/HTHCF-mode calls, which turn out to carry
    // the IDENTICAL block, keyed on ITS OWN `param_3`, decomp/
    // 00465830_FUN_00465830.c:40-47). Firer roles resolved via
    // combat_DrlSetupCombatVariables.c:53 (`DAT_00519e38 = g_AttackingUnitNum`,
    // the array at `DAT_00519e30` = the defender(s)) cross-checked against
    // FUN_004654d0/FUN_00465830's own body (`param_1`/its function's first
    // param is always the FIRER -- its weapon/class/supply are what's read):
    //   0048aba0:70  defender's shot  (round 1, non-rear) -- param_4=1
    //   0048aba0:144 attacker's shot  (round 1, non-rear) -- param_4=0
    //   0048c510:90  attacker's shot  (round 1, REAR)     -- param_4=1
    //   0048c510:173 defender's shot  (round 1, REAR)     -- param_4=1
    //   0048dee0:75  attacker's shot  (Range==1 wrapper, no return round) -- param_4=0
    //   0048e740:76  defender's shot  (Range>1 wrapper, ordinary return)  -- param_4=0
    //   0048e740:93  attacker's shot  (Range>1 wrapper, main)             -- param_4=0
    //   0048e740:204 a Range>1 DEFENDER's shot, NESTED duel/counter-fire call (own
    //     weapon Range>1 guaranteed by the enclosing `1 < ...+0x8c...` guard) -- param_4=1
    //   0048aba0 round 2 (HTHCF only, objdump @0x48b94a/0x48bbe4): defender's shot
    //     param_3=1, attacker's shot param_3=0 -- SAME pattern as round 1
    //   0048c510 round 2 (HTHCF only, objdump @0x48d385/0x48d6a5): attacker's shot
    //     (rear) param_3=1, defender's shot param_3=1 -- SAME pattern as round 1
    // Also confirmed via plain grep (Issue 1, spec review): FOUR more callers
    // outside the four wrappers -- FUN_00464760:52, FUN_00463f20:73,
    // FUN_00465420:18, FUN_00464330:79 -- each makes its OWN internal
    // FUN_004654d0 call with a literal `param_4=0`. All four are morale/
    // retreat-threshold ESTIMATE helpers the wrappers call (FUN_00464760's
    // own comparison against `DAT_00519e48`, FUN_00463f20 populating the
    // per-defender outcome code, etc.), not additional casualty-application
    // rounds -- their `param_4=0` is consistent with the rule below (none of
    // them are a defender's return shot or a rear-attack forward shot) and
    // doesn't change it; not otherwise individually traced this pass.
    //
    // Excluding the 0048e740:204 nested duel call (a distinct, unanalyzed
    // sub-mechanic -- combat.md's own dated backlog item; NOT modeled by this
    // port's firePowerCore, which has only two call contexts), every site
    // above -- round 1 AND round 2, both wrappers, both roles -- fits ONE
    // rule with zero exceptions: `param_4=1` iff the OVERALL attacking unit's
    // own weapon Range==0 AND (this shot is the defender's return fire OR
    // this shot happens during a rear attack). Until Stage 16 T5 the port derived the
    // flag from that rule here; the callers now pass each site's literal (a Range > 1
    // defender firing in a melee takes the x0.1 through the same block).
    if (context.scaleDownFlag) {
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

    // Stack-target-choice split (Wave 5 Task M, Arm A "fish in a barrel")
    // [RE FUN_0048e740:112-130, re-verified this task both by a goto-trace
    // of the decompiled C AND an independent raw x86 disassembly (capstone,
    // gamefiles/WIN95/Cwg2.exe VA 0x48eae9-0x48eb4c) -- the two agree with
    // each other]. Gated on the SAME attacker weapon Range this function
    // already computed (`attackerWeaponRange`, since this whole per-defender
    // multiplier chain only exists inside FUN_0048e740, the Range>1
    // wrapper) AND `twoDefenderStack` (the caller's own echo of
    // `DAT_00519e78==2`, true only for resolveAttack's kRangedMutual FORWARD
    // per-defender loop -- attackFirePowerTotal's own citation). Applied to
    // THIS defender's own weapon Range (`defenderWeaponRange`) BEFORE the
    // final round+clamp (attackFirePowerTotal's own citation) -- matching
    // the original's exact op-order: `local_20` (== firePowerD here)
    // accumulates every multiplicative term including this one, then a
    // SINGLE `FUN_00475250` round happens right before attackSeverity.
    //
    // `stackChoice==kJustArtillery` reproduces `DAT_004f9ee8==0`; anything
    // else (kBothUnits/kJustCombat/kNone) reproduces the flag's own
    // default-1 reading -- one boolean test suffices because "Just
    // Artillery" is the ONLY value that ever flips the shared flag off its
    // default in EITHER dialog (StackTargetChoice's own citation).
    // Constants raw-PE-verified this task (file 0xe8e78/0xe8ea0/0xe8ea8):
    //   Just Artillery: Range>=2 defender x1.25 (_DAT_004ea4a0), Range<2
    //     defender x0.25 (_DAT_004ea478) -- concentrate fire on the battery,
    //     all but spare the other occupant.
    //   Both Units (the AI/no-click default): x0.75 (_DAT_004ea4a8) applied
    //     to BOTH defenders UNIFORMLY, regardless of range -- own disasm
    //     correction, CONFIRMED by the team lead after independent review:
    //     an early brief read the Range<2 defender as untouched (x1.0)
    //     under Both Units; the real jump targets (0x48eb12's `cmp
    //     [519e78],2 / jne 0x48eb50` falls through, on a match, straight
    //     into the SAME 0x48eb31 gate the Range>=2 arm reaches via its own
    //     `cmp ebp,1 / jg 0x48eb31`) show the Range<2 arm reaching the 0.75
    //     multiply unconditional on range -- both a goto-trace of the
    //     decompiled C and the raw disasm agree on this, independently. See
    //     re/notes/combat.md's own "Wave 5 Task M" section for the full
    //     writeup (trigger conditions, the shared DAT_004f9ee8 flag, the
    //     button-table corroboration) -- this is the authoritative record so
    //     the x1.0 misreading can't resurface.
    if (twoDefenderStack && attackerWeaponRange >= 2) {
        const bool justArtillery = stackChoice == StackTargetChoice::kJustArtillery;
        const int defenderWeaponRange = weaponIntCol(state.units[size_t(defenderIdx)], weapons, "Range", 0);
        if (defenderWeaponRange >= 2) {
            firePowerD *= justArtillery ? 1.25 : 0.75;
        } else {
            firePowerD *= justArtillery ? 0.25 : 0.75;
        }
    }
    // 0048e740:136-155 indirect multiplier (Stage 14 #10): 1.0 except on an
    // indirect attack's forward shot (FirePowerContext's own citation).
    firePowerD *= context.indirectFireMultiplier;

    return firePowerD;
}

}  // namespace

int attackFirePowerTotal(const BattleState& state, int attackerIdx, int defenderIdx,
                         const SpreadTable& unitTypes, const SpreadTable& weapons, const TerrFxTable& terrFx,
                         const TransFxTable& transFx, const TileInfoTable& tileInfo, const ScenarioMap& map,
                         Rng& rng, const FirePowerContext& context, int difficulty) {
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
    const double rngTerm = (double(rng.roll(0, 39)) + 80.0) * 0.01;
    const double firePowerD =
        firePowerCore(state, attackerIdx, defenderIdx, unitTypes, weapons, terrFx, transFx, tileInfo, map,
                     rngTerm, context, difficulty);
    int firePower = roundHalfAway(firePowerD);
    // FUN_004654d0/00465830 round first, then cap only values above 9900.
    // Valid roster data produces nonnegative firepower; no lower clamp is in
    // the original return tail (Stage 12 pin, re/notes/combat.md).
    firePower = std::min(firePower, 0x26ac);
    return firePower;
}

double firePowerDeterministic(const BattleState& state, int attackerIdx, int defenderIdx,
                              const SpreadTable& unitTypes, const SpreadTable& weapons, const TerrFxTable& terrFx,
                              const TransFxTable& transFx, const TileInfoTable& tileInfo, const ScenarioMap& map,
                              const FirePowerContext& context, int difficulty) {
    // Current deterministic callers use the no-op stack choice (false/kNone);
    // the context keeps that choice explicit without consuming RNG.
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

    // weaponTypeFlag multipliers (FUN_00462700's own param_4): DELETED as a
    // fabrication (Stage 6 Task 15 Batch C1, combat.md backlog item 2 RESOLVED).
    // A raw-disasm probe recovered from the MACHINE BYTES that param_4 is NOT
    // weapon-derived: it is the VICTIM's roster field +0xac, a per-unit STATE
    // code (0=active, 2=retreated, 3=killed, 5=destroyed), loaded plainly
    // (`mov eax,[ecx+0xac]` at 0x495fd8/0x496024, pushed as param_4 at
    // 0x48ae83; all 12 `call 0x462700` sites pass the victim's +0xac). Nothing
    // writes +0xac==1, and +0xac is not a UDT column, so it is 0 at battle
    // start -> the original's `if(param_4==1) *1.25` and the (victim-already-
    // state-2-only) `*1.5` are DORMANT in normal play. The port had INVENTED a
    // Range-derived flag (melee->0/medium->1/long->2) firing *1.25/*1.5 on
    // every ranged attack -- pure casualty inflation with no original basis.
    // Removed. The class/range multipliers below ARE genuinely recovered
    // (combat.md's FUN_00462700 pseudocode, lines 1965/1968/1969) and kept:
    // *1.1 when the DEFENDER is long-range and the attacker is infantry/cavalry;
    // *1.25 for a class-3 (Specialist) attacker; *1.5 when BOTH weapons are
    // long-range -- all keyed off real UNITTYPE/WEAPON columns.
    // REVIVED (Stage 16 T5): param_4 is the victim's SLOT outcome in the wrappers (the 0x519e40.. /
    // 0x519e48.. cells, seeded from +0xac and overwritten by 00464330 / the attacker ratchet), so x1.25 for
    // 1 and x1.5 for 2 (4629e6..462a00, 004ea250 / 004ea258) are live in melee; capture-confirmed by a5
    // (oracle-fit F2: the defender's loss is exact only with x1.25 for its pre-fire 1).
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
    // Intentional deviation: gated on `menKilled > 0` in addition to the
    // pinned `arrivalHexOrSentinel` check -- the original always calls
    // combat_DrlRollLeaderCasualty when the sentinel gate passes, rolling
    // even a zero-severity hit's own (tiny but nonzero) wound chance; this
    // port skips the roll entirely when the hit did no damage at all, an
    // RNG-call-count difference that doesn't change any OUTCOME a test can
    // observe (a zero-casualty "attack" rolling a near-impossible leader
    // wound isn't behaviorally distinguishable from not rolling), but
    // DOES consume one fewer Rng draw than the original at that exact
    // input -- flagged for anyone cross-referencing RNG call counts against
    // a live trace.
    if ((arrivalHexOrSentinel == 0 || arrivalHexOrSentinel == 99999) && menKilled > 0) {
        const LeaderCasualtyOutcome outcome = rollLeaderCasualty(state, unitIdx, severity, rearAttack, unitTypes, rng);
        result.leaderRolled = outcome.rolled;
        result.leaderReplaced = outcome.replaced;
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

MoraleDelta comboMoraleAndVp(int attackerMen, CombatOutcomeKind attackerOutcome,
                            const std::vector<DefenderOutcomeInput>& defenderOutcomes,
                            const CasualtyRatioInput& attackerCasualtyRatio,
                            const std::vector<CasualtyRatioInput>& defenderCasualtyRatios,
                            bool attackerDefenderSameSide) {
    // Casualty-ratio half (W2-A): each side's OWN ratioSum dampened by 0.75,
    // the OPPONENT's ratioSum added undampened -- `00462190.c:164-165`
    // (attacker write) / `:263-264` (defender write).
    const int atkRatioSum = moraleRatioTerm(attackerCasualtyRatio);
    const int defRatioSum = moraleRatioSum(defenderCasualtyRatios);

    // Outcome-class half (W1-B, unchanged): the OPPONENT's own data at the
    // HIGH weight, minus this side's OWN data at the LOW weight. Each defender slot is rounded on its own
    // (462390..46240e).
    int defendersHigh = 0, defendersLow = 0;
    for (const DefenderOutcomeInput& d : defenderOutcomes) {
        defendersHigh += roundHalfAway(d.men * moraleWeightHigh(d.outcome));
        defendersLow += roundHalfAway(d.men * moraleWeightLow(d.outcome));
    }
    const int attackerClassAdj = defendersHigh - roundHalfAway(attackerMen * moraleWeightLow(attackerOutcome));
    // NOT `-attackerClassAdj` -- the two halves are not a zero-sum pair (an
    // earlier pass here mistakenly claimed they were; both terms can be
    // positive simultaneously, e.g. a mutual engagement where both sides
    // carry a nonzero outcome class -- matching the oracle screenshot's own
    // Attacker +22 / Defender +24, not a signed opposite pair).
    const int defenderClassAdj = roundHalfAway(attackerMen * moraleWeightHigh(attackerOutcome)) - defendersLow;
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
    // shipped data and written only by the unported 00427f50, so it reduces to the side.
    const bool attached = unit.attachedOrgIdx >= 0 && size_t(unit.attachedOrgIdx) < state.orgs.size() &&
                          (pick == LeaderPick::kAttachedAlways || unit.side == state.currentSide);
    return attached ? state.orgs[size_t(unit.attachedOrgIdx)].commanderIdx : unit.leaderIdx;
}

double leaderInfluenceValue(const BattleState& state, const BattleUnit& unit, LeaderInfluenceSlot slot) {
    // 0044aed0: u6 feeds +0x68, u7 +0x6c, u8 +0x70 (combat.h's citation has the slot
    // mapping). The record is unitLeaderRecordIdx's kAttachedAlways pick. A unit
    // without a resolved leader reads 0 before the clamp.
    // Order (44aef7..44b209): copy, attached override, rescale of the copied record by its
    // own health (44af63 -> 0044b8b0, unconditional, once), blends, clamp. The rescale acts
    // on the copy: the stored record keeps its raw u6/u7/u8.
    // Not ported (port bound): the difficulty != 0 neighbouring-echelon blends
    // (44af7e..44b0a3, 44b0c7..44b191), which sit between the rescale and the clamp.
    const int leaderIdx = unitLeaderRecordIdx(state, unit, LeaderPick::kAttachedAlways);
    if (leaderIdx < 0 || size_t(leaderIdx) >= state.leaders.size()) return 1.0;  // 0 -> clamp
    const LeaderState& leader = state.leaders[size_t(leaderIdx)];
    const int raw = slot == LeaderInfluenceSlot::kMoraleBlend    ? leader.u6
                    : slot == LeaderInfluenceSlot::kSeverityBias ? leader.u7
                                                                  : leader.u8;
    // 44b197..44b209: every slot is clamped to [1, 99] before any reader sees it.
    return double(leaderStatInfluence(raw, leader.health));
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

    // historyStat term -- LIVE (combat.h's own `historyTerm` citation): all
    // three of the roster slot's known live writers are ported (CR 0x18's
    // attacker-rout-in-melee accumulator; the manual Rally 'Y'/'B' pair;
    // and, as of Stage 11 Task 4, the Charge attack option). `004ea1d8` =
    // 0.2, raw-PE verified (double, bytes `9a 99 99 99 99 99 c9 3f`).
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
    // elevationDelta (Stage 10 Task 6, issue #23 elevation half; closes the
    // gap #17 tracked). `00464f70:16-22`'s own raw reads: `param_3` (the
    // ACTING unit's own hex) resolves into `local_14/local_8`, `param_2`
    // (the OPPONENT's hex) into `local_10/local_c`; `uVar3 = opponent.+0x38 -
    // ownHex.+0x38` (SAME hex-record `+0x38` field as `MapHex::elevGrid`,
    // Task 1's static pin -- `combat_FireEstimateElevationFactor`/
    // `004664c0`'s own elevGrid[hex] read and the climb-penalty step 7 in
    // `movement.cpp:379` both confirm this is the same field), zeroed when
    // `param_4==7` (this port's `indirectFire` flag -- the indirect-fire
    // mode gets no facing/elevation penalty). An unresolvable hex (should
    // not happen for a live battle hex, but `hexAt` can return null for a
    // synthetic/out-of-range fixture) is treated as elevation 0 for that
    // side, matching every other `terrainEffectSum` caller's "never invent a
    // value" convention -- DISCLOSED here since this is the one place in
    // this function that reads `map` directly rather than through
    // `terrainEffectSum`.
    // `ownHexOverride` (Stage 11 Task 3, combat.h's own citation): -1 (every
    // pre-existing caller) means "use the unit's own LIVE hexId", exactly
    // the prior behavior; `planCharge` passes the attack-FROM hex instead
    // (`00464a70:16,45`'s own `param_3`), since a Charge plan evaluates the
    // elevation term for a hex the unit hasn't actually moved to yet.
    const int ownHexId = ownHexOverride >= 0 ? ownHexOverride : unit.hexId;
    const MapHex* ownHex = indirectFire ? nullptr : hexAt(map, ownHexId);
    const MapHex* oppHex = indirectFire ? nullptr : hexAt(map, targetHexId);
    double elevationDelta =
        indirectFire ? 0.0 : double((oppHex ? oppHex->elevGrid : 0) - (ownHex ? ownHex->elevGrid : 0));
    // `00464f70:23-26`'s own second gate: only when the ACTING unit's own
    // weapon (`param_1`'s `unk_0x4+100` weapon index, i.e. THIS `unit`, not
    // `opponent`) has WEAPON.TXT "Range" < 2 does the raw delta get run
    // through the branchless-abs bit-trick (`(x ^ (x>>31)) - (x>>31)`) and
    // multiplied back by the UNABSOLUTE `uVar3` -- `abs(x) * x`, a
    // signed-magnitude SQUARE that preserves the delta's sign, NOT a plain
    // `abs(x)` (a plain abs would erase the sign the raw bytes keep). Range
    // >= 2 (this file's existing `weaponIntCol` reader, used everywhere else
    // in this file for the SAME WEAPON.TXT column) skips this gate entirely
    // and subtracts the raw signed delta below.
    if (weaponIntCol(unit, weapons, "Range", 0) < 2) {
        elevationDelta = std::abs(elevationDelta) * elevationDelta;
    }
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
    // `leaderInfluenceValue` (Stage 8 W2-D, combat.h's own citation has the
    // full trail) now reads the chosen leader's real `u8` column for
    // `combat_DrlBuildLeaderInfluenceBlock`'s own `+0x70` slot -- a THIRD
    // parallel output of that function's 40-dword blend, distinct from the
    // block's own `+0x68` (refreshUnitMorale's leaderBlend) and the block's
    // OWN `+0x6c` (a rest/dig-in-cap input, `FUN_00466640`'s own citation,
    // combat.md's "Leader-blend term" section, still unported) -- NEITHER
    // of which is the ROSTER's unrelated `leaderIdx` field (a different
    // structure entirely; a prior draft of this comment wrongly conflated
    // the two). The attached-org commander override (Stage 16 T2d) and
    // the health rescale (Stage 28) are ported; the difficulty != 0 adjacency
    // blends stay a port bound (combat.h's own citation has the full disclosure).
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
    // outcome code (+0xac) != 2 check: this port reads it as "not already
    // marked rout" via a state this port doesn't track per-unit yet
    // (bounded, same class of gap as routCheck's own high-water-mark note)
    // -- treated as true (not already rout) unconditionally.
    if (unit.supply < 1) {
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
    if (unit.outcomeCode != kOutcomeRouted && unit.supply <= 0) {  // 46453f..46455f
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
// defender set resolveAttack's own per-defender loop, return-fire round, and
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
// even when 0048e740's attacker check (48f251) does not run. Port bound (#11): one attacker slot; the
// second ([0x519e7c] == 2, A1 at 0x519e3c, seeded from the stack mate at 4960a2) is not modelled.
struct BrokenSides {
    bool defenders = true;
    bool attacker = false;
    int attackerSlot = 0;  // [0x519e48] at the tail: 00462190's attacker input (46231d..46237a)
    // L18 for 0048e740's tail +0xd4 gate (48f5b3); -1 = 99999. The morale loop's port bound (a defender
    // killed by the fire counts as broken) also decides who gains that +1.
    int attackerOpponentIdx = -1;
};

// The ranged and short exchange of resolveAttack (kShortNoReturn = 0048dee0, kRangedMutual = 0048e740),
// between its shared prologue and epilogue; the melee exchange is resolveMeleeAttack.
BrokenSides resolveFireExchange(AttackStepInputs& in, const AttackOptions& opts, int attackerIdx, int attackerHexAtStart,
                                const std::vector<int>& defenders, double forwardIndirectMultiplier, AttackResult& result,
                                std::vector<std::pair<int, int>>& defenderCasualtiesByIdx) {
    BattleState& state = in.state;
    const RuleTables t = in.tables;
    const int primaryDefenderIdx = defenders.empty() ? -1 : defenders[0];
    // Wave 5 Task M, Arm A gate: `DAT_00519e78==2`'s own port-side echo -- true only for the kRangedMutual
    // FORWARD loop with a genuine 2-occupant target hex (never true for a Specialist attack, which has already
    // collapsed `defenders` to size 1; Arm A/B are mutually exclusive in real play, see stackChoiceRequired's
    // own citation).
    const bool twoDefenderStack = result.dispatch == CombatDispatch::kRangedMutual && defenders.size() == 2;
    const bool shortRange = result.dispatch == CombatDispatch::kShortNoReturn;
    // The attacker slot [0x519e48], seeded from the attacker's +0xac at CR 1 setup (496024/49602a), as melee
    // seeds it (MeleeExchange). The order path has no +0xac gate, so a routed (2) unit can open a ranged or
    // short attack (#86; combat.md Stage 29). 0048dee0 never writes the slot; 0048e740 only in its check.
    int attackerSlot = state.units[size_t(attackerIdx)].outcomeCode;
    // 0048dee0 runs every defender's terrain pair 00466870/00466730(D, 3) before its forward fire
    // (48e0dc..48e112, no men test), so the shot reads the defenders after it (#70). 0048e740 runs its pair
    // after the fire, beside the hot-lead pair (below).
    if (shortRange)
        for (int defenderIdx : defenders)
            applyRoleDecrement(in, defenderIdx, TerrainDamageClass::kDefend, std::nullopt);
    for (int defenderIdx : defenders) {
        if (state.units[size_t(defenderIdx)].men <= 0) continue;
        // A Range >= 1 attacker: the old gate's Range-0 term made the flag 0 (0048dee0 / 0048e740 pass 0).
        const FirePowerContext fire{.formula = FirePowerFormula::kForward,
                                    .scaleDownFlag = false,
                                    .twoDefenderStack = twoDefenderStack,
                                    .stackChoice = opts.choice,
                                    .coverMode = FirePowerCoverMode::kNaturalForMelee,
                                    .coverRearState = false,
                                    .indirectFireMultiplier = forwardIndirectMultiplier};
        // Main/forward round: the defender is the victim -> Prepared cover is eligible (Batch C2).
        // The leader roll's rear argument (00462a60 arg 5, +0.05 at 462bda) is fixed per wrapper, not the
        // attack's rear flag (#72): 0048dee0 pushes 1 (48e26a); 0048e740 pushes ebx, zeroed at 48ea4f and
        // not rewritten before 48ec5a.
        // 0048dee0 scales its shot by the seeded slot, x0.25 for 1 and x1/6 for 2 (48e133..48e184, after
        // 004654d0 at 48e129). 0048e740's forward fire has no such scale: its x0.25 / x1/6 at 48ee31..48ee66
        // is the counter-battery shot of a defender, keyed on that defender's slot (#11).
        const ShotResult shot = fireShot(in, attackerIdx, defenderIdx, fire, SeverityInputs{.preparedCoverEligible = true},
                                         /*leaderArg=*/0, /*leaderRearBonus=*/shortRange,
                                         &result.defenderCasualties, shortRange ? attackerSlot : 0);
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
        // Per-attack morale refresh (00467860, CR 0x1c at 48ed45) before the defender's morale check reads
        // stat9. The original refreshes every defender in a pass after all fire (48ed22..48ed53) and again in
        // the morale loop (48f161); the port's single refresh matches them unless a later defender's shot
        // changes an input other than this defender's stats (e.g. a leader casualty that changes its leader).
        if (state.units[size_t(defenderIdx)].men > 0) refreshUnitMorale(state, defenderIdx, t);
    }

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

    // The morale loop (0048e740 48f14a..48f24b; 0048dee0 48e3b1..48e543), in slot order after all fire.
    // Port bound (WATCH S15-B3, ranged half): each defender's retreat or removal (00498be0) runs here, beside
    // its check. 0048e740 runs every check first and the resolver after the attacker's check; 0048dee0 runs
    // the 00463df0 pass over every defender first, then 00463f20 and 00498be0 per defender (Q14).
    // 48f22c..48f23d: the attacker's opponent is the last defender with weapon Range > 1 whose final slot
    // outcome is 0 (#53; combat.md Stage 16 T1 Q13). Port bound: a defender killed by fire counts as
    // broken (kSurrenderDestroy); the original's loop has no men test and checks it anyway (U).
    // 48e387: 0048dee0 runs its 00463df0 pass only for a slot of 0. 0048e740 has no such test.
    const bool routCheckRuns = !shortRange || attackerSlot == 0;
    // DEVIATION (#51, original defect, not ported): 0048dee0 lifts the attacker (004974c0, 48e440..48e454)
    // before the defender loop, so each defender's 00463f20 (48e47b) has 00464f70 read the attacker's hex as
    // cell -1: elevation 0 and a zeroed terrain record. The port leaves the attacker on its hex, so each check
    // reads the attacker's real hex. The melee wrappers' same read is the #125 DEVIATION (melee_resolution.cpp).
    // Each defender's 00498be0 and 00497760 still run with the attacker lifted (resolveDefenderMorale).
    BrokenSides broken;
    int& attackerOpponentIdx = broken.attackerOpponentIdx;  // L18
    for (int defenderIdx : defenders) {
        const CombatOutcomeKind kind = resolveDefenderMorale(in, result, defenderIdx, attackerIdx, attackerHexAtStart,
                                                             /*coverRearState=*/false, primaryDefenderIdx,
                                                             routCheckRuns);
        if (kind == CombatOutcomeKind::kNone) broken.defenders = false;
        if (kind == CombatOutcomeKind::kNone && weaponIntCol(state.units[size_t(defenderIdx)], t.weapons, "Range", 0) > 1)
            attackerOpponentIdx = defenderIdx;
    }

    // Return shot: the port gives kRangedMutual an ordinary return round. The original 0048e740 has none --
    // attacker casualties come only from the counter-battery block 48eda6..48f131 (combat.md Stage 16 T1
    // Q16). Kept by owner ruling 4 (spec "Not in this stage"); kShortNoReturn (0048dee0) has none either.
    // 48e9a3 (the decompiler's "line 76") is a dead store: its 004654d0(D, A, [0x4f9ee4], 0, 1, 0) result is
    // never read, but each call draws one rand() (465652, Q16, ADJ item 6). The only defender fire at the
    // attacker is the nested counter-battery call 48ee24 (":204"), #11. The port's round uses F (004654d0),
    // mode 0 -- a port bound under ruling 4. It gates on the primary defender being alive and the attacker
    // within its reach (returnShotInReach), and passes no rear flag (Stage 6 Task 15 F2).
    if (result.dispatch == CombatDispatch::kRangedMutual && primaryDefenderIdx >= 0 &&
        state.units[size_t(primaryDefenderIdx)].men > 0 &&
        returnShotInReach(state, t.weapons, primaryDefenderIdx, attackerIdx)) {
        const FirePowerContext fire{.formula = FirePowerFormula::kForward,
                                    .scaleDownFlag = false,
                                    .twoDefenderStack = false,
                                    .stackChoice = StackTargetChoice::kNone,
                                    .coverMode = FirePowerCoverMode::kPreparedOrNatural,
                                    .coverRearState = false,
                                    .indirectFireMultiplier = 1.0};
        // The attacker is the victim -> param_5=1 forces Natural cover (Batch C2), never Prepared.
        const ShotResult shot = fireShot(in, primaryDefenderIdx, attackerIdx, fire, SeverityInputs{.preparedCoverEligible = false},
                                         /*leaderArg=*/0, /*leaderRearBonus=*/false, &result.attackerCasualties);
        tallyLeaderCasualty(result, shot.casualties, /*victimIsAttacker=*/true);
        // No attacker hot-lead here: 0048e740 has no ordinary return round (Q16); its only attacker-role
        // hot-lead call is inside the counter-battery block (#11).
        //
        // The counter-battery block refreshes the attacker after its fire (CR 0x1c at 48f0fa); the port's
        // return round, its stand-in, does the same.
        if (state.units[size_t(attackerIdx)].men > 0) refreshUnitMorale(state, attackerIdx, t);
        // Presentation outcome (AttackResult::attackerOutcomeKind): casualties alone destroyed the attacker.
        if (state.units[size_t(attackerIdx)].men <= 0)
            result.attackerOutcomeKind = CombatOutcomeKind::kSurrenderDestroy;
    }

    // The attacker check (0048e740 48f251..48f330), kRangedMutual only: it runs iff some defender has Range > 1
    // and stood (48f251), against the last such defender, after CR 0x1c on the attacker (48f28c) -- 00463f20
    // reads the checked unit's stat9 (463f66). One attacker slot in the port. It starts from the seed: a
    // routCheck rout sets 2 with its store (48f2a7, 48f2be); otherwise a seeded 2 stays 2 and skips 00463f20
    // (48f30e), and any other slot takes 00463f20's result (48f323). Port bound: skipped for an attacker the
    // port's return round destroyed (the original has no such round and no men test). The attacker never goes
    // through 00498be0: the rout store and 00498990 follow below.
    const bool attackerStands = result.attackerOutcomeKind == CombatOutcomeKind::kNone;
    if (result.dispatch == CombatDispatch::kRangedMutual && attackerStands && attackerOpponentIdx >= 0) {
        refreshUnitMorale(state, attackerIdx, t);
        attackerSlot = static_cast<int>(moraleCheckWithRoutStore(state, attackerIdx, attackerOpponentIdx, t, in.rolls,
                                                                 in.rng, /*coverRearState=*/false, attackerSlot));
    }

    // 48f42f..48f4cf: a non-zero attacker slot, from the check or the seed when the check did not run. The
    // flat -1 was charged before the morale loop, so a withdrawal takes min(2, what is left).
    if (result.dispatch == CombatDispatch::kRangedMutual && attackerStands && attackerSlot != 0) {
        if (attackerSlot == 2) collapseRoutedUnit(attacker);  // 48f450, 48f46c
        // g_ComboAttackerHex: 0048e740 never lifts its attacker (Q6), so it is the unit's hex.
        const MoraleOutcomeResult morale = relocateBrokenAttacker(state, attackerIdx, attackerSlot, attackerHexAtStart,
                                                                  result.defenderHexIdAtStart, t, in.rolls);
        result.attackerOutcomeKind = morale.kind;
        result.attackerRetreatHexId = morale.retreatHexId;
        result.supplyCaptured[1] += morale.supplyCaptured;  // counter 1: 6026d0
        recordRoutFlight(in, result, attackerIdx, morale.flight);
        broken.attacker = true;  // the one attacker slot's outcome is non-zero (48f51b)
    }
    // 0048dee0 has no attacker block, but runs 00498990(0) unconditionally (48e549..48e54c). A seed of 0 re-admits
    // the attacker on its own hex, which never fails on shipped data (#51); a seed of 1 cannot reach 0048dee0
    // (#51, Stage 29). A seeded 2 (#86) re-places it (498b19) and then runs 00497760(A, 1) (498bb4, 498bc6),
    // whose in-attack arm hands the defender's side all its supply (497d98..497dad, counter 1) after the flight.
    // No rout store (the unit is already routed) and no change to the attack's outcome kind.
    if (result.dispatch == CombatDispatch::kShortNoReturn && attackerSlot == 2) {
        const MoraleOutcomeResult morale = relocateBrokenAttacker(state, attackerIdx, attackerSlot, attackerHexAtStart,
                                                                  result.defenderHexIdAtStart, t, in.rolls);
        result.supplyCaptured[1] += morale.supplyCaptured;  // counter 1: 6026d0
        recordRoutFlight(in, result, attackerIdx, morale.flight);
    }
    broken.attackerSlot = attackerSlot;
    return broken;
}
}  // namespace

AttackResult resolveAttack(BattleState& state, int attackerIdx, int targetHexId, const LiveRuleTables& liveTables, Rng& rng,
                           UndoStack* undo, const AttackOptions& opts) {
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
    // 00463840 at 48ac87: the cell's first occupant, before fixupDefenderSet's slot sort, mark = 1.
    // The ranged and short paths read only kRear (engineering decision 14).
    const MeleeDispatchReason reason =
        classifyMeleeDispatch(state, attackerIdx, resolveHexId, unitTypes, weapons, /*mark=*/true);
    result.rearAttack = reason == MeleeDispatchReason::kRear;
    result.attackerIdx = attackerIdx;
    result.attackerHexIdAtStart = attackerHexAtStart;

    // Presentation dispatch (combat.h's own AttackResult::dispatch citation,
    // presentation.h's CombatDispatch): the attacker's weapon Range column, plus
    // 00463840's reason: 1 (rear) or 2 (surprise) runs 0048c510 (48ac97).
    {
        const int range = weaponIntCol(state.units[size_t(attackerIdx)], weapons, "Range", 0);
        if (range <= 0)
            result.dispatch =
                reason != MeleeDispatchReason::kOrdinary ? CombatDispatch::kRearAttack : CombatDispatch::kMelee;
        else if (range == 1)
            result.dispatch = CombatDispatch::kShortNoReturn;
        else
            result.dispatch = CombatDispatch::kRangedMutual;
    }
    if (isMeleeDispatch(result.dispatch)) {
        result.meleeReason = reason;
        result.meleeReasonOriginal = reason;  // diagnostic, kept for the log's field order
    }

    // Charge price is sampled before casualties: input_ApplyAttackCommand
    // reads unit-zero +0xbc at 0044d35e, debits at 0044d36c, then calls the
    // exchange wrapper at 0044d3c2. Movement/reform never change strength.
    const int chargeCost = charge &&
        isMeleeDispatch(result.dispatch)
        ? state.units[0].men * opts.chargeRolls / 5 : 0;
    // Charge pool debit + historyStat credit (Stage 11 Task 4, FIX ROUND --
    // team-lead spec review) [RE 0044d2b0:24-32, input_ApplyAttackCommand's
    // payload[2]==3 case]: applies when the charge reaches a melee OR
    // rear-attack dispatch (a ranged/short attacker zeroes the option at
    // wrapper entry in the original, `AttackOptions`' Charge citation
    // -- `charged` stays false, no debit, no credit).
    //
    // CORRECTED (fix round): the prior version gated this on `dispatch ==
    // kMelee` only, missing `kRearAttack` -- WRONG. `input_ApplyAttackCommand`
    // debits/credits BEFORE any dispatch decision (`0044d2b0:22-30`, entirely
    // ahead of its own `FUN_0048aba0(unit, currentHex, targetHex, 3)` tail
    // call), and `0048aba0` itself forwards a rear attack to `0048c510` with
    // `param_4==3` still intact (the SAME melee-family "HTHCF" parameter this
    // port's own `result.rearAttack` bool distinguishes at the PRESENTATION
    // layer only, via `CombatDispatch::kRearAttack` vs `kMelee` -- the
    // original's own apply-command debit doesn't care which of the two real
    // wrappers ends up running). So the debit is a melee-FAMILY effect, not
    // a melee-dispatch-only one.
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
    // CR 1 setup's stat9 refresh (#99), once per attack in all four wrappers (48ad05, 48c64f, 48dffe,
    // 48e841): 00495ea0 stores 00467860 into +0x7c for every defender slot (49618a / 49619f), then every
    // attacker slot (49620f / 496224), each just ahead of its own "before" term. No per-slot gate. The
    // attacker loop's second iteration ([0x519e7c] == 2, slot A1 at 0x519e3c) stores one too and is not
    // ported: the one-attacker-slot bound (#11).
    for (int defenderIdx : defenders) refreshUnitMorale(state, defenderIdx, tables);
    refreshUnitMorale(state, attackerIdx, tables);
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
        // 0048e740:136-155 (P-11): the FORWARD shot's indirect multiplier, LOS read as
        // 00433350(g_ComboAttackerUnit, g_ComboDefenderHex = the final hex); spotted is
        // fixed true under Full Visibility. 1.0 for every non-indirect attack.
        const double forwardIndirectMultiplier =
            shot ? indirectFireMultiplier(shot->hit, /*spotted=*/true,
                                          losUnitToHex(state, attackerIdx, resolveHexId, map, transFx))
                 : 1.0;
        broken = resolveFireExchange(in, opts, attackerIdx, attackerHexAtStart, defenders, forwardIndirectMultiplier,
                                     result, defenderCasualtiesByIdx);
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
    // CR 0x18 (the history-stat change, 004685c0(unit, 9) = -3, clamped to [-20, 15]) has one live site,
    // 48c006 in 0048aba0's exchange 2 (spec B12): resolveMeleeAttack's exchange 2 (T8). The other live
    // writers of roster unk_0xd4+4 (BattleUnit::historyStat) are the Charge credit above and the manual
    // Rally pair (orders::commitManualRally).
    // The Firepower row's "after" sums: 0048f7a0, in every tail after 00462190 and before the tail's stat9
    // refresh. The melee wrappers took theirs ahead of that refresh; 0048dee0's refresh is further down.
    const FirepowerRowSums firepowerAfter = in.firepowerAfter.value_or(reportFirepowerSums(in, defenders));
    result.attackerFirePowerDelta = firepowerAfter.attacker - firepowerBefore.attacker;
    result.defenderFirePowerDelta = firepowerAfter.defenders - firepowerBefore.defenders;

    // "Morale/VPs" row (combat.h's own comboMoraleAndVp citation): captured
    // after everything, before returning (for the ranged and short wrappers
    // the Firepower sample's moment too; melee took that one before its tail
    // refresh) -- a primary defender destroyed this attack already
    // has `men==0` here (00498be0's trapped zero-out), so it
    // contributes 0 to the attacker's term (a disclosed approximation, see
    // comboMoraleAndVp's own citation). No primary defender (empty target
    // hex) -> both deltas stay 0 (comboMoraleAndVp(0, kNone, 0, kNone)).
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
        // Casualty-ratio half's own real inputs (W2-A, combat.h's own
        // citation): the attacker's post-attack (origMen, men,
        // thisAttackCas=result.attackerCasualties -- the SAME single
        // return-fire-round accumulation captured above, matching
        // DAT_00519e58's own single-attacker accumulation) plus one entry
        // per REAL defender this loop actually processed (never a
        // fabricated per-unit split of the aggregate total).
        const int attackerMen = aggregateMen(attackerIdx);
        const CasualtyRatioInput attackerCasualtyRatio{attacker.origMen, attackerMen, result.attackerCasualties};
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
        // The outcome-class half (audit F6): melee weighs every defender slot by its own final slot outcome
        // (1, 2, 5; anything else 0); the ranged and short wrappers keep the primary's presentation kind.
        std::vector<DefenderOutcomeInput> defenderOutcomes;
        if (isMeleeDispatch(result.dispatch)) {
            for (size_t i = 0; i < defenders.size() && i < result.defenderSlotOutcome.size(); ++i)
                defenderOutcomes.push_back(
                    {aggregateMen(defenders[i]), meleeSlotOutcomeKind(result.defenderSlotOutcome[i])});
        } else {
            defenderOutcomes.push_back({aggregateMen(primaryDefenderIdx), result.defenderOutcomeKind});
        }
        const MoraleDelta morale = comboMoraleAndVp(attackerMen, aggregateAttackerOutcome, defenderOutcomes,
                                                    attackerCasualtyRatio, defenderCasualtyRatios,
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
    // slot broke; then, 0048e740 only, the attacker's setup hex when its slot broke. Only the hex's Abatis
    // is stripped; the Fort half is not ported.
    if (broken && broken->defenders) stripAbatisAt(state, liveTables.map, tileInfo, resolveHexId);
    if (broken && broken->attacker) stripAbatisAt(state, liveTables.map, tileInfo, attackerHexAtStart);

    // The wrapper tails' +0xcc increment (defenses_this_turn.h), after all fire and resolution, over the
    // tail's defenders: 0048c510's exchange-2 tail (48dd0a) skips a defender whose out flag is set
    // (resolveMeleeAttack narrows tailDefenders); every other tail visits every slot.
    recordDefensesThisTurn(state, attackerIdx, tailDefenders, unitTypes, weapons);
    // The same tails' +0xd4 step (#140), over the same slots: L18 is 0048e740's, friendly fire [0x4f9ef8].
    stepCombatCounters(state, attackerIdx, tailDefenders, result.dispatch, broken ? broken->attackerOpponentIdx : -1,
                       result.friendlyFire);
    state.removalsPendingThisAttack.clear();  // the wrapper tail's 0046c670 deletions
    // #103: every wrapper tail selects its attacker (DAT_005e1730 = A0, then 004175e0(-1, A0): 48b8f7, 48c4f0,
    // 48d298, 48deae, 48e722, 48f738), and the selection's panel draw stores a refreshed stat9 (0044a790 ->
    // 0049de60 -> 0049d120 49d31b), after the deletions. A removed attacker always has 0 men in the port
    // (retreat.cpp, melee_resolution.cpp), so `men > 0` is the removal guard. A 0-men attacker that was not
    // removed is port bound 4 (evicted): the original would still draw and store it. Port bound: the defender
    // (D0) is drawn only at the next WM_PAINT, which the port does not model.
    if (attacker.men > 0) refreshUnitMorale(state, attackerIdx, tables);
    if (isMeleeDispatch(result.dispatch)) result.attackerFinalHexId = attacker.hexId;
    result.ok = true;
    return result;
}

}  // namespace cwg2
