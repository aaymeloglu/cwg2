#include "rules/combat.h"

#include <algorithm>
#include <cmath>

#include "gamedata/roster.h"

namespace cwg2 {

namespace {

// Opposite-direction table for hexNeighbors' own fixed 6-slot layout
// {N, S, NE-ish, SE-ish, NW-ish, SW-ish} (movement.cpp's own citation: the
// SAME shape regardless of column parity, just a different row offset per
// diagonal). N<->S, NE<->SW, SE<->NW.
constexpr std::array<int, 6> kOppositeDir = {1, 0, 5, 4, 3, 2};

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

// hexId = col*100+row (movement.cpp's own established convention -- rules/
// has no shared decoder, `cwg2_rules` links `cwg2_gamedata` ONLY and can't
// reach battle/hex_geometry.h's HexGeometry).
int colOf(int hexId) { return hexId / 100; }
int rowOf(int hexId) { return hexId % 100; }

}  // namespace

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

OrderResult canAttackHex(const BattleState& state, int attackerIdx, int targetHexId,
                         const SpreadTable& unitTypes, const SpreadTable& weapons, const ScenarioMap& map) {
    (void)map;
    if (attackerIdx < 0 || size_t(attackerIdx) >= state.units.size()) return {false, ""};
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    if (attacker.side != state.currentSide) return {false, ""};
    if (attacker.fired) return {false, "This unit has already fired"};
    if (attacker.supply <= 0) return {false, "Out of supply"};

    const std::vector<int>& occupants = state.unitsAt(targetHexId);
    if (occupants.empty()) return {false, ""};
    if (state.units[size_t(occupants[0])].side == attacker.side) return {false, ""};

    // combat_DrlCanWeAttack's own adjacency/range probe is a
    // state_ComputeMovePath-based reachability walk (this file's own
    // header citation) -- this port substitutes a simple hex-distance bound
    // keyed off the attacker's own WEAPON.TXT "Range" column (the SAME
    // named column the dispatch-key/severity/firepower-total functions all
    // read), a documented simplification, not a literal port.
    const int range = weaponIntCol(attacker, weapons, "Range", 0);
    const int fromCol = colOf(attacker.hexId);
    const int fromRow = rowOf(attacker.hexId);
    const int toCol = colOf(targetHexId);
    const int toRow = rowOf(targetHexId);
    if (range <= 0) {
        // Melee: exact adjacency only.
        if (hexDirection(fromCol, fromRow, toCol, toRow) < 0)
            return {false, "Sir, there is no chance of attacking that enemy at this range."};
        return {true, ""};
    }
    // Ranged: a generous hex-distance bound (axial-ish, using the staggered
    // grid's own column/row deltas) scaled by the weapon's own Range value --
    // NOT the original's exact min/max-range-column pair (unpinned, combat.md's
    // own "unexplored g_WeaponTable columns" note).
    const int colDelta = std::abs(toCol - fromCol);
    const int rowDelta = std::abs(toRow - fromRow);
    const int dist = std::max(colDelta, rowDelta + colDelta / 2);
    if (dist > range + 1) return {false, "Sir, there is no chance of attacking that enemy at this range."};
    (void)unitTypes;
    return {true, ""};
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

int attackFirePowerTotal(const BattleState& state, int attackerIdx, int defenderIdx,
                         const SpreadTable& unitTypes, const SpreadTable& weapons, const TerrFxTable& terrFx,
                         const TransFxTable& transFx, const TileInfoTable& tileInfo, const ScenarioMap& map,
                         bool rearAttack, Rng& rng) {
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    if (attacker.supply == 0) return 0;

    // term1 -- FUN_00466190's "morale-ish" term (non-autoplay branch, the
    // only one relevant to human hotseat play): (stat8 + bias) * 0.01. Bias
    // (_DAT_004ea368) not raw-PE-verified this pass -- 0.0 (no-op) pending a
    // fidelity pass, per this file's own header citation.
    const double term1 = (attacker.stat8 + 0.0) * 0.01;

    // term2 -- FUN_00466220's cover term, the SAME cover*scale+bias shape as
    // combat_FireEstimateElevationFactor (reusing its own confirmed bias,
    // 1.0; the scale constant is NOT confirmed identical to the elevation
    // factor's own 0.1 -- reused by analogy, flagged). Gated on `rearAttack`
    // (the SAME flag combat_DrlCheckRearAttack produces, per this function's
    // own FUN_00427900-read citation) and the ATTACKER's own dugIn state at
    // its own hex.
    const bool preparedCover = !rearAttack && attacker.dugIn;
    const TerrainEffectSum coverSum = terrainEffectSum(
        attacker, unitTypes, map, tileInfo, terrFx, transFx, attacker.hexId,
        preparedCover ? &TerrFxRow::coverPrepared : &TerrFxRow::coverNatural);
    const double term2 = (coverSum.resolved ? coverSum.total : 0) * 0.1 + 1.0;

    // term3 -- FUN_00466350's weapon-power term, param_3==0 branch only
    // (attackFirePowerTotal's own call site always passes 0): short-range
    // (Range<=1) reads the weapon's own "Power" column * 0.01; long-range
    // uses the SAME column as a floor rather than the per-distance-band
    // accuracy array (unported -- combat.md's own "unexplored g_WeaponTable
    // columns" note).
    const double term3 = weaponIntCol(attacker, weapons, "Power", 0) * 0.01;

    // term4 -- the ALREADY-PINNED elevation factor (combat.md "Fire
    // estimate" section): heightDelta between the attacker's and defender's
    // hexes. No per-hex elevation grid exists in gamedata/ yet (combat.md:
    // "no per-hex terrain-HEIGHT source exists in gamedata/ yet") -- defaults
    // to the flat/no-op reading (heightDelta==0, factor==1.0) rather than
    // inventing a grid, same posture formula.h's moraleCheckValue takes for
    // the same missing input. `defenderIdx` is kept in the signature (used
    // by term2's own weaponIndirect-adjacent reads elsewhere in this family)
    // even though this specific term doesn't read it yet.
    const int attackerWeaponRange = weaponIntCol(attacker, weapons, "Range", 0);
    (void)defenderIdx;
    const double term4 = 1.0;

    // term5 -- FUN_00466590's "defenses this turn" fatigue discount. No
    // per-attack defense-count tracking exists in BattleState yet (a
    // fidelity-pass gap) -- defaults to the no-discount reading (0 defenses
    // this turn).
    const double term5 = 1.0;

    int strength = organizationStrength(attacker.stat7, attacker.stat8, attacker.origMen);
    // mounted/dismounted and long-range strength scale-ups: constants not
    // raw-PE-verified this pass, treated as no-op (1.0) pending a fidelity
    // pass rather than guessed.
    (void)attackerWeaponRange;

    double rngTerm = 1.0;  // elevGate not independently traced to a real trigger this pass -- off by default.

    double firePowerD = strength * term5 * rngTerm * term4 * term2 * term3 * term1;
    (void)rng;  // seam kept for when elevGate's real trigger is pinned.

    int firePower = roundHalfAway(firePowerD);
    firePower = std::clamp(firePower, 0, 0x26ac);
    return firePower;
}

double attackSeverity(const BattleState& state, int defenderIdx, int attackerIdx, int firePower,
                      const SpreadTable& unitTypes, const SpreadTable& weapons, const TerrFxTable& terrFx,
                      const TransFxTable& transFx, const TileInfoTable& tileInfo, const ScenarioMap& map) {
    const BattleUnit& defender = state.units[size_t(defenderIdx)];
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];

    // Cover gate: this port's own confirmed-call-site reading (param_5=1 on
    // the one grepped call site) disqualifies Prepared cover unconditionally
    // -- see this function's own header citation, combat.md's "One
    // un-widened thread" STOP note.
    const TerrainEffectSum coverSum = terrainEffectSum(defender, unitTypes, map, tileInfo, terrFx, transFx,
                                                       defender.hexId, &TerrFxRow::coverNatural);
    int cover = coverSum.resolved ? coverSum.total : 0;
    cover = std::min(cover, 10);

    // WEAPON[attacker].+0x90 == 1 gates cover to 0 -- this port reads
    // "Indirect?" (the column immediately following "Range" in WEAPON.TXT's
    // own header, a plausible but NOT independently confirmed +0x90
    // identity -- flagged).
    const bool weaponIndirect = weaponIntCol(attacker, weapons, "Indirect?", 0) == 1;
    if (weaponIndirect && cover > 0) cover = 0;

    const double strengthDefender = std::max(1, organizationStrength(defender.stat7, defender.stat8, defender.origMen));
    const double strengthAttacker = organizationStrength(attacker.stat7, attacker.stat8, attacker.origMen);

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
    double scale = 1.0;
    if (excluded) {
        scale = (ratio + 2.0) * 0.25;
        if (scale > 3.0) scale = 3.0;
    } else if (attackerClass == 1 || attackerClass == 5) {
        scale = (ratio + 2.0) * 0.25;
        if (scale > 3.0) scale = 3.0;
        if (scale > 1.0) scale *= 0.75;
    }

    // Supply-tier term: DAT_004ec18c's own "==3" gate has no named source in
    // rules/ yet -- always the default (1.0) reading.
    const double local10 = 1.0;

    double severity = local10 * scale * (severity1 * 0.0001);

    // weaponTypeFlag: derived from the attacker's own Range column, matching
    // the dispatch-key family this same value already selects among (0=
    // melee, 1=medium, 2=long-range/artillery) -- combat.md's real caller-
    // supplied param wasn't traced to its own exact source this pass.
    const int weaponTypeFlag = attackerRange <= 0 ? 0 : (attackerRange == 1 ? 1 : 2);
    if (weaponTypeFlag == 1) severity *= 1.25;
    if (weaponTypeFlag == 2) severity *= 1.5;
    if (defenderRange > 1 && (attackerClass == 1 || attackerClass == 5)) severity *= 1.1;
    if (attackerClass == 3) severity *= 1.25;
    if (attackerRange > 1 && defenderRange > 1) severity *= 1.5;

    severity = std::min(severity, 0.5);
    return std::max(severity, 0.0);
}

CasualtyResult applyCasualtySeverity(BattleState& state, int unitIdx, double severity, bool isAttackerRole,
                                     int* roleCasualties, int arrivalHexOrSentinel, bool rearAttack, Rng& rng) {
    BattleUnit& unit = state.units[size_t(unitIdx)];
    const int strength = organizationStrength(unit.stat7, unit.stat8, unit.origMen);
    int menKilled = roundHalfAway(strength * severity);
    if (menKilled == 0 && strength > 1) menKilled = 1;
    menKilled = std::min(menKilled, unit.men);

    if (roleCasualties) *roleCasualties += menKilled;
    unit.men = std::max(0, unit.men - menKilled);
    if (isAttackerRole) state.losses.wounded[0] += 0;  // no-op, keeps role param used for readability at call sites

    const int killed = roundHalfAway(menKilled * 0.333333);
    const int wounded = roundHalfAway(menKilled * 0.666667);
    state.losses.killed[size_t(unit.side)] += killed;
    state.losses.wounded[size_t(unit.side)] += wounded;

    CasualtyResult result;
    result.menKilled = menKilled;
    if ((arrivalHexOrSentinel == 0 || arrivalHexOrSentinel == 99999) && menKilled > 0) {
        result.leaderRolled = rollLeaderCasualty(state, unitIdx, severity, rearAttack, rng);
    }
    return result;
}

bool rollLeaderCasualty(BattleState& state, int unitIdx, double severity, bool rearAttack, Rng& rng) {
    BattleUnit& unit = state.units[size_t(unitIdx)];
    if (unit.leaderIdx < 0 || size_t(unit.leaderIdx) >= state.leaders.size()) return false;

    const int strength = organizationStrength(unit.stat7, unit.stat8, unit.origMen);
    double pctWound = (strength * 3.0 + 1500.0) * (1.0 / 6000.0) * severity;
    if (rearAttack) pctWound += 0.05;
    // class==4 (HQ) halves the chance -- combat.md's own citation.
    if (unit.unitTypeIdx >= 0) {
        // unitClassOf needs a SpreadTable; rollLeaderCasualty's own signature
        // (combat.h) deliberately doesn't take one -- the HQ halving is a
        // precision refinement this port defers rather than adds a table
        // param this deep in the call chain for one conditional; flagged.
    }
    pctWound = std::round(pctWound * 100.0);
    pctWound = std::clamp(pctWound, 0.0, 100.0);

    const int roll = rng.roll(0, 99);
    if (double(roll) >= pctWound) return false;

    LeaderState& leader = state.leaders[size_t(unit.leaderIdx)];
    const int dmg = rng.roll(0, 129);
    leader.health = std::max(0, leader.health - dmg);
    if (leader.health == 0)
        state.losses.leadersKilled[size_t(unit.side)]++;
    else
        state.losses.leadersWounded[size_t(unit.side)]++;
    return true;
}

double calcAttackNumber(const BattleState& state, int unitIdx, int opponentIdx, const SpreadTable& unitTypes,
                        const SpreadTable& weapons, const TerrFxTable& terrFx, bool indirectFire) {
    (void)terrFx;
    (void)unitTypes;
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    const BattleUnit& opponent = state.units[size_t(opponentIdx)];
    (void)opponent;
    (void)weapons;
    (void)indirectFire;
    // friendlyCount = unit.stat8 + 0 (param_5, always 0 at combat_DrlRetreatCheck's
    // own call site per combat.md's own pin).
    const double friendlyCount = unit.stat8;
    // leaderTable stat: state.leaders' own health, per combat.md's own
    // "leaderTable stat" citation -- a plausible reading (leader condition
    // feeds into how hard a unit can press an attack), not independently
    // confirmed which g_LeaderTable column this pass means.
    const double leaderStat = (unit.leaderIdx >= 0 && size_t(unit.leaderIdx) < state.leaders.size())
                                  ? state.leaders[size_t(unit.leaderIdx)].health
                                  : 0.0;
    // terrainEffects.+0x38 and the elevation delta: no per-hex height source
    // exists in gamedata/ yet (the SAME gap formula.h's moraleCheckValue
    // documents) -- both default to 0, and indirectFire's own zeroing is
    // therefore already the no-op case.
    const double terrainTerm = 0.0;
    const double elevationDelta = 0.0;
    double attackNumber = ((friendlyCount * 4.0 + leaderStat) * 0.2 - terrainTerm - std::abs(elevationDelta)) * 0.02;
    return attackNumber;
}

MoraleOutcome routCheck(const BattleState& state, int unitIdx, int opponentIdx, const SpreadTable& unitTypes) {
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    const BattleUnit& opponent = state.units[size_t(opponentIdx)];

    // "+0x70/+0x74 hasn't dropped from its recent high-water mark" -- no
    // per-unit high-water-mark tracking exists in BattleState (an
    // additional bit of state the dead engine's own on-board struct carried
    // that this port hasn't added) -- treated as "hasn't dropped" (the
    // no-rout-from-this-gate reading) unconditionally, a documented
    // simplification.
    (void)unit;

    const int unitClass = unitClassOf(unit, unitTypes);
    if (unitClass == 0xb || unitClass == 0xc) return MoraleOutcome::kStandFast;  // excluded classes

    const int strengthOpponent = organizationStrength(opponent.stat7, opponent.stat8, opponent.origMen);
    // FUN_004694d0(unit.currentHex): an org-density/support read this port
    // has no ported source for -- defaults to 1 (neutral denominator) rather
    // than inventing a number, matching this file's own "never invent"
    // posture elsewhere.
    const double support = 1.0;
    if (strengthOpponent / support <= 4.0) return MoraleOutcome::kStandFast;
    return MoraleOutcome::kRout;
}

MoraleOutcome retreatCheck(const BattleState& state, int unitIdx, int opponentIdx, const SpreadTable& unitTypes,
                           const SpreadTable& weapons, const TerrFxTable& terrFx) {
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    if (unit.stat7 < 2 || unit.stat9 < 2 || unit.stat8 < 2) return MoraleOutcome::kRout;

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

    double routConstant = routMod + 0.85;
    double retreatConstant = retreatMod + 1.15;
    // outcome code (+0xac) != 2 check: this port reads it as "not already
    // marked rout" via a state this port doesn't track per-unit yet
    // (bounded, same class of gap as routCheck's own high-water-mark note)
    // -- treated as true (not already rout) unconditionally.
    if (unit.supply < 1) {
        routConstant += 0.05;
        retreatConstant += 0.05;
    }

    const double attackNumber = calcAttackNumber(state, unitIdx, opponentIdx, unitTypes, weapons, terrFx, false);
    if (attackNumber >= retreatConstant) return MoraleOutcome::kStandFast;

    // The further FP-ratio/org-strength-ratio threshold checks against
    // routConstant are shape-read, not walked branch-by-branch (combat.md's
    // own citation) -- this port's own reading: below retreatConstant but
    // at/above routConstant retreats, further below routs.
    if (attackNumber >= routConstant) return MoraleOutcome::kRetreat;
    return MoraleOutcome::kRout;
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

        const auto neighbors = hexNeighbors(item.col, item.row);
        for (int d = 0; d < 6; ++d) {
            if (item.ring == 0 && d == facingDir) continue;  // skip the direction facing the attacker
            const auto [ncol, nrow] = neighbors[size_t(d)];
            if (ncol < 0 || ncol >= map.info.xsize || nrow < 0 || nrow >= map.info.ysize) continue;
            const int nhex = ncol * 100 + nrow;
            if (std::find(visited.begin(), visited.end(), nhex) != visited.end()) continue;
            visited.push_back(nhex);

            const std::vector<int>& occ = state.unitsAt(nhex);
            const int cost = moveCost(unit, unitTypes, map, tileInfo, terrFx, transFx, nhex);
            const bool passable = cost < kBlockedMoveCost;
            if (occ.empty() && passable) return nhex;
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
        return result;
    }
    if (!trapped && outcome == MoraleOutcome::kRout) {
        // A legal hex exists but the outcome is a full rout: this port's
        // own reading treats it the same as a retreat (move to the hex) --
        // combat.md's own note that this specific branch "isn't fully
        // walked this pass" leaves the exact original behavior open.
        unit.attackedFromDir = {};
        state.moveUnit(unitIdx, *hex);
        result.retreated = true;
        return result;
    }

    // Trapped: destroy in place. combat.md's own OPEN item (the destroyed-
    // vs-surrendered branch selector) means this port always reports/tallies
    // "destroyed" (state.losses.eliminated, the live replacement for the
    // whole dead surrender/desertion family per Task 9b's own confirmation).
    state.losses.eliminated[size_t(unit.side)] += unit.men;
    unit.men = 0;
    result.destroyed = true;
    return result;
}

AttackResult resolveAttack(BattleState& state, int attackerIdx, int targetHexId, const SpreadTable& unitTypes,
                           const SpreadTable& weapons, const TerrFxTable& terrFx, const TransFxTable& transFx,
                           const TileInfoTable& tileInfo, const ScenarioMap& map, Rng& rng, UndoStack* undo) {
    AttackResult result;
    const OrderResult legality = canAttackHex(state, attackerIdx, targetHexId, unitTypes, weapons, map);
    if (!legality.ok) {
        result.reason = legality.reason;
        return result;
    }

    // gameplay.md §5: attacks cannot be undone -- clears whatever the player
    // had queued, matching input_BuildAttackCommand's own non-undoable stamp
    // (combat.md's Dyntrace 2026-07-11 section).
    if (undo) undo->clear();

    const int attackerHexAtStart = state.units[size_t(attackerIdx)].hexId;
    result.rearAttack = checkRearAttack(state, attackerIdx, targetHexId, weapons);

    const std::vector<int> defenders = state.unitsAt(targetHexId);  // snapshot -- unitsAt may mutate underneath
    for (int defenderIdx : defenders) {
        if (state.units[size_t(defenderIdx)].men <= 0) continue;
        const int fp = attackFirePowerTotal(state, attackerIdx, defenderIdx, unitTypes, weapons, terrFx, transFx,
                                            tileInfo, map, result.rearAttack, rng);
        result.firePower = fp;
        const double severity = attackSeverity(state, defenderIdx, attackerIdx, fp, unitTypes, weapons, terrFx,
                                               transFx, tileInfo, map);
        const CasualtyResult cas = applyCasualtySeverity(state, defenderIdx, severity, /*isAttackerRole=*/false,
                                                         &result.defenderCasualties, 0, result.rearAttack, rng);
        if (cas.leaderRolled) result.leadersCasualty++;

        if (state.units[size_t(defenderIdx)].men > 0) {
            const MoraleOutcome rout = routCheck(state, defenderIdx, attackerIdx, unitTypes);
            const MoraleOutcome outcome = rout == MoraleOutcome::kStandFast
                                              ? retreatCheck(state, defenderIdx, attackerIdx, unitTypes, weapons, terrFx)
                                              : rout;
            const RetreatResolution retreat = resolveRetreatOrDestroy(
                state, defenderIdx, attackerHexAtStart, outcome, unitTypes, map, tileInfo, terrFx, transFx);
            result.defenderRetreated = result.defenderRetreated || retreat.retreated;
            result.defenderDestroyed = result.defenderDestroyed || retreat.destroyed;
        } else {
            state.losses.eliminated[size_t(state.units[size_t(defenderIdx)].side)] += 0;  // already tallied above
            result.defenderDestroyed = true;
        }
    }

    // Return-fire round: every wrapper EXCEPT the medium-range one
    // (0048dee0, weapon Range==1) per this file's own header citation.
    const int attackerRange = weaponIntCol(state.units[size_t(attackerIdx)], weapons, "Range", 0);
    if (attackerRange != 1 && !defenders.empty() && state.units[size_t(defenders[0])].men > 0) {
        const int shooterIdx = defenders[0];
        const int fp = attackFirePowerTotal(state, shooterIdx, attackerIdx, unitTypes, weapons, terrFx, transFx,
                                            tileInfo, map, result.rearAttack, rng);
        const double severity = attackSeverity(state, attackerIdx, shooterIdx, fp, unitTypes, weapons, terrFx,
                                               transFx, tileInfo, map);
        const CasualtyResult cas = applyCasualtySeverity(state, attackerIdx, severity, /*isAttackerRole=*/true,
                                                         &result.attackerCasualties, 0, result.rearAttack, rng);
        if (cas.leaderRolled) result.leadersCasualty++;
    }

    BattleUnit& attacker = state.units[size_t(attackerIdx)];
    attacker.fired = true;
    attacker.movedThisHalf = true;
    result.ok = true;
    return result;
}

}  // namespace cwg2
