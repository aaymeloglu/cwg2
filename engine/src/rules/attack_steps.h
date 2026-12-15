#pragma once

#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

#include "rules/battle_state.h"
#include "rules/combat.h"
#include "rules/rng.h"
#include "rules/rule_tables.h"
#include "rules/stat_roller.h"

namespace cwg2 {

struct RetreatResolution;
struct MoraleOutcomeResult;  // rules/retreat.h

struct AttackTestSeam;

// One sample of the report's Firepower row, per side (reportFirepowerSums below).
struct FirepowerRowSums {
    int attacker = 0;
    int defenders = 0;
};

// The per-shot steps both exchange bodies share: resolveAttack's ranged / short body (combat.cpp) and
// resolveMeleeAttack (melee_resolution.cpp). One attack's inputs, built once by resolveAttack.

struct AttackStepInputs {
    BattleState& state;
    const LiveRuleTables& tables;  // the map writable for the tails' Abatis strip (#61, stripAbatisAt)
    Rng& rng;                     // firepower (00466490) and leader rolls; stat decrements draw nothing (T2b)
    const StatRollInputs& rolls;  // difficulty, 00466610 boost and the attack's decrement record
    int attackerIdx = -1;                      // A0: tells fireShot the attacker's shots from the defenders'
    const AttackTestSeam* testSeam = nullptr;  // AttackOptions::testSeam (T2a), null outside tests
    struct SeamShots {
        size_t attacker = 0;
        size_t defender = 0;
    } seamShots;  // the seam's cursors: shots of each role taken so far this attack
    // (unit, men) for each unit the port zeroed during the attack that the original still holds when
    // 00462190 copies the records (48b70e / 48c307 / 48d0a6 / 48dcba): trapped defenders and the
    // 48cd74-deleted attacker.
    std::vector<std::pair<int, int>> menBeforeRemoval;
    // The Firepower row's "after" sums when a wrapper has to take them before returning: the melee tails
    // sample ahead of their stat9 refresh (resolveMeleeAttack). Unset, resolveAttack samples on return.
    std::optional<FirepowerRowSums> firepowerAfter;
};

// A unit's men as 00462190's record copies and 0048f7a0 hold them: `in.menBeforeRemoval`'s entry for a
// unit the port zeroed early, its current men otherwise.
int menHeldAtTail(const AttackStepInputs& in, int unitIdx);

// One sample of the report's Firepower row (#97): per side, the sum over its combat slots of
// round(00465a20(unit) x k), k = 0.01, or 0.05 when the scenario `level=` ([0x4ec18c]) is 3. CR 1 setup
// 00495ea0 takes the "before" sums (4961ef defenders, 496274 attackers) and 0048f7a0 the "after" sums
// (48f867, 48f914), over the same slot arrays with no per-slot gate; 0048fb20 prints after - before
// (48fe0f, 48ff8c). A trapped slot (+0xac 5) still holds its men at 0048f7a0 (menHeldAtTail). The port
// has one attacker slot (the second, 0x519e3c, is an existing bound).
FirepowerRowSums reportFirepowerSums(const AttackStepInputs& in, const std::vector<int>& defenders);

// One shot in the original's order: firepower (004654d0 / 00465830, one draw), severity (00462700, no
// draw), casualties with the leader roll (00462a60 -> 00462b80). `leaderArg` is 00462a60's
// arrival/sentinel argument (0 or 99999 roll, anything else does not); `leaderRearBonus` its +0.05
// (rollLeaderCasualty). The men lost add to *casualtyAccumulator. The one consumer of the T2a test seam's
// firepower override and leader stub.
struct ShotResult {
    int firePower = 0;
    double severity = 0.0;
    CasualtyResult casualties;
};
// `shooterSlotOutcome` scales the firepower (after the seam override) before the severity, as
// scaleBySlotOutcome: 0048dee0's seeded attacker slot (48e133..48e184); 0 elsewhere.
ShotResult fireShot(AttackStepInputs& in, int shooterIdx, int victimIdx, const FirePowerContext& fire,
                    SeverityInputs severity, int leaderArg, bool leaderRearBonus, int* casualtyAccumulator,
                    int shooterSlotOutcome = 0, double defenderScale = 1.0);

// A firepower amount scaled by its shooter's slot outcome: x0.25 for 1 ([0x4ea478]), x1/6 for 2
// ([0x4ea480]), each product rounded by 00475250 (half away from zero); any other value leaves it. The
// melee volleys (0048aba0 48ae3e / 48ae5c, 48b098 / 48b0bf; 0048c510 likewise) and 0048dee0's forward shot.
inline int scaleBySlotOutcome(int amount, int slotOutcome) {
    if (slotOutcome == 1) return roundHalfAway(amount * 0.25);
    if (slotOutcome == 2) return roundHalfAway(amount * (1.0 / 6.0));
    return amount;
}

// fireShot's two halves, for the melee volleys, which compute every firepower first and scale it before
// the severity: the firepower draw (with the seam's override) ...
int shotFirePower(AttackStepInputs& in, int shooterIdx, int victimIdx, const FirePowerContext& fire);
// ... and the casualties of a given 00462700 fraction (00462a60, with its leader roll).
CasualtyResult applyShotCasualties(AttackStepInputs& in, int victimIdx, double severity, int leaderArg,
                                   bool leaderRearBonus, int* casualtyAccumulator);

// AttackResult's leader tallies for one shot; `victimIsAttacker` picks which side's replacement flag the
// result modal reads (string_1 15 for the attacker's leader, 14 for the defender's: gameplay.md §2).
void tallyLeaderCasualty(AttackResult& result, const CasualtyResult& casualties, bool victimIsAttacker);

// The Stage 8 W3 per-attack decrement for one unit: terrain (00466870 health, then 00466730 org; kind 3
// defender, 4 attacker) then, when `severity` is given, hot-lead (004674e0 / 00467640) from that shot's
// 00462700 fraction. applyTerrainStatDamage / applyHotLeadStatDamage carry the RE citations (combat.h).
void applyRoleDecrement(AttackStepInputs& in, int unitIdx, TerrainDamageClass cls, std::optional<double> severity);

// Every wrapper's flat supply -1, when positive (CR 0xd; combat.md Stage 16 T1 Q11). True when charged.
inline bool payOneSupply(BattleUnit& unit) {
    if (unit.supply <= 0) return false;
    unit.supply -= 1;
    return true;
}

// The port's return-shot reach gate (Stage 6 Task 15 Batch C3, combat.md backlog item 1-adjacent): the
// defender fires back only if the attacker's hex is within the defender's OWN weapon reach, max(Range, 1).
bool returnShotInReach(const BattleState& state, const SpreadTable& weapons, int shooterIdx, int targetIdx);

// 00498be0's resolution of one defender slot, into the result: defenderRetreated / defenderDestroyed (the
// notices' flags) and, for a found branch that walked, its move in retreatMoves (the Rout voice, #235, and
// the camera follow, #260).
void recordDefenderRetreat(AttackResult& result, int unitIdx, const RetreatResolution& retreat);

// Both wrapper families record each slot here. Null means fire took the last
// man before the check. Returns true for a trapped or early-deleted slot.
bool recordDefenderOutcome(AttackStepInputs& in, AttackResult& result, int unitIdx,
                           const MoraleOutcomeResult* morale);

// 00497760 at an in-attack site (pins-rout-body.md §7): its record and notices join the attack's, in order; an early
// delete's men join menBeforeRemoval, since the port leaves that removal for the attack's tail (DEVIATION
// #224) and 00462190 reads the record there. Returns true for an early delete. A null `flight` is a no-op.
bool recordRoutFlight(AttackStepInputs& in, AttackResult& result, int unitIdx,
                      const std::optional<RoutFlightResult>& flight);

// resolveAttack's per-defender morale step (moraleCheckWithRoutStore -> resolveDefenderSlotOutcome) folded
// into the result: defenderRetreated / defenderDestroyed for every defender; the outcome kind, retreat hex
// and trapped flag per break. A defender at 0 men is a destroy with no morale check. Returns this
// defender's outcome kind (kNone: it stood). `routCheckRuns` false: 0048dee0 skipped its 00463df0 pass for a
// seeded attacker (48e387), so only a standing prediction gets a retreat check.
CombatOutcomeKind resolveDefenderMorale(AttackStepInputs& in, AttackResult& result, int defenderIdx,
                                        int attackerIdx, int awayFromHex, MoraleOutcome held,
                                        bool routCheckRuns);

}  // namespace cwg2
