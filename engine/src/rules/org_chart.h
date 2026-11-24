#pragma once

#include <optional>

#include "rules/battle_state.h"

namespace cwg2 {

// Org-chart lookups over BattleState::orgs (re/notes/orders.md "Stage 23", "Stage 24").

// The first org index with this id (00408b70's id joins: 408e61..408e78 for leader +0x88, and the
// +0x94/+0x9c ancestor stores), or none.
std::optional<int> firstOrgWithId(const BattleState& state, int id);
inline bool validOrg(const BattleState& s, int idx) { return idx >= 0 && size_t(idx) < s.orgs.size(); }

// 0044acf0: the unit leading the org one echelon up the chart -- the corps (.ORG f15) when the
// scenario's `level=` is 2, else the division (f16) -- or null when that org is the unit's own or no
// unit names it. The highest-rosterIndex unit not removed whose .UDT f1 or f22 names the org,
// placed or pending.
const BattleUnit* commandingHqUnit(const BattleState& state, const BattleUnit& unit);
// The test 00466b80's +15 and the routed settle's x3.0 share: commandingHqUnit is within 3 hexes
// of `unit` and in formation 1.
bool commandingHqNearInLine(const BattleState& state, const BattleUnit& unit);

}  // namespace cwg2
