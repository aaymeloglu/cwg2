#pragma once

#include <cstdint>
#include <filesystem>
#include <vector>

namespace cwg2 {

// Reads a whole file in one sized read (not byte-at-a-time iterators — this
// is the asset-load path). Throws std::runtime_error naming the full path on
// open or read failure.
std::vector<uint8_t> readFileBytes(const std::filesystem::path& path);

}  // namespace cwg2
