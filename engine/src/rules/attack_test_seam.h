#pragma once

#include <cstddef>
#include <vector>

namespace cwg2 {

// Test-only injection for the oracle replay (Stage 16 T2a; spec T2a item 3): the amounts that depend on
// the original's unknown CRT stream state. Reached through AttackOptions::testSeam, null in every shell,
// AI and grind call. shotFirePower walks the two role lists in draw order.
// `attackerFirePower` (AF) and `defenderFirePower` (DF) replace the rounded amounts before wrapper
// scaling. Each role consumes its own list, so replay is independent of which side fires first.
// The computed call always runs to preserve RNG order. It supplies the amount
// when a list runs out. All later scaling stays outside the seam.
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
