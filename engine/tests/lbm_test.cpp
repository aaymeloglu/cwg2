#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <string>
#include <vector>

#include "assets/lbm.h"

using namespace cwg2;

namespace {

void pushBe16(std::vector<uint8_t>& v, uint16_t x) {
    v.push_back(uint8_t(x >> 8));
    v.push_back(uint8_t(x & 0xFF));
}
void pushBe32(std::vector<uint8_t>& v, uint32_t x) {
    pushBe16(v, uint16_t(x >> 16));
    pushBe16(v, uint16_t(x & 0xFFFF));
}
void pushTag(std::vector<uint8_t>& v, const char* tag) {
    v.insert(v.end(), tag, tag + 4);
}
void pushChunk(std::vector<uint8_t>& v, const char* id, const std::vector<uint8_t>& body) {
    pushTag(v, id);
    pushBe32(v, uint32_t(body.size()));
    v.insert(v.end(), body.begin(), body.end());
    if (body.size() & 1) v.push_back(0);  // IFF chunks are word-aligned
}

std::vector<uint8_t> makeBmhd(uint16_t w, uint16_t h, uint8_t compression) {
    std::vector<uint8_t> b;
    pushBe16(b, w);
    pushBe16(b, h);
    pushBe16(b, 0);  // x
    pushBe16(b, 0);  // y
    b.push_back(8);            // nPlanes: 8-bit chunky
    b.push_back(0);            // masking
    b.push_back(compression);  // 0 raw, 1 ByteRun1
    b.push_back(0);            // pad
    pushBe16(b, 0);            // transparent color
    b.push_back(10);           // xAspect
    b.push_back(11);           // yAspect
    pushBe16(b, w);            // pageWidth
    pushBe16(b, h);            // pageHeight
    return b;
}

std::vector<uint8_t> makePbm(uint16_t w, uint16_t h, uint8_t compression,
                             const std::vector<uint8_t>& bodyBytes,
                             const std::vector<uint8_t>& cmapBytes) {
    std::vector<uint8_t> inner;
    pushTag(inner, "PBM ");  // FORM type
    pushChunk(inner, "BMHD", makeBmhd(w, h, compression));
    if (!cmapBytes.empty()) pushChunk(inner, "CMAP", cmapBytes);
    pushChunk(inner, "BODY", bodyBytes);
    std::vector<uint8_t> v;
    pushTag(v, "FORM");
    pushBe32(v, uint32_t(inner.size()));
    v.insert(v.end(), inner.begin(), inner.end());
    return v;
}

}  // namespace

TEST_CASE("decodes an uncompressed 4x2 PBM with palette") {
    std::vector<uint8_t> body = {0, 1, 2, 3, 3, 2, 1, 0};
    std::vector<uint8_t> cmap = {0, 0, 0, 255, 0, 0, 0, 255, 0, 0, 0, 255};  // 4 entries
    auto bytes = makePbm(4, 2, 0, body, cmap);
    LbmImage img = parseLbm(bytes.data(), bytes.size(), "t.lbm");
    CHECK(img.width == 4);
    CHECK(img.height == 2);
    REQUIRE(img.pixels.size() == 8);
    CHECK(img.pixels[0] == 0);
    CHECK(img.pixels[7] == 0);
    CHECK(img.palette[1].r == 255);
    CHECK(img.palette[2].g == 255);
    CHECK(img.palette[3].b == 255);
    CHECK(img.palette[200].r == 0);  // beyond CMAP: black
}

TEST_CASE("decodes ByteRun1 RLE") {
    // 0xFD = -3 -> repeat next byte 4x; 0x03 -> copy 4 literals. Total 8 = 4x2.
    std::vector<uint8_t> body = {0xFD, 0xAA, 0x03, 1, 2, 3, 4};
    auto bytes = makePbm(4, 2, 1, body, {});
    LbmImage img = parseLbm(bytes.data(), bytes.size(), "t.lbm");
    REQUIRE(img.pixels.size() == 8);
    CHECK(img.pixels[0] == 0xAA);
    CHECK(img.pixels[3] == 0xAA);
    CHECK(img.pixels[4] == 1);
    CHECK(img.pixels[7] == 4);
}

TEST_CASE("strips row padding for odd widths") {
    // Deluxe Paint pads rows to even byte counts: width 3 -> stored stride 4.
    std::vector<uint8_t> body = {1, 2, 3, 99, 4, 5, 6, 99};  // pad byte 99 dropped
    auto bytes = makePbm(3, 2, 0, body, {});
    LbmImage img = parseLbm(bytes.data(), bytes.size(), "t.lbm");
    REQUIRE(img.pixels.size() == 6);
    CHECK(img.pixels == std::vector<uint8_t>{1, 2, 3, 4, 5, 6});
}

TEST_CASE("rejects planar ILBM with a clear message") {
    std::vector<uint8_t> body = {0};
    auto bytes = makePbm(1, 1, 0, body, {});
    bytes[8] = 'I'; bytes[9] = 'L'; bytes[10] = 'B'; bytes[11] = 'M';
    try {
        parseLbm(bytes.data(), bytes.size(), "planar.lbm");
        FAIL("expected throw");
    } catch (const std::exception& e) {
        std::string msg = e.what();
        CHECK(msg.find("ILBM") != std::string::npos);
        CHECK(msg.find("PBM") != std::string::npos);
    }
}

TEST_CASE("rejects RLE stream that ends early, naming the offset") {
    std::vector<uint8_t> body = {0x03, 1, 2};  // promises 4 literals, gives 2
    auto bytes = makePbm(4, 2, 1, body, {});
    try {
        parseLbm(bytes.data(), bytes.size(), "trunc.lbm");
        FAIL("expected throw");
    } catch (const std::exception& e) {
        std::string msg = e.what();
        CHECK(msg.find("trunc.lbm") != std::string::npos);
        CHECK(msg.find("@") != std::string::npos);
    }
}

TEST_CASE("rejects duplicate BMHD") {
    std::vector<uint8_t> inner;
    pushTag(inner, "PBM ");
    pushChunk(inner, "BMHD", makeBmhd(1, 1, 0));
    pushChunk(inner, "BMHD", makeBmhd(1, 1, 0));
    pushChunk(inner, "BODY", {0, 0});
    std::vector<uint8_t> v;
    pushTag(v, "FORM");
    pushBe32(v, uint32_t(inner.size()));
    v.insert(v.end(), inner.begin(), inner.end());
    try {
        parseLbm(v.data(), v.size(), "dup.lbm");
        FAIL("expected throw");
    } catch (const std::exception& e) {
        CHECK(std::string(e.what()).find("duplicate BMHD") != std::string::npos);
    }
}

TEST_CASE("rejects duplicate BODY") {
    std::vector<uint8_t> inner;
    pushTag(inner, "PBM ");
    pushChunk(inner, "BMHD", makeBmhd(1, 1, 0));
    pushChunk(inner, "BODY", {0, 0});
    pushChunk(inner, "BODY", {0, 0});
    std::vector<uint8_t> v;
    pushTag(v, "FORM");
    pushBe32(v, uint32_t(inner.size()));
    v.insert(v.end(), inner.begin(), inner.end());
    try {
        parseLbm(v.data(), v.size(), "dup.lbm");
        FAIL("expected throw");
    } catch (const std::exception& e) {
        CHECK(std::string(e.what()).find("duplicate BODY") != std::string::npos);
    }
}

TEST_CASE("rejects duplicate CMAP") {
    std::vector<uint8_t> inner;
    pushTag(inner, "PBM ");
    pushChunk(inner, "BMHD", makeBmhd(1, 1, 0));
    pushChunk(inner, "CMAP", {0, 0, 0});
    pushChunk(inner, "CMAP", {0, 0, 0});
    pushChunk(inner, "BODY", {0, 0});
    std::vector<uint8_t> v;
    pushTag(v, "FORM");
    pushBe32(v, uint32_t(inner.size()));
    v.insert(v.end(), inner.begin(), inner.end());
    try {
        parseLbm(v.data(), v.size(), "dup.lbm");
        FAIL("expected throw");
    } catch (const std::exception& e) {
        CHECK(std::string(e.what()).find("duplicate CMAP") != std::string::npos);
    }
}

TEST_CASE("rejects missing BMHD") {
    std::vector<uint8_t> v;
    pushTag(v, "FORM");
    std::vector<uint8_t> inner;
    pushTag(inner, "PBM ");
    pushChunk(inner, "BODY", {0});
    pushBe32(v, uint32_t(inner.size()));
    v.insert(v.end(), inner.begin(), inner.end());
    try {
        parseLbm(v.data(), v.size(), "nohdr.lbm");
        FAIL("expected throw");
    } catch (const std::exception& e) {
        CHECK(std::string(e.what()).find("BMHD") != std::string::npos);
    }
}

TEST_CASE("rejects zero dimensions") {
    auto bytes = makePbm(0, 0, 0, {}, {});
    try {
        parseLbm(bytes.data(), bytes.size(), "zero.lbm");
        FAIL("expected throw");
    } catch (const std::exception& e) {
        CHECK(std::string(e.what()).find("degenerate dimensions") != std::string::npos);
    }
}
