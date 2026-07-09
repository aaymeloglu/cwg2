#include "gamedata/ftd.h"

#include "assets/file_bytes.h"
#include "gamedata/resolve_sibling.h"

namespace cwg2 {

std::string loadFtd(const std::filesystem::path& dir, const std::string& fileName) {
    const std::filesystem::path resolved = resolveSiblingCaseInsensitive(dir, fileName);
    const std::vector<uint8_t> bytes = readFileBytes(resolved);
    return std::string(bytes.begin(), bytes.end());
}

}  // namespace cwg2
