#pragma once

#include <cstddef>
#include <vector>

namespace cwg2 {

// Test-only injection for the oracle replay (Stage 16 T2a; spec T2a item 3): the amounts that depend on
// the original's unknown CRT stream state. Reached through AttackOptions::testSeam, null in every shell,
// AI and grind call; resolveAttack consumes it in combat.cpp's firePowerFor and leaderArgFor.
//
// `firePower` replaces the rounded per-shot total attackFirePowerTotal returns -- which already includes
// firePowerCore's stack-choice and indirect multipliers -- shot by shot in the order the sequence fires,
// front to back; an exhausted list falls back to the computed value. Any scaling the sequence applies to
// that total afterwards (a5's x0.25 / x0.5 for a pre-fire outcome) stays outside the seam. The computed
// call is always made, so the firepower override leaves the Rng stream unchanged.
//
// `noLeaderHit` skips every leader-casualty roll (00462b80) outright: no roll, no draw (the Rng stream
// loses those draws), and a skipped roll is not counted in AttackResult::leadersCasualty -- a skip, not a
// scored miss.
struct AttackTestSeam {
    std::vector<int> firePower;
    bool noLeaderHit = false;
    mutable size_t nextShot = 0;
};

}  // namespace cwg2
