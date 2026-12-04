#pragma once

#include <utility>
#include <vector>

#include "rules/attack_steps.h"
#include "rules/combat.h"
#include "rules/presentation.h"

namespace cwg2 {

// 00463840 for ONE target occupant, without its marking (step 3, 4638f3..463963). `dir` is
// 00434230(target hex, attack-from hex) (463892); a negative `dir` (the port's "not adjacent")
// skips the rear test. Rear: byte [occ + 0xa4 + opp(dir)] != 0 (4638b2), tested before any
// marking and taking precedence (46398e). Else surprise when formation +0xb0 == 0 (4639b1),
// outcome code +0xac == 0 (4639c1) and UNITTYPE class in {1, 2, 7, 8, 9, 10} (4639ca..4639e6);
// else ordinary (4639f5). No RNG, no state.
MeleeDispatchReason meleeDispatchReasonFor(const BattleUnit& occupant, int dir, const SpreadTable& unitTypes);

// combat_DrlCheckRearAttack, 00463840 with its marking (combat.md Stage 16 T1 Q2), on the target
// cell's FIRST occupant (48ac73, before CR 1's slot sort: resolveAttack calls it before
// fixupDefenderSet). `dir` is the direction from the target hex to the attacker's hex; a
// non-adjacent attacker gets kOrdinary and no marking (the port's rule for the attack's own call;
// the ranged wrappers' own per-defender 00463840 is "Not in this stage"). The rear test (4638b2)
// runs before the marking; when `mark` (48ac87 passes 1) and the attacker's weapon Range <= 1
// (4638f3, 4638fb), every occupant's attacked-from byte for `dir` is set (463963). kRear and
// kSurprise both run 0048c510 (48ac97).
MeleeDispatchReason classifyMeleeDispatch(BattleState& state, int attackerIdx, int targetHexId,
                                          const SpreadTable& unitTypes, const SpreadTable& weapons, bool mark);

// What differs between the two melee wrappers, 0048aba0 (ordinary) and 0048c510 (rear or surprise)
// (spec "Design overview"; re/notes/combat.md Stage 16 T1 Q3/Q4, task-time pin R7).
struct MeleeWrapperSpec {
    bool defendersFireFirst = false;         // 0048aba0: the defenders' volley, then the attacker's (B3)
    bool coverRearState = false;             // DAT_004ee810 <- 1 at 48c65c (0048c510 only), for the whole attack
    bool attackerScaleDownFlag = false;      // F's fourth argument on the attacker's shot: 48b053 = 0, 48c7cd = 1
    bool secondDefenderReusesFirst = false;  // 48b188 fcomp: 0048aba0 charges D1 with D0's fraction
    bool routStoreReadsSlotQuirk = false;    // 48cd74: 0048c510 stores the cell [0x519e48 + 4n] as +0xac
    bool historyRoutRuleInExchange2 = false; // CR 0x18 at 48c006: 0048aba0 only
    bool exchange2TailSkipsFlagged = false;  // 48dd0a: 0048c510's exchange-2 tail skips flagged defenders
};
inline constexpr MeleeWrapperSpec kOrdinaryMeleeWrapper{.defendersFireFirst = true,
                                                        .coverRearState = false,
                                                        .attackerScaleDownFlag = false,
                                                        .secondDefenderReusesFirst = true,
                                                        .routStoreReadsSlotQuirk = false,
                                                        .historyRoutRuleInExchange2 = true,
                                                        .exchange2TailSkipsFlagged = false};
inline constexpr MeleeWrapperSpec kRearMeleeWrapper{.defendersFireFirst = false,
                                                    .coverRearState = true,
                                                    .attackerScaleDownFlag = true,
                                                    .secondDefenderReusesFirst = false,
                                                    .routStoreReadsSlotQuirk = true,
                                                    .historyRoutRuleInExchange2 = false,
                                                    .exchange2TailSkipsFlagged = true};
// kMelee -> 0048aba0, kRearAttack -> 0048c510. Melee dispatches only.
const MeleeWrapperSpec& meleeWrapperSpecFor(CombatDispatch dispatch);

// One melee attack's inputs and outputs; the per-attack slot arrays (CR 1 00495ea0) live in
// melee_resolution.cpp's MeleeExchange.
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
    std::vector<int>& tailDefenders;  // out: the defenders the wrapper tail visits (+0xcc, 00461fd0)
};

// 0045a7b0 (#60; re/export/stage38-evidence/pins-vp.md §5), once per melee or Charge on the attack's target
// hex. A supply hex of either side (field-18 sum != 0) is skipped. A VP hex (live list8 sum > 0) gains
// VpRules::attackRegiment on a level-3 scenario, else attackBrigade, in both slots, each capped at 100
// (DEVIATION #170: the original's slot-1 cap writes slot 0). Any other hex counts the attack in +0xa4, and
// the count that equals VpRules::attacksToCreate makes it a VP hex worth creationRegiment / creationBrigade
// to both sides. Writes no VP total.
void addMeleeAttackVp(BattleState& state, const ScenarioMap& map, int hexId);

// The melee exchanges of resolveAttack, between its shared prologue and epilogue: exchange 1 in each
// wrapper's order (spec B3), the post-volley rout pass, the attacker outcome block, the lift and the
// defenders (B6-B8), the post-exchange gate (B10: relocation, capture or exchange 2), exchange 2 for a
// held Charge on a still-held hex (B11) with its second gate, then the tail: the 00462190 casualty inputs,
// the tail's defender list and the +0xac 5 deletion.
void resolveMeleeAttack(MeleeContext& ctx);

}  // namespace cwg2
