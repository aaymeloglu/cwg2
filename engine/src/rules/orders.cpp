#include "rules/orders.h"

#include <algorithm>
#include <cstdlib>

#include "gamedata/roster.h"
#include "rules/combat.h"  // weaponIntCol / unitClassOf -- prepareAttackFormation's gate reads; refreshUnitMorale

namespace cwg2 {

namespace {

// gamedata/roster.h's organizationStrength() -- the SAME formula
// battle_hud.cpp's displayedStrength() calls, hoisted to gamedata/ (Stage 6
// Task 8.5 quality-review fold-in) precisely so this rules/-layer call site
// and that shell/-layer one share one canonical implementation instead of
// two duplicated citation blocks; `cwg2_rules` already links `cwg2_gamedata`
// PUBLIC, so no layering change was needed, just the hoist. This task's own
// read of FUN_004bd870/004bda70 (`iVar3 = FUN_00475180(uVar7)`) is what
// established the resupply-cost formula's multiplier IS this same call.
// CURRENT men (roster +0xbc = .strength), NOT origMen: FUN_00475180
// unconditionally reads .strength (types.h:144), so the resupply-cost path
// reads current men in the original -- the IDENTICAL confirmed bug as
// combat.cpp's six organization-strength sites (Stage 6 Task 15, combat.md
// item 10). Matches battle_hud.cpp's displayedStrength() and combat.cpp.
int effectiveStrength(const BattleUnit& u) {
    return organizationStrength(u.stat7, u.stat8, u.men);
}

// FUN_00415960 (drlform.c-adjacent, this task's own decompile read): walks
// the unit's own six hex neighbors (movement.h's own hexNeighbors, the SAME
// walk legalMoves' flood-fill uses) and counts how many hold a SAME-SIDE
// occupant -- the friendly-congestion gate resupplyLadder's own citation
// describes (3+ neighbors force No Supply; exactly 2 cap Over/Full down to
// Half). Out-of-bounds neighbors are silently skipped (never counted),
// matching every other bounds-tolerant reader in this codebase.
int friendlyNeighborCount(const BattleState& state, const BattleUnit& unit, const ScenarioMap& map) {
    const int col = unit.hexId / 100;
    const int row = unit.hexId % 100;
    int count = 0;
    for (const auto& [ncol, nrow] : hexNeighbors(col, row)) {
        if (ncol < 0 || ncol >= map.info.xsize || nrow < 0 || nrow >= map.info.ysize) continue;
        const std::vector<int>& occ = state.unitsAt(ncol * 100 + nrow);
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
// Net divergence from the price fn: requesting Full with exactly 2
// same-side neighbors prices at Half (resolvePriceTier caps it) but GRANTS
// Full in full (this check never fires for a Full request) -- a real
// "bargain" the shipped game has, not a bug this port invented; the
// mirror case (requesting Qrtr/No with 2 neighbors) grants Half's target
// while pricing at the cheap Qrtr/No rate -- an even better bargain.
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
    BattleUnit& unit = state.units[size_t(unitIdx)];
    const int neighbors = friendlyNeighborCount(state, unit, map);
    const ResolvedTier rt = resolveTier(tier, unit.supply, weapon.fullSupply, neighbors);
    const int cost = resupplyCostFor(weapon, rt.deficit, effectiveStrength(unit));

    if (cost > state.supplyPool[size_t(unit.side)]) return {false, 0};

    unit.supply = rt.newSupply;
    state.supplyPool[size_t(unit.side)] -= cost;
    return {true, cost};
}

// One stat field's binomial per-point recovery (FUN_004669a0/FUN_00466a80's
// shared shape): N = abs(the resolved TERRFX recovery amount for `field` at
// the unit's own hex/class/formation, via the SAME terrainEffectSum walk
// moveCost/applyFormationToggle use); if N>0 add the time-of-day bonus
// (FUN_00466610); roll binomial(N, P) via the SHARED roller (Stage 8 W3
// hoist -- combat.h's own `rollStatDamage`/`statDamageSuccessProbability`,
// replacing this file's former private `binomialSuccesses`/
// `restDigInSuccessProbability` copies, DRY directive: combat.cpp's new
// per-attack decrement components need the SAME roller/probability
// formula, and the difficulty-2 arm combat.md now grounds needs the SAME
// leader-u7/stat10/stat11 inputs regardless of caller) and return the NEW
// stat value (mode kAdd, no ceiling here -- the leader/strength cap
// FUN_00466640 is a separate post-processing step, applied by each caller
// after BOTH fields have rolled -- see `applyRestDigInCap` below).
// `currentValue` unchanged when the terrain doesn't resolve or the amount is
// 0 -- never an invented recovery.
int statFieldRecovery(const BattleUnit& unit, const SpreadTable& unitTypes, const ScenarioMap& map,
                      const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx,
                      int TerrFxRow::*field, int currentValue, int p, int timeOfDayBonus, Rng& rng) {
    const TerrainEffectSum sum =
        terrainEffectSum(unit, unitTypes, map, tileInfo, terrFx, transFx, unit.hexId, field);
    if (!sum.resolved) return currentValue;
    int n = std::abs(sum.total);
    if (n <= 0) return currentValue;
    n += timeOfDayBonus;
    return rollStatDamage(currentValue, n, p, StatDamageMode::kAdd, rng);
}

// The leader/strength cap (`FUN_00466640`, orders.md's own TODO -- NOW
// PORTED, Stage 9 Task 10 pin). Raw disassembly (466640-46671d, objdump):
// called UNCONDITIONALLY at the end of EACH of the four real callers that
// apply a rest/dig-in-family binomial recovery to stat7/stat8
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
// file's own origMen<=0 guard precedent elsewhere. `leaderU7For` can
// legitimately return 0 here for a unit under a MINTED replacement leader
// (`combat.cpp`'s own `selectAndReplaceLeader` Tier C citation has the
// disclosure, GH #27) -- a load-time-leaderless unit is NOT the
// reachable case (combat.h's own no-leader-fallback citation).
void applyRestDigInCap(BattleState& state, int unitIdx) {
    BattleUnit& unit = state.units[size_t(unitIdx)];
    if (unit.men <= 0) return;
    constexpr double kFormulaSeverityCap = 0.5;  // g_FormulaSeverityCap, 004ea268 (raw-PE, shared global)
    constexpr double kCapScale = 1.4;            // _DAT_004ea300, raw-PE-verified this pass
    const double strengthFactor =
        ((double(unit.origMen) - double(unit.men)) * kFormulaSeverityCap + double(unit.men)) / double(unit.men);
    const int cap =
        std::clamp(roundHalfAway(double(leaderU7For(state, unit)) * strengthFactor * kCapScale), 1, 99);
    if (unit.stat7 > cap) unit.stat7 = cap;
    if (unit.stat8 > cap) unit.stat8 = cap;
}

// The shared rest/dig-in stat buff (ui_ApplyRestEffects 004bb760 /
// ui_ApplyDigInEffects 004bc690, discriminant rest=0/dig-in=1, orders.md §9's
// now-RESOLVED "Per-unit dig-in/rest stat effects" dead-end): both apply the
// SAME binomial per-point recovery to stat7 (roster +0x74, .UDT col 7 via
// FUN_004669a0) and stat8 (+0x78, col 8 via FUN_00466a80), then apply the
// leader/strength cap (FUN_00466640, `applyRestDigInCap` above) and
// RECOMPUTE stat9 (+0x7c, col 9) -- rest and dig-in differ ONLY in which
// TERRFX column feeds each (terrfx.h's O-Rest/H-Rest vs O-digin/H-digin
// citation) and in dig-in also setting dugIn (the caller's job). stat9 is
// NOT binomial: it is fully recomputed by `FUN_00467860`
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
                            const SpreadTable& weapons, const RestDigInStatParams& params, Rng& rng) {
    BattleUnit& unit = state.units[size_t(unitIdx)];
    // Stage 8 W3: the difficulty-2 arm is now a real formula (combat.h's own
    // statDamageSuccessProbability citation), superseding the prior
    // "DEFERRED, falls back to 65" reading. Rest/DigIn has no live combat
    // opponent, so `rearAttackEligible` is always false here -- the
    // formula's own rearAttackBonus term is a mode==kAdd-only path in
    // principle, but this port passes the honest false rather than relying
    // on that internal gate alone.
    const int p = statDamageSuccessProbability(params.difficulty, StatDamageMode::kAdd,
                                               /*rearAttackEligible=*/false, unit.stat10, unit.stat11,
                                               leaderU7For(state, unit));
    int TerrFxRow::*col7 = digIn ? &TerrFxRow::digInRecover7 : &TerrFxRow::restRecover7;
    int TerrFxRow::*col8 = digIn ? &TerrFxRow::digInRecover8 : &TerrFxRow::restRecover8;

    // This port rolls stat7 (+0x74) then stat8 (+0x78), then the +0x7c
    // recompute. The original's applier order is the REVERSE (FUN_00466a80/
    // stat8 first, then FUN_004669a0/stat7), but each field is an independent
    // per-point binomial off its own RNG draws, so the field order is
    // immaterial. terrainEffectSum reads terrain (hex/class/formation), never
    // the stats, so buffing stat7 between the two rolls is safe.
    unit.stat7 = statFieldRecovery(unit, unitTypes, map, tileInfo, terrFx, transFx, col7, unit.stat7, p,
                                   params.timeOfDayBonus, rng);
    unit.stat8 = statFieldRecovery(unit, unitTypes, map, tileInfo, terrFx, transFx, col8, unit.stat8, p,
                                   params.timeOfDayBonus, rng);

    applyRestDigInCap(state, unitIdx);

    refreshUnitMorale(state, unitIdx, unitTypes, weapons, terrFx, transFx, tileInfo, map);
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
        out.reason = "Sir, there is no chance of attacking that enemy at this range.";
        return out;
    }
    out.cost = cost.total;
    out.resultMp = mpAfterDebit(mp, cost.total);
    out.resultFormation = formation == 0 ? 1 : 0;
    return out;
}

OrderResult prepareAttackFormation(BattleState& state, int attackerIdx, const SpreadTable& unitTypes,
                                   const SpreadTable& weapons, const ScenarioMap& map,
                                   const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                   const TransFxTable& transFx, Rng* rng, int difficulty, int timeOfDayBonus) {
    if (attackerIdx < 0 || size_t(attackerIdx) >= state.units.size()) return {true, ""};
    const BattleUnit& atk = state.units[size_t(attackerIdx)];

    const AttackFormationPreview preview = computeAttackFormationPreview(
        atk.hexId, atk.formation, atk.mp, atk.unitTypeIdx, atk.weaponIdx, unitTypes, weapons, map, tileInfo,
        terrFx, transFx);
    if (!preview.needsReform) return {true, ""};
    if (!preview.ok) return {false, preview.reason};

    // Guaranteed affordable (the preview above just confirmed it) -- charge
    // the "Form" MP cost and flip to formation 1 via the SAME Task 8.5
    // machinery applyFormationToggle already provides. undo == nullptr: an
    // attack is non-undoable, so this doesn't stack its own undo entry
    // (resolveAttack clears the stack regardless). `rng`/`difficulty`/
    // `timeOfDayBonus` forwarded (Stage 8 W3) for the SAME formation-fatigue
    // decrement applyFormationToggle's own citation describes.
    return applyFormationToggle(state, attackerIdx, unitTypes, map, tileInfo, terrFx, transFx, nullptr, rng,
                                difficulty, timeOfDayBonus);
}

// Wave 6 Task C: the pure cost half of applyFormationToggle, keyed off
// HYPOTHETICAL fields rather than a live BattleUnit -- see orders.h's own
// citation. Builds a scratch unit carrying only what terrainEffectSum's own
// class/formation resolution needs (unitTypeIdx -> class, formation); the
// "Form" column is read at `hexId` (the SAME hex the scratch unit's own
// `hexId` field carries -- terrainEffectSum's `hexId` parameter and the
// passed-in unit's own field always agree here, unlike checkAttackMpCost's
// own target-hex read).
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

OrderResult applyFormationToggle(BattleState& state, int unitIdx, const SpreadTable& unitTypes,
                                 const ScenarioMap& map, const TileInfoTable& tileInfo,
                                 const TerrFxTable& terrFx, const TransFxTable& transFx, UndoStack* undo,
                                 Rng* rng, int difficulty, int timeOfDayBonus) {
    if (unitIdx < 0 || size_t(unitIdx) >= state.units.size()) return {false, ""};
    BattleUnit& unit = state.units[size_t(unitIdx)];

    // Capability gate: UNITTYPE.TXT's own "Form Change" column (spread.md's
    // record +0x4c, orders.md §3b's citation) must be nonzero.
    if (!unitCanChangeFormation(unit, unitTypes)) return {false, "This unit cannot change formation"};

    const FormationToggleCost cost = computeFormationToggleCost(unit.hexId, unit.formation, unit.unitTypeIdx,
                                                                 unitTypes, map, tileInfo, terrFx, transFx);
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

    UndoEntry entry;
    entry.unitIdx = unitIdx;
    entry.before = unit;  // snapshot BEFORE any mutation -- restores formation, mp, AND dugIn on undo

    unit.formation = unit.formation == 0 ? 1 : 0;
    unit.mp = mpAfterDebit(unit.mp, cost.total); // 0045dc00 also collapses remainder 1 to 0
    // A formation change clears dug-in (Stage 6 playtest pass 5 item 4):
    // state_ApplyFormationChange (0045dc00:90) writes `dugInFlags = 0` on the
    // reforming unit -- re-forming breaks entrenchment. Captured in `entry.before`
    // above, so an undo of the toggle restores dug-in along with the formation.
    // (The attack-time reform routes through here too, but those non-arty classes
    // already clear dugIn in resolveAttack's own entry clear -- consistent.)
    unit.dugIn = false;

    // Stage 8 W3: state_ApplyFormationChange's own severityClass-2 stat
    // fatigue (combat.h's own TerrainDamageClass::kFormFatigue citation) --
    // `rng == nullptr` (every pre-existing call site) skips this, a
    // disclosed no-fatigue reading rather than a silent behavior change for
    // callers not yet updated to supply one. `entry.before` above already
    // snapshotted stat7/8 pre-fatigue, so undo restores them correctly.
    if (rng) {
        applyTerrainStatDamage(state, unitIdx, TerrainDamageClass::kFormFatigue, unitTypes, map, tileInfo, terrFx,
                               transFx, difficulty, timeOfDayBonus, *rng);
    }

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
    constexpr std::array<SupplyTier, 5> kTiers = {SupplyTier::kOver, SupplyTier::kFull, SupplyTier::kHalf,
                                                  SupplyTier::kQrtr, SupplyTier::kNo};
    for (size_t i = 0; i < kTiers.size(); ++i) {
        const SupplyTier tier = kTiers[i];
        // SupplyTierOption's own citation: Over previews as unavailable
        // (not silently substituted with Full's numbers) when not yet at
        // capacity, a UI-clarity choice distinct from the APPLY-time
        // auto-downgrade resolveTier itself performs for the other rungs.
        if (tier == SupplyTier::kOver && unit.supply < weapon.fullSupply) {
            options[i] = {tier, unit.supply, 0, false};
            continue;
        }
        const ResolvedTier rt = resolveTier(tier, unit.supply, weapon.fullSupply, neighbors);
        const int cost = resupplyCostFor(weapon, rt.deficit, effectiveStrength(unit));
        options[i] = {tier, rt.newSupply, cost, true};
    }
    return options;
}

OrderResult applyDigIn(BattleState& state, int unitIdx, const SpreadTable& unitTypes, const ScenarioMap& map,
                       const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx,
                       const SpreadTable& weapons, Rng& rng, RestDigInStatParams stat, UndoStack* undo) {
    if (unitIdx < 0 || size_t(unitIdx) >= state.units.size()) return {false, ""};
    BattleUnit& unit = state.units[size_t(unitIdx)];

    // ALL-ROWS BOOLEAN, not a sum [RE 00414c40: the default record is
    // all-zero at raw PE file offset 0xebf10, then `_DAT_00501fd8` (Dig In?)
    // is set to 1 by the builder; RE 004149e0: each folded row zeroes it
    // when that row's own Dig In? value is 0, never adds -- movement.h's
    // own `TerrainEffectSum::allRowsNonZero` citation]. The `.TMD` overlay
    // (Stage 10 Task 4) never touches Dig In? -- `terrainEffectSum`'s own
    // citation, FUN_00414bc0 writes no such record offset.
    const TerrainEffectSum gate =
        terrainEffectSum(unit, unitTypes, map, tileInfo, terrFx, transFx, unit.hexId, &TerrFxRow::digIn);
    if (!terrainAllRowsNonZero(gate)) return {false, "Cannot dig in here"};

    // Automatic Full-tier resupply attempt -- orders.h's own citation: not
    // decompiled-confirmed at ui_ApplyDigInEffects's own call site (an
    // unread interior), this port's documented assumption for "dig-in AND
    // resupply" with no visible tier choice. Opportunistic: an unaffordable
    // pool does NOT block the dig-in itself (entrenchment is the primary
    // effect), it just yields no supply this time.
    const WeaponSupplyInfo weapon = weaponSupplyInfo(unit, weapons);
    applyResupplyToUnit(state, unitIdx, weapon, map, SupplyTier::kFull);

    // Stat buff (Task 15): dig-in reads the O-digin/H-digin recovery columns.
    applyRestDigInStatBuff(state, unitIdx, /*digIn=*/true, unitTypes, map, tileInfo, terrFx, transFx,
                           weapons, stat, rng);

    unit.dugIn = true;
    unit.mp = 0;

    if (undo) undo->clear();
    return {true, ""};
}

OrderResult applyRest(BattleState& state, int unitIdx, const SpreadTable& unitTypes, const ScenarioMap& map,
                      const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx,
                      const SpreadTable& weapons, SupplyTier chosenTier, Rng& rng, RestDigInStatParams stat,
                      UndoStack* undo) {
    if (unitIdx < 0 || size_t(unitIdx) >= state.units.size()) return {false, ""};
    BattleUnit& unit = state.units[size_t(unitIdx)];

    // Same ALL-ROWS BOOLEAN gate as applyDigIn's own citation above, for
    // Rest (`_DAT_00501fdc` set to 1 in 00414c40; zeroed by 004149e0's Rest
    // row test) instead of Dig In?.
    const TerrainEffectSum gate =
        terrainEffectSum(unit, unitTypes, map, tileInfo, terrFx, transFx, unit.hexId, &TerrFxRow::rest);
    if (!terrainAllRowsNonZero(gate)) return {false, "Cannot rest here"};

    const WeaponSupplyInfo weapon = weaponSupplyInfo(unit, weapons);
    const ApplyResupplyResult resupply = applyResupplyToUnit(state, unitIdx, weapon, map, chosenTier);
    // orders.h's own citation: rest is entirely ABOUT the chosen tier, so an
    // unaffordable pool refuses the WHOLE order (no MP spent, no state
    // change, no stat buff) rather than a silent no-op resupply the way
    // dig-in degrades.
    if (!resupply.applied) return {false, "Insufficient supply"};

    // Stat buff (Task 15): rest reads the O-Rest/H-Rest recovery columns.
    applyRestDigInStatBuff(state, unitIdx, /*digIn=*/false, unitTypes, map, tileInfo, terrFx, transFx,
                           weapons, stat, rng);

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
        if (unit.side != side || unit.movedThisHalf) continue;
        const WeaponSupplyInfo weapon = weaponSupplyInfo(unit, weapons);
        if (unit.supply >= weapon.fullSupply) anyAtCapacity = true;
        const auto ladder = resupplyLadder(state, unit, map, weapon);
        for (size_t i = 0; i < totals.size(); ++i) totals[i].cost += ladder[i].cost;
    }
    totals[0].available = anyAtCapacity;
    return totals;
}

IdleAutoRestResult sweepIdleUnitsForAutoRest(BattleState& state, int side, const SpreadTable& unitTypes,
                                             const SpreadTable& weapons, const ScenarioMap& map,
                                             const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                             const TransFxTable& transFx, SupplyTier tier, Rng& rng, int difficulty,
                                             int timeOfDayBonus) {
    IdleAutoRestResult result;
    // The SAME "MP" column turn.cpp's own resetUnitsForNewTurn reads -- why
    // this is the real discriminator, not BattleUnit::movedThisHalf (a
    // coarser, separately-approximated flag the pre-existing
    // endTurnBulkResupply pass uses). Reads via the shared `unitFullMp`
    // helper (battle_state.h/.cpp, Stage 10 Task 11 quality fold), not a
    // third hand-rolled `findColumn`/`cellIntAt` pair.
    for (size_t i = 0; i < state.units.size(); ++i) {
        BattleUnit& unit = state.units[i];
        if (unit.side != side) continue;
        if (unit.outcomeCode != 0) continue;              // active only
        if (unit.arrivalTurn != 0) continue;               // already on-board
        if (unit.mp != unitFullMp(unit, unitTypes)) continue;  // untouched this half

        const OrderResult r = applyRest(state, int(i), unitTypes, map, tileInfo, terrFx, transFx, weapons, tier, rng,
                                        RestDigInStatParams{difficulty, timeOfDayBonus}, nullptr);
        if (r.ok) ++result.unitsRested;
        // An unaffordable/illegal-terrain unit is SKIPPED (applyRest's own
        // refusal leaves it untouched), not an abort of the whole sweep --
        // same "later units may still qualify" posture as endTurnBulkResupply.
    }
    return result;
}

RoutedRallyResult sweepRoutedUnitsForRally(BattleState& state, int side, const SpreadTable& unitTypes,
                                           const SpreadTable& weapons, const ScenarioMap& map,
                                           const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                           const TransFxTable& transFx, Rng& rng, int difficulty,
                                           int timeOfDayBonus) {
    RoutedRallyResult result;
    // combat_DrlRollStatDamage mode=1 (restore), difficulty/leader-formula
    // shared with the rest of this file's own reader (combat.h's own
    // citation) -- rearAttackEligible=false, the SAME honest reading
    // applyRestDigInStatBuff already uses for a non-combat context.
    for (size_t i = 0; i < state.units.size(); ++i) {
        // Stage 10 Task 11 fold: the raw `outcomeCode == 2` compare replaced
        // by the shared `isRouted` predicate (battle_state.h, Task 9) --
        // same value, one named spelling instead of a re-typed magic number.
        if (state.units[i].side != side || !isRouted(state.units[i])) continue;
        const int unitIdx = int(i);

        // Settle bonus (combat_DrlApplyRestSettlingHealthRecover/OrgRecover,
        // 00466e40/00466ff0): the SAME O-Rest/H-Rest columns/shared roller
        // applyRest's own stat buff uses, reused via statFieldRecovery
        // directly (no supply-pool/legality-gate/mp-zero side effects --
        // this is a DIFFERENT, smaller mechanism than applyRest, orders.h's
        // own citation). 00466e40/00466ff0 are BOTH real `FUN_00466640`
        // callers too (callgraph-confirmed, Stage 9 Task 10) -- the leader/
        // strength cap applies here exactly as it does in
        // `applyRestDigInStatBuff`.
        {
            BattleUnit& unit = state.units[i];
            const int p = statDamageSuccessProbability(difficulty, StatDamageMode::kAdd,
                                                       /*rearAttackEligible=*/false, unit.stat10, unit.stat11,
                                                       leaderU7For(state, unit));
            unit.stat7 = statFieldRecovery(unit, unitTypes, map, tileInfo, terrFx, transFx, &TerrFxRow::restRecover7,
                                          unit.stat7, p, timeOfDayBonus, rng);
            unit.stat8 = statFieldRecovery(unit, unitTypes, map, tileInfo, terrFx, transFx, &TerrFxRow::restRecover8,
                                          unit.stat8, p, timeOfDayBonus, rng);
            applyRestDigInCap(state, unitIdx);
        }

        // roll=0 -- combat_DrlAttemptRally's own automatic single-roll branch
        // pushes a literal 0 for calcAttackNumber's rallyRollBonus (combat.h's
        // own attemptRally citation has the raw-byte push-sequence recovery),
        // NOT the manual loop's 1..5 -- an automatic per-half-start attempt
        // gets no roll-count bonus.
        if (attemptRally(state, unitIdx, unitTypes, weapons, terrFx, transFx, tileInfo, map, /*roll=*/0)) {
            // GH #20's own reset semantics -- the FIRST of two writers of
            // outcomeCode==0 (commitManualRally's own 'Y' path below is the
            // second, Stage 10 Task 11).
            state.units[i].outcomeCode = 0;
            // MP-zero VERIFIED NOT to apply here, one-line disclosure (Task
            // 11's own investigation): the real `input_ApplyRallyCommand`
            // ('Y') handler this automatic success also routes through
            // (orders.md's own "auto/single-roll 'Y'" payload[1] row)
            // unconditionally zeroes `movePoints` too -- but THIS caller
            // (battle_screen.cpp's finishEndTurn) runs `TurnController::
            // endHalf()` (which already replenishes this same side's `mp` to
            // full via `resetUnitsForNewTurn`) BEFORE this sweep, not after,
            // so a freshly-reset `mp` is not "moot" here -- it is left
            // un-zeroed, a pre-existing divergence from the original this
            // task's own brief asked to be surfaced, not silently fixed
            // (out of Task 11's own scope: `applyManualRally`, not this
            // already-shipped automatic sweep).
            ++result.rallied;
        } else {
            // Forced retreat/surrender -- 00497f60's own real target
            // (combat_DrlExecuteRetreatOrSurrender) is a still-unported
            // sibling of the already-ported combat_DrlResolveRetreatOrDestroy;
            // reusing the latter here is the disclosed, bounded
            // approximation orders.h's own citation names. `awayFromHex` is
            // the unit's own hex (no live opponent to derive a real
            // direction from at half-start -- an honest no-bias reading).
            const RetreatResolution retreat = resolveRetreatOrDestroy(
                state, unitIdx, state.units[i].hexId, MoraleOutcome::kRout, unitTypes, map, tileInfo, terrFx, transFx);
            ++result.forcedRetreat;
            if (retreat.destroyed) ++result.destroyed;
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
    plan.rollsUsed = attempt.rollsUsed;
    return plan;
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
        // 'Y' -- the SECOND writer of outcomeCode==0 (battle_state.h's own
        // citation). The roster +0xe4 retreat-scratch flag 'Y' also zeroes is
        // NOT modeled here (orders.md's own "not a state the port needs to
        // model" verdict).
        unit.outcomeCode = 0;
    }
    // Rally never takes the undo-snapshot path (param_4 constant 1 at all 3
    // builder call sites) -- grouped with Attack/Dig-in/Rest as an undo
    // barrier order (orders.md §4's extended directive).
    if (undo) undo->clear();
    return {true, ""};
}

// ---- Charge ----

ChargePlan planCharge(const BattleState& state, int unitIdx, int targetHexId, int fromHexId,
                      const SpreadTable& unitTypes, const SpreadTable& weapons, const TerrFxTable& terrFx,
                      const TransFxTable& transFx, const TileInfoTable& tileInfo, const ScenarioMap& map) {
    ChargePlan plan;
    const BattleUnit& unit = state.units[size_t(unitIdx)];

    // Step 1: threshold (00464a70's own class/formation-keyed raw doubles).
    const double threshold = (unitClassOf(unit, unitTypes) == 5 && unit.formation == 0) ? 1.2 : 1.4;

    // Step 3 (checked FIRST among the comparisons -- orders.h's own citation:
    // the raw disasm computes 'an' textually before 'ready', but branches on
    // 'ready' first). Pure hex-based -- no live opponent unit needed, so
    // this runs regardless of target-hex occupancy.
    const double readiness = chargeReadiness(state, unitIdx, targetHexId, fromHexId, unitTypes, map);
    if (readiness < threshold - 0.3) {
        plan.refusal = ChargeRefusal::kLosingHeart;
        return plan;
    }

    // Steps 4-6: the three "no charge needed" free-charge short-circuits.
    // An empty target hex is folded in here (no opponent to fight) rather
    // than computing 'an' first -- troopsInHex==0 would force the SAME
    // free-charge outcome regardless of 'an', and this port's
    // calcAttackNumber needs a live opponent UNIT for its own terrain/
    // elevation reads, which an empty hex doesn't have -- an honest
    // simplification (orders.h's own citation), not a behavior change.
    const std::vector<int>& occupants = state.unitsAt(targetHexId);
    bool freeCharge = occupants.empty();
    if (!freeCharge) {
        const int opponentIdx = occupants[0];
        const double an = calcAttackNumber(state, unitIdx, opponentIdx, unitTypes, weapons, terrFx, transFx,
                                           tileInfo, map, /*indirectFire=*/false, /*rallyRollBonus=*/0, fromHexId);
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
        const int opponentIdx = occupants[0];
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

    // Step 9' (combat_DrlCanWeAttack, 00491260:83, evaluated AFTER the gate
    // above resolved to kNone): the two-supply rule applies to BOTH the
    // free-charge and confirm paths alike -- overrides whatever the gate
    // above produced. `kChargeSupplyMinimum` (combat.h, Stage 11 T4 quality
    // round DRY fold) is the SAME constant `resolveAttack`'s own copy of
    // this gate compares against -- a shared constant, not a shared
    // predicate (the two gates have different shapes: this one applies
    // unconditionally, `resolveAttack`'s own copy is additionally keyed on
    // the attacker's weapon Range<=1).
    if (unit.supply < kChargeSupplyMinimum) {
        plan.refusal = ChargeRefusal::kNotEnoughSupply;
        plan.needsConfirm = false;
    }
    return plan;
}

}  // namespace cwg2
