#include "gamedata/ftd.h"

#include <stdexcept>
#include <system_error>

#include "assets/file_bytes.h"
#include "assets/parse_util.h"

namespace cwg2 {

std::string loadFtd(const std::filesystem::path& dir, const std::string& fileName) {
    std::filesystem::path resolved = dir / fileName;
    if (!std::filesystem::exists(resolved)) {
        resolved.clear();
        std::error_code ec;
        for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
            if (e.is_regular_file() && equalsIgnoreCase(e.path().filename().string(), fileName)) {
                resolved = e.path();
                break;
            }
        }
        if (resolved.empty()) {
            throw std::runtime_error("FTD '" + fileName + "' not found: no exact match at " +
                                     (dir / fileName).string() +
                                     ", and no case-insensitive match in " + dir.string());
        }
    }
    const std::vector<uint8_t> bytes = readFileBytes(resolved);
    return std::string(bytes.begin(), bytes.end());
}

}  // namespace cwg2
