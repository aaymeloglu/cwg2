# Stage 1: Asset Toolkit — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The engine's asset layer (PBM-LBM images, PCM WAV audio, Smacker video via vendored libsmacker) plus a `cwg2tool` binary that views/plays/inspects every asset on the CD, proven by corpus tests over all 427 media files.

**Architecture:** New pure library `cwg2_assets` (engine/src/assets/) mirrors `cwg2_platform`'s headless-testability contract; libsmacker is vendored behind our own `SmkVideo` interface. SDL-touching additions (RAII wrappers, `AudioOutput`) go in a new `cwg2_sdl` library so `cwg2_platform` stays SDL-free. One tool binary with subcommands.

**Tech Stack:** C++20, SDL2, Catch2 v3, libsmacker (greg-kennedy/libsmacker @ `76094fb9c8e98bd5fac982c504e8d9aeff3ece01`, LGPL-2.1).

**Context for the engineer:** Repo `/Users/aaymeloglu/git/cwg2`, spec `docs/superpowers/specs/2026-07-05-stage1-asset-toolkit-design.md`. Stage 0 built: `cwg2_platform` (IndexedFramebuffer + `integerScaleFactor` in `engine/src/platform/framebuffer.{h,cpp}`), a `cwg2` demo exe, Catch2 tests, build dir `build/` (Ninja). Game data (gitignored): `iso/` — 173 `.LBM` (all `FORM…PBM `, chunky 8-bit, ByteRun1 or raw; 116 at 640×480, 57 at 320×240), 113 `.WAV` (PCM: 8-bit mono 11025/22050, 8-bit stereo 22050, one 16-bit stereo 22050), 141 `.SMK` (all SMK2). Never commit anything under `iso/` or `gamefiles/`.

**Corpus facts the tests encode:** exactly 173 LBM / 113 WAV / 141 SMK files under `iso/` (recursive, case-insensitive extension match). LBM dims are always 640×480 or 320×240.

---

### Task 1: Vendor libsmacker

**Files:**
- Modify: `engine/CMakeLists.txt`

- [ ] **Step 1: Enable C and fetch libsmacker**

In `engine/CMakeLists.txt`, change the project line:

```cmake
project(cwg2 C CXX)
```

(libsmacker is C; the project currently enables only CXX.)

Then insert after the `find_package(SDL2 REQUIRED CONFIG)` line:

```cmake
# --- Third-party: libsmacker (Smacker video decoder, LGPL-2.1) ---
include(FetchContent)
FetchContent_Declare(
  libsmacker
  GIT_REPOSITORY https://github.com/greg-kennedy/libsmacker.git
  GIT_TAG        76094fb9c8e98bd5fac982c504e8d9aeff3ece01
)
FetchContent_MakeAvailable(libsmacker)
add_library(smacker STATIC ${libsmacker_SOURCE_DIR}/smacker.c)
# SYSTEM: third-party header, exempt from our warning flags.
target_include_directories(smacker SYSTEM PUBLIC ${libsmacker_SOURCE_DIR})
```

Note: the repo has no CMakeLists.txt, so `FetchContent_MakeAvailable` only downloads it; we define the target ourselves. There's already an `include(FetchContent)` further down (Catch2) — that's harmless, but you may delete the duplicate `include` line in the Catch2 block if you prefer.

- [ ] **Step 2: Build**

Run: `cmake --build build 2>&1 | tail -5`
Expected: reconfigures, fetches libsmacker, compiles `smacker.c`, links everything cleanly. (Nothing uses the target yet — this proves the vendoring works.)

- [ ] **Step 3: Commit**

```bash
git add engine/CMakeLists.txt
git commit -m "build: vendor libsmacker (pinned) as a static library"
```

---

### Task 2: WAV parser (TDD)

**Files:**
- Create: `engine/src/assets/wav.h`
- Create: `engine/src/assets/wav.cpp`
- Create: `engine/tests/wav_test.cpp`
- Modify: `engine/CMakeLists.txt`

- [ ] **Step 1: Write the failing tests**

`engine/tests/wav_test.cpp`:

```cpp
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
    // Fix nothing else: declared data size now exceeds the file.
    try {
        parseWav(bytes.data(), bytes.size(), "trunc.wav");
        FAIL("expected throw");
    } catch (const std::exception& e) {
        CHECK(std::string(e.what()).find("overruns") != std::string::npos);
    }
}
```

- [ ] **Step 2: Add header + stub, wire CMake, verify red**

`engine/src/assets/wav.h`:

```cpp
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
```

`engine/src/assets/wav.cpp` — just `#include "assets/wav.h"` for now.

In `engine/CMakeLists.txt`, insert after the `cwg2_platform` block:

```cmake
add_library(cwg2_assets src/assets/wav.cpp)
target_include_directories(cwg2_assets PUBLIC src)
target_compile_options(cwg2_assets PRIVATE -Wall -Wextra)
target_link_libraries(cwg2_assets PUBLIC cwg2_platform)
```

Add `tests/wav_test.cpp` to the `cwg2_tests` sources and `cwg2_assets` to its link libraries:

```cmake
add_executable(cwg2_tests tests/sanity_test.cpp tests/framebuffer_test.cpp tests/wav_test.cpp)
target_link_libraries(cwg2_tests PRIVATE cwg2_platform cwg2_assets Catch2::Catch2WithMain)
```

Run: `cmake --build build 2>&1 | tail -10`
Expected: link errors — undefined `cwg2::parseWav`.

- [ ] **Step 3: Implement**

`engine/src/assets/wav.cpp`:

```cpp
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
            const uint16_t fmt = u16le(d, size, body, name);
            if (fmt != 1) fail(name, body, "not PCM (wFormatTag=" + std::to_string(fmt) + ")");
            out.channels = u16le(d, size, body + 2, name);
            out.sampleRate = static_cast<int>(u32le(d, size, body + 4, name));
            out.bitsPerSample = u16le(d, size, body + 14, name);
            if (out.channels != 1 && out.channels != 2)
                fail(name, body + 2, "unexpected channel count " + std::to_string(out.channels));
            if (out.bitsPerSample != 8 && out.bitsPerSample != 16)
                fail(name, body + 14, "unexpected bits/sample " + std::to_string(out.bitsPerSample));
            haveFmt = true;
        } else if (isData) {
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
    return parseWav(bytes.data(), bytes.size(), path.filename().string());
}

}  // namespace cwg2
```

- [ ] **Step 4: Verify green**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: `100% tests passed` (13 tests: 7 prior + 6 new).

- [ ] **Step 5: Commit**

```bash
git add engine
git commit -m "feat: RIFF/WAVE PCM parser in new cwg2_assets library"
```

---

### Task 3: PBM-LBM parser (TDD)

**Files:**
- Create: `engine/src/assets/lbm.h`
- Create: `engine/src/assets/lbm.cpp`
- Create: `engine/tests/lbm_test.cpp`
- Modify: `engine/CMakeLists.txt`

- [ ] **Step 1: Write the failing tests**

`engine/tests/lbm_test.cpp`:

```cpp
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
```

- [ ] **Step 2: Add header + stub, wire CMake, verify red**

`engine/src/assets/lbm.h`:

```cpp
#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "platform/framebuffer.h"  // Color

namespace cwg2 {

struct LbmImage {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> pixels;       // width*height palette indices, row-major
    std::array<Color, 256> palette{};  // CMAP entries; entries beyond CMAP are black
};

// Parses an in-memory IFF "PBM " file — PC Deluxe Paint chunky 8-bit, the only
// LBM variant in the game data. Rows are stored padded to even byte counts;
// the pad column is stripped. Planar ILBM is rejected, not guessed at.
// Throws std::runtime_error naming the file, byte offset, and expected-vs-found.
LbmImage parseLbm(const uint8_t* data, size_t size, const std::string& name);

LbmImage loadLbm(const std::filesystem::path& path);

}  // namespace cwg2
```

`engine/src/assets/lbm.cpp` — just `#include "assets/lbm.h"`.

CMake: add `src/assets/lbm.cpp` to `cwg2_assets` sources and `tests/lbm_test.cpp` to `cwg2_tests` sources.

Run: `cmake --build build 2>&1 | tail -10`
Expected: link errors — undefined `cwg2::parseLbm`.

- [ ] **Step 3: Implement**

`engine/src/assets/lbm.cpp`:

```cpp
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
            if (csize < 11) fail(name, body, "BMHD too small");
            out.width = u16be(d, size, body, name);
            out.height = u16be(d, size, body + 2, name);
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
    return parseLbm(bytes.data(), bytes.size(), path.filename().string());
}

}  // namespace cwg2
```

- [ ] **Step 4: Verify green**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: `100% tests passed` (19 tests).

- [ ] **Step 5: Commit**

```bash
git add engine
git commit -m "feat: IFF PBM (chunky LBM) parser with ByteRun1 decompression"
```

---

### Task 4: Corpus tests for LBM + WAV

**Files:**
- Create: `engine/tests/corpus_test.cpp`
- Modify: `engine/CMakeLists.txt`

- [ ] **Step 1: Write the corpus tests**

`engine/tests/corpus_test.cpp`:

```cpp
// Exhaustive tests over the real game data (gitignored, so optional):
// located via CWG2_DATA env var, defaulting to <repo>/iso. SKIPs when absent.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "assets/lbm.h"
#include "assets/wav.h"

namespace fs = std::filesystem;
using namespace cwg2;

namespace {

fs::path dataRoot() {
    if (const char* env = std::getenv("CWG2_DATA")) return fs::path(env);
    return fs::path(CWG2_REPO_ROOT) / "iso";
}

std::vector<fs::path> collect(const fs::path& root, const std::string& wantExt) {
    std::vector<fs::path> out;
    for (const auto& e : fs::recursive_directory_iterator(root)) {
        if (!e.is_regular_file()) continue;
        std::string ext = e.path().extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(),
                       [](unsigned char c) { return char(std::tolower(c)); });
        if (ext == wantExt) out.push_back(e.path());
    }
    std::sort(out.begin(), out.end());
    return out;
}

}  // namespace

TEST_CASE("corpus: every shipped LBM decodes", "[corpus]") {
    const fs::path root = dataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const auto files = collect(root, ".lbm");
    CHECK(files.size() == 173);
    for (const auto& f : files) {
        INFO(f.string());
        const LbmImage img = loadLbm(f);
        const bool knownDims = (img.width == 640 && img.height == 480) ||
                               (img.width == 320 && img.height == 240);
        CHECK(knownDims);
        CHECK(img.pixels.size() == size_t(img.width) * img.height);
    }
}

TEST_CASE("corpus: every shipped WAV parses", "[corpus]") {
    const fs::path root = dataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const auto files = collect(root, ".wav");
    CHECK(files.size() == 113);
    for (const auto& f : files) {
        INFO(f.string());
        const WavSound s = loadWav(f);
        CHECK((s.sampleRate == 11025 || s.sampleRate == 22050));
        CHECK(!s.samples.empty());
    }
}
```

- [ ] **Step 2: Wire CMake**

Add `tests/corpus_test.cpp` to `cwg2_tests` sources, and after the `add_executable(cwg2_tests ...)` line add:

```cmake
target_compile_definitions(cwg2_tests PRIVATE CWG2_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
```

- [ ] **Step 3: Run and verify against the real data**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: `100% tests passed` (21 tests) — the two corpus tests run against `iso/` and pass: exactly 173 LBMs all decoding at known dimensions, exactly 113 WAVs all PCM at 11025/22050 Hz. This is the moment hand-written parsers meet 1997 reality; if a file fails, the error names it and the offset — investigate before weakening any check (the parser is probably wrong, not the file).

- [ ] **Step 4: Commit**

```bash
git add engine
git commit -m "test: corpus tests — all 173 LBMs and 113 WAVs parse"
```

---

### Task 5: Generalize integerScaleFactor (TDD)

The viewer needs scaling for 320×240 images and SMK videos of arbitrary size, not just the 640×480 framebuffer.

**Files:**
- Modify: `engine/src/platform/framebuffer.h`
- Modify: `engine/src/platform/framebuffer.cpp`
- Modify: `engine/tests/framebuffer_test.cpp`

- [ ] **Step 1: Write the failing test** (append to `engine/tests/framebuffer_test.cpp`)

```cpp
TEST_CASE("integerScaleFactor scales arbitrary source sizes") {
    REQUIRE(integerScaleFactor(320, 240, 1512, 982) == 4);
    REQUIRE(integerScaleFactor(320, 240, 640, 480) == 2);
    REQUIRE(integerScaleFactor(800, 600, 640, 480) == 1);  // too big: clamp to 1
}
```

- [ ] **Step 2: Verify red**

Run: `cmake --build build 2>&1 | tail -5`
Expected: compile error — no 4-argument overload.

- [ ] **Step 3: Implement**

In `framebuffer.h`, replace the existing `integerScaleFactor` declaration + comment with:

```cpp
// Largest integer N such that srcW*N x srcH*N fits in (displayW, displayH).
// Never less than 1 — on tiny displays the window simply overflows.
int integerScaleFactor(int srcW, int srcH, int displayW, int displayH);

// The 640x480 game screen against a display.
int integerScaleFactor(int displayW, int displayH);
```

In `framebuffer.cpp`, replace the existing definition with:

```cpp
int integerScaleFactor(int srcW, int srcH, int displayW, int displayH) {
    const int sx = displayW / srcW;
    const int sy = displayH / srcH;
    const int s = sx < sy ? sx : sy;
    return s < 1 ? 1 : s;
}

int integerScaleFactor(int displayW, int displayH) {
    return integerScaleFactor(IndexedFramebuffer::kWidth, IndexedFramebuffer::kHeight,
                              displayW, displayH);
}
```

- [ ] **Step 4: Verify green**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: `100% tests passed` (22 tests).

- [ ] **Step 5: Commit**

```bash
git add engine
git commit -m "feat: integerScaleFactor overload for arbitrary source sizes"
```

---

### Task 6: SDL RAII wrappers + AudioOutput; migrate main.cpp

Folds in the Stage 0 review carryover: no more leaks on early-exit, and each SDL create reports its own error.

**Files:**
- Create: `engine/src/platform/sdl_raii.h`
- Create: `engine/src/platform/audio_output.h`
- Create: `engine/src/platform/audio_output.cpp`
- Modify: `engine/src/main.cpp`
- Modify: `engine/CMakeLists.txt`

- [ ] **Step 1: Write the RAII header**

`engine/src/platform/sdl_raii.h`:

```cpp
#pragma once

#include <SDL.h>

#include <memory>
#include <stdexcept>
#include <string>

namespace cwg2::sdl {

// Throwing RAII wrappers for the SDL objects the engine uses. Each create
// helper reports its own SDL_GetError so a failure names the actual culprit.

struct Init {
    explicit Init(Uint32 flags) {
        if (SDL_Init(flags) != 0)
            throw std::runtime_error(std::string("SDL_Init failed: ") + SDL_GetError());
    }
    ~Init() { SDL_Quit(); }
    Init(const Init&) = delete;
    Init& operator=(const Init&) = delete;
};

struct WindowDeleter {
    void operator()(SDL_Window* p) const { SDL_DestroyWindow(p); }
};
struct RendererDeleter {
    void operator()(SDL_Renderer* p) const { SDL_DestroyRenderer(p); }
};
struct TextureDeleter {
    void operator()(SDL_Texture* p) const { SDL_DestroyTexture(p); }
};

using WindowPtr = std::unique_ptr<SDL_Window, WindowDeleter>;
using RendererPtr = std::unique_ptr<SDL_Renderer, RendererDeleter>;
using TexturePtr = std::unique_ptr<SDL_Texture, TextureDeleter>;

inline WindowPtr createWindow(const char* title, int w, int h) {
    SDL_Window* p = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, w, h,
                                     SDL_WINDOW_ALLOW_HIGHDPI);
    if (!p) throw std::runtime_error(std::string("SDL_CreateWindow failed: ") + SDL_GetError());
    return WindowPtr(p);
}

inline RendererPtr createRenderer(SDL_Window* w) {
    SDL_Renderer* p =
        SDL_CreateRenderer(w, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!p) throw std::runtime_error(std::string("SDL_CreateRenderer failed: ") + SDL_GetError());
    return RendererPtr(p);
}

// Streaming RGBA32 texture with nearest-neighbor scaling (crisp game pixels).
inline TexturePtr createStreamingTexture(SDL_Renderer* r, int w, int h) {
    SDL_Texture* p =
        SDL_CreateTexture(r, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, w, h);
    if (!p) throw std::runtime_error(std::string("SDL_CreateTexture failed: ") + SDL_GetError());
    SDL_SetTextureScaleMode(p, SDL_ScaleModeNearest);
    return TexturePtr(p);
}

}  // namespace cwg2::sdl
```

- [ ] **Step 2: Write AudioOutput**

`engine/src/platform/audio_output.h`:

```cpp
#pragma once

#include <SDL.h>

#include <cstddef>
#include <cstdint>

namespace cwg2 {

// Single-stream PCM output on SDL's queue API. No mixing — Stage 1 plays one
// sound at a time; a mixer arrives when gameplay needs simultaneous streams.
// Requires SDL_INIT_AUDIO before construction. Starts paused; call pause(false).
class AudioOutput {
public:
    // bitsPerSample: 8 (unsigned) or 16 (signed little-endian) — the two
    // formats present in the game data. Throws std::runtime_error on failure.
    AudioOutput(int sampleRate, int channels, int bitsPerSample);
    ~AudioOutput();
    AudioOutput(const AudioOutput&) = delete;
    AudioOutput& operator=(const AudioOutput&) = delete;

    void queue(const uint8_t* data, size_t bytes);
    size_t queuedBytes() const;
    void pause(bool paused);

private:
    SDL_AudioDeviceID dev_ = 0;
};

}  // namespace cwg2
```

`engine/src/platform/audio_output.cpp`:

```cpp
#include "platform/audio_output.h"

#include <stdexcept>
#include <string>

namespace cwg2 {

AudioOutput::AudioOutput(int sampleRate, int channels, int bitsPerSample) {
    SDL_AudioSpec want{};
    want.freq = sampleRate;
    want.channels = static_cast<Uint8>(channels);
    want.samples = 2048;
    if (bitsPerSample == 8) {
        want.format = AUDIO_U8;
    } else if (bitsPerSample == 16) {
        want.format = AUDIO_S16LSB;
    } else {
        throw std::runtime_error("AudioOutput: unsupported bits/sample " +
                                 std::to_string(bitsPerSample));
    }
    SDL_AudioSpec have{};
    dev_ = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);  // 0: no format changes
    if (dev_ == 0)
        throw std::runtime_error(std::string("SDL_OpenAudioDevice failed: ") + SDL_GetError());
}

AudioOutput::~AudioOutput() { SDL_CloseAudioDevice(dev_); }

void AudioOutput::queue(const uint8_t* data, size_t bytes) {
    if (SDL_QueueAudio(dev_, data, static_cast<Uint32>(bytes)) != 0)
        throw std::runtime_error(std::string("SDL_QueueAudio failed: ") + SDL_GetError());
}

size_t AudioOutput::queuedBytes() const { return SDL_GetQueuedAudioSize(dev_); }

void AudioOutput::pause(bool paused) { SDL_PauseAudioDevice(dev_, paused ? 1 : 0); }

}  // namespace cwg2
```

- [ ] **Step 3: Wire CMake and migrate main.cpp**

In `engine/CMakeLists.txt`, after the `cwg2_assets` block:

```cmake
add_library(cwg2_sdl src/platform/audio_output.cpp)
target_include_directories(cwg2_sdl PUBLIC src)
target_compile_options(cwg2_sdl PRIVATE -Wall -Wextra)
target_link_libraries(cwg2_sdl PUBLIC SDL2::SDL2)
```

Change the `cwg2` executable's link line to:

```cmake
target_link_libraries(cwg2 PRIVATE cwg2_platform cwg2_sdl)
```

Replace `engine/src/main.cpp` in full:

```cpp
#include <SDL.h>

#include <cstdio>
#include <vector>

#include "platform/framebuffer.h"
#include "platform/sdl_raii.h"

using cwg2::Color;
using cwg2::IndexedFramebuffer;

namespace {

// 16x16 grid of 40x30-pixel cells, one per palette index, with an RGB ramp
// palette. Exists only to prove the indexed->RGBA->texture path end to end.
void fillTestPattern(IndexedFramebuffer& fb) {
    for (int i = 0; i < 256; ++i) {
        auto r = static_cast<uint8_t>((i % 16) * 17);
        auto g = static_cast<uint8_t>((i / 16) * 17);
        auto b = static_cast<uint8_t>(255 - (i % 16) * 17);
        fb.setPalette(i, Color{r, g, b});
    }
    for (int y = 0; y < IndexedFramebuffer::kHeight; ++y) {
        for (int x = 0; x < IndexedFramebuffer::kWidth; ++x) {
            fb.putPixel(x, y, static_cast<uint8_t>((y / 30) * 16 + (x / 40)));
        }
    }
}

}  // namespace

int main(int, char**) {
    try {
        cwg2::sdl::Init init(SDL_INIT_VIDEO);

        SDL_DisplayMode dm{};
        SDL_GetCurrentDisplayMode(0, &dm);
        int scale = cwg2::integerScaleFactor(dm.w, dm.h);
        // Leave headroom for the menu bar and dock.
        if (scale > 1 && IndexedFramebuffer::kHeight * scale > dm.h * 9 / 10) --scale;

        auto window = cwg2::sdl::createWindow("Civil War General 2",
                                              IndexedFramebuffer::kWidth * scale,
                                              IndexedFramebuffer::kHeight * scale);
        auto renderer = cwg2::sdl::createRenderer(window.get());
        auto texture = cwg2::sdl::createStreamingTexture(renderer.get(),
                                                         IndexedFramebuffer::kWidth,
                                                         IndexedFramebuffer::kHeight);

        IndexedFramebuffer fb;
        fillTestPattern(fb);
        std::vector<uint32_t> rgba;

        bool running = true;
        while (running) {
            SDL_Event e;
            while (SDL_PollEvent(&e)) {
                if (e.type == SDL_QUIT ||
                    (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE)) {
                    running = false;
                }
            }
            fb.toRGBA(rgba);
            SDL_UpdateTexture(texture.get(), nullptr, rgba.data(),
                              IndexedFramebuffer::kWidth * 4);
            SDL_RenderClear(renderer.get());
            SDL_RenderCopy(renderer.get(), texture.get(), nullptr, nullptr);
            SDL_RenderPresent(renderer.get());
        }
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "fatal: %s\n", e.what());
        return 1;
    }
}
```

- [ ] **Step 4: Build, test, and verify the window still works**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: clean build, `100% tests passed`.

Then verify the demo window exactly as Stage 0 did:

```bash
./build/cwg2 &
APP_PID=$!
sleep 3
screencapture -x /private/tmp/claude-501/-Users-aaymeloglu-git-cwg2/064aa24f-0ff8-4334-9b56-066d971c28cb/scratchpad/task6-window.png
kill $APP_PID
```

Read the screenshot: same 16×16 color grid as Stage 0.

- [ ] **Step 5: Commit**

```bash
git add engine
git commit -m "feat: SDL RAII wrappers and single-stream AudioOutput; migrate demo to them"
```

---

### Task 7: SmkVideo wrapper + SMK corpus test

**Files:**
- Create: `engine/src/assets/smk_video.h`
- Create: `engine/src/assets/smk_video.cpp`
- Modify: `engine/tests/corpus_test.cpp`
- Modify: `engine/CMakeLists.txt`

- [ ] **Step 1: Write the header**

`engine/src/assets/smk_video.h`:

```cpp
#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <vector>

#include "platform/framebuffer.h"  // Color

namespace cwg2 {

// Smacker (SMK2) video, wrapping vendored libsmacker so its C API stays out of
// callers. Frames are 8-bit indexed with a per-frame palette, matching the
// engine's rendering model. Move-only.
class SmkVideo {
public:
    struct AudioTrack {
        int sampleRate;
        int channels;
        int bitsPerSample;
    };

    explicit SmkVideo(const std::filesystem::path& path);  // throws on any failure
    ~SmkVideo();
    SmkVideo(SmkVideo&&) noexcept;
    SmkVideo& operator=(SmkVideo&&) noexcept;

    int width() const;
    int height() const;
    long frameCount() const;
    double fps() const;
    std::optional<AudioTrack> audioTrack() const;  // track 0; other tracks rejected at open

    // Decodes the next frame (first call decodes frame 0).
    // Returns false when the video is exhausted.
    bool nextFrame();
    const uint8_t* pixels() const;           // width()*height() palette indices
    std::array<Color, 256> palette() const;  // palette as of the current frame
    std::vector<uint8_t> takeAudio();        // track-0 PCM decoded with this frame

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace cwg2
```

- [ ] **Step 2: Implement**

`engine/src/assets/smk_video.cpp`:

```cpp
#include "assets/smk_video.h"

#include <stdexcept>
#include <string>

#include "smacker.h"

namespace cwg2 {

struct SmkVideo::Impl {
    smk s = nullptr;
    unsigned long w = 0, h = 0, frames = 0;
    double usf = 0;  // microseconds per frame
    std::optional<AudioTrack> track;
    enum class State { Unstarted, Playing, Done } state = State::Unstarted;
    ~Impl() {
        if (s) smk_close(s);
    }
};

SmkVideo::SmkVideo(const std::filesystem::path& path) : impl_(std::make_unique<Impl>()) {
    impl_->s = smk_open_file(path.string().c_str(), SMK_MODE_MEMORY);
    if (!impl_->s)
        throw std::runtime_error(path.string() + ": smk_open_file failed (not a Smacker file?)");

    unsigned long frame = 0;
    smk_info_all(impl_->s, &frame, &impl_->frames, &impl_->usf);
    unsigned char yscale = 0;
    smk_info_video(impl_->s, &impl_->w, &impl_->h, &yscale);
    smk_enable_video(impl_->s, 1);

    unsigned char mask = 0, channels[7] = {}, depth[7] = {};
    unsigned long rate[7] = {};
    smk_info_audio(impl_->s, &mask, channels, depth, rate);
    if (mask & ~1u)
        throw std::runtime_error(path.string() + ": audio tracks beyond track 0 (mask " +
                                 std::to_string(mask) + ") — unsupported assumption, investigate");
    if (mask & 1u) {
        impl_->track = AudioTrack{int(rate[0]), int(channels[0]), int(depth[0])};
        smk_enable_audio(impl_->s, 0, 1);
    }
}

SmkVideo::~SmkVideo() = default;
SmkVideo::SmkVideo(SmkVideo&&) noexcept = default;
SmkVideo& SmkVideo::operator=(SmkVideo&&) noexcept = default;

int SmkVideo::width() const { return int(impl_->w); }
int SmkVideo::height() const { return int(impl_->h); }
long SmkVideo::frameCount() const { return long(impl_->frames); }
double SmkVideo::fps() const { return impl_->usf > 0 ? 1e6 / impl_->usf : 0.0; }
std::optional<SmkVideo::AudioTrack> SmkVideo::audioTrack() const { return impl_->track; }

bool SmkVideo::nextFrame() {
    if (impl_->state == Impl::State::Done) return false;
    char r;
    if (impl_->state == Impl::State::Unstarted) {
        r = smk_first(impl_->s);
        impl_->state = Impl::State::Playing;
    } else {
        r = smk_next(impl_->s);
    }
    if (r == SMK_ERROR) throw std::runtime_error("smk decode error");
    if (r == SMK_DONE) {
        impl_->state = Impl::State::Done;
        return false;
    }
    if (r == SMK_LAST) impl_->state = Impl::State::Done;  // this frame is valid; next call ends
    return true;
}

const uint8_t* SmkVideo::pixels() const { return smk_get_video(impl_->s); }

std::array<Color, 256> SmkVideo::palette() const {
    const unsigned char* p = smk_get_palette(impl_->s);
    std::array<Color, 256> out{};
    for (int i = 0; i < 256; ++i) out[i] = Color{p[i * 3], p[i * 3 + 1], p[i * 3 + 2]};
    return out;
}

std::vector<uint8_t> SmkVideo::takeAudio() {
    if (!impl_->track) return {};
    const unsigned char* a = smk_get_audio(impl_->s, 0);
    const unsigned long n = smk_get_audio_size(impl_->s, 0);
    return std::vector<uint8_t>(a, a + n);
}

}  // namespace cwg2
```

**Verify the libsmacker API against reality:** read `build/_deps/libsmacker-src/smacker.h`. Confirm the names/signatures used above (`smk_open_file`, `SMK_MODE_MEMORY`, `smk_info_all`, `smk_info_video`, `smk_info_audio`, `smk_enable_video`, `smk_enable_audio`, `smk_first`, `smk_next`, `SMK_MORE`/`SMK_LAST`/`SMK_DONE`/`SMK_ERROR`, `smk_get_palette`, `smk_get_video`, `smk_get_audio`, `smk_get_audio_size`, `smk_close`) and the return-code semantics of `smk_first`/`smk_next`. Adjust the wrapper if any differ — the corpus test in Step 3 is the acceptance check.

- [ ] **Step 3: Wire CMake and add the SMK corpus test**

Add `src/assets/smk_video.cpp` to `cwg2_assets` sources, and REPLACE the existing
`target_link_libraries(cwg2_assets PUBLIC cwg2_platform)` line with:

```cmake
target_link_libraries(cwg2_assets PUBLIC cwg2_platform PRIVATE smacker)
```

Append to `engine/tests/corpus_test.cpp` (and add `#include "assets/smk_video.h"` at the top):

```cpp
TEST_CASE("corpus: every shipped SMK opens and decodes 10 frames", "[corpus]") {
    const fs::path root = dataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const auto files = collect(root, ".smk");
    CHECK(files.size() == 141);
    for (const auto& f : files) {
        INFO(f.string());
        SmkVideo v(f);
        CHECK(v.width() > 0);
        CHECK(v.height() > 0);
        CHECK(v.fps() > 0);
        for (int i = 0; i < 10 && v.nextFrame(); ++i) {
            CHECK(v.pixels() != nullptr);
        }
    }
}
```

- [ ] **Step 4: Run — all 141 SMKs must decode**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: `100% tests passed` (23 tests). The SMK corpus test takes the longest (it opens ~80MB of video); tens of seconds is normal. If any file reports extra audio tracks, that's the loud-assumption check firing — investigate that file rather than removing the check.

- [ ] **Step 5: Commit**

```bash
git add engine
git commit -m "feat: SmkVideo wrapper over vendored libsmacker; SMK corpus test"
```

---

### Task 8: cwg2tool

**Files:**
- Create: `tools/cwg2tool.cpp`
- Modify: `engine/CMakeLists.txt`

- [ ] **Step 1: Write the tool**

`tools/cwg2tool.cpp`:

```cpp
// cwg2tool — asset toolkit: view LBM pictures, play WAV audio, play SMK video,
// print format info. The manual companion to the corpus tests, and the
// format-debugging workhorse for Stage 2.
#include <SDL.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "assets/lbm.h"
#include "assets/smk_video.h"
#include "assets/wav.h"
#include "platform/audio_output.h"
#include "platform/framebuffer.h"
#include "platform/sdl_raii.h"

namespace fs = std::filesystem;
using namespace cwg2;

namespace {

std::string lowerExt(const fs::path& p) {
    std::string e = p.extension().string();
    std::transform(e.begin(), e.end(), e.begin(),
                   [](unsigned char c) { return char(std::tolower(c)); });
    return e;
}

std::vector<uint32_t> expandRgba(const uint8_t* pixels, size_t count,
                                 const std::array<Color, 256>& palette) {
    std::vector<uint32_t> out(count);
    for (size_t i = 0; i < count; ++i) {
        const Color& c = palette[pixels[i]];
        out[i] = 0xFF000000u | (uint32_t(c.b) << 16) | (uint32_t(c.g) << 8) | c.r;
    }
    return out;
}

int displayScale(int srcW, int srcH) {
    SDL_DisplayMode dm{};
    SDL_GetCurrentDisplayMode(0, &dm);
    int scale = integerScaleFactor(srcW, srcH, dm.w, dm.h);
    if (scale > 1 && srcH * scale > dm.h * 9 / 10) --scale;  // menu bar/dock headroom
    return scale;
}

double wavSeconds(const WavSound& s) {
    return double(s.samples.size()) / (double(s.sampleRate) * s.channels * (s.bitsPerSample / 8));
}

int runView(const fs::path& file) {
    // Gather sibling .LBMs so left/right browses the directory.
    const fs::path dir = file.parent_path().empty() ? fs::path(".") : file.parent_path();
    std::vector<fs::path> files;
    for (const auto& e : fs::directory_iterator(dir))
        if (e.is_regular_file() && lowerExt(e.path()) == ".lbm") files.push_back(e.path());
    std::sort(files.begin(), files.end());
    if (files.empty()) {
        std::fprintf(stderr, "no .LBM files in %s\n", dir.string().c_str());
        return 1;
    }
    const auto it = std::find(files.begin(), files.end(), file);
    size_t index = (it != files.end()) ? size_t(it - files.begin()) : 0;

    sdl::Init init(SDL_INIT_VIDEO);
    LbmImage img = loadLbm(files[index]);
    int scale = displayScale(img.width, img.height);
    sdl::WindowPtr window = sdl::createWindow(files[index].filename().string().c_str(),
                                              img.width * scale, img.height * scale);
    sdl::RendererPtr renderer = sdl::createRenderer(window.get());
    sdl::TexturePtr texture =
        sdl::createStreamingTexture(renderer.get(), img.width, img.height);

    auto show = [&] {
        const auto rgba = expandRgba(img.pixels.data(), img.pixels.size(), img.palette);
        SDL_UpdateTexture(texture.get(), nullptr, rgba.data(), img.width * 4);
        SDL_RenderClear(renderer.get());
        SDL_RenderCopy(renderer.get(), texture.get(), nullptr, nullptr);
        SDL_RenderPresent(renderer.get());
    };
    show();

    bool running = true;
    while (running) {
        SDL_Event e;
        while (SDL_WaitEventTimeout(&e, 100)) {
            if (e.type == SDL_QUIT) {
                running = false;
            } else if (e.type == SDL_KEYDOWN) {
                const SDL_Keycode k = e.key.keysym.sym;
                if (k == SDLK_ESCAPE) {
                    running = false;
                } else if (k == SDLK_LEFT || k == SDLK_RIGHT) {
                    index = (k == SDLK_RIGHT) ? (index + 1) % files.size()
                                              : (index + files.size() - 1) % files.size();
                    img = loadLbm(files[index]);
                    scale = displayScale(img.width, img.height);
                    SDL_SetWindowSize(window.get(), img.width * scale, img.height * scale);
                    SDL_SetWindowTitle(window.get(), files[index].filename().string().c_str());
                    texture =
                        sdl::createStreamingTexture(renderer.get(), img.width, img.height);
                    show();
                }
            }
        }
        if (running) show();  // periodic repaint keeps the window fresh after expose/moves
    }
    return 0;
}

int runPlay(const fs::path& file) {
    const WavSound snd = loadWav(file);
    std::printf("%s: PCM %d Hz, %d ch, %d-bit, %.1fs\n", file.filename().string().c_str(),
                snd.sampleRate, snd.channels, snd.bitsPerSample, wavSeconds(snd));
    sdl::Init init(SDL_INIT_AUDIO);
    AudioOutput out(snd.sampleRate, snd.channels, snd.bitsPerSample);
    out.queue(snd.samples.data(), snd.samples.size());
    out.pause(false);
    while (out.queuedBytes() > 0) SDL_Delay(50);
    SDL_Delay(100);  // let the final device buffer drain audibly
    return 0;
}

int runVideo(const fs::path& file) {
    SmkVideo video(file);
    sdl::Init init(SDL_INIT_VIDEO | SDL_INIT_AUDIO);
    const int scale = displayScale(video.width(), video.height());
    sdl::WindowPtr window = sdl::createWindow(file.filename().string().c_str(),
                                              video.width() * scale, video.height() * scale);
    sdl::RendererPtr renderer = sdl::createRenderer(window.get());
    sdl::TexturePtr texture =
        sdl::createStreamingTexture(renderer.get(), video.width(), video.height());

    std::unique_ptr<AudioOutput> audio;
    if (const auto t = video.audioTrack())
        audio = std::make_unique<AudioOutput>(t->sampleRate, t->channels, t->bitsPerSample);

    const double msPerFrame = 1000.0 / video.fps();
    const Uint64 start = SDL_GetTicks64();
    long frame = 0;
    bool running = true;
    while (running && video.nextFrame()) {
        if (audio) {
            const auto pcm = video.takeAudio();
            if (!pcm.empty()) audio->queue(pcm.data(), pcm.size());
            if (frame == 0) audio->pause(false);
        }
        const auto pal = video.palette();
        const auto rgba =
            expandRgba(video.pixels(), size_t(video.width()) * video.height(), pal);
        SDL_UpdateTexture(texture.get(), nullptr, rgba.data(), video.width() * 4);
        SDL_RenderClear(renderer.get());
        SDL_RenderCopy(renderer.get(), texture.get(), nullptr, nullptr);
        SDL_RenderPresent(renderer.get());
        ++frame;
        const Uint64 target = start + Uint64(double(frame) * msPerFrame);
        while (running) {  // pace to the file's frame rate, staying responsive
            SDL_Event e;
            while (SDL_PollEvent(&e))
                if (e.type == SDL_QUIT ||
                    (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE))
                    running = false;
            const Uint64 now = SDL_GetTicks64();
            if (now >= target) break;
            SDL_Delay(Uint32(std::min<Uint64>(target - now, 5)));
        }
    }
    while (running && audio && audio->queuedBytes() > 0) SDL_Delay(20);
    return 0;
}

int runInfo(const fs::path& file) {
    const std::string ext = lowerExt(file);
    if (ext == ".lbm") {
        const LbmImage img = loadLbm(file);
        std::printf("%s: PBM %dx%d, 8-bit indexed, 256-entry palette\n",
                    file.filename().string().c_str(), img.width, img.height);
    } else if (ext == ".wav") {
        const WavSound snd = loadWav(file);
        std::printf("%s: PCM %d Hz, %d ch, %d-bit, %zu bytes (%.1fs)\n",
                    file.filename().string().c_str(), snd.sampleRate, snd.channels,
                    snd.bitsPerSample, snd.samples.size(), wavSeconds(snd));
    } else if (ext == ".smk") {
        SmkVideo v(file);
        std::printf("%s: SMK %dx%d, %ld frames, %.2f fps", file.filename().string().c_str(),
                    v.width(), v.height(), v.frameCount(), v.fps());
        if (const auto t = v.audioTrack())
            std::printf(", audio %d Hz %d ch %d-bit\n", t->sampleRate, t->channels,
                        t->bitsPerSample);
        else
            std::printf(", no audio\n");
    } else {
        std::fprintf(stderr, "info: unsupported extension '%s'\n", ext.c_str());
        return 1;
    }
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        std::fprintf(stderr,
                     "usage: cwg2tool <command> <file>\n"
                     "  view  <file.LBM>  show picture; left/right browses directory\n"
                     "  play  <file.WAV>  play sound to completion\n"
                     "  video <file.SMK>  play video with audio\n"
                     "  info  <file>      print parsed format facts\n");
        return 2;
    }
    const std::string cmd = argv[1];
    const fs::path file = argv[2];
    try {
        if (cmd == "view") return runView(file);
        if (cmd == "play") return runPlay(file);
        if (cmd == "video") return runVideo(file);
        if (cmd == "info") return runInfo(file);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
    std::fprintf(stderr, "unknown command '%s'\n", cmd.c_str());
    return 2;
}
```

- [ ] **Step 2: Wire CMake**

In `engine/CMakeLists.txt`, after the `cwg2` executable block:

```cmake
add_executable(cwg2tool ${CMAKE_CURRENT_SOURCE_DIR}/../tools/cwg2tool.cpp)
target_compile_options(cwg2tool PRIVATE -Wall -Wextra)
target_link_libraries(cwg2tool PRIVATE cwg2_platform cwg2_assets cwg2_sdl)
```

- [ ] **Step 3: Build and test-run every subcommand**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: clean build, all tests pass.

Then exercise each subcommand against real data:

```bash
./build/cwg2tool info iso/CWG2DATA/PICS/BACKDRP5.LBM
./build/cwg2tool info iso/CWG2DATA/MUSIC/DIXIE.WAV
./build/cwg2tool info iso/CWG2DATA/VIDEO/CA_EG_1R.SMK
```

Expected: one factual line each (PBM 640x480…, PCM 22050 Hz…, SMK dims/frames/fps…), exit 0.

```bash
./build/cwg2tool play iso/CWG2DATA/SOUND/ART_AT_H.WAV
```

Expected: prints format line, exits 0 after ~the printed duration (audibility needs a human — note it for the milestone check).

Viewer, verified by screenshot:

```bash
./build/cwg2tool view iso/CWG2DATA/PICS/BACKDRP5.LBM &
APP_PID=$!
sleep 3
screencapture -x /private/tmp/claude-501/-Users-aaymeloglu-git-cwg2/064aa24f-0ff8-4334-9b56-066d971c28cb/scratchpad/task8-view.png
kill $APP_PID
```

Read the screenshot: a period painting/backdrop image in a window (not a test pattern, not garbage — recognizable artwork).

Video, verified by mid-play screenshot:

```bash
./build/cwg2tool video iso/CWG2DATA/VIDEO/CA_EG_1R.SMK &
APP_PID=$!
sleep 5
screencapture -x /private/tmp/claude-501/-Users-aaymeloglu-git-cwg2/064aa24f-0ff8-4334-9b56-066d971c28cb/scratchpad/task8-video.png
sleep 2; kill $APP_PID 2>/dev/null
```

Read the screenshot: a video frame (photographic/filmed content). Also run the same file to completion once (`./build/cwg2tool video ... ` without kill, it's short) and confirm exit 0.

- [ ] **Step 4: Commit**

```bash
git add tools engine
git commit -m "feat: cwg2tool — view/play/video/info over all CD asset types"
```

---

### Task 9: README + wrap-up

**Files:**
- Modify: `README.md`

- [ ] **Step 1: Update README**

In `README.md`, update the `tools/` row of the Layout table to:

```markdown
| `tools/` | `cwg2tool` — view/play/inspect original assets (LBM/WAV/SMK) |
```

And add after the "Build & run" section:

```markdown
## Asset toolkit

    ./build/cwg2tool view  iso/CWG2DATA/PICS/BACKDRP5.LBM   # left/right to browse
    ./build/cwg2tool play  iso/CWG2DATA/MUSIC/DIXIE.WAV
    ./build/cwg2tool video iso/CWG2DATA/VIDEO/CA_EG_1R.SMK
    ./build/cwg2tool info  <any .LBM/.WAV/.SMK>

Corpus tests parse every shipped asset (173 LBM, 113 WAV, 141 SMK); they look
for game data via `CWG2_DATA` (default: `iso/`) and skip if absent.
```

Also add a Documents bullet:

```markdown
- Stage 1 spec: `docs/superpowers/specs/2026-07-05-stage1-asset-toolkit-design.md`
- Stage 1 plan: `docs/superpowers/plans/2026-07-05-stage1-asset-toolkit.md`
```

- [ ] **Step 2: Final verification**

Run: `cmake --build build && ctest --test-dir build --output-on-failure && ./build/cwg2tool info iso/CWG2DATA/PICS/CLEADER.LBM`
Expected: clean build, all tests pass (including the three corpus tests), info line prints.

- [ ] **Step 3: Commit**

```bash
git add README.md
git commit -m "docs: README covers the Stage 1 asset toolkit"
```
