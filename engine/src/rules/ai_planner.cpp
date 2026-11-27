#include "rules/ai_planner.h"

#include <algorithm>
#include <climits>
#include <unordered_set>

#include "gamedata/roster.h"
#include "rules/abatis_strip.h"  // kAbatisTerrFxBit
#include "rules/combat.h"        // hexDistance, withinWeaponReach; unitClassOf, weaponIntCol via combat_basics.h
#include "rules/fire_estimate.h"
#include "rules/indirect_fire.h"    // originalHexOnMap -- 00437520's 00475620 board test  // unitFireEstimate/hexFireEstimate -- aiShouldCharge's own two terms
#include "rules/los.h"            // losHexToHex -- 00437f10's fire-richness LOS filter
#include "rules/movement.h"      // hexNeighbors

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
// approximation). Port bound: DAT_004ec18c is the scenario `level=` key
// (00471f80), 2 in 147 of the 215 shipped .SCF/.SAF files (BULL1 included), so the
// original usually takes each function's level-2 branch; revisit with #42.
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
    const UnitRecord* rec = unitRecordOf(u, roster);
    if (!rec) return -1000000 - unitIdx;
    const int orgIdx = roster.orgIndex(*rec);
    if (orgIdx < 0) return -1000000 - unitIdx;
    const OrgRecord& org = roster.orgs[size_t(orgIdx)];
    if (org.brigadeOrgId != 0 && org.brigadeOrgId != kNoneId) return org.brigadeOrgId;
    if (org.divisionOrgId != 0 && org.divisionOrgId != kNoneId) return org.divisionOrgId;
    if (org.corpsOrgId != 0 && org.corpsOrgId != kNoneId) return org.corpsOrgId;
    return -1000000 - unitIdx;
}

// `alreadyClaimed`: unit indices already carried in a persisted group from a
// prior planAiTurn call (fix round -- ai_DrlFormGroups "only clusters into
// slots with active==0"; a unit already in a stable, multi-turn group is
// never re-clustered). `alreadyFormedGroups`: how many group slots the
// carried-forward groups already occupy, so the `kMaxAiGroups` cap counts
// the COMBINED total, matching the original's own fixed 50-slot table
// rather than restarting the count at 0 every call.
std::vector<AiGroup> formGroups(const BattleState& state, const Roster& roster, int side,
                                const std::unordered_set<int>& alreadyClaimed, size_t alreadyFormedGroups) {
    std::vector<int> candidates;
    for (size_t i = 0; i < state.units.size(); ++i) {
        const auto& u = state.units[i];
        if (u.side != side) continue;
        // APPROXIMATION (owner-ruled, ai.md "Group formation: ai_DrlFormGroups
        // (0043be70)"): the real gate, ai_DrlIsUnitSelectable (00475930), is
        // unopened. "Alive" (men>0) is the one condition clearly necessary
        // for group membership; the real gate's finer conditions (supply?
        // in-progress formation change?) were not traced this pass.
        if (u.men <= 0) continue;
        if (alreadyClaimed.count(static_cast<int>(i))) continue;
        candidates.push_back(static_cast<int>(i));
    }

    std::vector<AiGroup> groups;
    std::vector<bool> claimed(candidates.size(), false);
    for (size_t i = 0; i < candidates.size(); ++i) {
        if (claimed[i]) continue;
        if (alreadyFormedGroups + groups.size() >= kMaxAiGroups) break;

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
        if (isNavalClass(cls)) anyNaval = true;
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

// ai_CalculateGlobalStrategy (0043af20) -- RE-DERIVED DIRECTLY from the
// decompiled body this pass (re/export/decomp/
// 0043af20_ai_CalculateGlobalStrategy.c -- fix round, going past ai.md's own
// paraphrase to the primary source since a relayed summary of this
// function's shape proved materially imprecise on two points, both
// corrected below):
//
//  1. The candidate/baseline test does NOT average two ratios against one
//     threshold. The function's own fallback branch (the one path BOTH the
//     fresh-derivation cascade and the persisted-candidate cascade reduce
//     to once the DAT_007d24f0-fed `g_AiStrategyThisTurn` hint -- see below
//     -- is absent) is: Attack(0) if `attackThreshold <= menRatio` OR
//     `vpHexRatio <= 1.0`; else Defend(1). Two SEPARATE named ratios
//     (`ai_CalcMenRatio`, ported in #118; `ai_CalcVpHexRatio`, ported in #77),
//     not one averaged blend.
//  2. The FRESH (no persisted value, `g_AiGlobalStrategy[side]==99999`)
//     path calls `rng_RandCrt`/rolls `changeChance` NOWHERE in its own
//     body -- it is fully deterministic. The `rand()%100<changeChance`
//     roll exists ONLY in the persisted-value branch (`g_AiGlobalStrategy
//     [side]!=99999 && g_CurrentTurn>=2`), gated on the candidate
//     disagreeing with the standing value -- exactly
//     `calculateGlobalStrategyPersisted` below, unchanged by this
//     correction. Task 13's original implementation (pre-fix-round)
//     incorrectly rolled unconditionally even on a side's very first
//     computation; this fix round corrects it rather than preserving the
//     bug under the "regression guard" framing -- the guard's own INTENT
//     (byte-faithful behavior) is better served by matching the primary
//     source than by preserving a bug this deeper read caught.
//
// APPROXIMATION (owner-ruled, ai.md "ai_CalculateGlobalStrategy's own
// persistence shape"): the function ALSO pre-seeds a hint
// (`g_AiStrategyThisTurn[side]`) from an untraced per-side signal
// (`DAT_007d24f0`) BEFORE either cascade runs -- when that hint is a
// concrete 0/1 (not 99999), it short-circuits BOTH cascades onto a
// DIFFERENT branch that reads a THIRD ratio (`g_VpHexValueBySide`/
// `004ec1a4` -- `BattleState::vpHexValue`, NOT `vpAccrued`) instead of the
// fallback's menRatio/vpHexRatio pair. `DAT_007d24f0`'s own writer was not
// traced this pass (a genuine, still-open ai.md gap -- see ai.md's own
// update) -- this port assumes the hint NEVER fires (equivalent to
// `DAT_007d24f0[side] < 0` for both sides), which is precisely the
// function's OWN "no hint" case, collapsing both cascades onto the single
// fallback formula below -- not an arbitrary guess, the real function's own
// designed no-hint path.
//
// ai_CalcVpHexRatio (0043b2f0(a, b); the caller passes (side, other): 43b01f push ebx (other),
// 43b020 push edi (side)). Over every cell, column-major: owner == a adds list8[a] (43b355..43b35a),
// else owner == b adds list8[b] (43b35e..43b367); unowned hexes add nothing. sumA / sumB, or 1000.0
// when sumB == 0 (43b394..43b3a0). Without a map both sums are 0.
double vpHexRatio(const BattleState& state, int a, int b, const ScenarioMap* map) {
    long sumA = 0, sumB = 0;
    if (map)
        for (int col = 0; col < map->info.xsize; ++col)
            for (int row = 0; row < map->info.ysize; ++row) {
                const int hexId = col * 100 + row;
                const MapHex* hex = hexAt(*map, hexId);
                if (!hex) continue;
                const int owner = state.ownerAt(hexId);
                if (owner == a) sumA += vpValueOf(*hex, a);
                else if (owner == b) sumB += vpValueOf(*hex, b);
            }
    return sumB == 0 ? 1000.0 : double(sumA) / double(sumB);
}

}  // namespace

// ai_CalcMenRatio (0043b250(a, b); #118, bytes 43b250..43b2e1). Over every roster record, with no gate:
// side == a adds +0xbc (current men) to sumA, else side == b adds it to sumB (43b27d..43b28c). sumA / sumB,
// or 1000.0 when sumB == 0 (43b298..43b2a4). The roster holds pending reinforcements too, so both vectors
// count. A trapped unit keeps its slot in `units` with men 0 and adds 0; the original deletes the record at
// the wrapper tail, so it adds 0 there too. The one exception is the #64 DEVIATION: a defender trapped in
// exchange 1 of a held Charge, which the 48dd0a tail never deletes, keeps +0xbc in the original's roster
// and is counted there, where the port has zeroed its men.
double menRatio(const BattleState& state, int a, int b) {
    long sumA = 0, sumB = 0;
    for (const auto* units : {&state.units, &state.pendingReinforcements})
        for (const BattleUnit& u : *units) {
            if (u.side == a) sumA += u.men;
            else if (u.side == b) sumB += u.men;
        }
    return sumB == 0 ? 1000.0 : double(sumA) / double(sumB);
}

namespace {

// The fallback's consumption (bytes, 43b10a..43b134): `[0x5de3c4]`
// (attackThreshold, float) `<=` men ratio (`[esp+0x1c]`, the 43b048 result of 0043b250(side, other))
// -> 0, else `1.0 >= vp_hex_ratio` (`[esp+0xc]`, the 43b021 result) -> 0, else 1.
int computeStrategyCandidate(const BattleState& state, int side, const AiPrefs& prefs,
                             const ScenarioMap* map) {
    const int other = 1 - side;
    const double men = menRatio(state, side, other);
    const double hexRatio = vpHexRatio(state, side, other, map);
    // [RE ai.md, CORRECTED polarity; RE-DERIVED this fix round]: strategy
    // 0=Attack, 1=Defend -- the function's own fallback branch, verbatim.
    return (static_cast<double>(prefs.attackThreshold) <= men || hexRatio <= 1.0) ? 0 : 1;
}

// Turn-1/no-persisted-plan path (`previous == nullptr`): fully
// DETERMINISTIC -- [RE-DERIVED this fix round, primary source above] the
// real function's own fresh/99999 branch never calls `rng_RandCrt` at all.
int calculateGlobalStrategyFresh(const BattleState& state, int side, const AiPrefs& prefs,
                                 const ScenarioMap* map) {
    return computeStrategyCandidate(state, side, prefs, map);
}

// Persisted path (`previous != nullptr`): `persisted` is the STANDING
// strategy (last call's own globalStrategy). Computes a fresh candidate via
// the SAME baseline test, but [RE ai.md, confirmed against the primary
// source] "rolls changeChance ONLY when the candidate disagrees" with the
// standing value -- an agreeing candidate is a silent no-op (no roll
// consumed), exactly the decompiled body's own `if ((iVar7 != iVar3) &&
// (rand()%100 < changeChance))` gate.
int calculateGlobalStrategyPersisted(const BattleState& state, int side, const AiPrefs& prefs,
                                     int persisted, Rng& chanceRng, const ScenarioMap* map) {
    const int candidate = computeStrategyCandidate(state, side, prefs, map);
    if (candidate == persisted) return persisted;
    if (chanceRng.roll(0, 99) < prefs.changeChance) return candidate;
    return persisted;
}

// ---- Order assignment: ai_AssignGroupOrders (0043b420), no-HQ scope only -

// [RE ai.md fix round, reviewer read of 0043b420's own body]: the
// unconditional-apply branch ("applied immediately") fires ONLY on the
// fresh-seed `AiGroupOrder::kNone` (99999) sentinel -- i.e. a group
// `formGroups` just created THIS call, which starts at `kNone` (AiGroup's
// own default member initializer). A CARRIED-FORWARD group (persisted from
// a prior planAiTurn call, `order` already one of 5/6/8/.../0xd) instead
// takes the GATED branch: revise to the candidate only if the candidate
// DIFFERS from the standing order AND `rand()%100 <
// hqOrderFromGlobalChangeChance` hits -- an agreeing candidate, like the
// strategy layer's own disagreement gate, is a silent no-op (no roll).
// This is what makes `hqOrderFromGlobalChangeChance` a LIVE aiprefs
// consumption site: Task 13's original pass (no persistence yet) correctly
// found the gate structurally unreachable in a stateless design; it is NOT
// unreachable once `previous` threads carried-forward groups in.
void assignGroupOrders(std::vector<AiGroup>& groups, int strategy, const AiPrefs& prefs, Rng& chanceRng) {
    for (auto& g : groups) {
        if (!g.active) continue;
        // APPROXIMATION (owner-ruled, ai.md "Strategy -> group order
        // propagation"): the real viability gate (FUN_0043b3e0) is unopened;
        // this port treats "a group with no phase-0 members can't act" as
        // the observable effect. ai.md pins the FAILURE EFFECT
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
        // [RE ai.md, CORRECTED polarity]: strategy 0=Attack -> candidate 6;
        // 1=Defend -> candidate 8.
        const int candidate = strategy == 0 ? AiGroupOrder::kAttack : AiGroupOrder::kDefend;
        if (g.order == AiGroupOrder::kNone) {
            g.order = candidate;  // fresh group this call -- unconditional apply
        } else if (g.order != candidate &&
                  chanceRng.roll(0, 99) < prefs.hqOrderFromGlobalChangeChance) {
            g.order = candidate;  // carried-forward group, gate hit -- revise
        }
        // else: carried-forward group whose candidate already agrees (no
        // roll), or the gate didn't hit -- standing order stands.
    }
}

// ai_AssignDefensiveGroupOrder (0043bbb0), reduced scope: only the
// deterministic posture==kNaval -> Retreat assignment. The order==8 -> 9/10
// escalation (FUN_00435210/00436fc0/00437020, all unopened, OR'd at
// 0043bbb0:38 with a now-PINNED FUN_0043bb30<0x32 half -- see
// applyClosingClamp's own citation below for that pin; the escalation as a
// WHOLE stays unported because its other operand doesn't) and the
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

// Closing clamp [RE FUN_0043bb30 (re/export/decomp/0043bb30_FUN_0043bb30.c),
// PINNED this pass -- both callers: ai_AssignGroupOrders (0043b420:109) and
// ai_AssignDefensiveGroupOrder (0043bbb0:37-38), same predicate at each
// site]: "if the group's posture isn't 0x7d5 (kOrgEchelon) and
// FUN_0043bb30(group) < 0x32, forces +0x28=8 (Defend)." FUN_0043bb30 is NOT
// a "reachability count" (ai.md's prior label, WRONG -- corrected at its
// citation sites this pass): it walks the group's own +0x30/+0x34 phase-0
// unit array (AiGroup::phase0, the exact same list this port already
// threads) and returns the ROUNDED AVERAGE of each unit's absolute roster
// +0x7c -- BattleUnit::stat9, the fire-readiness estimate, [1,99] -- not
// any measure of nearby enemies. Rounding via FUN_00475250 ==
// combat_DrlRoundToInt: combat.md's own raw-disasm pin (00475250-004752a0,
// a 0.5 bias add/sub before truncating) proves round-half-away-from-zero,
// matching std::lround/roundHalfAway -- NOT truncation, despite Ghidra
// decompiling it as a bare, oddly-duplicated __ftol() with no visible
// rounding logic. Corpus anchor (battlefield.md ~:1324): BULL1 loads
// stat9==90 for every sampled row, so a fresh battle's groups average ~90
// and this clamp does NOT fire at battle start -- the prior substitute
// (countEnemiesWithinRange >= 50 within 20 hexes, unsatisfiable for
// ~15-unit armies) fired ALWAYS, forcing every group to Defend and making
// the AI permanently passive. This is the single highest-impact fix in
// this pass. NOTE: stat9 currently only changes via rest/dig-in
// (orders.cpp:280) -- the per-attack CR-0x1c/0x1d refresh that would keep
// it current after combat is owner-parked (GitHub issue #16), so this
// clamp stays nearly inert (relies on the initial/rested value) until #16
// lands. That is still faithful-at-load and strictly better than the old
// always-on substitute.
//
// Second caller (ai_AssignDefensiveGroupOrder, 0043bbb0:37-38): its own
// FUN_0043bb30<0x32 check is OR'd into the order==8 escalation-to-10
// branch (0043bbb0:16-49), which this port's assignDefensiveGroupOrder
// (above) never implements -- that branch's OTHER operand (a float
// comparison over FUN_00434fb0/e10/db0) and the escalation's own
// FUN_00435210/00436fc0/00437020 stay genuinely unopened (ai.md "Residual
// walls"), so porting only the stat9 half would invent a mechanic this
// port can't prove matches the original's OR-shape. Honestly unported,
// not silently dropped: this single applyClosingClamp -- called once per
// group after both assignGroupOrders and assignDefensiveGroupOrder (see
// planAiTurn below) -- already covers the FIRST caller's identical
// predicate, which is the one this port's group-order pipeline actually
// reaches.
void applyClosingClamp(const BattleState& state, AiGroup& g) {
    if (g.phase0.empty() || g.order == AiGroupOrder::kIdle) return;
    if (g.posture == AiPosture::kOrgEchelon) return;
    int sum = 0;
    for (int unitIdx : g.phase0) sum += state.units[size_t(unitIdx)].stat9;
    const int avg = roundHalfAway(double(sum) / double(g.phase0.size()));
    if (avg < 0x32) g.order = AiGroupOrder::kDefend;
}

// MapHex::list8[side] (mhx.md field 8, the per-side victory-hex VP value --
// battle_state.h's own citation on the SAME field, there for the capture-
// event award; here for the AI scorers' own VP terms). 0 when `mapCtx` has
// no map, the hex doesn't resolve, or `side` is out of `list8`'s own range
// -- never invents a value.
int vpAt(const AiMapContext& mapCtx, int hexId, int side) {
    const MapHex* hex = mapCtx.map ? hexAt(*mapCtx.map, hexId) : nullptr;
    return hex ? vpValueOf(*hex, side) : 0;
}

// Objective hex (+0xc/+0x14, folded into AiGroup::objectiveHex).
int computeObjectiveHex(const BattleState& state, const AiGroup& g, const AiMapContext& mapCtx) {
    if (g.phase0.empty()) return -1;
    const int firstUnit = g.phase0.front();
    const int fromHex = state.units[size_t(firstUnit)].hexId;
    const int side = state.units[size_t(firstUnit)].side;

    if (g.order == AiGroupOrder::kAttack || g.order == AiGroupOrder::kAggressiveAttack) {
        // CORRECTED citation (Wave 8 Task H): FUN_0043b8b0 [re/export/decomp/
        // 0043b8b0_FUN_0043b8b0.c] is the +0xc OWNER/GATE -- it decides WHEN
        // a recompute happens at all (only order==6/0xe; see planAiTurn's
        // own applyObjectiveHysteresis, below, which ports THAT gate).
        // FUN_00435120/FUN_00435300 are the still-unopened RECOMPUTE
        // INTERIOR FUN_0043b8b0 calls once its gate passes -- this
        // function's own APPROXIMATION (owner-ruled, ai.md "Group table:
        // g_AiGroupTable (DAT_005df2c0)") stands in for THAT interior only:
        // nearest enemy-occupied hex substitutes for the real combat-line
        // target FUN_00435120/FUN_00435300 would compute.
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

    // Defend/Retreat/idle: ai_DrlFindOwnedObjectiveHex (0043ba70). It reads no owner byte: a hex
    // qualifies when it is the side's supply hex (43babb) with a positive own VP value (43bad9).
    // APPROXIMATION (#77 option 2 bound): the original also requires the 00415680 admission
    // (43bacd) and returns the FIRST match in its column-major scan (99999 when none); this port
    // takes the nearest match (column-major on ties) and falls back to fromHex.
    if (!mapCtx.map) return fromHex;
    const ScenarioMap& map = *mapCtx.map;
    int best = -1, bestDist = INT_MAX;
    for (int col = 0; col < map.info.xsize; ++col)
        for (int row = 0; row < map.info.ysize; ++row) {
            const int hexId = col * 100 + row;
            const MapHex* hex = hexAt(map, hexId);
            if (!hex || !isSupplyHex(*hex, side) || vpAt(mapCtx, hexId, side) <= 0) continue;
            const int d = hexDistance(fromHex, hexId);
            if (d < bestDist) {
                bestDist = d;
                best = hexId;
            }
        }
    return best != -1 ? best : fromHex;
}

// FUN_0043b8b0 [RE re/export/decomp/0043b8b0_FUN_0043b8b0.c, PINNED]: the
// sole caller of FUN_00435120 (called from ai_DrlPlanGroupOrders step 4).
// Byte-exact structure of the decompiled body: `iVar1 = group.order (+0x28);
// if (iVar1==6 || iVar1==0xe) { +0xc = FUN_00435120(group); +0x14 = +0xc; }
// if (group.order==8) { +0x14 = +0xc; }` -- i.e. ONLY Attack(6)/
// AggressiveAttack(0xe) ever recompute the objective; Defend(8) re-syncs its
// own staging copy (+0x14) from the CURRENT +0xc WITHOUT recomputing (a
// byte-identical no-op once +0xc/+0x14 are folded into one `objectiveHex`
// field, AiGroup's own citation); every other order (Idle/Retreat/
// DefendFallback/DefendRelocate) touches NEITHER field -- the objective
// stays whatever it last was, indefinitely. Fixes visible AI wandering: the
// pre-fix code recomputed every group's objective every call regardless of
// order, so a Defend/Idle/Retreat group's target chased whatever the
// nearest-enemy substitute currently read, drifting turn to turn instead of
// holding a fixed post.
//
// `previous`: the CARRIED-FORWARD copy of this exact group from last call
// (nullptr for a group that has no prior-plan counterpart -- either the
// side's very first half, or a group `formGroups` just created this call).
// First-ever assignment (no previous objective to carry, AiGroup::
// objectiveHex's own -1 default) falls back to computing once here,
// mirroring the original's 99999 sentinel start (ai_DrlFormGroups seeds a
// fresh group's +0xc to NAI_GLOBAL_NONE; the FIRST call that reaches this
// gate for it is the one that actually resolves a real hex, exactly like
// every other order's "first assignment" case below).
void applyObjectiveHysteresis(const BattleState& state, AiGroup& g, const AiMapContext& mapCtx) {
    if (g.order == AiGroupOrder::kAttack || g.order == AiGroupOrder::kAggressiveAttack) {
        g.objectiveHex = computeObjectiveHex(state, g, mapCtx);
    } else if (g.objectiveHex < 0) {
        // Defend(8)'s own re-sync is a no-op here (nothing to sync FROM on
        // a fresh group either); every order takes this same first-
        // assignment fallback when there is no standing objective yet.
        g.objectiveHex = computeObjectiveHex(state, g, mapCtx);
    }
    // else: standing objective carried forward unchanged -- Defend/Idle/
    // Retreat/DefendFallback/DefendRelocate never recompute once a group has
    // one, matching FUN_0043b8b0's own byte-exact gate.
}

// ---- Emission: ai_DrlEmitGroupOrders (004a7bb0) ---------------------------

void emitForGroup(const BattleState& state, AiGroup& g, int groupIndex, const SpreadTable& unitTypes,
                  const SpreadTable& weapons, const AiPrefs& prefs, const AiMapContext& mapCtx,
                  int strategy, int totalTurns, Rng& chanceRng, AiTargetUsage& usage,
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
        auto order = emitArmForUnit(state, unitIdx, groupIndex, g, decision, unitTypes, weapons, prefs,
                                    mapCtx, strategy, &usage);
        if (!order) continue;
        // Stage 10 Task 9, [INV]: a routed unit (BattleUnit::outcomeCode==2)
        // can never complete a move -- movement.cpp's floodFillMoveRange/
        // executeMove gates ([RE 0045bd70:30]) refuse it outright -- so
        // queuing a MOVE-family order for one would only ever be a doomed
        // order (ai_turn_driver.cpp's dispatchMoveOrAttack would try
        // devIssueMove, get refused, then fall through to a Dig-In attempt
        // via its own "no reachable range" tail). The original's own AI
        // selectability gate (ai_DrlIsUnitSelectable, 00475930) is unopened
        // (formGroups' own citation), so this port doesn't know whether the
        // original excludes a routed unit from group membership entirely;
        // this narrower filter is provably correct regardless (the rules
        // layer would refuse the move either way) without guessing at that
        // gate's real shape. kMoveToCombatLine/kMoveToScoredHex/
        // kMoveAdjacent are the only actions ai_turn_driver.cpp's
        // dispatchMoveOrAttack could ever resolve as a plain, non-attack
        // move (every other action this planner emits either targets a
        // real enemy by construction -- kAttack/kAttackVariant/
        // kAttackAtScoredHex/kAttackNearbyTarget, Decision 6 (spec):
        // input_HandleAttackClick/00416c10 has no +0xac gate, so attacks
        // stay eligible -- or never moves the unit at all: kDigIn/kRest/
        // kNoop).
        if (isRouted(state.units[size_t(unitIdx)]) &&
            (order->action == AiAction::kMoveToCombatLine || order->action == AiAction::kMoveToScoredHex ||
             order->action == AiAction::kMoveAdjacent)) {
            continue;
        }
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

bool aiShouldCharge(const BattleState& state, int unitIdx, int targetHexId, const SpreadTable& unitTypes,
                    const SpreadTable& weapons, int difficulty) {
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    if (unit.supply < 4) return false;

    const int own = unitFireEstimate(state, unitIdx, unitTypes, weapons, difficulty);  // combat_DrlUnitFireEstimate

    const std::vector<int>& occupants = state.unitsAt(targetHexId);
    if (occupants.empty()) return false;  // defensive -- see this function's own header citation
    const int def = hexFireEstimate(state, occupants[0], unitTypes, weapons, difficulty);  // combat_DrlHexFireEstimateSum
    if (def < 1) return true;

    // class==5 && formation==0 ("mounted cavalry" per the raw bytes' own
    // condition -- header's own citation on the formation-value discrepancy
    // vs applyMountedLongRangeScale's unrelated formation==1 check).
    if (unitClassOf(unit, unitTypes) == 5 && unit.formation == 0) return true;

    if (double(own) / double(def) > 4.0) return true;  // _DAT_004ea118
    return false;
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
        // APPROXIMATION (owner-ruled, ai.md "ai_DrlRedirectOrder's redirect
        // tree"): no ScenarioMap here, only a cheap negative-coordinate
        // sanity filter.
        if (nc < 0 || nr < 0) continue;
        const int hex = nc * 100 + nr;
        // "not already in direct-attack range" [RE ai.md] -- reuses
        // combat.h's own withinWeaponReach rather than re-deriving the
        // melee/ranged reach rule a second time.
        if (withinWeaponReach(u.hexId, hex, range)) continue;
        // "PASSABLE" APPROXIMATION (owner-ruled, ai.md "ai_DrlRedirectOrder's
        // redirect tree"): this pure helper carries no
        // ScenarioMap/terrain dependency; the one legality check
        // expressible without one is the 2-unit stacking cap (movement.h's
        // own stacking gate). CHECKED, not extended (Stage 7 Wave 5 Task S):
        // this cheap pre-filter doesn't also model the new stack-pair gate
        // (would need `unitTypes`, deliberately out of this owner-ruled
        // signature) -- not a bypass, since the AI's real move still
        // executes through `devIssueMove` -> `executeMove` -> `stepCost`
        // (movement.cpp), the SAME gate a human move uses, which re-applies
        // the full rule at admission time regardless of what this heuristic
        // scored a candidate hex as.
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

namespace {

// ---- Wave 8 Task H: map-context accessors ---------------------------------

// The candidate hex's map elevation, `g_MapHexGrid[hex].unk_0x30+8` (MHX field 6, MapHex::elevGrid;
// written only by the loader, 00413d10 case 6), as both AI hex scorers read it (#40). 0 when `mapCtx` has
// no map or the hex doesn't resolve.
int elevationAt(const AiMapContext& mapCtx, int hexId) {
    if (!mapCtx.map) return 0;
    const MapHex* hex = hexAt(*mapCtx.map, hexId);
    return hex ? hex->elevGrid : 0;
}

// Thin wrapper over rules::terrainEffectSum (movement.h) -- nullopt when
// `mapCtx` is incomplete or the field doesn't resolve, matching
// terrainEffectSum's own "never invent a missing row's value" contract.
std::optional<int> terrainFieldAt(const BattleUnit& unit, const SpreadTable& unitTypes,
                                  const AiMapContext& mapCtx, int hexId, int TerrFxRow::*field) {
    if (!mapCtx.map || !mapCtx.tileInfo || !mapCtx.terrFx || !mapCtx.transFx) return std::nullopt;
    const TerrainEffectSum s =
        terrainEffectSum(unit, unitTypes, *mapCtx.map, *mapCtx.tileInfo, *mapCtx.terrFx, *mapCtx.transFx,
                         hexId, field);
    if (!s.resolved) return std::nullopt;
    return s.total;
}

}  // namespace

// ---- Wave 8 Task H: the real per-arm scorers ------------------------------

bool hexHasNeighborStructure(const AiMapContext& mapCtx, int hexId) {
    if (!mapCtx.map) return false;
    const int col = hexId / 100, row = hexId % 100;
    // FUN_00437120's own 6-neighbor loop [RE, PINNED].
    for (const auto& [nc, nr] : hexNeighbors(col, row)) {
        if (nc < 0 || nr < 0) continue;  // on-board sanity filter, this file's own established convention
        const MapHex* nh = hexAt(*mapCtx.map, nc * 100 + nr);
        if (!nh) continue;
        // 00437190:10 reads the neighbour's terrain word hex+0xc = MapHex::u2 (Lane D).
        const uint32_t mask = uint32_t(nh->u2);
        // FUN_00437190's own two-tier bitmask test [RE, PINNED]: gate flags
        // (0x20|0x40) AND one of the structure flags.
        constexpr uint32_t kGateBits = 0x20 | 0x40;
        constexpr uint32_t kStructBits = 0x100 | 0x200 | 0x400 | 0x800 | 0x2000;
        if ((mask & kGateBits) != 0 && (mask & kStructBits) != 0) return true;
    }
    return false;
}

int scoreFriendlyHex(const BattleState& state, int unitIdx, int hexId, const SpreadTable& unitTypes,
                     const SpreadTable& weapons, const AiPrefs& prefs, const AiMapContext& mapCtx) {
    const auto& u = state.units[size_t(unitIdx)];
    // FUN_004369e0's own internal dispatch [RE, PINNED]: NOT a caller-side
    // class switch -- the melee scorer's own body delegates to the ranged
    // one whenever the unit's weapon Range>1.
    if (weaponIntCol(u, weapons, "Range", 0) > 1) {
        const int dist = hexDistance(u.hexId, hexId);
        int nearestEnemyDist = INT_MAX;  // FUN_0043aac0: nearest enemy UNIT, distance from the unit's OWN current hex
        for (const auto& v : state.units) {
            if (v.side == u.side || v.men <= 0) continue;
            nearestEnemyDist = std::min(nearestEnemyDist, hexDistance(u.hexId, v.hexId));
        }
        int firingRichness = 0;  // FUN_00437f10: enemies within weapon range of `hexId`
        const int range = weaponIntCol(u, weapons, "Range", 0);
        for (const auto& v : state.units) {
            if (v.side == u.side || v.men <= 0) continue;
            if (hexDistance(hexId, v.hexId) <= range) {
                // 00437f10 -> 004333f0(candidate, enemy): caller order preserved; the
                // AI's LOS is unconditional (not the Line of Fire preference).
                if (mapCtx.map && mapCtx.transFx && !losHexToHex(hexId, v.hexId, *mapCtx.map, *mapCtx.transFx))
                    continue;
                ++firingRichness;
            }
        }
        // 00436e90:19's first term is the candidate hex's map elevation (elevationAt, #40):
        // ((elev + richness*5)*2 + Prepared)*5 + Morale*W + Natural*6 + 5/(dist+1).
        const int elevation = elevationAt(mapCtx, hexId);
        const int coverPrepared = terrainFieldAt(u, unitTypes, mapCtx, hexId, &TerrFxRow::coverPrepared).value_or(0);
        const int coverNatural = terrainFieldAt(u, unitTypes, mapCtx, hexId, &TerrFxRow::coverNatural).value_or(0);
        const int morale = terrainFieldAt(u, unitTypes, mapCtx, hexId, &TerrFxRow::morale).value_or(0);
        int score = ((elevation + firingRichness * 5) * 2 + coverPrepared) * 5 +
                    morale * prefs.defensiveMoraleWeight + coverNatural * 6 + (5 / (dist + 1));
        if (nearestEnemyDist > 2 && nearestEnemyDist < 7) score += 100 / nearestEnemyDist;
        return score;
    }

    const int dist = hexDistance(u.hexId, hexId);
    // Original's own gate ORDER [RE, PINNED]: Morale<0 first, then Move<1.
    const auto moraleOpt = terrainFieldAt(u, unitTypes, mapCtx, hexId, &TerrFxRow::morale);
    if (!moraleOpt || *moraleOpt < 0) return 0;
    const auto moveOpt = terrainFieldAt(u, unitTypes, mapCtx, hexId, &TerrFxRow::move);
    if (!moveOpt || *moveOpt < 1) return 0;

    int score = (10 / (dist + 1)) + prefs.defensiveMoraleWeight * (*moraleOpt);
    // The VP term is skipped on a supply hex of either side: [+0x9c] + [+0x98] > 0 (436b02..436b19,
    // .MHX field 18, static). The owner byte is not read.
    const MapHex* scored = mapCtx.map ? hexAt(*mapCtx.map, hexId) : nullptr;
    if (!scored || supplyFlagSum(*scored) < 1) {
        const int other = 1 - u.side;
        score += vpAt(mapCtx, hexId, other) * (prefs.defensiveVpWeight / 2) +
                vpAt(mapCtx, hexId, u.side) * prefs.defensiveVpWeight;
    }
    const int coverNatural = terrainFieldAt(u, unitTypes, mapCtx, hexId, &TerrFxRow::coverNatural).value_or(0);
    // 004369e0:38-43: the guard above already proves weapon Range<=1 on this path, so the
    // `local_4<2 ? elev*3 : elev*20` branch always takes its *3 arm -- the *20 arm is dead code
    // under that guard, not modeled. elev is the candidate hex's map elevation (elevationAt, #40).
    score += coverNatural * 6 + elevationAt(mapCtx, hexId) * 3;
    if (hexHasNeighborStructure(mapCtx, hexId)) score += 100;
    return score;
}

int scoreEngineerHex(const BattleState& state, int unitIdx, int hexId, int globalStrategy,
                     const AiMapContext& mapCtx) {
    const auto& u = state.units[size_t(unitIdx)];
    if (!mapCtx.map) return 0;
    const MapHex* hex = hexAt(*mapCtx.map, hexId);
    if (!hex) return 0;
    const uint32_t mask = uint32_t(hex->u2);  // 00436c90:15 reads hex+0xc = MapHex::u2 (Lane D)

    // `local_8` [RE, PINNED]: hex carries one of these three flags directly.
    constexpr uint32_t kDirectStructBits = 0x100 | 0x4000 | 0x200;
    const bool hasDirectStruct = (mask & kDirectStructBits) != 0;
    // FUN_00437750: APPROXIMATION (owner-ruled, task's own instruction) --
    // both call sites only test zero/nonzero, so this stands in as a
    // boolean "structure target present" proxy; its own five class-keyed
    // value delegates are NOT ported. No independent signal is available
    // without them, so this substitutes the SAME direct-flag test above.
    const bool structureTargetPresent = hasDirectStruct;  // APPROXIMATION
    const bool hexEmpty = state.unitsAt(hexId).empty();

    const int dist = hexDistance(u.hexId, hexId);
    int score = 10 / (dist + 1);
    if (globalStrategy == 0) {  // Attack [RE, PINNED polarity]
        if (structureTargetPresent && hasDirectStruct && (mask & kAbatisTerrFxBit) != 0 && hexEmpty) score += 0x96;
        if (structureTargetPresent && (mask & 0x40) != 0 && hexEmpty) return score + 300;
    } else {  // Defend
        if (structureTargetPresent && hasDirectStruct && (mask & kAbatisTerrFxBit) == 0 && hexEmpty) score += 0x96;
    }
    return score;
}

int scoreAttackTargetHex(const BattleState& state, int unitIdx, int hexId, const AiMapContext& mapCtx) {
    const auto& u = state.units[size_t(unitIdx)];
    const int dist = hexDistance(u.hexId, hexId);
    const int other = 1 - u.side;
    int score = vpAt(mapCtx, hexId, other) * 3 + vpAt(mapCtx, hexId, u.side) * 5 + (100 / (dist + 1));
    const int nearbyEnemies = countEnemiesWithinRange(state, unitIdx, hexId, 3);
    if (nearbyEnemies > 0) score /= nearbyEnemies;
    return score;
}

// ---- Wave 8 Task H: the three candidate gatherers -------------------------

std::vector<int> findNearbyFriendlyHexes(const BattleState& state, int unitIdx, int centerHex, int radius) {
    std::vector<int> out;
    if (unitIdx < 0 || size_t(unitIdx) >= state.units.size()) return out;
    const auto& u = state.units[size_t(unitIdx)];
    const int col0 = centerHex / 100, row0 = centerHex % 100;
    for (int c = col0 - radius; c <= col0 + radius; ++c) {
        for (int r = row0 - radius; r <= row0 + radius; ++r) {
            if (c < 0 || r < 0) continue;  // on-board sanity filter (this file's own established convention)
            const int hex = c * 100 + r;
            if (hexDistance(centerHex, hex) > radius) continue;
            const auto& occ = state.unitsAt(hex);
            const bool friendlyOrEmpty = occ.empty() || state.units[size_t(occ.front())].side == u.side;
            if (!friendlyOrEmpty) continue;
            out.push_back(hex);
            if (out.size() >= 2000) return out;  // FUN_00437bb0's own cap [RE, PINNED]
        }
    }
    return out;
}

std::vector<int> findWeakEnemyObjectiveHexes(const BattleState& state, int unitIdx,
                                             const AiMapContext& mapCtx) {
    std::vector<int> out;
    if (unitIdx < 0 || size_t(unitIdx) >= state.units.size()) return out;
    const auto& u = state.units[size_t(unitIdx)];
    if (!mapCtx.map) return out;
    // 00437520: every hex 00475620 accepts (43755c: col <= W-2, row <= H-2, odd columns row >= 1),
    // column-major, whose owner byte is not the unit's side
    // (437575..437582; unowned passes), with a positive VP sum (437584..43758c) and on no supply hex
    // (43758e..437596).
    const ScenarioMap& map = *mapCtx.map;
    for (int col = 0; col < map.info.xsize; ++col)
        for (int row = 0; row < map.info.ysize; ++row) {
            const int hexId = col * 100 + row;
            const MapHex* hex = hexAt(map, hexId);
            if (!hex || !originalHexOnMap(map, col, row) || state.ownerAt(hexId) == u.side) continue;  // 43755c
            if (vpAt(mapCtx, hexId, 0) + vpAt(mapCtx, hexId, 1) <= 0 || supplyFlagSum(*hex) > 0) continue;
            // The port's own "weakly defended" filter; the original has no occupancy test here.
            if (!state.unitsAt(hexId).empty()) continue;
            out.push_back(hexId);
            // Bound (inert): at the cap the original leaves only the row loop (4375a8 jge 4375b9) and goes on
            // to the next column; the port returns.
            if (out.size() >= 2000) return out;  // 4375a2
        }
    return out;
}

std::vector<int> findNearbyEnemyUnits(const BattleState& state, int unitIdx, int centerHex, int radius) {
    std::vector<int> out;
    if (unitIdx < 0 || size_t(unitIdx) >= state.units.size()) return out;
    const auto& u = state.units[size_t(unitIdx)];
    for (size_t i = 0; i < state.units.size(); ++i) {
        const auto& v = state.units[i];
        if (v.side == u.side || v.men <= 0) continue;
        if (hexDistance(centerHex, v.hexId) <= radius) {
            out.push_back(int(i));
            if (out.size() >= 20) break;  // FUN_00437e60's own cap [RE, PINNED]
        }
    }
    return out;
}

// ---- Wave 8 Task H: the three combinators (APPROXIMATION -- see header) ---

std::optional<int> bestScoredFriendlyHex(const BattleState& state, int unitIdx,
                                         const SpreadTable& unitTypes, const SpreadTable& weapons,
                                         const AiPrefs& prefs, const AiMapContext& mapCtx,
                                         int globalStrategy, bool excludeOwnHex, AiTargetUsage* usage) {
    if (unitIdx < 0 || size_t(unitIdx) >= state.units.size()) return std::nullopt;
    const auto& u = state.units[size_t(unitIdx)];
    const std::vector<int> candidates = findNearbyFriendlyHexes(state, unitIdx, u.hexId, 3);
    const bool isEngineer = unitClassOf(u, unitTypes) == 2;

    int bestHex = -1;
    int bestScore = INT_MIN;
    for (int hex : candidates) {
        if (excludeOwnHex && hex == u.hexId) continue;
        if (usage) {
            const auto it = usage->hexCount.find(hex);
            if (it != usage->hexCount.end() && it->second >= 2) continue;  // usage cap
        }
        const int score = isEngineer ? scoreEngineerHex(state, unitIdx, hex, globalStrategy, mapCtx)
                                     : scoreFriendlyHex(state, unitIdx, hex, unitTypes, weapons, prefs, mapCtx);
        if (score > bestScore) {
            bestScore = score;
            bestHex = hex;
        }
    }
    if (bestHex < 0) return std::nullopt;
    if (usage) ++usage->hexCount[bestHex];
    return bestHex;
}

std::optional<int> bestScoredWeakEnemyObjectiveHex(const BattleState& state, int unitIdx,
                                                   const AiMapContext& mapCtx, AiTargetUsage* usage) {
    const std::vector<int> candidates = findWeakEnemyObjectiveHexes(state, unitIdx, mapCtx);
    int bestHex = -1;
    int bestScore = INT_MIN;
    for (int hex : candidates) {
        if (usage) {
            const auto it = usage->hexCount.find(hex);
            if (it != usage->hexCount.end() && it->second >= 2) continue;
        }
        const int score = scoreAttackTargetHex(state, unitIdx, hex, mapCtx);
        if (score > bestScore) {
            bestScore = score;
            bestHex = hex;
        }
    }
    if (bestHex < 0) return std::nullopt;
    if (usage) ++usage->hexCount[bestHex];
    return bestHex;
}

std::optional<int> nearestUnusedEnemyTarget(const BattleState& state, int unitIdx, int centerHex,
                                            int radius, AiTargetUsage* usage) {
    if (unitIdx < 0 || size_t(unitIdx) >= state.units.size()) return std::nullopt;
    const auto& u = state.units[size_t(unitIdx)];
    const std::vector<int> candidates = findNearbyEnemyUnits(state, unitIdx, centerHex, radius);
    int bestUnit = -1;
    int bestDist = INT_MAX;
    for (int idx : candidates) {
        if (usage) {
            const auto it = usage->enemyUnitIndexCount.find(idx);
            if (it != usage->enemyUnitIndexCount.end() && it->second >= 2) continue;
        }
        const int d = hexDistance(u.hexId, state.units[size_t(idx)].hexId);
        if (d < bestDist) {
            bestDist = d;
            bestUnit = idx;
        }
    }
    if (bestUnit < 0) return std::nullopt;
    if (usage) ++usage->enemyUnitIndexCount[bestUnit];
    return state.units[size_t(bestUnit)].hexId;
}

std::optional<AiOrder> emitArmForUnit(const BattleState& state, int unitIdx, int groupIndex,
                                      const AiGroup& g, int decisionValue, const SpreadTable& unitTypes,
                                      const SpreadTable& weapons, const AiPrefs& prefs,
                                      const AiMapContext& mapCtx, int globalStrategy, AiTargetUsage* usage) {
    const int ownHex = state.units[size_t(unitIdx)].hexId;
    AiOrder o;
    o.unitNum = unitIdx;
    o.groupIndex = groupIndex;

    // The shared shouldDigInInstead-gated shape -- cases 2/3/5/7 ONLY
    // [RE ai.md "the recurring dig-in-instead gate, cases 2/3/5/7"]. Do NOT
    // reuse this for 6/8/10/0xb-else/0xc: ai.md's Task 12 fix round pins
    // "every observed re-queued action from this family (3, 6, 9) is
    // combat/positioning-adjacent, never Rest or Dig-In" -- those five arms
    // use moveToCombatLineUnconditional below instead.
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

    // Cases 6/8/10/0xb-else/0xc's own unconditional shape (ai.md Task 12 fix
    // round: "every observed re-queued action from this family (3, 6, 9) is
    // combat/positioning-adjacent, never Rest or Dig-In"). These five arms
    // normally redirect through a planner-exclusive scorer/queue-writer pair
    // whose interiors ai.md leaves unopened; this port's "smallest
    // approximation" stands in with Move-to-Combat-Line -- but, per the pin
    // above, WITHOUT the shouldDigInInstead gate cases 2/3/5/7 use (that gate
    // belongs only to that family). Builds the same order digInOr's own
    // false-branch would, byte-identical, just unconditionally.
    auto moveToCombatLineUnconditional = [&]() {
        o.action = AiAction::kMoveToCombatLine;
        o.targetHex = kAiCombatLineSentinelHex;
        o.auxTarget = ownHex;  // "unit's own cached hex id (+0x8c)" [RE ai.md]
    };

    // Cases 8/10/0xb-else's own real combinator (Wave 8 Task H, supersedes
    // the moveToCombatLineUnconditional placeholder those three used to
    // share): best-scored friendly/empty hex within radius 3, falling back
    // to the OLD combat-line placeholder only if no candidate scores at all
    // (empty gather -- e.g. no map threaded, this file's own graceful-
    // degradation convention).
    auto moveToScoredHexOr = [&](bool excludeOwnHex) {
        if (auto hex = bestScoredFriendlyHex(state, unitIdx, unitTypes, weapons, prefs, mapCtx,
                                             globalStrategy, excludeOwnHex, usage)) {
            o.action = AiAction::kMoveToScoredHex;
            o.targetHex = *hex;
            o.auxTarget = ownHex;
        } else {
            moveToCombatLineUnconditional();
        }
    };

    // Case 6's own real combinator (and case 0xc's `<1` middle sub-branch):
    // nearest unused enemy unit within radius 10 of `centerHex`, falling
    // back to the OLD combat-line placeholder if none found.
    auto attackNearbyTargetOr = [&](int centerHex) {
        if (auto hex = nearestUnusedEnemyTarget(state, unitIdx, centerHex, /*radius=*/10, usage)) {
            o.action = AiAction::kAttackNearbyTarget;
            o.targetHex = *hex;
            o.auxTarget = ownHex;
        } else {
            moveToCombatLineUnconditional();
        }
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
        case 6:  // ai_DrlFindNearbyEnemyUnits -> ai_DrlAssignNearestUnusedTarget [RE ai.md, "args
                 // include group's +0xc" -- centerHex is the group's own objectiveHex]
            attackNearbyTargetOr(g.objectiveHex);
            break;
        case 7:
            digInOr(AiAction::kMoveAdjacent, g.objectiveHex);
            break;
        case 8:  // ai_DrlFindNearbyFriendlyHexes -> ai_DrlAssignBestScoredHex, literal 0
                 // (don't exclude the unit's own hex) [RE ai.md]
            moveToScoredHexOr(/*excludeOwnHex=*/false);
            break;
        case 9:  // direct -- ai_DrlBestAdjacentAttackHex, unconditional (no dig-in gate) [RE ai.md]
            o.action = AiAction::kAttackAtScoredHex;  // == 0xa/10 -- coincides numerically with decision-value 10 below, unrelated
            o.targetHex = bestAdjacentAttackHex(state, unitIdx, weapons);
            o.auxTarget = ownHex;
            break;
        case 10:  // ai_DrlFindNearbyFriendlyHexes -> ai_DrlAssignBestScoredHex, literal 1
                  // (DO exclude the unit's own hex) -- sibling of value 8 [RE ai.md]
            moveToScoredHexOr(/*excludeOwnHex=*/true);
            break;
        case 0xb:
            if (g.posture == AiPosture::kOrgEchelon) {
                o.action = AiAction::kAttack;
                o.targetHex = repositionTargetForClass(state, unitIdx, unitTypes);
                o.auxTarget = ownHex;
            } else {  // posture==kMajorityEngineer, the only other way here -- "matching value
                      // 8/10's shape" [RE ai.md]
                moveToScoredHexOr(/*excludeOwnHex=*/false);
            }
            break;
        case 0xc:  // Nested, PINNED structure [RE ai.md]: >=1 weak-enemy-objective candidate ->
                   // best-scored one, action 3; else >=1 nearby enemy (radius 10) -> nearest
                   // unused, action 6 (the SAME pairing decision-value 6 uses); else direct
                   // action 6 targeting the group's own cached objective (FUN_00435c80,
                   // APPROXIMATION: this port's nearest substitute is the group's objectiveHex,
                   // the same "group-cached target" role FUN_00435c80 fills elsewhere).
            if (auto weak = bestScoredWeakEnemyObjectiveHex(state, unitIdx, mapCtx, usage)) {
                o.action = AiAction::kAttack;
                o.targetHex = *weak;
                o.auxTarget = ownHex;
            } else if (auto nearby = nearestUnusedEnemyTarget(state, unitIdx, g.objectiveHex,
                                                              /*radius=*/10, usage)) {
                o.action = AiAction::kAttackNearbyTarget;
                o.targetHex = *nearby;
                o.auxTarget = ownHex;
            } else {
                o.action = AiAction::kAttackNearbyTarget;
                o.targetHex = g.objectiveHex;  // APPROXIMATION (FUN_00435c80 stand-in)
                o.auxTarget = ownHex;
            }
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
                  const SpreadTable& weapons, const AiPrefs& prefs, int totalTurns, Rng& chanceRng,
                  const AiPlan* previous, const AiMapContext& mapCtx) {
    AiPlan plan;
    const int side = state.currentSide;
    // Per-PLAN "already used" tracking for the real scorer combinators
    // (Wave 8 Task H, AiTargetUsage's own citation) -- fresh every call,
    // shared across every group's emission this call.
    AiTargetUsage usage;

    // Carry forward persisted groups [RE ai.md fix round]: `active` is never
    // cleared once a group forms, and membership is stable multi-turn --
    // ai_DrlResetGroupTable only zeroes +0x24 (not modeled), never +0x4/
    // +0x28/+0x20/the phase-0 buffers. `posture` is set ONCE at formation
    // (ai.md: "+0x20 ... set once at group formation") -- NOT recomputed
    // here, matching that pin exactly (assignPosture only ever runs on
    // freshly-formed groups below).
    //
    // Liveness filter (this port's own necessary bookkeeping, not a claim
    // about the original's own buffer-cleanup behavior, which ai.md never
    // traced): drops any carried member that died or left the board since
    // last call, so emission never queues an order for a men<=0 index. A
    // group that loses its entire membership this way stays `active` (per
    // the confirmed finding above) but falls into assignGroupOrders' own
    // empty-phase0 -> idle gate below, exactly like a group that was always
    // empty.
    std::unordered_set<int> alreadyClaimed;
    if (previous) {
        for (const auto& prevGroup : previous->groups) {
            AiGroup carried = prevGroup;
            std::vector<int> alive;
            for (int idx : carried.phase0) {
                if (idx < 0 || size_t(idx) >= state.units.size()) continue;
                const auto& u = state.units[size_t(idx)];
                if (u.side != side || u.men <= 0) continue;
                alive.push_back(idx);
                alreadyClaimed.insert(idx);
            }
            carried.phase0 = std::move(alive);
            plan.groups.push_back(std::move(carried));
        }
    }

    std::vector<AiGroup> newGroups =
        formGroups(state, roster, side, alreadyClaimed, plan.groups.size());
    for (auto& g : newGroups) assignPosture(state, g, unitTypes, weapons);  // posture set ONCE, at formation only
    for (auto& g : newGroups) plan.groups.push_back(std::move(g));

    plan.globalStrategy = previous ? calculateGlobalStrategyPersisted(state, side, prefs,
                                                                      previous->globalStrategy, chanceRng, mapCtx.map)
                                   : calculateGlobalStrategyFresh(state, side, prefs, mapCtx.map);

    assignGroupOrders(plan.groups, plan.globalStrategy, prefs, chanceRng);
    for (auto& g : plan.groups) assignDefensiveGroupOrder(g);
    for (auto& g : plan.groups) applyClosingClamp(state, g);
    // FUN_0043b8b0's own hysteresis gate [RE, PINNED] -- NOT an unconditional
    // recompute (applyObjectiveHysteresis's own citation): only Attack/
    // AggressiveAttack groups ever get a new objective; everyone else keeps
    // theirs.
    for (auto& g : plan.groups) applyObjectiveHysteresis(state, g, mapCtx);

    for (size_t i = 0; i < plan.groups.size(); ++i) {
        emitForGroup(state, plan.groups[i], static_cast<int>(i), unitTypes, weapons, prefs, mapCtx,
                    plan.globalStrategy, totalTurns, chanceRng, usage, plan.orders);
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
