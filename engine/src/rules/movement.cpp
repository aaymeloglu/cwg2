#include "rules/movement.h"

#include <algorithm>
#include <array>
#include <queue>
#include <utility>

#include "gamedata/spread.h"

namespace cwg2 {

// Promoted to movement.h (Stage 7 Task 9) -- see that header's own citation.
const MapHex* hexAt(const ScenarioMap& map, int hexId) {
    const int col = hexId / 100;
    const int row = hexId % 100;
    if (col < 0 || col >= map.info.xsize || row < 0 || row >= map.info.ysize) return nullptr;
    const size_t idx = size_t(col) * size_t(map.info.ysize) + size_t(row);
    if (idx >= map.hexes.size()) return nullptr;
    return &map.hexes[idx];
}

// The six neighbors of (col,row), in the ORIGINAL's own direction-index
// order 0-5, matching its OWN game-logic neighbor primitive directly (NOT
// derived from the rendering geometry -- see below).
//
// FIX (Stage 7 Task 9 hex-parity reconciliation, spec-review fix round):
// the prior version of this function derived its deltas from
// `battle/hex_geometry.h`'s OWN (then-unverified) `absY` formula, on the
// assumption that gameplay adjacency must equal rendering adjacency. It
// does, but the PARITY was wrong on both sides (see hex_geometry.h's own
// corrected citation for the full reconciliation) -- this port's
// hexNeighbors used ODD-column offset; the confirmed original uses EVEN.
// Re-derived directly from the ORIGINAL's own game-logic hex-neighbor
// function instead of the rendering formula this time: `FUN_004747e0`
// (used by the rear-attack-direction lookup, the retreat-hex search, and
// artillery scatter) AND `FUN_00474650` (the movement/pathfinding
// flood-fill's OWN neighbor step, `state_FloodFillMoveRange` -- the
// function that gates canAttackHex/combat_DrlCanWeAttack's own reach test)
// -- TWO independently decompiled functions sharing a byte-identical
// 18-int lookup table (`{0,1,1,0,-1,-1, -1,0,1,1,1,0, -1,-1,0,1,0,-1}`), no
// FPU/decompiler-elision risk anywhere in either. Column delta =
// `table[dir]` (direction-index only, parity-independent); row delta =
// `table[dir + (col&1)*6 + 6]` (parity-DEPENDENT sub-table select). This
// port's own return order below is now INDEX-FAITHFUL to the original's
// own direction numbering 0-5 (not just set-equal) -- `combat.cpp`'s
// `kOppositeDir` depends on that exact ordering, corrected alongside this.
// Cross-validated against a real captured attack (combat.md's "Dyntrace
// 2026-07-11" / "6931 adjacency" sections): Radford's CavBde ends its move
// at hex 6931, immediately melees Boone's Sharpshooters at hex 7030 -- only
// legal under THIS (even-column) parity, not the prior (odd-column) one.
// Duplicated here rather than included from battle/hex_geometry.h:
// `cwg2_rules` links PUBLIC `cwg2_gamedata` ONLY (the plan's own
// library-layering rule, engine/CMakeLists.txt) and cannot depend on
// `cwg2_battle` -- kept in sync by citation, not by shared code, same as
// before. Public (movement.h, Task 8.5): orders.cpp's own
// friendly-neighbor-count supply gate needs this SAME walk.
std::array<std::pair<int, int>, 6> hexNeighbors(int col, int row) {
    if ((col & 1) == 0) {
        return {{{col, row - 1}, {col + 1, row}, {col + 1, row + 1}, {col, row + 1}, {col - 1, row + 1},
                {col - 1, row}}};
    }
    return {{{col, row - 1}, {col + 1, row - 1}, {col + 1, row}, {col, row + 1}, {col - 1, row},
            {col - 1, row - 1}}};
}

// Promoted to movement.h (Stage 10 Task 1) -- see that header's own
// citation on why this is distinct from combat.cpp's kOppositeDir.
std::optional<int> directionToward(int fromHexId, int toHexId) {
    const int fromCol = fromHexId / 100;
    const int fromRow = fromHexId % 100;
    const int toCol = toHexId / 100;
    const int toRow = toHexId % 100;
    const auto neighbors = hexNeighbors(fromCol, fromRow);
    for (int d = 0; d < 6; ++d) {
        if (neighbors[size_t(d)] == std::make_pair(toCol, toRow)) return d;
    }
    return std::nullopt;
}

// See movement.h's own citation for both of these -- public linkage (not in
// the anonymous namespace below) since combat.cpp (unitStackOf, the
// defender-slot-ordering use it had first) and turn.cpp (both, the
// reinforcement-arrival lane) need them too.
int unitStackOf(const BattleUnit& u, const SpreadTable& unitTypes) {
    const int stackCol = findColumn(unitTypes, "Stack");
    return cellIntAt(unitTypes, u.unitTypeIdx, stackCol, -1);
}

bool stackPairAllowed(int moverStack, int occStack) {
    if (moverStack < 0 || occStack < 0) return true;  // unresolved -- never gate, see movement.h
    if (occStack == 0 || moverStack == 0) return false;
    return moverStack != occStack;
}

namespace {

// state_IsEnemyOccupiedHex-equivalent (0045d950, orders.md "Stacking gate"):
// true iff `hexId` holds at least one occupant whose side differs from
// `side`. Occupants of one hex are always the same side (map_renderer.cpp's
// own comment), so the first occupant speaks for the whole stack.
bool isEnemyOccupied(const BattleState& state, int hexId, int side) {
    const std::vector<int>& occ = state.unitsAt(hexId);
    return !occ.empty() && state.units[size_t(occ[0])].side != side;
}

// The step-legality gate this task's own brief pins: an enemy-occupied hex
// is treated as NEVER a legal move destination (Task 10 owns attacking it).
// SOFTENED per spec review -- movement.h's own citation on FUN_00415420,
// the untraced alternate-cost function ordinary (non-attack-approach) moves
// route through before the ZOC/enemy checks; this port's simpler hard-block
// may not be exactly what the original does near an enemy. A friendly hex
// already at the 2-unit stacking cap is blocked regardless. A friendly hex
// holding exactly one occupant is further gated by `stackPairAllowed`
// (Stage 7 Wave 5 Task S, movement.h's own citation on the owner-ruled
// uniform wiring). Otherwise the real terrain cost applies. Returns
// kBlockedMoveCost for any blocking case.
int stepCost(const BattleState& state, const BattleUnit& unit, const SpreadTable& unitTypes,
            const ScenarioMap& map, const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
            const TransFxTable& transFx, int toHexId) {
    if (isEnemyOccupied(state, toHexId, unit.side)) return kBlockedMoveCost;
    const std::vector<int>& occ = state.unitsAt(toHexId);
    if (occ.size() >= 2) return kBlockedMoveCost;
    if (occ.size() == 1 && !stackPairAllowed(unitStackOf(unit, unitTypes),
                                              unitStackOf(state.units[size_t(occ[0])], unitTypes))) {
        return kBlockedMoveCost;
    }
    return moveCost(unit, unitTypes, map, tileInfo, terrFx, transFx, toHexId);
}

// Shared Dijkstra core for legalMoves/computeMovePath: `prev` (optional)
// receives the cheapest-path predecessor of every non-origin reached hex,
// so computeMovePath can walk it backward from `toHexId` without a second
// search.
std::unordered_map<int, int> floodFillMoveRange(const BattleState& state, int unitIdx,
                                                const SpreadTable& unitTypes, const ScenarioMap& map,
                                                const TileInfoTable& tileInfo,
                                                const TerrFxTable& terrFx, const TransFxTable& transFx,
                                                std::unordered_map<int, int>* prev) {
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    std::unordered_map<int, int> reached;
    reached[unit.hexId] = 0;

    using QItem = std::pair<int, int>;  // (cost, hexId), min-heap via greater<>
    std::priority_queue<QItem, std::vector<QItem>, std::greater<QItem>> pq;
    pq.push({0, unit.hexId});

    while (!pq.empty()) {
        const auto [cost, hexId] = pq.top();
        pq.pop();
        const auto it = reached.find(hexId);
        if (it != reached.end() && cost > it->second) continue;  // stale queue entry

        const int col = hexId / 100;
        const int row = hexId % 100;
        for (const auto& [ncol, nrow] : hexNeighbors(col, row)) {
            if (ncol < 0 || ncol >= map.info.xsize || nrow < 0 || nrow >= map.info.ysize) continue;
            const int neighborHex = ncol * 100 + nrow;
            const int c = stepCost(state, unit, unitTypes, map, tileInfo, terrFx, transFx, neighborHex);
            if (c >= kBlockedMoveCost) continue;
            const int newCost = cost + c;
            if (newCost > unit.mp) continue;  // can't afford this whole step
            const auto existing = reached.find(neighborHex);
            if (existing == reached.end() || newCost < existing->second) {
                reached[neighborHex] = newCost;
                if (prev) (*prev)[neighborHex] = hexId;
                pq.push({newCost, neighborHex});
            }
        }
    }
    return reached;
}

}  // namespace

TerrainEffectSum terrainEffectSum(const BattleUnit& unit, const SpreadTable& unitTypes,
                                  const ScenarioMap& map, const TileInfoTable& tileInfo,
                                  const TerrFxTable& terrFx, const TransFxTable& transFx, int hexId,
                                  int TerrFxRow::*field) {
    const MapHex* hex = hexAt(map, hexId);
    if (!hex) return {};

    const auto mask = effectiveTerrFxMask(*hex, tileInfo);
    if (!mask) return {};
    const std::vector<int> terrainIds = terrFxIdsForMask(*mask, transFx);
    if (terrainIds.empty()) return {};

    if (unit.unitTypeIdx < 0) return {};
    const int classCol = findColumn(unitTypes, "Class");
    const int unitClass = cellIntAt(unitTypes, unit.unitTypeIdx, classCol, -1);
    if (unitClass < 0) return {};

    // SUM every decomposed bit's own `field` value (this branch only runs on
    // the tier-2 fallback -- terrFxIdsForMask's own citation: a real
    // combo, e.g. a bridge, resolves via ONE direct id and never reaches
    // this loop at all). Only reached for an UNAUTHORED multi-bit
    // combination the original never gave its own TRANSFX.TXT row.
    //
    // T15 DEFERRED ITEM (spec-review round 2, calibrated read -- grep for
    // this on the Task 15 "VERIFY/placeholder marker" sweep): re/export/
    // decomp's 004149e0_FUN_004149e0.c/00414b30_FUN_00414b30.c trace shows
    // the running-sum pattern (`_DAT_xxx = _DAT_xxx + in_stack_xxx`)
    // clearly for MOST of the 25-field terrain-effects record, but Move
    // itself (+0x10) is the ONE field that does NOT follow it in EITHER
    // accumulator: FUN_004149e0 writes it as `new = fieldA + fieldB` (not
    // `+=`) where fieldB reads a stack slot outside the 25-field record's
    // own byte range (a separate context, not re-derivable from this pass's
    // read); FUN_00414b30 gates it behind a conditional (`class==
    // formation-match && value!=0 && value!=0x378`) with a flat-+2
    // fallback -- and 0x378 (888 decimal) suspiciously equals TERRFX.TXT's
    // own Abatis-row "Contig?" value (888), which would mean even the
    // FIELD attribution in this read may be imprecise, not just the
    // combination rule. Net: the evidence LEANS AGAINST simple summation
    // for Move specifically, even though summation is well-evidenced for
    // the record's other 24 fields. SUM is this port's interim, chosen as
    // the best-evidenced reading available without deeper tracing, NOT a
    // claim of code-exactness (applies equally to the Form/DigIn/Rest
    // fields Task 8.5 added -- no field-specific evidence contradicts SUM
    // for those, but none confirms it either; the common single-terrain-id
    // case, the overwhelming majority of real hexes, is unaffected either
    // way). Named follow-up for whoever picks this up: (1) a register-level
    // (not decompiler-text) disassembly pass on FUN_00414b30's
    // in_stack_0x78/0x378 branch to settle the real Move combination rule;
    // (2) a Task 15 live-session check: move a unit onto a real
    // Grass+Stream (or similar unauthored-combo) hex and compare the MP
    // actually spent against this port's summed value. A single hex with
    // only one set bit (the overwhelming common case -- plain, unmodified
    // terrain) is unaffected either way: it reduces to exactly one row,
    // byte-for-byte the same result any combination rule gives.
    TerrainEffectSum out;
    for (const int terrainId : terrainIds) {
        const TerrFxRow* row = terrFx.find(terrainId, unitClass, unit.formation);
        if (!row) return {};  // never invent a missing row's cost
        out.total += row->*field;
    }
    out.resolved = true;
    return out;
}

int moveCost(const BattleUnit& unit, const SpreadTable& unitTypes, const ScenarioMap& map,
            const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx,
            int toHexId) {
    const TerrainEffectSum s =
        terrainEffectSum(unit, unitTypes, map, tileInfo, terrFx, transFx, toHexId, &TerrFxRow::move);
    if (!s.resolved) return kBlockedMoveCost;

    // The FINAL total must be STRICTLY positive -- 0045e900/0045c1e0's own
    // callers gate on `0 < cost`, not `0 <= cost` (spec-review fix round,
    // corpus-verified: every "Unlimbered" artillery formation row carries
    // Move==0 even on plain Grass; treating 0 as free would let deployed
    // artillery move for nothing). Also catches TERRFX.TXT id 13/River's
    // real Move=-50 outlier (movement.h's own citation) -- both a zero and
    // a negative total mean "not enterable by ordinary movement" here. This
    // gate is Move-SPECIFIC (terrainEffectSum's own citation: it doesn't
    // apply the gate itself, since 0 is a legal reading for Form/DigIn/Rest).
    return s.total > 0 ? s.total : kBlockedMoveCost;
}

std::unordered_map<int, int> legalMoves(const BattleState& state, int unitIdx,
                                        const SpreadTable& unitTypes, const ScenarioMap& map,
                                        const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                        const TransFxTable& transFx) {
    return floodFillMoveRange(state, unitIdx, unitTypes, map, tileInfo, terrFx, transFx, nullptr);
}

std::vector<int> computeMovePath(const BattleState& state, int unitIdx, const SpreadTable& unitTypes,
                                 const ScenarioMap& map, const TileInfoTable& tileInfo,
                                 const TerrFxTable& terrFx, const TransFxTable& transFx, int toHexId) {
    std::unordered_map<int, int> prev;
    const std::unordered_map<int, int> reached =
        floodFillMoveRange(state, unitIdx, unitTypes, map, tileInfo, terrFx, transFx, &prev);
    if (reached.find(toHexId) == reached.end()) return {};

    std::vector<int> path;
    int cur = toHexId;
    const int originHex = state.units[size_t(unitIdx)].hexId;
    while (cur != originHex) {
        path.push_back(cur);
        const auto it = prev.find(cur);
        if (it == prev.end()) break;  // shouldn't happen if reached.find succeeded above
        cur = it->second;
    }
    std::reverse(path.begin(), path.end());
    return path;
}

bool UndoStack::undoLast(BattleState& state) {
    if (entries_.empty()) return false;
    UndoEntry entry = std::move(entries_.back());
    entries_.pop_back();

    if (entry.unitIdx < 0 || size_t(entry.unitIdx) >= state.units.size()) return true;
    // moveUnit first (keeps unitsByHex_ coherent), THEN the plain struct
    // assignment restores every other field (mp, formation, men, ...);
    // hexId gets overwritten again with the same value moveUnit already set.
    if (state.units[size_t(entry.unitIdx)].hexId != entry.before.hexId)
        state.moveUnit(entry.unitIdx, entry.before.hexId);
    state.units[size_t(entry.unitIdx)] = entry.before;

    // Roll back the VP-point award(s) this action made (Task 12) before the
    // vpOwner flips, so a captured-VP-hex move undoes cleanly.
    state.vpAccrued = entry.vpAccruedBefore;
    state.vpHexValue = entry.vpHexValueBefore;

    for (const auto& [hexId, prevOwner] : entry.vpOwnerBefore) {
        if (prevOwner)
            state.vpOwner[hexId] = *prevOwner;
        else
            state.vpOwner.erase(hexId);
    }
    return true;
}

OrderResult executeMove(BattleState& state, int unitIdx, int toHexId, const SpreadTable& unitTypes,
                        const ScenarioMap& map, const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                        const TransFxTable& transFx, UndoStack* undo) {
    if (unitIdx < 0 || size_t(unitIdx) >= state.units.size())
        return {false, ""};

    const std::vector<int> path =
        computeMovePath(state, unitIdx, unitTypes, map, tileInfo, terrFx, transFx, toHexId);
    if (path.empty()) {
        // orders.md "Legality": state_ValidateMoveOrder plays the "No, sir"
        // rejection voice on ANY failure (no path, insufficient MP,
        // stacking/enemy block) -- this port's own audio plumbing doesn't
        // exist yet (Stage 6 Task 8 research: no AppContext SFX field, no
        // one-shot sound player anywhere in engine/src/ -- MusicPlayer is
        // loop-only), so the rejection is silent + this reason string for
        // the message strip, matching this task's own brief ("if
        // unmappable, comment + silent").
        return {false, "No path"};
    }

    UndoEntry entry;
    entry.unitIdx = unitIdx;
    entry.before = state.units[size_t(unitIdx)];
    entry.vpAccruedBefore = state.vpAccrued;
    entry.vpHexValueBefore = state.vpHexValue;

    BattleUnit unit = state.units[size_t(unitIdx)];  // working copy; committed via moveUnit at the end
    for (const int stepHex : path) {
        const int cost = moveCost(unit, unitTypes, map, tileInfo, terrFx, transFx, stepHex);
        unit.mp -= cost;
        // state_ExecuteMoveOrder's VP-hex-ownership writer: unconditional,
        // immediate, every stepped-into hex, no message (orders.md "MOVE
        // EXECUTOR").
        const auto it = state.vpOwner.find(stepHex);
        const bool alreadyOurs = it != state.vpOwner.end() && it->second == unit.side;
        entry.vpOwnerBefore.emplace_back(stepHex, it == state.vpOwner.end()
                                                      ? std::optional<int>()
                                                      : std::optional<int>(it->second));
        state.vpOwner[stepHex] = unit.side;

        // Stage 6 Task 12 -- the VP-POINT award on the CAPTURE EVENT
        // (input_ApplyOrgCaptureCommand, 0044cfa0). Fires only when
        // ownership actually FLIPS to this side (`!alreadyOurs`): re-entering
        // a hex this side already holds is not a fresh capture, so it earns
        // nothing (state.md's capture-driven, no-passive-tick model -- this
        // is what stops a unit from farming a hex it sits on). The award is
        // the hex's own .MHX field-8 per-side value (MapHex::list8[side]);
        // non-VP hexes carry list8 == {0,0} (99.6% of the corpus), so the
        // award self-gates to VP hexes without a separate "is this an org
        // marker" test. Added to BOTH accumulators in the same step, exactly
        // as the writer does (state.vpAccrued == g_BattleVpBySide,
        // state.vpHexValue == g_VpHexValueBySide; battle_state.h's own
        // citations). Sign is NOT clamped: mhx.md documents genuine negative
        // field-8 entries and the original writer's `+=` is unconditional --
        // a penalty hex subtracts, faithfully.
        if (!alreadyOurs) {
            if (const MapHex* h = hexAt(map, stepHex)) {
                if (unit.side >= 0 && size_t(unit.side) < h->list8.size()) {
                    const size_t s = size_t(unit.side);
                    state.vpAccrued[s] += h->list8[s];
                    state.vpHexValue[s] += h->list8[s];
                }
            }
        }
    }

    state.units[size_t(unitIdx)].mp = unit.mp;
    state.moveUnit(unitIdx, toHexId);
    // BattleUnit::movedThisHalf's own citation (battle_state.h, Task 8.5):
    // gates the end-turn bulk-resupply pass.
    state.units[size_t(unitIdx)].movedThisHalf = true;
    // A unit that MOVES clears its dug-in state (Stage 6 playtest pass 5 item 4):
    // input_ApplyMoveCommand (0044d4e0:22) writes `dugInFlags = 0` on the moved
    // unit -- entrenchment does not survive relocation. Both the shovel marker
    // (map_renderer.cpp keys off BattleUnit::dugIn) and the Prepared-cover
    // firepower term (combat.cpp firePowerCore) follow this flag, so clearing it
    // here un-digs the mover for both. The pre-move value is preserved in
    // `entry.before` above, so an undo restores dug-in along with the position.
    state.units[size_t(unitIdx)].dugIn = false;
    // BattleUnit::outcomeCode's own citation (battle_state.h): the original
    // never lets a routed (outcomeCode==2) unit reach here at all --
    // state_ValidateMoveOrder (0045bd70:30) hard-blocks the move outright,
    // and the only clear is a separate, unported player Rally action (GH
    // issue #20). This port has neither the block nor the Rally command, so
    // a completed move is this port's own compensating signal that the unit
    // is no longer fleeing -- clearing it here keeps the render pose (which
    // reads this field) a strict subset of what the original could ever
    // show: a unit the port lets march is never also drawn routed.
    state.units[size_t(unitIdx)].outcomeCode = 0;

    if (undo) undo->push(std::move(entry));
    return {true, ""};
}

}  // namespace cwg2
