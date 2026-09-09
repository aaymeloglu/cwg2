#pragma once

#include <array>
#include <optional>
#include <string>

#include "rules/ai_planner.h"  // AiPlan

namespace cwg2 {

// Stage 9 save/load Task 3/5: the load path's own bundle of state
// BattleScreen's constructor can't derive from `model` alone -- the two RNG
// STREAM states (rng.h's own "why state, not seed" citation: continuation
// equality, spec Decision 5) and the AI's per-side plan history (Decision
// 6). A single struct, not individual constructor params, so "restore" is
// one atomic all-or-nothing choice at the call site rather than three (now
// four) separately-optional ones -- see BattleScreen's constructor for what
// happens if the bundle's RNG text fails to parse.
//
// Lives in its OWN header (not battle_screen.h, where it was defined
// through Task 4) since Task 5's load path needs `AppContext` itself to
// carry one (`AppContext::pendingRestore`, screen.h) -- and screen.h is
// included BY battle_screen.h, so a struct battle_screen.h owns can't be
// named there without a cycle. `shell/screen.h` and `shell/screens/
// battle_screen.h` both include this instead.
struct BattleScreenRestore {
    std::string rngState, aiRngState;
    std::array<std::optional<AiPlan>, 2> aiPlans;
    // Stage 9 Task 5: the loaded save's own `SaveGame::displayName`,
    // threaded through so a freshly-constructed BattleScreen can set
    // `currentSaveName_` atomically alongside the rng/plan restore (its own
    // constructor citation) -- so a quick-save right after Load writes back
    // to the same name instead of falling into Save As. Deliberately NOT
    // routed through `AppContext::pendingSaveName`: that field already has
    // a distinct, established meaning (the Save-mode shell screen's own
    // name-field prefill, screen.h's own citation) that a THIRD reader
    // would only muddy -- keeping the whole restore bundle in ONE place
    // matches this struct's own "atomic, not three separate channels"
    // rationale above.
    std::string displayName;
};

}  // namespace cwg2
