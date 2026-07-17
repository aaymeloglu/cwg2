#include "rules/ai_planner.h"

#include <algorithm>
#include <climits>

#include "gamedata/roster.h"
#include "rules/combat.h"    // hexDistance, unitClassOf, weaponIntCol, withinWeaponReach
#include "rules/movement.h"  // hexNeighbors

namespace cwg2 {

namespace {

// ai_DrlFormGroups' own 35-slot phase-list cap (ai.md: "a 0x8c-byte
// (35xuint32) buffer of unit indices... up to the 35-slot cap").
constexpr size_t kMaxGroupPhaseUnits = 35;
// MAX_AI_GROUPS (0x32=50) minus the group-0 placeholder this port doesn't
// model (AiGroup's own header citation: group 0 never gets real phase-0
// members in the original either, so omitting it changes nothing
// observable).
constexpr size_t kMaxAiGroups = 49;

// ---- Group formation: ai_DrlFormGroups (0043be70) ------------------------

// ai_DrlGetUnitOrgGroupKey (0043c0d0) -- FIX ROUND (spec-review correction):
// PINNED, not approximated. org.md pins all three command-chain ancestor
// fields (`00408b70`'s own join, raw @+0x90/+0x98/+0xa0 -- corpsOrgId/
// divisionOrgId/brigadeOrgId, roster.h's own citation), settling ai.md's
// "+0x98/+0xa0... new to this lane" flag: field 16 IS +0x98
// (divisionOrgId), field 17 IS +0xa0 (brigadeOrgId). ai.md's own read of
// FUN_0044ae70 (tried first)/FUN_0044ad80 (99999-sentinel fallback): both
// branch on `DAT_004ec18c==2`; the port's OWN already-fixed convention for
// that global (battlefield.md: fixed to Corps level, algebraically 0, != 2)
// selects each function's ELSE branch -- FUN_0044ae70's else reads +0xa0
// (brigadeOrgId), FUN_0044ad80's else reads +0x98 (divisionOrgId). Net:
// the LIVE key is brigadeOrgId, falling back to divisionOrgId only when
// brigadeOrgId is the `99999` "none" sentinel (org.md: real for corps/
// division-level org nodes) -- brigade-level grouping, NOT corps-level
// (the prior pass's corpsOrgId substitution was materially coarser than
// the original, a genuine bug this fix round corrects, not a relabeled
// approximation).
//
// Residual, still-approximated tail: if BOTH brigadeOrgId and
// divisionOrgId are sentinel/unresolved (a unit whose own org node sits at
// corps level or higher -- rare per org.md's near-100% brigade-resolution
// corpus figures), ai_DrlGetUnitOrgGroupKey's own assert
// ("ID>0 && ID<NO_NOTHING") implies the original never actually reaches
// this tail in practice; this port falls back to corpsOrgId, then to an
// isolated one-unit key, rather than asserting/crashing -- never invents a
// shared key for two units this port can't prove share one.
int groupKey(const BattleState& state, const Roster& roster, int unitIdx) {
    const auto& u = state.units[size_t(unitIdx)];
    if (u.rosterIndex < 0 || size_t(u.rosterIndex) >= roster.units.size()) return -1000000 - unitIdx;
    const UnitRecord& rec = roster.units[size_t(u.rosterIndex)];
    const int orgIdx = roster.orgIndex(rec);
    if (orgIdx < 0) return -1000000 - unitIdx;
    const OrgRecord& org = roster.orgs[size_t(orgIdx)];
    constexpr int kNoAncestor = 99999;  // org.md's own "no such ancestor" sentinel
    if (org.brigadeOrgId != 0 && org.brigadeOrgId != kNoAncestor) return org.brigadeOrgId;
    if (org.divisionOrgId != 0 && org.divisionOrgId != kNoAncestor) return org.divisionOrgId;
    if (org.corpsOrgId != 0 && org.corpsOrgId != kNoAncestor) return org.corpsOrgId;
    return -1000000 - unitIdx;
}

std::vector<AiGroup> formGroups(const BattleState& state, const Roster& roster, int side) {
    std::vector<int> candidates;
    for (size_t i = 0; i < state.units.size(); ++i) {
        const auto& u = state.units[i];
        if (u.side != side) continue;
        // APPROXIMATION (ai_DrlIsUnitSelectable, 00475930, unopened): "alive"
        // (men>0) is the one condition clearly necessary for group
        // membership; the real gate's finer conditions (supply? in-progress
        // formation change?) were not traced this pass.
        if (u.men <= 0) continue;
        candidates.push_back(static_cast<int>(i));
    }

    std::vector<AiGroup> groups;
    std::vector<bool> claimed(candidates.size(), false);
    for (size_t i = 0; i < candidates.size(); ++i) {
        if (claimed[i]) continue;
        if (groups.size() >= kMaxAiGroups) break;

        AiGroup g;
        g.active = true;
        const int key = groupKey(state, roster, candidates[i]);
        g.phase0.push_back(candidates[i]);
        claimed[i] = true;
        for (size_t j = i + 1; j < candidates.size() && g.phase0.size() < kMaxGroupPhaseUnits; ++j) {
            if (claimed[j]) continue;
            if (groupKey(state, roster, candidates[j]) == key) {
                g.phase0.push_back(candidates[j]);
                claimed[j] = true;
            }
        }
        groups.push_back(std::move(g));
    }
    return groups;
}

// ---- Posture: the 5 predicates, ai_DrlFormGroups' own formation pass -----

void assignPosture(const BattleState& state, AiGroup& g, const SpreadTable& unitTypes,
                   const SpreadTable& weapons) {
    // Checked in this order, later wins, no early exit [RE ai.md].
    g.posture = AiPosture::kDefault;  // 0x7d2, the pre-predicate seed

    // kOrgEchelon (0x7d5): APPROXIMATED to always-false. ai.md's own finding
    // under this port's already-fixed DAT_004ec18c=Corps-level convention
    // (battlefield.md): "this predicate's 0x7d5 branch is practically
    // unreachable in ordinary scripted-scenario play" -- not a new guess,
    // ai.md's own text.
    // (no-op)

    bool anyRanged = false;
    int lightCount = 0;
    int engineerCount = 0;
    bool anyNaval = false;
    for (int idx : g.phase0) {
        const auto& u = state.units[size_t(idx)];
        // ai_DrlGroupHasRangedUnit [RE ai.md, fully pinned].
        if (weaponIntCol(u, weapons, "Range", 0) > 1) anyRanged = true;
        const int cls = unitClassOf(u, unitTypes);
        // ai_DrlGroupMajorityLightUnits: classes {3,5,6} = Specialist/Cavalry/Scout [RE ai.md].
        if (cls == 3 || cls == 5 || cls == 6) ++lightCount;
        // ai_DrlGroupHasNavalUnit: classes {0xb,0xc} = Frigate/Gunboat [RE ai.md].
        if (cls == 0xb || cls == 0xc) anyNaval = true;
        // ai_DrlGroupMajorityEngineer: class 2 = Engineer [RE ai.md].
        if (cls == 2) ++engineerCount;
    }
    const bool haveMembers = !g.phase0.empty();
    if (anyRanged) g.posture = AiPosture::kRanged;
    // "more than half" -- raw-PE-verified strict >0.5 threshold [RE ai.md].
    if (haveMembers && lightCount * 2 > static_cast<int>(g.phase0.size())) g.posture = AiPosture::kMajorityLight;
    if (anyNaval) g.posture = AiPosture::kNaval;
    if (haveMembers && engineerCount * 2 > static_cast<int>(g.phase0.size())) g.posture = AiPosture::kMajorityEngineer;
}

// ---- Strategy: ai_CalculateGlobalStrategy (0043af20) ----------------------

int calculateGlobalStrategy(const BattleState& state, int side, const AiPrefs& prefs, Rng& chanceRng) {
    const int other = 1 - side;
    auto totalMen = [&](int s) {
        long total = 0;
        for (const auto& u : state.units)
            if (u.side == s) total += u.men;
        return total;
    };
    // APPROXIMATION (ai_CalcVpHexRatio/ai_CalcMenRatio, FUN_0043b2f0/
    // 0043b250, unopened): substitutes the closest available BattleState
    // data (accrued VP, total current `men`) for the real formula's two
    // ratio inputs, averaged rather than separately weighted -- the real
    // weighting is part of the same unopened interior. +1 on both sides of
    // each ratio avoids a division by zero when either side has been wiped.
    const double vpRatio =
        (state.vpAccrued[size_t(side)] + 1.0) / (state.vpAccrued[size_t(other)] + 1.0);
    const double menRatio = (static_cast<double>(totalMen(side)) + 1.0) /
                            (static_cast<double>(totalMen(other)) + 1.0);
    const double combined = (vpRatio + menRatio) / 2.0;

    // [RE ai.md, CORRECTED polarity]: strategy 0=Attack, 1=Defend.
    int strategy = combined >= prefs.attackThreshold ? 0 : 1;

    // [RE ai.md]: "a rand()%100 < g_AiGlobalChangeChance gate ... randomly
    // flips the standing strategy per turn." This port's planAiTurn is pure/
    // stateless per call (Task 13's own brief) -- there is no persisted
    // "standing" g_AiGlobalStrategy to flip independently of this turn's own
    // fresh computation, so this flips THIS call's freshly-computed value
    // rather than a carried-forward one. A Task 14/15 extension that threads
    // the previous call's AiPlan::globalStrategy back in as the "standing"
    // value (flipping THAT instead of `strategy` above) would close this gap
    // if cross-turn stickiness ever needs to be exact.
    if (chanceRng.roll(0, 99) < prefs.changeChance) strategy = 1 - strategy;
    return strategy;
}

// ---- Order assignment: ai_AssignGroupOrders (0043b420), no-HQ scope only -

void assignGroupOrders(std::vector<AiGroup>& groups, int strategy) {
    for (auto& g : groups) {
        if (!g.active) continue;
        // APPROXIMATION (viability gate, FUN_0043b3e0, unopened): a group
        // with no phase-0 members can't act. ai.md pins the FAILURE EFFECT
        // (order=5, idle) even though the real gate's own condition stays
        // opaque -- "5" is confirmed as the idle/no-order code independent
        // of this approximation.
        if (g.phase0.empty()) {
            g.order = AiGroupOrder::kIdle;
            continue;
        }
        // No-HQ fallback baseline ONLY (Task 13's own scope -- ai.md's own
        // HQ-lookup FUN_0043b840 interior is unopened; this port never
        // resolves an HQ, always taking the "==99999, no HQ found" branch).
        // [RE ai.md, CORRECTED polarity]: strategy 0=Attack -> order 6;
        // 1=Defend -> order 8.
        //
        // ai.md's own "applied immediately if the group had no prior order,
        // or gated by rand()%100 < hqOrderFromGlobalChangeChance otherwise"
        // branch is NOT modeled here: this port's groups are freshly formed
        // every planAiTurn call (no cross-turn group identity to carry a
        // "prior order" forward, per this file's own pure/stateless
        // design), so "had no prior order" is unconditionally true and the
        // change-chance gate never evaluates. hqOrderFromGlobalChangeChance/
        // groupOrderFromHqChangeChance stay fully wired and tested at the
        // aiprefs LOADER level (aiprefs_test.cpp); a Task 14/15 extension
        // threading a previous turn's AiPlan back in is what would make
        // this gate live.
        g.order = strategy == 0 ? AiGroupOrder::kAttack : AiGroupOrder::kDefend;
    }
}

// ai_AssignDefensiveGroupOrder (0043bbb0), reduced scope: only the
// deterministic posture==kNaval -> Retreat assignment. The order==8 -> 9/10
// escalation (FUN_00435210/00436fc0/00437020, all unopened) and the
// posture==kMajorityEngineer fallback-hex reuse (FUN_004375f0, unopened) are
// APPROXIMATED OUT: ai.md's own fix round PROVED the kMajorityEngineer
// branch's own "already found a fallback hex" test reads genuinely
// uninitialized stack memory whenever order != 8 in the same call ("Port
// guidance: do not attempt to faithfully replicate stack-garbage-dependent
// behavior; the honest interpretation is 'leave the objective hex
// unchanged'... equivalent to always reading the 99999 sentinel") -- this
// port takes that guidance literally: the kMajorityEngineer branch is a
// no-op here, and the order==8 escalation is left unimplemented rather than
// invented. defensiveVpWeight/defensiveMoraleWeight are consequently NOT
// consumed by this file (they stay fully tested at the aiprefs loader
// level) -- both only ever fed the escalation's own defensive-score formula
// this port doesn't build.
void assignDefensiveGroupOrder(AiGroup& g) {
    if (g.phase0.empty() || g.order == AiGroupOrder::kIdle) return;
    if (g.posture == AiPosture::kNaval) g.order = AiGroupOrder::kRetreat;  // [RE ai.md]
}

// Closing clamp [RE ai.md]: "if the group's posture isn't 0x7d5 and a
// reachability count (FUN_0043bb30) is <0x32, forces +0x28=8 (Defend)
// regardless of the above." APPROXIMATION (FUN_0043bb30, unopened):
// substitutes countEnemiesWithinRange (this file's own pinned primitive,
// see its header citation) around the group's first unit, radius chosen
// generously (20 hexes) as a stand-in for "how much resistance is out
// there" -- the real function's own radius/mechanism was never traced.
void applyClosingClamp(const BattleState& state, AiGroup& g) {
    if (g.phase0.empty() || g.order == AiGroupOrder::kIdle) return;
    if (g.posture == AiPosture::kOrgEchelon) return;
    const int firstUnit = g.phase0.front();
    const int reach =
        countEnemiesWithinRange(state, firstUnit, state.units[size_t(firstUnit)].hexId, 20);
    if (reach < 0x32) g.order = AiGroupOrder::kDefend;
}

// Objective hex (+0xc/+0x14, folded into AiGroup::objectiveHex).
int computeObjectiveHex(const BattleState& state, const AiGroup& g) {
    if (g.phase0.empty()) return -1;
    const int firstUnit = g.phase0.front();
    const int fromHex = state.units[size_t(firstUnit)].hexId;
    const int side = state.units[size_t(firstUnit)].side;

    if (g.order == AiGroupOrder::kAttack || g.order == AiGroupOrder::kAggressiveAttack) {
        // APPROXIMATION (FUN_00435120, the combat-line objective pick,
        // unopened): nearest enemy-occupied hex substitutes for the real
        // combat-line target.
        int best = -1, bestDist = INT_MAX;
        for (const auto& u : state.units) {
            if (u.side == side || u.men <= 0) continue;
            const int d = hexDistance(fromHex, u.hexId);
            if (d < bestDist) {
                bestDist = d;
                best = u.hexId;
            }
        }
        return best != -1 ? best : fromHex;
    }

    // Defend/Retreat/idle: nearest own-owned hex. APPROXIMATION
    // (ai_DrlFindOwnedObjectiveHex, 0043ba70): the real function scans a
    // per-side ownership marker array this port doesn't parse
    // (g_MapHexGrid[...]+0x98); state.vpOwner is this port's own available
    // ownership data and matches the original function's documented ROLE
    // ("find the nearest reachable friendly-owned objective hex") closely.
    int best = -1, bestDist = INT_MAX;
    for (const auto& [hexId, owner] : state.vpOwner) {
        if (owner != side) continue;
        const int d = hexDistance(fromHex, hexId);
        if (d < bestDist) {
            bestDist = d;
            best = hexId;
        }
    }
    return best != -1 ? best : fromHex;
}

// ---- Emission: ai_DrlEmitGroupOrders (004a7bb0) ---------------------------

void emitForGroup(const BattleState& state, AiGroup& g, int groupIndex, const SpreadTable& unitTypes,
                  const SpreadTable& weapons, int strategy, int totalTurns, Rng& chanceRng,
                  std::vector<AiOrder>& orders) {
    if (!g.active || g.phase0.empty()) return;

    // Phase 0 only -- phase 1/2 lists are never populated (AiGroup's own
    // citation), so ai_DrlEmitGroupOrders' 3-phase loop naturally emits
    // nothing for phases 1/2 as a direct structural consequence.
    int decision = g.order;

    if (g.order != AiGroupOrder::kIdle) {
        switch (g.posture) {
            case AiPosture::kMajorityLight: decision = 0xc; break;
            case AiPosture::kOrgEchelon:
            case AiPosture::kMajorityEngineer: decision = 0xb; break;
            case AiPosture::kNaval: decision = 0xd; break;
            default: break;  // kDefault, kRanged -- decision stays at group.order
        }

        // Rest-forcing override, strategy-keyed [RE ai.md, CORRECTED
        // polarity]: Defend(1) forces Rest unconditionally; Attack(0) forces
        // Rest only when this isn't the scenario's last turn AND a
        // hardcoded, NON-aiprefs rand()%100<20 gate hits. The resupply-
        // schedule-table override (a separate value==1/2/3 lookup, "table/
        // index not otherwise traced this pass") is NOT modeled -- genuinely
        // unopened, no substitute invented.
        const bool lastTurn = totalTurns > 0 && state.turn >= totalTurns;
        if (strategy == 1) {
            decision = 5;
        } else if (!lastTurn && chanceRng.roll(0, 99) < 20) {
            decision = 5;
        }
    }

    for (int unitIdx : g.phase0) {
        if (auto order = emitArmForUnit(state, unitIdx, groupIndex, g, decision, unitTypes, weapons))
            orders.push_back(*order);
    }
}

}  // namespace

// ---- Public pure tactics helpers ------------------------------------------

int countEnemiesWithinRange(const BattleState& state, int unitIdx, int hexId, int radius) {
    if (unitIdx < 0 || size_t(unitIdx) >= state.units.size()) return 0;
    const int side = state.units[size_t(unitIdx)].side;
    int count = 0;
    for (const auto& u : state.units) {
        if (u.side == side || u.men <= 0) continue;
        if (hexDistance(hexId, u.hexId) <= radius) ++count;
    }
    return count;
}

bool shouldDigInInstead(const BattleState& state, int unitIdx) {
    if (unitIdx < 0 || size_t(unitIdx) >= state.units.size()) return false;
    return countEnemiesWithinRange(state, unitIdx, state.units[size_t(unitIdx)].hexId, 2) != 0;
}

int bestAdjacentAttackHex(const BattleState& state, int unitIdx, const SpreadTable& weapons) {
    const auto& u = state.units[size_t(unitIdx)];
    const int range = weaponIntCol(u, weapons, "Range", 0);
    const int col = u.hexId / 100;
    const int row = u.hexId % 100;

    auto nearestEnemyDist = [&](int hexId) {
        int best = INT_MAX;
        for (const auto& v : state.units) {
            if (v.side == u.side || v.men <= 0) continue;
            best = std::min(best, hexDistance(hexId, v.hexId));
        }
        return best;
    };

    int bestHex = u.hexId;
    int bestScore = nearestEnemyDist(u.hexId);  // baseline, per ai.md's own "starting from the unit's own current-hex score"
    for (const auto& [nc, nr] : hexNeighbors(col, row)) {
        if (nc < 0 || nr < 0) continue;  // APPROXIMATION: no ScenarioMap here, only a cheap negative-coordinate sanity filter
        const int hex = nc * 100 + nr;
        // "not already in direct-attack range" [RE ai.md] -- reuses
        // combat.h's own withinWeaponReach rather than re-deriving the
        // melee/ranged reach rule a second time.
        if (withinWeaponReach(u.hexId, hex, range)) continue;
        // "PASSABLE" APPROXIMATION: this pure helper carries no
        // ScenarioMap/terrain dependency; the one legality check
        // expressible without one is the 2-unit stacking cap (movement.h's
        // own stacking gate).
        if (state.unitsAt(hex).size() >= 2) continue;
        const int score = nearestEnemyDist(hex);
        if (score < bestScore) {
            bestScore = score;
            bestHex = hex;
        }
    }
    return bestHex;
}

int repositionTargetForClass(const BattleState& state, int unitIdx, const SpreadTable& unitTypes) {
    if (unitIdx < 0 || size_t(unitIdx) >= state.units.size()) return -1;
    const auto& u = state.units[size_t(unitIdx)];
    const int cls = unitClassOf(u, unitTypes);  // HQ(4)/Engineer(2) collapse to the SAME default here -- see header citation
    (void)cls;
    return u.hexId;
}

std::optional<AiOrder> emitArmForUnit(const BattleState& state, int unitIdx, int groupIndex,
                                      const AiGroup& g, int decisionValue, const SpreadTable& unitTypes,
                                      const SpreadTable& weapons) {
    const int ownHex = state.units[size_t(unitIdx)].hexId;
    AiOrder o;
    o.unitNum = unitIdx;
    o.groupIndex = groupIndex;

    // The shared shouldDigInInstead-gated shape (cases 2/3/5/7, and this
    // port's own "smallest approximation" alias for 6/8/10/0xb-else/0xc --
    // see planAiTurn's own header citation).
    auto digInOr = [&](int otherwiseAction, int otherwiseTarget) {
        if (shouldDigInInstead(state, unitIdx)) {
            o.action = AiAction::kDigIn;
            o.targetHex = -1;
        } else {
            o.action = otherwiseAction;
            o.targetHex = otherwiseTarget;
        }
        o.auxTarget = ownHex;  // "unit's own cached hex id (+0x8c)" [RE ai.md]
    };

    switch (decisionValue) {
        case 1:  // group-0 placeholder arm -- dead in this port (no group ever carries order==1)
            o.action = AiAction::kNoop;
            o.targetHex = kAiCombatLineSentinelHex;
            o.auxTarget = ownHex;
            break;
        case 2:
            digInOr(AiAction::kMoveToCombatLine, kAiCombatLineSentinelHex);
            break;
        case 3:
            digInOr(AiAction::kAttackVariant, g.objectiveHex);
            break;
        case 4:
            o.action = AiAction::kDigIn;
            o.targetHex = -1;
            o.auxTarget = ownHex;
            break;
        case 5:
            digInOr(AiAction::kRest, -1);
            break;
        case 6:  // APPROXIMATION -- aliased to case 2's shape [RE ai.md "smallest approximation"]
            digInOr(AiAction::kMoveToCombatLine, kAiCombatLineSentinelHex);
            break;
        case 7:
            digInOr(AiAction::kMoveAdjacent, g.objectiveHex);
            break;
        case 8:  // APPROXIMATION -- aliased to case 2
            digInOr(AiAction::kMoveToCombatLine, kAiCombatLineSentinelHex);
            break;
        case 9:  // direct -- ai_DrlBestAdjacentAttackHex, unconditional (no dig-in gate) [RE ai.md]
            o.action = AiAction::kAttackAtScoredHex;  // == 0xa/10 -- coincides numerically with decision-value 10 below, unrelated
            o.targetHex = bestAdjacentAttackHex(state, unitIdx, weapons);
            o.auxTarget = ownHex;
            break;
        case 10:  // APPROXIMATION -- aliased to case 2 (ai.md's own decision-value 10, decimal == 0xa)
            digInOr(AiAction::kMoveToCombatLine, kAiCombatLineSentinelHex);
            break;
        case 0xb:
            if (g.posture == AiPosture::kOrgEchelon) {
                o.action = AiAction::kAttack;
                o.targetHex = repositionTargetForClass(state, unitIdx, unitTypes);
                o.auxTarget = ownHex;
            } else {  // APPROXIMATION -- aliased to case 2 (posture==kMajorityEngineer, the only other way here)
                digInOr(AiAction::kMoveToCombatLine, kAiCombatLineSentinelHex);
            }
            break;
        case 0xc:  // APPROXIMATION -- fully aliased to case 2, all three sub-branches collapsed
            digInOr(AiAction::kMoveToCombatLine, kAiCombatLineSentinelHex);
            break;
        case 0xd:
            o.action = AiAction::kAttack;
            o.targetHex = g.objectiveHex;
            o.auxTarget = ownHex;
            break;
        default:
            return std::nullopt;  // NAI_GLOBAL_NONE (phase-1's always-empty default, AiGroup's own citation) -- no arm, no order
    }
    return o;
}

// ---- planAiTurn -------------------------------------------------------

AiPlan planAiTurn(const BattleState& state, const Roster& roster, const SpreadTable& unitTypes,
                  const SpreadTable& weapons, const AiPrefs& prefs, int totalTurns, Rng& chanceRng) {
    AiPlan plan;
    const int side = state.currentSide;

    plan.groups = formGroups(state, roster, side);
    for (auto& g : plan.groups) assignPosture(state, g, unitTypes, weapons);

    plan.globalStrategy = calculateGlobalStrategy(state, side, prefs, chanceRng);

    assignGroupOrders(plan.groups, plan.globalStrategy);
    for (auto& g : plan.groups) assignDefensiveGroupOrder(g);
    for (auto& g : plan.groups) applyClosingClamp(state, g);
    for (auto& g : plan.groups) g.objectiveHex = computeObjectiveHex(state, g);

    for (size_t i = 0; i < plan.groups.size(); ++i) {
        emitForGroup(state, plan.groups[i], static_cast<int>(i), unitTypes, weapons, plan.globalStrategy,
                    totalTurns, chanceRng, plan.orders);
    }

    // Queue terminator [RE ai.md "Half-turn pacing": "append terminating
    // 0x49 order" -- shared framing across both the local and DRL planner
    // paths].
    AiOrder term;
    term.action = AiAction::kTerminator;
    plan.orders.push_back(term);

    return plan;
}

}  // namespace cwg2
