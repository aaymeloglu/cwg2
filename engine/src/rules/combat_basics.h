#pragma once

#include <cmath>

#include "gamedata/spread.h"
#include "rules/battle_state.h"

// Leaf readers shared by combat.h and the rules files that need nothing else
// from it (los.cpp, indirect_fire.cpp, leader_replacement.cpp). combat.h includes this.
namespace cwg2 {

// Any named WEAPON.TXT column off the unit's resolved weapon row; `fallback` on
// an unresolved index or column.
inline int weaponIntCol(const BattleUnit& u, const SpreadTable& weapons, const char* header, int fallback) {
    return cellIntAt(weapons, u.weaponIdx, findColumn(weapons, header), fallback);
}

// WEAPON "Indirect?" (+0x90) != 0 -- the Line of Fire 0xc exemption and mark 2
// (and every later #10 gate) test != 0. The mortar-only cover rule in
// attackSeverity (Indirect == 1) is a different original test and stays separate.
inline bool weaponIsIndirect(const BattleUnit& unit, const SpreadTable& weapons) {
    return weaponIntCol(unit, weapons, "Indirect?", 0) != 0;
}

// UNITTYPE.TXT "class" column (1=Infantry 2=Engineer 3=Specialist 4=HQ 5=Cavalry
// 6=Scout 7=Artillery 9/10=Heavy Artillery/Mortar, combat.md's corpus-verified
// legend); -1 on an unresolved type row or column.
inline int unitClassOf(const BattleUnit& u, const SpreadTable& unitTypes) {
    const int classCol = findColumn(unitTypes, "class");
    return cellIntAt(unitTypes, u.unitTypeIdx, classCol, -1);
}

// combat_DrlEffectiveStrength (`00475180`) for one unit: organizationStrength(stat7,
// stat8, men) on CURRENT men (the original reads +0xbc .strength).
inline int effectiveStrength(const BattleUnit& unit) {
    return organizationStrength(unit.stat7, unit.stat8, unit.men);
}

// g_FormulaSeverityCap (004ea268), one global the original reads at each of the port's users: the
// terrain Defend/Attack damage magnitudes (combat.cpp, retreat.cpp) and the Rest dig-in cap (orders.cpp).
inline constexpr double kFormulaSeverityCap = 0.5;

// UNITTYPE.TXT "Charge?" (+0x58, column 12) != 0; false on an unresolved row or column.
inline bool unitTypeCanCharge(const BattleUnit& u, const SpreadTable& unitTypes) {
    return cellIntAt(unitTypes, u.unitTypeIdx, findColumn(unitTypes, "Charge?"), 0) != 0;
}

// Round half away from zero: 00475250 combat_DrlRoundToInt (combat.md: "matches
// std::lround", dyntrace cross-check).
inline int roundHalfAway(double x) { return int(std::lround(x)); }

// 00475280: a ceiling away from zero with a 1e-9 slack, x >= 0 -> (int)(x + 0.999999999), else
// (int)(x - 0.999999999), truncating (__ftol, RC = chop). Not roundHalfAway. pins-vp.md §3.
inline int ceilAwaySlack(double x) {
    constexpr double kSlack = 0.999999999;  // [0x4ea3f8]
    return int(x >= 0 ? x + kSlack : x - kSlack);
}

}  // namespace cwg2
