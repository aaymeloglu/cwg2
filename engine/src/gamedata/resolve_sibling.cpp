#include "gamedata/resolve_sibling.h"

#include <stdexcept>
#include <system_error>

#include "assets/parse_util.h"

namespace cwg2 {

std::filesystem::path resolveSiblingCaseInsensitive(const std::filesystem::path& dir,
                                                    const std::string& name) {
    const std::filesystem::path exact = dir / name;
    if (std::filesystem::exists(exact)) return exact;
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
        if (e.is_regular_file() && equalsIgnoreCase(e.path().filename().string(), name))
            return e.path();
    }
    throw std::runtime_error("sibling '" + name + "' not found: no exact match at " +
                             exact.string() + ", and no case-insensitive match in " +
                             dir.string());
}

}  // namespace cwg2
