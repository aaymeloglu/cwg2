#pragma once

#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "gamedata/game_set.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"
#include "rules/battle_state.h"

namespace cwg2 {

// The result of an issued order: `ok` false means the order was rejected
// and did nothing; `reason` is a message-strip/rejection-modal string (may
// be empty -- some rejections have no captured verbatim text yet, matching
// battle_screen.cpp's own "" fallback convention for uncaptured hints).
struct OrderResult {
    bool ok = false;
    std::string reason;
};

// state_MoveStepLegalCost's own "infinite/blocked" sentinel (0045e900,
// orders.md "Stacking gate"): a step this expensive can never be affordable
// (no unit's MP pool reaches five digits), so it doubles as "impassable" for
// every caller here, matching the original's own reuse of one sentinel for
// both "blocked by stacking" and "blocked by unresolved terrain".
inline constexpr int kBlockedMoveCost = 99999;

// The MP cost of the CURRENTLY-selected unit stepping ONTO `toHexId`
// (state_ComputeHexMoveCost operates per DESTINATION hex -- orders.md's "MP
// cost" section pins the lookup axes as [terrainFxId][unitType.class(+0x2c)]
// [unit.formation(+0xb0)], no separate per-edge/adjacency term). Resolves
// `toHexId`'s terrain via `tileInfo`+`terrFx` (gamedata/terrfx.h's own
// citation covers the terrainFxId derivation and its honest, evidence-
// grounded-but-unverified status) and the unit's own class via `unitTypes`'
// "class" column (spread.md's UNITTYPE +0x2c offset). Returns
// kBlockedMoveCost -- never throws, never invents a number -- when: the hex
// doesn't resolve to any tile, the tile's terrain-fx bit doesn't resolve to
// a TERRFX.TXT id, the unit's type/class doesn't resolve, the table has no
// row for this exact (id,class,formation) triple, OR the table's own
// "Move" value is NEGATIVE (real shipped data: TERRFX.TXT id 13/River
// carries Move=-50 for most classes -- movement.cpp's own citation covers
// the finding and why negative is treated as impassable, not a literal
// cost; this also fixes a real Dijkstra-hang bug this port hit running
// against actual BULL1 data).
//
// ZOC (state_IsZocHex, orders.md: "exact boolean shape not traced past its
// call sites this pass") is NOT modeled -- a genuinely unpinned rule this
// port does not invent a threshold for; flagged here rather than silently
// applied as "no ZOC exists". A future RE pass should chase 0045d7c0's own
// boolean shape before this gets added.
int moveCost(const BattleUnit& unit, const SpreadTable& unitTypes, const ScenarioMap& map,
            const TileInfoTable& tileInfo, const TerrFxTable& terrFx, int toHexId);

// state_FloodFillMoveRange (0045e520, orders.md §3a): a Dijkstra flood-fill
// from the unit's own hex, budget = its CURRENT `mp`. Returns hexId -> the
// cheapest total cost to reach it (the origin hex is always included, cost
// 0, even though the original never "moves" onto it -- callers that need
// "destinations excluding the origin" filter that out themselves).
//
// Step legality per hex entered (orders.md "Stacking gate" + this task's
// own brief): a hex holding ANY enemy occupant is NEVER a legal MOVE
// destination (attack targets are Task 10's own gesture, not this one); a
// hex already at the 2-unit stacking cap (state.unitsAt().size() >= 2, all-
// friendly since occupants of one hex are always the same side --
// map_renderer.cpp's own comment) is blocked; otherwise the real terrain
// cost from `moveCost` applies, and a step is only taken if the running
// total still fits the unit's `mp` budget.
std::unordered_map<int, int> legalMoves(const BattleState& state, int unitIdx,
                                        const SpreadTable& unitTypes, const ScenarioMap& map,
                                        const TileInfoTable& tileInfo, const TerrFxTable& terrFx);

// The cheapest hex-by-hex path from the unit's current hex to `toHexId`
// within its current MP budget (Dijkstra, sharing legalMoves' own flood-
// fill core so the two can never disagree on reachability). Empty if
// `toHexId` isn't in `legalMoves`' own result set. `result.back() ==
// toHexId`; the origin hex is NOT included (every entry is a hex actually
// STEPPED INTO) -- battle_screen.cpp's own move-animation consumer walks
// this list one hex per animation tick, recentering the camera on any step
// that falls outside the viewport (orders.md's "MOVE EXECUTOR" per-step
// recenter rule).
std::vector<int> computeMovePath(const BattleState& state, int unitIdx, const SpreadTable& unitTypes,
                                 const ScenarioMap& map, const TileInfoTable& tileInfo,
                                 const TerrFxTable& terrFx, int toHexId);

// One undoable action's restoration data: a full BattleUnit snapshot (the
// ORIGINAL restores its whole 62-dword roster record wholesale rather than
// a hand-picked position+MP subset -- orders.md §4's own "the original is
// simpler than a bespoke undo stack: it snapshots everything and restores
// everything" framing, mirrored here at BattleUnit granularity) plus every
// vpOwner hex-ownership flip the action caused, so undo can roll those back
// too (state_ExecuteMoveOrder's own VP-ownership writer, orders.md's "MOVE
// EXECUTOR" section -- unconditional, immediate, no message, so a move that
// steps through 3 hexes can flip up to 3 owners).
struct UndoEntry {
    int unitIdx = -1;
    BattleUnit before;
    // hexId -> the owner it had BEFORE this action (nullopt = unowned
    // before). Replayed in order at undo time.
    std::vector<std::pair<int, std::optional<int>>> vpOwnerBefore;
};

// Multi-level undo stack -- Andy's port directive (orders.md §4: "prefer
// full multi-level undo (a stack), cleared by the same barrier orders
// (attack/dig-in/rest)... falling back to the original's faithful single-
// level model only if the clearing semantics prove unsound for a stack").
// A stack is sound here: every entry is a self-contained snapshot of the
// ONE unit it moved/re-formed plus that action's own vpOwner deltas, so
// popping entries newest-first restores each action's precondition exactly
// regardless of how many other units acted in between (unlike the
// original's single 25-dword command-record slot, this port's stack never
// needs to "flush a stale pending command" -- push always succeeds).
// Owned by the UI layer (BattleScreen), NOT BattleState itself -- Task 8's
// own brief frames undo as this task's concern, and BattleState stays the
// lean "board + accumulators" authority Task 5/7 established; Task 10's
// attack handler and Task 8.5's dig-in/rest handlers call clear() on the
// SAME instance BattleScreen already owns.
class UndoStack {
public:
    void push(UndoEntry entry) { entries_.push_back(std::move(entry)); }
    bool empty() const { return entries_.empty(); }
    // Attack/dig-in/rest barrier orders (orders.md §4's exhaustive clearing-
    // condition pin) call this -- Task 10/8.5 own the actual call sites;
    // this class only owns the mechanism.
    void clear() { entries_.clear(); }

    // Pops and replays the most recent entry's restoration data onto
    // `state`. No-op (returns false) when empty -- matches
    // g_UndoSnapshotPending's own "gated, refused silently" contract
    // (orders.md §4's undo-restore citation): the port's own undo BUTTON
    // greys out on empty() rather than ever calling this with nothing to
    // undo, but this stays defensive regardless.
    bool undoLast(BattleState& state);

private:
    std::vector<UndoEntry> entries_;
};

// Left-click move order: validates via legalMoves (rejects immediately, no
// state change, if `toHexId` isn't reachable -- the "No, sir" rejection
// voice's code path, orders.md §"Legality"), then spends MP hex-by-hex
// along computeMovePath's cheapest path, writes each stepped-into hex's
// vpOwner to the unit's own side (state_ExecuteMoveOrder's unconditional
// VP-ownership writer), and finally calls `state.moveUnit` ONCE to land the
// unit on its destination hex (battle_state.h's own citation on why this
// pure-logic layer doesn't need to model each intermediate hex as a real
// board position -- that's an animation/camera concern the caller's own
// computeMovePath-driven UI loop owns). Pushes one UndoEntry onto `undo`
// when `undo` is non-null and the move succeeds (Task 8.5/10 pass nullptr
// from contexts that don't want undo tracked, e.g. AI-issued orders in a
// future stage). NO preview/confirm -- immediate commit on success, per
// gameplay.md §1.
OrderResult executeMove(BattleState& state, int unitIdx, int toHexId, const SpreadTable& unitTypes,
                        const ScenarioMap& map, const TileInfoTable& tileInfo,
                        const TerrFxTable& terrFx, UndoStack* undo);

}  // namespace cwg2
