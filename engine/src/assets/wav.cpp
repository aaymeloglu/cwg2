#include "assets/wav.h"

#include <cstring>
#include <fstream>
#include <iterator>
#include <stdexcept>

namespace cwg2 {
namespace {

[[noreturn]] void fail(const std::string& name, size_t off, const std::string& what) {
    throw std::runtime_error(name + " @" + std::to_string(off) + ": " + what);
}

uint16_t u16le(const uint8_t* d, size_t size, size_t off, const std::string& name) {
    if (off + 2 > size) fail(name, off, "truncated (wanted 2 bytes)");
    return static_cast<uint16_t>(d[off] | (d[off + 1] << 8));
}

uint32_t u32le(const uint8_t* d, size_t size, size_t off, const std::string& name) {
    if (off + 4 > size) fail(name, off, "truncated (wanted 4 bytes)");
    return static_cast<uint32_t>(d[off]) | (static_cast<uint32_t>(d[off + 1]) << 8) |
           (static_cast<uint32_t>(d[off + 2]) << 16) | (static_cast<uint32_t>(d[off + 3]) << 24);
}

bool tagIs(const uint8_t* d, size_t size, size_t off, const char* tag) {
    return off + 4 <= size && std::memcmp(d + off, tag, 4) == 0;
}

}  // namespace

WavSound parseWav(const uint8_t* d, size_t size, const std::string& name) {
    if (!tagIs(d, size, 0, "RIFF")) fail(name, 0, "not a RIFF file (no RIFF tag)");
    if (!tagIs(d, size, 8, "WAVE")) fail(name, 8, "not a WAVE form");

    WavSound out;
    bool haveFmt = false, haveData = false;
    size_t off = 12;
    while (off + 8 <= size) {
        const bool isFmt = tagIs(d, size, off, "fmt ");
        const bool isData = tagIs(d, size, off, "data");
        const uint32_t csize = u32le(d, size, off + 4, name);
        const size_t body = off + 8;
        if (body + csize > size)
            fail(name, off, "chunk overruns file (declared size " + std::to_string(csize) + ")");
        if (isFmt) {
            if (haveFmt) fail(name, off, "duplicate 'fmt ' chunk");
            if (csize < 16)
                fail(name, off + 4,
                     "fmt chunk too small (size " + std::to_string(csize) + ", need 16)");
            const uint16_t fmt = u16le(d, size, body, name);
            if (fmt != 1) fail(name, body, "not PCM (wFormatTag=" + std::to_string(fmt) + ")");
            out.channels = u16le(d, size, body + 2, name);
            out.sampleRate = static_cast<int>(u32le(d, size, body + 4, name));
            out.bitsPerSample = u16le(d, size, body + 14, name);
            if (out.channels != 1 && out.channels != 2)
                fail(name, body + 2, "unexpected channel count " + std::to_string(out.channels));
            if (out.bitsPerSample != 8 && out.bitsPerSample != 16)
                fail(name, body + 14, "unexpected bits/sample " + std::to_string(out.bitsPerSample));
            if (out.sampleRate <= 0)
                fail(name, body + 4, "degenerate sample rate " + std::to_string(out.sampleRate));
            haveFmt = true;
        } else if (isData) {
            if (haveData) fail(name, off, "duplicate 'data' chunk");
            out.samples.assign(d + body, d + body + csize);
            haveData = true;
        }
        off = body + csize + (csize & 1);  // RIFF chunks are word-aligned
    }
    if (!haveFmt) fail(name, size, "no 'fmt ' chunk found");
    if (!haveData) fail(name, size, "no 'data' chunk found");
    return out;
}

WavSound loadWav(const std::filesystem::path& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error(path.string() + ": cannot open");
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(f)),
                               std::istreambuf_iterator<char>());
    if (f.bad()) throw std::runtime_error(path.string() + ": read error");
    return parseWav(bytes.data(), bytes.size(), path.filename().string());
}

}  // namespace cwg2
