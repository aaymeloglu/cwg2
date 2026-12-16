#include "rules/morale_history.h"
#include "rules/attack_steps.h"

#include <algorithm>
#include <vector>

#include "rules/attack_test_seam.h"
#include "rules/fire_estimate.h"
#include "rules/movement.h"  // hexDistance
#include "rules/retreat.h"

namespace cwg2 {
namespace {

// AttackTestSeam's firepower consumer (Stage 16 T2a; contract in attack_test_seam.h): `computed` is the
// shot's attackFirePowerTotal result, called whether or not a seam is set; the shooter role's next amount,
// when the seam has one, replaces it.
int firePowerFor(AttackStepInputs& in, int shooterIdx, int computed) {
    if (!in.testSeam) return computed;
    const bool attackerShot = shooterIdx == in.attackerIdx;
    const std::vector<int>& amounts = attackerShot ? in.testSeam->attackerFirePower : in.testSeam->defenderFirePower;
    size_t& next = attackerShot ? in.seamShots.attacker : in.seamShots.defender;
    return next < amounts.size() ? amounts[next++] : computed;
}

// applyCasualtySeverity's arrivalHexOrSentinel when the seam skips the leader rolls: any value but 0/99999
// skips 00462a60's leader roll (rollLeaderCasualty) without a draw.
constexpr int kSkipLeaderRoll = -1;
int leaderArgFor(const AttackTestSeam* seam, int leaderArg) {
    return seam && seam->noLeaderHit ? kSkipLeaderRoll : leaderArg;
}

}  // namespace

int menHeldAtTail(const AttackStepInputs& in, int unitIdx) {
    for (const auto& [unit, men] : in.menBeforeRemoval)
        if (unit == unitIdx) return men;
    return in.state.units[size_t(unitIdx)].men;
}

FirepowerRowSums reportFirepowerSums(const AttackStepInputs& in, const std::vector<int>& defenders) {
    const RuleTables t = in.tables;
    const double scale = in.state.scenarioLevel == 3 ? 0.05 : 0.01;  // 0048f7a0 / 00495ea0 on [0x4ec18c]
    const auto term = [&](int idx) {
        return roundHalfAway(unitFireEstimate(in.state, idx, t.unitTypes, t.weapons, in.rolls.difficulty,
                                              menHeldAtTail(in, idx)) * scale);
    };
    FirepowerRowSums sums;
    sums.attacker = term(in.attackerIdx);
    for (int defenderIdx : defenders) sums.defenders += term(defenderIdx);
    return sums;
}

int shotFirePower(AttackStepInputs& in, int shooterIdx, int victimIdx, const FirePowerContext& fire) {
    const RuleTables t = in.tables;
    return firePowerFor(in, shooterIdx,
                        attackFirePowerTotal(in.state, shooterIdx, victimIdx, t.unitTypes, t.weapons, t.terrFx,
                                             t.transFx, t.tileInfo, t.map, in.rng, fire, in.rolls.difficulty));
}

CasualtyResult applyShotCasualties(AttackStepInputs& in, int shooterIdx, int victimIdx, double severity, int leaderArg,
                                   bool leaderRearBonus, int* casualtyAccumulator) {
    // 00462a60 returns the struck leader. Replacement may change the unit's
    // leader index and grow the leader table before the history calls.
    const auto& victim = in.state.units[size_t(victimIdx)];
    const int leaderIdx = victim.leaderIdx;
    auto result = applyCasualtySeverity(in.state, victimIdx, severity, casualtyAccumulator,
                                        leaderArgFor(in.testSeam, leaderArg), leaderRearBonus, in.tables.unitTypes,
                                        in.tables.weapons, in.rng);
    if (result.leaderRolled)
        applyLeaderHistory(in.state, victim, in.state.units[size_t(shooterIdx)], in.state.leaders[size_t(leaderIdx)],
                           victimIdx == in.attackerIdx);
    return result;
}

double rangedTargetMultiplier(size_t count, int defenderRange, StackTargetChoice choice) {
    if (count == 1 && defenderRange > 1) return 1.5;
    if (count != 2) return 1.0;
    if (choice != StackTargetChoice::kJustArtillery) return 0.75;
    return defenderRange > 1 ? 1.25 : 0.25;
}

ShotResult fireShot(AttackStepInputs& in, int shooterIdx, int victimIdx, int amount,
                    SeverityInputs severity, int leaderArg, bool leaderRearBonus, int* casualtyAccumulator) {
    const RuleTables t = in.tables;
    ShotResult shot;
    shot.severity = attackSeverity(in.state, victimIdx, shooterIdx, amount, t.unitTypes, t.weapons, t.terrFx,
                                   t.transFx, t.tileInfo, t.map, severity);
    shot.casualties = applyShotCasualties(in, shooterIdx, victimIdx, shot.severity, leaderArg, leaderRearBonus,
                                          casualtyAccumulator);
    return shot;
}

void tallyLeaderCasualty(AttackResult& result, const CasualtyResult& casualties, bool victimIsAttacker) {
    if (casualties.leaderRolled) result.leadersCasualty++;
    if (casualties.leaderReplaced) {
        result.leadersReplaced++;
        // Pass-4 item 4: the side whose leader was replaced picks the modal's string.
        (victimIsAttacker ? result.attackerLeaderReplaced : result.defenderLeaderReplaced) = true;
    }
}

// Stage 9 ledger 11 fold: the repeated "terrain component, then -- if a severity is available -- the
// hot-lead component" per-attack decrement shape (Stage 8 W3). `cls` distinguishes defender-role (kDefend)
// from attacker-role (kAttack) decrements; `severity` absent means "terrain only".
void applyRoleDecrement(AttackStepInputs& in, int unitIdx, TerrainDamageClass cls, std::optional<double> severity) {
    const RuleTables t = in.tables;
    applyTerrainStatDamage(in.state, unitIdx, cls, t.unitTypes, t.map, t.tileInfo, t.terrFx, t.transFx, in.rolls);
    if (severity) applyHotLeadStatDamage(in.state, unitIdx, cls, *severity, in.rolls);
}

bool returnShotInReach(const BattleState& state, const SpreadTable& weapons, int shooterIdx, int targetIdx) {
    const BattleUnit& shooter = state.units[size_t(shooterIdx)];
    // Melee weapons read Range==0; their reach is adjacency (1 hex). NOTE (deferred, combat.md item 1): this
    // uses `max(range,1)` with no `+1` slack, unlike the forward reach rung (withinWeaponReach, both ladders).
    // The asymmetry is intentional-for-now (the original's exact return-reach isn't pinned -- it stays with
    // the future WEAPON.TXT accuracy model); do NOT "fix" it to match without that data. An artillery attack
    // stays one-sided: a defender of Range 1 six hexes away is out of reach and the attacker takes 0. This is
    // a behavioral range-reach gate, NOT the full WEAPON.TXT range-accuracy array (+0x9c, 16-col), which stays
    // UNPORTED (combat.md backlog item 1).
    const int defenderReach = std::max(weaponIntCol(shooter, weapons, "Range", 0), 1);
    return hexDistance(shooter.hexId, state.units[size_t(targetIdx)].hexId) <= defenderReach;
}

void recordDefenderRetreat(AttackResult& result, int unitIdx, const RetreatResolution& retreat) {
    result.defenderRetreated = result.defenderRetreated || retreat.retreated;
    result.defenderDestroyed = result.defenderDestroyed || retreat.destroyed;
    if (retreat.walked) result.retreatMoves.push_back(RetreatMove{unitIdx, retreat.walkedHexes});
}

bool recordRoutFlight(AttackStepInputs& in, AttackResult& result, int unitIdx,
                      const std::optional<RoutFlightResult>& flight) {
    if (!flight) return false;
    result.routFlights.push_back(flight->record);
    result.routNotices.insert(result.routNotices.end(), flight->notices.begin(), flight->notices.end());
    if (flight->record.exit != RoutExit::kEarlyDelete) return false;
    in.menBeforeRemoval.emplace_back(unitIdx, flight->menBeforeRemoval);
    return true;
}

bool recordDefenderOutcome(AttackStepInputs& in, AttackResult& result, int unitIdx,
                           const MoraleOutcomeResult* morale) {
    const auto kind = morale ? morale->kind : CombatOutcomeKind::kSurrenderDestroy;
    const int hex = morale ? morale->retreatHexId : -1;
    const bool trapped = morale && morale->retreat.destroyed;
    if (unitIdx == result.defenderIdx) {
        result.defenderOutcomeKind = kind;
        result.defenderRetreatHexId = hex;
        result.defenderTrappedDestroyed = trapped;
    }
    if (!morale) result.defenderDestroyed = true;
    // A zero-men slot may be visited again in exchange 2 after it already died.
    const bool alreadyDestroyed = !morale && std::any_of(
        result.defenderBreaks.begin(), result.defenderBreaks.end(), [unitIdx](const DefenderBreak& b) {
            return b.unitIdx == unitIdx && b.kind == CombatOutcomeKind::kSurrenderDestroy;
        });
    bool earlyDelete = false;
    if (morale) {
        const auto& retreat = morale->retreat;
        result.supplyCaptured[0] += morale->supplyCaptured;  // counter 0: 6026cc
        recordDefenderRetreat(result, unitIdx, retreat);
        if (trapped) in.menBeforeRemoval.emplace_back(unitIdx, retreat.menBeforeRemoval);
        earlyDelete = recordRoutFlight(in, result, unitIdx, morale->flight);
    }
    if (kind != CombatOutcomeKind::kNone && !alreadyDestroyed) {
        const bool fled = morale && morale->flight && morale->flight->record.exit == RoutExit::kFled;
        result.defenderBreaks.push_back({unitIdx, kind, hex, trapped, fled, result.retreatMoves.size(),
                                         result.routFlights.size(), result.routNotices.size()});
    }
    return trapped || earlyDelete;
}

CombatOutcomeKind resolveDefenderMorale(AttackStepInputs& in, AttackResult& result, int defenderIdx,
                                        int attackerIdx, int awayFromHex, MoraleOutcome held,
                                        bool routCheckRuns) {
    BattleState& state = in.state;
    // Called once per defender from the ranged and short morale loop, after all forward fire and the flat
    // -1 (#50). Port bound (WATCH S15-B3, ranged half): the defender's 00498be0 resolution runs here beside
    // its check; the original runs every check first. The melee wrappers resolve their defenders in
    // melee_resolution.cpp.
    if (state.units[size_t(defenderIdx)].men > 0) {
        // 0048e740's [0x4f9ef8]; 0048dee0 (kShortNoReturn) reads the last 0048e740's flag, taken as 0 there.
        // 0048dee0 lifts the attacker (004974c0, 48e440..48e454) before its defender loop and re-places it only
        // in 00498990 (498b19), so each defender's 00498be0 and 00497760 run without it: no ZOC from it in the
        // flee flood or 00414e30. Its check (00463f20) sees it on its hex (DEVIATION #51). 0048e740 never lifts.
        const int lifted = result.dispatch == CombatDispatch::kShortNoReturn ? attackerIdx : -1;
        const MoraleOutcomeResult morale =
            resolveMoraleOutcome(state, defenderIdx, attackerIdx, awayFromHex, in.tables, in.rolls, in.rng,
                                 /*coverRearState=*/false, routCheckRuns, result.friendlyFire, lifted, held);
        recordDefenderOutcome(in, result, defenderIdx, &morale);
        return morale.kind;
    }
    recordDefenderOutcome(in, result, defenderIdx, nullptr);
    return CombatOutcomeKind::kSurrenderDestroy;
}

}  // namespace cwg2
