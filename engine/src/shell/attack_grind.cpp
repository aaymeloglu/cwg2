#include "shell/attack_grind.h"

#include <cstdio>

#include "rules/combat.h"
#include "rules/turn.h"
#include "rules/movement.h"
#include "rules/rng.h"
#include "rules/stat_roller.h"
#include "shell/combat_log.h"

namespace cwg2 {

namespace {

// "id(name)" using the ROSTER id (the .UDT id column, the id the owner
// passed on the command line) -- deliberately NOT combatLogUnitLabel's
// name-only reading, since --grind-unit's whole point is echoing back the
// id the caller gave, not the state.units index CombatLog's own ATK line
// uses. "?" on an unresolved index, same never-crash-on-a-lookup-miss
// posture combatLogUnitLabel already establishes.
std::string rosterIdLabel(const BattleModel& model, int stateIdx) {
    if (stateIdx < 0 || size_t(stateIdx) >= model.state.units.size()) return "?";
    const BattleUnit& u = model.state.units[size_t(stateIdx)];
    const UnitRecord* r = unitRecordOf(u, model.set.roster);
    if (!r) return "?";
    return std::to_string(r->id) + "(" + r->name + ")";
}

// A comma-joined "id(name)" list, up to `limit` on-board units -- the
// unknown-id error's own "here's something real to copy" suggestion list.
std::string listRealIds(const BattleModel& model, int limit) {
    std::string s;
    int shown = 0;
    for (size_t i = 0; i < model.state.units.size() && shown < limit; ++i) {
        const std::string label = rosterIdLabel(model, int(i));
        if (label == "?") continue;
        if (shown++) s += ", ";
        s += label;
    }
    return s;
}

// The nearest LIVING enemy unit to `defenderIdx` (opposite side, minimum
// rules::hexDistance) -- --grind-attacker's own fallback when the caller
// doesn't name one explicitly. nullopt if the defender's side has no living
// opponent left on the board at all.
std::optional<int> nearestLivingEnemy(const BattleModel& model, int defenderIdx) {
    const BattleUnit& def = model.state.units[size_t(defenderIdx)];
    std::optional<int> best;
    int bestDist = 0;
    for (size_t i = 0; i < model.state.units.size(); ++i) {
        const BattleUnit& u = model.state.units[i];
        if (int(i) == defenderIdx || u.side == def.side || u.men <= 0) continue;
        const int d = hexDistance(u.hexId, def.hexId);
        if (!best || d < bestDist) {
            best = int(i);
            bestDist = d;
        }
    }
    return best;
}

std::string fmt2(double v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.2f", v);
    return buf;
}

}  // namespace

GrindRunResult runAttackGrind(BattleModel model, const SpreadTable& unitTypes, const SpreadTable& weapons,
                              const TerrFxTable& terrFx, const TransFxTable& transFx, const TileInfoTable& tileInfo,
                              const GrindRequest& request) {
    GrindRunResult out;

    const std::optional<int> defenderIdx =
        unitIndexByRosterId(model.state, model.set.roster, request.defenderRosterId);
    if (!defenderIdx) {
        out.ok = false;
        out.error = "cwg2: --grind-unit " + std::to_string(request.defenderRosterId) +
                    " not found on the board. A few valid ids: " + listRealIds(model, 5);
        return out;
    }

    std::optional<int> attackerIdx;
    if (request.attackerRosterId) {
        attackerIdx = unitIndexByRosterId(model.state, model.set.roster, *request.attackerRosterId);
        if (!attackerIdx) {
            out.ok = false;
            out.error = "cwg2: --grind-attacker " + std::to_string(*request.attackerRosterId) +
                        " not found on the board. A few valid ids: " + listRealIds(model, 5);
            return out;
        }
    } else {
        attackerIdx = nearestLivingEnemy(model, *defenderIdx);
        if (!attackerIdx) {
            out.ok = false;
            out.error = "cwg2: --grind-unit " + std::to_string(request.defenderRosterId) +
                        ": no living enemy unit left to attack with (pass --grind-attacker <id> explicitly).";
            return out;
        }
    }

    out.lines.push_back("# grind-unit seed=" + std::to_string(request.seed) +
                        " defender=" + rosterIdLabel(model, *defenderIdx) +
                        " attacker=" + rosterIdLabel(model, *attackerIdx) +
                        " attacks=" + std::to_string(request.attacks) + " " + describeVpRules(model.state.vpRules) +
                        (request.charge ? " charge=1" : ""));

    // #103: a player selects the attacker before ordering it, and the selection's panel draw stores a
    // refreshed stat9 (0044a790 -> 0049d120 49d31b). The grind has no selection, so it stores once here, at
    // the attacker's own hex; resolveAttack's tail store covers every later attack.
    const LiveRuleTables tables{unitTypes, weapons, model.set.map, tileInfo, terrFx, transFx};
    // The opening selection may also be the requested defender (#161).
    if (autoSelectForHalf(model.state, tables) != attackerIdx)
        refreshUnitMorale(model.state, *attackerIdx, tables);

    StdRng rng(request.seed);
    int ran = 0;
    std::string stopReason = "ran the full request";
    std::string mechanism;

    for (int i = 1; i <= request.attacks; ++i) {
        BattleUnit& atkUnit = model.state.units[size_t(*attackerIdx)];
        BattleUnit& defUnit = model.state.units[size_t(*defenderIdx)];
        if (atkUnit.men <= 0) {
            stopReason = "attacker already destroyed";
            break;
        }
        if (defUnit.men <= 0) {
            stopReason = "defender already destroyed";
            break;
        }

        // Bypass 1 (documented): direct hex teleport via BattleState::
        // moveUnit, not a real move order -- this instrument measures
        // combat RESOLUTION, not movement legality/pathing.
        if (hexDistance(atkUnit.hexId, defUnit.hexId) != 1) {
            const auto neighbors = hexNeighbors(defUnit.hexId / 100, defUnit.hexId % 100);
            int destHex = -1;
            for (const auto& [ncol, nrow] : neighbors) {
                const int cand = ncol * 100 + nrow;
                if (model.state.unitsAt(cand).empty()) {
                    destHex = cand;
                    break;
                }
            }
            // Every neighbor already occupied: forced onto the first one
            // anyway (dev bypass -- doesn't respect the 2-unit stacking cap
            // either, since it isn't standing in for a real move order).
            if (destHex < 0) destHex = neighbors[0].first * 100 + neighbors[0].second;
            model.state.moveUnit(*attackerIdx, destHex);
            // The move executor stamps the stepped hex's owner (45c7b1 / 45c951; movement_flow.cpp's own
            // vpOwner write), so owner and occupant agree after the teleport as after a real move. No
            // occupant reorder (placeUnitInRosterOrder would also sort the forced-shared hex). Two gaps,
            // both acceptable for dev tooling: in the forced-shared fallback neighbors[0] can hold an enemy,
            // whose hex then takes the attacker's owner; and no VP award is made, as a real capture would.
            model.state.vpOwner[destHex] = atkUnit.side;
        }

        // Bypass 2 (documented): mp/supply/fired refreshed directly so the
        // dev-irrelevant gates (out of supply, already fired, no MP left for
        // the terrain Attack-cost gate) never reject the attack this loop
        // exists to exercise.
        atkUnit.supply = 99;
        atkUnit.mp = 99;
        atkUnit.fired = false;
        // Bypass 3 (documented): side forced directly -- the ladder's port-only
        // gates require the attacker's side to be the CURRENT side, and this
        // grind is one repeated attacker, not an alternating-halves battle.
        model.state.currentSide = atkUnit.side;

        // The genuine resolveAttack pipeline -- the SAME rules-layer entry
        // point BattleScreen::devIssueAttack ultimately calls.
        // choice=kNone (default) collapses to the identical "stays 1"
        // reading a real modal's own unclicked rest state produces
        // (combat.h's own StackTargetChoice citation), so a defender hex
        // holding 2 occupants never needs a live modal to answer here.
        // Stage 9 Task 11 calibration note: difficulty/timeOfDayBonus are
        // NOT threaded here -- this call keeps its literal-0/0 defaults ON
        // PURPOSE, unlike every real shell call site (BattleScreenInput's
        // own setPaths/setPrefs citation, finalizeAttack). Grind runs are
        // fixed-condition comparisons (same seed, same scenario, before/
        // after a rules change) -- a real Prefs::difficulty/turn-schedule
        // read would make this tool's own trajectory depend on ambient
        // ctx.prefs/GameDataPaths state a `--grind-unit` invocation doesn't
        // otherwise carry, defeating that repeatability. Consequence: this
        // harness's own trajectory is calibrated to Beginner difficulty (P=
        // 65) and day-phase (+0) ONLY -- it diverges from what a real
        // Intermediate/Advanced player, or a night/dawn-dusk turn, actually
        // experiences (Task 11's own shell wiring). Grind-vs-oracle
        // comparisons (attack_grind_test.cpp's acceptance test, playtest
        // notes) stay Beginner/day-calibrated; do not read a grind
        // trajectory as evidence for a non-Beginner or non-day battle.
        AttackOptions grindOpts;  // fixed-condition tool: Beginner, day, Line of Fire off -- all explicit
        grindOpts.eligibility.difficulty = 0;
        grindOpts.eligibility.night = false;
        grindOpts.eligibility.lineOfFire = false;
        grindOpts.eligibility.charge = request.charge ? ChargeIntent::kAccepted : ChargeIntent::kNone;
        grindOpts.chargeRolls = request.chargeRolls;
        // Neither artillery question is asked: a ranged grind attacker never sees the defender withdraw
        // (0x6a) or counterfire (0x6b), so it takes no counter-battery fire (48eda6..48f131).
        const AttackResult result =
            resolveAttack(model.state, *attackerIdx, defUnit.hexId, tables, rng, /*undo=*/nullptr, grindOpts);
        ++ran;
        if (!result.ok) {
            // The numeric AttackRefusal code follows the text: codes 10, 0xb, 0xc and -1 carry none.
            out.lines.push_back("GRIND|i=" + std::to_string(i) + "|REJECTED: " + result.reason +
                                " (code " + std::to_string(static_cast<int>(result.refusal)) + ")");
            stopReason = "attack rejected: " + result.reason + " (code " +
                         std::to_string(static_cast<int>(result.refusal)) + ")";
            break;
        }

        // The anti-flatline column: calcAttackNumberThresholds recomputed
        // straight off the JUST-mutated state -- calcAttackNumber has no
        // hexId/ordering dependency (combat.cpp's own citation), so this
        // reproduces the EXACT band retreatCheck's own internal call used a
        // moment ago inside resolveAttack, whether or not the defender's
        // own outcome just moved/destroyed it.
        const AttackNumberThresholds th = calcAttackNumberThresholds(
            model.state, *defenderIdx, *attackerIdx, unitTypes, weapons, terrFx, transFx, tileInfo, model.set.map);

        // Stage 8 W3: stat7/stat8 (org/health) added alongside the
        // pre-existing stat9 anti-flatline column -- the per-attack
        // decrement package's own direct evidence column, needed by
        // attack_grind_test.cpp's own HARDEE1 acceptance test to confirm
        // the two stats actually erode across repeated attacks (not just
        // stat9's own derived recompute).
        out.lines.push_back(
            "GRIND|i=" + std::to_string(i) +
            "|def=" + rosterIdLabel(model, *defenderIdx) + " men=" + std::to_string(defUnit.men) + "/" +
            std::to_string(defUnit.origMen) + " stat7=" + std::to_string(defUnit.stat7) +
            " stat8=" + std::to_string(defUnit.stat8) + " stat9=" + std::to_string(defUnit.stat9) +
            " outcome=" + outcomeKindStr(result.defenderOutcomeKind) +
            "|att=" + rosterIdLabel(model, *attackerIdx) + " men=" + std::to_string(atkUnit.men) + "/" +
            std::to_string(atkUnit.origMen) + " stat7=" + std::to_string(atkUnit.stat7) +
            " stat8=" + std::to_string(atkUnit.stat8) + " stat9=" + std::to_string(atkUnit.stat9) +
            " outcome=" + outcomeKindStr(result.attackerOutcomeKind) +
            "|cas=att:" + std::to_string(result.attackerCasualties) +
            "/def:" + std::to_string(result.defenderCasualties) + "|attackNumber=" + fmt2(th.attackNumber) +
            " vs retreat=" + fmt2(th.retreatConstant) + " rout=" + fmt2(th.routConstant) +
            "|morale=att:" + signedFieldDiagnostic(result.attackerMoraleChange) +
            "/def:" + signedFieldDiagnostic(result.defenderMoraleChange));
        if (isMeleeDispatch(result.dispatch))
            out.lines.push_back("GRIND-MELEE|i=" + std::to_string(i) + "|" + meleeLogFields(result));
        if (result.charged && request.chargeRolls > 0)
            out.lines.push_back("GRIND-CHARGE|i=" + std::to_string(i) + "|rolls=" + std::to_string(request.chargeRolls) +
                                "|cost=" + std::to_string(result.chargeCost));
        for (const DecrementRecord& d : result.decrementLog)
            out.lines.push_back("GRIND-DEC|i=" + std::to_string(i) + "|" + decrementLogFields(d));

        const bool defenderBroke = result.defenderOutcomeKind != CombatOutcomeKind::kNone;
        const bool attackerBroke = result.attackerOutcomeKind != CombatOutcomeKind::kNone;
        if (defenderBroke || attackerBroke) {
            const bool brokeSideIsDefender = defenderBroke;
            const CombatOutcomeKind brokeKind =
                brokeSideIsDefender ? result.defenderOutcomeKind : result.attackerOutcomeKind;

            std::string via;
            if (brokeKind == CombatOutcomeKind::kSurrenderDestroy) {
                // Fix round (team-lead spec review): resolveAttack's own
                // men<=0 short-circuit -- BOTH sides, the defender loop and
                // the attacker side -- sets kSurrenderDestroy DIRECTLY off a dead unit WITHOUT
                // running moraleCheckWithRoutStore; routCheck/retreatCheck
                // never ran. The prior version blamed a morale-check
                // mechanism on EVERY non-kNone outcome including this one --
                // a real BULL1 grind proved a 1-man defender wiped by plain
                // casualties printed a false "via routCheck" claim, reasoned
                // from a post-hoc attackNumber computed on an ALREADY-DEAD
                // unit. For the DEFENDER it is also possible (not
                // distinguished here) for kSurrenderDestroy to arise from a
                // REAL routCheck/retreatCheck outcome that then found no
                // legal retreat hex (00498be0's trapped arm); the attacker is
                // removed by morale only through 00497760's early delete, which
                // reports outcome kRout, not kSurrenderDestroy (#224).
                via = "destroyed by casualties -- no morale check ran";
            } else {
                // kRout/kRetreat only ever come from moraleCheckWithRoutStore's
                // routCheck-then-retreatCheck pair (defender loop or attacker
                // slot alike) -- a real morale check DID run here, so the
                // routCheck-vs-retreatCheck attribution below is meaningful.
                // routCheck ONLY ever returns kRout (never kRetreat, combat.h's
                // own MoraleOutcome citation), and retreatCheck's own kRout/
                // kRetreat path is UNREACHABLE once attackNumber has already
                // cleared its own retreatConstant (retreatCheck returns
                // kStandFast immediately in that band, combat.cpp's own
                // citation) -- so an outcome alongside
                // attackNumber>=retreatConstant can only have come from
                // routCheck. Below that band, retreatCheck's own attackNumber/
                // well-supported-ratio gate is at least equally plausible as
                // routCheck's own breakpoint/ratio gates -- this reads
                // honestly as "ambiguous" rather than guessing.
                const AttackNumberThresholds brokeTh =
                    brokeSideIsDefender ? th
                                       : calcAttackNumberThresholds(model.state, *attackerIdx, *defenderIdx,
                                                                    unitTypes, weapons, terrFx, transFx, tileInfo,
                                                                    model.set.map);
                via = brokeTh.attackNumber >= brokeTh.retreatConstant
                          ? "routCheck (attackNumber already cleared retreatCheck's own retreat "
                            "threshold -- retreatCheck itself would have stood the unit fast)"
                          : "retreatCheck-or-routCheck (attackNumber below the retreat threshold -- "
                            "not distinguishable from the result alone)";
            }
            mechanism = (brokeSideIsDefender ? "defender " : "attacker ") + std::string(outcomeKindStr(brokeKind)) +
                        " via " + via;
            stopReason = "defender=" + std::string(outcomeKindStr(result.defenderOutcomeKind)) +
                        " attacker=" + std::string(outcomeKindStr(result.attackerOutcomeKind));
            break;
        }
    }

    out.lines.push_back("GRIND-SUMMARY|ran=" + std::to_string(ran) + "/" + std::to_string(request.attacks) +
                        "|stopped=" + stopReason + (mechanism.empty() ? "" : "|mechanism=" + mechanism));
    return out;
}

}  // namespace cwg2
