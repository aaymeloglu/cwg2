#pragma once

#include <optional>

#include "rules/battle_state.h"

namespace cwg2 {

// Org-chart lookups over BattleState::orgs (re/notes/orders.md "Stage 23", "Stage 24").

// The first org index with this id (00408b70's join for leader +0x88, 408e61..408e78), or none.
// 00408b70's +0x94/+0x9c/+0xa4 ancestor stores resolve by the LAST match instead (decomp lines
// 174-181, no break); campaign growth resolves them so (campaign_growth.cpp). The two differ only for
// duplicate org ids.
std::optional<int> firstOrgWithId(const BattleState& state, int id);
inline bool validOrg(const BattleState& s, int idx) { return idx >= 0 && size_t(idx) < s.orgs.size(); }

inline bool validLeader(const BattleState& s, int idx) { return idx >= 0 && size_t(idx) < s.leaders.size(); }

// 0044acf0: the unit leading the org one echelon up the chart -- the corps (.ORG f15) when the
// scenario's `level=` is 2, else the division (f16) -- or null when that org is the unit's own or no
// unit names it. The highest-rosterIndex unit not removed whose .UDT f1 or f22 names the org,
// placed or pending.
const BattleUnit* commandingHqUnit(const BattleState& state, const BattleUnit& unit);
// The test 00466b80's +15 and the routed settle's x3.0 share: commandingHqUnit is within 3 hexes
// of `unit` and in formation 1.
bool commandingHqNearInLine(const BattleState& state, const BattleUnit& unit);

// 0044ade0, the carrier of the division (scale 2) or brigade (scale 3).
const BattleUnit* commandingOfficerUnit(const BattleState& state, const BattleUnit& unit);
void refreshCommanderBands(BattleState& state);

// 004d1238: the live commander index for an eligible source, or none.
std::optional<int> reassignableCommander(const BattleState& state, int source, const SpreadTable& unitTypes);
// 004d9180: only the matching ancestor is visible while placing this commander.
bool inCommanderGroup(const BattleState& state, const BattleUnit& unit, int attachedOrg);
// 004161e0 and 0044d610. The caller supplies a playable hex. Returns the selected target on success.
std::optional<int> reassignCommander(BattleState& state, int source, int hexId, const SpreadTable& unitTypes,
                                     int placementGate);

}  // namespace cwg2
