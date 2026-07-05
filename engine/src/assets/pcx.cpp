#include "assets/pcx.h"

#include <stdexcept>
#include <string>
#include <vector>

#include "assets/file_bytes.h"

namespace cwg2 {
namespace {

[[noreturn]] void fail(const std::string& name, size_t off, const std::string& what) {
    throw std::runtime_error(name + " @" + std::to_string(off) + ": " + what);
}

uint16_t u16le(const uint8_t* d, size_t off) {
    return static_cast<uint16_t>(d[off] | (d[off + 1] << 8));
}

}  // namespace

IndexedImage parsePcx(const uint8_t* data, size_t size, const std::string& name) {
    if (size < 128 + 769) fail(name, 0, "too small for a paletted PCX");
    if (data[0] != 0x0A) fail(name, 0, "not a PCX (manufacturer byte)");
    if (data[1] != 5) fail(name, 1, "unsupported PCX version " + std::to_string(data[1]));
    if (data[2] != 1) fail(name, 2, "unsupported encoding " + std::to_string(data[2]));
    if (data[3] != 8) fail(name, 3, "unsupported bits/pixel " + std::to_string(data[3]));
    if (data[65] != 1) fail(name, 65, "unsupported plane count " + std::to_string(data[65]));

    const int xmin = u16le(data, 4), ymin = u16le(data, 6);
    const int xmax = u16le(data, 8), ymax = u16le(data, 10);
    const int width = xmax - xmin + 1;
    const int height = ymax - ymin + 1;
    if (width <= 0 || height <= 0)
        fail(name, 4, "degenerate dimensions " + std::to_string(width) + "x" +
                          std::to_string(height));
    const size_t bytesPerLine = u16le(data, 66);
    if (bytesPerLine < size_t(width)) fail(name, 66, "bytesPerLine smaller than width");

    // Palette trailer: 0x0C marker + 768 bytes at end of file.
    const size_t palOff = size - 769;
    if (data[palOff] != 0x0C) fail(name, palOff, "missing 256-color palette trailer");

    IndexedImage out;
    out.width = width;
    out.height = height;
    for (int i = 0; i < 256; ++i)
        out.palette[i] = Color{data[palOff + 1 + i * 3], data[palOff + 2 + i * 3],
                               data[palOff + 3 + i * 3]};

    // RLE-decode the full scanline area, then strip per-row padding.
    const size_t expected = bytesPerLine * size_t(height);
    std::vector<uint8_t> rows;
    rows.reserve(expected);
    size_t i = 128;
    while (rows.size() < expected) {
        if (i >= palOff) fail(name, i, "RLE data ended before image complete");
        const uint8_t b = data[i++];
        if ((b & 0xC0) == 0xC0) {
            const size_t count = b & 0x3F;
            if (i >= palOff) fail(name, i, "RLE run missing value byte");
            if (rows.size() + count > expected)
                fail(name, i, "RLE run overruns image area");
            rows.insert(rows.end(), count, data[i++]);
        } else {
            rows.push_back(b);
        }
    }
    if (bytesPerLine == size_t(width)) {
        out.pixels = std::move(rows);
    } else {
        out.pixels.reserve(size_t(width) * height);
        for (int y = 0; y < height; ++y)
            out.pixels.insert(out.pixels.end(), rows.begin() + y * bytesPerLine,
                              rows.begin() + y * bytesPerLine + width);
    }
    return out;
}

IndexedImage loadPcx(const std::filesystem::path& path) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parsePcx(bytes.data(), bytes.size(), path.string());
}

}  // namespace cwg2
