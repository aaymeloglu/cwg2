#pragma once

#include <span>

#include "gamedata/spread.h"
#include "rules/battle_state.h"
#include "rules/rng.h"

namespace cwg2 {

// Leader casualty and replacement: the 00462b80 / 00462cf0 / 00462e60 family
// (re/notes/combat.md, "Live leader casualty and replacement chain"). This header
// never includes combat.h.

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

// Stage 40: 004ad5b0, the org-index entry to the same tier chain, with 004ad510 as its apply
// (pins-interlude §2.2, §8; pins-reload §4): org `orgIdx`'s commander becomes the chosen leader,
// its f18 slot takes him only if empty, and no unit is written; a tier-2 refill recurses through
// this entry. Callers: the hospital pass (on the parked BattleState, units present) and the
// reload's fillVacancies (a transient BattleState with no units). Returns false only for an
// invalid org. Throws std::logic_error on a tier-2 refill cycle, as selectAndReplaceLeader.
// Stage 42: `writeF18` false is the Armory's dismissal, 00462e60(org, -1) (pins-armory-logic.md
// §6.2): the same tiers, applied by 00463600 with no unit, which never writes f18, in the refill
// recursion too.
bool fillOrgCommand(BattleState& state, int orgIdx, Rng& rng, bool writeF18 = true);

// Leader +0x88: the first org whose id is the leader's +0x84 (LeaderState::homeOrgId), or -1.
// The chain and the interlude read it only for leaders some org names.
int leaderOrgIdx(const BattleState& state, int leaderIdx);

// The leader row 00408b70 resolves a leader id to: the last row holding it (no break), or -1.
int lastLeaderRowWithId(const BattleState& state, int id);

inline bool validLeader(const BattleState& s, int idx) { return idx >= 0 && size_t(idx) < s.leaders.size(); }
inline bool validSide(int side) { return side == 0 || side == 1; }

// Org +0xd0 != 99999, "the org has a unit", as 00408b70 re-derives it from the units still in
// the battle (bounds at the definition). The tiers 3/4 and the interlude's promotions read it.
bool orgHasUnit(const BattleState& state, int orgIdx);

// 0041de30: the id the next leader minted for `side` gets. Its per-side counter starts
// at 40000 (side 0, 004ed154) or 80000 (side 1, 004ed158), the loader raises it to the
// side's largest leader id (4d99e7..4d9a2f) and every mint takes counter + 1, so it is
// one above the larger of the base and the side's largest id in `leaders`. Another side
// has no counter: kNoneId.
int nextMintedLeaderId(std::span<const LeaderState> leaders, int side);

// 00462b80: rolls the casualty chance of `unitIdx`'s leader, round(100 * (S * 3 + 1500)
// / 6000 * severity [+ 0.05 on a rear attack] [* 0.5 for an HQ, class 4]) with S the
// effective strength on current men (+0xbc), against rand()%100 (462c29); on a hit it
// subtracts rand()%130 (462c49) from the leader's health, floored at 0, counts a kill or
// a wound, and applies 00462cf0: a replacing band sets +0x90 (except at health 0) and
// calls selectAndReplaceLeader. `rolled` reports the hit, `replaced` the replacement;
// both stay false when the unit has no resolved leader.
struct LeaderCasualtyOutcome {
    bool rolled = false;
    bool replaced = false;
};
LeaderCasualtyOutcome rollLeaderCasualty(BattleState& state, int unitIdx, double severity, bool rearAttack,
                                         const SpreadTable& unitTypes, Rng& rng);

}  // namespace cwg2
