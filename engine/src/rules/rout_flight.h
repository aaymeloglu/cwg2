#pragma once

#include <vector>

#include "rules/battle_state.h"
#include "rules/rule_tables.h"

namespace cwg2 {

// The rout flight and surrender, 00497760 combat_DrlExecuteRetreatOrSurrender (Stage 44, #45).
// Pins: re/export/stage44-evidence/pins-rout-body.md (the body, its callers) and
// pins-rout-target.md (the flee target, the stop hex, the move).

constexpr int kNoFleeTarget = 99999;

// A notice 00497760 raises (pins-rout-body.md §5): body string 255 (early delete), 167 (no-path
// removal) or 257 (fled to the supply train), title 382 "NOTICE" or 383 "WARNING", and 00483e50's
// audience (2 or 3; display routing is #228). `side` is the routed unit's side.
struct RoutNotice {
    int bodyStringId = 0;
    int titleStringId = 0;
    int audience = 0;
    int side = 0;
};

// One 00497760 call, for presentation (Stage 44 lane B): which exit it took, and the hexes. The
// clip action 3 (00403650, 497cdc) plays only for kFled inside an attack; the rout voice (45c3f3)
// only when the executor ran (stopHexId != kNoFleeTarget && stopHexId != fromHexId, 497d45..497d68);
// the camera (004b7660) centres on the unit before the walk. stopHexId is 00498000's result, toHexId
// the hex after walkFleePath. Appended once per call, in call order.
enum class RoutExit { kFled, kEarlyDelete, kNoPathRemoval };
struct RoutFlight {
    int unitIdx = -1;
    RoutExit exit = RoutExit::kFled;
    int fromHexId = -1;
    int stopHexId = kNoFleeTarget;
    int toHexId = -1;
};

}  // namespace cwg2
