#pragma once

#include "rules/battle_state.h"
#include "rules/campaign_army.h"

namespace cwg2 {

// Stage 40 (campaign PR 2): the battle-end write-back 004adf70 (re/export/stage40-evidence/
// pins-writeback.md §1, §6). PR 2 ports its org pass; the unit pass is PR 2b. Seam declarations;
// lane C implements them in campaign_writeback.cpp.

// 004adf70's org pass on the parked BattleState: every post held by a minted leader is vacated.
// The port clears the indices as well as the ids (commanderIdx / u18LeaderIdx = -1), so every
// later reader sees the post as vacant (DEVIATION #189).
void vacateStandIns(BattleState& state);

// Copies the battle-mutable leader and org fields back to the army, index for index, and appends
// the battle's mints. Runs after the hospital pass.
void foldBattleIntoArmy(CampaignArmy& army, const BattleState& state);

// Stage 41 (campaign PR 2b). Port-only, by org index: the men this battle's units started with
// and ended with, summed over the same units. Growth measures an org's loss with them in place of
// f13/f14 when `start` > 0 (DEVIATION #206); it lives on the parked battle from the write-back to
// growth, and is not saved.
struct OrgGrowthMen {
    int start = 0;
    int end = 0;
    bool operator==(const OrgGrowthMen&) const = default;
};

// 004adf70's unit pass, 004ae1d0 for every unit slot (removed ones first, then units, then the
// pending reinforcements; pins-gaps §1.6): org f14 := the unit's men (menAtRemoval when set), f23
// := its combat counter, f24 := 1, on army.orgs[unit.orgIdx]. Then f23 := 0 for every org no unit
// names (DEVIATION #190), then aggregateBrigade at scale 3. Returns the per-org men pair, sized to
// army.orgs. Runs first in closeEndedBattle.
std::vector<OrgGrowthMen> writeBackUnits(CampaignArmy& army, const BattleState& state, int scenarioLevel);

// Stage 42: 004ae240's fight flags (re/export/stage42-evidence/pins-armory-logic.md §7) over `orgs`
// from every unit slot of `state` (units, removed or not, and pending reinforcements: the original's
// whole table at the load) through armoryFightMarks. `orgs` is indexed as state's. Callers:
// closeEndedBattle, on the army before the write-back; and the mid-battle Armory (BattleScreen::openArmory),
// on its copy of the battle's roster orgs.
void rebuildFightFlags(std::vector<OrgRecord>& orgs, const BattleState& state, int scenarioLevel);

// Stage 42 (audit S1): 0046c670's 004ae1d0 for every unit `state` deleted in play (removedFromRoster),
// in slot order: f14 := the men at the delete, f23 := the combat counter, f24 := 1. The mid-battle
// Armory runs it on its copy of the roster orgs after rebuildFightFlags; the battle-end write-back
// makes the same stores itself.
void recordMidBattleDeletes(std::vector<OrgRecord>& orgs, const BattleState& state);

// 004ae0a0 at scale 3 (pins-writeback §3): every level-2 org's f13/f14 become the sums over its
// level-3 orgs, f23 their rounded mean, f24 their OR; the men pair sums the same rows.
void aggregateBrigade(CampaignArmy& army, std::vector<OrgGrowthMen>& growthMen);

}  // namespace cwg2
