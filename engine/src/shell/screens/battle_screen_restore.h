#pragma once

#include <array>
#include <optional>
#include <string>

#include "rules/ai_planner.h"  // AiPlan

namespace cwg2 {

struct BattleScreenRestore {
    std::string rngState, aiRngState;
    std::array<std::optional<AiPlan>, 2> aiPlans;
    std::string displayName;
};

}  // namespace cwg2
