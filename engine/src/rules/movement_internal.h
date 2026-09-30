#pragma once
#include <utility>

namespace cwg2::detail {
inline std::pair<int, int> hexColRow(int hexId) {
    return {hexId / 100, hexId % 100};
}
}  // namespace cwg2::detail
