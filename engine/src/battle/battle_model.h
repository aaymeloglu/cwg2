#pragma once

#include <optional>
#include <unordered_map>

#include "gamedata/game_set.h"

namespace cwg2 {

// Everything the battle screen renders from. Owns the loaded set; selection is
// an index into set.roster.units (nullopt = none).
struct BattleModel {
    ScenarioSet set;
    int playerSide = 0;                    // chosen army (0=Confederate)
    bool night = false;                    // first-turn schedule night flag
    std::optional<int> selectedUnit;

    // VP/objective flag ownership by hexId (col*100+row -> capturing side
    // 0/1), consumed by MapRenderer::renderUnits for the flag-on-pole marker
    // (unitgfx.md gap 5: g_HexFlagGrid low-byte bits 0x10/0x20/0x30, drawn by
    // render_DrawHexGridOverlay 00451ea0). NOT sourced from real scenario
    // data yet: no .MHX/.SCF field has been confidently identified for
    // objective/capture state (several 7-digit bitfield-shaped .MHX columns
    // are candidates per mhx.md — u4/u11/u13/u14/u15 — none corpus-cross-
    // checked against known VP hexes). Deliberately kept off ScenarioSet/
    // MapHex (the corpus-verified gamedata layer) until that RE work lands;
    // lives here, on app-level state, so the renderer's VP-flag code path is
    // implemented, tested, and reviewable now rather than silently deferred.
    std::unordered_map<int, int> vpHexOwner;
};

}  // namespace cwg2
