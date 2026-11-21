#pragma once

#include <utility>
#include <vector>

#include "rules/attack_steps.h"
#include "rules/combat.h"
#include "rules/presentation.h"

namespace cwg2 {

// What differs between the two melee wrappers, 0048aba0 (ordinary) and 0048c510 (rear; from T4 also
// surprise) (spec "Design overview"; re/notes/combat.md Stage 16 T1 Q3/Q4). Part B adds the rest of the
// spec's fields with the tasks that read them.
struct MeleeWrapperSpec {
    bool coverRearState = false;         // DAT_004ee810 <- 1 at 48c65c (0048c510 only), for the whole attack
    bool attackerScaleDownFlag = false;  // F's fourth argument on the attacker's shot: 48b053 = 0, 48c7cd = 1
};
inline constexpr MeleeWrapperSpec kOrdinaryMeleeWrapper{.coverRearState = false, .attackerScaleDownFlag = false};
inline constexpr MeleeWrapperSpec kRearMeleeWrapper{.coverRearState = true, .attackerScaleDownFlag = true};
// kMelee -> 0048aba0, kRearAttack -> 0048c510. Melee dispatches only.
const MeleeWrapperSpec& meleeWrapperSpecFor(CombatDispatch dispatch);

// One melee attack's working state (the original's per-attack slot arrays, CR 1 00495ea0, grow here in
// part B).
struct MeleeContext {
    AttackStepInputs& in;
    const AttackOptions& opts;
    const MeleeWrapperSpec& spec;
    int attackerIdx = -1;               // A0 (0x519e38)
    int attackerHex = -1;               // g_ComboAttackerHex (0x519e74), at setup
    int targetHex = -1;                 // g_ComboDefenderHex (0x519e70)
    const std::vector<int>& defenders;  // slot order (fixupDefenderSet; 0x519e30 + 4i)
    AttackResult& result;
    std::vector<std::pair<int, int>>& defenderCasualtiesByIdx;  // (defender, men lost) for 00462190
};

// The melee exchange of resolveAttack, between its shared prologue and epilogue. T3: today's sequence,
// moved unchanged; part B replaces it with the wrappers' own sequence.
void resolveMeleeAttack(MeleeContext& ctx);

}  // namespace cwg2
