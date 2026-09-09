#include "rules/movement.h"

#include <algorithm>
#include <array>
#include <queue>
#include <utility>

#include "gamedata/spread.h"

namespace cwg2 {

namespace {

// hexId -> (col, row), the col*100+row encoding every reader in this
// codebase shares (map.cpp's own column-major storage). Stage 10 Task 2
// quality-ledger fold S10-1: this exact `id/100, id%100` pair was hand-
// rolled independently at THREE sites in this file (hexAt, directionToward,
// and floodFillMoveRange's per-hex neighbor walk) -- one helper now,
// matching the project's DRY directive.
std::pair<int, int> hexColRow(int hexId) { return {hexId / 100, hexId % 100}; }

// UNITTYPE.TXT "Class" column resolution for `unit` (Stage 10 Task 2
// quality fold): hand-rolled twice in this file before this pass
// (terrainEffectSum's own seed-class lookup, moveCost's road-override
// class lookup) -- one helper now. combat.h's own `unitClassOf` can't be
// reused here: combat.h includes movement.h, not the reverse (a real
// library-layering constraint, not an oversight). -1 (never a real class)
// when the unit's type index itself hasn't resolved, matching every other
// unresolved-lookup sentinel in this file.
int resolveUnitClass(const BattleUnit& unit, const SpreadTable& unitTypes) {
    if (unit.unitTypeIdx < 0) return -1;
    const int classCol = findColumn(unitTypes, "Class");
    return cellIntAt(unitTypes, unit.unitTypeIdx, classCol, -1);
}

}  // namespace

// Promoted to movement.h (Stage 7 Task 9) -- see that header's own citation.
const MapHex* hexAt(const ScenarioMap& map, int hexId) {
    const auto [col, row] = hexColRow(hexId);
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
    const auto [fromCol, fromRow] = hexColRow(fromHexId);
    const auto [toCol, toRow] = hexColRow(toHexId);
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
            const TransFxTable& transFx, int fromHexId, int toHexId) {
    if (isEnemyOccupied(state, toHexId, unit.side)) return kBlockedMoveCost;
    const std::vector<int>& occ = state.unitsAt(toHexId);
    if (occ.size() >= 2) return kBlockedMoveCost;
    if (occ.size() == 1 && !stackPairAllowed(unitStackOf(unit, unitTypes),
                                              unitStackOf(state.units[size_t(occ[0])], unitTypes))) {
        return kBlockedMoveCost;
    }
    return moveCost(unit, unitTypes, map, tileInfo, terrFx, transFx, fromHexId, toHexId);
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

        const auto [col, row] = hexColRow(hexId);
        for (const auto& [ncol, nrow] : hexNeighbors(col, row)) {
            if (ncol < 0 || ncol >= map.info.xsize || nrow < 0 || nrow >= map.info.ysize) continue;
            const int neighborHex = ncol * 100 + nrow;
            const int c = stepCost(state, unit, unitTypes, map, tileInfo, terrFx, transFx, hexId, neighborHex);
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
                                  int TerrFxRow::*field, TerrainModContext ctx) {
    const MapHex* hex = hexAt(map, hexId);
    if (!hex) return {};

    const auto mask = effectiveTerrFxMask(*hex, tileInfo);
    if (!mask) return {};
    const std::vector<int> terrainIds = terrFxIdsForMask(*mask, transFx);
    if (terrainIds.empty()) return {};

    const int unitClass = resolveUnitClass(unit, unitTypes);
    if (unitClass < 0) return {};

    // SUM every decomposed bit's own `field` value (this branch only runs on
    // the tier-2 fallback -- terrFxIdsForMask's own citation: a real
    // combo, e.g. a bridge, resolves via ONE direct id and never reaches
    // this loop at all). Only reached for an UNAUTHORED multi-bit
    // combination the original never gave its own TRANSFX.TXT row.
    //
    // RESOLVED (re/notes/orders.md "STATIC PIN (Stage 9, 2026-09-08)",
    // Headline 2 point 1 -- superseding the "T15 DEFERRED ITEM" specula-
    // tion this comment carried through Stage 9): the old reading conflated
    // TWO DIFFERENT functions' accumulators. `FUN_004149e0`/`00414b30`'s
    // `_DAT_xxx += in_stack_xxx` pattern IS the seed-building step this
    // loop models (state_BuildTerrainEffects, 00414c40) -- confirmed by the
    // pin to `+=` Move (and Form/Attack/Flee/Prepared/Natural/O-*/H-*)
    // exactly like every other field; SUM is CODE-EXACT here, not an
    // interim guess. The conditional-with-flat-+2 shape this comment
    // previously attributed to Move's OWN accumulation (the
    // "class==formation-match && value!=0 && value!=0x378" gate, 0x378 =
    // 888 = Abatis's Contig? value) is a SEPARATE function entirely: the
    // pin's own step 4, the per-id ROAD-FOLLOWING loop inside
    // `state_ComputeHexMoveCost` that runs ONLY when step 3 resolves a
    // road/rail id and OVERWRITES the seed's Move with that row's Contig?
    // (movement.h's own moveCost citation, `TerrFxRow::contig`) -- not a
    // combination rule for THIS function's tier-2 decomposed-mask fallback
    // at all. Both readings turned out correct once properly attributed:
    // SUM for the seed (every field, this loop), Contig-override for the
    // separate road-following step (moveCost, not terrainEffectSum). Un-
    // changed for the common case either way: a hex with one set bit
    // reduces to exactly one row, the same result regardless.
    TerrainEffectSum out;
    for (const int terrainId : terrainIds) {
        const TerrFxRow* row = terrFx.find(terrainId, unitClass, unit.formation);
        if (!row) return {};  // never invent a missing row's cost
        out.total += row->*field;
        // Stage 10 Task 5: `allRowsNonZero` starts true (TerrainEffectSum's
        // own default) and is cleared by ANY row whose own `field` value is
        // 0 -- [RE 004149e0]'s zero-if-row-zero shape (see the struct's own
        // citation). Populated for every field, not just Dig In?/Rest --
        // cheap, and keeps this the ONE walk over `terrainIds`.
        if (row->*field == 0) out.allRowsNonZero = false;
    }
    out.resolved = true;

    // Stage 10 Task 4: the `.TMD` terrain-mod overlay [RE 00414bc0 /
    // 00414c40:99-121] -- see this function's own header citation for the
    // six-column-to-field mapping and its re-derivation. Applied AFTER the
    // sum above and BEFORE any caller-side gate (moveCost's own
    // `max(seed, 0)`/[1,19] clamp runs on `out.total` after this returns).
    if (hex->terrModIdx >= 0 && hex->terrModIdx < 72 &&
        size_t(hex->terrModIdx) < map.terrainMods.size()) {
        const std::vector<int>& row = map.terrainMods[size_t(hex->terrModIdx)].raw;
        if (row.size() >= 5) {
            if (field == &TerrFxRow::move) {
                out.total += row[1];
            } else if (field == &TerrFxRow::attack) {
                if (ctx.weaponRange == 0) out.total += row[2];
            } else if (field == &TerrFxRow::coverNatural) {
                out.total += row[3];
            } else if (field == &TerrFxRow::coverPrepared) {
                out.total += row[4];
            } else if (field == &TerrFxRow::morale) {
                out.total += row[0];
            }
            // Flee (col 1, unconditional in the original) has no
            // `TerrFxRow::flee` member to target -- DISCLOSED, not ported
            // (this header's own citation); digIn/rest/form are untouched
            // by FUN_00414bc0 itself, not a port gap.
        }
    }
    return out;
}

bool terrainAllRowsNonZero(const TerrainEffectSum& sum) { return sum.resolved && sum.allRowsNonZero; }

namespace {

// [RE orders.md STATIC PIN step 3] Side digit k (0..5) of a 7-digit road/
// rail code: the LEADING digit (10^6 place) is the road/rail TYPE, never a
// side; the trailing six digits are the six hex sides, side k at
// 10^(5-k) of those six. Mirrors corpus_gamedata_test.cpp's own
// already-corpus-verified `sideDigit` lambda exactly (same variable names),
// not re-derived independently.
int roadCodeSideDigit(int code, int side) {
    static constexpr int kPow10[6] = {1, 10, 100, 1000, 10000, 100000};
    const int trailing = code % 1000000;
    return (trailing / kPow10[5 - side]) % 10;
}

// [RE orders.md STATIC PIN step 3] The first bit of `bits` (probed in
// order) present in `mask`, resolved to a TERRFX id via `transFx` -- the
// SAME TransFxTable::find(bit)->index join terrFxIdsForMask's own per-bit
// decomposition uses. 0 (no id) if `mask` is absent or no probed bit
// resolves to a positive index.
int probeTerrFxId(const std::optional<uint32_t>& mask, std::initializer_list<uint32_t> bits,
                  const TransFxTable& transFx) {
    if (!mask) return 0;
    for (uint32_t bit : bits) {
        if ((*mask & bit) == 0) continue;
        if (const TransFxRow* row = transFx.find(bit); row && row->index > 0) return row->index;
    }
    return 0;
}

}  // namespace

int moveCost(const BattleUnit& unit, const SpreadTable& unitTypes, const ScenarioMap& map,
            const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx,
            int fromHexId, int toHexId) {
    const TerrainEffectSum s =
        terrainEffectSum(unit, unitTypes, map, tileInfo, terrFx, transFx, toHexId, &TerrFxRow::move);
    if (!s.resolved) return kBlockedMoveCost;

    // Pin step 1's own `Move = max(Move, 0)` clamp, then step 2's [1,19]
    // legality gate (FUN_00415680's Move-range check) -- narrower than the
    // pre-Stage-10 "> 0 or blocked" reading this function carried through
    // Stage 9 (movement.h's own citation on both): a seed of 20+ is real
    // shipped data too and is blocked exactly like a non-positive one.
    const int seed = std::max(s.total, 0);
    if (seed < 1 || seed > 19) return kBlockedMoveCost;

    int cost = seed;
    const MapHex* toHex = hexAt(map, toHexId);
    const MapHex* fromHex = hexAt(map, fromHexId);

    // Pin steps 3-4: road-following only applies between two hexes
    // `directionToward` actually finds adjacent (nullopt otherwise -- e.g.
    // executeMove's very first step, whose `fromHexId` IS the unit's real
    // origin and so is always adjacent to the first path hex; a caller that
    // passes an unrelated `fromHexId` simply gets no road term, matching
    // the original's own D/S-adjacency precondition for FUN_00415200).
    if (toHex) {
        if (const std::optional<int> dir = directionToward(toHexId, fromHexId)) {
            const std::optional<uint32_t> mask = effectiveTerrFxMask(*toHex, tileInfo);
            int roadId = 0;
            if (roadCodeSideDigit(toHex->roadCode, *dir) > 0) {
                roadId = probeTerrFxId(
                    mask, {kTerrFxRoadBit, kTerrFxMajorRoadBit, kTerrFxSunkenRoadBit, kTerrFxCityBit}, transFx);
            } else if (roadCodeSideDigit(toHex->railCode, *dir) > 0) {
                roadId = probeTerrFxId(mask, {kTerrFxRailBit, kTerrFxUnRailBit}, transFx);
            }
            if (roadId > 0) {
                // Same (id, class, formation) lookup terrainEffectSum's own
                // resolution walk uses (resolveUnitClass, Stage 10 Task 2
                // quality fold -- was hand-rolled a second time here). A
                // resolved id with no row here is "never invent a missing
                // row's cost" (moveCost's longstanding contract, unchanged)
                // -- treated as no road, the seed stands.
                const int unitClass = resolveUnitClass(unit, unitTypes);
                if (unitClass >= 0) {
                    if (const TerrFxRow* row = terrFx.find(roadId, unitClass, unit.formation)) {
                        // Pin step 4: Contig REPLACES the seed (0 = "no
                        // override", seed stands; 888/Abatis = flat seed+2
                        // either way, TerrFxRow::contig's own citation).
                        if (row->contig == 888)
                            cost = seed + 2;
                        else if (row->contig != 0)
                            cost = row->contig;
                    }
                }
            }
        }
    }

    // Pin step 7: climb, applied AFTER any road override (the pin's own
    // ordering -- "if Move != 0 && D.elev > S.elev"). Descending is free.
    // Both hexes must resolve; an unresolved fromHex (synthetic-test
    // placeholder, out-of-bounds) skips the term rather than inventing an
    // elevation delta.
    if (cost != 0 && toHex && fromHex && toHex->elevGrid > fromHex->elevGrid) {
        cost += toHex->elevGrid - fromHex->elevGrid;
    }

    // The FINAL cost must be STRICTLY positive -- 0045e900/0045c1e0's own
    // callers gate on `0 < cost`, not `0 <= cost` (movement.h's own
    // citation): every "Unlimbered" artillery formation row carries Move==0
    // even on plain Grass, and TERRFX.TXT id 13/River carries Move=-50 for
    // most classes -- both mean "not enterable by ordinary movement" here.
    return cost > 0 ? cost : kBlockedMoveCost;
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
    int prevHex = unit.hexId;  // the unit's real origin; updated to each stepped-into hex below
    for (const int stepHex : path) {
        const int cost = moveCost(unit, unitTypes, map, tileInfo, terrFx, transFx, prevHex, stepHex);
        unit.mp -= cost;
        // [RE 0045c1e0_state_ExecuteMoveOrder.c:153-155] the quirk "MP == 1
        // -> 0" after EVERY step -- not a rounding artifact, the original
        // writes it unconditionally once per step regardless of the cost
        // that produced it.
        if (unit.mp == 1) unit.mp = 0;
        prevHex = stepHex;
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
