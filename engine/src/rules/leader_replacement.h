#pragma once

#include <span>

#include "gamedata/spread.h"
#include "rules/battle_state.h"
#include "rules/rng.h"

namespace cwg2 {

// Leader casualty and replacement: the 00462b80 / 00462cf0 / 00462e60 family
// (re/notes/combat.md, "Live leader casualty and replacement chain"). This header
// never includes combat.h; combat.h includes it.

// 00462cf0's bands on live health: 0 and 1..40 replace, 41..60 replaces on the Yes
// answer (the port takes the AI's Yes), above 60 nothing.
enum class LeaderHealthBand { kNoEffect, kMortallyWounded, kForcedReplacement };
LeaderHealthBand leaderHealthBand(int health);

// 00462e60 for the org of `unitIdx` (BattleUnit::orgIdx, roster +0x08): tiers
// 004636b0, 004634e0 (with its refill), 00463390, 004632a0, 004631d0, then the mint
// 00462f90, each applied by 00463600. The mint draws once from `rng`. Returns false
// only when the unit has no resolved org (hand-built fixtures); otherwise a leader
// is always installed. Throws std::logic_error on a tier-2 refill cycle (a port guard).
bool selectAndReplaceLeader(BattleState& state, int unitIdx, Rng& rng);

// 0041de30: the id the next leader minted for `side` gets. Its per-side counter starts
// at 40000 (side 0, 004ed154) or 80000 (side 1, 004ed158), the loader raises it to the
// side's largest leader id (4d99e7..4d9a2f) and every mint takes counter + 1, so it is
// one above the larger of the base and the side's largest id in `leaders`. Another side
// has no counter: kNoneId.
int nextMintedLeaderId(std::span<const LeaderState> leaders, int side);

// combat_DrlRollLeaderCasualty (`00462b80`, combat.md's Task 9b follow-up
// pass): rolls `unit`'s own commanding leader's wound chance off `severity`
// (the SAME per-hit ratio attackSeverity/applyCasualtySeverity already
// computed) and `rearAttack` (a flat +0.05 bump), via the CRT RNG stream
// (`rng`, per this port's own single-Rng-seam reading -- see
// attackFirePowerTotal's own citation). `unit`'s own class==4 (HQ) halves
// pctWound (combat.md's pinned `*0.5` multiplier, Task 10 fix round: the
// SpreadTable this needed was threaded in from applyCasualtySeverity's own
// call site rather than left as an unimplemented gap -- team-lead's own
// review item). On a hit: decrements `state.leaders[leaderIdx].health`
// (floored at 0) by a second CRT roll, increments
// `state.losses.leadersKilled`/`leadersWounded[unit.side]`, and applies 00462cf0:
// a replacing band sets +0x90 (except at health 0) and calls selectAndReplaceLeader.
// Returns whether a wound/kill roll landed at all (`rolled`) and whether a
// replacement actually happened (`replaced`, always false if `!rolled`).
// No-op (both false) when `unit.leaderIdx` doesn't resolve to a real
// `state.leaders` slot.
struct LeaderCasualtyOutcome {
    bool rolled = false;
    bool replaced = false;
};
LeaderCasualtyOutcome rollLeaderCasualty(BattleState& state, int unitIdx, double severity, bool rearAttack,
                                         const SpreadTable& unitTypes, Rng& rng);

}  // namespace cwg2
