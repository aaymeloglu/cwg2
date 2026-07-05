#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

#include "assets/indexed_image.h"

namespace cwg2 {

using LbmImage = IndexedImage;

// Parses an in-memory IFF "PBM " file — PC Deluxe Paint chunky 8-bit, the only
// LBM variant in the game data. Rows are stored padded to even byte counts;
// the pad column is stripped. Planar ILBM is rejected, not guessed at.
// Throws std::runtime_error naming the file, byte offset, and expected-vs-found.
LbmImage parseLbm(const uint8_t* data, size_t size, const std::string& name);

LbmImage loadLbm(const std::filesystem::path& path);

}  // namespace cwg2
