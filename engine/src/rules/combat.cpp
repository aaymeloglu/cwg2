#include "rules/combat.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include "gamedata/roster.h"
#include "rules/fire_estimate.h"
#include "rules/orders.h"  // prepareAttackFormation -- attack-time auto-formation-change

namespace cwg2 {

namespace {

// Opposite-direction table for hexNeighbors' own fixed 6-slot layout, now
// INDEX-FAITHFUL to the original's own direction numbering (Stage 7 Task 9
// hex-parity reconciliation, spec-review fix round -- movement.cpp's own
// citation has the full byte trail). Own derivation, own verification: for
// EVERY direction `d` and BOTH column parities, walking `d` then walking
// `opposite[d]` (evaluated at the landing hex's OWN parity) returns to the
// origin -- confirmed programmatically, not asserted. The result is the
// clean, parity-INDEPENDENT rotation `(d+3)%6` -- notably simpler than the
// prior {1,0,5,4,3,2} (which wasn't a uniform rotation, itself a symptom of
// having been tuned against the WRONG hexNeighbors ordering rather than
// derived from the original's own table).
constexpr std::array<int, 6> kOppositeDir = {3, 4, 5, 0, 1, 2};

// hexId = col*100+row (movement.cpp's own established convention -- rules/
// has no shared decoder, `cwg2_rules` links `cwg2_gamedata` ONLY and can't
// reach battle/hex_geometry.h's HexGeometry).
int colOf(int hexId) { return hexId / 100; }
int rowOf(int hexId) { return hexId % 100; }

// Bounds guard shared by every function taking a raw `attackerIdx` into
// `state.units` (Wave 5 quality fold -- Task M's stackChoiceRequired made
// this the THIRD verbatim copy in this file, after canAttackHex's own
// pre-existing check and checkAttackMpCost's Wave 5 Task T addition;
// fold-at-third is the project convention). Behavior byte-identical to the
// three inline checks it replaces.
bool attackerIndexValid(const BattleState& state, int attackerIdx) {
    return attackerIdx >= 0 && size_t(attackerIdx) < state.units.size();
}

}  // namespace

// True hex (cube/axial) distance on the staggered col*100+row grid -- the
// SAME distance metric canAttackHex's own range check, the return-fire reach
// gate, retreat-hex ordering, and the AI planner/driver's own reach probes
// all share (this function's own long-standing DRY citation below, unchanged
// by this fix). Promoted to combat.h (Stage 7 Task 13): the AI planner's own
// countEnemiesWithinRange/bestAdjacentAttackHex helpers (rules/ai_planner.cpp,
// ai.md's ai_DrlCountEnemiesWithinRange/ai_DrlBestAdjacentAttackHex) need the
// identical distance metric, and the project's DRY directive rules out a
// second copy.
//
// REWRITTEN (Wave 5 Task D, investigator pin): the prior formula --
// `max(|dc|, |dr| + |dc|/2)`, `dc`/`dr` the raw absolute column/row deltas --
// is NOT a hex distance; it's a "diamond" (Chebyshev-ish) approximation that
// silently drops information at odd column-delta parities. The original
// (`FUN_00434080` -> `FUN_00434190` axial conversion -> `FUN_00434150` cube
// distance, raw-disasm verified, pure integer -- `FUN_00434190`'s own
// `y' = row + (mapWidth-col)/2` cancels `mapWidth` between the two endpoints,
// so a from-scratch, map-width-free axial conversion is the correct port,
// not a re-derivation of that literal formula) reads exactly 1 hex FARTHER
// than this port's old formula on ~33% of anti-diagonal deltas (never
// closer) -- e.g. from (63,36) to (56,40)/(70,40)/(66,42) (real board
// coordinates) the original reads distance 8, the old formula read 7,
// letting artillery (and every other Range>1 weapon, plus the return-fire
// reach gate, retreat-hex search, and AI reach probes) fire/reach 1 hex
// farther than the original on those bearings.
//
// The axial conversion below is derived from THIS port's own ALREADY-
// CORRECTED per-column parity convention -- hexNeighbors' own even/odd-
// column branch (movement.cpp:57-64) and HexGeometry::absY's identical
// stagger (hex_geometry.h:62, `kYHalf * (row*2 + ((col&1)^1))`, even columns
// pushed a half-row lower) -- rather than re-deriving `FUN_00434190`'s own
// mapWidth-keyed formula (which the pin above already notes is unnecessary:
// mapWidth cancels between the two endpoints of any distance, so a
// map-width-free axial conversion keyed on the SAME parity convention this
// port's own hexNeighbors already established is both simpler and
// verifiably equivalent). Setting axial `q = col`, `r = row - (col +
// (col&1))/2` maps EVERY one of hexNeighbors' 6 offset-grid steps, at BOTH
// column parities, to the SAME 6 axial unit vectors {(0,-1),(1,-1),(1,0),
// (0,1),(-1,1),(-1,0)} -- confirmed by direct substitution for all 12
// step/parity combinations (own derivation, not asserted), and cross-checked
// against combat.cpp's own `kOppositeDir` table above (each vector's index+3
// mod 6 is its negation, matching `kOppositeDir`'s own rotation). Cube
// distance is then the standard `max(|dq|, |dr|, |dq+dr|)` (the third term
// is `|-(dq+dr)|`, the cube coordinate `ds = -dq-dr`'s own magnitude).
// `combat_test.cpp`'s own "hexDistance(a,b)==1 iff b is a real hexNeighbors(a)
// member" property test is the permanent mutation guard this class of
// silent-approximation bug lacked.
int hexDistance(int fromHexId, int toHexId) {
    const auto axialR = [](int col, int row) { return row - (col + (col & 1)) / 2; };
    const int fromCol = colOf(fromHexId), toCol = colOf(toHexId);
    const int dq = toCol - fromCol;
    const int dr = axialR(toCol, rowOf(toHexId)) - axialR(fromCol, rowOf(fromHexId));
    return std::max({std::abs(dq), std::abs(dr), std::abs(dq + dr)});
}

// Promoted out of the anonymous namespace above (Stage 6 Task 11, combat.h's
// own citation): fire_estimate.cpp needs these same readings.
int unitClassOf(const BattleUnit& u, const SpreadTable& unitTypes) {
    const int classCol = findColumn(unitTypes, "class");
    return cellIntAt(unitTypes, u.unitTypeIdx, classCol, -1);
}

int weaponIntCol(const BattleUnit& u, const SpreadTable& weapons, const char* header, int fallback) {
    const int col = findColumn(weapons, header);
    return cellIntAt(weapons, u.weaponIdx, col, fallback);
}

// round-half-away-from-zero (combat.md: "matches std::lround").
int roundHalfAway(double x) { return int(std::lround(x)); }

int leaderU7For(const BattleState& state, const BattleUnit& unit) {
    // Stage 9 ledger 8+12 fold: was its own bounds-check copy; now a thin
    // wrapper so the check lives in exactly one place (leaderInfluenceValue's
    // body, below).
    return int(leaderInfluenceValue(state, unit, LeaderInfluenceSlot::kSeverityBias));
}

// combat.h's own citation has the full derivation. difficulty 2's own
// rearAttackBonus term is a `mode != kSubtract` (add/restore-direction-only)
// gate in the real bytes -- structurally 0 for every kSubtract caller
// (this task's own decrement package) regardless of `rearAttackEligible`.
int statDamageSuccessProbability(int difficulty, StatDamageMode mode, bool rearAttackEligible, int stat10,
                                 int stat11, int leaderU7) {
    switch (difficulty) {
        case 1:
            return 50;
        case 2: {
            const int rearAttackBonus = (mode != StatDamageMode::kSubtract && rearAttackEligible) ? 15 : 0;
            constexpr double kSeverityRatioBias = 2.0;   // g_FormulaSeverityRatioBias, 004ea1c0
            constexpr double kSeverityRatioScale = 0.25;  // g_FormulaSeverityRatioScale, 004ea238
            const double weighted = (double(leaderU7) * kSeverityRatioBias + stat10 + stat11) * kSeverityRatioScale;
            return rearAttackBonus - 20 + roundHalfAway(weighted);
        }
        default:
            return 65;  // difficulty 0 (Beginner, the owner's own confirmed setting)
    }
}

int rollStatDamage(int currentValue, int n, int p, StatDamageMode mode, Rng& rng) {
    int gain = 0;
    for (int i = 0; i < n; ++i)
        if (rng.roll(0, 99) < p) ++gain;
    if (mode == StatDamageMode::kSubtract) {
        const int result = currentValue - gain;
        return result < 1 ? 1 : result;  // floor-clamp 1, combat.md's own port-rule
    }
    return currentValue + gain;
}

namespace {
// Terrain-column selector for applyTerrainStatDamage's own severityClass
// (combat.h's own TerrainDamageClass citation).
int TerrFxRow::*terrainDamageColumn(TerrainDamageClass cls, bool healthField) {
    switch (cls) {
        case TerrainDamageClass::kFormFatigue:
            return healthField ? &TerrFxRow::formFatigue8 : &TerrFxRow::formFatigue7;
        case TerrainDamageClass::kAttack:
            return healthField ? &TerrFxRow::attackDamage8 : &TerrFxRow::attackDamage7;
        case TerrainDamageClass::kDefend:
        default:
            return healthField ? &TerrFxRow::defendDamage8 : &TerrFxRow::defendDamage7;
    }
}
}  // namespace

void applyTerrainStatDamage(BattleState& state, int unitIdx, TerrainDamageClass cls, const SpreadTable& unitTypes,
                            const ScenarioMap& map, const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                            const TransFxTable& transFx, int difficulty, int timeOfDayBonus, Rng& rng) {
    BattleUnit& unit = state.units[size_t(unitIdx)];
    const int p = statDamageSuccessProbability(difficulty, StatDamageMode::kSubtract, /*rearAttackEligible=*/false,
                                               unit.stat10, unit.stat11, leaderU7For(state, unit));
    // g_FormulaSeverityCap (0.5) scales the Defend/Attack raw magnitude
    // (combat.md's own citation); the Form-fatigue class reads its column
    // UNSCALED -- neither is documented with the *0.5 term.
    constexpr double kFormulaSeverityCap = 0.5;
    const bool scaled = cls != TerrainDamageClass::kFormFatigue;

    for (const bool healthField : {false, true}) {
        int TerrFxRow::*col = terrainDamageColumn(cls, healthField);
        const TerrainEffectSum sum = terrainEffectSum(unit, unitTypes, map, tileInfo, terrFx, transFx,
                                                      unit.hexId, col);
        if (!sum.resolved) continue;
        const int raw = scaled ? roundHalfAway(double(sum.total) * kFormulaSeverityCap) : sum.total;
        int n = std::abs(raw);
        if (n <= 0) continue;
        n += timeOfDayBonus;
        int& stat = healthField ? unit.stat8 : unit.stat7;
        stat = rollStatDamage(stat, n, p, StatDamageMode::kSubtract, rng);
    }
}

void applyHotLeadStatDamage(BattleState& state, int unitIdx, double casualtySeverityRatio, int difficulty,
                            int timeOfDayBonus, Rng& rng) {
    BattleUnit& unit = state.units[size_t(unitIdx)];
    const int p = statDamageSuccessProbability(difficulty, StatDamageMode::kSubtract, /*rearAttackEligible=*/false,
                                               unit.stat10, unit.stat11, leaderU7For(state, unit));

    // Shared pct computation (combat.md's own citation, both twins byte-
    // identical up to this point). DAT_004ffe2c's alternate branch
    // (FUN_004de1a7) is uncharacterized (open item 4) -- this port always
    // takes the normal division branch.
    constexpr double kPercentScale = 100.0;             // g_FormulaPercentScale, 004ea298
    constexpr double kOutnumberedRoutRatio = 4.0;       // g_FormulaOutnumberedRoutRatio, 004ea230
    constexpr double kFiftyConstant = 50.0;             // 004ea358
    constexpr double kAttackNumberFinalScale = 0.02;    // g_FormulaAttackNumberFinalScale, 004ea308
    constexpr double kSeveritySatDenomWeight = 3.0;     // g_FormulaSeveritySatDenomWeight, 004ea228
    constexpr double kSeverityLongRangeBonus = 1.5;     // g_FormulaSeverityLongRangeBonus, 004ea258

    double pct = casualtySeverityRatio * kPercentScale;
    pct = pct / (kOutnumberedRoutRatio - (kFiftyConstant - pct) * kAttackNumberFinalScale * kSeveritySatDenomWeight);

    // Health's own final multiplier (3.0) vs org's DIFFERENT one (1.5) --
    // NOT formula-identical, the spec-review catch combat.md's own citation
    // documents byte-for-byte (004674e0 vs 00467640).
    int nHealth = roundHalfAway(pct * kSeveritySatDenomWeight);
    if (nHealth > 0) {
        nHealth += timeOfDayBonus;
        unit.stat8 = rollStatDamage(unit.stat8, nHealth, p, StatDamageMode::kSubtract, rng);
    }
    int nOrg = roundHalfAway(pct * kSeverityLongRangeBonus);
    if (nOrg > 0) {
        nOrg += timeOfDayBonus;
        unit.stat7 = rollStatDamage(unit.stat7, nOrg, p, StatDamageMode::kSubtract, rng);
    }
}

double fireEstimateBaseTerm(const BattleUnit& u) { return (u.stat8 + 210.0) * 0.01; }

double weaponPowerTerm(const BattleUnit& u, const SpreadTable& weapons) {
    return weaponIntCol(u, weapons, "Power", 0) * 0.01;
}

// combat.h's own citation has the full FUN_00466350 pin. Unresolved distance
// column (a fixture/corpus gap -- every real WEAPON.TXT row carries all 16
// "0".."15" columns for its own Range<=15) falls back to the SAME raw Power
// reading the distance>Range branch already uses, not the Range<=1 case's
// *0.01 -- both real "no exact distance-band data" outcomes in FUN_00466350
// return the flat Power column unscaled, so an unresolved column degrading
// to that same reading is the pin-faithful choice, not an arbitrary pick.
double rangedWeaponPowerTerm(const BattleUnit& attacker, const SpreadTable& weapons, int distance) {
    const int range = weaponIntCol(attacker, weapons, "Range", 0);
    const int power = weaponIntCol(attacker, weapons, "Power", 0);
    if (range <= 1) return power * 0.01;
    if (distance <= range) {
        const int col = findColumn(weapons, std::to_string(distance).c_str());
        return cellIntAt(weapons, attacker.weaponIdx, col, power);
    }
    return power;
}

int applyMountedLongRangeScale(int strength, int weaponRange, int unitClass, int formation) {
    if (weaponRange > 1) strength = roundHalfAway(strength * (1.0 / 9.0));          // _DAT_004ea340
    if (unitClass == 5 && formation == 1) strength = roundHalfAway(strength * 0.8);  // _DAT_004ea348
    return strength;
}

int hexDirection(int fromCol, int fromRow, int toCol, int toRow) {
    const auto neighbors = hexNeighbors(fromCol, fromRow);
    for (int i = 0; i < 6; ++i)
        if (neighbors[size_t(i)] == std::pair{toCol, toRow}) return i;
    return -1;
}

int oppositeHexDirection(int direction) {
    if (direction < 0 || direction > 5) return -1;
    return kOppositeDir[size_t(direction)];
}

bool withinWeaponReach(int fromHexId, int targetHexId, int weaponRange) {
    // Range<=1: melee AND "medium"/short (combat.h's own citation --
    // combat_DrlCanWeAttack, 00491260, handles both via a real move-up path
    // that always ends exactly adjacent to the target). Range>1: true
    // long-range/artillery (FUN_00490430, 00490430:58's own `distance<=Range`
    // gate, no movement, no "+1" slack).
    if (weaponRange <= 1)
        return hexDirection(colOf(fromHexId), rowOf(fromHexId), colOf(targetHexId), rowOf(targetHexId)) >= 0;
    return hexDistance(fromHexId, targetHexId) <= weaponRange;
}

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

AttackGatesResult attackGates(const BattleState& state, int attackerIdx, int targetHexId,
                              const SpreadTable& unitTypes, const SpreadTable& weapons) {
    if (!attackerIndexValid(state, attackerIdx)) return {{false, ""}, 0};
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    if (attacker.side != state.currentSide) return {{false, ""}, 0};
    if (attacker.fired) return {{false, "This unit has already fired"}, 0};
    if (attacker.supply <= 0) return {{false, "Out of supply"}, 0};

    const std::vector<int>& occupants = state.unitsAt(targetHexId);
    if (occupants.empty()) return {{false, ""}, 0};
    if (state.units[size_t(occupants[0])].side == attacker.side) return {{false, ""}, 0};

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
// fields rather than a live BattleUnit -- see combat.h's own citation. Builds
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
    // combat.h's own citation: unresolved terrain ALLOWS here (unlike this
    // codebase's other terrainEffectSum-gated cost checks), so a synthetic
    // fixture missing the attacker's class row never soft-locks an attack.
    if (!cost.resolved) return {true, ""};
    if (cost.total > mpRemaining) return {false, "Sir, there is no chance of attacking that enemy at this range."};
    return {true, ""};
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

// Wave 6 Task C: the composed attack-eligibility predicate -- combat.h's own
// citation has the full rationale (the owner-screenshot bug this closes, and
// the exact three-gate composition order it mirrors from resolveAttack's own
// preamble below). Shares canAttackHex's own whole-set gates and unlimber
// check via attackGates above (Wave 6 combined quality-pass fold-now item --
// no longer a second textual copy): canAttackHex reads the attacker's LIVE
// hexId for its own reach test, but this predicate must probe a
// HYPOTHETICAL `fromHexId` instead, so the reach test itself (and
// everything after it) stays local to each caller; only the gates that
// don't depend on which hex is being probed are shared.
OrderResult attackEligibilityFrom(const BattleState& state, int attackerIdx, int fromHexId, int mpRemainingAtFrom,
                                  int targetHexId, const SpreadTable& unitTypes, const SpreadTable& weapons,
                                  const ScenarioMap& map, const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                  const TransFxTable& transFx) {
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
    // MP feed this read (formPreview.resultFormation/`mpRemainingAtFrom -
    // formPreview.cost`) -- matching resolveAttack's own live ordering
    // (checkAttackMpCost runs AFTER prepareAttackFormation has already
    // mutated formation/mp, combat.cpp's own citation on that call site).
    // Stage 10 Task 4: same live weapon-Range read checkAttackMpCost's own
    // wrapper uses -- this preview must match its real-eligibility twin
    // exactly for the `.TMD` overlay's Attack-column term.
    const AttackMpPreview mpPreview = computeAttackMpCostPreview(
        targetHexId, formPreview.resultFormation, mpRemainingAtFrom - formPreview.cost, attacker.unitTypeIdx,
        unitTypes, map, tileInfo, terrFx, transFx, weaponIntCol(attacker, weapons, "Range", 0));
    if (!mpPreview.ok) return {false, mpPreview.reason};

    return {true, ""};
}

StackChoiceModal stackChoiceRequired(const BattleState& state, int attackerIdx, int targetHexId,
                                     const SpreadTable& unitTypes, const SpreadTable& weapons) {
    if (!attackerIndexValid(state, attackerIdx)) return StackChoiceModal::kNone;
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    const std::vector<int>& occupants = state.unitsAt(targetHexId);  // LIVE, corpse-evicted (Wave 5 Task C)
    if (occupants.size() != 2) return StackChoiceModal::kNone;

    // Arm B first (defensive ordering only -- combat_DrlCanWeAttack's own
    // class==3 gate; mutually exclusive with Arm A in real play since a
    // Specialist's weapon is always Range 1, see this function's own header
    // citation).
    if (unitClassOf(attacker, unitTypes) == 3) return StackChoiceModal::kSpecialistTarget;

    const int range = weaponIntCol(attacker, weapons, "Range", 0);
    if (range >= 2) return StackChoiceModal::kFishInBarrel;

    return StackChoiceModal::kNone;
}

bool checkRearAttack(BattleState& state, int attackerIdx, int targetHexId, const SpreadTable& weapons) {
    const std::vector<int>& occupants = state.unitsAt(targetHexId);
    if (occupants.empty()) return false;
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    const int fromCol = colOf(attacker.hexId);
    const int fromRow = rowOf(attacker.hexId);
    const int toCol = colOf(targetHexId);
    const int toRow = rowOf(targetHexId);
    // Direction as seen from the DEFENDER looking back at the attacker
    // (combat.md's own "FUN_00434230(hexBeingAttacked, attackFromHex)"
    // citation -- the direction FROM the defender's hex TO the attacker's).
    const int dir = hexDirection(toCol, toRow, fromCol, fromRow);
    if (dir < 0) return false;  // not adjacent -- direction-log mechanic doesn't apply
    const int opposite = oppositeHexDirection(dir);

    const int firstDefenderIdx = occupants[0];
    const bool rearAttack = state.units[size_t(firstDefenderIdx)].attackedFromDir[size_t(opposite)];

    // Mark the CURRENT direction into every occupant's log -- skipped for
    // long-range attackers (Range>1, combat.md's own "skipped when the
    // attacker is artillery" pin, gated here on the SAME WEAPON.TXT "Range"
    // column canAttackHex/attackFirePowerTotal already read).
    const int range = weaponIntCol(attacker, weapons, "Range", 0);
    if (range <= 1) {
        for (int idx : occupants) state.units[size_t(idx)].attackedFromDir[size_t(dir)] = true;
    }
    return rearAttack;
}

namespace {

// Shared core between attackFirePowerTotal (rngTerm from a real CRT roll)
// and firePowerDeterministic (Task 11's own preview seam, added Task 10
// polish round -- team-lead's own review item: attackFirePowerTotal always
// consumes a roll, and Task 11's fire-estimate preview reusing it verbatim
// would both perturb the live rng_ stream from a non-committal preview call
// AND fold random noise into a displayed estimate). `rngTerm` is
// MULTIPLICATIVE in the real formula (`strength*term5*rngTerm*term4*term2*
// term3*term1`, unchanged below), so `attackFirePowerTotal` plugs in the
// real roll and `firePowerDeterministic` plugs in `1.0` -- literally
// "everything except rngTerm" (excluded from the product, not replaced by
// an expected value), preserving the SAME multiplication order/rounding
// for the live path as before this split. Whether Task 11's own preview
// wants an expected rngTerm folded back in is that task's own call, made
// at ITS call site, not baked into this shared core.
double firePowerCore(const BattleState& state, int attackerIdx, int defenderIdx, const SpreadTable& unitTypes,
                     const SpreadTable& weapons, const TerrFxTable& terrFx, const TransFxTable& transFx,
                     const TileInfoTable& tileInfo, const ScenarioMap& map, bool rearAttack, double rngTerm,
                     bool isReturnFire, bool twoDefenderStack, StackTargetChoice stackChoice) {
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    // Out-of-supply handling DIFFERS between the two live firepower functions
    // (Stage 7 Task 9 Wave 2, Item A -- read in full this pass):
    // FUN_004654d0 (forward round) hard-zeroes; FUN_00465830 (return-fire
    // round, 00465830:49-51) instead multiplies by `_DAT_004ea310` = 1/6
    // (raw-PE-verified this pass, sanity-checked against 3 already-known
    // constants in the same pool before trusting the new read) -- a
    // supplyless defender still fires back at reduced effect, it doesn't go
    // silent. Only the forward round hard-zeroes.
    if (attacker.supply == 0 && !isReturnFire) return 0.0;
    // `defenderIdx` is part of the signature for TWO reasons now:
    // combat_DrlAttackFirePowerTotal's own real param_2 (FUN_00466220's cover
    // term reads it too, per that function's own body -- this port's current
    // terms still don't read it for THAT purpose, no per-hex elevation grid,
    // term4's own citation), AND (Wave 5 Task R fix round 2) the
    // param_4-gated block below needs it during a return-fire call: the
    // caller's OWN calling convention (attackFirePowerTotal(state, shooterIdx,
    // attackerIdx, ..., isReturnFire=true), resolveAttack's return-fire call
    // site) puts the ORIGINAL attacking unit's index in the `defenderIdx`
    // slot when `attackerIdx`/`attacker` here is actually the defender-
    // turned-shooter -- see the block's own citation for why that matters.

    // term1 -- FUN_00466190's "morale-ish" term (non-autoplay branch, the
    // only one relevant to human hotseat play): (stat8 + bias) * 0.01. Bias
    // raw-PE-verified this task (team-lead's guardrail 2): _DAT_004ea368 =
    // 210.0 (a scratch RVA->file-offset double reader, uncommitted per
    // convention, same technique Task 9/9b used -- sanity-checked against
    // three ALREADY-known constants, 004ea200/004ea1c0/004ea228, before
    // trusting the new reads). Extracted to `fireEstimateBaseTerm` (combat.h,
    // Stage 6 Task 11) -- fire_estimate.cpp's own two functions call the SAME
    // address, confirmed by this task's own callgraph read.
    const double term1 = fireEstimateBaseTerm(attacker);

    // term2 -- FUN_00466220's cover term, the SAME cover*scale+bias shape as
    // combat_FireEstimateElevationFactor -- CONFIRMED literally the SAME
    // symbols this task (Ghidra's own symbol table resolves
    // `g_FireEstimateElevScale`/`g_FireEstimateElevBias` to 004ea1c8/004ea208,
    // the exact addresses the "Fire estimate" section already pins at
    // 0.1/1.0 -- not merely analogous, the identical global). Gated on
    // `rearAttack` (the SAME flag combat_DrlCheckRearAttack produces, per
    // this function's own FUN_00427900-read citation) and the ATTACKER's own
    // dugIn state at its own hex.
    // Hoisted (Task 10 polish round, minor cleanup item): the cavalry-in-
    // the-open adjustment further below gates on the SAME `preparedCover`
    // condition and reads the SAME attacker-hex `terrainEffectSum` -- one
    // computation, reused, rather than the two identical calls this file
    // used to make (redundant work on every class-5 attack).
    const bool preparedCover = !rearAttack && attacker.dugIn;
    const TerrainEffectSum coverSum = terrainEffectSum(
        attacker, unitTypes, map, tileInfo, terrFx, transFx, attacker.hexId,
        preparedCover ? &TerrFxRow::coverPrepared : &TerrFxRow::coverNatural);
    const double coverValue = coverSum.resolved ? coverSum.total : 0;
    const double term2 = coverValue * 0.1 + 1.0;

    // term3 -- FUN_00466350's weapon-power term, param_3==0 branch
    // (attackFirePowerTotal's own call site always passes 0): short-range
    // (Range<=1) reads the weapon's own "Power" column * 0.01; long-range
    // reads the WEAPON.TXT "0".."15" per-distance accuracy column, indexed by
    // the RAW hex distance to `defenderIdx`, RAW/UNSCALED (Wave 6 Task B [RE
    // FUN_00466350 raw disasm], `rangedWeaponPowerTerm`'s own citation has
    // the full pin -- this REPLACES the prior port's flat Power*0.01-for-
    // every-branch simplification, the root cause of the owner's "port
    // artillery produces ~1-2 casualties regardless of range; original
    // produces ~8-23 over the typical 3-6 hex window" playtest report).
    // "Range"/"Power"/"Indirect?" corpus-verified this task (team-lead's
    // guardrail 2, WEAPON.TXT's own real header names, same rigor as Full
    // Supply/Supply Cost's own corpus pin): every infantry small-arm
    // (muskets/rifles/pistols) shows Range=0, Indirect?=0; every artillery
    // piece (6#/12# Howitzer, 12# Napoleon, Coehorn/10"/13" Mortar) shows
    // Range=5-14; mortars specifically (Coehorn/10"/13") carry Indirect?=1,
    // howitzers Indirect?=2, direct-fire guns/rifles (12# Gun, 3" Ordnance
    // Rifle, James Rifle) Indirect?=0 -- exactly the real-world direct/
    // indirect split these weapon TYPES have, confirming both column
    // identities. The distance is measured to the CURRENT defender
    // (`state.units[defenderIdx].hexId`, both already in scope here) via the
    // SAME `hexDistance` canAttackHex/withinWeaponReach already share (this
    // file's own top-of-file citation) -- matching FUN_00466350's own
    // internal `FUN_00434080(attacker.currentHex, param_2.currentHex)` call,
    // param_2 being the SAME defenderIdx slot this function's own signature
    // already carries. Extracted to `rangedWeaponPowerTerm` (combat.h) --
    // fire_estimate.cpp's own weapon-power reading keeps the OLDER flat
    // `weaponPowerTerm` simplification (that file's own citation), since its
    // two callers have no live target/distance to index by at all.
    //
    // RETURN-FIRE DIVERGES (Stage 7 Task 9 Wave 2, Item A): FUN_00466350's
    // own `param_3` selects between TWO different weapon-table columns, not
    // one -- `param_3==0` (FUN_004654d0's own internal call, forward round,
    // the branch `rangedWeaponPowerTerm` above ports) reads "Power"/the
    // distance array; `param_3==1` (FUN_00465830's own internal call,
    // return-fire round, hardcoded to 1 -- 00466350:10-12) reads a
    // DIFFERENT, single, always-flat column, +0x60, immediately after
    // "Power" in WEAPON.TXT's own header order -- "HandtoHand" -- no
    // distance branch of its own at all (00466350:10-12 returns immediately).
    // A defender fighting back uses its weapon's close-combat rating, not
    // its firing power -- e.g. the Specialist's Whitworth Sniper carries
    // Power=92 but HandtoHand=35 (corpus-verified), a real, sizeable
    // difference this port's prior reuse of the forward formula missed for
    // every return-fire round.
    const double term3 = isReturnFire
                             ? weaponIntCol(attacker, weapons, "HandtoHand", 0) * 0.01
                             : rangedWeaponPowerTerm(attacker, weapons,
                                                     hexDistance(attacker.hexId, state.units[size_t(defenderIdx)].hexId));

    // term4 -- the ALREADY-PINNED elevation factor (combat.md "Fire
    // estimate" section): heightDelta between the attacker's and defender's
    // hexes. No per-hex elevation grid exists in gamedata/ yet (combat.md:
    // "no per-hex terrain-HEIGHT source exists in gamedata/ yet") -- defaults
    // to the flat/no-op reading (heightDelta==0, factor==1.0).
    const double term4 = 1.0;

    // term5 -- FUN_00466590's "defenses this turn" fatigue discount. No
    // per-attack defense-count tracking exists in BattleState yet (a
    // fidelity-pass gap) -- defaults to the no-discount reading (0 defenses
    // this turn).
    const double term5 = 1.0;

    // organizationStrength's third arg is CURRENT men (roster +0xbc), NOT
    // origMen (starting TOE, +0xb8) -- combat.md's Task 15 item 10 (2026-07-11
    // dyntrace: FUN_00475180/organizationStrength reads the current-men field;
    // Radford's CavBde 676->646 across combat). Divergent only for already-
    // damaged units; the same reading fire_estimate.cpp's own call already uses.
    int strength = organizationStrength(attacker.stat7, attacker.stat8, attacker.men);
    // mounted/long-range strength scale-ups -- applyMountedLongRangeScale
    // (combat.h, Stage 6 Task 11 quality-review fold-in): the SAME shared
    // helper fire_estimate.cpp's own identical block now calls too.
    //
    // RETURN-FIRE DIVERGES (Stage 7 Task 9 Wave 2, Item A): FUN_00465830 (the
    // return-fire round's own firepower function) has NO long-range/9
    // strength discount at all -- its body goes straight from
    // organizationStrength to the mounted-cavalry 0.8 check (00465830:30-33),
    // skipping the block FUN_004654d0 has right before it (004654d0:39-41).
    // Only the mounted-cavalry scale-down applies on the return-fire round.
    const int attackerWeaponRange = weaponIntCol(attacker, weapons, "Range", 0);
    const int attackerClass = unitClassOf(attacker, unitTypes);
    if (isReturnFire) {
        if (attackerClass == 5 && attacker.formation == 1) strength = roundHalfAway(strength * 0.8);
    } else {
        strength = applyMountedLongRangeScale(strength, attackerWeaponRange, attackerClass, attacker.formation);
    }

    // rngTerm -- FUN_00466490's conditional noise term, now a PARAMETER
    // (Task 10 polish round split -- see this function's own header
    // comment): `attackFirePowerTotal` plugs in a real roll,
    // `firePowerDeterministic` plugs in `1.0`. `elevGate` (the caller's own
    // param_5, gating whether this term is rolled at all) IS confirmed
    // always-1 -- raw disasm at all 8 real call sites across the four
    // `do_the_combat` wrappers (Stage 7 Task 9 Wave 2's own audit), no
    // exceptions -- so "always consumed" is the CORRECT reading, not a
    // guess. What WAS wrong (Wave 2 fix round, item #8): the term's own
    // SHAPE -- see `attackFirePowerTotal`'s own citation for the corrected
    // `(rand()%40+80)*0.01` derivation, a decompiler-mangled x87 tail, not a
    // gate-condition question. combat.md's "Task 15 fidelity backlog" item 1
    // is REFRAMED accordingly: the elevGate/always-on question is CLOSED;
    // coverGate/weaponRangeFlag (param_6/param_4) threading is still open
    // but confirmed a non-factor for the casualty-magnitude complaint this
    // fix resolves (checked directly against the real Radford/Boone
    // reconciliation).
    double firePowerD = strength * term5 * rngTerm * term4 * term2 * term3 * term1;

    // The "param_4"-gated scale-down (Wave 5 Task R, FIX ROUND 2 --
    // RE-DERIVED from raw disasm after spec review caught the fix-round-1
    // gate's WRONG role assignment; see combat.md's own dated subsection for
    // the full trail, including objdump evidence). FUN_004654d0's block
    // (decomp/004654d0_FUN_004654d0.c:51-59) is entered when `param_4 != 0`.
    // TWELVE real call sites read this round -- eleven fit the single rule
    // below with zero exceptions; the twelfth, 0048e740:204, is the
    // documented deliberate exclusion (unported nested duel block). (Raw C
    // decomp for the eight wrapper-body calls, raw objdump disasm --
    // register-level, since the decompiler elides these functions' own
    // arguments -- for the four "round 2"/HTHCF-mode calls, which turn out to carry
    // the IDENTICAL block, keyed on ITS OWN `param_3`, decomp/
    // 00465830_FUN_00465830.c:40-47). Firer roles resolved via
    // combat_DrlSetupCombatVariables.c:53 (`DAT_00519e38 = g_AttackingUnitNum`,
    // the array at `DAT_00519e30` = the defender(s)) cross-checked against
    // FUN_004654d0/FUN_00465830's own body (`param_1`/its function's first
    // param is always the FIRER -- its weapon/class/supply are what's read):
    //   0048aba0:70  defender's shot  (round 1, non-rear) -- param_4=1
    //   0048aba0:144 attacker's shot  (round 1, non-rear) -- param_4=0
    //   0048c510:90  attacker's shot  (round 1, REAR)     -- param_4=1
    //   0048c510:173 defender's shot  (round 1, REAR)     -- param_4=1
    //   0048dee0:75  attacker's shot  (Range==1 wrapper, no return round) -- param_4=0
    //   0048e740:76  defender's shot  (Range>1 wrapper, ordinary return)  -- param_4=0
    //   0048e740:93  attacker's shot  (Range>1 wrapper, main)             -- param_4=0
    //   0048e740:204 a Range>1 DEFENDER's shot, NESTED duel/counter-fire call (own
    //     weapon Range>1 guaranteed by the enclosing `1 < ...+0x8c...` guard) -- param_4=1
    //   0048aba0 round 2 (HTHCF only, objdump @0x48b94a/0x48bbe4): defender's shot
    //     param_3=1, attacker's shot param_3=0 -- SAME pattern as round 1
    //   0048c510 round 2 (HTHCF only, objdump @0x48d385/0x48d6a5): attacker's shot
    //     (rear) param_3=1, defender's shot param_3=1 -- SAME pattern as round 1
    // Also confirmed via plain grep (Issue 1, spec review): FOUR more callers
    // outside the four wrappers -- FUN_00464760:52, FUN_00463f20:73,
    // FUN_00465420:18, FUN_00464330:79 -- each makes its OWN internal
    // FUN_004654d0 call with a literal `param_4=0`. All four are morale/
    // retreat-threshold ESTIMATE helpers the wrappers call (FUN_00464760's
    // own comparison against `DAT_00519e48`, FUN_00463f20 populating the
    // per-defender outcome code, etc.), not additional casualty-application
    // rounds -- their `param_4=0` is consistent with the rule below (none of
    // them are a defender's return shot or a rear-attack forward shot) and
    // doesn't change it; not otherwise individually traced this pass.
    //
    // Excluding the 0048e740:204 nested duel call (a distinct, unanalyzed
    // sub-mechanic -- combat.md's own dated backlog item; NOT modeled by this
    // port's firePowerCore, which has only two call contexts), every site
    // above -- round 1 AND round 2, both wrappers, both roles -- fits ONE
    // rule with zero exceptions: `param_4=1` iff the OVERALL attacking unit's
    // own weapon Range==0 AND (this shot is the defender's return fire OR
    // this shot happens during a rear attack). Ported as `overallAttackerRange
    // == 0 && (isReturnFire || rearAttack)` below. `overallAttackerRange`
    // needs its own read because `isReturnFire` calls put the DEFENDER
    // (now the shooter) in the `attacker` slot -- `attackerWeaponRange` at
    // that point is the DEFENDER's own weapon, not the original attacking
    // unit's; `defenderIdx` holds the original attacker's index in that case
    // (resolveAttack's own return-fire call site, `attackFirePowerTotal(state,
    // shooterIdx, attackerIdx, ...)` -- see this function's own `defenderIdx`
    // citation above). This is also why the `attackerWeaponRange > 1 -> *0.1`
    // sub-branch is RESTORED here (Fix Round 1 deleted it as dead-in-the-port;
    // that was wrong under the corrected gate): a Range>1 unit (e.g. dug-in
    // artillery) defending against a melee (Range==0) assault fires back
    // through this SAME gate as its own shooter, own weapon Range, own
    // formation -- genuinely reachable, not dead. The gate's own Range==0
    // requirement is on the OVERALL attacker, not the current firer, so the
    // ranged-side fix (a Range>1 ATTACKER never eats this block) is
    // unaffected: for a forward Range>1 attack, `overallAttackerRange` reads
    // `attackerWeaponRange` directly (the real attacker, isReturnFire=false)
    // and is >0, so the whole gate is false regardless of rearAttack.
    const int overallAttackerRange =
        isReturnFire ? weaponIntCol(state.units[size_t(defenderIdx)], weapons, "Range", 0) : attackerWeaponRange;
    if (overallAttackerRange == 0 && (isReturnFire || rearAttack)) {
        if (attackerWeaponRange > 1) firePowerD *= 0.1;
        if (attackerClass == 1 || attackerClass == 2) firePowerD *= (1.0 / 3.0);
    }

    // Cavalry-in-the-open cover adjustment (attackerClass==5, dismounted,
    // coverGate -- this port always evaluates it, an OPEN item per
    // combat.md's "Task 15 fidelity backlog" item 1, not a confirmed
    // reading; the real param_6 trigger is equally untraced). All
    // constants raw-PE-verified this task:
    // _DAT_004ea2f8=1.2, _DAT_004ea358=50.0 (reused twice), clamped to
    // [_DAT_004ea330=0.7, _DAT_004ea360=1.3] -- both clamp bounds match the
    // literal 0.7/1.3 already visible in the decompiled C, corroborating the
    // address mapping.
    if (attackerClass == 5 && attacker.formation == 0) {
        // Reuses `coverValue` (term2's own hoisted computation, above) --
        // same `preparedCover` gate, same attacker hex, same terrFx call.
        double local30 = 1.2 - (coverValue * 50.0 - 50.0) * 0.1;
        local30 = std::clamp(local30, 0.7, 1.3);
        firePowerD *= local30;
    }

    // Out-of-supply return-fire reduction (see this function's own top-of-
    // body citation): a supplyless shooter's return fire is scaled by
    // `_DAT_004ea310` = 1/6 rather than zeroed.
    if (isReturnFire && attacker.supply == 0) firePowerD *= (1.0 / 6.0);

    // Stack-target-choice split (Wave 5 Task M, Arm A "fish in a barrel")
    // [RE FUN_0048e740:112-130, re-verified this task both by a goto-trace
    // of the decompiled C AND an independent raw x86 disassembly (capstone,
    // gamefiles/WIN95/Cwg2.exe VA 0x48eae9-0x48eb4c) -- the two agree with
    // each other]. Gated on the SAME attacker weapon Range this function
    // already computed (`attackerWeaponRange`, since this whole per-defender
    // multiplier chain only exists inside FUN_0048e740, the Range>1
    // wrapper) AND `twoDefenderStack` (the caller's own echo of
    // `DAT_00519e78==2`, true only for resolveAttack's kRangedMutual FORWARD
    // per-defender loop -- attackFirePowerTotal's own citation). Applied to
    // THIS defender's own weapon Range (`defenderWeaponRange`) BEFORE the
    // final round+clamp (attackFirePowerTotal's own citation) -- matching
    // the original's exact op-order: `local_20` (== firePowerD here)
    // accumulates every multiplicative term including this one, then a
    // SINGLE `FUN_00475250` round happens right before attackSeverity.
    //
    // `stackChoice==kJustArtillery` reproduces `DAT_004f9ee8==0`; anything
    // else (kBothUnits/kJustCombat/kNone) reproduces the flag's own
    // default-1 reading -- one boolean test suffices because "Just
    // Artillery" is the ONLY value that ever flips the shared flag off its
    // default in EITHER dialog (StackTargetChoice's own citation).
    // Constants raw-PE-verified this task (file 0xe8e78/0xe8ea0/0xe8ea8):
    //   Just Artillery: Range>=2 defender x1.25 (_DAT_004ea4a0), Range<2
    //     defender x0.25 (_DAT_004ea478) -- concentrate fire on the battery,
    //     all but spare the other occupant.
    //   Both Units (the AI/no-click default): x0.75 (_DAT_004ea4a8) applied
    //     to BOTH defenders UNIFORMLY, regardless of range -- own disasm
    //     correction, CONFIRMED by the team lead after independent review:
    //     an early brief read the Range<2 defender as untouched (x1.0)
    //     under Both Units; the real jump targets (0x48eb12's `cmp
    //     [519e78],2 / jne 0x48eb50` falls through, on a match, straight
    //     into the SAME 0x48eb31 gate the Range>=2 arm reaches via its own
    //     `cmp ebp,1 / jg 0x48eb31`) show the Range<2 arm reaching the 0.75
    //     multiply unconditional on range -- both a goto-trace of the
    //     decompiled C and the raw disasm agree on this, independently. See
    //     re/notes/combat.md's own "Wave 5 Task M" section for the full
    //     writeup (trigger conditions, the shared DAT_004f9ee8 flag, the
    //     button-table corroboration) -- this is the authoritative record so
    //     the x1.0 misreading can't resurface.
    if (twoDefenderStack && attackerWeaponRange >= 2) {
        const bool justArtillery = stackChoice == StackTargetChoice::kJustArtillery;
        const int defenderWeaponRange = weaponIntCol(state.units[size_t(defenderIdx)], weapons, "Range", 0);
        if (defenderWeaponRange >= 2) {
            firePowerD *= justArtillery ? 1.25 : 0.75;
        } else {
            firePowerD *= justArtillery ? 0.25 : 0.75;
        }
    }

    return firePowerD;
}

}  // namespace

int attackFirePowerTotal(const BattleState& state, int attackerIdx, int defenderIdx,
                         const SpreadTable& unitTypes, const SpreadTable& weapons, const TerrFxTable& terrFx,
                         const TransFxTable& transFx, const TileInfoTable& tileInfo, const ScenarioMap& map,
                         bool rearAttack, Rng& rng, bool isReturnFire, bool twoDefenderStack,
                         StackTargetChoice stackChoice) {
    // FIX (Stage 7 Task 9 Wave 2 fix round, item #8 -- THE decompiler-mangled
    // noise term, root cause of the "casualties seem whacked" report):
    // FUN_00466490's decompiled C (`iVar1 = rng_RandCrt(); return iVar1 /
    // 0x28;`) is WRONG -- Ghidra's decompiler dropped the FPU tail entirely
    // (the SAME class of x87-stack elision this codebase's own "double k1"
    // precedent already established as a real risk, combat.md's own
    // standing caution against trusting this decompiler's float rendering).
    // Raw instruction disasm (own verification, `objdump -d -M intel
    // --start-address=0x466490 --stop-address=0x4664b8`), independently
    // re-checked at both of FUN_00466490's own real call sites (0x465659
    // inside FUN_004654d0, 0x465952 inside FUN_00465830 -- both gated on
    // `elevGate!=0`, matching the already-confirmed-always-1 reading):
    //   call 0x4df000 (rng_RandCrt)     ; eax = rand()
    //   cdq ; mov ecx,0x28 ; idiv ecx   ; edx = rand() % 40  (the REMAINDER,
    //                                     not eax the quotient -- the exact
    //                                     bug: the decompiler rendered the
    //                                     DIV's quotient as a plain C `/`,
    //                                     silently discarding the actual
    //                                     consumed register, edx)
    //   inc edx                         ; edx = (rand()%40) + 1  -> [1,40]
    //   fild dword ptr [esp]            ; load as float
    //   fadd qword ptr [0x4ea370]       ; += 79.0 (own address, raw-PE-
    //                                     verified this pass, sanity-checked
    //                                     against 3 already-known constants
    //                                     first)
    //   fmul qword ptr [0x4ea200]       ; *= 0.01 (already-confirmed k1)
    // Real term: ((rand()%40) + 1 + 79) * 0.01 = (rand()%40 + 80) * 0.01,
    // i.e. a value in [0.80, 1.19], mean ~0.995 -- a MILD ~±20% jitter
    // around 1.0, NOT `rand()/40` (an unbounded-feeling 0..819.175
    // multiplicative swing the prior reading produced, which is what made
    // firepower saturate its clamp on the overwhelming majority of rolls
    // regardless of unit size -- see the coordinator report for the full
    // Radford/Boone reconciliation this fix closes). `roll(0, 39)` matches
    // `rand()%40`'s own value range exactly (Rng::roll is inclusive).
    const double rngTerm = (double(rng.roll(0, 39)) + 80.0) * 0.01;
    const double firePowerD =
        firePowerCore(state, attackerIdx, defenderIdx, unitTypes, weapons, terrFx, transFx, tileInfo, map,
                     rearAttack, rngTerm, isReturnFire, twoDefenderStack, stackChoice);
    int firePower = roundHalfAway(firePowerD);
    firePower = std::clamp(firePower, 0, 0x26ac);
    return firePower;
}

double firePowerDeterministic(const BattleState& state, int attackerIdx, int defenderIdx,
                              const SpreadTable& unitTypes, const SpreadTable& weapons, const TerrFxTable& terrFx,
                              const TransFxTable& transFx, const TileInfoTable& tileInfo, const ScenarioMap& map,
                              bool rearAttack) {
    // Wave 5 Task M: this preview seam doesn't attempt to model the
    // stack-target-choice split (no UI-facing choice exists yet at preview
    // time, same "no per-hex elevation grid, defaults to the no-op reading"
    // posture term4/term5 above already take for their own unmodeled gaps)
    // -- always the no-op reading (false/kNone).
    return firePowerCore(state, attackerIdx, defenderIdx, unitTypes, weapons, terrFx, transFx, tileInfo, map,
                         rearAttack, 1.0, /*isReturnFire=*/false, /*twoDefenderStack=*/false,
                         StackTargetChoice::kNone);
}

double attackSeverity(const BattleState& state, int defenderIdx, int attackerIdx, int firePower,
                      const SpreadTable& unitTypes, const SpreadTable& weapons, const TerrFxTable& terrFx,
                      const TransFxTable& transFx, const TileInfoTable& tileInfo, const ScenarioMap& map,
                      bool preparedCoverEligible) {
    const BattleUnit& defender = state.units[size_t(defenderIdx)];
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];

    // Cover gate (Stage 6 Task 15 Batch C2, combat.md backlog item 3 RESOLVED):
    // FUN_00462700 selects Prepared cover iff `param_5==0 && param_6==0 &&
    // victim.dugIn` (combat.md's own FUN_00462700 pseudocode, line 1909). A
    // raw-disasm probe pinned the two rounds' param_5/param_6: the MAIN/forward
    // round (defender is the victim) passes 0/0 at all 6 sites (incl. 0048e740's
    // `xor ebx,ebx`), so a dug-in defender gets Prepared cover; the RETURN-FIRE
    // round (attacker is the victim) passes param_5=1 at all 4 sites, forcing
    // Natural. `preparedCoverEligible` carries that per-round bit (true = main
    // round). This is NOT rear-gated -- attackSeverity tests its own param_5/
    // param_6, not FUN_00427900's rear getter (combat.md line 1916), unlike
    // firePowerCore's separate rear-gated cover term. The prior port forced
    // Natural on BOTH rounds, under-protecting (over-killing) dug-in defenders.
    const bool prepared = preparedCoverEligible && defender.dugIn;
    const TerrainEffectSum coverSum =
        terrainEffectSum(defender, unitTypes, map, tileInfo, terrFx, transFx, defender.hexId,
                         prepared ? &TerrFxRow::coverPrepared : &TerrFxRow::coverNatural);
    int cover = coverSum.resolved ? coverSum.total : 0;
    cover = std::min(cover, 10);

    // WEAPON[attacker].+0x90 == 1 gates cover to 0 -- this port reads
    // "Indirect?" (the column immediately following "Range" in WEAPON.TXT's
    // own header, a plausible but NOT independently confirmed +0x90
    // identity -- flagged).
    const bool weaponIndirect = weaponIntCol(attacker, weapons, "Indirect?", 0) == 1;
    if (weaponIndirect && cover > 0) cover = 0;

    // CURRENT men (roster +0xbc), not origMen -- Task 15 item 10 (see
    // firePowerCore's own citation); the ratio below is a current-strength ratio.
    const double strengthDefender = std::max(1, organizationStrength(defender.stat7, defender.stat8, defender.men));
    const double strengthAttacker = organizationStrength(attacker.stat7, attacker.stat8, attacker.men);

    const double fp = firePower;
    const double severity1 = (fp - cover * 8.0 * 0.01 * fp) / (4.0 - (10000.0 - fp) * 0.0001 * 3.0);

    const int attackerClass = unitClassOf(attacker, unitTypes);
    const int defenderClass = unitClassOf(defender, unitTypes);
    const int attackerRange = weaponIntCol(attacker, weapons, "Range", 0);
    const int defenderRange = weaponIntCol(defender, weapons, "Range", 0);
    const bool bothInfantry = attackerClass == 1 && defenderClass == 1;
    const bool bothCavalry = attackerClass == 5 && defenderClass == 5;
    const bool bothLongRange = attackerRange > 1 && defenderRange > 1;
    const bool excluded = bothInfantry || bothCavalry || bothLongRange;

    double ratio = strengthAttacker / strengthDefender;
    // Hoisted (Task 10 polish round, minor cleanup item): both branches
    // below started with the identical "(ratio+2)*0.25, clamped to 3.0"
    // scale-base -- not deliberate disasm-mirroring (the two branches are
    // mutually exclusive, `excluded` vs `attackerClass==1||5`, so this was
    // just the same expression typed twice), one local instead.
    const double scaleBase = std::min((ratio + 2.0) * 0.25, 3.0);
    double scale = 1.0;
    if (excluded) {
        scale = scaleBase;
    } else if (attackerClass == 1 || attackerClass == 5) {
        scale = scaleBase;
        if (scale > 1.0) scale *= 0.75;
    }

    // Supply-tier term: DAT_004ec18c's own "==3" gate has no named source in
    // rules/ yet -- always the default (1.0) reading.
    const double local10 = 1.0;

    double severity = local10 * scale * (severity1 * 0.0001);

    // weaponTypeFlag multipliers (FUN_00462700's own param_4): DELETED as a
    // fabrication (Stage 6 Task 15 Batch C1, combat.md backlog item 2 RESOLVED).
    // A raw-disasm probe recovered from the MACHINE BYTES that param_4 is NOT
    // weapon-derived: it is the VICTIM's roster field +0xac, a per-unit STATE
    // code (0=active, 2=retreated, 3=killed, 5=destroyed), loaded plainly
    // (`mov eax,[ecx+0xac]` at 0x495fd8/0x496024, pushed as param_4 at
    // 0x48ae83; all 12 `call 0x462700` sites pass the victim's +0xac). Nothing
    // writes +0xac==1, and +0xac is not a UDT column, so it is 0 at battle
    // start -> the original's `if(param_4==1) *1.25` and the (victim-already-
    // state-2-only) `*1.5` are DORMANT in normal play. The port had INVENTED a
    // Range-derived flag (melee->0/medium->1/long->2) firing *1.25/*1.5 on
    // every ranged attack -- pure casualty inflation with no original basis.
    // Removed. The class/range multipliers below ARE genuinely recovered
    // (combat.md's FUN_00462700 pseudocode, lines 1965/1968/1969) and kept:
    // *1.1 when the DEFENDER is long-range and the attacker is infantry/cavalry;
    // *1.25 for a class-3 (Specialist) attacker; *1.5 when BOTH weapons are
    // long-range -- all keyed off real UNITTYPE/WEAPON columns.
    if (defenderRange > 1 && (attackerClass == 1 || attackerClass == 5)) severity *= 1.1;
    if (attackerClass == 3) severity *= 1.25;
    if (attackerRange > 1 && defenderRange > 1) severity *= 1.5;

    severity = std::min(severity, 0.5);
    return std::max(severity, 0.0);
}

CasualtyResult applyCasualtySeverity(BattleState& state, int unitIdx, double severity, int* roleCasualties,
                                     int arrivalHexOrSentinel, bool rearAttack, const SpreadTable& unitTypes,
                                     Rng& rng) {
    BattleUnit& unit = state.units[size_t(unitIdx)];
    // CURRENT men (roster +0xbc), not origMen -- Task 15 item 10 (see
    // firePowerCore's own citation): casualties scale off current strength.
    const int strength = organizationStrength(unit.stat7, unit.stat8, unit.men);
    int menKilled = roundHalfAway(strength * severity);
    if (menKilled == 0 && strength > 1) menKilled = 1;
    // Intentional deviation: clamps menKilled to the unit's OWN remaining
    // strength before both the role accumulator and the killed/wounded
    // split below use it -- the pinned pseudocode doesn't spell out this
    // clamp explicitly, but without it a near-destroyed unit (fewer men
    // left than the formula's raw output) would report/accumulate more
    // casualties than it actually has, and `unit.men -= menKilled` below
    // would need its own separate floor-at-0 anyway. Differs from the
    // literal spec only in this edge case (multi-hit-in-one-attack or a
    // unit already reduced near zero), never in the common case.
    menKilled = std::min(menKilled, unit.men);

    if (roleCasualties) *roleCasualties += menKilled;
    unit.men = std::max(0, unit.men - menKilled);
    // Corpse-eviction fix (Wave 5 Task C, BattleState::evictUnit's own
    // citation): casualties alone reaching 0 men is a kill exactly like
    // resolveRetreatOrDestroy's trapped branch -- the caller's own
    // `men>0 ? resolveMoraleOutcome : defenderDestroyed=true` branch already
    // treats it as one (kSurrenderDestroy), so it gets the SAME "remove from
    // the board" treatment here, at the write site, rather than depending on
    // every caller to notice and evict itself.
    if (unit.men == 0) state.evictUnit(unitIdx);

    const int killed = roundHalfAway(menKilled * 0.333333);
    const int wounded = roundHalfAway(menKilled * 0.666667);
    state.losses.killed[size_t(unit.side)] += killed;
    state.losses.wounded[size_t(unit.side)] += wounded;

    CasualtyResult result;
    result.menKilled = menKilled;
    // Intentional deviation: gated on `menKilled > 0` in addition to the
    // pinned `arrivalHexOrSentinel` check -- the original always calls
    // combat_DrlRollLeaderCasualty when the sentinel gate passes, rolling
    // even a zero-severity hit's own (tiny but nonzero) wound chance; this
    // port skips the roll entirely when the hit did no damage at all, an
    // RNG-call-count difference that doesn't change any OUTCOME a test can
    // observe (a zero-casualty "attack" rolling a near-impossible leader
    // wound isn't behaviorally distinguishable from not rolling), but
    // DOES consume one fewer Rng draw than the original at that exact
    // input -- flagged for anyone cross-referencing RNG call counts against
    // a live trace.
    if ((arrivalHexOrSentinel == 0 || arrivalHexOrSentinel == 99999) && menKilled > 0) {
        const LeaderCasualtyOutcome outcome = rollLeaderCasualty(state, unitIdx, severity, rearAttack, unitTypes, rng);
        result.leaderRolled = outcome.rolled;
        result.leaderReplaced = outcome.replaced;
    }
    return result;
}

namespace {
// combat_DrlAccumulateComboMoraleAndVp's (`00462190`) outcome-class weight
// tables (combat.h's own `comboMoraleAndVp` citation has the full RE trail
// and the raw-PE constant addresses). `high` is exactly 2x `low` for the
// same outcome class -- not which SIDE the unit is on: the raw bytes show
// each write target (attacker's own global vs defender's own global)
// applies the LOW table to THAT SIDE's own data (subtracted) and the HIGH
// table to the OTHER side's own data (added) -- re-verified this pass at
// BOTH function halves after an initial (wrong) "defender table is always
// 2x attacker table" reading didn't survive a full raw-disasm cross-check
// of the second half (house habit: don't stop at one half when a
// SUBTRACT/ADD-vs-side assumption is this load-bearing).
double moraleWeightLow(CombatOutcomeKind outcome) {
    switch (outcome) {
        case CombatOutcomeKind::kRetreat: return 0.1;
        case CombatOutcomeKind::kRout: return 0.15;
        case CombatOutcomeKind::kSurrenderDestroy: return 0.2;
        case CombatOutcomeKind::kNone: return 0.0;
    }
    return 0.0;
}
double moraleWeightHigh(CombatOutcomeKind outcome) {
    switch (outcome) {
        case CombatOutcomeKind::kRetreat: return 0.2;
        case CombatOutcomeKind::kRout: return 0.3;
        case CombatOutcomeKind::kSurrenderDestroy: return 0.4;
        case CombatOutcomeKind::kNone: return 0.0;
    }
    return 0.0;
}

// combat_DrlAccumulateComboMoraleAndVp's own casualty-ratio half (W2-A
// corrected pin, combat.h's own comboMoraleAndVp citation has the full
// raw-disasm trail for why this is live, not dead as W1-B concluded):
// per-unit `round(lifetimeRatio * thisAttackCas) + thisAttackCas`, summed
// over a side's real participating units.
double moraleRatioLifetimeRatio(const CasualtyRatioInput& u) {
    return u.origMen > 0 ? double(u.origMen - u.men) / double(u.origMen) : 0.0;
}
int moraleRatioTerm(const CasualtyRatioInput& u) {
    return roundHalfAway(moraleRatioLifetimeRatio(u) * u.thisAttackCasualties) + u.thisAttackCasualties;
}
int moraleRatioSum(const std::vector<CasualtyRatioInput>& units) {
    int sum = 0;
    for (const CasualtyRatioInput& u : units) sum += moraleRatioTerm(u);
    return sum;
}
// g_FormulaSeverityDampenFactor (`004ea1f0`), the SAME raw-PE-verified 0.75
// constant `predictBreakOutcome`'s own `ratio2<=0.75` well-supported gate
// cites -- reused here for the ratio-sum half's own dampen, per
// `00462190.c:164`/`:263`.
constexpr double kMoraleRatioDampenFactor = 0.75;
}  // namespace

namespace {
// combat_DrlAccumulateComboMoraleAndVp's own VP scale (Stage 10 Task 8,
// combat.h's own comboMoraleAndVp citation): two SEPARATE raw-PE-verified
// multiplies, kept as two named constants (not folded into one) to match
// the original's own two-statement shape (`00462190.c:167-168`, attacker;
// `:268`, defender's single left-associative expression -- both evaluate
// identically, `(delta * 10.0) * 0.01`).
constexpr double kMoraleVpRawScale = 10.0;         // `_DAT_004ea1f8` @ `004ea1f8`
constexpr double kSeverityCoverScale = 0.01;       // `_g_FormulaSeverityCoverScale` @ `004ea200`
}  // namespace

MoraleDelta comboMoraleAndVp(int attackerMen, CombatOutcomeKind attackerOutcome, int defenderMen,
                            CombatOutcomeKind defenderOutcome, const CasualtyRatioInput& attackerCasualtyRatio,
                            const std::vector<CasualtyRatioInput>& defenderCasualtyRatios,
                            bool attackerDefenderSameSide) {
    // Casualty-ratio half (W2-A): each side's OWN ratioSum dampened by 0.75,
    // the OPPONENT's ratioSum added undampened -- `00462190.c:164-165`
    // (attacker write) / `:263-264` (defender write).
    const int atkRatioSum = moraleRatioTerm(attackerCasualtyRatio);
    const int defRatioSum = moraleRatioSum(defenderCasualtyRatios);

    // Outcome-class half (W1-B, unchanged): the OPPONENT's own data at the
    // HIGH weight, minus this side's OWN data at the LOW weight.
    const int attackerClassAdj = roundHalfAway(defenderMen * moraleWeightHigh(defenderOutcome)) -
                                 roundHalfAway(attackerMen * moraleWeightLow(attackerOutcome));
    // NOT `-attackerClassAdj` -- the two halves are not a zero-sum pair (an
    // earlier pass here mistakenly claimed they were; both terms can be
    // positive simultaneously, e.g. a mutual engagement where both sides
    // carry a nonzero outcome class -- matching the oracle screenshot's own
    // Attacker +22 / Defender +24, not a signed opposite pair).
    const int defenderClassAdj = roundHalfAway(attackerMen * moraleWeightHigh(attackerOutcome)) -
                                 roundHalfAway(defenderMen * moraleWeightLow(defenderOutcome));
    MoraleDelta out;
    out.attackerDelta = defRatioSum - roundHalfAway(atkRatioSum * kMoraleRatioDampenFactor) + attackerClassAdj;
    out.defenderDelta = atkRatioSum - roundHalfAway(defRatioSum * kMoraleRatioDampenFactor) + defenderClassAdj;

    // Pool/VP outputs (Task 8, combat.h's own citation has the full pin):
    // the defender pair is unconditional; the attacker pair is gated
    // `attackerDelta<0 || param_1==0` -- `param_1==0` iff the two sides
    // differ (combat.h's own `DAT_004f9ef8` pin), so the gate reduces to
    // `attackerDelta<0 || !attackerDefenderSameSide`.
    out.defenderPoolDelta = out.defenderDelta;
    out.defenderVp = roundHalfAway((out.defenderDelta * kMoraleVpRawScale) * kSeverityCoverScale);
    if (out.attackerDelta < 0 || !attackerDefenderSameSide) {
        out.attackerPoolDelta = out.attackerDelta;
        out.attackerVp = roundHalfAway((out.attackerDelta * kMoraleVpRawScale) * kSeverityCoverScale);
    }
    return out;
}

LeaderHealthBand leaderHealthBand(int health) {
    if (health <= 40) return LeaderHealthBand::kForcedReplacement;  // <=0 dead or 1-40 badly wounded
    if (health <= 60) return LeaderHealthBand::kMortallyWounded;
    return LeaderHealthBand::kNoEffect;
}

namespace {
// combat_SelectReplacementLeader's candidate test: a different leader, in range,
// UNASSIGNED, and healthy (>60). combat.md leader-replacement.
bool leaderEligible(const BattleState& state, const BattleUnit& unit, int idx) {
    if (idx < 0 || idx == unit.leaderIdx || size_t(idx) >= state.leaders.size()) return false;
    const LeaderState& c = state.leaders[size_t(idx)];
    return !c.assigned && c.health > 60;
}
// Repoint unit->leader: free the old, claim the new. The old leader's "removed"
// bit (+0x3f, dead/badly-wounded band only) is NOT modeled -- this port just
// clears its assigned flag (unchanged from the prior behavior).
void assignLeader(BattleState& state, BattleUnit& unit, int newIdx) {
    if (unit.leaderIdx >= 0 && size_t(unit.leaderIdx) < state.leaders.size())
        state.leaders[size_t(unit.leaderIdx)].assigned = false;
    unit.leaderIdx = newIdx;
    state.leaders[size_t(newIdx)].assigned = true;
}
}  // namespace

bool selectAndReplaceLeader(BattleState& state, int unitIdx) {
    BattleUnit& unit = state.units[size_t(unitIdx)];
    // combat_SelectReplacementLeader (FUN_00424370), combat.md leader-replacement:
    // a four-tier chain whose LAST tier MINTS a fresh leader, so in the original a
    // killed/mortally-wounded leader is ALWAYS replaced (and thus always
    // announced -- Pass-4 item 4). This port's chain:
    //
    // Tier A -- the unit's org leader pool. Our stand-in for the original's Tier 1
    // "dedicated second-in-command field" (g_CombatLeaderTable +0x2f/+0x38), which
    // this port doesn't parse; the org pool IS the same-side reserve set the unit
    // is associated with, so it serves as the first source.
    for (int idx : unit.leaderPoolIdx)
        if (leaderEligible(state, unit, idx)) {
            assignLeader(state, unit, idx);
            return true;
        }
    // Tier B -- a same-side leader-database scan (the original's Tiers 2/3).
    // DEFERRED refinement: the original's Tier 2 matches rank+branch first, Tier 3
    // drops that filter; this port collapses them to "any same-side eligible
    // leader". LeaderRecord's rankId/branchId ARE available but carry NO
    // observable effect in this port (no per-leader stat feeds combat except
    // health), so the collapse is behaviorally inert -- structure-faithful, flagged
    // (combat.md backlog).
    for (size_t idx = 0; idx < state.leaders.size(); ++idx)
        if (state.leaders[idx].side == unit.side && leaderEligible(state, unit, int(idx))) {
            assignLeader(state, unit, int(idx));
            return true;
        }
    // Tier C -- mint a fresh default leader when the whole database is exhausted
    // (the original's Tier 4; FAITHFUL -- the original mints, health=99). This is
    // what GUARANTEES success, so the item-4 modal fires whenever the health band
    // fires. combat.md's "never invent a leader id" caution was about UN-pinned
    // inventing, not this pinned mint. Name/portrait for a minted leader are
    // unpinned; the HUD renders it with a minimal default (battle_hud.cpp guards
    // leaderIdx past the roster). The new leader parallels no roster.leaders row.
    //
    // DISCLOSED APPROXIMATION (Stage 9 Task 10 spec review): `minted` leaves
    // u6/u7/u8 at their own default (0) -- the original's own mint step is
    // unpinned past health=99 (this section's own citation), so this port
    // does not invent LDR-column values for a leader that exists nowhere in
    // the roster. This is INERT for u6 (its sole consumer, refreshUnitMorale's
    // leaderBlend, clamps to [1,99] at the CALL SITE -- combat.h's own
    // LeaderInfluenceSlot citation), but NOT for u7: its two consumers
    // (statDamageSuccessProbability's difficulty-2 arm; orders::
    // applyRestDigInCap, the rest/dig-in cap) apply no floor of their own
    // (combat.h's own clamp-asymmetry citation), so a unit under a minted
    // leader that rests/digs-in/settles gets stat7/stat8 clamped DOWN to 1
    // -- a real, reachable, disclosed gameplay consequence of this mint's
    // own u7=0 default, not a bug in the cap itself. Tracking: GH #27.
    LeaderState minted;
    minted.health = 99;
    minted.side = unit.side;
    minted.assigned = false;  // assignLeader claims it
    state.leaders.push_back(minted);
    assignLeader(state, unit, int(state.leaders.size()) - 1);
    return true;
}

LeaderCasualtyOutcome rollLeaderCasualty(BattleState& state, int unitIdx, double severity, bool rearAttack,
                                         const SpreadTable& unitTypes, Rng& rng) {
    BattleUnit& unit = state.units[size_t(unitIdx)];
    LeaderCasualtyOutcome outcome;
    if (unit.leaderIdx < 0 || size_t(unit.leaderIdx) >= state.leaders.size()) return outcome;

    // CURRENT men (roster +0xbc), not origMen -- Task 15 item 10 (see
    // firePowerCore's own citation).
    const int strength = organizationStrength(unit.stat7, unit.stat8, unit.men);
    double pctWound = (strength * 3.0 + 1500.0) * (1.0 / 6000.0) * severity;
    if (rearAttack) pctWound += 0.05;
    // class==4 (HQ) halves the chance -- combat.md's own pinned citation.
    // Fixed (Task 10 fix round, team-lead's own review item): the
    // SpreadTable this needed was threaded into applyCasualtySeverity's own
    // call chain rather than left as an unimplemented gap.
    if (unitClassOf(unit, unitTypes) == 4) pctWound *= 0.5;
    pctWound = std::round(pctWound * 100.0);
    pctWound = std::clamp(pctWound, 0.0, 100.0);

    const int roll = rng.roll(0, 99);
    if (double(roll) >= pctWound) return outcome;

    outcome.rolled = true;
    LeaderState& leader = state.leaders[size_t(unit.leaderIdx)];
    const int dmg = rng.roll(0, 129);
    leader.health = std::max(0, leader.health - dmg);
    if (leader.health == 0)
        state.losses.leadersKilled[size_t(unit.side)]++;
    else
        state.losses.leadersWounded[size_t(unit.side)]++;

    // Commit C: combat_DrlLeaderHealthBandCheck's own consequence --
    // kForcedReplacement/kMortallyWounded both replace (this port's own
    // "no UI to ask" default, combat.h's own citation); kNoEffect does
    // nothing further.
    if (leaderHealthBand(leader.health) != LeaderHealthBand::kNoEffect)
        outcome.replaced = selectAndReplaceLeader(state, unitIdx);

    return outcome;
}

double leaderInfluenceValue(const BattleState& state, const BattleUnit& unit, LeaderInfluenceSlot slot) {
    if (unit.leaderIdx < 0 || size_t(unit.leaderIdx) >= state.leaders.size()) return 0.0;
    const LeaderState& leader = state.leaders[size_t(unit.leaderIdx)];
    // Real leader-quality data (Stage 8 W2-D, combat.h's own citation has
    // the full disasm trail mapping slot->column): u6 feeds +0x68, u7 feeds
    // +0x6c (Stage 9 ledger 8+12: folded in from the former leaderU7For
    // bounds-check copy), u8 feeds +0x70. Does NOT model the attached-org
    // override or the adjacency blend (disclosed APPROXIMATION, same
    // citation) -- this returns the unit's OWN leader's real value only.
    switch (slot) {
        case LeaderInfluenceSlot::kMoraleBlend:
            return double(leader.u6);
        case LeaderInfluenceSlot::kSeverityBias:
            return double(leader.u7);
        case LeaderInfluenceSlot::kBreakpoint:
        default:
            return double(leader.u8);
    }
}

int refreshUnitMorale(BattleState& state, int unitIdx, const SpreadTable& unitTypes, const SpreadTable& weapons,
                      const TerrFxTable& terrFx, const TransFxTable& transFx, const TileInfoTable& tileInfo,
                      const ScenarioMap& map) {
    BattleUnit& unit = state.units[size_t(unitIdx)];

    // Leader-blend term (Stage 8 W2-D: real u6 data, own-leader only -- the
    // attached-org/adjacency blend stays an APPROXIMATION, combat.h's own
    // leaderInfluenceValue citation has the full trail): clamped to the SAME
    // [1,99] the real +0x68 slot itself is clamped to before this function
    // ever reads it.
    const double leaderBlend =
        std::clamp(leaderInfluenceValue(state, unit, LeaderInfluenceSlot::kMoraleBlend), 1.0, 99.0);

    // Weighted stat-cluster average, pinned coefficients summing to 10.0
    // (combat.md's own term table).
    const int weightedAvg = roundHalfAway(0.20 * unit.stat11 + 0.15 * unit.stat10 + 0.25 * unit.stat8 +
                                          0.15 * leaderBlend + 0.25 * unit.stat7);

    // Attrition term -- the load-bearing piece for issue #16: as `men` falls
    // below `origMen`, this subtracts more from the final score, eventually
    // driving stat9 under retreatCheck's own `<2` escape hatch.
    // `origMen<=0` is a defensive fixture guard only (never happens for a
    // real unit): the ratio defaults to 1.0 (no attrition) rather than
    // dividing by zero.
    const double ratio = unit.origMen > 0 ? double(unit.men) / double(unit.origMen) : 1.0;
    const int attritionTerm = roundHalfAway((1.0 - ratio) * 25.0);

    // Terrain support: TerrFxRow::morale (TERRFX.TXT col 16 "Morale") at the
    // unit's OWN hex -- already-ported gamedata (Stage 7 Wave 8 Task H), read
    // via the SAME terrainEffectSum walk moveCost/applyRestDigInStatBuff
    // already use. Unresolved terrain contributes 0 (never invent a value).
    const TerrainEffectSum terrainSum =
        terrainEffectSum(unit, unitTypes, map, tileInfo, terrFx, transFx, unit.hexId, &TerrFxRow::morale);
    const int terrainMorale = terrainSum.resolved ? terrainSum.total : 0;

    // historyStat term -- LIVE (combat.h's own citation): CR 0x18 (the
    // attacker-rout-in-melee accumulator, `resolveAttack`'s own citation)
    // now writes `BattleUnit::historyStat`. Still a PARTIAL port -- the
    // roster slot has other live writers this port doesn't reach yet
    // (resolveAttack's own DISCLOSED GAP note) -- but no longer hardcoded.
    // `004ea1d8` = 0.2, raw-PE verified (double, bytes
    // `9a 99 99 99 99 99 c9 3f`).
    const int historyTerm = roundHalfAway(unit.historyStat * 0.2);

    // Weapon "Morale effect" term (Stage 8 W2-E, corpus-named): WEAPON.TXT
    // column 8 "Morale effect" (header row -- iso/CWG2DATA/SPREAD/WEAPON.TXT:1),
    // loader_ReadWeaponTable's (00406960) own case 7 writes it to weapon
    // record +0x64 (param_1[0x19]*4). 00467860's own read
    // (`*(int*)(*(int*)(roster.unk_0x4+0x64 [[the roster's OWN weaponId
    // field, NOT this same-numbered weapon-table offset]) * 0xdc + 100 +
    // g_WeaponTable)`) adds this raw int DIRECTLY into the final sum -- no
    // scale, no round, no gate -- so `weaponIntCol` (this file's own
    // existing WEAPON.TXT-by-header-name reader, used everywhere else in
    // this file) is used unscaled here too. Corpus range -4..+4, median 0
    // (common/obsolete infantry small arms -1..-4, e.g. the Farmer Musket's
    // own -4; standard rifles 0; rare late-war upgrades +1..+4).
    const int weaponTerm = weaponIntCol(unit, weapons, "Morale effect", 0);

    const int result =
        std::clamp(weightedAvg - attritionTerm + terrainMorale + historyTerm + weaponTerm, 1, 99);
    unit.stat9 = result;
    return result;
}

namespace {
// Shared by `chargeReadiness` and `calcAttackNumber` below -- the SAME
// `_g_FormulaAttackNumberFriendlyScale`/`_g_FormulaAttackNumberFinalScale`
// raw globals both `FUN_00465100` and `FUN_00464f70` read (combat.h's own
// citations on both functions have the full trail). Named once here rather
// than re-literaled in each formula (Stage 11 Task 3's own brief).
constexpr double kFormulaAttackNumberFriendlyScale = 0.2;  // g_FormulaAttackNumberFriendlyScale, 004ea1d8
constexpr double kFormulaAttackNumberFinalScale = 0.02;    // g_FormulaAttackNumberFinalScale, 004ea308
}  // namespace

double chargeReadiness(const BattleState& state, int unitIdx, int targetHexId, int fromHexId,
                       const SpreadTable& unitTypes, const ScenarioMap& map) {
    // Accepted for signature parity with calcAttackNumber/
    // calcAttackNumberThresholds (combat.h's own citation) -- FUN_00465100
    // itself never joins UNITTYPE.TXT; the class/formation threshold
    // selection is planCharge's own separate step (orders.cpp).
    (void)unitTypes;
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    const MapHex* targetHex = hexAt(map, targetHexId);
    const MapHex* fromHex = hexAt(map, fromHexId);
    // Never invent a value -- an unresolvable hex contributes elevation 0
    // for that side, same convention as calcAttackNumber's own elevation
    // term just below.
    const int elev = (targetHex ? targetHex->elevGrid : 0) - (fromHex ? fromHex->elevGrid : 0);
    const double u7 = leaderInfluenceValue(state, unit, LeaderInfluenceSlot::kSeverityBias);
    // abs(elev)*elev -- the SAME signed-magnitude square calcAttackNumber's
    // own elevation term uses (branchless-abs bit trick in the raw disasm),
    // not a plain abs (which would erase the delta's sign).
    const double signedSquare = std::abs(elev) * double(elev);
    return ((double(unit.stat7) * 4.0 + u7) * kFormulaAttackNumberFriendlyScale - signedSquare) *
           kFormulaAttackNumberFinalScale;
}

double calcAttackNumber(const BattleState& state, int unitIdx, int opponentIdx, const SpreadTable& unitTypes,
                        const SpreadTable& weapons, const TerrFxTable& terrFx, const TransFxTable& transFx,
                        const TileInfoTable& tileInfo, const ScenarioMap& map, bool indirectFire,
                        int rallyRollBonus, int ownHexOverride) {
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    const BattleUnit& opponent = state.units[size_t(opponentIdx)];
    // friendlyCount = unit.stat9 + rallyRollBonus (param_5 -- PORTED, Stage
    // 10 T11 fix round, this file's own header citation has the full
    // raw-byte recovery: 0 at combat_DrlRetreatCheck's own call site per
    // combat.md's own pin, but the Rally ladders' own roll counter
    // elsewhere). BUG FIX (W1-A, issue: attrition
    // never breaks units): `00464f70:30`'s own raw read is
    // `g_UnitDataTable[unitIdx].unk_0x4+0x78` -- an `unk_0x4`-RELATIVE offset,
    // which (per this file's own repeated +0x4 translation, e.g.
    // retreatCheck's own `{stat7,stat9,stat8}` citation just below) is
    // ABSOLUTE roster `+0x7c` = `stat9`, NOT `+0x78` = `stat8`. This is the
    // SAME `stat9` `combat_DrlRecomputeUnitMorale`/`refreshUnitMorale` writes
    // every attack (this file's own citation, `combat.cpp:1083`) -- i.e. the
    // attrition-carrying, per-attack-refreshed morale term. Reading `stat8`
    // here (a prior-round snapshot never touched by casualties) made this
    // channel of retreatCheck's own attackNumber threshold completely deaf to
    // attrition: a unit ground from 117 men to 1 kept the exact same
    // attackNumber the whole time. `stat9` is what actually falls as `men`
    // drops (refreshUnitMorale's own attrition term), letting attackNumber
    // drift downward and eventually cross retreatConstant/routConstant.
    const double friendlyCount = unit.stat9 + rallyRollBonus;
    // leaderTable stat (Stage 8 W2-D: real u8 data, own-leader only --
    // combat.h's own leaderInfluenceValue citation has the full trail):
    // unclamped, matching the real formula's own direct arithmetic use.
    const double leaderStat = leaderInfluenceValue(state, unit, LeaderInfluenceSlot::kBreakpoint);
    // Terrain term (Wave 3 fix, issue #23 terrain half; Wave 3 FIX ROUND,
    // spec-review correction: reads the OPPONENT's hex, not the unit's own
    // -- combat.h's own citation has the full RE trail). `00464f70:16-28`'s
    // own raw reads: `util_HexIdToColRow(param_3, ...)` resolves the UNIT's
    // own hex (param_3) into `local_14/local_8`, `util_HexIdToColRow(param_2,
    // ...)` resolves the OPPONENT's hex (param_2) into `local_10/local_c` --
    // and `state_BuildTerrainEffects(g_UnitDataTable+param_1, g_MapHexGrid +
    // local_10*100+local_c)` uses `local_10/local_c`, i.e. the OPPONENT's
    // hex, not `local_14/local_8`. Both call sites (`00463f20:66-68`
    // retreatCheck, `00464760:45-47` predictBreakOutcome) independently
    // confirm the same param_2==opponent's-currentHex/param_3==unit's-own-
    // currentHex convention, so this isn't an ambiguous call-site read -- the
    // ORIGINAL genuinely resolves this term off the OPPONENT's ground the
    // ACTING unit is fighting on, not its own. (The elevation term just below
    // correctly uses BOTH hexes -- opponent's minus unit's own -- so this is
    // a local-variable mixup isolated to the terrain term specifically,
    // between two different accumulator/grid reads in the same function; the
    // bytes are the behavior this port reproduces, not a bug to "fix
    // straight".) This is DIFFERENT from `refreshUnitMorale`'s own terrain
    // term (combat.h's own citation), which resolves at the unit's OWN hex --
    // two distinct formulas, two distinct hexes, by design-or-bug in the
    // original, both cited. `+0x38` is `TerrFxRow::morale` (TERRFX.TXT col
    // 16 "Morale") -- the SAME already-ported column and SAME
    // terrainEffectSum walk refreshUnitMorale's own terrainMorale term uses,
    // just SUBTRACTED here instead of added, and now at the OPPONENT's hex.
    // Unresolved terrain contributes 0 (never invent a value).
    const TerrainEffectSum terrainSum =
        terrainEffectSum(unit, unitTypes, map, tileInfo, terrFx, transFx, opponent.hexId, &TerrFxRow::morale);
    const double terrainTerm = terrainSum.resolved ? double(terrainSum.total) : 0.0;
    // elevationDelta (Stage 10 Task 6, issue #23 elevation half; closes the
    // gap #17 tracked). `00464f70:16-22`'s own raw reads: `param_3` (the
    // ACTING unit's own hex) resolves into `local_14/local_8`, `param_2`
    // (the OPPONENT's hex) into `local_10/local_c`; `uVar3 = opponent.+0x38 -
    // ownHex.+0x38` (SAME hex-record `+0x38` field as `MapHex::elevGrid`,
    // Task 1's static pin -- `combat_FireEstimateElevationFactor`/
    // `004664c0`'s own elevGrid[hex] read and the climb-penalty step 7 in
    // `movement.cpp:379` both confirm this is the same field), zeroed when
    // `param_4==7` (this port's `indirectFire` flag -- the indirect-fire
    // mode gets no facing/elevation penalty). An unresolvable hex (should
    // not happen for a live battle hex, but `hexAt` can return null for a
    // synthetic/out-of-range fixture) is treated as elevation 0 for that
    // side, matching every other `terrainEffectSum` caller's "never invent a
    // value" convention -- DISCLOSED here since this is the one place in
    // this function that reads `map` directly rather than through
    // `terrainEffectSum`.
    // `ownHexOverride` (Stage 11 Task 3, combat.h's own citation): -1 (every
    // pre-existing caller) means "use the unit's own LIVE hexId", exactly
    // the prior behavior; `planCharge` passes the attack-FROM hex instead
    // (`00464a70:16,45`'s own `param_3`), since a Charge plan evaluates the
    // elevation term for a hex the unit hasn't actually moved to yet.
    const int ownHexId = ownHexOverride >= 0 ? ownHexOverride : unit.hexId;
    const MapHex* ownHex = indirectFire ? nullptr : hexAt(map, ownHexId);
    const MapHex* oppHex = indirectFire ? nullptr : hexAt(map, opponent.hexId);
    double elevationDelta =
        indirectFire ? 0.0 : double((oppHex ? oppHex->elevGrid : 0) - (ownHex ? ownHex->elevGrid : 0));
    // `00464f70:23-26`'s own second gate: only when the ACTING unit's own
    // weapon (`param_1`'s `unk_0x4+100` weapon index, i.e. THIS `unit`, not
    // `opponent`) has WEAPON.TXT "Range" < 2 does the raw delta get run
    // through the branchless-abs bit-trick (`(x ^ (x>>31)) - (x>>31)`) and
    // multiplied back by the UNABSOLUTE `uVar3` -- `abs(x) * x`, a
    // signed-magnitude SQUARE that preserves the delta's sign, NOT a plain
    // `abs(x)` (a plain abs would erase the sign the raw bytes keep). Range
    // >= 2 (this file's existing `weaponIntCol` reader, used everywhere else
    // in this file for the SAME WEAPON.TXT column) skips this gate entirely
    // and subtracts the raw signed delta below.
    if (weaponIntCol(unit, weapons, "Range", 0) < 2) {
        elevationDelta = std::abs(elevationDelta) * elevationDelta;
    }
    double attackNumber = ((friendlyCount * 4.0 + leaderStat) * kFormulaAttackNumberFriendlyScale - terrainTerm -
                           elevationDelta) *
                          kFormulaAttackNumberFinalScale;
    return attackNumber;
}

bool attemptRally(const BattleState& state, int unitIdx, const SpreadTable& unitTypes, const SpreadTable& weapons,
                  const TerrFxTable& terrFx, const TransFxTable& transFx, const TileInfoTable& tileInfo,
                  const ScenarioMap& map, int roll) {
    const int cls = unitClassOf(state.units[size_t(unitIdx)], unitTypes);
    // FUN_00463a00's own class-keyed threshold table (combat.h's own
    // citation): {4,5,6} -> 0.95, the artillery family {7,8,9,10,11,12} ->
    // 1.1, everything else -> 1.05.
    double threshold = 1.05;
    if (cls == 4 || cls == 5 || cls == 6)
        threshold = 0.95;
    else if (cls == 7 || cls == 8 || cls == 9 || cls == 10 || cls == 11 || cls == 12)
        threshold = 1.1;

    // indirectFire=true (param_4==7) and rallyRollBonus=roll (param_5) --
    // PORTED, Stage 10 T11 fix round, this function's own header citation
    // has the raw-byte push-sequence recovery for both call shapes.
    const double attackNumber = calcAttackNumber(state, unitIdx, /*opponentIdx=*/unitIdx, unitTypes, weapons, terrFx,
                                                 transFx, tileInfo, map, /*indirectFire=*/true, /*rallyRollBonus=*/roll);
    return attackNumber > threshold;
}

MoraleOutcome routCheck(const BattleState& state, int unitIdx, int opponentIdx, const SpreadTable& unitTypes) {
    // GAP 3 CLOSED (Stage 8 W1-A fix round, spec-review correction, bug 8a,
    // combat.md Task 15 backlog). 00463df0's own full raw-disasm has THREE
    // gated parts, in order -- and (spec-review correction, raw-PE-verified)
    // parts (1)/(2) are the PRIMARY gate, not an unmodeled refinement layered
    // on top of (3): control reaches the 4:1 ratio ONLY once a unit's own
    // org stats have ALREADY fallen below a leader-derived breakpoint. A
    // healthy unit (stat7 or stat8 at/above that breakpoint) escapes via (1)
    // regardless of how outmatched it is. This commit's own first pass had
    // this backwards -- treating (1)/(2) as an unmodeled REFINEMENT and
    // defaulting them permissive, which let the ratio alone decide far too
    // often (measured against real BULL1 data: routed ~25.7% of cross-side
    // pairs a healthy unit's own real pre-checks would have protected).
    //
    //   (1) breakPoint = FUN_004677a0(unit) = round((200.0 -
    //       leaderInfluenceValue) * 0.2 - 10.0) -- `combat_DrlOrgHealthBreak
    //       Point`'s own debug string ("OrgHealthBreakPoint_unit") confirms
    //       the framing: a per-unit "how low can your org stats fall before
    //       this matters" line, LOWER for a healthier leader (raw-PE:
    //       _DAT_004ea3a0=200.0, _g_FormulaAttackNumberFriendlyScale=0.2
    //       (reused), _DAT_004ea1f8=10.0). `FUN_004677a0`'s OWN 2nd
    //       parameter (stat7 for one call site below, stat8 for the other)
    //       is used ONLY in a debug trace call, never in the arithmetic --
    //       both calls return the IDENTICAL breakPoint (00463df0:15-16).
    //       if stat7 >= breakPoint: return kStandFast   (00463df0:25-27)
    //       if stat8 >= breakPoint: return kStandFast   (00463df0:28-30)
    //   (2) combinedScore = leaderInfluenceValue (the SAME raw input
    //       breakPoint's own formula subtracts from 200) + stat9 +
    //       min(stat8-breakPoint,0) + min(stat7-breakPoint,0); if
    //       combinedScore > 89: return kStandFast (00463df0:17-24,31-34).
    //       BUG FIX (this pass): a prior reading mis-transcribed this term's
    //       own roster read as `stat8` -- `unk_0x4+0x78` is `stat9` (the SAME
    //       `+0x4` translation this file's own retreatCheck citation already
    //       establishes), not `stat8`. The two `min(...,0)` clamps are
    //       provably no-ops on the only path that reaches this line (both
    //       checks above already established stat7/stat8 < breakPoint, so
    //       each delta is already negative) -- kept for a literal read
    //       against the decompile, not because they still branch anything.
    //   (3) class-exclusion (unitType 0xb/0xc, naval/fixed) + the 4:1
    //       overwhelming-force ratio (00463df0:35-50). BUG FIX (W1-A round
    //       3, spec-review correction -- missed twice before this): the
    //       class-exclusion's own POLARITY is inverted from a naive read.
    //       The ratio-based ESCAPE (`if (ratio<=4.0) return kStandFast`) is
    //       reachable ONLY for classes OTHER than 0xb/0xc (:37-49); a
    //       naval/fixed unit skips that whole branch and falls straight
    //       through to an UNCONDITIONAL `kRout` (:50) -- excluded from the
    //       REPRIEVE, not from routing.
    //
    // `leaderInfluenceValue` (Stage 8 W2-D, combat.h's own citation has the
    // full trail) now reads the unit's OWN leader's real `u8` column for
    // `combat_DrlBuildLeaderInfluenceBlock`'s own `+0x70` slot -- a THIRD
    // parallel output of that function's 40-dword blend, distinct from the
    // block's own `+0x68` (refreshUnitMorale's leaderBlend) and the block's
    // OWN `+0x6c` (a rest/dig-in-cap input, `FUN_00466640`'s own citation,
    // combat.md's "Leader-blend term" section, still unported) -- NEITHER
    // of which is the ROSTER's unrelated `leaderIdx` field (a different
    // structure entirely; a prior draft of this comment wrongly conflated
    // the two). The attached-org override and adjacency blend those real
    // slots also incorporate in the original stay an APPROXIMATION
    // (unported, combat.h's own citation has the full disclosure) -- this
    // reads the unit's OWN leader's value only.
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    const double leaderRaw = leaderInfluenceValue(state, unit, LeaderInfluenceSlot::kBreakpoint);
    const int breakPoint = roundHalfAway((200.0 - leaderRaw) * 0.2 - 10.0);
    if (unit.stat7 >= breakPoint) return MoraleOutcome::kStandFast;
    if (unit.stat8 >= breakPoint) return MoraleOutcome::kStandFast;

    const int deltaStat7 = std::min(unit.stat7 - breakPoint, 0);
    const int deltaStat8 = std::min(unit.stat8 - breakPoint, 0);
    const int combinedScore = int(leaderRaw) + unit.stat9 + deltaStat8 + deltaStat7;
    if (combinedScore > 89) return MoraleOutcome::kStandFast;

    // BUG FIX (Stage 8 W1-A round 3, spec-review correction -- inherited
    // from this function's own first pass and missed twice before catching
    // it here): 00463df0's own polarity is the OPPOSITE of what a naive
    // read suggests. The ratio-based ESCAPE (`if (ratio<=cap) return 0`) is
    // ONLY reachable inside the `class != 0xc && class != 0xb` branch
    // (:37-49) -- naval/fixed classes skip that whole branch and fall
    // straight through to the unconditional `return 2` (:50). They are
    // EXCLUDED FROM THE REPRIEVE, not excluded from routing: once past the
    // pre-checks above, a naval/fixed unit routs unconditionally, while
    // every OTHER class gets a chance to escape via the ratio.
    const int unitClass = unitClassOf(unit, unitTypes);
    if (unitClass == 11 || unitClass == 12) return MoraleOutcome::kRout;  // naval/fixed (0xb/0xc): no escape at all

    const BattleUnit& opponent = state.units[size_t(opponentIdx)];
    const int strengthOpponent = organizationStrength(opponent.stat7, opponent.stat8, opponent.men);
    const int hexSupport = sumTroopsInHex(state, unit.hexId);
    const double ratio = double(strengthOpponent) / double(hexSupport);
    if (ratio <= 4.0) return MoraleOutcome::kStandFast;  // _g_FormulaOutnumberedRoutRatio, combat.md's own raw-PE pin
    return MoraleOutcome::kRout;
}

// combat_DrlSumTroopsInHex (`004694d0`): trivially = the sum of
// combat_DrlEffectiveStrength(occupant) over every unit at `hexId`
// (004694d0's own decompile, raw-read this pass: a do-while over
// g_MapHexGrid[...].unitOccupancy, summing combat_DrlEffectiveStrength for
// each). combat_DrlEffectiveStrength (`00475180`) is this port's existing
// pinned `organizationStrength(stat7, stat8, men)` (already reused
// verbatim across this file -- attackFirePowerTotal/attackSeverity/
// applyCasualtySeverity/refreshUnitMorale's own citations). Shared by BOTH
// `retreatCheck`'s own org/strength ratio gate (Stage 8 W1-A gap 2) and
// `routCheck`'s own overwhelming-force ratio gate (Stage 8 W1-A gap 3,
// bug 8a) -- introduced here since gap 2 needed it first.
int sumTroopsInHex(const BattleState& state, int hexId) {
    int total = 0;
    for (int idx : state.unitsAt(hexId)) {
        const BattleUnit& u = state.units[size_t(idx)];
        total += organizationStrength(u.stat7, u.stat8, u.men);
    }
    return total;
}

AttackNumberThresholds calcAttackNumberThresholds(const BattleState& state, int unitIdx, int opponentIdx,
                                                  const SpreadTable& unitTypes, const SpreadTable& weapons,
                                                  const TerrFxTable& terrFx, const TransFxTable& transFx,
                                                  const TileInfoTable& tileInfo, const ScenarioMap& map) {
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    const int unitClass = unitClassOf(unit, unitTypes);
    double routMod = 0.0, retreatMod = 0.0;
    if (unitClass == 5) {  // Cavalry
        routMod = 0.1;
        retreatMod = 0.1;
    } else if (unitClass == 3 || unitClass == 6) {  // Specialist, Scout
        routMod = 0.2;
        retreatMod = 0.2;
    } else if (unitClass == 7) {  // Artillery
        routMod = 0.0;
        retreatMod = -0.1;
    } else if (unitClass == 9 || unitClass == 10) {  // Heavy Artillery, Heavy Mortar
        routMod = -0.1;
        retreatMod = -0.2;
    }

    const BattleUnit& opponent = state.units[size_t(opponentIdx)];
    const int opponentClass = unitClassOf(opponent, unitTypes);
    if (opponentClass == 3 && (unitClass != 2 && unitClass != 3 && unitClass != 4 && unitClass != 6)) {
        routMod = -1.0;
        retreatMod = -0.9;
    }
    const int opponentRange = weaponIntCol(opponent, weapons, "Range", 0);
    if (opponentRange < 2 && unitClass == 4) {  // HQ vs short-range attacker
        routMod = 0.0;
        retreatMod = 1.0;
    }

    AttackNumberThresholds out;
    out.routConstant = routMod + 0.85;
    out.retreatConstant = retreatMod + 1.15;
    // outcome code (+0xac) != 2 check: this port reads it as "not already
    // marked rout" via a state this port doesn't track per-unit yet
    // (bounded, same class of gap as routCheck's own high-water-mark note)
    // -- treated as true (not already rout) unconditionally.
    if (unit.supply < 1) {
        out.routConstant += 0.05;
        out.retreatConstant += 0.05;
    }
    out.attackNumber = calcAttackNumber(state, unitIdx, opponentIdx, unitTypes, weapons, terrFx, transFx, tileInfo,
                                        map, false);
    return out;
}

MoraleOutcome retreatCheck(const BattleState& state, int unitIdx, int opponentIdx, const SpreadTable& unitTypes,
                           const SpreadTable& weapons, const TerrFxTable& terrFx, const TransFxTable& transFx,
                           const TileInfoTable& tileInfo, const ScenarioMap& map) {
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    // Field identity VERIFIED (Task 10 fix round, team-lead's own review
    // item): 00463f20's own raw reads are `unk_0x4+0x74/0x70/0x78`, which
    // translate to ABSOLUTE roster +0x78/+0x74/+0x7c -- stat8/stat7/stat9
    // (combat.md's own citation was written unk_0x4-relative, corrected
    // there too). {stat7, stat9, stat8} below is exactly that set; OR-chain
    // order doesn't matter for correctness.
    if (unit.stat7 < 2 || unit.stat9 < 2 || unit.stat8 < 2) return MoraleOutcome::kRout;

    // Class/opponent-keyed routConstant/retreatConstant + attackNumber
    // (Stage 8, combat.h's own calcAttackNumberThresholds citation): pulled
    // out of this function so main.cpp's --grind-unit harness can read the
    // SAME threshold band without a second copy of the class-modifier table.
    const AttackNumberThresholds th =
        calcAttackNumberThresholds(state, unitIdx, opponentIdx, unitTypes, weapons, terrFx, transFx, tileInfo, map);
    const double routConstant = th.routConstant;
    const double retreatConstant = th.retreatConstant;
    const double attackNumber = th.attackNumber;
    if (attackNumber >= retreatConstant) return MoraleOutcome::kStandFast;

    // GAP 2 CLOSED (Stage 8 W1-A, 00463f20:74-121 raw-disasm-derived --
    // combat.md's own "further FP-ratio/org-strength-ratio threshold
    // checks... shape-read, not walked branch-by-branch" note is now
    // resolved). Below retreatConstant, the original does NOT simply fall
    // through to a routConstant compare -- it ALSO requires BOTH of two
    // "how outmatched is this unit, really" ratios to clear their own caps
    // before it will retreat/rout at all:
    //   ratio1 = attacker's own firepower estimate against this unit
    //            (FUN_004654d0(opponent, unit, 0,0,0,1), no RNG/rear/return-
    //            fire term -- this port's `firePowerDeterministic`, rounded
    //            +clamped to [0,0x26ac] exactly like the real int-returning
    //            FUN_004654d0) over this unit's own hex's aggregate
    //            firepower potential (FUN_00465420: the SAME firepower
    //            estimate, summed over every occupant of this unit's hex,
    //            each one likewise rounded+clamped) -- vs
    //            `_g_FormulaSeverityCap` (0.5, combat.md's own raw-PE pin).
    //   ratio2 = opponent's own org-strength (`combat_DrlEffectiveStrength`,
    //            this port's `organizationStrength`) over this unit's own
    //            hex's aggregate org-strength (`combat_DrlSumTroopsInHex`,
    //            this port's `sumTroopsInHex` just above) -- vs
    //            `_g_FormulaSeverityDampenFactor` (0.75, combat.md's own
    //            raw-PE pin).
    // If BOTH ratios stay within their own caps ("well-supported"), the
    // unit stands fast REGARDLESS of attackNumber's own band (even below
    // routConstant) -- raw-disasm-verified (00463f20:100-121): this second
    // pass runs unconditionally after the routConstant-band check, not
    // inside an else. Conversely EITHER ratio exceeding its cap defeats
    // "well-supported"; a sub-routConstant attackNumber with a not-well-
    // supported unit routs, at/above routConstant it retreats instead. A
    // unit whose hex holds only itself (the overwhelming single-occupant
    // case) has ratio1/ratio2 denominators equal to its own firepower/
    // strength estimate against itself -- not a divide-by-zero in practice,
    // matching the original's own unguarded float divide (IEEE754 handles a
    // genuine zero-strength denominator the same way the original's x87
    // divide would: inf/NaN, neither of which passes a `<=` cap compare).
    const BattleUnit& opp = state.units[size_t(opponentIdx)];
    const auto roundedFp = [&](int shooterIdx) {
        return std::clamp(roundHalfAway(firePowerDeterministic(state, shooterIdx, unitIdx, unitTypes, weapons,
                                                               terrFx, transFx, tileInfo, map,
                                                               /*rearAttack=*/false)),
                          0, 0x26ac);
    };
    const int fpAttacker = roundedFp(opponentIdx);
    int fpHexTotal = 0;
    for (int occIdx : state.unitsAt(unit.hexId)) fpHexTotal += roundedFp(occIdx);
    const double ratio1 = double(fpAttacker) / double(fpHexTotal);

    const int strengthOpponent = organizationStrength(opp.stat7, opp.stat8, opp.men);
    const int hexSupport = sumTroopsInHex(state, unit.hexId);
    const double ratio2 = double(strengthOpponent) / double(hexSupport);

    const bool wellSupported = ratio1 <= 0.5 && ratio2 <= 0.75;
    if (wellSupported) return MoraleOutcome::kStandFast;
    if (attackNumber >= routConstant) return MoraleOutcome::kRetreat;
    return MoraleOutcome::kRout;
}

MoraleOutcome predictBreakOutcome(const BattleState& state, int attackerIdx, int defenderIdx,
                                  const SpreadTable& unitTypes, const SpreadTable& weapons,
                                  const TerrFxTable& terrFx, const TransFxTable& transFx,
                                  const TileInfoTable& tileInfo, const ScenarioMap& map) {
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    // Escape hatch, attacker's OWN stats (combat.h's own citation -- the
    // SAME {stat7,stat8,stat9}<2 triple retreatCheck already uses, applied
    // to the attacker here instead of "the unit being checked").
    if (attacker.stat8 < 2 || attacker.stat7 < 2 || attacker.stat9 < 2) return MoraleOutcome::kRout;

    const BattleUnit& defender = state.units[size_t(defenderIdx)];
    const int attackerClass = unitClassOf(attacker, unitTypes);
    const int defenderClass = unitClassOf(defender, unitTypes);
    double routConstant = 0.9, retreatConstant = 1.2;
    if (defenderClass == 3 && state.unitsAt(defender.hexId).size() == 1 && attackerClass != 2 &&
        attackerClass != 3 && attackerClass != 4 && attackerClass != 6) {
        routConstant = 0.1;
        retreatConstant = 0.2;
    }

    const double attackNumber =
        calcAttackNumber(state, attackerIdx, defenderIdx, unitTypes, weapons, terrFx, transFx, tileInfo, map,
                         /*indirectFire=*/false);
    if (attackNumber >= retreatConstant) return MoraleOutcome::kStandFast;

    // Same "well-supported" ratio pair as retreatCheck's own gate 2, but
    // from the ATTACKER's own perspective: ratio1 is the attacker's own
    // firepower spread thin across the WHOLE defender hex vs its firepower
    // against the primary defender alone; ratio2 is the defender hex's own
    // aggregate support vs the attacker's own strength.
    const auto roundedFp = [&](int targetIdx) {
        return std::clamp(roundHalfAway(firePowerDeterministic(state, attackerIdx, targetIdx, unitTypes, weapons,
                                                               terrFx, transFx, tileInfo, map,
                                                               /*rearAttack=*/false)),
                          0, 0x26ac);
    };
    const int fpSingle = roundedFp(defenderIdx);
    int fpHexTotal = 0;
    for (int occIdx : state.unitsAt(defender.hexId)) fpHexTotal += roundedFp(occIdx);
    const double ratio1 = double(fpHexTotal) / double(fpSingle);

    const int strengthAttacker = organizationStrength(attacker.stat7, attacker.stat8, attacker.men);
    const int hexSupport = sumTroopsInHex(state, defender.hexId);
    const double ratio2 = double(hexSupport) / double(strengthAttacker);

    const bool wellSupported = ratio1 <= 0.5 && ratio2 <= 0.75;
    if (attackNumber < routConstant && !wellSupported) return MoraleOutcome::kRout;
    if (wellSupported) return MoraleOutcome::kStandFast;
    return MoraleOutcome::kRetreat;
}

std::optional<int> findRetreatHex(const BattleState& state, int unitIdx, int awayFromHex,
                                  const SpreadTable& unitTypes, const ScenarioMap& map,
                                  const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                  const TransFxTable& transFx) {
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    const int col = colOf(unit.hexId);
    const int row = rowOf(unit.hexId);
    const int awayCol = colOf(awayFromHex);
    const int awayRow = rowOf(awayFromHex);
    const int facingDir = hexDirection(col, row, awayCol, awayRow);

    struct QueueItem {
        int col, row;
        int ring;
    };
    std::vector<QueueItem> frontier{{col, row, 0}};
    std::vector<int> visited{unit.hexId};
    constexpr int kMaxRings = 10;

    while (!frontier.empty()) {
        QueueItem item = frontier.front();
        frontier.erase(frontier.begin());
        if (item.ring > kMaxRings) continue;

        // Stage 10 Task 2: moveCost now needs the step's ORIGIN hex (the
        // road-following/climb terms are edge-, not just destination-,
        // dependent). `item` already IS that origin for every candidate
        // `nhex` examined below -- this ring walk's own frontier items are
        // hexes actually stepped FROM (ring 0 = `unit.hexId` itself, a
        // deeper ring = the same-side-occupied hex whose neighbors are now
        // being probed, pushed by this loop's own `frontier.push_back`
        // below) -- so there's no ambiguity to resolve here, unlike a
        // general path search: `[RE 0048a490]`'s admission gate is called
        // per CANDIDATE hex with no path history of its own, and this port's
        // ring-by-ring BFS structure happens to carry the true one-hop FROM
        // in `item.col`/`item.row` at every ring, not just ring 0.
        const int fromHex = item.col * 100 + item.row;
        const auto neighbors = hexNeighbors(item.col, item.row);
        // Order the six neighbour directions by AWAY-ness (Stage 6 playtest
        // bug 11): prefer the neighbour whose hex-distance to the attacker
        // (`awayFromHex`) is LARGEST, so a retreat never lands closer to the
        // attacker while a farther legal hex is open. The prior port returned
        // the first empty hex in a FIXED compass order with no away-preference,
        // so ~a third of retreats moved TOWARD the attacker. Ties keep
        // hexNeighbors' own fixed order for determinism; the direction facing
        // the attacker is still skipped on ring 0 (the original's behaviour),
        // and the flood-fill's deeper rings handle a fully-sealed ring 0.
        std::array<int, 6> awayDist{};
        for (int d = 0; d < 6; ++d) {
            const auto& n = neighbors[size_t(d)];
            const bool offMap =
                n.first < 0 || n.first >= map.info.xsize || n.second < 0 || n.second >= map.info.ysize;
            awayDist[size_t(d)] = offMap ? -1 : hexDistance(n.first * 100 + n.second, awayFromHex);
        }
        std::array<int, 6> order = {0, 1, 2, 3, 4, 5};
        std::stable_sort(order.begin(), order.end(),
                         [&](int a, int b) { return awayDist[size_t(a)] > awayDist[size_t(b)]; });
        for (int d : order) {
            if (item.ring == 0 && d == facingDir) continue;  // skip the direction facing the attacker
            const auto [ncol, nrow] = neighbors[size_t(d)];
            if (ncol < 0 || ncol >= map.info.xsize || nrow < 0 || nrow >= map.info.ysize) continue;
            const int nhex = ncol * 100 + nrow;
            if (std::find(visited.begin(), visited.end(), nhex) != visited.end()) continue;
            visited.push_back(nhex);

            const std::vector<int>& occ = state.unitsAt(nhex);
            const int cost = moveCost(unit, unitTypes, map, tileInfo, terrFx, transFx, fromHex, nhex);
            const bool passable = cost < kBlockedMoveCost;
            // RESOLVED (issue #9, Stage 8 Task 4; findRetreatHex's own
            // header citation): `0048a490`'s admission gate (`FUN_004dca30`)
            // is called uniformly on EVERY candidate hex and makes no
            // empty-vs-occupied distinction -- an empty hex and a hex
            // holding exactly one Stack-COMPATIBLE friendly occupant (e.g.
            // infantry retreating onto an artillery hex) pass the same
            // check and are admitted at the same priority, ordered only by
            // the direction/away-distance walk above (combat.md's Stage 8
            // Task 4 note has the full decomp citation). A same-side hex
            // that fails this (cap-2 full, or same-Stack incompatible) still
            // falls through to the ring-deeper fallback below, matching
            // `0048a490`'s own occupancy==1-same-side fallback shape.
            if (passable &&
                (occ.empty() ||
                 (occ.size() == 1 && state.units[size_t(occ[0])].side == unit.side &&
                  stackPairAllowed(unitStackOf(unit, unitTypes),
                                    unitStackOf(state.units[size_t(occ[0])], unitTypes)))))
                return nhex;
            if (!occ.empty() && state.units[size_t(occ[0])].side == unit.side && item.ring < kMaxRings)
                frontier.push_back({ncol, nrow, item.ring + 1});
        }
    }
    return std::nullopt;
}

RetreatResolution resolveRetreatOrDestroy(BattleState& state, int unitIdx, int attackFromHex,
                                          MoraleOutcome outcome, const SpreadTable& unitTypes,
                                          const ScenarioMap& map, const TileInfoTable& tileInfo,
                                          const TerrFxTable& terrFx, const TransFxTable& transFx) {
    RetreatResolution result;
    if (outcome == MoraleOutcome::kStandFast) return result;

    BattleUnit& unit = state.units[size_t(unitIdx)];
    const std::optional<int> hex =
        findRetreatHex(state, unitIdx, attackFromHex, unitTypes, map, tileInfo, terrFx, transFx);
    const bool trapped = !hex || *hex == unit.hexId;

    if (!trapped && outcome == MoraleOutcome::kRetreat) {
        unit.attackedFromDir = {};  // "retreating resets facing history"
        state.moveUnit(unitIdx, *hex);
        result.retreated = true;
        result.destinationHexId = *hex;
        return result;
    }
    if (!trapped && outcome == MoraleOutcome::kRout) {
        // A legal hex exists but the outcome is a full rout: this port's
        // own reading treats it the same as a retreat (move to the hex) --
        // CLOSED (issue #13's Stage 8 Task 5 A1 pass, raw disasm of all
        // four do_the_combat wrappers -- 0048aba0:252,298-303, 0048c510:256,
        // 303,615,663, 0048dee0:171, 0048e740:363,393): every wrapper moves
        // a legal-hex kRout exactly like a kRetreat, and additionally stamps
        // the unit's own outcome code (BattleUnit::outcomeCode, roster
        // +0xac) to 2 -- ONLY on this kRout branch, never on kRetreat. The
        // melee-family wrappers (0048aba0/0048c510) carry this write twice
        // -- once for the DEFENDER (the defender-loop sites this port's
        // per-defender call below exercises) and once for the ATTACKER's
        // own second rout check (252/256, exercised by the kRangedMutual
        // attacker-side call further down this file) -- battle_state.h's
        // own outcomeCode citation has the full corrected enumeration
        // (Stage 8 Task 5 fix round: the attacker-side sites and the
        // correct 615 write line, not the 613 if-gate, were missing from
        // the original pass). That's the field the sprite-cell facing
        // override (unitgfx.md, map_renderer.cpp) reads to render the
        // routed/fleeing pose.
        unit.attackedFromDir = {};
        unit.outcomeCode = 2;
        state.moveUnit(unitIdx, *hex);
        result.retreated = true;
        result.destinationHexId = *hex;
        return result;
    }

    // Trapped: destroy in place. combat.md's own OPEN item (the destroyed-
    // vs-surrendered branch selector) means this port always reports/tallies
    // "destroyed" (state.losses.eliminated, the live replacement for the
    // whole dead surrender/desertion family per Task 9b's own confirmation).
    state.losses.eliminated[size_t(unit.side)] += unit.men;
    unit.men = 0;
    // Corpse-eviction fix (Wave 5 Task C, BattleState::evictUnit's own
    // citation): the original removes a destroyed unit from the board
    // entirely (combat.md's combat_DrlResolveRetreatOrDestroy pseudocode) --
    // this port previously zeroed `men` but left the unit a hex occupant
    // forever. Reused verbatim for the attacker-side trapped destroy too
    // (this function's own DRY-reuse citation at its call site in
    // resolveAttack's kRangedMutual attacker-morale block).
    state.evictUnit(unitIdx);
    result.destroyed = true;
    return result;
}

MoraleOutcomeResult resolveMoraleOutcome(BattleState& state, int unitIdx, int opponentIdx, int awayFromHex,
                                         const SpreadTable& unitTypes, const SpreadTable& weapons,
                                         const TerrFxTable& terrFx, const TransFxTable& transFx,
                                         const TileInfoTable& tileInfo, const ScenarioMap& map) {
    const MoraleOutcome rout = routCheck(state, unitIdx, opponentIdx, unitTypes);
    const MoraleOutcome outcome = rout == MoraleOutcome::kStandFast
                                      ? retreatCheck(state, unitIdx, opponentIdx, unitTypes, weapons, terrFx,
                                                    transFx, tileInfo, map)
                                      : rout;
    const RetreatResolution retreat =
        resolveRetreatOrDestroy(state, unitIdx, awayFromHex, outcome, unitTypes, map, tileInfo, terrFx, transFx);

    MoraleOutcomeResult out;
    out.retreat = retreat;
    if (retreat.destroyed) {
        out.kind = CombatOutcomeKind::kSurrenderDestroy;
    } else if (retreat.retreated) {
        // A legal-hex kRout still moves the unit (resolveRetreatOrDestroy's
        // own reading above) but is a DIFFERENT VIDEO.TXT action than
        // kRetreat (av.md: action 3 Rout vs action 2 Retreat) -- keep
        // the distinction the tri-state `outcome` already carries.
        out.kind = outcome == MoraleOutcome::kRout ? CombatOutcomeKind::kRout : CombatOutcomeKind::kRetreat;
        out.retreatHexId = retreat.destinationHexId;
    }
    return out;
}

namespace {
// resolveAttack's own defender-set-fixup step, extracted (Stage 8 Task 3
// ledger item 16 -- fires because this task already touches resolveAttack):
// the choice-driven collapse region, pulled out of resolveAttack's own body
// verbatim (behavior-neutral, no logic change) so the top-level function
// reads as "snapshot occupants -> fix up the set -> resolve" rather than
// interleaving the fixup's own ~50-line citation block into the middle of
// the per-attack orchestration. Returns the (possibly reordered/collapsed)
// defender set resolveAttack's own per-defender loop, return-fire round, and
// primaryDefenderIdx selection all key off.
//
// Defender-set fixups (Stage 7 Task 9 Wave 2, owner bug #2, read in full
// this pass off combat_DrlSetupCombatVariables, 00495ea0:26-89):
//
// 1. Slot ordering: a UNITTYPE "Stack"==2 occupant (Artillery/Horse
//    Artillery/Heavy Mortar, corpus-verified) is always sorted to the
//    SECOND slot when the hex holds exactly 2 occupants (00495ea0:37-42),
//    so the FIRST/"primary" defender (this port's own defenders[0] --
//    the return-fire shooter and the result-modal's displayed unit) is
//    the NON-artillery occupant whenever the two are stacked together.
//    This port's occupant order was arbitrary insertion order; sorted
//    here to match, since defenders[0] is behaviorally load-bearing
//    (return-fire shooter selection above, result-modal display).
// 2. Single-defender collapse: when the ATTACKER's own class==3
//    (Specialist), the original ALWAYS resolves against exactly ONE
//    defender (00495ea0:79-89, `DAT_00519e78 = 1` unconditionally), even
//    on a 2-occupant hex -- picking which one via a player-choice modal
//    when it does (combat_DrlCanWeAttack, 00491260:91-98,
//    `FUN_00483e50(0x68,3,0x276a,...)`, gated on `DAT_004f9ee8`). Wave 5
//    Task M wires that modal's own answer through as `choice`:
//    `choice==kJustArtillery` reproduces `DAT_004f9ee8==0`
//    (00495ea0:81's SWAP branch, `DAT_00519e30 = DAT_00519e34` --
//    targets the post-sort SECOND slot, the artillery occupant per
//    fixup 1 above); anything else (kJustCombat/kBothUnits/kNone)
//    reproduces 00495ea0:79-89's own no-swap branch (`DAT_00519e78 = 1`,
//    keeping slot0 -- the NON-artillery occupant), matching
//    `DAT_004f9ee8`'s own default-1 rest state (StackTargetChoice's own
//    citation, combat.h).
//
//    HISTORY (pre-Task-M rest-state note, kept for why the OLD default
//    targeted artillery): before this task, `canAttackHex` didn't
//    implement the modal-answer side effect at all, so the value this
//    port's own control flow actually saw was `DAT_004f9ee8`'s global's
//    RAW, never-touched .data image byte (RVA 0xf9ee8, raw-PE-verified):
//    0x00000000 -- which reads as `==0`, i.e. the SWAP-to-artillery
//    branch, purely by coincidence of that byte being zero in the
//    on-disk image, NOT because 0 is the real modal's own intended
//    default (combat_DrlCanWeAttack's own code always writes 1 FIRST,
//    unconditionally, before conditionally writing back to 0 -- a real
//    click's baseline is 1, matching kJustCombat/kBothUnits's own
//    "stays 1" default, not kJustArtillery). The modal now sets the
//    answer for humans (screen layer) and the AI passes kJustCombat
//    explicitly (ai_turn_driver.cpp) -- this UI-scope gap is closed.
//    Non-Specialist attackers keep hitting every occupant, which
//    00495ea0's own fill loop confirms is faithful for them (the owner's
//    "artillery" framing notwithstanding: the setup function gates this
//    collapse on the ATTACKER's class, not the defender's -- see this
//    file's own report for the full trail).
std::vector<int> fixupDefenderSet(const BattleState& state, int attackerIdx, int targetHexId,
                                  const SpreadTable& unitTypes, StackTargetChoice choice) {
    std::vector<int> defenders = state.unitsAt(targetHexId);  // snapshot -- unitsAt may mutate underneath

    if (defenders.size() == 2 && unitStackOf(state.units[size_t(defenders[0])], unitTypes) == 2 &&
        unitStackOf(state.units[size_t(defenders[1])], unitTypes) != 2) {
        std::swap(defenders[0], defenders[1]);
    }
    if (unitClassOf(state.units[size_t(attackerIdx)], unitTypes) == 3 && defenders.size() > 1) {
        if (choice == StackTargetChoice::kJustArtillery) defenders[0] = defenders[1];
        defenders.resize(1);
    }
    return defenders;
}
}  // namespace

AttackResult resolveAttack(BattleState& state, int attackerIdx, int targetHexId, const SpreadTable& unitTypes,
                           const SpreadTable& weapons, const TerrFxTable& terrFx, const TransFxTable& transFx,
                           const TileInfoTable& tileInfo, const ScenarioMap& map, Rng& rng, UndoStack* undo,
                           const AttackOptions& opts) {
    // Same-named locals as the pre-fold three trailing parameters (combat.h's
    // own AttackOptions citation): every existing reader below keeps working
    // unchanged off these, rather than a mechanical `opts.` prefix sweep of
    // the whole function body.
    const StackTargetChoice choice = opts.choice;
    const int difficulty = opts.difficulty;
    const int timeOfDayBonus = opts.timeOfDayBonus;
    AttackResult result;
    const OrderResult legality = canAttackHex(state, attackerIdx, targetHexId, unitTypes, weapons, map);
    if (!legality.ok) {
        result.reason = legality.reason;
        result.beepOnly = legality.beepOnly;
        return result;
    }

    // Two-supply gate (Stage 11 Task 4, FIX ROUND -- team-lead spec review)
    // [RE combat_DrlCanWeAttack 00491260:78-84, input_HandleAttackClick
    // 00416c10:29-40]: the original evaluates an ordinary `supply-1<0` gate
    // (code 3, unconditional -- this port's existing `canAttackHex`/
    // `attackGates` supply>0 check, just above) THEN a SEPARATE
    // `supply-DAT_004f4924-1<0` gate (code 6) -- for an ordinary attack
    // (`DAT_004f4924==0`) this duplicates the first gate exactly (a no-op
    // here); for a charge (`=1`) it demands one extra point, i.e.
    // `supply < 2`. A GATE only -- the actual per-attack consumption stays
    // the existing flat `-1` below (`orders::planCharge`'s own
    // `kNotEnoughSupply` citation has the same rule for the shell's
    // pre-confirm plan; this is resolveAttack's own copy, since a caller can
    // reach this function directly without going through `planCharge`
    // first). Placed here, in `canAttackHex`'s own supply/fired gate
    // ordering, before the formation/MP checks below -- matching
    // `combat_DrlCanWeAttack`'s own gate sequence, which runs this
    // immediately after the ordinary supply gate.
    //
    // CORRECTED (fix round): `combat_DrlCanWeAttack` is the melee/short-range
    // legality function -- `input_HandleAttackClick` (`00416c10:29-40`) only
    // calls it for a Range<=1 attacker (its own `:34` asserts `range <= 1`
    // before dispatching there); a Range>1 attacker goes through
    // `FUN_00490430` instead, which never reads `DAT_004f4924` at all. The
    // prior version of this gate was dispatch-agnostic (fired for ANY
    // `opts.charge`, including a ranged test caller) -- WRONG, since the
    // original's own ranged path can't even reach this gate. Read the
    // attacker's own weapon Range here (the SAME column the dispatch switch
    // below re-derives, `weaponIntCol`'s own citation) and only apply the
    // demand when Range<=1 -- matching Range==1's own `kShortNoReturn`
    // dispatch being gated through `combat_DrlCanWeAttack` too (even though
    // it never debits/skips further down, `0048dee0:34-35`'s own
    // unconditional flag clear).
    const int attackerRangeForChargeGate = weaponIntCol(state.units[size_t(attackerIdx)], weapons, "Range", 0);
    if (opts.charge && attackerRangeForChargeGate <= 1 && state.units[size_t(attackerIdx)].supply < 2) {
        result.reason = kChargeNotEnoughSupplyText;
        return result;
    }

    // Attack-time auto-formation-change (input_HandleAttackClick 00416c10:128-153,
    // orders.h/prepareAttackFormation citation): the original inserts a
    // formation-change-to-1 ('F') command before the attack ('A') command for a
    // non-cavalry, melee-range attacker that can reform and is not already in
    // formation 1 -- so an infantry unit ALWAYS fires from line, never from
    // march. It never REJECTS on formation; the only formation-driven block is
    // an unaffordable form-toggle MP cost, surfaced here as the ordinary
    // "no chance of attacking at this range" rejection. Ordered AFTER canAttackHex
    // (the original only inserts the 'F' command once combat_DrlCanWeAttack passes,
    // so an out-of-supply/fired/unreachable unit never reforms) and BEFORE the
    // undo clear below (an unaffordable-reform rejection leaves the prior
    // move-undo intact -- nothing was committed).
    const OrderResult prep = prepareAttackFormation(state, attackerIdx, unitTypes, weapons, map, tileInfo, terrFx,
                                                    transFx, &rng, difficulty, timeOfDayBonus);
    if (!prep.ok) {
        result.reason = prep.reason;
        return result;
    }

    // Attack MP cost (Wave 5 Task T, combat.h/checkAttackMpCost citation):
    // ordered AFTER prepareAttackFormation so a melee reformer's formation is
    // already settled to 1 (matching FUN_00491760's own read AFTER its
    // transient force-to-1) and BEFORE the undo clear below (an unaffordable
    // attack rejection leaves the prior move-undo intact -- nothing
    // committed, same ordering rationale as the reform check above). The
    // reform's own MP/formation mutation above is NOT rolled back on a
    // rejection here -- the F-command's own cost is genuinely spent once
    // reform happens, matching prepareAttackFormation's own established
    // behavior.
    const OrderResult mpCheck =
        checkAttackMpCost(state, attackerIdx, targetHexId, unitTypes, weapons, map, tileInfo, terrFx, transFx);
    if (!mpCheck.ok) {
        result.reason = mpCheck.reason;
        result.beepOnly = mpCheck.beepOnly;
        return result;
    }

    // gameplay.md §5: attacks cannot be undone -- clears whatever the player
    // had queued, matching input_BuildAttackCommand's own non-undoable stamp
    // (combat.md's Dyntrace 2026-07-11 section).
    if (undo) undo->clear();

    // Attacking clears the ATTACKER's dug-in state (Stage 6 playtest pass 5 item
    // 4) -- but NOT for artillery-family or specialist attackers. All four live
    // attack wrappers (0048aba0:51-55, and 0048c510 / 0048dee0 / 0048e740
    // likewise) GATE the `dugInFlags = 0` at entry on the attacker's UNITTYPE
    // class column (+0x2c, the same column unitClassOf reads): the clear runs only
    // when class is NOT in {3, 7, 8, 9, 10} -- 3=Specialist, 7=Artillery, 8=Horse
    // Artillery, 9=Heavy Artillery, 10=Heavy Mortar all KEEP their entrenchment
    // while firing (they fire in place from cover and have no reform path -- Range
    // >1). Cleared here, ahead of the per-defender loop, to match the wrappers'
    // entry ordering: a NON-excluded attacker's own forward-round cover term
    // (firePowerCore's `preparedCover = !rearAttack && attacker.dugIn`) then
    // correctly sees the cleared flag and fires from Natural, not Prepared, cover,
    // while an excluded (artillery) attacker retains Prepared cover mid-fire. (A
    // move-and-attack in one click already un-dug the unit via executeMove -- but
    // only a class that CAN move-and-attack, never the Range>1 arty classes, so
    // the two paths never disagree.)
    {
        const int atkClass = unitClassOf(state.units[size_t(attackerIdx)], unitTypes);
        if (atkClass != 3 && atkClass != 7 && atkClass != 8 && atkClass != 9 && atkClass != 10)
            state.units[size_t(attackerIdx)].dugIn = false;
    }

    const int attackerHexAtStart = state.units[size_t(attackerIdx)].hexId;
    result.rearAttack = checkRearAttack(state, attackerIdx, targetHexId, weapons);
    result.attackerIdx = attackerIdx;
    result.attackerHexIdAtStart = attackerHexAtStart;

    // Presentation dispatch (combat.h's own AttackResult::dispatch citation,
    // presentation.h's CombatDispatch): the SAME weapon Range column the
    // return-fire gate below reads, plus the rearAttack flag just resolved.
    {
        const int range = weaponIntCol(state.units[size_t(attackerIdx)], weapons, "Range", 0);
        if (range <= 0)
            result.dispatch = result.rearAttack ? CombatDispatch::kRearAttack : CombatDispatch::kMelee;
        else if (range == 1)
            result.dispatch = CombatDispatch::kShortNoReturn;
        else
            result.dispatch = CombatDispatch::kRangedMutual;
    }

    // Defender-set fixups (slot ordering + Specialist single-defender
    // collapse): extracted to fixupDefenderSet, above (ledger item 16) -- see
    // that function's own citation for the full RE trail.
    std::vector<int> defenders = fixupDefenderSet(state, attackerIdx, targetHexId, unitTypes, choice);

    // "Firepower" row snapshot (AttackResult::attackerFirePowerDelta citation):
    // each side's OWN fire-estimate BEFORE any casualties. The primary defender
    // (first occupant) speaks for the defender column, matching the return-fire
    // round's own defenders[0] shooter choice.
    const int primaryDefenderIdx = defenders.empty() ? -1 : defenders[0];
    result.defenderIdx = primaryDefenderIdx;
    // Snapshotted BEFORE the per-defender loop below can move (retreat) or
    // zero-out (destroy) the primary defender -- av.md's "e70", the STATIC
    // pre-combat hex the Rout/Surrender/Destroy clips use (AttackResult::
    // defenderHexIdAtStart's own citation).
    result.defenderHexIdAtStart = primaryDefenderIdx >= 0 ? state.units[size_t(primaryDefenderIdx)].hexId : -1;
    const int attackerFireBefore = fireEstimateForOwnUnit(state, attackerIdx, unitTypes, weapons);
    const int defenderFireBefore =
        primaryDefenderIdx >= 0 ? fireEstimateForOwnUnit(state, primaryDefenderIdx, unitTypes, weapons) : 0;

    // predictBreakOutcome (combat.h's own citation, W1-B fix round 2):
    // evaluated HERE, before the per-defender casualty loop can zero out
    // and evict the primary defender, matching the original's own earliest
    // (and, whenever the defender doesn't survive to a return-fire round,
    // ONLY) call site -- `0048aba0`/`0048c510` call `FUN_00464760` before
    // that round's own severity/firepower calc, reading the defender's
    // then-current hex occupancy. Calling this at the TAIL of resolveAttack
    // instead (where comboMoraleAndVp itself is called) would read a
    // just-evicted defender's hex as EMPTY rather than single-occupant,
    // changing ratio1 to 0 and silently making `wellSupported` reachable --
    // an artifact of this port's own eviction timing, not a real
    // possibility in the original at its own call site. kMelee/kRearAttack
    // dispatch only (predictBreakOutcome is confirmed absent from the other
    // two wrappers).
    MoraleOutcome earlyPredictedOutcome = MoraleOutcome::kStandFast;
    if (primaryDefenderIdx >= 0 &&
        (result.dispatch == CombatDispatch::kMelee || result.dispatch == CombatDispatch::kRearAttack)) {
        earlyPredictedOutcome =
            predictBreakOutcome(state, attackerIdx, primaryDefenderIdx, unitTypes, weapons, terrFx, transFx,
                                tileInfo, map);
    }

    // Wave 5 Task M, Arm A gate: `DAT_00519e78==2`'s own port-side echo --
    // true only for the kRangedMutual FORWARD loop below with a genuine
    // 2-occupant target hex (never true for a Specialist attack, which has
    // already collapsed `defenders` to size 1 above; Arm A/B are mutually
    // exclusive in real play, see stackChoiceRequired's own citation).
    const bool twoDefenderStack = result.dispatch == CombatDispatch::kRangedMutual && defenders.size() == 2;
    // comboMoraleAndVp's own casualty-ratio half (W2-A, combat.h's own
    // citation): needs EACH real defender's own this-attack casualties, not
    // just `result.defenderCasualties`'s aggregate total -- captured here,
    // per defender, alongside the existing loop's own per-unit `cas` read
    // (`applyCasualtySeverity` already returns it; this just also keeps it
    // instead of discarding it into the aggregate only).
    std::vector<std::pair<int, int>> defenderCasualtiesByIdx;  // (defenderIdx, thisAttackCasualties)
    // Stage 8 W3: the primary defender's own forward-round severity, kept
    // outside the loop so the melee/rear-attack "exchange 2" doubling below
    // (the gate that reopens when the defender didn't stand fast) can reuse
    // it rather than needing a second, unmodeled casualty computation --
    // combat.md's own citation on why this port can't run a genuine second
    // firepower/casualty round (a disclosed, bounded approximation).
    double primaryDefenderSeverity = 0.0;
    bool havePrimaryDefenderSeverity = false;

    // Stage 9 ledger 11 fold: the repeated "terrain component, then --
    // if a severity is available -- the hot-lead component" per-attack
    // decrement shape (Stage 8 W3; the individual applyTerrainStatDamage/
    // applyHotLeadStatDamage declarations above carry the RE citations,
    // which stay there, not here). `cls` distinguishes defender-role
    // (kDefend) from attacker-role (kAttack) decrements; `severity` absent
    // means "terrain only" (matches the attacker's unconditional
    // post-return-fire terrain call below, which has no hot-lead call
    // adjacent to it at that site). NOT used for the attacker's hot-lead
    // call inside the return-fire round further below: that call's own
    // terrain sibling is this same lambda's terrain-only use after the
    // loop, non-adjacent and in the OPPOSITE order (hot-lead first, inside
    // the loop; terrain after) -- folding those two into one call would
    // silently reorder that site's RNG draws relative to today's behavior.
    auto applyDecrement = [&](int idx, TerrainDamageClass cls, std::optional<double> severity) {
        applyTerrainStatDamage(state, idx, cls, unitTypes, map, tileInfo, terrFx, transFx, difficulty,
                               timeOfDayBonus, rng);
        if (severity) applyHotLeadStatDamage(state, idx, *severity, difficulty, timeOfDayBonus, rng);
    };

    for (int defenderIdx : defenders) {
        if (state.units[size_t(defenderIdx)].men <= 0) continue;
        const int fp =
            attackFirePowerTotal(state, attackerIdx, defenderIdx, unitTypes, weapons, terrFx, transFx, tileInfo,
                                 map, result.rearAttack, rng, /*isReturnFire=*/false, twoDefenderStack, choice);
        // Main/forward round: the defender is the victim -> Prepared cover is
        // eligible (Batch C2; a dug-in defender is protected).
        const double severity = attackSeverity(state, defenderIdx, attackerIdx, fp, unitTypes, weapons, terrFx,
                                               transFx, tileInfo, map, /*preparedCoverEligible=*/true);
        const CasualtyResult cas = applyCasualtySeverity(state, defenderIdx, severity, &result.defenderCasualties, 0,
                                                         result.rearAttack, unitTypes, rng);
        defenderCasualtiesByIdx.emplace_back(defenderIdx, cas.menKilled);
        if (cas.leaderRolled) result.leadersCasualty++;
        if (cas.leaderReplaced) {
            result.leadersReplaced++;
            result.defenderLeaderReplaced = true;  // forward round -> the DEFENDER's leader (item 4)
        }
        if (defenderIdx == primaryDefenderIdx) {
            primaryDefenderSeverity = severity;
            havePrimaryDefenderSeverity = true;
        }

        // Stage 8 W3 -- per-attack org/health decrement, DEFENDER role
        // (severityClass 3, combat.md's own Stage 8 W3 section): fires once
        // per real defender in every dispatch (0048aba0/0048c510/0048dee0/
        // 0048e740 ALL carry this defender-role pair in their forward/main-
        // fire step, confirmed by direct decompile read across all four
        // wrappers this task's own investigation performed). Terrain first
        // (magnitude independent of severity), then hot-lead (this
        // defender's own just-computed casualty severity ratio).
        if (state.units[size_t(defenderIdx)].men > 0) {
            applyDecrement(defenderIdx, TerrainDamageClass::kDefend, severity);
        }

        // Per-attack morale refresh (combat_DrlRecomputeUnitMorale/
        // FUN_00467860, CR 0x1c/0x1d, issue #16 -- combat.h's own
        // refreshUnitMorale citation has the full RE trail): refresh THIS
        // defender's stat9 off its own just-applied casualties, BEFORE the
        // rout/retreat check below reads it -- this ordering is what makes
        // retreatCheck's existing `stat9<2` escape hatch live. Skipped for a
        // dead unit (men<=0), mirroring this loop's own existing guard on
        // the resolveMoraleOutcome call just below.
        if (state.units[size_t(defenderIdx)].men > 0)
            refreshUnitMorale(state, defenderIdx, unitTypes, weapons, terrFx, transFx, tileInfo, map);

        // Intentional deviation: rout/retreat resolution runs INSIDE this
        // per-defender loop (immediately after each defender's own
        // casualties), not after the whole loop the way combat.md's own
        // per-defender-loop framing reads at a glance. For a single-
        // occupant hex (the overwhelming common case) this is behaviorally
        // identical either way; it only matters for a multi-occupant hex,
        // where this port resolves each defender's own morale/retreat
        // before moving to the next rather than batching all casualties
        // first -- flagged on the Task 15 backlog (low priority: stacking
        // beyond 1 defender is the less-common case, and the pinned source
        // doesn't spell out the batching order explicitly either).
        // Presentation outcome kind (AttackResult::defenderOutcomeKind's own
        // citation): tracked alongside the existing retreated/destroyed
        // bools, for the PRIMARY defender only (defenderOutcomeKind/
        // defenderRetreatHexId model a single defender role, matching every
        // other primary-defender-keyed field this function already has).
        CombatOutcomeKind thisOutcomeKind = CombatOutcomeKind::kNone;
        int thisRetreatHex = -1;
        // Stage 8 (review narrowing): tracks whether THIS defender's
        // kSurrenderDestroy (if any) came from resolveRetreatOrDestroy's own
        // trapped branch specifically -- AttackResult::defenderTrappedDestroyed's
        // own citation has the full rationale (the men<=0 short-circuit below
        // never sets this true).
        bool thisTrappedDestroyed = false;
        if (state.units[size_t(defenderIdx)].men > 0) {
            const MoraleOutcomeResult morale = resolveMoraleOutcome(state, defenderIdx, attackerIdx,
                                                                     attackerHexAtStart, unitTypes, weapons, terrFx,
                                                                     transFx, tileInfo, map);
            result.defenderRetreated = result.defenderRetreated || morale.retreat.retreated;
            result.defenderDestroyed = result.defenderDestroyed || morale.retreat.destroyed;
            thisOutcomeKind = morale.kind;
            thisRetreatHex = morale.retreatHexId;
            thisTrappedDestroyed = morale.retreat.destroyed;
        } else {
            result.defenderDestroyed = true;
            thisOutcomeKind = CombatOutcomeKind::kSurrenderDestroy;
        }
        if (defenderIdx == primaryDefenderIdx) {
            result.defenderOutcomeKind = thisOutcomeKind;
            result.defenderRetreatHexId = thisRetreatHex;
            result.defenderTrappedDestroyed = thisTrappedDestroyed;
        }
    }

    // Stage 8 W3 -- melee/rear-attack's own second exchange (`local_14` in
    // 0048aba0, `local_10` in 0048c510). FIX ROUND (mandatory reconciliation,
    // team-lead-flagged polarity contradiction between this build task's own
    // first reading and a notes reviewer's independent read of the SAME
    // bytes): a direct line-by-line re-read of BOTH gate sites (0048aba0:
    // 317-340, 0048c510:679-700) shows the earlier "fires only when the
    // defender's outcome is nonzero" reading was BACKWARDS on the
    // `g_HthcfMode` conjunct specifically (the outcome conjunct itself was
    // read correctly, just folded into the wrong overall polarity). The real
    // gate, raw-disasm-verified this pass:
    //
    //   0048aba0 (melee): `if ((DAT_00519e48 != 0) || (local_14 == 0 &&
    //   g_HthcfMode == 0)) goto <force local_14 = 2>` -- reached only inside
    //   the `DAT_00519e48 == 0` (defender still standing) branch, with
    //   `local_14` already 0 unless a hex-capture sub-branch just set it to 1
    //   (in which case the `local_14 == 0` conjunct is false and the whole
    //   OR can only still fire via `DAT_00519e48 != 0`, which is false here
    //   by construction -- local_14 stays 1, itself nonzero, exchange 2
    //   STILL fires). So exchange 2 (the `if (local_14 != 0)` gate this
    //   whole block feeds) is SKIPPED only in the single remaining case:
    //   defender stood fast, hex still occupied (no capture), AND
    //   `g_HthcfMode != 0` -- the OPPOSITE polarity on that last conjunct
    //   from this section's own prior text (which said "AND g_HthcfMode==0"
    //   for the skip condition).
    //
    //   0048c510 (rear-attack): CORRECTED (Stage 11 Task 4 fix round --
    //   team-lead spec review caught this section's own prior "no
    //   `g_HthcfMode` conjunct at all" claim as WRONG, re-verified directly
    //   against the shard this pass). The actual gate, `re/export/decomp/
    //   0048c510_FUN_0048c510.c:330`: `if ((DAT_00519e48 != 0) || ((local_10
    //   == 0 && (g_HthcfMode == 0)))) goto LAB_0048d03b;` -- IDENTICAL in
    //   shape to 0048aba0:329's own gate, `g_HthcfMode` conjunct included.
    //   (The `local_10==0`/`:683-698` decision the earlier pass cited as
    //   "the second gate point" is a DIFFERENT, later rout-recheck block --
    //   unrelated to this one.) So 0048c510 carries the SAME skip mechanism
    //   as 0048aba0, not "no real gate at all" as previously claimed.
    //
    //   `g_HthcfMode` itself (`combat_DrlSetupCombatVariables`'s own
    //   `g_HthcfMode = DAT_004f4924` assignment, and 0048aba0's own
    //   `param_4==3` reading of the SAME flag threaded through
    //   `input_ApplyAttackCommand`'s dispatch -- 0048aba0 forwards a rear
    //   attack to 0048c510 with `param_4` still intact, this file's own
    //   charge-debit citation has the trail): traced to `DAT_004f4924`, a
    //   PLAYER-TOGGLED per-unit UI state (`input_HandleUnitActionClick`
    //   00417d20:35-41, an action-panel button distinct from the ordinary
    //   Attack click, gated on a UNITTYPE capability column -- plays its own
    //   confirm SFX when engaged) that `input_ResetSelectionUiState`
    //   (0042af20) zeroes on every fresh unit selection. An ORDINARY attack
    //   (no special toggle engaged) therefore has `g_HthcfMode == 0` at
    //   attack time -- which BOTH wrappers' own OR-clause (`g_HthcfMode ==
    //   0`) makes SUFFICIENT to force exchange 2 on ITS OWN, regardless of
    //   the defender's outcome.
    //
    //   MODELED (Stage 11 Task 4, replaces the prior "no UI/BattleUnit field
    //   for this toggle -- honestly-defaulted-false, both wrappers' gates
    //   reduce to always-fires" reading): `g_HthcfMode` IS now represented,
    //   as `AttackOptions::charge` -- every pre-existing caller that never
    //   sets it keeps the SAME always-false/always-fires behavior this
    //   section previously hardcoded (no behavior change for an ordinary,
    //   un-toggled attack; the owner's Hall's Bde oracle reconciliation above
    //   still holds). A charge (`opts.charge==true`) is the ONE case where
    //   `g_HthcfMode != 0`, and per BOTH wrappers' own identical polarity
    //   above that makes the OR-clause's second conjunct false -- exchange 2
    //   is skipped IFF the defender also stood fast with the hex still
    //   occupied (the `DAT_00519e48 == 0` branch this whole gate lives
    //   inside), for MELEE AND REAR-ATTACK dispatch alike (fix round --
    //   0048c510 is not exempt).
    const bool secondExchangeFires =
        (result.dispatch == CombatDispatch::kMelee || result.dispatch == CombatDispatch::kRearAttack) &&
        // The `(melee||rear)` re-check the skip's own condition would
        // otherwise need is already guaranteed by the leading conjunct
        // above (this whole expression short-circuits to false first for
        // any other dispatch) -- not repeated here.
        !(opts.charge && result.defenderOutcomeKind == CombatOutcomeKind::kNone && !result.defenderRetreated &&
          !result.defenderDestroyed && !state.unitsAt(targetHexId).empty());

    // Return-fire round: every wrapper EXCEPT the medium-range one
    // (0048dee0, weapon Range==1) per this file's own header citation. Which
    // wrappers actually get a return-fire round is INFERRED from each
    // wrapper's own body length/shape (the "dig" section's own per-wrapper
    // read), not spec-pinned line-by-line for all four -- Task 15 backlog
    // item (combat.md's own list).
    //
    // Reach gate (Stage 6 Task 15 Batch C3, combat.md backlog item 1-adjacent):
    // the defender only fires back if the attacker's hex is within the
    // DEFENDER's OWN weapon reach. The prior port let any short-range defender
    // hit distant artillery at full effect -- backwards vs the oracle (an
    // artillery attack is ONE-SIDED, the attacker takes ~0). Melee keeps mutual
    // fire: an adjacent attacker is 1 hex away and the defender's reach is >=1.
    // Artillery (attacker ~6 hexes, defender Range 1) -> defender out of reach
    // -> no return-fire round -> attacker takes 0. This is a behavioral range-
    // reach gate, NOT the full WEAPON.TXT range-accuracy array (+0x9c, 16-col),
    // which stays UNPORTED (combat.md backlog item 1).
    const int attackerRange = weaponIntCol(state.units[size_t(attackerIdx)], weapons, "Range", 0);
    const bool returnFireWrapper =
        attackerRange != 1 && !defenders.empty() && state.units[size_t(defenders[0])].men > 0;
    // Stage 8 W3: the return-fire round's own severity, kept outside the
    // block below so the exchange-2 doubling further down can reuse it for
    // the attacker-role hot-lead component (combat.md's own citation --
    // there is no second real return-fire round to compute a fresh value
    // from).
    double returnFireSeverity = 0.0;
    bool haveReturnFireSeverity = false;
    bool defenderInReach = false;
    if (returnFireWrapper) {
        const BattleUnit& shooter = state.units[size_t(defenders[0])];
        // Melee weapons read Range==0; their reach is adjacency (1 hex).
        // NOTE (deferred, combat.md item 1): this uses `max(range,1)` with no
        // `+1` slack, whereas canAttackHex's FORWARD gate above uses `range+1`.
        // The asymmetry is intentional-for-now (the original's exact return-
        // reach isn't pinned -- it stays with the future WEAPON.TXT accuracy
        // model); do NOT "fix" it to match without that data.
        const int defenderReach = std::max(weaponIntCol(shooter, weapons, "Range", 0), 1);
        defenderInReach = hexDistance(shooter.hexId, state.units[size_t(attackerIdx)].hexId) <= defenderReach;
    }
    if (returnFireWrapper && defenderInReach) {
        const int shooterIdx = defenders[0];
        // Rear-attack is a FORWARD-round-only mechanic -- the return-fire
        // round passes `false` (no rear effect). RESOLVED by raw-disasm this
        // pass (Stage 6 Task 15 F2, combat.md backlog item 8): across all
        // three return-fire wrappers -- 0048aba0 / 0048c510 / 0048e740 --
        // combat_DrlCheckRearAttack (FUN_00463840) is called AT MOST ONCE,
        // and only in the FORWARD per-defender loop (0048c510 never calls it
        // at all); the rear flag (0048e740's `_DAT_004f9eec` global, 0048aba0's
        // `iVar5` local) is neither recomputed nor read in the return-fire
        // section, and none of the callees (severity 00462700, cover-term
        // 00466220, leader-roll 00462b80, apply-casualty 00462a60, firepower
        // 004654d0) read that flag as a hidden global. The original's rear
        // bonus is a forward-round firepower multiplier (0048e740:103 `if
        // (rear) fp *= _DAT_004ea498`); the return-fire round applies no rear
        // multiplier and passes rearAttack=0 to apply-casualty's leader roll
        // in both rounds (FUN_00462a60 param_6=0). So reusing the attacker's
        // forward flag here (the pre-F2 behavior) was a real divergence:
        // matching the original means IGNORING rear on return fire, NOT
        // recomputing a swapped-direction flag. attackSeverity takes no rear
        // param; only the firepower cover term and the leader roll do.
        // Formula selection (Stage 7 Task 9 Wave 2 fix round, reviewer catch):
        // `isReturnFire` (FUN_00465830 semantics -- HandtoHand column, no
        // long-range/9 discount, 1/6-not-hard-zero supply) applies ONLY to
        // the MELEE-family wrappers, 0048aba0/0048c510 (kMelee/kRearAttack --
        // presentation.h's own dispatch->wrapper citation). 0048e740
        // (kRangedMutual)'s own ORDINARY return-fire round calls FUN_004654d0
        // -- the SAME forward-round function -- at its line 76, the per-
        // defender loop every defender's return shot runs through
        // unconditionally (CORRECTED citation, Wave 5 Task R fix round 2:
        // this comment previously cited line 204, which is a DIFFERENT,
        // NESTED call -- only reached when DAT_004f9ee4/DAT_004f9ee0 gate it
        // AND that specific defender's own weapon Range>1 too, an unanalyzed
        // sub-mechanic firePowerCore's own param_4-gate citation documents
        // separately; combat.md's backlog has the full trail). FUN_00465830
        // appears ZERO times anywhere in 0048e740's decompiled body, only in
        // 0048aba0/0048c510 -- that part of the original finding stands.
        // 0048dee0 (kShortNoReturn) has no return-fire round at all (moot --
        // this branch is never reached for that dispatch, `returnFireWrapper`'s
        // own gate excludes Range==1).
        const bool useReturnFireFormula =
            result.dispatch == CombatDispatch::kMelee || result.dispatch == CombatDispatch::kRearAttack;
        const int fp = attackFirePowerTotal(state, shooterIdx, attackerIdx, unitTypes, weapons, terrFx, transFx,
                                            tileInfo, map, /*rearAttack=*/false, rng, useReturnFireFormula);
        // Return-fire round: the attacker is the victim -> param_5=1 forces
        // Natural cover (Batch C2), never Prepared.
        const double severity = attackSeverity(state, attackerIdx, shooterIdx, fp, unitTypes, weapons, terrFx,
                                               transFx, tileInfo, map, /*preparedCoverEligible=*/false);
        const CasualtyResult cas = applyCasualtySeverity(state, attackerIdx, severity, &result.attackerCasualties, 0,
                                                         /*rearAttack=*/false, unitTypes, rng);
        if (cas.leaderRolled) result.leadersCasualty++;
        if (cas.leaderReplaced) {
            result.leadersReplaced++;
            result.attackerLeaderReplaced = true;  // return-fire round -> the ATTACKER's leader (item 4)
        }
        returnFireSeverity = severity;
        haveReturnFireSeverity = true;

        // Stage 8 W3 -- per-attack org/health decrement, ATTACKER role, hot-
        // lead component (severityClass 4's own hot-lead pair) ONLY:
        // confirmed present in the melee/rear-attack wrappers' own
        // return-fire pre-step (0048aba0/0048c510, both hot-lead pairs fire
        // every exchange) but ABSENT from 0048dee0 (no return-fire round at
        // all) and from 0048e740's own ORDINARY return-fire round (its only
        // attacker-role hot-lead call lives inside the separately-gated
        // counter-battery duel block, GH #11, left unported per that block's
        // own citation) -- a direct decompile-read correction to an earlier
        // draft of this section's own firing-count table (both twin
        // functions grepped zero times against g_ComboAttackerUnit outside
        // the melee wrappers and the duel block). The terrain component's
        // attacker-role call is NOT here -- it fires unconditionally once
        // per resolveAttack call regardless of return fire, below.
        if (state.units[size_t(attackerIdx)].men > 0 &&
            (result.dispatch == CombatDispatch::kMelee || result.dispatch == CombatDispatch::kRearAttack)) {
            applyHotLeadStatDamage(state, attackerIdx, severity, difficulty, timeOfDayBonus, rng);
        }

        // Per-attack morale refresh, attacker role (combat.h's own
        // refreshUnitMorale citation -- the SAME CR 0x1c mechanic as the
        // defender-loop refresh above, "a single 'refresh unit X's stat9'
        // call suffices for both the attacker-role and defender-role
        // dispatch"). Placed here (immediately after the ONLY round that
        // ever applies casualties to the attacker) rather than
        // unconditionally once per resolveAttack call: this is a documented
        // SAFE SIMPLIFICATION (combat.h's own PORT-RULE citation) -- the
        // original's own attacker-refresh timing is wrapper-inconsistent and
        // provably inconsequential (neither routCheck nor retreatCheck ever
        // reads the ATTACKER's own stat9), so refreshing it exactly when its
        // own inputs (men, via this round's casualties) can have moved is
        // sufficient; do NOT chase 0048dee0's own late-attacker timing.
        // Skipped for a dead unit, mirroring the defender loop's own guard.
        if (state.units[size_t(attackerIdx)].men > 0)
            refreshUnitMorale(state, attackerIdx, unitTypes, weapons, terrFx, transFx, tileInfo, map);

        // Presentation outcome (AttackResult::attackerOutcomeKind's own
        // citation): the SAME "casualties alone destroyed the unit outright"
        // reading the per-defender loop above already applies (its own
        // `else { result.defenderDestroyed = true; }` branch), read here for
        // the attacker side.
        if (state.units[size_t(attackerIdx)].men <= 0)
            result.attackerOutcomeKind = CombatOutcomeKind::kSurrenderDestroy;
    }

    // Stage 8 W3 -- per-attack org/health decrement, ATTACKER role, terrain
    // component ONLY: confirmed unconditional in EVERY wrapper (0048dee0's
    // and 0048e740's own tail `FUN_00466870(g_ComboAttackerUnit,4)` calls
    // fire regardless of whether a return-fire round happened at all), so
    // this runs once per resolveAttack call, all four dispatch kinds, gated
    // only on the attacker still being alive.
    if (state.units[size_t(attackerIdx)].men > 0) {
        applyDecrement(attackerIdx, TerrainDamageClass::kAttack, std::nullopt);
    }

    // Stage 8 W3 -- melee/rear-attack's second exchange (secondExchangeFires,
    // above): re-applies BOTH roles' decrement a second time. Terrain is a
    // fresh, severity-independent re-roll (matching the original's own
    // literal second terrain-pair call); hot-lead REUSES each role's own
    // forward/return-fire severity already computed above rather than
    // running a second, unmodeled casualty round -- a disclosed, bounded
    // approximation (this port has no second real firepower/severity/
    // casualty pass to draw from; see this function's own secondExchangeFires
    // citation). Defender-role always has a severity to reuse (the forward
    // loop always ran); attacker-role's hot-lead re-application is skipped
    // if no return-fire severity exists to reuse (defender destroyed/out of
    // reach before firing back).
    if (secondExchangeFires) {
        if (primaryDefenderIdx >= 0 && state.units[size_t(primaryDefenderIdx)].men > 0) {
            applyDecrement(primaryDefenderIdx, TerrainDamageClass::kDefend,
                          havePrimaryDefenderSeverity ? std::optional<double>(primaryDefenderSeverity)
                                                       : std::nullopt);
        }
        if (state.units[size_t(attackerIdx)].men > 0) {
            applyDecrement(attackerIdx, TerrainDamageClass::kAttack,
                          haveReturnFireSeverity ? std::optional<double>(returnFireSeverity) : std::nullopt);
        }
    }

    // Attacker-side rout/retreat -- Stage 7 Task 9 FIX ROUND, `0048e740`'s
    // own second morale-check loop (AttackResult::attackerOutcomeKind's own
    // citation has the full RE trail). Unique to kRangedMutual; gated on the
    // PRIMARY DEFENDER's own weapon Range>1 AND its own outcome having
    // resolved to kNone (still standing) -- read directly off
    // `result.defenderOutcomeKind`, already fully resolved by the per-
    // defender loop above regardless of whether a return-fire round ran (the
    // original's own gate is on the DEFENDER's final state, not on return
    // fire having landed). Skipped when the attacker is already destroyed
    // (attackerOutcomeKind!=kNone -- a dead unit can't also rout).
    // `attackFromHex` for the attacker's own findRetreatHex is the
    // defender's hex (defenderHexIdAtStart -- the defender never moved, per
    // this same gate's own "still standing" requirement) -- flee away from
    // the enemy just fought, the SAME "away from the opponent" semantics the
    // defender loop's own attackerHexAtStart argument already uses.
    if (result.dispatch == CombatDispatch::kRangedMutual && result.attackerOutcomeKind == CombatOutcomeKind::kNone &&
        primaryDefenderIdx >= 0 && result.defenderOutcomeKind == CombatOutcomeKind::kNone) {
        const int defenderRangeCol = weaponIntCol(state.units[size_t(primaryDefenderIdx)], weapons, "Range", 0);
        if (defenderRangeCol > 1) {
            // No `outcome != kStandFast` guard needed here (the pre-fold code
            // had one): resolveMoraleOutcome's own resolveRetreatOrDestroy
            // call no-ops on kStandFast, so calling unconditionally is
            // behaviorally identical -- matching the defender-side loop
            // above, which already calls it unconditionally.
            const MoraleOutcomeResult morale = resolveMoraleOutcome(state, attackerIdx, primaryDefenderIdx,
                                                                     result.defenderHexIdAtStart, unitTypes, weapons,
                                                                     terrFx, transFx, tileInfo, map);
            result.attackerOutcomeKind = morale.kind;
            result.attackerRetreatHexId = morale.retreatHexId;
            // AttackResult::attackerTrappedDestroyed's own citation: this
            // path (unlike the return-fire round's own men<=0 short-circuit
            // above) always runs through resolveRetreatOrDestroy, so a
            // kSurrenderDestroy outcome here is always the trapped branch.
            result.attackerTrappedDestroyed = morale.retreat.destroyed;
        }
    }

    BattleUnit& attacker = state.units[size_t(attackerIdx)];
    attacker.fired = true;
    attacker.movedThisHalf = true;
    // Attacking ENDS the unit's turn: the port zeroes the attacker's MP after a
    // successful attack, so a unit that fires cannot also move that half.
    // CLOSED as behaviorally faithful (owner oracle answer, 2026-07-16, Stage 7
    // Task 3): attacking with a FRESH full-MP unit in the original confirmed the
    // unit cannot move afterwards -- the port's unconditional zero reproduces the
    // observed behavior, and the former "owner-preferred deviation" label no
    // longer applies.
    //
    // RE trivia retained (mechanism, not ported): the original's MP write itself
    // is CONDITIONAL -- input_ApplyAttackCommand (0044d2b0:52-58) zeroes the MP
    // field (unk_0x9c+4 == record +0xa0, the same field state_ValidateMoveOrder
    // 0045bd70:34 reads as the move budget) only when FUN_0044a670 returns 0
    // ("nothing further affordable": no reform, formation change, or neighbor
    // step payable from remaining MP); input_ApplyMoveCommand:27-34 shares the
    // same gated zero as generic post-order housekeeping. NOTE the open tension:
    // that reading implies a surplus-MP attacker keeps MP, yet the observed
    // behavior is no-move-after-attack regardless -- so the original most likely
    // blocks the follow-up move through a separate post-attack state gate (e.g.
    // the fired flag or the unk_0x9c+0x10 slot below), not the MP field. The
    // port's MP=0-always collapses mechanism and behavior into one step;
    // reconciling the original's exact mechanism is NOT needed for fidelity and
    // is deliberately not pursued.
    //
    // (A SECONDARY, distinct hard-block also exists: the attacker's
    // unk_0x9c+0x10 state slot is set to 2 on a specific combat outcome
    // (0048aba0:252, gated on DAT_00519e48==2), and state_ValidateMoveOrder
    // 0045bd70:30 refuses a move outright when that slot reads 2 -- an
    // outcome-conditional block layered on top of the MP gate, not the MP zero
    // itself.)
    //
    // Done AFTER prepareAttackFormation so its reform-affordability check still
    // sees the pre-attack MP, and consistent with item-2's move-and-attack budget
    // (the move spends its MP first, then the attack zeroes the remainder).
    attacker.mp = 0;
    // CR 0xd's own flat per-attack ammo consumption (this file's own
    // AttackResult::supplyCost citation).
    if (attacker.supply > 0) {
        attacker.supply -= 1;
        result.supplyCost = 1;
    }
    // Charge pool debit + historyStat credit (Stage 11 Task 4, FIX ROUND --
    // team-lead spec review) [RE 0044d2b0:24-32, input_ApplyAttackCommand's
    // payload[2]==3 case]: applies when the charge reaches a melee OR
    // rear-attack dispatch (a ranged/short attacker zeroes the option at
    // wrapper entry in the original, `AttackOptions::charge`'s own citation
    // -- `charged` stays false, no debit, no credit).
    //
    // CORRECTED (fix round): the prior version gated this on `dispatch ==
    // kMelee` only, missing `kRearAttack` -- WRONG. `input_ApplyAttackCommand`
    // debits/credits BEFORE any dispatch decision (`0044d2b0:22-30`, entirely
    // ahead of its own `FUN_0048aba0(unit, currentHex, targetHex, 3)` tail
    // call), and `0048aba0` itself forwards a rear attack to `0048c510` with
    // `param_4==3` still intact (the SAME melee-family "HTHCF" parameter this
    // port's own `result.rearAttack` bool distinguishes at the PRESENTATION
    // layer only, via `CombatDispatch::kRearAttack` vs `kMelee` -- the
    // original's own apply-command debit doesn't care which of the two real
    // wrappers ends up running). So the debit is a melee-FAMILY effect, not
    // a melee-dispatch-only one.
    //
    // Debits `moralePool[attacker.side]` by `units[0].men * opts.chargeRolls
    // / -5` (integer division, truncating toward zero -- the SAME unit-zero
    // pricing quirk `orders::planCharge`'s own citation documents: `units[0]`,
    // NOT the attacker, per the original's own never-written `DAT_005f3168`
    // BSS global always resolving to roster slot 0 in a real session) and
    // credits `units[0].historyStat += opts.chargeRolls` (`payload[8]`, the
    // SAME roll count, `0044d2b0:29-30` -- unclamped, unlike CR 0x18's own
    // `[-20,15]` clamp just below). `attacker.side`, not a raw
    // `g_CurrentPlayer` read: every reachable resolveAttack call is already
    // gated to the CURRENT side's own units by `canAttackHex`
    // (`attacker.side != state.currentSide` rejects first), so the two
    // reads are the same value on every real path. Placed HERE, beside the
    // supply debit, rather than at the original's earlier "apply handler
    // runs before FUN_0048aba0" point: the only other `moralePool` writer
    // this same call can reach is `comboMoraleAndVp` further below
    // (AttackResult::attackerMoraleChange/defenderMoraleChange's own
    // citation) -- a SEPARATE `+=` on the same int, and two additions to one
    // scalar commute, so this placement is behaviorally equivalent to the
    // original's earlier timing, not just conveniently colocated.
    if (opts.charge &&
        (result.dispatch == CombatDispatch::kMelee || result.dispatch == CombatDispatch::kRearAttack)) {
        result.charged = true;
        BattleUnit& pricingUnit = state.units[0];
        result.chargeCost = pricingUnit.men * opts.chargeRolls / 5;
        state.moralePool[size_t(attacker.side)] += pricingUnit.men * opts.chargeRolls / -5;
        pricingUnit.historyStat += opts.chargeRolls;
    }
    // historyStat accumulator -- CR 0x18 (CR_ATTACKER_UPDATE_HISTORY_STAT,
    // combat_DrlDoCombatRule case 0x18, `00492130:174-188`). Roster
    // `unk_0xd4+4` (BattleUnit::historyStat) += a small lookup-table
    // return from `FUN_004685c0(unit, discriminant)` -- raw-disasm
    // confirmed (0x4685c0-0x4687ef) that function reads only its two real
    // stack args (unit, discriminant); the four extra doubles and the
    // 0xffffffff/0xbff00000 the call site pushes are genuinely dead, not a
    // dropped-args hazard. The ONLY live dispatch of CR 0x18 in the whole
    // engine is `0048aba0:608` (discriminant 9 -> -3, raw-disasm confirmed
    // at 0x46874d), gated on `DAT_00519e48==2` -- the SAME escalate-only
    // attacker-rout predictor `earlyPredictedOutcome`/`predictBreakOutcome`
    // already computed above, reused here rather than re-derived. kMelee
    // dispatch only: confirmed ABSENT from `0048c510`/kRearAttack by grep
    // over the whole decompiled corpus, even though `predictBreakOutcome`
    // itself is shared by both wrappers (combat.h's own citation). This
    // inherits that same call's own already-disclosed single-evaluation
    // simplification (pre-return-fire-casualty `earlyPredictedOutcome`,
    // vs the original's own two-round escalate-only ratchet into
    // `DAT_00519e48`) -- not a new gap. CR 0x19 (the defender echo) has no
    // live dispatch site anywhere (Stage 8 W2 census); not ported. After
    // the write, the original clamps the field to [-20, 15] via
    // `FUN_0048f760` (raw-verified: `< -0x14` -> -20, `> 0xf` -> 15).
    //
    // DISCLOSED GAP: roster `unk_0xd4+4` also has at least three more live
    // writers outside the CR 0x18 mechanism entirely -- found by an
    // address-extent xref on the field, not by grepping for
    // `combat_DrlDoCombatRule(0x18`: `input_ApplyAttackCommand`
    // (`0044d2b0:29-30`, attack-command subtype 3 / HTHCF melee, adds
    // `param_1[8]` directly) and the manual Rally command pair
    // (`input_ApplyRallyCommand`/`'Y'`/`0044c850` and
    // `input_ApplyRallyFailCommand`/`'B'`/`0044ca90`, both add
    // `param_1[1]*4`). `input_BuildAttackCommand`'s own bulk stack-copy
    // body doesn't reveal what populates command field 8 (elided/
    // unexported upstream -- a wall for this task's bounded scope); the
    // manual 5-attempt Rally UI/command pair is already tracked as
    // unported separately (GH #20, battle_state.h's own outcomeCode
    // citation). historyStat is therefore a PARTIAL port (the CR 0x18
    // term only) -- disclosed, not fabricated, same posture as the weapon
    // term above before IT was named.
    if (result.dispatch == CombatDispatch::kMelee && earlyPredictedOutcome == MoraleOutcome::kRout) {
        attacker.historyStat = std::clamp(attacker.historyStat - 3, -20, 15);
    }
    // "Firepower" row delta: after-minus-before own fire-estimate per side (its
    // own AttackResult citation). Negative as each side's strength drops with
    // casualties. Captured AFTER all casualties/return-fire, before returning.
    result.attackerFirePowerDelta =
        fireEstimateForOwnUnit(state, attackerIdx, unitTypes, weapons) - attackerFireBefore;
    result.defenderFirePowerDelta =
        primaryDefenderIdx >= 0
            ? fireEstimateForOwnUnit(state, primaryDefenderIdx, unitTypes, weapons) - defenderFireBefore
            : 0;

    // "Morale/VPs" row (combat.h's own comboMoraleAndVp citation): the SAME
    // "captured after everything, before returning" moment as the Firepower
    // deltas just above -- a primary defender destroyed this attack already
    // has `men==0` here (resolveRetreatOrDestroy's own zero-out), so it
    // contributes 0 to the attacker's term (a disclosed approximation, see
    // comboMoraleAndVp's own citation). No primary defender (empty target
    // hex) -> both deltas stay 0 (comboMoraleAndVp(0, kNone, 0, kNone)).
    if (primaryDefenderIdx >= 0) {
        // predictBreakOutcome's OWN evaluation already ran above, before the
        // per-defender loop could evict the primary defender (that call
        // site's own citation has the full timing rationale) -- this feeds
        // an ESCALATE-ONLY estimate into the aggregate's own attacker
        // input, kMelee/kRearAttack dispatch ONLY (confirmed absent from the
        // other two wrappers by grep over the whole decompiled corpus). A
        // DISTINCT local -- `aggregateAttackerOutcome` -- carries this;
        // `result.attackerOutcomeKind` is NEVER touched (it correctly stays
        // kNone for a real melee attacker, or kSurrenderDestroy if
        // return-fire casualties actually killed it -- Stage 7's own pin).
        // "Escalate-only" mirrors the original's own `DAT_00519e48 <=
        // predictorResult` ratchet: keep whichever of the real outcome and
        // the predictor's own guess is WORSE. The predictor never returns
        // worse than kRout, so an already-kSurrenderDestroy attacker (a
        // strictly worse outcome) is never downgraded by it.
        CombatOutcomeKind aggregateAttackerOutcome = result.attackerOutcomeKind;
        if (result.dispatch == CombatDispatch::kMelee || result.dispatch == CombatDispatch::kRearAttack) {
            const CombatOutcomeKind predictedKind = earlyPredictedOutcome == MoraleOutcome::kRout
                                                        ? CombatOutcomeKind::kRout
                                                    : earlyPredictedOutcome == MoraleOutcome::kRetreat
                                                        ? CombatOutcomeKind::kRetreat
                                                        : CombatOutcomeKind::kNone;
            const auto severityRank = [](CombatOutcomeKind k) {
                switch (k) {
                    case CombatOutcomeKind::kNone: return 0;
                    case CombatOutcomeKind::kRetreat: return 1;
                    case CombatOutcomeKind::kRout: return 2;
                    case CombatOutcomeKind::kSurrenderDestroy: return 3;
                }
                return 0;
            };
            if (severityRank(predictedKind) > severityRank(aggregateAttackerOutcome))
                aggregateAttackerOutcome = predictedKind;
        }
        // Casualty-ratio half's own real inputs (W2-A, combat.h's own
        // citation): the attacker's post-attack (origMen, men,
        // thisAttackCas=result.attackerCasualties -- the SAME single
        // return-fire-round accumulation captured above, matching
        // DAT_00519e58's own single-attacker accumulation) plus one entry
        // per REAL defender this loop actually processed (never a
        // fabricated per-unit split of the aggregate total).
        const CasualtyRatioInput attackerCasualtyRatio{attacker.origMen, attacker.men, result.attackerCasualties};
        std::vector<CasualtyRatioInput> defenderCasualtyRatios;
        defenderCasualtyRatios.reserve(defenderCasualtiesByIdx.size());
        for (const auto& [defIdx, defCas] : defenderCasualtiesByIdx) {
            const BattleUnit& d = state.units[size_t(defIdx)];
            defenderCasualtyRatios.push_back({d.origMen, d.men, defCas});
        }
        const BattleUnit& primaryDefender = state.units[size_t(primaryDefenderIdx)];
        // Side index for the pool/VP writes below (Task 7's own raw-disasm
        // pin, combat.h's own moralePool citation): the attacker's own side
        // and the FIRST stacked defender's own side (`g_ComboAttackerUnit[0]
        // .side` / `g_ComboDefenderUnits[0].side`) -- never `state.
        // currentSide` or any other candidate index. `attackerDefenderSameSide`
        // feeds `comboMoraleAndVp`'s own attacker gate (its citation has the
        // `DAT_004f9ef8` pin) -- always false here since an attack only ever
        // targets an enemy-occupied hex.
        const MoraleDelta morale = comboMoraleAndVp(attacker.men, aggregateAttackerOutcome, primaryDefender.men,
                                                    result.defenderOutcomeKind, attackerCasualtyRatio,
                                                    defenderCasualtyRatios,
                                                    /*attackerDefenderSameSide=*/attacker.side == primaryDefender.side);
        result.attackerMoraleChange = morale.attackerDelta;
        result.defenderMoraleChange = morale.defenderDelta;

        // Pool/VP writes (Task 8, combat.h's own citation): a plain "add
        // these to state" -- the gate is already resolved inside
        // comboMoraleAndVp, so no re-derivation here. awardVp (battle_state.h)
        // is the SAME vpAccrued/vpHexValue pair-write movement.cpp's own
        // hex-capture award uses.
        state.moralePool[size_t(attacker.side)] += morale.attackerPoolDelta;
        awardVp(state, attacker.side, morale.attackerVp);
        state.moralePool[size_t(primaryDefender.side)] += morale.defenderPoolDelta;
        awardVp(state, primaryDefender.side, morale.defenderVp);
    }

    result.ok = true;
    return result;
}

}  // namespace cwg2
