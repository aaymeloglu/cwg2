#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <string>
#include <vector>

#include "assets/pcx.h"

using namespace cwg2;

namespace {

// Builds a minimal 8-bit single-plane PCX: 128-byte header, RLE body,
// 0x0C marker + 768-byte palette trailer.
std::vector<uint8_t> makePcx(uint16_t w, uint16_t h, uint16_t bytesPerLine,
                             const std::vector<uint8_t>& rleBody) {
    std::vector<uint8_t> v(128, 0);
    v[0] = 0x0A;  // manufacturer
    v[1] = 5;     // version
    v[2] = 1;     // encoding: RLE
    v[3] = 8;     // bits per pixel
    // xmin=0, ymin=0 already zero; xmax/ymax:
    v[8] = uint8_t((w - 1) & 0xFF);
    v[9] = uint8_t((w - 1) >> 8);
    v[10] = uint8_t((h - 1) & 0xFF);
    v[11] = uint8_t((h - 1) >> 8);
    v[65] = 1;  // planes
    v[66] = uint8_t(bytesPerLine & 0xFF);
    v[67] = uint8_t(bytesPerLine >> 8);
    v.insert(v.end(), rleBody.begin(), rleBody.end());
    v.push_back(0x0C);
    for (int i = 0; i < 256; ++i) {
        v.push_back(uint8_t(i));        // r
        v.push_back(uint8_t(255 - i));  // g
        v.push_back(uint8_t(i / 2));    // b
    }
    return v;
}

}  // namespace

TEST_CASE("decodes RLE PCX with palette") {
    // 4x2, bytesPerLine 4. Row 1: run of 4 x value 7 (0xC4 0x07).
    // Row 2: literal 1,2 then run of 2 x 9 (0xC2 0x09). Literals < 0xC0 are raw.
    std::vector<uint8_t> body = {0xC4, 0x07, 0x01, 0x02, 0xC2, 0x09};
    auto v = makePcx(4, 2, 4, body);
    IndexedImage img = parsePcx(v.data(), v.size(), "t.pcx");
    CHECK(img.width == 4);
    CHECK(img.height == 2);
    REQUIRE(img.pixels.size() == 8);
    CHECK(img.pixels[0] == 7);
    CHECK(img.pixels[3] == 7);
    CHECK(img.pixels[4] == 1);
    CHECK(img.pixels[5] == 2);
    CHECK(img.pixels[6] == 9);
    CHECK(img.pixels[7] == 9);
    CHECK(img.palette[10].r == 10);
    CHECK(img.palette[10].g == 245);
    CHECK(img.palette[10].b == 5);
}

TEST_CASE("strips padding when bytesPerLine exceeds width") {
    // width 3, bytesPerLine 4: one pad byte per row, dropped.
    std::vector<uint8_t> body = {0x01, 0x02, 0x03, 0x63,  // row 0 + pad 0x63
                                 0x04, 0x05, 0x06, 0x63};
    auto v = makePcx(3, 2, 4, body);
    IndexedImage img = parsePcx(v.data(), v.size(), "t.pcx");
    REQUIRE(img.pixels.size() == 6);
    CHECK(img.pixels == std::vector<uint8_t>{1, 2, 3, 4, 5, 6});
}

TEST_CASE("rejects wrong magic / unsupported format loudly") {
    std::vector<uint8_t> junk(200, 0);
    try {
        parsePcx(junk.data(), junk.size(), "bad.pcx");
        FAIL("expected throw");
    } catch (const std::exception& e) {
        CHECK(std::string(e.what()).find("bad.pcx") != std::string::npos);
    }
    auto v = makePcx(2, 1, 2, {0x01, 0x02});
    v[3] = 4;  // bits per pixel: unsupported
    try {
        parsePcx(v.data(), v.size(), "bpp.pcx");
        FAIL("expected throw");
    } catch (const std::exception& e) {
        CHECK(std::string(e.what()).find("bits") != std::string::npos);
    }
}

TEST_CASE("rejects unsupported PCX version") {
    auto v = makePcx(2, 1, 2, {0x01, 0x02});
    v[1] = 3;  // version: unsupported (all shipped OVWs are version 5)
    try {
        parsePcx(v.data(), v.size(), "oldver.pcx");
        FAIL("expected throw");
    } catch (const std::exception& e) {
        CHECK(std::string(e.what()).find("version") != std::string::npos);
    }
}

TEST_CASE("rejects missing palette trailer") {
    auto v = makePcx(2, 1, 2, {0x01, 0x02});
    v.resize(v.size() - 769);  // chop marker + palette
    try {
        parsePcx(v.data(), v.size(), "nopal.pcx");
        FAIL("expected throw");
    } catch (const std::exception& e) {
        CHECK(std::string(e.what()).find("palette") != std::string::npos);
    }
}

TEST_CASE("rejects RLE overrun of the pixel area") {
    // Run of 4 but bytesPerLine*height is 2.
    auto v = makePcx(2, 1, 2, {0xC4, 0x07});
    try {
        parsePcx(v.data(), v.size(), "over.pcx");
        FAIL("expected throw");
    } catch (const std::exception& e) {
        CHECK(std::string(e.what()).find("over.pcx") != std::string::npos);
    }
}
