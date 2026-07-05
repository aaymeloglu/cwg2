#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace cwg2 {

struct WavSound {
    int sampleRate = 0;
    int channels = 0;       // 1 or 2 in the game data
    int bitsPerSample = 0;  // 8 (unsigned PCM) or 16 (signed little-endian PCM)
    std::vector<uint8_t> samples;  // raw PCM bytes exactly as stored in the file
};

// Parses an in-memory RIFF/WAVE PCM file. `name` labels error messages.
// Throws std::runtime_error naming the file, byte offset, and what was
// expected vs found — errors are meant to be pasted into format investigations.
WavSound parseWav(const uint8_t* data, size_t size, const std::string& name);

// Reads the file and parses it.
WavSound loadWav(const std::filesystem::path& path);

}  // namespace cwg2
