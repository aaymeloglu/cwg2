#include "rules/fire_estimate.h"

#include <algorithm>

#include "gamedata/roster.h"
#include "rules/combat.h"
#include "rules/fire_terms.h"

namespace cwg2 {

namespace {

// Shared core between fireEstimateForOwnUnit/ForEnemyUnit (00465b50/
// 00465df0) -- both wrappers are near-identical past their own opening
// gate/fatigue-term difference (fire_estimate.h's own citation). Ported off
// re/export/decomp's own two files this task, term-by-term:
//
//   base = fireEstimateBaseTerm(state, unit, difficulty) // FUN_00466190, step 2
//   weaponTerm = weaponPowerTerm(unit, weapons) // FUN_00466350, step 4 -- the
//     FLAT Power*0.01 reading ONLY (combat.h's own citation): neither
//     fireEstimateForOwnUnit nor fireEstimateForEnemyUnit carries a live
//     target/distance to index FUN_00466350's own per-distance accuracy
//     array by (fire_estimate.h's own "no target parameter at all" citation
//     on the Own variant) -- combat.cpp's firePowerCore ported that array
//     for its OWN term3 (Wave 6 Task B, `rangedWeaponPowerTerm`), this
//     wrapper deliberately keeps the older flat simplification since it has
//     nothing to index by.
//   elevFactor = 1.0                            // combat_FireEstimateElevationFactor,
//                                                // step 5 -- see below
//   strength = organizationStrength(unit)       // FUN_00475180, `LAB_00465d1e`+
//     if weaponRange > 1: strength *= 1/9        // _DAT_004ea340
//     if class==5 && formation==1: strength *= 0.8  // _DAT_004ea348 (mounted)
//   product = strength * elevFactor * fatigueTerm * weaponTerm * base
//   [DAT_004ec18c==3: product *= 5.0]            // _DAT_004ea2b0, gate below
//   result = round(product * 0.01)               // _DAT_004ea200
//   clamp [0, 99]
//
// elevFactor: the real functions gate `combat_FireEstimateElevationFactor`'s
// CALL on a 6-hex "org-marker" adjacency scan (FUN_00474650, walking the
// queried unit's own six neighbors against g_MapHexGrid's org-marker cell)
// for the Own variant, or fall through to it unconditionally for long-range
// weapons in the Enemy variant. This port does NOT reproduce that control
// flow: `combat_FireEstimateElevationFactor` itself needs a per-hex
// elevation grid (00636378) that doesn't exist in gamedata/ yet -- the SAME
// gap combat.cpp's firePowerCore already carries for its own term4 -- so the
// factor is a fixed 1.0 regardless of whether the real call would have
// fired. Porting the adjacency-scan control flow around a term that's
// already numerically a no-op would be dead weight, not extra fidelity; a
// future pass that adds the elevation grid should also revisit gating this
// call.
//
// Cover/dug-in and (non-cavalry) formation: NEITHER wrapper's own callgraph
// includes FUN_00466220 (firePowerCore's own cover term, term2) or any
// dugIn read at all -- confirmed absent, not merely unread by this pass.
// This means gameplay.md Sec.8's "moving out of a dug-in state: FP gained 1"
// and "formation change: FP dropped by 1" observations are NOT explained by
// these two functions for non-cavalry units (the only formation effect this
// port's own arithmetic produces is the class==5/mounted strength scale
// above). Flagged here, not force-fit: combat.md's own Task 15 fidelity
// backlog is where this reconciliation belongs (either the calibration
// session's unit was cavalry -- Radford's CavBde is the dyntrace's own
// nearby example -- or the panel painter calls a THIRD function this pass
// didn't find).
double fireEstimateCore(const BattleState& state, int queriedIdx, const SpreadTable& unitTypes,
                        const SpreadTable& weapons, int difficulty, double fatigueTerm) {
    const BattleUnit& unit = state.units[size_t(queriedIdx)];
    if (unit.supply == 0) return 0.0;

    const double base = fireEstimateBaseTerm(state, unit, difficulty);
    const double weaponTerm = weaponPowerTerm(unit, weapons);
    const double elevFactor = 1.0;

    // organizationStrength's third argument -- men (current), NOT origMen
    // (starting): a deliberate departure from combat.cpp's own live-combat
    // calls (which still pass origMen, unchanged by this task -- out of
    // Step 3b's scope, see battle_hud.cpp). Reasoning specific to THIS call:
    // (1) combat.md's Dyntrace section proved FUN_00475180's own confirmed
    // call site (the stat-block badge painter) reads roster +0xbc = men, the
    // SAME address family this function (also FUN_00475180) is called from;
    // (2) gameplay.md Sec.8's own calibration observation -- "Attacking:
    // decreased BOTH SP and FP" -- is explained cleanly by a casualty-
    // sensitive strength term (an attack's own return-fire casualties drop
    // `men` immediately) but NOT by a static origMen term, which never
    // changes across an attack. Both point the same direction for this call
    // site independent of the badge's own revert (Step 3b, battle_hud.cpp).
    int strength = organizationStrength(unit.stat7, unit.stat8, unit.men);
    // mounted/long-range strength scale-ups -- applyMountedLongRangeScale
    // (combat.h, Stage 6 Task 11 quality-review fold-in): the SAME shared
    // helper firePowerCore's own identical block calls too (combat.cpp).
    const int weaponRange = weaponIntCol(unit, weapons, "Range", 0);
    const int unitClass = unitClassOf(unit, unitTypes);
    strength = applyMountedLongRangeScale(strength, weaponRange, unitClass, unit.formation);

    double product = strength * elevFactor * fatigueTerm * weaponTerm * base;

    // DAT_004ec18c=="3" supply-tier gate (_DAT_004ea2b0=5.0, raw-PE-verified
    // this task, sanity-checked against three already-known constants --
    // combat.cpp's own precedent). No named rules/ source exists for this
    // global -- the SAME open item attackSeverity's own "local10" already
    // carries (combat.cpp) -- defaulted OFF here for the same reason, not
    // independently resolved by this task.

    const int result = roundHalfAway(product * 0.01);  // _DAT_004ea200
    return std::clamp(result, 0, 99);
}

}  // namespace

int fireEstimateForOwnUnit(const BattleState& state, int queriedIdx, const SpreadTable& unitTypes,
                           const SpreadTable& weapons, int difficulty) {
    // No FUN_00466590 fatigue term -- the Own variant's own callgraph does
    // NOT include 00466590 (only the Enemy variant does; fire_estimate.h's
    // own citation), so fatigueTerm is a fixed 1.0 here, not an open item.
    return int(fireEstimateCore(state, queriedIdx, unitTypes, weapons, difficulty, /*fatigueTerm=*/1.0));
}

int fireEstimateForEnemyUnit(const BattleState& state, int queriedIdx, int referenceIdx,
                             const SpreadTable& unitTypes, const SpreadTable& weapons, int difficulty) {
    if (referenceIdx < 0) return 0;  // DAT_005e1730 == -1 gate (fire_estimate.h's own citation)

    // FUN_00466590's own "defenses this turn" fatigue discount -- defaulted
    // to 1.0 (no discount), the SAME open item firePowerCore's own term5
    // already carries (no per-attack defense-count tracking exists in
    // BattleState yet).
    const double fatigueTerm = 1.0;
    return int(fireEstimateCore(state, queriedIdx, unitTypes, weapons, difficulty, fatigueTerm));
}

int unitFireEstimate(const BattleState& state, int unitIdx, const SpreadTable& unitTypes,
                     const SpreadTable& weapons, int difficulty) {
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    if (unit.supply == 0) return 0;

    const double base = fireEstimateBaseTerm(state, unit, difficulty);  // FUN_00466190
    const int weaponRange = weaponIntCol(unit, weapons, "Range", 0);

    // FUN_00466350(unit, /*param_2=*/99999, /*param_3=*/0, /*param_4=*/99999,
    // /*param_5=*/Range<2?99999:weaponRecord+0x5c) -- fire_terms.h's
    // rangedWeaponPowerTerm citation has the full FUN_00466350 pin. Traced
    // (not assumed) that the 5th argument never actually changes this call
    // site's output: FUN_00466350's own body only ever READS param_5 inside
    // `if ((param_5==99999) && (param_2!=99999))`, and this call's
    // param_2 is hardcoded 99999 -- so that condition is FALSE regardless of
    // param_5's value, every time. With that branch dead, FUN_00466350
    // reduces to exactly its own `Range<=1 -> Power*0.01` / `Range>1 ->
    // Power RAW/UNSCALED` shape, independent of param_2/param_4/param_5 --
    // precisely `rangedWeaponPowerTerm`'s own `distance<=range`/
    // `distance>range` split with `distance` forced out of range. Calling it
    // with `distance = weaponRange + 1` (guaranteed > range) reproduces this
    // exactly: a fully faithful port of this call site, NOT an
    // approximation, despite the original passing a 5th argument this port's
    // shared helper doesn't take.
    const double weaponTerm = rangedWeaponPowerTerm(unit, weapons, weaponRange + 1);

    int strength = organizationStrength(unit.stat7, unit.stat8, unit.men);  // combat_DrlEffectiveStrength
    const int unitClass = unitClassOf(unit, unitTypes);
    strength = applyMountedLongRangeScale(strength, weaponRange, unitClass, unit.formation);

    const int result = roundHalfAway(double(strength) * weaponTerm * base);
    return std::min(result, 9999);  // 00465a20's own upper-only cap -- no floor
}

int hexFireEstimate(const BattleState& state, int unitIdx, const SpreadTable& unitTypes,
                    const SpreadTable& weapons, int difficulty) {
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    int total = 0;
    for (int occupant : state.unitsAt(unit.hexId))
        total += unitFireEstimate(state, occupant, unitTypes, weapons, difficulty);
    return total;
}

}  // namespace cwg2
