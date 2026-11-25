#pragma once

#include <optional>

#include "gamedata/spread.h"
#include "rules/battle_state.h"

namespace cwg2 {

// The panel "ammo"/FP number (battlefield.md's "ammo" reframe; combat.md's
// "Fire estimate" section, Stage 6 Task 3's decode; Task 11 closes it out
// against the actual decompiled bodies -- combat.md's own shape-level prose
// predates this file and is superseded here where the two disagree).
//
// `combat_FireEstimateForOwnUnit` (00465b50) and `combat_FireEstimateForEnemyUnit`
// (00465df0) are near-mirror wrappers, NOT calls into `combat_DrlAttackFirePowerTotal`
// (FUN_004654d0, combat.cpp's `attackFirePowerTotal`/`firePowerDeterministic`)
// -- this task's own callgraph read (re/export/callgraph.txt) settles that:
// 00465b50 calls {00466190, 00466350, 004664c0, 00474650, 00475180, 00475250,
// 00475530}; 00465df0 calls the same set plus {00434080, 00466590, 004842c0}.
// Neither calls 004654d0. The two families SHARE sub-term functions
// (00466190/fireEstimateBaseTerm, 00466350/weaponPowerTerm, 004664c0's
// elevation factor, 00475180/organizationStrength, the SAME mounted/long-
// range strength scale-ups) but the fire-estimate composition is genuinely
// LEANER: no cover term (FUN_00466220, term2 in firePowerCore -- absent from
// both wrappers' own callgraphs), no rngTerm, and none of firePowerCore's
// own "param_4"-gated post-multipliers or cavalry-in-the-open cover
// adjustment. It also carries its OWN final scale (_DAT_004ea200=0.01,
// shared address with attackSeverity's own percent scale) and an untraced
// supply-tier gate (_DAT_004ea2b0=5.0, raw-PE-verified this task) that
// firePowerCore doesn't have. See fire_estimate.cpp's own per-term citations
// for the full arithmetic, ported literally off
// re/export/decomp/00465b50_combat_FireEstimateForOwnUnit.c and
// 00465df0_combat_FireEstimateForEnemyUnit.c (read directly this task, not
// re-derived from combat.md's older shape-only prose).
//
// Both variants are gated to 0 by the queried unit's own supply (+0x9c) --
// this is how leaders/HQ (and any out-of-supply unit) read 0, NOT a
// dedicated "is this a leader" check (oracle 27's Beauregard/HQ FP 0 is
// consistent with an HQ unit's own zero/near-zero supply column, not a
// class==4 special case in the formula itself).

// combat_FireEstimateForOwnUnit (00465b50): "how hard would MY selected
// unit hit" -- the reference unit (g_DefendingUnitNum in the original, an
// attack-target designation this port's BattleState has no equivalent for)
// only ever gates the elevation-factor CALL in the real function; since
// that factor is already a fixed 1.0 default in this port (no per-hex
// elevation grid, the SAME gap firePowerCore's own term4 carries -- see
// fire_estimate.cpp), the gate has NO numeric effect here, so this port
// takes no reference parameter at all (documented, not silently dropped).
// `difficulty` (every function in this file): DAT_005f3df8, the arm of 00466190
// (fireEstimateBaseTerm) -- Prefs::difficulty in the shell, 0 in the grind.
int fireEstimateForOwnUnit(const BattleState& state, int queriedIdx, const SpreadTable& unitTypes,
                           const SpreadTable& weapons, int difficulty);

// combat_FireEstimateForEnemyUnit (00465df0): "how hard would THIS enemy
// hit ME" -- `referenceIdx` plays DAT_005e1730's role (the globally-selected
// unit, i.e. the player's own current selection). Unlike the Own variant,
// the real function's FIRST action is `if (DAT_005e1730 == -1) return 0` --
// a real, numerically-observable gate this port DOES reproduce: no friendly
// unit selected means every enemy's fire estimate reads 0. `referenceIdx <
// 0` plays that role here.
int fireEstimateForEnemyUnit(const BattleState& state, int queriedIdx, int referenceIdx,
                             const SpreadTable& unitTypes, const SpreadTable& weapons, int difficulty);

// combat_DrlUnitFireEstimate (`00465a20`) / combat_DrlHexFireEstimateSum
// (`00465370`) -- Stage 11 Task 6 (orders.md "AI verdict"): the AI's OWN
// "how hard would this unit hit" reading, feeding `ai_DrlShouldCharge`'s
// (`FUN_004373d0`, `rules/ai_planner.h`'s `aiShouldCharge`) own/def ratio.
// A DIFFERENT function family from `fireEstimateForOwnUnit`/`ForEnemyUnit`
// above despite sharing every sub-term (`fireEstimateBaseTerm`,
// `rangedWeaponPowerTerm`, `organizationStrength`,
// `applyMountedLongRangeScale`) -- no `elevFactor`/no fatigue term at all
// (00465a20's own callgraph carries neither `004664c0` nor `00466590`), no
// final `*0.01` scale, no `[0,99]` clamp (capped at 9999 instead). Ported
// term-by-term off `re/export/decomp/00465a20_FUN_00465a20.c`:
//   if supply==0: return 0
//   base = fireEstimateBaseTerm(state, unit, difficulty) // FUN_00466190
//   weaponTerm = <see .cpp -- the FUN_00466350 5th-argument trace>
//   strength = organizationStrength(stat7, stat8, men)    // combat_DrlEffectiveStrength
//   strength = applyMountedLongRangeScale(strength, weaponRange, class, formation)
//   result = round(strength * weaponTerm * base), capped at 9999 (no floor)
// `men` replaces the unit's own men when given: the report's Firepower row (reportFirepowerSums) reads a
// trapped slot at the men the original still holds.
int unitFireEstimate(const BattleState& state, int unitIdx, const SpreadTable& unitTypes, const SpreadTable& weapons,
                     int difficulty, std::optional<int> men = std::nullopt);

// `combat_DrlHexFireEstimateSum` (`00465370`): sums `unitFireEstimate` over
// every occupant of `unitIdx`'s OWN current hex -- the real function takes a
// UNIT index (re-deriving the hex from ITS `currentHex` field), not a hex id
// directly, so this port keeps the same parameter shape faithfully.
// `ai_DrlShouldCharge`'s own call site passes the target hex's FIRST
// occupant here precisely to re-derive that hex and sum the WHOLE
// defending stack's fire estimate, not just the one unit's.
int hexFireEstimate(const BattleState& state, int unitIdx, const SpreadTable& unitTypes, const SpreadTable& weapons,
                    int difficulty);

}  // namespace cwg2
