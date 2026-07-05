#include "assets/lbm.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>
#include <stdexcept>

namespace cwg2 {
namespace {

[[noreturn]] void fail(const std::string& name, size_t off, const std::string& what) {
    throw std::runtime_error(name + " @" + std::to_string(off) + ": " + what);
}

uint16_t u16be(const uint8_t* d, size_t size, size_t off, const std::string& name) {
    if (off + 2 > size) fail(name, off, "truncated (wanted 2 bytes)");
    return static_cast<uint16_t>((d[off] << 8) | d[off + 1]);
}

uint32_t u32be(const uint8_t* d, size_t size, size_t off, const std::string& name) {
    if (off + 4 > size) fail(name, off, "truncated (wanted 4 bytes)");
    return (static_cast<uint32_t>(d[off]) << 24) | (static_cast<uint32_t>(d[off + 1]) << 16) |
           (static_cast<uint32_t>(d[off + 2]) << 8) | d[off + 3];
}

bool tagIs(const uint8_t* d, size_t size, size_t off, const char* tag) {
    return off + 4 <= size && std::memcmp(d + off, tag, 4) == 0;
}

std::vector<uint8_t> decodeByteRun1(const uint8_t* src, size_t srcSize, size_t expected,
                                    const std::string& name, size_t baseOff) {
    std::vector<uint8_t> out;
    out.reserve(expected);
    size_t i = 0;
    while (out.size() < expected) {
        if (i >= srcSize) fail(name, baseOff + i, "RLE stream ended before image complete");
        const int8_t n = static_cast<int8_t>(src[i++]);
        if (n >= 0) {
            const size_t count = static_cast<size_t>(n) + 1;
            if (i + count > srcSize) fail(name, baseOff + i, "RLE literal run overruns chunk");
            out.insert(out.end(), src + i, src + i + count);
            i += count;
        } else if (n != -128) {  // -128 is a documented no-op
            const size_t count = static_cast<size_t>(1 - n);
            if (i >= srcSize) fail(name, baseOff + i, "RLE repeat run missing value byte");
            out.insert(out.end(), count, src[i++]);
        }
    }
    if (out.size() != expected)
        fail(name, baseOff, "RLE produced " + std::to_string(out.size()) + " bytes, expected " +
                                std::to_string(expected));
    return out;
}

}  // namespace

LbmImage parseLbm(const uint8_t* d, size_t size, const std::string& name) {
    if (!tagIs(d, size, 0, "FORM")) fail(name, 0, "not an IFF FORM file");
    if (!tagIs(d, size, 8, "PBM ")) {
        const std::string t(reinterpret_cast<const char*>(d + 8), size >= 12 ? 4 : 0);
        fail(name, 8, "FORM type '" + t + "' unsupported (expected 'PBM ')");
    }

    LbmImage out{};
    bool haveHeader = false, haveBody = false;
    int compression = -1;
    size_t off = 12;
    while (off + 8 <= size) {
        char id[5] = {};
        std::memcpy(id, d + off, 4);
        const uint32_t csize = u32be(d, size, off + 4, name);
        const size_t body = off + 8;
        if (body + csize > size)
            fail(name, off, std::string("chunk '") + id + "' overruns file");
        if (std::strcmp(id, "BMHD") == 0) {
            if (haveHeader) fail(name, off, "duplicate BMHD chunk");
            if (csize < 11) fail(name, body, "BMHD too small");
            out.width = u16be(d, size, body, name);
            out.height = u16be(d, size, body + 2, name);
            if (out.width <= 0 || out.height <= 0)
                fail(name, body, "degenerate dimensions " + std::to_string(out.width) + "x" +
                                     std::to_string(out.height));
            const int nPlanes = d[body + 8];
            compression = d[body + 10];
            if (nPlanes != 8)
                fail(name, body + 8,
                     "nPlanes " + std::to_string(nPlanes) + " (only 8-bit chunky supported)");
            if (compression != 0 && compression != 1)
                fail(name, body + 10, "unknown compression " + std::to_string(compression));
            haveHeader = true;
        } else if (std::strcmp(id, "CMAP") == 0) {
            const size_t n = std::min<size_t>(csize / 3, 256);
            for (size_t i = 0; i < n; ++i)
                out.palette[i] = Color{d[body + i * 3], d[body + i * 3 + 1], d[body + i * 3 + 2]};
        } else if (std::strcmp(id, "BODY") == 0) {
            if (!haveHeader) fail(name, off, "BODY before BMHD");
            if (haveBody) fail(name, off, "duplicate BODY chunk");
            // Deluxe Paint stores each row padded to an even byte count.
            const size_t paddedW = size_t(out.width) + (out.width & 1);
            const size_t expected = paddedW * out.height;
            std::vector<uint8_t> rows;
            if (compression == 0) {
                if (csize < expected) fail(name, body, "raw BODY smaller than image");
                rows.assign(d + body, d + body + expected);
            } else {
                rows = decodeByteRun1(d + body, csize, expected, name, body);
            }
            if (paddedW == size_t(out.width)) {
                out.pixels = std::move(rows);
            } else {
                out.pixels.reserve(size_t(out.width) * out.height);
                for (int y = 0; y < out.height; ++y)
                    out.pixels.insert(out.pixels.end(), rows.begin() + y * paddedW,
                                      rows.begin() + y * paddedW + out.width);
            }
            haveBody = true;
        }
        off = body + csize + (csize & 1);  // IFF chunks are word-aligned
    }
    if (!haveHeader) fail(name, size, "no BMHD chunk found");
    if (!haveBody) fail(name, size, "no BODY chunk found");
    return out;
}

LbmImage loadLbm(const std::filesystem::path& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error(path.string() + ": cannot open");
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(f)),
                               std::istreambuf_iterator<char>());
    if (f.bad()) throw std::runtime_error(path.string() + ": read error");
    return parseLbm(bytes.data(), bytes.size(), path.filename().string());
}

}  // namespace cwg2
