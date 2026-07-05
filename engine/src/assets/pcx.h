#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

#include "assets/indexed_image.h"

namespace cwg2 {

// PCX decoder covering exactly the variant the game ships for .OVW overview
// maps: version 5 header, RLE encoding, 8 bits/pixel, 1 plane, 256-color
// palette in the 769-byte trailer (0x0C marker + 768 bytes). Anything else is
// rejected loudly. Throws std::runtime_error naming file and offset.
IndexedImage parsePcx(const uint8_t* data, size_t size, const std::string& name);
IndexedImage loadPcx(const std::filesystem::path& path);

}  // namespace cwg2
