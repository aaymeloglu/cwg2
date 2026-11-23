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

struct AttackTestSeam;

// The per-shot steps both exchange bodies share: resolveAttack's ranged / short body (combat.cpp) and
// resolveMeleeAttack (melee_resolution.cpp). One attack's inputs, built once by resolveAttack.
struct AttackStepInputs {
    BattleState& state;
    const RuleTables& tables;
    ScenarioMap& liveMap;         // tables.map, writable: the tails' Abatis strip (#61, stripAbatisAt)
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
};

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
ShotResult fireShot(AttackStepInputs& in, int shooterIdx, int victimIdx, const FirePowerContext& fire,
                    SeverityInputs severity, int leaderArg, bool leaderRearBonus, int* casualtyAccumulator);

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

// resolveAttack's per-defender morale step (moraleCheckWithRoutStore -> resolveDefenderSlotOutcome) folded
// into the result: defenderRetreated / defenderDestroyed for every defender; the outcome kind, retreat hex
// and trapped flag for the primary one. A defender at 0 men is a destroy with no morale check. Returns this
// defender's outcome kind (kNone: it stood).
CombatOutcomeKind resolveDefenderMorale(AttackStepInputs& in, AttackResult& result, int defenderIdx,
                                        int attackerIdx, int awayFromHex, bool coverRearState,
                                        int primaryDefenderIdx);

}  // namespace cwg2
