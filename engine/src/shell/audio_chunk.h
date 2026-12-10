#pragma once

#include <algorithm>
#include <cstddef>

namespace cwg2 {

// Bytes to copy from `cursor` in one queue without crossing `total` (0 at or past the end): the span
// MusicPlayer::pump and SfxPlayer::pump both queue per chunk.
inline std::size_t audioChunkSpan(std::size_t total, std::size_t cursor, std::size_t maxChunk) {
    if (cursor >= total) return 0;
    return std::min(maxChunk, total - cursor);
}

}  // namespace cwg2
