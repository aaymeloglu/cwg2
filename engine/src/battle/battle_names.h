#pragma once

#include <optional>
#include <string>

namespace cwg2 {

struct BattleModel;

// Dialog 124 allows 20 typed characters. The leader read at 47bdde includes the terminator.
inline constexpr int kNameEditLimit = 20;
inline constexpr int kLeaderNameLimit = 18;

std::optional<std::string> battleLeaderName(const BattleModel& model, int unitIdx);
bool renameBattleLeader(BattleModel& model, int unitIdx, const std::string& name);

}  // namespace cwg2
