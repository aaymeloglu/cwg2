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

// A prefilled unit name can exceed the typing limit. 47be04 reads a 30-byte buffer.
inline constexpr int kUnitNameLimit = 29;
std::optional<std::string> battleUnitName(const BattleModel& model, int unitIdx);
bool renameBattleUnit(BattleModel& model, int unitIdx, const std::string& name);

}  // namespace cwg2
