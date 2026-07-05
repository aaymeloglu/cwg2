# Stage 0: Foundations — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Establish the four Stage 0 deliverables: buildable C++/SDL2 engine skeleton rendering a scaled 640×480 indexed framebuffer, Ghidra auto-analysis of `Cwg2.exe` with an exported function inventory, the original game running under Wine as a reference oracle, and a README tying the repo together.

**Architecture:** A `cwg2_platform` static library holds pure, headless-testable logic (indexed framebuffer, palette conversion, integer scale calculation); the `cwg2` executable wires it to SDL2. Reverse-engineering artifacts live in `re/` (Ghidra project gitignored, exported text committed). The oracle is a Wine prefix outside the repo, documented in `docs/oracle/`.

**Tech Stack:** C++20, SDL2 (Homebrew), CMake ≥3.24 + Ninja, Catch2 v3 (FetchContent), Ghidra (Homebrew cask, Temurin JDK), wine-crossover (Gcenx tap).

**Context for the engineer:** This repo contains an extracted 1997 Sierra game. `gamefiles/WIN95/Cwg2.exe` is the original 32-bit Windows binary we are porting (spec: `docs/superpowers/specs/2026-07-04-cwg2-mac-port-design.md`). `iso/` is the raw CD. Both are gitignored — never commit their contents. The original renders into a 640×480 256-color framebuffer via WinG; our platform layer replicates that surface on SDL2.

---

### Task 1: Toolchain

**Files:** none (system setup only)

- [ ] **Step 1: Install build tools**

```bash
brew install cmake ninja sdl2
```

- [ ] **Step 2: Verify versions**

Run: `cmake --version && ninja --version && sdl2-config --version`
Expected: CMake ≥ 3.24, any Ninja, SDL ≥ 2.30. If `brew install` reports "already installed", that's fine.

---

### Task 2: Engine scaffold with test infrastructure

**Files:**
- Create: `engine/CMakeLists.txt`
- Create: `engine/src/main.cpp`
- Create: `engine/tests/sanity_test.cpp`
- Modify: `.gitignore`

- [ ] **Step 1: Write the scaffold**

`engine/CMakeLists.txt`:

```cmake
cmake_minimum_required(VERSION 3.24)
project(cwg2 CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(SDL2 REQUIRED CONFIG)

add_executable(cwg2 src/main.cpp)
target_link_libraries(cwg2 PRIVATE SDL2::SDL2)

# --- Tests ---
include(FetchContent)
FetchContent_Declare(
  Catch2
  GIT_REPOSITORY https://github.com/catchorg/Catch2.git
  GIT_TAG        v3.7.1
)
FetchContent_MakeAvailable(Catch2)

enable_testing()
add_executable(cwg2_tests tests/sanity_test.cpp)
target_link_libraries(cwg2_tests PRIVATE Catch2::Catch2WithMain)

list(APPEND CMAKE_MODULE_PATH ${catch2_SOURCE_DIR}/extras)
include(CTest)
include(Catch)
catch_discover_tests(cwg2_tests)
```

`engine/src/main.cpp` (minimal — real window comes in Task 5):

```cpp
#include <SDL.h>

int main(int, char**) {
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        SDL_Log("SDL_Init failed: %s", SDL_GetError());
        return 1;
    }
    SDL_Log("SDL initialized OK");
    SDL_Quit();
    return 0;
}
```

`engine/tests/sanity_test.cpp`:

```cpp
#include <catch2/catch_test_macros.hpp>

TEST_CASE("test infrastructure runs") {
    REQUIRE(1 + 1 == 2);
}
```

Append to `.gitignore`:

```
build/
```

- [ ] **Step 2: Configure and build**

Run: `cmake -S engine -B build -G Ninja && cmake --build build`
Expected: configures (Catch2 fetched from GitHub on first run), builds `cwg2` and `cwg2_tests` with no errors.

- [ ] **Step 3: Run tests and the binary**

Run: `ctest --test-dir build --output-on-failure && ./build/cwg2`
Expected: `100% tests passed`, then `SDL initialized OK` logged.

- [ ] **Step 4: Commit**

```bash
git add engine .gitignore
git commit -m "feat: CMake/SDL2 engine scaffold with Catch2 test infrastructure"
```

---

### Task 3: IndexedFramebuffer (TDD)

The core Stage 0 abstraction: a 640×480 byte buffer where each byte indexes a 256-entry RGB palette — exactly the surface model the original game uses via WinG. `toRGBA` packs pixels as `0xAABBGGRR` little-endian words (R in the low byte), matching SDL's `SDL_PIXELFORMAT_RGBA32`.

**Files:**
- Create: `engine/src/platform/framebuffer.h`
- Create: `engine/src/platform/framebuffer.cpp`
- Create: `engine/tests/framebuffer_test.cpp`
- Modify: `engine/CMakeLists.txt`

- [ ] **Step 1: Write the failing tests**

`engine/tests/framebuffer_test.cpp`:

```cpp
#include <catch2/catch_test_macros.hpp>
#include "platform/framebuffer.h"

using namespace cwg2;

TEST_CASE("palette defaults to black") {
    IndexedFramebuffer fb;
    Color c = fb.palette(37);
    REQUIRE(c.r == 0);
    REQUIRE(c.g == 0);
    REQUIRE(c.b == 0);
}

TEST_CASE("setPalette stores and returns the color") {
    IndexedFramebuffer fb;
    fb.setPalette(200, {10, 20, 30});
    Color c = fb.palette(200);
    REQUIRE(c.r == 10);
    REQUIRE(c.g == 20);
    REQUIRE(c.b == 30);
}

TEST_CASE("pixels default to index 0 and putPixel round-trips") {
    IndexedFramebuffer fb;
    REQUIRE(fb.pixel(100, 100) == 0);
    fb.putPixel(100, 100, 42);
    REQUIRE(fb.pixel(100, 100) == 42);
}

TEST_CASE("clear fills every pixel") {
    IndexedFramebuffer fb;
    fb.clear(9);
    REQUIRE(fb.pixel(0, 0) == 9);
    REQUIRE(fb.pixel(639, 479) == 9);
    REQUIRE(fb.pixel(320, 240) == 9);
}

TEST_CASE("toRGBA expands indices through the palette, opaque alpha") {
    IndexedFramebuffer fb;
    fb.setPalette(0, {0, 0, 0});
    fb.setPalette(7, {0x12, 0x34, 0x56});
    fb.clear(0);
    fb.putPixel(3, 2, 7);

    std::vector<uint32_t> out;
    fb.toRGBA(out);

    REQUIRE(out.size() == 640u * 480u);
    // RGBA32: R low byte, then G, B, A — 0xAABBGGRR as a little-endian word.
    REQUIRE(out[2 * 640 + 3] == (0xFF000000u | (0x56u << 16) | (0x34u << 8) | 0x12u));
    REQUIRE(out[0] == 0xFF000000u);  // background: black, opaque
}
```

- [ ] **Step 2: Add the header so the test compiles (but fails to link), and wire CMake**

`engine/src/platform/framebuffer.h`:

```cpp
#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace cwg2 {

struct Color {
    uint8_t r = 0, g = 0, b = 0;
};

// 640x480 8-bit indexed framebuffer with a 256-entry palette —
// the same surface model the original game drives through WinG.
// Coordinates are asserted in-bounds in debug builds; callers own clipping.
class IndexedFramebuffer {
public:
    static constexpr int kWidth = 640;
    static constexpr int kHeight = 480;

    void setPalette(int index, Color c);
    Color palette(int index) const;

    void putPixel(int x, int y, uint8_t colorIndex);
    uint8_t pixel(int x, int y) const;
    void clear(uint8_t colorIndex);

    // Expands the indexed pixels through the palette into RGBA32 words
    // (R in the low byte, alpha forced to 255). Resizes `out` as needed.
    void toRGBA(std::vector<uint32_t>& out) const;

private:
    std::array<Color, 256> palette_{};
    std::array<uint8_t, kWidth * kHeight> pixels_{};
};

}  // namespace cwg2
```

In `engine/CMakeLists.txt`, insert between `find_package(SDL2 ...)` and `add_executable(cwg2 ...)`:

```cmake
add_library(cwg2_platform src/platform/framebuffer.cpp)
target_include_directories(cwg2_platform PUBLIC src)
```

Change the two link/target lines to use the library:

```cmake
target_link_libraries(cwg2 PRIVATE cwg2_platform SDL2::SDL2)
```

```cmake
add_executable(cwg2_tests tests/sanity_test.cpp tests/framebuffer_test.cpp)
target_link_libraries(cwg2_tests PRIVATE cwg2_platform Catch2::Catch2WithMain)
```

Create `engine/src/platform/framebuffer.cpp` containing only `#include "platform/framebuffer.h"` for now.

- [ ] **Step 3: Run tests to verify they fail**

Run: `cmake --build build 2>&1 | tail -20`
Expected: linker errors — `undefined symbol` for `setPalette`, `putPixel`, `toRGBA`, etc. (The header compiles; implementations don't exist.)

- [ ] **Step 4: Implement**

`engine/src/platform/framebuffer.cpp`:

```cpp
#include "platform/framebuffer.h"

#include <cassert>

namespace cwg2 {

void IndexedFramebuffer::setPalette(int index, Color c) {
    assert(index >= 0 && index < 256);
    palette_[static_cast<size_t>(index)] = c;
}

Color IndexedFramebuffer::palette(int index) const {
    assert(index >= 0 && index < 256);
    return palette_[static_cast<size_t>(index)];
}

void IndexedFramebuffer::putPixel(int x, int y, uint8_t colorIndex) {
    assert(x >= 0 && x < kWidth && y >= 0 && y < kHeight);
    pixels_[static_cast<size_t>(y) * kWidth + x] = colorIndex;
}

uint8_t IndexedFramebuffer::pixel(int x, int y) const {
    assert(x >= 0 && x < kWidth && y >= 0 && y < kHeight);
    return pixels_[static_cast<size_t>(y) * kWidth + x];
}

void IndexedFramebuffer::clear(uint8_t colorIndex) {
    pixels_.fill(colorIndex);
}

void IndexedFramebuffer::toRGBA(std::vector<uint32_t>& out) const {
    out.resize(pixels_.size());
    for (size_t i = 0; i < pixels_.size(); ++i) {
        const Color& c = palette_[pixels_[i]];
        out[i] = 0xFF000000u | (static_cast<uint32_t>(c.b) << 16) |
                 (static_cast<uint32_t>(c.g) << 8) | c.r;
    }
}

}  // namespace cwg2
```

- [ ] **Step 5: Run tests to verify they pass**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: `100% tests passed`.

- [ ] **Step 6: Commit**

```bash
git add engine
git commit -m "feat: IndexedFramebuffer — 640x480 8-bit indexed surface with RGBA32 expansion"
```

---

### Task 4: Integer scale factor (TDD)

**Files:**
- Modify: `engine/src/platform/framebuffer.h`
- Modify: `engine/src/platform/framebuffer.cpp`
- Modify: `engine/tests/framebuffer_test.cpp`

- [ ] **Step 1: Write the failing test** (append to `engine/tests/framebuffer_test.cpp`)

```cpp
TEST_CASE("integerScaleFactor picks the largest integer fit, minimum 1") {
    REQUIRE(integerScaleFactor(640, 480) == 1);
    REQUIRE(integerScaleFactor(1280, 960) == 2);
    REQUIRE(integerScaleFactor(1512, 982) == 2);   // 14" MacBook Pro, points
    REQUIRE(integerScaleFactor(3456, 2234) == 4);  // 16" MacBook Pro, pixels
    REQUIRE(integerScaleFactor(500, 400) == 1);    // too small: clamp to 1
}
```

- [ ] **Step 2: Run tests to verify failure**

Run: `cmake --build build 2>&1 | tail -5`
Expected: compile error — `integerScaleFactor` not declared.

- [ ] **Step 3: Implement**

Append inside `namespace cwg2` in `framebuffer.h`:

```cpp
// Largest integer N such that 640N x 480N fits in (displayW, displayH).
// Never less than 1 — on tiny displays the window simply overflows.
int integerScaleFactor(int displayW, int displayH);
```

Append inside the namespace in `framebuffer.cpp`:

```cpp
int integerScaleFactor(int displayW, int displayH) {
    int sx = displayW / IndexedFramebuffer::kWidth;
    int sy = displayH / IndexedFramebuffer::kHeight;
    int s = sx < sy ? sx : sy;
    return s < 1 ? 1 : s;
}
```

- [ ] **Step 4: Run tests to verify they pass**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: `100% tests passed`.

- [ ] **Step 5: Commit**

```bash
git add engine
git commit -m "feat: integer scale factor selection for 640x480 on modern displays"
```

---

### Task 5: Window with palette test pattern

Wires the framebuffer to a real SDL2 window. Deliverable: a crisp, integer-scaled 640×480 window showing a 16×16 grid of palette colors. This is the render path every later stage draws through.

**Files:**
- Modify: `engine/src/main.cpp` (full replacement)

- [ ] **Step 1: Replace `engine/src/main.cpp`**

```cpp
#include <SDL.h>

#include <vector>

#include "platform/framebuffer.h"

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
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        SDL_Log("SDL_Init failed: %s", SDL_GetError());
        return 1;
    }

    SDL_DisplayMode dm{};
    SDL_GetCurrentDisplayMode(0, &dm);
    int scale = cwg2::integerScaleFactor(dm.w, dm.h);
    // Leave headroom for the menu bar and dock.
    if (scale > 1 && IndexedFramebuffer::kHeight * scale > dm.h * 9 / 10) {
        --scale;
    }

    SDL_Window* window = SDL_CreateWindow(
        "Civil War General 2", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        IndexedFramebuffer::kWidth * scale, IndexedFramebuffer::kHeight * scale,
        SDL_WINDOW_ALLOW_HIGHDPI);
    SDL_Renderer* renderer =
        SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    SDL_Texture* texture = SDL_CreateTexture(
        renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING,
        IndexedFramebuffer::kWidth, IndexedFramebuffer::kHeight);
    if (!window || !renderer || !texture) {
        SDL_Log("SDL setup failed: %s", SDL_GetError());
        return 1;
    }
    // Nearest-neighbor: keep game pixels crisp when the texture is scaled.
    SDL_SetTextureScaleMode(texture, SDL_ScaleModeNearest);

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
        SDL_UpdateTexture(texture, nullptr, rgba.data(),
                          IndexedFramebuffer::kWidth * 4);
        SDL_RenderClear(renderer);
        SDL_RenderCopy(renderer, texture, nullptr, nullptr);
        SDL_RenderPresent(renderer);
    }

    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
```

- [ ] **Step 2: Build and verify tests still pass**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: builds clean, `100% tests passed`.

- [ ] **Step 3: Manual verification**

Run: `./build/cwg2`
Expected: a centered window (1280×960 on a 14" MBP) showing a colorful 16×16 grid with sharp cell edges — no blur. Pressing Escape or closing the window exits cleanly. If run over SSH/headless it will fail at `SDL_CreateWindow`; run it from the desktop session.

- [ ] **Step 4: Commit**

```bash
git add engine
git commit -m "feat: SDL2 window rendering the indexed framebuffer, integer-scaled"
```

---

### Task 6: Ghidra auto-analysis of Cwg2.exe

Produces the annotated-decompilation foundation for Stages 3/6/7. The Ghidra project itself is binary and stays out of git; the exported function inventory is committed as the verifiable artifact.

**Files:**
- Create: `re/scripts/ExportFunctions.py`
- Create: `re/functions.txt` (generated)
- Modify: `.gitignore`

- [ ] **Step 1: Install Ghidra and a JDK**

```bash
brew install --cask temurin ghidra
```

Expected: both casks install (or report already installed).

- [ ] **Step 2: Write the export script**

`re/scripts/ExportFunctions.py`:

```python
# Ghidra post-analysis script: dump "entry_address name size_in_bytes"
# for every discovered function, one per line.
# Usage: analyzeHeadless ... -postScript ExportFunctions.py <output_path>
# @category CWG2
import java.io.PrintWriter as PrintWriter

args = getScriptArgs()
out_path = args[0] if len(args) > 0 else "functions.txt"
out = PrintWriter(out_path)
count = 0
for fn in currentProgram.getFunctionManager().getFunctions(True):
    out.println("%s %s %d" % (fn.getEntryPoint(), fn.getName(),
                              fn.getBody().getNumAddresses()))
    count += 1
out.close()
print("Exported %d functions to %s" % (count, out_path))
```

- [ ] **Step 3: Gitignore the binary project, keep scripts and exports**

Append to `.gitignore`:

```
re/CWG2.rep/
re/CWG2.gpr
```

- [ ] **Step 4: Run headless import + auto-analysis**

```bash
GHIDRA_SUPPORT="$(ls -d "$(brew --prefix)"/Caskroom/ghidra/*/ghidra_*/support | tail -1)"
"$GHIDRA_SUPPORT/analyzeHeadless" "$PWD/re" CWG2 \
  -import "$PWD/gamefiles/WIN95/Cwg2.exe" \
  -postScript ExportFunctions.py "$PWD/re/functions.txt" \
  -scriptPath "$PWD/re/scripts"
```

Expected: several minutes of analysis logs ending with `Exported N functions` where N is in the low thousands (a 1.4MB MSVC binary typically yields 2,000–5,000). If `analyzeHeadless` isn't found, check the Caskroom path with `ls "$(brew --prefix)"/Caskroom/ghidra/`.

- [ ] **Step 5: Sanity-check the export**

Run: `wc -l re/functions.txt && head -5 re/functions.txt && grep -c FUN_ re/functions.txt`
Expected: line count matches the exported N; lines look like `00401000 FUN_00401000 74`; most functions are unnamed `FUN_*` (naming happens in Stage 3). Some named entries (MSVC runtime, imported thunks) should also appear.

- [ ] **Step 6: Commit**

```bash
git add re/scripts/ExportFunctions.py re/functions.txt .gitignore
git commit -m "feat: Ghidra headless analysis of Cwg2.exe with exported function inventory"
```

---

### Task 7: Wine reference oracle

Gets the original game running on this Mac for behavior comparison. **Important context:** the disc's `SETUP.EXE` is a 16-bit NE executable that modern Wine cannot run — so we skip the installer and lay files out by hand. `gamefiles/WIN95/Civilwar.ini` tells us everything the installer would have configured: it's path settings pointing at the CD (`d:\cwg\...`) plus `GamePath=c:\game\`.

This task involves GUI interaction and is inherently exploratory. **Timebox it:** if the game won't reach the main menu after the documented attempts plus ~30 minutes of troubleshooting, write up findings in `docs/oracle/setup.md` and stop — the oracle is supporting infrastructure, not a gate for Stage 1.

**Files:**
- Create: `docs/oracle/setup.md`
- Create: `docs/oracle/main-menu.png` (screenshot, if successful)

- [ ] **Step 1: Install Wine (Gcenx CrossOver build — best 32-bit support on Apple Silicon)**

```bash
brew install --cask --no-quarantine gcenx/wine/wine-crossover
```

If that cask name fails, run `brew search wine` and prefer, in order: `wine-crossover`, `wine-stable`, `kegworks`. Record what was actually installed in `docs/oracle/setup.md`.

- [ ] **Step 2: Create a dedicated prefix and lay out the game as the installer would have**

```bash
export WINEPREFIX="$HOME/.wine-cwg2"
wineboot 2>/dev/null || wine wineboot   # whichever entrypoint the build provides
WINC="$WINEPREFIX/drive_c"
mkdir -p "$WINC/game" "$WINC/cwg"
cp -R ~/git/cwg2/gamefiles/WIN95/ "$WINC/game/"
cp -R ~/git/cwg2/iso/CWG2DATA/ "$WINC/cwg/"
```

- [ ] **Step 3: Rewrite the INI for local paths and install it**

Create `$WINC/game/Civilwar.ini` with this exact content (only the five path lines differ from the shipped file — `d:\cwg\` becomes `c:\cwg\`):

```ini
[main]
TablePath=c:\cwg\spread\
SaveGamePath=c:\cwg\savegame\
ScenarioPath=c:\cwg\scenario\
CampaignPath=c:\cwg\campaign\
CDRootPath=c:\cwg\
GamePath=c:\game\
VP_attack_regiment=3
VP_attack_brigade=6
VP_creation_regiment=10
VP_creation_brigade=20
VP_attacks_to_create=3
VP_hold=.05
Language=English
VictoryWeightP1=10
VictoryWeightP2=12
```

Then copy it where a Win95 app may also look for it:

```bash
cp "$WINC/game/Civilwar.ini" "$WINC/windows/civilwar.ini"
```

- [ ] **Step 4: Launch and troubleshoot**

```bash
cd "$WINC/game" && WINEPREFIX="$HOME/.wine-cwg2" wine Cwg2.exe
```

Expected: the Sierra intro / main menu appears. Known likely issues, in order of probability:
1. **256-color / display-mode complaint** — run `winecfg`, enable "Emulate a virtual desktop" at 640×480, retry.
2. **Missing `WING32.dll`** — Wine ships a builtin; verify with `wine --version` ≥ 8.x. If truly missing, note it and stop (timebox).
3. **Smacker intro video hangs** — click through / press Escape; the menu is what matters.

- [ ] **Step 5: Capture evidence and document**

Take a screenshot of the running game (⌘⇧4, click the window) and save as `docs/oracle/main-menu.png`.

Write `docs/oracle/setup.md` recording: which Wine build/version was installed, the prefix path (`~/.wine-cwg2`), the layout performed in Steps 2–3, the exact launch command, any troubleshooting that was needed, and (if it failed) exactly what error occurred and what was tried. This file is how we relaunch the oracle in every later stage.

- [ ] **Step 6: Commit**

```bash
git add docs/oracle
git commit -m "docs: Wine reference oracle setup (original game running for behavior comparison)"
```

---

### Task 8: README and Stage 0 wrap-up

**Files:**
- Create: `README.md`

- [ ] **Step 1: Write `README.md`**

```markdown
# Civil War General 2 — Native macOS Port

A from-scratch native macOS rebuild of Sierra's *Civil War Generals 2* (1997),
reimplemented in C++20/SDL2 with game logic recovered from the original binary
via Ghidra. Personal project; original game assets are not distributed and are
gitignored.

## Layout

| Path | Contents |
|---|---|
| `engine/` | The C++20/SDL2 engine (CMake) |
| `tools/` | Asset viewers and format dumpers (from Stage 1) |
| `re/` | Ghidra scripts and exported analysis; the binary project itself is gitignored |
| `docs/` | Design spec, implementation plans, file-format docs, oracle setup |
| `gamefiles/` | Installed game extracted from the CD's InstallShield CABs (gitignored) |
| `iso/` | Raw CD contents (gitignored) |

## Build & run

    brew install cmake ninja sdl2
    cmake -S engine -B build -G Ninja
    cmake --build build
    ctest --test-dir build --output-on-failure
    ./build/cwg2

## Reference oracle

The original Windows build runs under Wine for behavior comparison —
see `docs/oracle/setup.md`.

## Documents

- Design spec: `docs/superpowers/specs/2026-07-04-cwg2-mac-port-design.md`
- Stage 0 plan: `docs/superpowers/plans/2026-07-05-stage0-foundations.md`
```

- [ ] **Step 2: Final verification of all Stage 0 deliverables**

Run: `cmake --build build && ctest --test-dir build --output-on-failure && wc -l re/functions.txt && ls docs/oracle/`
Expected: clean build, all tests pass, functions.txt has thousands of lines, oracle docs exist.

- [ ] **Step 3: Commit**

```bash
git add README.md
git commit -m "docs: README with repo layout, build instructions, and oracle pointer"
```
