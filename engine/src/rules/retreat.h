#pragma once

// The 004dca30 / 0048a490 / 00498be0 / 00498990 family and the wrappers' rout store
// (moved out of combat.h, QUALITY-LEDGER S15-B7). Defined in retreat.cpp.

#include <optional>

#include "rules/morale_history.h"
#include "rules/battle_state.h"
#include "rules/combat.h"
#include "rules/rout_flight.h"
#include "rules/rule_tables.h"
#include "rules/stat_roller.h"

namespace cwg2 {

// 004dca30(col, row, unit, 1) in full: may `unitIdx` end a retreat in `hexId`
// (or, for the melee ladder's flank probe, stand there)? The 00475620 on-map
// entry test (4dca49, originalHexOnMap) first; then, Q13 order: occupancy 2
// refuses (4dcaa5); a lone occupant that IS the unit admits before any terrain
// test (4dcae8..4dcaf4); another lone occupant must share the unit's side
// (4dcb05) and pass stackPairAllowed; then the Flee rule, retreatAdmits
// (00415680 flag 1). No attacker-hex test here. Every retreat.cpp probe uses
// this same check.
bool admitsOnOriginalMap(const BattleState& state, int unitIdx, int hexId, const RuleTables& tables);
// The same 004dca30 for any unit record, on or off the board: `selfIdx` is its board index (-1 off
// board), `fleeFlag` selects 00415680's Flee (1, retreat) or Move (0, arrival) column.
bool admitsUnit(const BattleState& state, const BattleUnit& unit, int selfIdx, int col, int row,
                const RuleTables& tables, bool fleeFlag);
// 004dca30(col, row, unit, flag) for a board unit. Every 0048a490 and 00498990 probe uses flag 1.
inline bool admitsAt(const BattleState& state, int unitIdx, int col, int row, const RuleTables& tables,
                     bool fleeFlag) {
    return admitsUnit(state, state.units[size_t(unitIdx)], unitIdx, col, row, tables, fleeFlag);
}
// 004974c0 (the lift) and +0xac = 5, the shared tail of 00498be0's trapped arm and 00497760's two
// removals. The men go to 0 at once: DEVIATION (#191) row 20 (the original keeps +0xbc until 0046c670
// and its 004ae1d0 records them). The roster removal is the caller's.
void removeFromField(BattleState& state, int unitIdx);

// combat_DrlFindRetreatHexSearch, 0048a490 mode 0, as 00498be0 calls it (#38):
// origin = the unit's hex, away = and excluded = `awayFromHex` (g_ComboAttackerHex).
// d = 00434230(origin, away) (adjacent: the hex direction; otherwise the first
// buildLosLine entry that neighbours the origin; origin == away: 0). Probes d+3, d+2, d+4, d+1,
// d+5, never d, skipping off-map hexes and the excluded hex; the first hex that
// admitsOnOriginalMap admits wins. Failed probes holding exactly one
// same-side unit, inside 00475620's area, are fallback roots, searched
// depth-first in probe order with away = the current origin and budget - 1 (10
// at the root). No visited set: a loop back to the unit's own hex returns that
// hex, which 00498be0 treats as trapped. nullopt = -1. Each
// frame's result is cached per (origin, away, budget) for this one call: exact,
// it only skips repeats of an identical frame.
std::optional<int> findRetreatHex(const BattleState& state, int unitIdx, int awayFromHex,
                                  const RuleTables& tables);

// 00491260 rung 9 (4914b7..4914e7, combat.md Q4, B): 0048ab80(unit,
// DAT_004f9ed4, target, 1), 0048a490 mode 1 from the attack-from hex toward
// the target: the target itself (48a5cf), then the origin's neighbours d+1
// (48a5ed, +0x38) and d+5 (48a636, +0x50), d = 00434230(from, target); each
// through admitsOnOriginalMap. The first that admits is a safe
// fallback. An enemy-held target never admits and its same-side recursion
// (48a67f) never applies, so none admitting is -1 (false). 004748a0(r, target)
// holds for any found r (both flank hexes border the target).
bool flankFallbackExists(const BattleState& state, int attackerIdx, int fromHexId, int targetHexId,
                         const RuleTables& tables);

// combat_DrlResolveRetreatOrDestroy, 00498be0 (Q8), as resolveDefenderSlotOutcome runs it: findRetreatHex;
// a result that is the unit's own hex, or none, means trapped: the unit's men go to losses.surrendered
// (Men Surrendered) with the attack from an adjacent hex, else losses.deserted (Men Deserted), its enemy
// is credited their weapon cost (captureWeaponCost) and its supply, it is removed from the board and its
// outcome code becomes 5 (498e1f). A found hex runs the found branch and moves the unit. The surrender (31)
// vs desertion (33) text is the presenter's: it compares the attacker's and defender's start hexes, not
// 004748a0([0x519e70], [0x519e74]) as the tally does (#285).
struct RetreatResolution {
    bool retreated = false;
    bool destroyed = false;
    // The hex 00498be0's search found whenever `retreated` is true, else -1; the unit walks toward it
    // (`walked`). The Retreat clip does not read it: 498f58..498f61 queues it on g_ComboDefenderHex
    // [0x519e70], the hex the unit broke on (#279).
    int destinationHexId = -1;
    // The found branch's 0045c1e0 had a path and moved the unit (#266). False when the flee flood found no
    // path to `destinationHexId`: the unit keeps its hex and no Rout voice plays (45c3e0).
    bool walked = false;
    // The hexes that walk stepped into, in order (walkFleePath's `stepped`; presentation, #260).
    std::vector<int> walkedHexes;
    // Trapped: the men the port zeroes at once; the original keeps them until the wrapper tail's 0046c670
    // (498cc1..498e53 has no +0xbc store), so 00462190 reads them.
    int menBeforeRemoval = 0;
    // What 00494750's supply arm credited the unit's enemy (captureSupply): the found branch's take (498f0d)
    // or, trapped, the unit's whole supply (498dc8).
    int supplyCaptured = 0;
};

// 00434230(origin, away), Q5: the hex direction when adjacent; otherwise the 004747e0
// direction of the first 004337d0 line entry that neighbours the origin; origin == away: 0.
// The retreat search's d and 00463840's dir (463892).
int hexFacingDirection(int originHex, int awayHex, const ScenarioMap& map);

// 004671a0(unit, 0, 6), the health roll after a 00463df0 rout store (task-time pin R5): N = |H-Defend of
// the unit's own hex| (the 00414c40 record, +0x60), plus the 00466610 boost when N > 0, NOT halved; stat8
// drops by 00466cf0's successes (liveStatRollSuccesses: N live draws from `rng`), floored at 1. Recorded as a
// kRoutHealth, kind 6 call.
void rollRoutHealth(BattleState& state, int unitIdx, const RuleTables& tables, const StatRollInputs& rolls,
                    Rng& rng);

// A wrapper's morale step when 00463df0 (routCheck) returns non-zero (combat.md Stage 16 T1 Q12): stat7
// (+0x74) <- 1, then 004671a0(unit, 0, 6) (rollRoutHealth; 004b7ec0 between them is presentation). Sites
// 48b352, 48ccd3, 48bf34, 48d8ef (melee, both exchanges), 48e3db, 48f195 (ranged defenders), 48f2be (the
// 0048e740 attacker). Not on a 00463f20 rout, so not in collapseRoutedUnit.
void applyRoutCheckStore(BattleState& state, int unitIdx, const RuleTables& tables, const StatRollInputs& rolls,
                         Rng& rng);

// 00463df0 and the immediate stat and history stores. The wrapper resolves the break later.
bool checkAndApplyRout(BattleState& state, int unitIdx, int opponentIdx, const RuleTables& tables,
                       const StatRollInputs& rolls, Rng& rng, RoutPass pass);

// The slot outcome a wrapper's morale step computes: routCheck, and on a rout applyRoutCheckStore;
// otherwise retreatCheck. The ranged and short wrappers' check of a defender (48f172/48f1fd; 48e3bb/48e47b) and of
// the 0048e740 attacker (48f2a3/48f31b).
// A new rout always takes precedence. Otherwise keep the outcome the wrapper
// retains (both breaks at 48e470, only rout at 48f1f2 and 48f30e). A seeded
// short attacker skips the rout pass at 48e387.
MoraleOutcome moraleCheckWithRoutStore(BattleState& state, int unitIdx, int opponentIdx, const RuleTables& tables,
                                       const StatRollInputs& rolls, Rng& rng, bool coverRearState,
                                       MoraleOutcome held = MoraleOutcome::kStandFast, bool routCheckRuns = true,
                                       RoutPass pass = RoutPass::kRangedAttacker);

// Every wrapper's rout store before 00498be0 / 00498990 (Q6): formation (+0xb0) <- 0,
// outcome code (+0xac) <- 2. The history pass reads neither. Defender sites 48b50e, 48ce9d,
// 48e4a7, 48f369; the 0048e740 attacker 48f450 / 48f46c.
void collapseRoutedUnit(BattleUnit& unit);

// The full moraleCheckWithRoutStore -> resolveDefenderSlotOutcome composition for resolveAttack's
// defender loop (the four wired defender rout sites; the 0048e740 attacker uses
// relocateBrokenAttacker).
// `unitIdx` is the unit whose morale is being checked, `opponentIdx` the
// unit it's checking morale AGAINST (routCheck/retreatCheck's own
// `opponentIdx` param), `awayFromHex` the hex a legal retreat flees (the
// opponent's own hex at the moment of the check, g_ComboAttackerHex). A kRout first collapses the unit (formation 0,
// outcome code 2) before the search, as every wrapper does (Q6); a legal-hex
// kRout then moves like kRetreat but is a different VIDEO.TXT action (av.md
// action 3 vs 2). A found hex runs 00498be0's found branch before the move
// (498ec4..498fc0, every wrapper passes mode 0, flag 1): supply -2 (0 when 2 or
// less; the amount taken credited to the enemy, 498f0d), stat8 then stat7 rolled
// down on the hex's H-/O-Defend (004671a0, 00467340, `rolls`), stat9 recomputed at
// the hex being left (00467860), dug-in cleared and formation 0 for UNITTYPE class
// 2/4/7/8 (0044d710); retreat.cpp lists the callees left unported.
// Safe to call unconditionally (never needs an `outcome != kStandFast`
// guard at the call site): kStandFast leaves kind kNone and retreatHexId -1.
struct MoraleOutcomeResult {
    CombatOutcomeKind kind = CombatOutcomeKind::kNone;
    int retreatHexId = -1;
    // The raw RetreatResolution, exposed so callers that also track the
    // coarser retreated/destroyed booleans (AttackResult::defenderRetreated/
    // defenderDestroyed) need nothing else.
    RetreatResolution retreat;
    // Every supply 00494750 credited the unit's enemy in this resolution (retreat.supplyCaptured, plus the
    // flight's 497dad, or the attacker's withdrawal). The caller adds it to AttackResult::supplyCaptured:
    // index 0 for a defender (counter 0), 1 for the attacker (counter 1).
    int supplyCaptured = 0;
    // 00497760, when the slot was 2 after 00498be0 or 00498990 (pins-rout-body.md §7). The caller records its
    // notices and an early delete's men (recordRoutFlight, attack_steps.h).
    std::optional<RoutFlightResult> flight;
};
// The found branch's stat rolls (004671a0/00467340 through 00466b80) take the
// attack's difficulty, its 00466610 time-of-day boost and its decrement log (kind 5).
// `routCheckRuns` as moraleCheckWithRoutStore's; `sameSide` as resolveDefenderSlotOutcome's.
// `liftedIdx` >= 0: that unit (0048dee0's attacker) is off the board (kLiftedHexId) for the resolution
// after the check, and is put back on its hex in roster order after it.
MoraleOutcomeResult resolveMoraleOutcome(BattleState& state, int unitIdx, int opponentIdx, int awayFromHex,
                                         const RuleTables& tables, const StatRollInputs& rolls, Rng& rng,
                                         bool coverRearState = false, bool routCheckRuns = true,
                                         bool sameSide = false, int liftedIdx = -1,
                                         MoraleOutcome held = MoraleOutcome::kStandFast);

// Apply break history and movement after the wrapper finishes its checks.
MoraleOutcomeResult resolveCheckedDefender(BattleState& state, int unitIdx, int opponentIdx, int awayFromHex,
                                           const RuleTables& t, const StatRollInputs& rolls, MoraleOutcome outcome,
                                           bool sameSide, int liftedIdx);

// The resolver half of resolveMoraleOutcome, for a slot outcome the caller already has
// (spec "New and changed types"): 0 moves only for voluntary withdrawal at 48f3ea. Other slots take 00498be0's
// wrapper path (mode 0, flag 1) -- a 2 collapses first (collapseRoutedUnit), then the
// found branch or the trapped removal. A 2 that found a hex then flees: 00497760 (executeRoutFlight), whose
// in-attack arm hands the enemy the rest of its supply (497dad). Returns the slot outcome after it (5 when trapped,
// 498e3b; otherwise unchanged) and the presentation result. `targetHex` (g_ComboDefenderHex) is the
// search origin, and a result equal to it is trapped (498c6b..498cab). `sameSide` is [0x4f9ef8]
// (AttackResult::friendlyFire): when set, the found branch credits no supply (498efd).
struct DefenderSlotResolution {
    int slotOutcome = 0;
    MoraleOutcomeResult morale;
};
DefenderSlotResolution resolveDefenderSlotOutcome(BattleState& state, int unitIdx, int slotOutcome, int awayFromHex,
                                                  int targetHex, const RuleTables& tables, const StatRollInputs& rolls,
                                                  bool sameSide = false, bool voluntaryWithdrawal = false);

// 00498990's destination for a broken attacker (Q6, Q8; the attacker never goes
// through 00498be0, and 00498990 never removes it -- an outcome-2 attacker then
// reaches 00497760, which can). `attackerHex` is g_ComboAttackerHex
// (0x519e74), the attacker's hex at setup, not its live hex: a melee wrapper lifts
// the attacker (004974c0) before it gets here. Every probe is the full 004dca30
// (admitsOnOriginalMap): (1) the attacker hex (4989d9) -- always, for a lone attacker
// on the original map; (2) else the first neighbour, direction order 0..5, that
// is adjacent to the defender hex (004748a0) and admits (4989eb..498a55); (3)
// else the mode-0 search with origin = excluded = the attacker hex and away =
// the defender hex (498a9a), its result not checked by the original.
struct AttackerRelocation {
    int hexId = -1;
    bool searched = false;  // step 3 ran: 498a70/498a7b force outcome 2 (no formation write); a
                            // failed search keeps the attacker's own hex (port bound)
};
AttackerRelocation chooseAttackerRelocation(const BattleState& state, int attackerIdx, int attackerHex,
                                            int defenderHex, const RuleTables& tables);
// 00498990 for an attacker slot outcome: steps 1-3 (chooseAttackerRelocation), the
// re-place (00497550; a no-op on its own hex), then the tail by the slot outcome after
// step 3 (498a70 writes +0xac 2 and 498a7b the slot 2 when the search ran; no formation
// write): 1 -> kind kRetreat, supply -2 or to 0 (498b6a..498b9e), the amount taken credited to
// the defender's side (498bac), and string 29 (the shell's, kAttackersWithdrewText); 2 -> kind kRout
// and 00497760(A, 1) (498bc6, executeRoutFlight), whose in-attack arm hands the defender's side all the
// attacker's supply (497dad); any other value -> no tail, kind kNone. The caller writes its own rout store first
// (collapseRoutedUnit; 0048e740 48f450 / 48f46c) when its outcome is 2.
MoraleOutcomeResult relocateBrokenAttacker(BattleState& state, int attackerIdx, int slotOutcome, int attackerHex,
                                           int defenderHex, const RuleTables& tables, const StatRollInputs& rolls = {});

}  // namespace cwg2
