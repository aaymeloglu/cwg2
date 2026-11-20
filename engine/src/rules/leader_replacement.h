#pragma once

#include "gamedata/spread.h"
#include "rules/battle_state.h"
#include "rules/rng.h"

namespace cwg2 {

// Leader casualty and replacement: the 00462b80 / 00462cf0 / 00462e60 family
// (re/notes/combat.md, "Live leader casualty and replacement chain"). This header
// never includes combat.h; combat.h includes it.

// combat_DrlLeaderHealthBandCheck's own three health bands (combat.md's
// "Leader replacement" section -- Task 9b's follow-up pass confirms the
// LIVE engine shares them): <=0 (dead) or 1-40 (badly wounded) force a
// replacement outright; 41-60 ("mortally wounded") is a real player CHOICE
// in the original (a confirm modal, "The defending general received mortal
// wound...") -- Commit C's rules layer has no UI to ask, so it defaults to
// the SAME outcome the "replace" choice produces (Commit D's presentation
// layer owns surfacing this as an actual modal later; this is a documented
// simplification, not a guess at the original's own default); 61-100 is a
// no-op.
enum class LeaderHealthBand { kNoEffect, kMortallyWounded, kForcedReplacement };
LeaderHealthBand leaderHealthBand(int health);

// combat_DrlSelectAndReplaceLeader (`FUN_00463600`+ family): picks the first
// health>60 candidate from `unit`'s own `leaderPoolIdx` (battle_state.h's
// own citation on why this is the ONE tier of the original's own multi-tier
// search this port reproduces) other than the current leader, reassigns
// `unit.leaderIdx` to it, and marks the old leader unassigned. No-op
// (false, no state change) when no such candidate exists -- the original's
// own further fallback tiers (a same-side-database scan, minting a fresh
// default leader) are NOT ported, matching combat.md's own "Open/bounded
// items" list #5 (the tiered-search internals stay unpinned) and this
// port's own "never invent a leader id/portrait" posture.
bool selectAndReplaceLeader(BattleState& state, int unitIdx);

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
// `state.losses.leadersLost[unit.side]`, and (Commit C) applies
// `leaderHealthBand`'s own verdict -- `kForcedReplacement`/`kMortallyWounded`
// both call `selectAndReplaceLeader`, `kNoEffect` does nothing further.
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
