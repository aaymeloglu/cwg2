#pragma once

#include <array>
#include <optional>
#include <utility>
#include <vector>

#include "gamedata/game_set.h"
#include "rules/battle_state.h"

namespace cwg2 {

// Everything the battle screen renders from. Owns the loaded set AND (Stage 6
// Task 6) the mutable per-battle authority built once from it: `state` is
// buildBattleState(set), the source renderer/HUD/screen code now reads for
// position/men/side/stat fields (see rules/battle_state.h). `set` stays the
// immutable roster/map/labels -- display-only strings, org paths, and other
// authored-not-mutated data still resolve through it via
// state.units[i].rosterIndex.
//
// selection is an index into state.units (nullopt = none) -- NOT
// set.roster.units. The two index spaces differ whenever the roster carries
// off-board units or pending reinforcements (buildBattleState's three-way
// split skips both), which is the normal shape of real scenario data.
struct BattleModel {
    // The ONLY construction path -- no default constructor. A default
    // constructor would let a caller build an empty BattleModel and assign
    // `.set` afterward, same as this type's pre-Task-6 shape allowed; that
    // pattern now silently strands `state` empty (built from nothing) while
    // `set` holds the real roster, a foot-gun quality review flagged this
    // task. buildBattleState needs the FINAL roster, so any hand-editing a
    // caller still does to set.roster/set.placement must happen BEFORE this
    // constructor runs, not after -- a couple of test fixtures build the
    // full ScenarioSet first for exactly this reason. Callers that used to
    // default-construct then assign `.set` (main.cpp, scenario_select_
    // screen.cpp, briefing_screen_test.cpp) now pass the loaded ScenarioSet
    // here instead.
    explicit BattleModel(ScenarioSet s) : set(std::move(s)), state(buildBattleState(set)) {}

    // Stage 9 save/load Task 3: the RESTORE path -- splices an
    // already-final `BattleState` in place of a fresh `buildBattleState`
    // result, for the load path (`shell/save_file.h`'s `SaveGame::state`,
    // sourced from a previously-live battle, not a fresh scenario parse).
    // Does NOT call `buildBattleState` -- `restored` already IS a final
    // state. The constructor-above's own foot-gun note (default-then-assign
    // strands `state` built from nothing) does NOT apply here: there is no
    // half-built intermediate to strand, `restored` is complete by the time
    // it arrives.
    //
    // Rebuilds the unit-hex index unconditionally via `state.
    // rebuildUnitIndex()` (`rules/battle_state.h`'s own citation on why
    // that's always safe/idempotent) -- `save_file.cpp`'s `parseSaveText`
    // fills `restored.units` by plain `push_back`, the same bulk-
    // construction shape that leaves the private index stale, so this
    // constructor is the ONE place that invariant gets re-established
    // rather than requiring every caller to remember to call it themselves.
    //
    // Stage 9 T3 fix round (coordinator-ruled 76781e4): `rebuildUnitIndex`
    // only re-establishes MEMBERSHIP -- it flattens every multi-occupant
    // hex to ascending-index order (`rules/battle_state.h`'s own
    // correction on that method). `hexOrders` is the plain-typed carrier
    // for the load path's own `SaveGame::hexOrders` (this file stays
    // rules+gamedata-only per the layering rule, so it can't take a
    // `SaveGame`/include `shell/save_file.h` directly -- the caller,
    // T5's loader, unpacks that field into this parameter). Order
    // matters: `combat.cpp`'s `fixupDefenderSet` reads `unitsAt(hex)[0]`
    // as the return-fire shooter (absent an artillery-sort tiebreak),
    // and `checkRearAttack` reads `occupants[0]` directly -- silently
    // renormalizing a movement-formed stack's arrival order would change
    // which unit answers an attack.
    //
    // ALL-OR-NOTHING across the whole `hexOrders` batch (mirrors
    // `BattleScreen`'s own RNG restore-bundle philosophy, Task 3 round
    // 1): every entry is validated against the membership `rebuildUnitIndex`
    // just established BEFORE any is applied, so a batch with one bad
    // entry (a hex whose stored order doesn't match its own current
    // occupants -- hand-crafted or corrupted; the real gate is
    // `save_file.cpp`'s `parseSaveText`, which already rejects this at
    // parse time) degrades to the SAME safe default for every hex
    // (ascending index, `rebuildUnitIndex`'s own order) rather than a mix
    // of some hexes restored and others not.
    BattleModel(ScenarioSet s, BattleState restored,
               const std::vector<std::pair<int, std::vector<int>>>& hexOrders = {})
        : set(std::move(s)), state(std::move(restored)) {
        state.rebuildUnitIndex();
        // Stage 9 T3 quality round (dedup): reuses BattleState's own
        // isValidHexOrder rather than re-deriving the same sorted-copy
        // permutation check here -- applyHexOrder below re-validates
        // internally too (cheap, and keeps it safe to call standalone),
        // this pass exists purely to decide allValid BEFORE committing any
        // entry.
        bool allValid = true;
        for (const auto& [hexId, order] : hexOrders) {
            if (!state.isValidHexOrder(hexId, order)) {
                allValid = false;
                break;
            }
        }
        if (allValid)
            for (const auto& [hexId, order] : hexOrders) state.applyHexOrder(hexId, order);
    }

    ScenarioSet set;
    BattleState state;
    int playerSide = 0;                    // chosen army (0=Confederate)
    bool night = false;                    // first-turn schedule night flag
    std::optional<int> selectedUnit;       // index into state.units

    // Stage 7 Tasks 14/15: which side(s) the computer plays. The original
    // recomputes g_AiAutoPlay every half from g_GameType x g_CurrentPhase
    // (ai.md "Seat encoding"); this port stores the static per-battle seat
    // and BattleScreen::update() reads aiControlled[state.currentSide]
    // FRESH each frame -- equivalent for the one-AI-seat scope (see
    // battle_screen.h's equivalence note). LIVE writers: the vs-AI entry
    // split (scenario_select_screen.cpp seats the unchosen side when the
    // single-player lane launched the battle) and main.cpp's --ai-side dev
    // flag; {true,true} (computer-vs-computer) is deliberately unreachable
    // from every wired entry point (owner-descoped). Default {false,false}
    // = fully human hotseat.
    std::array<bool, 2> aiControlled{false, false};
};

}  // namespace cwg2
