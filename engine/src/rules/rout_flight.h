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

}  // namespace cwg2
