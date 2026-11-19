#pragma once

#include <cmath>

#include "gamedata/spread.h"
#include "rules/battle_state.h"

// Leaf readers shared by combat.h and the rules files that need nothing else
// from it (los.cpp, indirect_fire.cpp; ledger S14-6). combat.h includes this.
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

// Round half away from zero: 00475250 combat_DrlRoundToInt (combat.md: "matches
// std::lround", dyntrace cross-check).
inline int roundHalfAway(double x) { return int(std::lround(x)); }

}  // namespace cwg2
