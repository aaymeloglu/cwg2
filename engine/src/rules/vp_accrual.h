#pragma once

#include "gamedata/game_set.h"
#include "rules/battle_state.h"

namespace cwg2 {

// The held-hex VP of a half (#108; re/export/stage38-evidence/pins-vp.md §2, §3). `map` is the battle's
// map; the live per-hex pair is BattleState::vpPairAt, the owner BattleState::ownerAt.

// 0045aa70(owner, col, row, radius): true when some occupied cell in the box [col-r, col+r] x
// [row-r, row+r] (clamped to the map) lies within `radius` (00434100, colRowDistance) and its first
// occupant is not `owner`'s. Any on-board unit counts (no routed, MP or arrival filter); pending
// reinforcements are not on a cell.
bool enemyOccupantWithin(const BattleState& state, const ScenarioMap& map, int owner, int hexId, int radius);

// 0045a960(col, row, side): the per-hex drift for the ending `side`, on a day half only (`dayHalf`:
// TURNTIME column 2 == 0; dawn, dusk and night skip). Skips supply hexes (field-18 pair sum != 0),
// unowned hexes and hexes whose pair sums to <= 0. Then, only when the owner is `side`: with an enemy
// first occupant within 5, the owner's slot gains min(5, ceilAwaySlack(v * double(hold))) and drops to
// 50 when the new value passes 100; with none, both slots lose 1, floored at 0.
void driftHexVp(BattleState& state, const ScenarioMap& map, int hexId, int side, bool dayHalf);

// 0045a8a0(side): once per half for the ending side (004bf710 4bf7bf, behind [0x4ed160] == 0, so never at
// load). Walks the map column-major; per non-supply cell, the drift first, then, when `side` owns the
// cell, adds the post-drift list8[side] to vpAccrued, vpHexValue and vpFromHexes.
void accrueHeldHexVp(BattleState& state, const ScenarioMap& map, int side, bool dayHalf);

// 00430c70(side): the mid-battle report's "Value of Controlled Victory Hexes", the sum of list8[side]
// over the cells `side` owns whose pair sums to > 0 and whose field-18 pair sums to <= 0.
int controlledVpHexValue(const BattleState& state, const ScenarioMap& map, int side);

}  // namespace cwg2
