#pragma once

#include <vector>

#include "gamedata/game_set.h"
#include "gamedata/spread.h"
#include "gamedata/terrfx.h"
#include "rules/battle_state.h"
#include "rules/rng.h"

namespace cwg2 {

// Stage 14 #10 (Lane C): the pure indirect-fire rules of 00490430/00461ed0/0048e740.
// The indirect predicate itself is combat.h's weaponIsIndirect (WEAPON "Indirect?"
// != 0); this header cannot include combat.h (combat.h includes it).

// The outcome of 00490430:90-108 for one indirect order.
struct IndirectShot {
    int aimedHexId = -1;
    bool hit = false;       // DAT_004f9ef4
    int finalHexId = -1;    // aimed hex, or the 00461ed0 scatter hex on a miss
    bool los = false;       // 00433350(attacker, aimed) used for the column choice
    int draws = 0;          // CRT-stream draws consumed (1 or 2)
    bool operator==(const IndirectShot&) const = default;
};

// 00475620: the original's playable test (row <= H-2, col <= W-2, odd column row >= 1).
bool originalHexOnMap(const ScenarioMap& map, int col, int row);
// 00461ed0's candidate list in 004747e0 direction order 0..5: on the original map,
// within weapon Range of the attacker's hex, not the attacker's hex; occupancy and
// passability are never checked.
std::vector<int> indirectScatterCandidates(const BattleState& state, int attackerIdx, int targetHexId,
                                           const SpreadTable& weapons, const ScenarioMap& map);
// One draw rand()%100 < (LOS ? CanSee : Can't See); a miss draws rand()%n. The
// draws land on the caller's gameplay stream (the 00466b80 CRT-stream precedent).
// Precondition: `attackerIdx` indexes state.units (an invalid index returns the
// aimed hex with no draw, like indirectScatterCandidates' empty list) and its
// weapon is indirect. T7 contract: 00490430:75-106 runs the empty-hex consent
// modal first and then this roll REGARDLESS of the answer (a declined order
// still consumes the draws); stackChoiceRequired/opts.choice are evaluated on
// the shot's finalHexId (the post-scatter hex), never the aimed hex.
IndirectShot rollIndirectShot(const BattleState& state, int attackerIdx, int targetHexId, const SpreadTable& weapons,
                              const ScenarioMap& map, const TransFxTable& transFx, Rng& rng);
// 0048e740:136-155 (constants 4ea4b0/b8/c0/c8). Callers pass spotted = true under Full Visibility.
double indirectFireMultiplier(bool hit, bool spotted, bool los);
// String 407 (slot 0x1b4), empty title, button table 4 (P-15).
inline constexpr const char* kIndirectEmptyHexConfirmText =
    "Our fusillade might spook a few birds,\nSir, but we might better save our shells\n"
    "for an enemy as can shoot back!\n Are you sure you want to attack there?";

}  // namespace cwg2
