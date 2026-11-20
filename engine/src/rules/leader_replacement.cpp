#include "rules/leader_replacement.h"

#include <algorithm>
#include <cmath>

#include "gamedata/roster.h"      // organizationStrength
#include "rules/combat_basics.h"  // unitClassOf

namespace cwg2 {

LeaderHealthBand leaderHealthBand(int health) {
    if (health <= 40) return LeaderHealthBand::kForcedReplacement;  // <=0 dead or 1-40 badly wounded
    if (health <= 60) return LeaderHealthBand::kMortallyWounded;
    return LeaderHealthBand::kNoEffect;
}

namespace {
// combat_SelectReplacementLeader's candidate test: a different leader, in range,
// UNASSIGNED, and healthy (>60). combat.md leader-replacement.
bool leaderEligible(const BattleState& state, const BattleUnit& unit, int idx) {
    if (idx < 0 || idx == unit.leaderIdx || size_t(idx) >= state.leaders.size()) return false;
    const LeaderState& c = state.leaders[size_t(idx)];
    return !c.assigned && c.health > 60;
}
// Repoint unit->leader: free the old, claim the new. The old leader's "removed"
// bit (+0x3f, dead/badly-wounded band only) is NOT modeled -- this port just
// clears its assigned flag (unchanged from the prior behavior).
void assignLeader(BattleState& state, BattleUnit& unit, int newIdx) {
    if (unit.leaderIdx >= 0 && size_t(unit.leaderIdx) < state.leaders.size())
        state.leaders[size_t(unit.leaderIdx)].assigned = false;
    unit.leaderIdx = newIdx;
    state.leaders[size_t(newIdx)].assigned = true;
}
}  // namespace

bool selectAndReplaceLeader(BattleState& state, int unitIdx) {
    BattleUnit& unit = state.units[size_t(unitIdx)];
    // combat_SelectReplacementLeader (FUN_00424370), combat.md leader-replacement:
    // a four-tier chain whose LAST tier MINTS a fresh leader, so in the original a
    // killed/mortally-wounded leader is ALWAYS replaced (and thus always
    // announced -- Pass-4 item 4). This port's chain:
    //
    // Tier A -- the unit's org leader pool. Our stand-in for the original's Tier 1
    // "dedicated second-in-command field" (g_CombatLeaderTable +0x2f/+0x38), which
    // this port doesn't parse; the org pool IS the same-side reserve set the unit
    // is associated with, so it serves as the first source.
    for (int idx : unit.leaderPoolIdx)
        if (leaderEligible(state, unit, idx)) {
            assignLeader(state, unit, idx);
            return true;
        }
    // Tier B -- a same-side leader-database scan (the original's Tiers 2/3).
    // DEFERRED refinement: the original's Tier 2 matches rank+branch first, Tier 3
    // drops that filter; this port collapses them to "any same-side eligible
    // leader". LeaderRecord's rankId/branchId ARE available but carry NO
    // observable effect in this port (no per-leader stat feeds combat except
    // health), so the collapse is behaviorally inert -- structure-faithful, flagged
    // (combat.md backlog).
    for (size_t idx = 0; idx < state.leaders.size(); ++idx)
        if (state.leaders[idx].side == unit.side && leaderEligible(state, unit, int(idx))) {
            assignLeader(state, unit, int(idx));
            return true;
        }
    // Tier C -- mint a fresh default leader when the whole database is exhausted
    // (the original's Tier 4; FAITHFUL -- the original mints, health=99). This is
    // what GUARANTEES success, so the item-4 modal fires whenever the health band
    // fires. combat.md's "never invent a leader id" caution was about UN-pinned
    // inventing, not this pinned mint. Name/portrait for a minted leader are
    // unpinned; the HUD renders it with a minimal default (battle_hud.cpp guards
    // leaderIdx past the roster). The new leader parallels no roster.leaders row.
    //
    // APPROXIMATION (GH #27 stopgap, Stage 11 T7): triad copied from the
    // outgoing leader, floored at 1 (the original's builder,
    // combat_DrlBuildLeaderInfluenceBlock at 0044aed0, clamps every slot to
    // [1,99]); the live replacement stat source stays unpinned. Prior
    // behavior minted with u6/u7/u8 left at their own default (0), which was
    // INERT for u6 (its sole consumer, refreshUnitMorale's leaderBlend,
    // clamps to [1,99] at the CALL SITE -- combat.h's own LeaderInfluenceSlot
    // citation) but NOT for u7: its two consumers (statDamageSuccessProbability's
    // difficulty-2 arm; orders::applyRestDigInCap, the rest/dig-in cap) apply
    // no floor of their own (combat.h's own clamp-asymmetry citation), so a
    // unit under a minted leader that rests/digs-in/settles got stat7/stat8
    // clamped DOWN to 1. Copying the outgoing leader's triad (owner-approved
    // stopgap, spec Decision 8) removes that consequence without inventing
    // LDR-column values from nothing; the outgoing leader is still
    // addressable via unit.leaderIdx here -- Tier C runs before assignLeader
    // repoints it.
    LeaderState minted;
    minted.health = 99;
    minted.side = unit.side;
    minted.assigned = false;  // assignLeader claims it
    if (unit.leaderIdx >= 0 && size_t(unit.leaderIdx) < state.leaders.size()) {
        const LeaderState& outgoing = state.leaders[size_t(unit.leaderIdx)];
        minted.u6 = std::max(1, outgoing.u6);
        minted.u7 = std::max(1, outgoing.u7);
        minted.u8 = std::max(1, outgoing.u8);
    } else {
        minted.u6 = minted.u7 = minted.u8 = 1;
    }
    state.leaders.push_back(minted);
    assignLeader(state, unit, int(state.leaders.size()) - 1);
    return true;
}

LeaderCasualtyOutcome rollLeaderCasualty(BattleState& state, int unitIdx, double severity, bool rearAttack,
                                         const SpreadTable& unitTypes, Rng& rng) {
    BattleUnit& unit = state.units[size_t(unitIdx)];
    LeaderCasualtyOutcome outcome;
    if (unit.leaderIdx < 0 || size_t(unit.leaderIdx) >= state.leaders.size()) return outcome;

    // CURRENT men (roster +0xbc), not origMen -- Task 15 item 10 (see
    // firePowerCore's own citation).
    const int strength = organizationStrength(unit.stat7, unit.stat8, unit.men);
    double pctWound = (strength * 3.0 + 1500.0) * (1.0 / 6000.0) * severity;
    if (rearAttack) pctWound += 0.05;
    // class==4 (HQ) halves the chance -- combat.md's own pinned citation.
    // Fixed (Task 10 fix round, team-lead's own review item): the
    // SpreadTable this needed was threaded into applyCasualtySeverity's own
    // call chain rather than left as an unimplemented gap.
    if (unitClassOf(unit, unitTypes) == 4) pctWound *= 0.5;
    pctWound = std::round(pctWound * 100.0);
    pctWound = std::clamp(pctWound, 0.0, 100.0);

    const int roll = rng.roll(0, 99);
    if (double(roll) >= pctWound) return outcome;

    outcome.rolled = true;
    LeaderState& leader = state.leaders[size_t(unit.leaderIdx)];
    const int dmg = rng.roll(0, 129);
    leader.health = std::max(0, leader.health - dmg);
    if (leader.health == 0)
        state.losses.leadersKilled[size_t(unit.side)]++;
    else
        state.losses.leadersWounded[size_t(unit.side)]++;

    // Commit C: combat_DrlLeaderHealthBandCheck's own consequence --
    // kForcedReplacement/kMortallyWounded both replace (this port's own
    // "no UI to ask" default, combat.h's own citation); kNoEffect does
    // nothing further.
    if (leaderHealthBand(leader.health) != LeaderHealthBand::kNoEffect)
        outcome.replaced = selectAndReplaceLeader(state, unitIdx);

    return outcome;
}

}  // namespace cwg2
