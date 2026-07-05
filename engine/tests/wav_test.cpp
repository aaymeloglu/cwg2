#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <string>
#include <vector>

#include "assets/wav.h"

using namespace cwg2;

namespace {

void push16(std::vector<uint8_t>& v, uint16_t x) {
    v.push_back(uint8_t(x & 0xFF));
    v.push_back(uint8_t(x >> 8));
}
void push32(std::vector<uint8_t>& v, uint32_t x) {
    push16(v, uint16_t(x & 0xFFFF));
    push16(v, uint16_t(x >> 16));
}
void pushTag(std::vector<uint8_t>& v, const char* tag) {
    v.insert(v.end(), tag, tag + 4);
}

// Builds a minimal RIFF/WAVE PCM file around the given sample bytes.
std::vector<uint8_t> makeWav(uint32_t rate, uint16_t channels, uint16_t bits,
                             const std::vector<uint8_t>& samples) {
    std::vector<uint8_t> v;
    pushTag(v, "RIFF");
    push32(v, 0);  // RIFF size — parser must not rely on it
    pushTag(v, "WAVE");
    pushTag(v, "fmt ");
    push32(v, 16);
    push16(v, 1);  // PCM
    push16(v, channels);
    push32(v, rate);
    push32(v, rate * channels * (bits / 8));  // byte rate
    push16(v, uint16_t(channels * (bits / 8)));  // block align
    push16(v, bits);
    pushTag(v, "data");
    push32(v, uint32_t(samples.size()));
    v.insert(v.end(), samples.begin(), samples.end());
    if (samples.size() & 1) v.push_back(0);  // chunk pad byte
    return v;
}

}  // namespace

TEST_CASE("parses 8-bit mono PCM") {
    auto bytes = makeWav(11025, 1, 8, {0x80, 0x7F, 0x81, 0xFF});
    WavSound s = parseWav(bytes.data(), bytes.size(), "t.wav");
    CHECK(s.sampleRate == 11025);
    CHECK(s.channels == 1);
    CHECK(s.bitsPerSample == 8);
    REQUIRE(s.samples.size() == 4);
    CHECK(s.samples[0] == 0x80);
    CHECK(s.samples[3] == 0xFF);
}

TEST_CASE("parses 16-bit stereo PCM") {
    auto bytes = makeWav(22050, 2, 16, {0x00, 0x01, 0x02, 0x03});
    WavSound s = parseWav(bytes.data(), bytes.size(), "t.wav");
    CHECK(s.sampleRate == 22050);
    CHECK(s.channels == 2);
    CHECK(s.bitsPerSample == 16);
    CHECK(s.samples.size() == 4);
}

TEST_CASE("skips unknown chunks, including odd-size padding") {
    // A 3-byte junk chunk before fmt/data exercises word-aligned chunk walking.
    std::vector<uint8_t> v;
    pushTag(v, "RIFF");
    push32(v, 0);
    pushTag(v, "WAVE");
    pushTag(v, "JUNK");
    push32(v, 3);
    v.insert(v.end(), {1, 2, 3, 0});  // 3 bytes + pad
    auto rest = makeWav(22050, 1, 8, {9, 9});
    v.insert(v.end(), rest.begin() + 12, rest.end());  // append fmt+data chunks
    WavSound s = parseWav(v.data(), v.size(), "t.wav");
    CHECK(s.sampleRate == 22050);
    CHECK(s.samples.size() == 2);
}

TEST_CASE("rejects non-RIFF data with offset in message") {
    std::vector<uint8_t> junk = {'N', 'O', 'P', 'E', 0, 0, 0, 0};
    try {
        parseWav(junk.data(), junk.size(), "bad.wav");
        FAIL("expected throw");
    } catch (const std::exception& e) {
        std::string msg = e.what();
        CHECK(msg.find("bad.wav") != std::string::npos);
        CHECK(msg.find("@0") != std::string::npos);
        CHECK(msg.find("RIFF") != std::string::npos);
    }
}

TEST_CASE("rejects non-PCM format tag") {
    auto bytes = makeWav(22050, 1, 8, {1});
    bytes[20] = 2;  // wFormatTag: 2 = ADPCM
    try {
        parseWav(bytes.data(), bytes.size(), "adpcm.wav");
        FAIL("expected throw");
    } catch (const std::exception& e) {
        CHECK(std::string(e.what()).find("PCM") != std::string::npos);
    }
}

TEST_CASE("rejects data chunk overrunning the file") {
    auto bytes = makeWav(22050, 1, 8, {1, 2, 3, 4});
    bytes.resize(bytes.size() - 2);  // truncate inside data
    try {
        parseWav(bytes.data(), bytes.size(), "trunc.wav");
        FAIL("expected throw");
    } catch (const std::exception& e) {
        CHECK(std::string(e.what()).find("overruns") != std::string::npos);
    }
}

TEST_CASE("rejects fmt chunk too small") {
    // Hand-build: RIFF+WAVE, a fmt chunk declaring only 2 body bytes, then a
    // valid data chunk. Fields must not be read past the declared fmt body.
    std::vector<uint8_t> v;
    pushTag(v, "RIFF");
    push32(v, 0);
    pushTag(v, "WAVE");
    pushTag(v, "fmt ");
    push32(v, 2);
    push16(v, 1);  // 2-byte body: wFormatTag only
    pushTag(v, "data");
    push32(v, 2);
    v.insert(v.end(), {9, 9});
    try {
        parseWav(v.data(), v.size(), "smallfmt.wav");
        FAIL("expected throw");
    } catch (const std::exception& e) {
        CHECK(std::string(e.what()).find("too small") != std::string::npos);
    }
}

TEST_CASE("rejects 3-channel audio") {
    auto bytes = makeWav(22050, 3, 8, {1, 2});
    try {
        parseWav(bytes.data(), bytes.size(), "3ch.wav");
        FAIL("expected throw");
    } catch (const std::exception& e) {
        CHECK(std::string(e.what()).find("channel") != std::string::npos);
    }
}

TEST_CASE("rejects 24-bit samples") {
    auto bytes = makeWav(22050, 1, 24, {1, 2, 3});
    try {
        parseWav(bytes.data(), bytes.size(), "24bit.wav");
        FAIL("expected throw");
    } catch (const std::exception& e) {
        CHECK(std::string(e.what()).find("bits") != std::string::npos);
    }
}

TEST_CASE("rejects missing fmt chunk") {
    std::vector<uint8_t> v;
    pushTag(v, "RIFF");
    push32(v, 0);
    pushTag(v, "WAVE");
    pushTag(v, "data");
    push32(v, 2);
    v.insert(v.end(), {9, 9});
    try {
        parseWav(v.data(), v.size(), "nofmt.wav");
        FAIL("expected throw");
    } catch (const std::exception& e) {
        CHECK(std::string(e.what()).find("fmt") != std::string::npos);
    }
}

TEST_CASE("rejects missing data chunk") {
    auto full = makeWav(22050, 1, 8, {9, 9});
    // Keep RIFF+WAVE header (12) plus the fmt chunk (8 header + 16 body).
    std::vector<uint8_t> v(full.begin(), full.begin() + 12 + 8 + 16);
    try {
        parseWav(v.data(), v.size(), "nodata.wav");
        FAIL("expected throw");
    } catch (const std::exception& e) {
        CHECK(std::string(e.what()).find("data") != std::string::npos);
    }
}

TEST_CASE("rejects duplicate data chunk") {
    auto v = makeWav(22050, 1, 8, {9, 9});
    pushTag(v, "data");
    push32(v, 2);
    v.insert(v.end(), {7, 7});
    try {
        parseWav(v.data(), v.size(), "dupdata.wav");
        FAIL("expected throw");
    } catch (const std::exception& e) {
        CHECK(std::string(e.what()).find("duplicate") != std::string::npos);
    }
}

TEST_CASE("rejects zero sample rate") {
    auto bytes = makeWav(0, 1, 8, {1, 2});
    try {
        parseWav(bytes.data(), bytes.size(), "zerorate.wav");
        FAIL("expected throw");
    } catch (const std::exception& e) {
        CHECK(std::string(e.what()).find("degenerate sample rate") != std::string::npos);
    }
}
