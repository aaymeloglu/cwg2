#include "rules/combat.h"

#include <algorithm>
#include <array>
#include <optional>
#include <vector>

#include "rules/movement.h"
#include "rules/movement_internal.h"  // detail::hexColRow

// The retreat resolver family: retreatHexAdmits (004dca30), findRetreatHex
// (0048a490), resolveRetreatOrDestroy (00498be0) and resolveMoraleOutcome (the
// wrappers' slot-outcome orchestration). Declarations are in combat.h.
namespace cwg2 {

bool retreatHexAdmits(const BattleState& state, int unitIdx, int hexId, const SpreadTable& unitTypes,
                      const ScenarioMap& map, const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                      const TransFxTable& transFx) {
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    const std::vector<int>& occupants = state.unitsAt(hexId);
    if (occupants.size() >= 2) return false;  // 4dcaa5
    if (occupants.size() == 1) {
        if (occupants[0] == unitIdx) return true;  // 4dcae8..4dcaf4: before any terrain test
        const BattleUnit& occupant = state.units[size_t(occupants[0])];
        if (occupant.side != unit.side) return false;  // 4dcb05
        if (!stackPairAllowed(unitStackOf(unit, unitTypes), unitStackOf(occupant, unitTypes))) return false;
    }
    return retreatAdmits(unit, unitTypes, map, tileInfo, terrFx, transFx, hexId);  // 00415680(..., 1, 0)
}

std::optional<int> findRetreatHex(const BattleState& state, int unitIdx, int awayFromHex,
                                  const SpreadTable& unitTypes, const ScenarioMap& map,
                                  const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                  const TransFxTable& transFx) {
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    const auto [col, row] = detail::hexColRow(unit.hexId);
    const auto [awayCol, awayRow] = detail::hexColRow(awayFromHex);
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
            // #37: [RE 0048a490 -> 004dca30 -> 00415680(flag 1)] candidate terrain
            // admission is the Flee rule, never ordinary Move/road/climb cost.
            const bool passable = retreatAdmits(unit, unitTypes, map, tileInfo, terrFx, transFx, nhex);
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

    // Trapped: destroy in place. The destroyed-vs-surrendered presentation
    // selector is RESOLVED (00498be0's adjacency test 004748a0; ported in
    // battle_screen.cpp's trapped-notice block, which keys off this result's
    // `destroyed` flag). This rules layer tallies both into
    // state.losses.eliminated (the live replacement for the whole dead
    // surrender/desertion family per Task 9b's own confirmation).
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
                                         const TileInfoTable& tileInfo, const ScenarioMap& map, bool coverRearState) {
    const MoraleOutcome rout = routCheck(state, unitIdx, opponentIdx, unitTypes);
    const MoraleOutcome outcome = rout == MoraleOutcome::kStandFast
                                      ? retreatCheck(state, unitIdx, opponentIdx, unitTypes, weapons, terrFx,
                                                    transFx, tileInfo, map, coverRearState)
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

}  // namespace cwg2
