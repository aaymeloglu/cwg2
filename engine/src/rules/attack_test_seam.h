#pragma once

#include <cstddef>
#include <vector>

namespace cwg2 {

// Test-only injection for the oracle replay (Stage 16 T2a; spec T2a item 3): the amounts that depend on
// the original's unknown CRT stream state. Reached through AttackOptions::testSeam, null in every shell,
// AI and grind call; consumed only by fireShot (attack_steps.cpp), whose per-attack cursors
// (AttackStepInputs::seamShots) walk the two lists.
//
// The firepower lists replace the rounded per-shot total attackFirePowerTotal returns -- which already
// includes firePowerCore's stack-choice and indirect multipliers -- by role: `attackerFirePower` for the
// attacker's shots (AF), `defenderFirePower` for the defenders' (DF), each front to back in the order that
// role fires, so the replay does not depend on which side fires first. An exhausted list falls back to the
// computed value. Any scaling the sequence applies to that total afterwards (a5's x0.25 / x0.5 for a
// pre-fire outcome) stays outside the seam. The computed call is always made, so the firepower override
// leaves the Rng stream unchanged.
//
// `noLeaderHit` skips every leader-casualty roll (00462b80) outright: no roll, no draw (the Rng stream
// loses those draws), and a skipped roll is not counted in AttackResult::leadersCasualty -- a skip, not a
// scored miss.
struct AttackTestSeam {
    std::vector<int> attackerFirePower;
    std::vector<int> defenderFirePower;
    bool noLeaderHit = false;
    // `originalLiftedRetreatCheck` restores the original's read that the #125 DEVIATION replaces: each melee
    // defender's 00463f20 sees the lifted attacker's cell -1 (melee_resolution.cpp), so the replay can still
    // check all four dumped attacks against the original.
    bool originalLiftedRetreatCheck = false;
};

}  // namespace cwg2
