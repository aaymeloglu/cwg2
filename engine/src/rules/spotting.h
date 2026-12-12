#pragma once

#include "rules/battle_state.h"
#include "rules/rule_tables.h"

namespace cwg2 {

// 00434300 before observer scans. Unplaced reinforcements never enter the scan.
bool initiallySpotted(const BattleState& state, const BattleUnit& unit);

// 004342e0: full two-side scan at a half boundary. Discoveries during a half persist until this scan.
void refreshSpotting(BattleState& state, const RuleTables& tables);

// 00434610 at a given walk position. Used also when replaying the walk from a committed position.
bool spottedAt(const BattleState& state, int side, int hex, const RuleTables& tables);

// 0045cdd0 before the occupancy insert. Returns true when a discovery commits and interrupts the walk.
// 00498be0's morale move preserves the mover's own mark.
bool spotOnStep(BattleState& state, int moverIdx, int hex, const RuleTables& tables, bool moraleMove);

}  // namespace cwg2
