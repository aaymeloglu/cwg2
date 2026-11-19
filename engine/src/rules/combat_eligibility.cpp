#include "rules/combat_eligibility.h"

#include <vector>

#include "rules/combat.h"  // weaponIntCol, weaponIsIndirect, unitClassOf, withinWeaponReach, calcAttackNumberAtHex
#include "rules/los.h"     // attackRangeMark -- Line of Fire code 0xc
#include "rules/orders.h"  // unitCanChangeFormation, computeAttackFormationPreview

namespace cwg2 {

namespace {

// Wave 6 Task C fold (Wave 6 combined quality-pass fold-now item): the
// whole-set gates (attacker index/side/already-fired/supply, target-hex
// occupancy/side) plus the unlimber gate -- the ~15 lines canAttackHex and
// attackEligibilityFrom used to carry as two byte-identical textual copies,
// now the ONE shared body both call. `result.ok == false` on the first
// failing gate, in this order: attacker index -> side -> fired -> supply ->
// target occupied -> target is an enemy -> unlimber. `range` is the
// attacker's own resolved WEAPON.TXT "Range" column, valid whether or not
// `result.ok` (a caller that returns early on `!ok` never reads it; the
// reach test past this helper, DIFFERENT between the two callers --
// attacker.hexId for canAttackHex, a hypothetical fromHexId for
// attackEligibilityFrom -- is why the fold stops here rather than absorbing
// withinWeaponReach too).
//
// combat_DrlCanWeAttack's/FUN_00490430's own adjacency/range probes are real
// reachability walks/distance gates (withinWeaponReach's own citation, Stage
// 7 Task 9 Wave 2 fix) -- this port substitutes a hex-distance bound keyed
// off the attacker's own WEAPON.TXT "Range" column (the SAME named column
// the dispatch-key/severity/firepower-total functions all read): Range<=1
// requires exact adjacency, Range>1 requires hex-distance <= Range. The
// reach test itself is withinWeaponReach (extracted Stage 6 playtest pass 4
// so the move-and-attack shading overlay reuses it from hypothetical hexes)
// -- left to each caller, past this helper's own `range` result.
//
// Unlimber gate (Wave 5 Task U) [RE FUN_00490430:50-54, own raw-disasm-
// verified this pass -- the ranged-attack branch of
// input_HandleAttackClick, asserted `Range>=2` at entry (line 36-38, `if
// (iVar2 < 2) AssertFail(...)`)]: BEFORE the range/reach check, reject with
// `if (unit.formation==0 && unitType["Form Change"]!=0)`
// (`unk_0x9c+0x14`==formation, roster +0xb0; `unitType[+0x4c]`=="Form
// Change", the SAME column `unitCanChangeFormation`/orders.cpp already reads
// for the melee auto-reform mechanic) -> reject code `0xa`. A limbered
// (formation 0) gun with a real limber/deploy toggle can't fire at range
// until deployed; `unitCanChangeFormation` returning false for Heavy
// Artillery (class 9, UNITTYPE.TXT "Form Change"=0, corpus-verified -- it
// has no limber/deploy toggle at all) is the EXEMPTION, data-driven, not a
// hand-rolled class check. `beepOnly=true`: this rejection's own
// presentation citation (OrderResult::beepOnly) has the modal-vs-beep trail.
struct AttackGatesResult {
    OrderResult result;
    int range = 0;
};

// `allowEmptyTarget` (Stage 14 #10): an indirect weapon may aim at an EMPTY hex
// (indirectTargetEligibility, 00490430:75-91); a friendly-occupied hex is still refused.
AttackGatesResult attackGates(const BattleState& state, int attackerIdx, int targetHexId,
                              const SpreadTable& unitTypes, const SpreadTable& weapons,
                              bool allowEmptyTarget = false) {
    if (!attackerIndexValid(state, attackerIdx)) return {{false, ""}, 0};
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    if (attacker.side != state.currentSide) return {{false, ""}, 0};
    if (attacker.fired) return {{false, "This unit has already fired"}, 0};
    if (attacker.supply <= 0) return {{false, "Out of supply"}, 0};

    const std::vector<int>& occupants = state.unitsAt(targetHexId);
    if (occupants.empty()) {
        if (!allowEmptyTarget) return {{false, ""}, 0};
    } else if (state.units[size_t(occupants[0])].side == attacker.side) {
        return {{false, ""}, 0};
    }

    const int range = weaponIntCol(attacker, weapons, "Range", 0);

    if (range > 1 && attacker.formation == 0 && unitCanChangeFormation(attacker, unitTypes))
        return {{false, "This unit must be deployed before it can fire.", /*beepOnly=*/true}, range};

    return {{true, ""}, range};
}

}  // namespace

OrderResult canAttackHex(const BattleState& state, int attackerIdx, int targetHexId,
                         const SpreadTable& unitTypes, const SpreadTable& weapons, const ScenarioMap& map) {
    (void)map;
    const AttackGatesResult gates = attackGates(state, attackerIdx, targetHexId, unitTypes, weapons);
    if (!gates.result.ok) return gates.result;

    // gates.result.ok guarantees attackerIdx is valid (attackGates' own
    // first check) -- safe to index directly.
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    if (!withinWeaponReach(attacker.hexId, targetHexId, gates.range))
        return {false, "Sir, there is no chance of attacking that enemy at this range."};
    return {true, ""};
}

// Wave 6 Task C: the pure half of checkAttackMpCost, keyed off HYPOTHETICAL
// fields rather than a live BattleUnit -- see combat_eligibility.h's own citation. Builds
// a scratch unit carrying only what terrainEffectSum's own class/formation
// resolution needs; the "Attack" column is read at `targetHexId` (NOT the
// scratch unit's own hexId field, which stays default -- checkAttackMpCost's
// own citation on why the terrain read targets the DEFENDER's hex).
AttackMpPreview computeAttackMpCostPreview(int targetHexId, int formation, int mpRemaining, int unitTypeIdx,
                                           const SpreadTable& unitTypes, const ScenarioMap& map,
                                           const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                           const TransFxTable& transFx, int weaponRange) {
    BattleUnit scratch;
    scratch.formation = formation;
    scratch.unitTypeIdx = unitTypeIdx;
    const TerrainEffectSum cost = terrainEffectSum(scratch, unitTypes, map, tileInfo, terrFx, transFx, targetHexId,
                                                   &TerrFxRow::attack, TerrainModContext{weaponRange});
    // combat_eligibility.h's own citation: unresolved terrain ALLOWS here (unlike this
    // codebase's other terrainEffectSum-gated cost checks), so a synthetic
    // fixture missing the attacker's class row never soft-locks an attack.
    if (!cost.resolved) return {true, ""};
    if (cost.total > mpRemaining)
        return {false, "Sir, there is no chance of attacking that enemy at this range.", true, cost.total};
    return {true, "", true, cost.total};
}

OrderResult checkAttackMpCost(const BattleState& state, int attackerIdx, int targetHexId,
                              const SpreadTable& unitTypes, const SpreadTable& weapons,
                              const ScenarioMap& map, const TileInfoTable& tileInfo,
                              const TerrFxTable& terrFx, const TransFxTable& transFx) {
    if (!attackerIndexValid(state, attackerIdx)) return {false, ""};
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    const int weaponRange = weaponIntCol(attacker, weapons, "Range", 0);
    const AttackMpPreview preview = computeAttackMpCostPreview(targetHexId, attacker.formation, attacker.mp,
                                                                attacker.unitTypeIdx, unitTypes, map, tileInfo,
                                                                terrFx, transFx, weaponRange);
    return {preview.ok, preview.reason};
}

// Wave 6 Task C: the composed attack-eligibility predicate -- combat_eligibility.h's own
// citation has the full rationale (the owner-screenshot bug this closes, and
// the exact three-gate composition order it mirrors from resolveAttack's own
// preamble (combat.cpp)). Shares canAttackHex's own whole-set gates and unlimber
// check via attackGates above (Wave 6 combined quality-pass fold-now item --
// no longer a second textual copy): canAttackHex reads the attacker's LIVE
// hexId for its own reach test, but this predicate must probe a
// HYPOTHETICAL `fromHexId` instead, so the reach test itself (and
// everything after it) stays local to each caller; only the gates that
// don't depend on which hex is being probed are shared.
OrderResult attackEligibilityFrom(const BattleState& state, int attackerIdx, int fromHexId, int mpRemainingAtFrom,
                                  int targetHexId, const SpreadTable& unitTypes, const SpreadTable& weapons,
                                  const ScenarioMap& map, const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                  const TransFxTable& transFx, const AttackEligibilityOptions& opts) {
    const AttackGatesResult gates = attackGates(state, attackerIdx, targetHexId, unitTypes, weapons);
    if (!gates.result.ok) return gates.result;

    // gates.result.ok guarantees attackerIdx is valid (attackGates' own
    // first check) -- safe to index directly.
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];

    if (!withinWeaponReach(fromHexId, targetHexId, gates.range))
        return {false, "Sir, there is no chance of attacking that enemy at this range."};

    // Reform preview (orders.h): formation-0, non-cavalry, Range<=1, can-
    // reform attackers only -- computeAttackFormationPreview's own exemption
    // ladder decides. `needsReform==false` means exempt/already-settled (cost
    // 0, formation unchanged) -- no rejection possible from this step.
    const AttackFormationPreview formPreview = computeAttackFormationPreview(
        fromHexId, attacker.formation, mpRemainingAtFrom, attacker.unitTypeIdx, attacker.weaponIdx, unitTypes,
        weapons, map, tileInfo, terrFx, transFx);
    if (formPreview.needsReform && !formPreview.ok) return {false, formPreview.reason};

    // Attack-MP preview: the reformer's POST-reform formation and POST-reform
    // MP feed this read, including the formation owner's MP1 collapse.
    // resolveAttack validates this complete preview before committing reform.
    // Stage 10 Task 4: same live weapon-Range read checkAttackMpCost's own
    // wrapper uses -- this preview must match its real-eligibility twin
    // exactly for the `.TMD` overlay's Attack-column term.
    const AttackMpPreview mpPreview = computeAttackMpCostPreview(
        targetHexId, formPreview.resultFormation, formPreview.resultMp, attacker.unitTypeIdx,
        unitTypes, map, tileInfo, terrFx, transFx, weaponIntCol(attacker, weapons, "Range", 0));
    if (!mpPreview.ok) return {false, mpPreview.reason};

    // 00490430:69-72: code 0xc only after 0xd/10/1/0xb/3 and 00464e50; the
    // ranged path only (Range > 1). An indirect weapon's no-LOS hex is mark 2
    // and never blocked (00490430:75-89 clears 0xc for it). No message
    // (00490330 default: No_sir only).
    if (opts.lineOfFire && gates.range > 1 &&
        attackRangeMark(fromHexId, targetHexId, gates.range, weaponIsIndirect(attacker, weapons), true, map,
                        transFx) == AttackRangeMark::kNone)
        return {false, "", /*beepOnly=*/true};

    return {true, ""};
}

OrderResult indirectTargetEligibility(const BattleState& state, int attackerIdx, int aimedHexId,
                                      const SpreadTable& unitTypes, const SpreadTable& weapons,
                                      const ScenarioMap& map, const TileInfoTable& tileInfo,
                                      const TerrFxTable& terrFx, const TransFxTable& transFx) {
    if (!attackerIndexValid(state, attackerIdx) || !hexAt(map, aimedHexId)) return {false, ""};
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    if (!weaponIsIndirect(attacker, weapons)) return {false, ""};
    // An occupied aimed hex keeps the port's pre-existing ranged 0xb message (the original's
    // 00490330 beeps only) -- tracked for a T8 issue; only the empty-hex branch below beeps.
    if (!state.unitsAt(aimedHexId).empty())
        return attackEligibilityFrom(state, attackerIdx, attacker.hexId, attacker.mp, aimedHexId, unitTypes, weapons,
                                     map, tileInfo, terrFx, transFx, AttackEligibilityOptions{});
    const AttackGatesResult gates =
        attackGates(state, attackerIdx, aimedHexId, unitTypes, weapons, /*allowEmptyTarget=*/true);
    if (!gates.result.ok) return gates.result;
    if (!withinWeaponReach(attacker.hexId, aimedHexId, gates.range))
        return {false, "", /*beepOnly=*/true};  // 0xb -> 00490330 default: No_sir only, no message
    const AttackMpPreview mp = computeAttackMpCostPreview(aimedHexId, attacker.formation, attacker.mp,
                                                          attacker.unitTypeIdx, unitTypes, map, tileInfo, terrFx,
                                                          transFx, gates.range);
    if (!mp.ok) return {false, mp.reason};
    // 00490430:64-68 -> 00464e50 (P-10; owner ruling: indirect empty-hex targets only).
    // 00464e50: threshold 1.1 (0x3ff199999999999a) when Range > 1 or class 5 formation 0, else
    // 1.2; an empty hex has no troops, so failing the number is code 2.
    const bool lowerFloor = gates.range > 1 || (unitClassOf(attacker, unitTypes) == 5 && attacker.formation == 0);
    const double attackNumberFloor = lowerFloor ? 1.1 : 1.2;
    if (!(calcAttackNumberAtHex(state, attackerIdx, aimedHexId, unitTypes, weapons, terrFx, transFx, tileInfo, map) >
          attackNumberFloor))
        return {false, "This unit is so beat up, they wouldn't attack a chicken coop."};  // string 41
    return {true, ""};
}

}  // namespace cwg2
