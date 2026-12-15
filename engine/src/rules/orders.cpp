#include "rules/orders.h"
#include "rules/abatis_strip.h"

#include <algorithm>
#include <cstdlib>

#include "gamedata/roster.h"
#include "rules/combat.h"  // refreshUnitMorale; effectiveStrength; weaponIntCol / unitClassOf (combat_basics.h)
                           // for prepareAttackFormation's gate reads
#include "rules/org_chart.h"           // commandingHqNearInLine
#include "rules/presentation.h"  // kPortGateFallbackText
#include "rules/rout_flight.h"    // executeRoutFlight (00497760, the half-start rout sweep)
#include "rules/stat_roller.h"
#include "rules/turn.h"  // sideHasLivingUnits

namespace cwg2 {

// See orders.h. The constants are applyRestDigInCap's own (below). The battle's 0.5 is the shared
// g_FormulaSeverityCap global (004ea268), so the two must stay equal.
static_assert(kRestCapLossWeight == kFormulaSeverityCap);
std::optional<int> restCap(int leaderU7, int origMen, int men) {
    if (men <= 0) return std::nullopt;
    const double strengthFactor = ((double(origMen) - double(men)) * kRestCapLossWeight + double(men)) / double(men);
    return std::clamp(roundHalfAway(double(leaderU7) * strengthFactor * kRestCapScale), 1, 99);
}

std::optional<int> restDigInCap(const BattleState& state, const BattleUnit& unit) {
    return restCap(leaderU7For(state, unit), unit.origMen, unit.men);
}

namespace {
constexpr std::array kSupplyTiers = {SupplyTier::kOver, SupplyTier::kFull, SupplyTier::kHalf, SupplyTier::kQrtr,
                                     SupplyTier::kNo};


// FUN_00415960 (drlform.c-adjacent, this task's own decompile read): walks
// the unit's own six hex neighbors (movement.h's own hexNeighbors, the SAME
// walk legalMoves' flood-fill uses) and counts how many hold a SAME-SIDE
// occupant -- the friendly-congestion gate resupplyLadder's own citation
// describes (3+ neighbors force No Supply; exactly 2 cap Over/Full down to
// Half). Out-of-bounds neighbors are silently skipped (never counted),
// matching every other bounds-tolerant reader in this codebase.
int friendlyNeighborCount(const BattleState& state, const BattleUnit& unit, const ScenarioMap& map) {
    const auto [col, row] = hexColRow(unit.hexId);
    int count = 0;
    for (const auto& [ncol, nrow] : hexNeighbors(col, row)) {
        if (!inMapBounds(map, ncol, nrow)) continue;
        const std::vector<int>& occ = state.unitsAt(hexIdOf(ncol, nrow));
        if (!occ.empty() && state.units[size_t(occ[0])].side == unit.side) ++count;
    }
    return count;
}

// The resolved outcome of requesting `tier` for a unit currently at
// `current`/`capacity` supply. FIX ROUND (spec review): FUN_004bd870 (cost)
// and FUN_004bda70 (write) do NOT share one "effective tier" -- a fresh
// side-by-side read of both bodies shows they apply the Over-downgrade and
// the friendly-congestion cap in DIFFERENT ORDERS, against DIFFERENT
// values, producing a genuine shipped-game asymmetry (below). `priceTier`
// and `grantTier` are therefore reported SEPARATELY; a caller that
// conflates them (this port's own original mistake) silently drops the
// asymmetry.
struct ResolvedTier {
    SupplyTier priceTier = SupplyTier::kNo;  // resolvePriceTier's own result
    SupplyTier grantTier = SupplyTier::kNo;  // resolveGrantTier's own result
    int newSupply = 0;  // newSupplyForTier(grantTier, ...)
    int deficit = 0;    // deficitForTier(priceTier, ...), clamped >=0
};

// FUN_004bd870's own literal order: `iVar5 = param_2; if ((iVar1 < iVar2) &&
// (param_2 == 0x410)) iVar5 = 0x411;` -- the Over-downgrade runs FIRST,
// unconditionally. THEN `iVar4 = FUN_00415960(...); if (iVar4 < 3) { if
// (1 < iVar4 && iVar5 < 0x412) iVar5 = 0x412; } else iVar5 = 0x414;` --
// the congestion cap tests the ALREADY-DOWNGRADED tier: exactly 2
// neighbors caps Over/Full (both < Half numerically) DOWN to Half; Qrtr/No
// (both > Half) are untouched by this specific check.
SupplyTier resolvePriceTier(SupplyTier requested, int current, int capacity, int friendlyNeighbors) {
    SupplyTier eff = requested;
    if (eff == SupplyTier::kOver && current < capacity) eff = SupplyTier::kFull;
    if (friendlyNeighbors >= 3) {
        eff = SupplyTier::kNo;
    } else if (friendlyNeighbors == 2 && (eff == SupplyTier::kOver || eff == SupplyTier::kFull)) {
        eff = SupplyTier::kHalf;
    }
    return eff;
}

// FUN_004bda70's own literal order (the DIVERGENCE from the cost fn):
// `iVar4 = param_2;` -- starts from the RAW REQUEST, not yet downgraded.
// `iVar3 = FUN_00415960(...); if (iVar3 < 3) { if (1 < iVar3 && 0x412 <
// param_2) iVar4 = 0x412; } else iVar4 = 0x414;` -- the congestion check
// tests `0x412 < param_2` (Qrtr or No, both > Half numerically) against
// the UNMODIFIED request: exactly 2 neighbors RAISES a Qrtr/No request UP
// to Half; it does NOT touch Over/Full (0x412 < 0x410/0x411 is false).
// ONLY AFTER that does the Over-downgrade run: `if ((iVar4 == 0x410) &&
// (iVar1 < iVar2)) iVar4 = 0x411;`, on whatever the congestion step left.
// (A No request never reaches this function: resolveTier returns first, as 004bdc60 does.)
// Net divergence from the price fn: requesting Full with exactly 2
// same-side neighbors prices at Half (resolvePriceTier caps it) but GRANTS
// Full in full (this check never fires for a Full request) -- a real
// "bargain" the shipped game has, not a bug this port invented; the
// mirror case (requesting Qrtr with 2 neighbors) grants Half's target
// while pricing at the cheap Qrtr rate -- an even better bargain.
SupplyTier resolveGrantTier(SupplyTier requested, int current, int capacity, int friendlyNeighbors) {
    SupplyTier eff = requested;
    if (friendlyNeighbors >= 3) {
        eff = SupplyTier::kNo;
    } else if (friendlyNeighbors == 2 && (eff == SupplyTier::kQrtr || eff == SupplyTier::kNo)) {
        eff = SupplyTier::kHalf;
    }
    if (eff == SupplyTier::kOver && current < capacity) eff = SupplyTier::kFull;
    return eff;
}

// Shared by both switches below (deficit/newSupply computation is
// identical in SHAPE between the two original functions -- only which
// EFFECTIVE tier feeds it differs, per resolvePriceTier/resolveGrantTier
// above).
int deficitForTier(SupplyTier tier, int current, int capacity) {
    switch (tier) {
        case SupplyTier::kOver: return (capacity - current) + 2;
        case SupplyTier::kFull: return capacity - current;
        case SupplyTier::kHalf: return (capacity >> 1) - current;
        case SupplyTier::kQrtr: return (capacity >> 2) - current;
        case SupplyTier::kNo: return 0;
    }
    return 0;
}

int newSupplyForTier(SupplyTier tier, int current, int capacity) {
    switch (tier) {
        case SupplyTier::kOver: return capacity + 2;
        case SupplyTier::kFull: return capacity;
        case SupplyTier::kHalf: return current < (capacity >> 1) ? (capacity >> 1) : current;
        case SupplyTier::kQrtr: return current < (capacity >> 2) ? (capacity >> 2) : current;
        case SupplyTier::kNo: return current;
    }
    return current;
}

ResolvedTier resolveTier(SupplyTier requested, int current, int capacity, int friendlyNeighbors) {
    // "if (iVar1 < iVar2 + 2) { ... }" -- BOTH originals wrap their WHOLE
    // remaining computation (congestion gate + switch) in this identical
    // outer gate: already at/past the Over ceiling (capacity+2) means
    // nothing left to gain, zero cost, supply unchanged, regardless of what
    // was requested -- the one piece of this function genuinely shared
    // between the two originals.
    if (current >= capacity + 2) return {requested, requested, current, 0};
    // ui_ConsumeSupplyPool (004bdc60), the only caller of both functions above, does nothing for a No
    // request (0x414): no cost, no write. Every resupply reaches it (the Dig In and Rest appliers
    // 004bc690 / 004bb760, and the idle sweep 004c00b0 through 'R'), so 004bda70's raise of a congested
    // No to Half is unreachable and No grants nothing.
    if (requested == SupplyTier::kNo) return {requested, requested, current, 0};

    const SupplyTier priceTier = resolvePriceTier(requested, current, capacity, friendlyNeighbors);
    const SupplyTier grantTier = resolveGrantTier(requested, current, capacity, friendlyNeighbors);

    ResolvedTier out;
    out.priceTier = priceTier;
    out.grantTier = grantTier;
    out.deficit = deficitForTier(priceTier, current, capacity);
    if (out.deficit < 0) out.deficit = 0;  // "if (iVar6 < 0) iVar6 = 0;"
    out.newSupply = newSupplyForTier(grantTier, current, capacity);
    return out;
}

// FUN_004bd870's own cost accumulation line: `(weapon.SupplyCost * deficit *
// effectiveStrength) / weapon.FullSupply`, integer-truncated (matching the
// original's own `int / int`). Guards capacity<=0 -> 0 rather than the
// original's own `util_AssertFail("what is full suply > 0")` -- rules/ never
// throws during play; a genuinely capacity-less weapon (bad mod data) just
// costs nothing rather than crashing.
int resupplyCostFor(const WeaponSupplyInfo& weapon, int deficit, int strength) {
    if (weapon.fullSupply <= 0) return 0;
    return (weapon.supplyCost * deficit * strength) / weapon.fullSupply;
}

// Shared apply step for applyDigIn/applyRest/endTurnBulkResupply: resolves
// `tier` against `unit`'s live state, refuses (no mutation) if
// `state.supplyPool[unit.side]` can't afford the resolved cost, otherwise
// writes the unit's new supply count and debits the pool -- ui_
// ConsumeSupplyPool's own "dispatch a tier-encoded amount... then subtract
// the returned cost from the acting unit's side's pool" shape (orders.md
// §3c), restructured as one function shared by all three call sites rather
// than three copies (DRY directive).
struct ApplyResupplyResult {
    bool applied = false;
    int cost = 0;
};

ApplyResupplyResult applyResupplyToUnit(BattleState& state, int unitIdx, const WeaponSupplyInfo& weapon,
                                        const ScenarioMap& map, SupplyTier tier) {
    if (tier == SupplyTier::kNo) return {true, 0};  // 004bdc60, even with a negative pool
    BattleUnit& unit = state.units[size_t(unitIdx)];
    const int neighbors = friendlyNeighborCount(state, unit, map);
    const ResolvedTier rt = resolveTier(tier, unit.supply, weapon.fullSupply, neighbors);
    const int cost = resupplyCostFor(weapon, rt.deficit, effectiveStrength(unit));

    if (cost > state.supplyPool[size_t(unit.side)]) return {false, 0};

    unit.supply = rt.newSupply;
    state.supplyPool[size_t(unit.side)] -= cost;
    return {true, cost};
}

// The routed settle pair's N scaling (re/notes/orders.md "Stage 20"): N' = round(N * d * m),
// d = (leader +0x70 - 30) * 0.025, m = 2.5 at difficulty 0, else 2.0. 00466e40 (stat8) multiplies
// N*d*m (466fa5..466fad), 00466ff0 (stat7) N*m*d (467155..46715d). A leader +0x70 at or below 30
// gives N' <= 0: no recovery. At any difficulty != 0, m is 3.0 when `hqNearInLine`
// (commandingHqNearInLine, 466f3c..466f96 / 4670ec..467146).
enum class SettleProduct { kNone, kNdm, kNmd };
int settleScaledN(const BattleState& state, const BattleUnit& unit, int n, int difficulty, bool hqNearInLine,
                  SettleProduct product) {
    const double d = (leaderInfluenceValue(state, unit, LeaderInfluenceSlot::kBreakpoint) - 30.0) * 0.025;
    const double m = difficulty == 0 ? 2.5 : hqNearInLine ? 3.0 : 2.0;
    return roundHalfAway(product == SettleProduct::kNdm ? double(n) * d * m : double(n) * m * d);
}

// One stat field's recovery (FUN_004669a0/FUN_00466a80, and with `settle` the routed settle pair
// 00466e40/00466ff0): N = abs(the resolved TERRFX recovery amount for `field` at the unit's own
// hex/class/formation, via the SAME terrainEffectSum walk moveCost/applyFormationToggle use), plus
// the 00466610 time-of-day boost when N > 0, scaled by settleScaledN for the settle pair, then
// 00466b80 mode 1 (stat_roller.h rollStatRecorded: + f(N, p), no ceiling here -- the FUN_00466640
// cap is applied by each caller after BOTH fields, applyRestDigInCap below). An unresolved or zero amount is N = 0 (no
// change, never an invented recovery). p is the unit's statDamageSuccessProbability
// at mode 1, with the +15 of commandingHqNearInLine (all four callers pass flag 1).
void statFieldRecovery(BattleState& state, int unitIdx, const SpreadTable& unitTypes, const ScenarioMap& map,
                       const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx,
                       int TerrFxRow::*field, int BattleUnit::*stat, const StatRollInputs& rolls,
                       DecrementSource source, SettleProduct settle = SettleProduct::kNone) {
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    const bool hqNearInLine = commandingHqNearInLine(state, unit);
    const int p = statDamageSuccessProbability(rolls.difficulty, StatDamageMode::kAdd, hqNearInLine, unit.stat10,
                                               unit.stat11, leaderU7For(state, unit));
    const TerrainEffectSum sum =
        terrainEffectSum(unit, unitTypes, map, tileInfo, terrFx, transFx, unit.hexId, field);
    const int amount = sum.resolved ? std::abs(sum.total) : 0;
    int n = amount > 0 ? amount + rolls.timeOfDayBonus : 0;
    if (settle != SettleProduct::kNone) n = settleScaledN(state, unit, n, rolls.difficulty, hqNearInLine, settle);
    rollStatRecorded(state, unitIdx, stat, n, p, StatDamageMode::kAdd, source, /*kind=*/0, rolls.log);
}

// The leader/strength cap (`FUN_00466640`, orders.md's own TODO -- NOW
// PORTED, Stage 9 Task 10 pin). Raw disassembly (466640-46671d, objdump):
// called UNCONDITIONALLY at the end of EACH of the four real callers that
// apply a rest/dig-in-family recovery (00466b80 mode 1) to stat7/stat8
// (`FUN_004669a0`/`FUN_00466a80` -- `applyRestDigInStatBuff`'s own pair
// below -- and `FUN_00466e40`/`FUN_00466ff0`, the routed-rally settle bonus
// `sweepRoutedUnitsForRally` applies), no leader-presence guard. Formula:
//   leaderU7 = combat_DrlBuildLeaderInfluenceBlock(unitIdx)->+0x6c  [RE
//     466649-46664b: `push esi(=unitIdx); call 0x44aed0`, dropped-arg hazard
//     RESOLVED by disasm -- the decompile's empty-parens call DOES pass
//     unitIdx; 46669d: `fild [edi+0x6c]`] -- this port's `leaderU7For`.
//   strengthFactor = ((origMen - men) * 0.5 + men) / men  [RE 466663-46668c;
//     the `0.5` is `g_FormulaSeverityCap`/`004ea268`, ALREADY raw-PE-verified
//     0.5 by the Stage 8 W3 terrain-decrement component (combat.cpp's own
//     `kFormulaSeverityCap`) -- the SAME global, not a second unknown. The
//     `DAT_004ffe2c == 0` gate at 466683 selects this branch; the `else`
//     (466690: `call 0x4de1a7`) is the SAME `DAT_004ffe2c`/`FUN_004de1a7`
//     pair already on record at `applyHotLeadStatDamage` (this file's own
//     citation there) -- confirmed here (not just precedented) to be a
//     shared FPU-emulation-library trampoline, not gameplay logic: its own
//     decompile (`004de1a7`) switches on `in_EAX & 0x3f` into ST0-7/`swi(6)`
//     trap handlers, and the callgraph shows ~10 wholly unrelated callers
//     project-wide (`004231c0`, `00462190`, `00493a80`, ... -- a shared
//     runtime stub, not per-site logic). This port takes the same,
//     already-established call: always the normal division branch.
//   cap = clamp(combat_DrlRoundToInt(leaderU7 * strengthFactor * K), 1, 99)
//     [RE 46669d-4666e1; `combat_DrlRoundToInt` confirmed at `0x475250`
//     itself (callgraph), not the unrelated `FUN_00475180`/`00475250`
//     "panel strength-display" pair roster.h separately cites -- same
//     address, different call site, no mixup]. `K` = `_DAT_004ea300` = 1.4,
//     RAW-PE-verified this pass (one-off PE section-table reader, re/
//     scripts, not committed per convention: file offset 0xe8d00, bytes
//     `66 66 66 66 66 66 f6 3f` = 1.4). Computed once here; the real bytes
//     recompute it twice (redundant, same inputs both times).
//   if stat7 > cap: stat7 = cap; if stat8 > cap: stat8 = cap  [RE
//     466704-466718 -- two INDEPENDENT ceiling clamps, record stride
//     confirmed `g_UnitDataTable_base + unitIdx*248 + 0x74`/`+0x78`, the
//     SAME absolute stat7/stat8 offsets this file already uses].
// `men <= 0` never happens for a live unit (a 0-men unit is evicted --
// combat.cpp's own citation); guarded defensively only, matching this
// file's own origMen<=0 guard precedent elsewhere. `leaderU7For` reads
// 0044aed0's clamped +0x6c slot, so it is never below 1 (combat.h's clamp
// citation).
void applyRestDigInCap(BattleState& state, int unitIdx) {
    BattleUnit& unit = state.units[size_t(unitIdx)];
    const std::optional<int> cap = restDigInCap(state, unit);
    if (!cap) return;
    if (unit.stat7 > *cap) unit.stat7 = *cap;
    if (unit.stat8 > *cap) unit.stat8 = *cap;
}

// The shared rest/dig-in stat buff (ui_ApplyRestEffects 004bb760 /
// ui_ApplyDigInEffects 004bc690, discriminant rest=0/dig-in=1, orders.md §9's
// now-RESOLVED "Per-unit dig-in/rest stat effects" dead-end): both apply the
// SAME fixed f(N, p) recovery (statFieldRecovery) to stat7 (roster +0x74, .UDT col 7 via
// FUN_004669a0) and stat8 (+0x78, col 8 via FUN_00466a80), then apply the
// leader/strength cap (FUN_00466640, `applyRestDigInCap` above) and
// RECOMPUTE stat9 (+0x7c, col 9) -- rest and dig-in differ ONLY in which
// TERRFX column feeds each (terrfx.h's O-Rest/H-Rest vs O-digin/H-digin
// citation) and in dig-in also setting dugIn (the caller's job). stat9 is
// NOT rolled: it is fully recomputed by `FUN_00467860`
// (`combat_DrlRecomputeUnitMorale`, `rules::refreshUnitMorale` -- combat.h's
// own citation has the full RE trail/formula/approximation labels), from the
// freshly-buffed (and now capped) stat7/stat8 + stat10/stat11 +
// terrain/history/weapon terms, minus attrition, clamped [1,99].
// **CORRECTED (Stage 8 Task 2/3): this call site previously read
// `fireEstimateForOwnUnit` here, under the SAME now-corrected "FUN_00467860
// == fireEstimateForOwnUnit" claim combat.md's Task 2 RE-verify disproved
// (that function is opponent-DEPENDENT and calls a real elevation function;
// this recompute is opponent-INDEPENDENT and does neither) -- reconciled to
// call the SAME `refreshUnitMorale` the per-attack CR 0x1c/0x1d refresh now
// uses (Task 3), one home for the formula, not a second copy that could
// drift.**
void applyRestDigInStatBuff(BattleState& state, int unitIdx, bool digIn, const SpreadTable& unitTypes,
                            const ScenarioMap& map, const TileInfoTable& tileInfo,
                            const TerrFxTable& terrFx, const TransFxTable& transFx,
                            const SpreadTable& weapons, const StatRollInputs& rolls) {
    const DecrementSource source = digIn ? DecrementSource::kDigIn : DecrementSource::kRest;
    // This port rolls stat7 (+0x74) then stat8 (+0x78), then the +0x7c
    // recompute. The original's applier order is the REVERSE (FUN_00466a80/
    // stat8 first, then FUN_004669a0/stat7), but each field's gain is the
    // fixed f(N, p) (stat_roller.h, srand(0) per call), so the field order is
    // immaterial. terrainEffectSum reads terrain (hex/class/formation), never
    // the stats, so buffing stat7 between the two rolls is safe.
    statFieldRecovery(state, unitIdx, unitTypes, map, tileInfo, terrFx, transFx,
                      digIn ? &TerrFxRow::digInRecover7 : &TerrFxRow::restRecover7, &BattleUnit::stat7, rolls, source);
    statFieldRecovery(state, unitIdx, unitTypes, map, tileInfo, terrFx, transFx,
                      digIn ? &TerrFxRow::digInRecover8 : &TerrFxRow::restRecover8, &BattleUnit::stat8, rolls, source);

    applyRestDigInCap(state, unitIdx);

    refreshUnitMorale(state, unitIdx, {unitTypes, weapons, map, tileInfo, terrFx, transFx});
}

}  // namespace

bool unitCanChangeFormation(const BattleUnit& unit, const SpreadTable& unitTypes) {
    const int formChangeCol = findColumn(unitTypes, "Form Change");
    return unit.unitTypeIdx >= 0 && cellIntAt(unitTypes, unit.unitTypeIdx, formChangeCol, 0) != 0;
}

// Wave 6 Task C: the pure decision half of prepareAttackFormation, keyed off
// HYPOTHETICAL fields rather than a live BattleUnit -- see orders.h's own
// citation (attackEligibilityFrom's per-move-flood-hex probe is why this
// exists). Mirrors prepareAttackFormation's own exemption ladder EXACTLY, via
// a scratch unit carrying only what weaponIntCol/unitClassOf/
// unitCanChangeFormation need to resolve (unitTypeIdx, weaponIdx, formation).
AttackFormationPreview computeAttackFormationPreview(int hexId, int formation, int mp, int unitTypeIdx,
                                                      int weaponIdx, const SpreadTable& unitTypes,
                                                      const SpreadTable& weapons, const ScenarioMap& map,
                                                      const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                                      const TransFxTable& transFx) {
    AttackFormationPreview out;
    out.resultFormation = formation;
    out.resultMp = mp;

    BattleUnit scratch;
    scratch.hexId = hexId;
    scratch.formation = formation;
    scratch.unitTypeIdx = unitTypeIdx;
    scratch.weaponIdx = weaponIdx;

    // Ranged/artillery (weapon Range > 1) take input_HandleAttackClick's OTHER
    // branch (FUN_00490430) -- no auto-formation-change there. Exempt.
    if (weaponIntCol(scratch, weapons, "Range", 0) > 1) return out;
    // Cavalry (class 5) attacks mounted OR dismounted -- input_HandleAttackClick's
    // own `class != 5` gate. Exempt.
    if (unitClassOf(scratch, unitTypes) == 5) return out;
    // Already in formation 1 (line/deployed), or the type simply can't reform:
    // nothing to change, attack proceeds as-is (the original's gate is
    // `formation != 1 && canChangeFormation`).
    if (formation == 1 || !unitCanChangeFormation(scratch, unitTypes)) return out;

    out.needsReform = true;
    const FormationToggleCost cost =
        computeFormationToggleCost(hexId, formation, unitTypeIdx, unitTypes, map, tileInfo, terrFx, transFx);
    // Mirrors applyFormationToggle's own three gates (resolved / total<1 /
    // total>mp) but collapses them to the ONE rejection reason
    // prepareAttackFormation has always surfaced for an unaffordable reform
    // -- "the original's only formation-driven attack block" (this
    // function's own prior citation), never River's own distinct "cannot
    // change formation here" wording.
    if (!cost.resolved || cost.total < 1 || cost.total > mp) {
        out.ok = false;
        out.reason = kPortGateFallbackText;
        return out;
    }
    out.cost = cost.total;
    out.resultMp = mpAfterDebit(mp, cost.total);
    out.resultFormation = formation == 0 ? 1 : 0;
    return out;
}

OrderResult prepareAttackFormation(BattleState& state, int attackerIdx, const RuleTables& tables,
                                   const StatRollInputs& fatigue) {
    if (attackerIdx < 0 || size_t(attackerIdx) >= state.units.size()) return {true, ""};
    const BattleUnit& atk = state.units[size_t(attackerIdx)];

    const AttackFormationPreview preview = computeAttackFormationPreview(
        atk.hexId, atk.formation, atk.mp, atk.unitTypeIdx, atk.weaponIdx, tables.unitTypes, tables.weapons,
        tables.map, tables.tileInfo, tables.terrFx, tables.transFx);
    if (!preview.needsReform) return {true, ""};
    if (!preview.ok) return {false, preview.reason};

    // Guaranteed affordable (the preview above just confirmed it) -- charge
    // the "Form" MP cost and flip to formation 1 via the SAME Task 8.5
    // machinery applyFormationToggle already provides. undo == nullptr: an
    // attack is non-undoable, so this doesn't stack its own undo entry
    // (resolveAttack clears the stack regardless). `fatigue` forwarded (Stage 8
    // W3) for the SAME formation-fatigue decrement applyFormationToggle's own
    // citation describes.
    return applyFormationToggle(state, attackerIdx, tables, nullptr, fatigue);
}

// Wave 6 Task C: the pure cost half of applyFormationToggle, keyed off
// HYPOTHETICAL fields rather than a live BattleUnit -- see orders.h's own
// citation. Builds a scratch unit carrying only what terrainEffectSum's own
// class/formation resolution needs (unitTypeIdx -> class, formation); the
// "Form" column is read at `hexId` (the SAME hex the scratch unit's own
// `hexId` field carries -- terrainEffectSum's `hexId` parameter and the
// passed-in unit's own field always agree here, unlike the Attack-MP
// preview's own target-hex read).
FormationToggleCost computeFormationToggleCost(int hexId, int formation, int unitTypeIdx,
                                               const SpreadTable& unitTypes, const ScenarioMap& map,
                                               const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                               const TransFxTable& transFx) {
    BattleUnit scratch;
    scratch.hexId = hexId;
    scratch.formation = formation;
    scratch.unitTypeIdx = unitTypeIdx;
    const TerrainEffectSum sum =
        terrainEffectSum(scratch, unitTypes, map, tileInfo, terrFx, transFx, hexId, &TerrFxRow::form);
    return {sum.resolved, sum.total};
}

namespace {

// The applier 0045dc00's own gates (+0x4c, the Form cost resolved, at least 1, within MP). It has no routed
// test: the attack click's reform (00416c10, 416e31..416e7c) and the 'F' handler (0044cee0, 44cf29) call it
// without one, so a routed unit's attack still reforms (#306).
OrderResult formationApplierGates(const BattleState& state, int unitIdx, const RuleTables& tables, int* costOut) {
    if (unitIdx < 0 || size_t(unitIdx) >= state.units.size()) return {false, ""};
    const BattleUnit& unit = state.units[size_t(unitIdx)];

    // Capability gate: UNITTYPE.TXT's own "Form Change" column (spread.md's
    // record +0x4c, orders.md §3b's citation) must be nonzero.
    if (!unitCanChangeFormation(unit, tables.unitTypes)) return {false, "This unit cannot change formation"};

    const FormationToggleCost cost =
        computeFormationToggleCost(unit.hexId, unit.formation, unit.unitTypeIdx, tables.unitTypes, tables.map,
                                   tables.tileInfo, tables.terrFx, tables.transFx);
    if (!cost.resolved) return {false, "Cannot change formation here"};
    // Sentinel: a resolved Form total < 1 (0 = "no formation change defined
    // here" per state_ApplyFormationChange's own `iVar2==0` refuse,
    // 0045dc00:33; negative -- e.g. River's -50 -- per FUN_00491760:67's own
    // `if (Form < 1) iVar6 = -1` forced-refuse, Wave 5 Task T pin) is a HARD
    // block, NOT a free toggle. The port previously clamped a non-positive
    // total to a 0 (free) cost here -- wrong on both readings above; fixed
    // this pass.
    if (cost.total < 1) return {false, "Cannot change formation here"};
    if (cost.total > unit.mp) return {false, "Not enough movement points"};
    if (costOut) *costOut = cost.total;
    return {true, ""};
}

}  // namespace

OrderResult checkFormationToggle(const BattleState& state, int unitIdx, const RuleTables& tables, int* costOut) {
    // 0045d9c0's silent twin 0045db30 (called at 45d9d8, and by ButtonBar1's repaint at 4bb485) refuses a
    // routed unit first (roster +0xac == 2, 45db58) (#306). BattleScreenInput handles the 004ffa08 mode gate.
    if (unitIdx >= 0 && size_t(unitIdx) < state.units.size() && isRouted(state.units[size_t(unitIdx)]))
        return {false, "Cannot change formation while routed"};
    return formationApplierGates(state, unitIdx, tables, costOut);
}

OrderResult applyFormationToggle(BattleState& state, int unitIdx, const RuleTables& tables, UndoStack* undo,
                                 const StatRollInputs& fatigue) {
    int cost = 0;
    const OrderResult legal = formationApplierGates(state, unitIdx, tables, &cost);
    if (!legal.ok) return legal;
    BattleUnit& unit = state.units[size_t(unitIdx)];

    UndoEntry entry;
    entry.unitIdx = unitIdx;
    entry.before = unit;  // snapshot BEFORE any mutation -- restores formation, mp, dugIn AND stat7/8/9 on undo

    // state_ApplyFormationChange's own severityClass-2 stat fatigue (combat.h's own
    // TerrainDamageClass::kFormFatigue citation), on every successful change (orders.h), read
    // from the PRE-flip formation's O-Form/H-Form row: 0045dc00 rolls 466870/466730 at
    // 45de0a/45de15 (414c40 reads +0xb0 at 414c93) and flips the formation only afterwards
    // (45de30..45de4f). The MP debit before it (45dde9..45de01) does not affect the roll.
    applyTerrainStatDamage(state, unitIdx, TerrainDamageClass::kFormFatigue, tables.unitTypes, tables.map,
                           tables.tileInfo, tables.terrFx, tables.transFx, fatigue);
    // Then the stat9 refresh: 45de1e `call 00467860` and the store at 45de26..45de2c, still
    // before the flip, so its terrain term reads the pre-change formation's Morale row too.
    // Captured in `entry.before`, so an undo restores stat9 with stat7/8 (Stage 16 T2c).
    refreshUnitMorale(state, unitIdx, tables);

    unit.formation = unit.formation == 0 ? 1 : 0;
    unit.mp = mpAfterDebit(unit.mp, cost); // 0045dc00 also collapses remainder 1 to 0
    // A formation change clears dug-in (Stage 6 playtest pass 5 item 4):
    // state_ApplyFormationChange (0045dc00:90) writes `dugInFlags = 0` on the
    // reforming unit -- re-forming breaks entrenchment. Captured in `entry.before`
    // above, so an undo of the toggle restores dug-in along with the formation.
    // (The attack-time reform routes through here too, but those non-arty classes
    // already clear dugIn in resolveAttack's own entry clear -- consistent.)
    unit.dugIn = false;

    // 0045dee7 selects the unit. Only a visible panel redraw (004b79b0, 0044a8a0)
    // stores morale again with the new formation, including on an attack-time reform.
    if (state.unitVisible(unit)) refreshUnitMorale(state, unitIdx, tables);

    if (undo) undo->push(std::move(entry));
    return {true, ""};
}

WeaponSupplyInfo weaponSupplyInfo(const BattleUnit& unit, const SpreadTable& weapons) {
    const int fullSupplyCol = findColumn(weapons, "Full Supply");
    const int supplyCostCol = findColumn(weapons, "Supply Cost");
    WeaponSupplyInfo info;
    info.fullSupply = cellIntAt(weapons, unit.weaponIdx, fullSupplyCol, 0);
    info.supplyCost = cellIntAt(weapons, unit.weaponIdx, supplyCostCol, 0);
    return info;
}

std::array<SupplyTierOption, 5> resupplyLadder(const BattleState& state, const BattleUnit& unit,
                                               const ScenarioMap& map, const WeaponSupplyInfo& weapon) {
    const int neighbors = friendlyNeighborCount(state, unit, map);
    std::array<SupplyTierOption, 5> options;
    for (size_t i = 0; i < kSupplyTiers.size(); ++i) {
        const SupplyTier tier = kSupplyTiers[i];
        const bool available = tier != SupplyTier::kOver || unit.supply >= weapon.fullSupply;
        const bool limited = neighbors >= 3 ? tier != SupplyTier::kNo
                                            : neighbors == 2 && tier < SupplyTier::kHalf;
        const ResolvedTier rt = resolveTier(tier, unit.supply, weapon.fullSupply, neighbors);
        const int cost = resupplyCostFor(weapon, rt.deficit, effectiveStrength(unit));
        options[i] = {tier, available ? rt.newSupply : unit.supply, available ? cost : 0, available, limited};
    }
    return options;
}

SupplyTier unitResupplyDefault(const std::array<SupplyTierOption, 5>& ladder, int pool) {
    // 004bc930: the last qualifying row wins. Over can only qualify at
    // capacity, when all the other costs are zero.
    SupplyTier selected = SupplyTier::kNo;
    for (SupplyTier tier : {SupplyTier::kOver, SupplyTier::kNo, SupplyTier::kQrtr,
                            SupplyTier::kHalf, SupplyTier::kFull}) {
        const auto& row = ladder[size_t(tier)];
        if (row.available && !row.limited && row.cost != 0 && row.cost <= pool) selected = tier;
    }
    return selected;
}

namespace {

// The MP conjuncts the Dig In and Rest pre-checks share (004bb9d0 / 004bb500 and their silent twins
// 004bb8b0 / 004bb690): refused at MP 0, then unless MP equals the type's full MP (UNITTYPE +0x30, the
// "MP" column; `!=`, so a unit that has spent any MP this half is refused).
bool mpUntouchedThisHalf(const BattleUnit& unit, const SpreadTable& unitTypes) {
    return unit.mp != 0 && unit.mp == unitFullMp(unit, unitTypes);
}

}  // namespace

bool resupplyLadderAsked(const BattleUnit& unit, const WeaponSupplyInfo& weapon) {
    return unit.supply < weapon.fullSupply + 2;  // 4baf8e..4baf9c: `cmp full+2, supply; jle -> 0x414`
}

OrderResult checkDigIn(const BattleState& state, int unitIdx, const SpreadTable& unitTypes, const ScenarioMap& map,
                       const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx) {
    if (unitIdx < 0 || size_t(unitIdx) >= state.units.size()) return {false, ""};
    const BattleUnit& unit = state.units[size_t(unitIdx)];

    // 004bb9d0 (silent twin 004bb8b0), in its order: routed (roster +0xac == 2), already dug in
    // (+0xd0 != 0). Class 2 (Engineer) then hands over to 004bbf30, whose terrain and MP tests below
    // are the same. Its probe (004bbbc0) must be able to commit the terrain change.
    if (isRouted(unit)) return {false, "Cannot dig in while routed"};
    if (unit.dugIn) return {false, "Already dug in"};
    if (unitClassOf(unit, unitTypes) == 2 && !canWorkAt(map, tileInfo, transFx, unit.hexId))
        return {false, "Cannot build or remove works here"};
    // Terrain: ALL-ROWS BOOLEAN, not a sum [RE 00414c40: the default record is
    // all-zero at raw PE file offset 0xebf10, then `_DAT_00501fd8` (Dig In?)
    // is set to 1 by the builder; RE 004149e0: each folded row zeroes it
    // when that row's own Dig In? value is 0, never adds -- movement.h's
    // own `TerrainEffectSum::allRowsNonZero` citation]. The `.TMD` overlay
    // (Stage 10 Task 4) never touches Dig In? -- `terrainEffectSum`'s own
    // citation, FUN_00414bc0 writes no such record offset.
    if (!terrainAllowsDigIn(unit, unit.formation, unitTypes, map, tileInfo, terrFx, transFx))
        return {false, "Cannot dig in here"};
    if (!mpUntouchedThisHalf(unit, unitTypes)) return {false, "Not enough movement points"};
    return {true, ""};
}

bool terrainAllowsDigIn(const BattleUnit& unit, int formation, const SpreadTable& unitTypes, const ScenarioMap& map,
                        const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx) {
    BattleUnit asFormed = unit;
    asFormed.formation = formation;
    return terrainAllRowsNonZero(
        terrainEffectSum(asFormed, unitTypes, map, tileInfo, terrFx, transFx, unit.hexId, &TerrFxRow::digIn));
}

OrderResult checkRest(const BattleState& state, int unitIdx, const SpreadTable& unitTypes, const ScenarioMap& map,
                      const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx) {
    if (unitIdx < 0 || size_t(unitIdx) >= state.units.size()) return {false, ""};
    const BattleUnit& unit = state.units[size_t(unitIdx)];

    // 004bb500 (silent twin 004bb690), in its order: routed; the terrain's Rest column (record +0x24,
    // `_DAT_00501fdc` set to 1 in 00414c40 and zeroed by 004149e0's Rest row test, the same all-rows
    // boolean as Dig In?); then the MP conjuncts. No dug-in test: a dug-in unit may rest.
    if (isRouted(unit)) return {false, "Cannot rest while routed"};
    const TerrainEffectSum gate =
        terrainEffectSum(unit, unitTypes, map, tileInfo, terrFx, transFx, unit.hexId, &TerrFxRow::rest);
    if (!terrainAllRowsNonZero(gate)) return {false, "Cannot rest here"};
    if (!mpUntouchedThisHalf(unit, unitTypes)) return {false, "Not enough movement points"};
    return {true, ""};
}

OrderResult applyDigIn(BattleState& state, int unitIdx, const SpreadTable& unitTypes, ScenarioMap& map,
                       const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx,
                       const SpreadTable& weapons, SupplyTier tier, const StatRollInputs& rolls, UndoStack* undo) {
    const OrderResult legal = checkDigIn(state, unitIdx, unitTypes, map, tileInfo, terrFx, transFx);
    if (!legal.ok) return legal;
    BattleUnit& unit = state.units[size_t(unitIdx)];

    if (unitClassOf(unit, unitTypes) == 2) {
        if (!engineerWorkAt(state, map, tileInfo, transFx, unit.hexId)) return {false, "Cannot change terrain"};
        unit.mp = 0;
        if (undo) undo->clear();
        return {true, ""};
    }

    // 004bc690: ui_ConsumeSupplyPool(unit, tier) first. An unaffordable pool does not block the dig-in
    // (the port's applyResupplyToUnit refuses the resupply alone).
    const WeaponSupplyInfo weapon = weaponSupplyInfo(unit, weapons);
    applyResupplyToUnit(state, unitIdx, weapon, map, tier);

    // Stat buff (Task 15): dig-in reads the O-digin/H-digin recovery columns.
    applyRestDigInStatBuff(state, unitIdx, /*digIn=*/true, unitTypes, map, tileInfo, terrFx, transFx,
                           weapons, rolls);

    unit.dugIn = true;
    unit.mp = 0;

    if (undo) undo->clear();
    return {true, ""};
}

OrderResult applyRest(BattleState& state, int unitIdx, const SpreadTable& unitTypes, const ScenarioMap& map,
                      const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx,
                      const SpreadTable& weapons, SupplyTier chosenTier, const StatRollInputs& rolls,
                      UndoStack* undo) {
    // 0044cbf0 asks 004bb690 (checkRest) before applying; a refusal changes nothing.
    const OrderResult legal = checkRest(state, unitIdx, unitTypes, map, tileInfo, terrFx, transFx);
    if (!legal.ok) return legal;
    BattleUnit& unit = state.units[size_t(unitIdx)];

    const WeaponSupplyInfo weapon = weaponSupplyInfo(unit, weapons);
    const ApplyResupplyResult resupply = applyResupplyToUnit(state, unitIdx, weapon, map, chosenTier);
    // orders.h's own citation: rest is entirely ABOUT the chosen tier, so an
    // unaffordable pool refuses the WHOLE order (no MP spent, no state
    // change, no stat buff) rather than a silent no-op resupply the way
    // dig-in degrades.
    if (!resupply.applied) return {false, "Insufficient supply"};

    // Stat buff (Task 15): rest reads the O-Rest/H-Rest recovery columns.
    applyRestDigInStatBuff(state, unitIdx, /*digIn=*/false, unitTypes, map, tileInfo, terrFx, transFx,
                           weapons, rolls);

    unit.mp = 0;

    if (undo) undo->clear();
    return {true, ""};
}

BulkResupplyResult endTurnBulkResupply(BattleState& state, int side, const ScenarioMap& map,
                                       const SpreadTable& weapons, SupplyTier chosenTier) {
    BulkResupplyResult result;
    for (size_t i = 0; i < state.units.size(); ++i) {
        BattleUnit& unit = state.units[i];
        if (unit.side != side || unit.movedThisHalf) continue;  // combat.md Dyntrace's own eligibility gate
        if (state.removedFromRoster(unit)) continue;  // the original's roster no longer holds the record

        const WeaponSupplyInfo weapon = weaponSupplyInfo(unit, weapons);
        const ApplyResupplyResult resupply = applyResupplyToUnit(state, int(i), weapon, map, chosenTier);
        if (resupply.applied) {
            ++result.unitsResupplied;
            result.totalCost += resupply.cost;
        }
        // orders.h's own citation: an unaffordable unit is SKIPPED, not an
        // abort of the whole pass -- later units in `state.units` order may
        // still be affordable even after an earlier one drained the pool.
    }
    return result;
}

std::array<SupplyTierOption, 5> aggregateResupplyLadder(const BattleState& state, int side,
                                                         const ScenarioMap& map, const SpreadTable& weapons) {
    std::array<SupplyTierOption, 5> totals = {
        SupplyTierOption{SupplyTier::kOver, 0, 0, false},
        SupplyTierOption{SupplyTier::kFull, 0, 0, true},
        SupplyTierOption{SupplyTier::kHalf, 0, 0, true},
        SupplyTierOption{SupplyTier::kQrtr, 0, 0, true},
        SupplyTierOption{SupplyTier::kNo, 0, 0, true},
    };
    bool anyAtCapacity = false;  // Over previews available iff AT LEAST ONE eligible unit is at capacity
    for (const BattleUnit& unit : state.units) {
        if (unit.side != side || unit.movedThisHalf || state.removedFromRoster(unit)) continue;  // as endTurnBulkResupply
        const WeaponSupplyInfo weapon = weaponSupplyInfo(unit, weapons);
        if (unit.supply >= weapon.fullSupply) anyAtCapacity = true;
        const auto ladder = resupplyLadder(state, unit, map, weapon);
        for (size_t i = 0; i < totals.size(); ++i) totals[i].cost += ladder[i].cost;
    }
    totals[0].available = anyAtCapacity;
    return totals;
}

namespace {
// The bulk cost probe (004bd870 with unit -1) and the sweep (004c00b0) test the same roster.
bool idleForAutoRest(const BattleUnit& unit, int side, const SpreadTable& unitTypes) {
    return unit.side == side && unit.outcomeCode == kOutcomeActive && unit.arrivalTurn == 0 &&
           unit.mp == unitFullMp(unit, unitTypes);
}
}  // namespace

SupplyTier aiEndTurnSupplyTier(const BattleState& state, const SpreadTable& unitTypes,
                               const SpreadTable& weapons, const ScenarioMap& map) {
    const int side = state.currentSide;
    const int budget = state.supplyPool[side] / 4;  // signed, truncated toward zero (4c00ea..4c0189)
    std::array<int, kSupplyTiers.size() - 1> costs{};
    for (const auto& unit : state.units) {
        if (!idleForAutoRest(unit, side, unitTypes)) continue;
        const auto ladder = resupplyLadder(state, unit, map, weaponSupplyInfo(unit, weapons));
        // The human preview disables Over below capacity. 004bd870 charges Full in that case.
        costs[0] += ladder[0].available ? ladder[0].cost : ladder[1].cost;
        for (size_t i = 1; i < costs.size(); ++i) costs[i] += ladder[i].cost;
    }
    for (size_t i = 0; i < costs.size(); ++i)
        if (costs[i] < budget) return kSupplyTiers[i];
    return SupplyTier::kNo;
}

IdleAutoRestResult sweepIdleUnitsForAutoRest(BattleState& state, int side, const SpreadTable& unitTypes,
                                             const SpreadTable& weapons, const ScenarioMap& map,
                                             const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                             const TransFxTable& transFx, SupplyTier tier,
                                             const StatRollInputs& rolls) {
    IdleAutoRestResult result;
    for (size_t i = 0; i < state.units.size(); ++i) {
        if (!idleForAutoRest(state.units[i], side, unitTypes)) continue;

        const OrderResult r =
            applyRest(state, int(i), unitTypes, map, tileInfo, terrFx, transFx, weapons, tier, rolls, nullptr);
        if (r.ok) ++result.unitsRested;
        // An unaffordable/illegal-terrain unit is SKIPPED (applyRest's own
        // refusal leaves it untouched), not an abort of the whole sweep --
        // same "later units may still qualify" posture as endTurnBulkResupply.
    }
    return result;
}

namespace {

// The roster index of the record that follows `rosterIndex` in the original's roster: the next index
// 0046c670 has not deleted (BattleState::removedFromRoster). A pending reinforcement or an other-side
// unit is still a record. A row off the board at start (hex 99999, no arrival turn) is dropped by
// buildBattleState and would count as a record too; no shipped .UDT has one.
int nextRosterRecordAfter(const BattleState& state, int rosterIndex) {
    if (rosterIndex < 0) return -1;
    int next = rosterIndex + 1;
    for (;;) {
        const std::optional<int> idx = state.stateIndexForRoster(next);
        if (!idx || !state.removedFromRoster(state.units[size_t(*idx)])) return next;
        ++next;
    }
}

}  // namespace

RoutedRallyResult sweepRoutedUnitsForRally(BattleState& state, int side, const SpreadTable& unitTypes,
                                           const SpreadTable& weapons, const ScenarioMap& map,
                                           const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                           const TransFxTable& transFx, const StatRollInputs& rolls) {
    RoutedRallyResult result;
    // 00497f60 walks the roster in roster order (ebx index, esi record offset), so the port walks
    // state.units by rosterIndex: arrivals are appended to state.units, out of roster order.
    std::vector<int> order(state.units.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = int(i);
    std::sort(order.begin(), order.end(), [&](int a, int b) {  // rosterIndex is unique
        return state.units[size_t(a)].rosterIndex < state.units[size_t(b)].rosterIndex;
    });
    int skipRoster = -1;  // the roster record a deletion this walk shifted into the deleted slot (#84)
    for (const int unitIdx : order) {
        const size_t i = size_t(unitIdx);
        if (skipRoster >= 0 && state.units[i].rosterIndex >= skipRoster) {
            const bool skipped = state.units[i].rosterIndex == skipRoster;
            skipRoster = -1;
            if (skipped) continue;
        }
        // Stage 10 Task 11 fold: the raw `outcomeCode == 2` compare replaced
        // by the shared `isRouted` predicate (battle_state.h, Task 9) --
        // same value, one named spelling instead of a re-typed magic number.
        if (state.units[i].side != side || !isRouted(state.units[i])) continue;

        // Settle bonus (combat_DrlApplyRestSettlingHealthRecover/OrgRecover,
        // 00466e40/00466ff0): the SAME O-Rest/H-Rest columns and 00466b80 mode 1
        // applyRest's own stat buff uses, through statFieldRecovery (no supply-
        // pool/legality-gate/mp-zero side effects -- a DIFFERENT, smaller
        // mechanism than applyRest, orders.h's own citation), with the pair's
        // leader-rating N scaling (settleScaledN, #65). Both are real `FUN_00466640`
        // callers too (callgraph-confirmed, Stage 9 Task 10) -- the cap applies here exactly
        // as in `applyRestDigInStatBuff`.
        // 00497f60 calls 00466e40 (stat8) first, then 00466ff0 (stat7).
        statFieldRecovery(state, unitIdx, unitTypes, map, tileInfo, terrFx, transFx, &TerrFxRow::restRecover8,
                          &BattleUnit::stat8, rolls, DecrementSource::kRallySettle, SettleProduct::kNdm);
        statFieldRecovery(state, unitIdx, unitTypes, map, tileInfo, terrFx, transFx, &TerrFxRow::restRecover7,
                          &BattleUnit::stat7, rolls, DecrementSource::kRallySettle, SettleProduct::kNmd);
        applyRestDigInCap(state, unitIdx);

        // roll=0 -- combat_DrlAttemptRally's own automatic single-roll branch
        // pushes a literal 0 for calcAttackNumber's rallyRollBonus (combat.h's
        // own attemptRally citation has the raw-byte push-sequence recovery),
        // NOT the manual loop's 1..5 -- an automatic per-half-start attempt
        // gets no roll-count bonus.
        if (attemptRally(state, unitIdx, unitTypes, weapons, terrFx, transFx, tileInfo, map, /*roll=*/0)) {
            // GH #20's reset (battle_state.h outcomeCode writers; the manual
            // 'Y' path below is the other rally writer).
            state.units[i].outcomeCode = kOutcomeActive;
            state.units[i].fleeMode = 0;  // 44c904; the target +0xe8 stays (pins-rout-body.md headline 8)
            // The 'Y' handler (input_ApplyRallyCommand) this success also routes through zeroes
            // movePoints. Not ported: 004c02d0's state_ResetUnitsForNewTurn runs right after
            // this sweep (endHalf's hook, #80) and refills mp for every unit, so the zero
            // can never be observed.
            ++result.rallied;
        } else {
            // 00497760(u, 0) (497fb9) for a failed rally, outside any attack.
            RoutFlightResult flight =
                executeRoutFlight(state, unitIdx, std::nullopt, {unitTypes, weapons, map, tileInfo, terrFx, transFx});
            result.routFlights.push_back(flight.record);
            result.routNotices.insert(result.routNotices.end(), flight.notices.begin(), flight.notices.end());
            // flight.supplyCaptured is not reported: the next attack's CR 1 zeroes [0x6026cc] before any read.
            ++result.forcedRetreat;
            // Both removals delete the unit: the early delete inside 00497760 (497832), the no-path removal
            // here (497fd5: v == 0 and +0x8c == -1 after its lift).
            if (flight.record.exit != RoutExit::kFled) {
                ++result.destroyed;
                state.sortStacksByRoster();  // 497832 / 497fd5 -> 46c7d0
                // #84: a deleted unit shifts every later record down one slot, and the loop still steps
                // `add esi, 0xf8; inc ebx` (497fdd..497fe3), so the next record is never visited:
                // no settle, no rally roll, none of its draws.
                skipRoster = nextRosterRecordAfter(state, state.units[i].rosterIndex);
                // #83: 0046c670's tail ends the battle when the side has no unit left (004c08b0,
                // 46c810). DEVIATION: the original reads +0xb4 of the record now at the deleted
                // slot (46c7e4..46c7fb, after the shift), the next record's side, so an emptied
                // side whose next record is the other side's goes undetected. The port tests the
                // deleted unit's own side (Andy's ruling on #83).
                if (!sideHasLivingUnits(state, state.units[i].side)) result.sideEliminated = true;
            }
        }
    }
    return result;
}

// ---- Manual Rally ----

namespace {

// Shared 1-5 roll ladder for BOTH `combat_DrlCalcRallyCost`'s cost estimate
// AND `combat_DrlAttemptRally`'s manual (`param_2==0`) 5-try loop (orders.h's
// own `rallyCost` citation, combat.h's own `attemptRally`/`calcAttackNumber`
// citations have the full raw-byte trail, PORTED as of the T11 fix round):
// first roll (1-5) whose `attemptRally(..., roll)` clears `FUN_00463a00`'s
// class threshold wins; exhausting all 5 clamps to `roll=5` (a failure).
// `attemptRally`'s own `roll` argument feeds `calcAttackNumber`'s
// `rallyRollBonus`, so attackNumber climbs by 0.016 per rung -- a LATER roll
// genuinely has a better chance than an earlier one, matching the real
// game's own ladder shape (see combat.h's citation for the raw-byte
// derivation). Reuses the port's existing single-roll `attemptRally`
// predicate rather than re-deriving the threshold table a second time here
// -- this task's own explicit brief.
struct RallyLadderRoll {
    int rollsUsed = 5;
    bool succeeded = false;
};
RallyLadderRoll rallyLadderRoll(const BattleState& state, int unitIdx, const SpreadTable& unitTypes,
                                const SpreadTable& weapons, const TerrFxTable& terrFx, const TransFxTable& transFx,
                                const TileInfoTable& tileInfo, const ScenarioMap& map) {
    for (int roll = 1; roll <= 5; ++roll) {
        if (attemptRally(state, unitIdx, unitTypes, weapons, terrFx, transFx, tileInfo, map, roll)) return {roll, true};
    }
    return {5, false};
}

}  // namespace

int rallyCost(const BattleState& state, int unitIdx, const SpreadTable& unitTypes, const SpreadTable& weapons,
             const TerrFxTable& terrFx, const TransFxTable& transFx, const TileInfoTable& tileInfo,
             const ScenarioMap& map) {
    const RallyLadderRoll ladder = rallyLadderRoll(state, unitIdx, unitTypes, weapons, terrFx, transFx, tileInfo, map);
    // `0x463b0d-0x463b18`: `imul eax,edi(=roll) ; cdq ; idiv ecx(=0xa)` -- a
    // signed truncating integer division; C++'s own `/` on two `int`s already
    // truncates toward zero, matching the raw bytes bit-for-bit.
    return state.units[size_t(unitIdx)].men * ladder.rollsUsed / 10;
}

ManualRallyPlan planManualRally(const BattleState& state, int unitIdx, const SpreadTable& unitTypes,
                                const SpreadTable& weapons, const TerrFxTable& terrFx, const TransFxTable& transFx,
                                const TileInfoTable& tileInfo, const ScenarioMap& map) {
    ManualRallyPlan plan;
    const BattleUnit& unit = state.units[size_t(unitIdx)];

    // Entry gate: input_HandleUnitActionClick's own outcomeCode==2 top-level
    // branch -- this action isn't even offered otherwise.
    if (!isRouted(unit)) {
        plan.refusal = ManualRallyRefusal::kNotRouted;
        return plan;
    }
    // Precondition A -- full MP (orders.md's own citation: movePoints >=
    // UNITTYPE.MP, via the shared `unitFullMp` reader). String 199 carries no
    // numbers, so cost/pool stay at their 0 default.
    if (unit.mp < unitFullMp(unit, unitTypes)) {
        plan.refusal = ManualRallyRefusal::kNotEnoughMp;
        return plan;
    }
    // Precondition B -- pool affordability (combat_DrlCalcRallyCost's own
    // estimate ladder, run and DISCARDED here except for its cost number --
    // orders.md's own "a separate simulated ladder" finding).
    plan.cost = rallyCost(state, unitIdx, unitTypes, weapons, terrFx, transFx, tileInfo, map);
    plan.pool = state.moralePool[size_t(unit.side)];
    if (plan.pool < plan.cost) {
        plan.refusal = ManualRallyRefusal::kInsufficientMorale;
        return plan;
    }
    // Both preconditions clear -> the REAL attempt (`combat_DrlAttemptRally`,
    // `param_2==0`): its own independent 1-5 roll loop, re-run from scratch
    // per the original's own two-loop shape (`rallyCost`'s own DISCLOSED GAP
    // note: identical to the estimate above, by construction, in this port).
    const RallyLadderRoll attempt = rallyLadderRoll(state, unitIdx, unitTypes, weapons, terrFx, transFx, tileInfo, map);
    plan.succeeded = attempt.succeeded;
    plan.rollsUsed = attempt.rollsUsed;  // 5 on failure, the 'B' payload and the asked cost's factor
    plan.askedCost = roundHalfAway(double(unit.men * plan.rollsUsed) * 0.1);  // [0x4ea1c8]; 00475250
    return plan;
}

bool computerAcceptsMoraleSpend(const BattleState& state, int side, int cost) {
    // DEVIATION (#302): the side's own pool, not g_SideMoralePool[0] (deviations.md row 33).
    const int pool = state.moralePool[size_t(side)];
    return (pool >> 2) > cost;
}

bool computerAcceptsRally(const BattleState& state, int unitIdx, const ManualRallyPlan& plan) {
    return computerAcceptsMoraleSpend(state, state.units[size_t(unitIdx)].side, plan.askedCost);
}

OrderResult commitManualRally(BattleState& state, int unitIdx, const ManualRallyPlan& plan, UndoStack* undo) {
    // Defensive no-op -- see orders.h's own citation. Reuses the already-
    // defined kRally* string for the one refusal it applies to verbatim
    // (no runtime substitution needed); the other two get a short,
    // hand-written reason, matching applyFormationToggle/applyDigIn/
    // applyRest's own existing short-reason convention elsewhere in this
    // file (`unit.mp` == 0's own literal modal text needs `cost`/`pool`
    // substituted, which is the SHELL's job with the same `plan` it already
    // holds -- not duplicated here).
    switch (plan.refusal) {
        case ManualRallyRefusal::kNone: break;
        case ManualRallyRefusal::kNotRouted: return {false, "Rally is not available -- unit is not routed"};
        case ManualRallyRefusal::kNotEnoughMp: return {false, kRallyNotEnoughMpText};
        case ManualRallyRefusal::kInsufficientMorale: return {false, "Insufficient Army morale to rally"};
    }
    BattleUnit& unit = state.units[size_t(unitIdx)];
    // Apply handlers 0044c850('Y')/0044ca90('B') -- orders.md's own effects
    // table, both keyed off the SAME shared `payload[1]` (= `rollsUsed`).
    state.moralePool[size_t(unit.side)] += unit.men * plan.rollsUsed / -10;
    unit.historyStat += plan.rollsUsed * 4;
    unit.mp = 0;  // unconditional on either outcome
    if (plan.succeeded) {
        // 'Y' -- the manual rally writer of outcomeCode 0 (battle_state.h
        // outcomeCode writers). It also zeroes the flee mode +0xe4 (44c904) and leaves the
        // target +0xe8 (pins-rout-body.md headline 8).
        unit.outcomeCode = kOutcomeActive;
        unit.fleeMode = 0;
    }
    // Rally never takes the undo-snapshot path (param_4 constant 1 at all 3
    // builder call sites) -- grouped with Attack/Dig-in/Rest as an undo
    // barrier order (orders.md §4's extended directive).
    if (undo) undo->clear();
    return {true, ""};
}

// ---- Charge ----

double chargeThreshold(int unitClass, int formation) {
    return (unitClass == 5 && formation == 0) ? 1.2 : 1.4;  // 0x3ff3333333333333 / 0x3ff6666666666666
}

bool chargeReadinessShort(double readiness, double threshold) { return readiness < threshold - 0.3; }

bool chargeReadyInPlace(const BattleState& state, int unitIdx, const SpreadTable& unitTypes) {
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    const double threshold = chargeThreshold(unitClassOf(unit, unitTypes), unit.formation);
    if (chargeReadinessShort(chargeReadinessInPlace(state, unitIdx), threshold)) return false;
    return threshold < attackNumberInPlace(state, unitIdx);
}

ChargePlan planCharge(const BattleState& state, int unitIdx, int targetHexId, int fromHexId,
                      const SpreadTable& unitTypes, const SpreadTable& weapons, const TerrFxTable& terrFx,
                      const TransFxTable& transFx, const TileInfoTable& tileInfo, const ScenarioMap& map) {
    ChargePlan plan;
    const BattleUnit& unit = state.units[size_t(unitIdx)];

    // Step 1: threshold (00464a70's own class/formation-keyed raw doubles).
    const double threshold = chargeThreshold(unitClassOf(unit, unitTypes), unit.formation);

    // Step 3 (checked FIRST among the comparisons -- orders.h's own citation:
    // the raw disasm computes 'an' textually before 'ready', but branches on
    // 'ready' first). Pure hex-based -- no live opponent unit needed, so
    // this runs regardless of target-hex occupancy.
    const double readiness = chargeReadiness(state, unitIdx, targetHexId, fromHexId, unitTypes, map);
    if (chargeReadinessShort(readiness, threshold)) {
        plan.refusal = ChargeRefusal::kLosingHeart;
        return plan;
    }

    // Steps 4-6: the three "no charge needed" free-charge short-circuits. An empty
    // target hex (step 5) gives the same answer as troopsInHex == 0 whatever `an` is.
    const std::vector<int>& occupants = state.unitsAt(targetHexId);
    const int opponentIdx = occupants.empty() ? -1 : occupants[0];  // read only while !occupants.empty()
    bool freeCharge = occupants.empty();
    if (!freeCharge) {
        const double an = calcAttackNumberAtHex(state, unitIdx, targetHexId, fromHexId, unitTypes, weapons, terrFx,
                                                transFx, tileInfo, map);
        const int troopsInHex = sumTroopsInHex(state, targetHexId);
        if (an > threshold || troopsInHex == 0) {
            freeCharge = true;
        } else if (double(effectiveStrength(unit)) / double(troopsInHex) > 6.0) {
            freeCharge = true;
        }
    }

    if (!freeCharge) {
        // Step 7: the roll ladder -- SAME shape rallyLadderRoll's own 1-5
        // loop uses above, but against THIS gate's own threshold/opponent
        // (not attemptRally's class table) and the melee-direct
        // (indirectFire=false) calcAttackNumber convention.
        int rollsUsed = 0;
        for (int roll = 1; roll <= 5; ++roll) {
            const double an = calcAttackNumber(state, unitIdx, opponentIdx, unitTypes, weapons, terrFx, transFx,
                                               tileInfo, map, /*indirectFire=*/false, /*rallyRollBonus=*/roll,
                                               fromHexId);
            if (an > threshold) {
                rollsUsed = roll;
                break;
            }
        }
        if (rollsUsed == 0) {
            plan.refusal = ChargeRefusal::kLosingHeart;
            return plan;
        }
        // Step 8: the unit-zero pricing quirk -- orders.h's own citation has
        // the full disclosure (g_UnitDataTable[DAT_005f3168], a
        // never-written campaign-session BSS global that resolves to roster
        // unit 0's CURRENT strength in every real session, not the charging
        // unit's own). `0x463b0d`-style signed truncating division, matching
        // `rallyCost`'s own `/` convention.
        const int cost = state.units[0].men * rollsUsed / 5;
        if (cost == 0) {
            plan.refusal = ChargeRefusal::kLosingHeart;
            return plan;
        }
        // Step 9: pool affordability.
        const int pool = state.moralePool[size_t(unit.side)];
        if (pool < cost) {
            plan.refusal = ChargeRefusal::kInsufficientMorale;
            plan.cost = cost;
            plan.pool = pool;
            return plan;
        }
        plan.needsConfirm = true;
        plan.rollsUsed = rollsUsed;
        plan.cost = cost;
        plan.pool = pool;
    }
    // freeCharge: rollsUsed/cost/pool stay at their 0 default, needsConfirm
    // stays false -- Task 4's own resolveAttack issues this AS a charge
    // (HTHCF on) at once, no modal, no pool debit.
    return plan;
}

}  // namespace cwg2
