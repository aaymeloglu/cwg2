# Command Tent Caption Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Restore the Command Tent captions to the original position, alignment, and gold font ink for both sides.

**Architecture:** Use the existing menu font's preserve-ink renderer at the recovered origin (217,445). Verify actual screen rendering against independently measured asset bounds, colors, and pixel counts; retain the full backdrop repaint for clearing.

**Tech Stack:** C++20, Catch2, CMake/ctest, original LBM assets, Python RE gates.

---

Read `docs/superpowers/specs/2026-09-30-command-tent-caption-design.md` first.
Andy approved this concrete small fix and the coordinator chose the fresh
implementer/reviewer pipeline; do not ask another execution-choice question.
The committed spec and this committed plan precede runtime/test edits.

The current quality ledger has no row for the four authorized implementation
files below. Recheck it at dispatch and quote any newly applicable row before
expanding scope. No global font, scaling, palette, input, hit-region, API, modal,
or caption-string change is authorized. The HQ Flee/retreat defect is separate.

Every worker receives these standing instructions:

> never delete files you didn't create; Andy's untracked files are inviolate.

> run builds and test suites in the FOREGROUND and wait — never background a run and idle.

> g_UnitDataTable[i].unk_0x4 + N is ABSOLUTE roster offset N+4 (stat7 = +0x74, stat8 = +0x78, stat9 = +0x7c).

### Task 1: Repair and prove caption rendering in one code batch

**Files:**
- Modify: `engine/src/shell/screens/command_tent_screen.cpp` — local draw call and directly stale evidence comments.
- Modify: `engine/src/shell/screens/command_tent_screen.h` — directly stale phase/evidence comments only.
- Test: `engine/tests/command_tent_test.cpp` — real screen and corpus regression.
- Modify: `re/notes/menu.md` — bounded Command Tent evidence correction.

- [ ] **Step 1: Prepare an isolated implementer checkout and fresh build.**

Coordinator supplies the exact committed plan head and unique worktree. Never
reuse another worker's build or copy/clone/link its `_deps`. CMake must fetch
libsmacker and Catch2 independently from their configured network origins.
Inspect `iso` and `gamefiles` first; only if absent, make asset-only links:

```sh
ln -s /Users/aaymeloglu/git/cwg2/iso iso
ln -s /Users/aaymeloglu/git/cwg2/gamefiles gamefiles
cmake -S engine -B engine/build
```

Use the installed SDL2 configuration. Request narrow network/sandbox access if
needed; a fetch failure does not permit sharing dependencies. Keep logs in the
worker's own build evidence directory, with command, exit code, tested revision,
warnings, and skips. Do not pipe away a failing exit code. No app launch/input.

- [ ] **Step 2: Add the failing corpus render regression.**

Keep the existing eight behavioral cases. Reuse `corpusDataRoot()` and
`RecordingScreenManager`; no synthetic asset writer or production test seam is
needed. `IndexedFramebuffer` exposes `pixel()`, not a raw `data()` accessor.
Add explicit includes `<algorithm>`, `<array>`, `<filesystem>`, `<memory>`,
`<vector>`, `assets/lbm.h`, and `corpus_util.h`. Add this local snapshot helper
inside the existing anonymous namespace:

```cpp
std::vector<uint8_t> tentPixels(const IndexedFramebuffer& fb) {
    std::vector<uint8_t> pixels;
    pixels.reserve(640 * 480);
    for (int y = 0; y < 480; ++y)
        for (int x = 0; x < 640; ++x) pixels.push_back(fb.pixel(x, y));
    return pixels;
}
```

Append this test. The corpus SKIP convention matches `main_menu_test.cpp`;
local acceptance explicitly supplies all assets and permits zero skips.

```cpp
TEST_CASE("corpus: Command Tent captions use original panel and ink",
          "[corpus][command-tent]") {
    const auto root = cwg2::test::corpusDataRoot() / "CWG2DATA";
    const auto pics = root / "PICS";
    for (const char* file : {"FONTS.LBM", "CCOMMAND.LBM", "UCOMMAND.LBM"})
        if (!std::filesystem::exists(pics / file))
            SKIP("game data not present at " + (pics / file).string());
    const auto sheet = loadLbm(pics / "FONTS.LBM");
    struct CaptionPin {
        TentHotspot hotspot;
        int lastX;
        int gold124;
        int gold126;
    };
    // Original window (197,439,252,19) + text offset (20,6).
    // Bounds/counts independently measured from the real assets, not
    // production placement constants or an expected drawText call.
    const std::array<CaptionPin, 4> pins{{
        {TentHotspot::kReturn, 302, 95, 145},
        {TentHotspot::kObjectives, 316, 116, 172},
        {TentHotspot::kCasualty, 307, 103, 160},
        {TentHotspot::kArmory, 306, 100, 157},
    }};
    for (int side : {0, 1}) {
        CAPTURE(side);
        const auto art = loadLbm(pics / (side == 0 ? "CCOMMAND.LBM" : "UCOMMAND.LBM"));
        REQUIRE(art.width == 640);
        REQUIRE(art.height == 480);
        AppContext ctx{};
        ctx.paths = GameDataPaths{root};
        ctx.menuFont = std::make_unique<FontAtlas>(FontAtlas::carve(sheet, kMenuFontSpec));
        RecordingScreenManager rec;
        ctx.screens = &rec;
        CommandTentScreen screen(side);
        screen.enter(ctx);
        REQUIRE_FALSE(rec.noticeShown);
        IndexedFramebuffer fb;
        fb.clear(255);
        screen.render(ctx, fb);
        const auto baseline = tentPixels(fb);
        REQUIRE(baseline == art.pixels);
        CHECK(packRgba(ctx.palette.color(124)) == packRgba(Color{215, 163, 67}));
        CHECK(packRgba(ctx.palette.color(126)) == packRgba(Color{239, 207, 87}));
        std::array<std::vector<uint8_t>, 4> cleanCaptions;
        const auto hover = [&](TentHotspot hotspot) {
            const Rect r = CommandTentScreen::hotspotRect(hotspot);
            screen.handleEvent(ctx, UiEvent::mouseMove(r.x + r.w / 2, r.y + r.h / 2));
        };
        for (size_t i = 0; i < pins.size(); ++i) {
            CAPTURE(i);
            const auto& pin = pins[i];
            hover(pin.hotspot);
            screen.render(ctx, fb);
            auto pixels = tentPixels(fb);
            int minX = 640, minY = 480, maxX = -1, maxY = -1;
            std::array<int, 256> counts{};
            bool insidePanel = true, insideCaption = true;
            for (int y = 0; y < 480; ++y) {
                for (int x = 0; x < 640; ++x) {
                    const size_t pos = size_t(y) * 640 + x;
                    if (pixels[pos] == baseline[pos]) continue;
                    ++counts[pixels[pos]];
                    minX = std::min(minX, x); maxX = std::max(maxX, x);
                    minY = std::min(minY, y); maxY = std::max(maxY, y);
                    insidePanel &= x >= 197 && x < 449 && y >= 439 && y < 458;
                    insideCaption &= x >= 217 && x <= pin.lastX && y >= 445 && y <= 452;
                }
            }
            CHECK(insidePanel);
            CHECK(insideCaption); // also protects every border/padding pixel
            CHECK(minX == 217); CHECK(maxX == pin.lastX);
            CHECK(minY == 445); CHECK(maxY == 452);
            CHECK(counts[124] == pin.gold124);
            CHECK(counts[126] == pin.gold126);
            for (size_t index = 0; index < counts.size(); ++index)
                if (index != 124 && index != 126) CHECK(counts[index] == 0);
            cleanCaptions[i] = pixels;
            screen.handleEvent(ctx, UiEvent::mouseMove(320, 470));
            screen.render(ctx, fb); // reuse the same framebuffer
            CHECK(tentPixels(fb) == baseline);
        }
        // Longer-to-shorter and other transitions without an intervening clear.
        for (size_t i : {size_t(1), size_t(0), size_t(2), size_t(3), size_t(0)}) {
            hover(pins[i].hotspot);
            screen.render(ctx, fb);
            CHECK(tentPixels(fb) == cleanCaptions[i]);
        }
        screen.handleEvent(ctx, UiEvent::mouseMove(320, 470));
        screen.render(ctx, fb);
        CHECK(tentPixels(fb) == baseline);
    }
}
```

The snapshot comparison for transitions tests restoration only; correctness
comes from the independent bounds/colors/counts first. The asset diagnosis
also compared glyph pixels with both actual backdrops: zero coincident ink
values or overlapping duplicate writes, so the table counts are exactly
changed-pixel counts on both sides (240/288/263/257 totals). The actual font
includes j/y kerning in objectives/casualty; their last-x pins cover it.

- [ ] **Step 3: Build and observe the intended red result.**

```sh
cmake --build engine/build -j8
CWG2_DATA=/Users/aaymeloglu/git/cwg2/iso engine/build/cwg2_tests '[command-tent]'
```

Require an assertion failure on the existing caption placement/ink, not a
compile failure, missing asset, notice, or empty test selection. Preserve the
red log and exit code. All eight side/caption combinations must execute.

- [ ] **Step 4: Apply the minimal renderer and bounded evidence corrections.**

Remove the unused `shell/screens/select_common.h` include and `kCaptionInk`.
Replace the current caption draw with:

```cpp
    // Original painted tent: phase 0x3d2 message window (197,439),
    // input_DrawMsgBarText (0042acc0) offset (20,6), menu font, preserve ink.
    if (ctx.menuFont) {
        if (const char* cap = hotspotCaption(hovered_))
            ctx.menuFont->drawTextPreserve(fb, 217, 445, cap);
    }
```

Keep backdrop repaint and all input/hotspot code. Replace the cpp's opening
hotspot evidence paragraph (before its four figure descriptions) with:

```cpp
// Hotspot rects measured from capture 43 in 640x480 content pixels.
// The painted tent is original phase 0x3d2; 0x3d5 is the separate cmdmap
// screen. Keep the port's measured regions: original hover uses a color map
// (00448e40), not the 0x3d5 done-button registration. Where regions overlap,
// hitTest's return->objectives->casualty->armory priority resolves the seam.
```

Replace the done-rectangle comment with:

```cpp
// Shared 0x3d* next/done area, id 0x367: (590,439)-(625,457).
// Retained as the port's return shortcut; the separate original 0x3d5
// registration does not establish the painted tent's hover regions.
```

In the header, change its original phase reference from `0x3d5` to `0x3d2`.
Replace its stale hotspot evidence paragraph with:

```cpp
// Hotspot rects are measured from capture 43; the original painted tent
// uses a color-map hit test (00448e40). The port retains its measured rects
// and the shared done-button return shortcut; caption rendering follows
// the independently recovered message-window path (menu.md).
```

Replace the stale backdrop NOTE with:

```cpp
    // ui_CommandTentIdleHandler (004caeb0) loads this painted phase-0x3d2
    // backdrop; cmdmap.lbm belongs to the separate phase-0x3d5 handler.
```

Replace the `re/notes/menu.md` Command Tent section up to, but excluding,
`**Navigation targets**` with this bounded correction (navigation stays):

```markdown
## Command Tent

The painted scene is original phase `0x3d2`, loaded by
`ui_CommandTentIdleHandler` (`004caeb0`): `CCOMMAND.LBM` for Confederate,
`UCOMMAND.LBM` for Union. `ui_CommandTentWndProc` (`004cabf0`) selects the
separate `cmdmap.lbm` handler for phase `0x3d5`. This corrects the earlier
phase conflation; `cmdmap.lbm` is absent from the shipped corpus.

`ui_RegisterUiWindows` (`00440270:333–357`) creates the 640×480 painted scene
and its message window `(197,439,252,19)`. The loader saves that same panel
rectangle (`004caeb0:121–122`). `input_DrawMsgBarText` (`0042acc0:10–15,42`)
selects the tent panel and draws `DAT_005f28d4` at message-window offset
`(20,6)` with color sentinel `-1`. `00484e80:12–17` adds the window origin
and selects preserve ink: caption origin **(217,445)**, left aligned.

The raw WIN95 executable's dispatch entry `0x4f24c8` points to `0x448e80`.
Hover-enter at `0x448f83–0x448f94` reads the caption cache and calls
`input_DrawMsgBarText`; hover-exit calls `input_ResetMsgBarText` at
`0x448fd1`. The latter restores the saved panel (`0042ad60:15–19`).
The original hit test `00448e40` samples a color map; the port's four
capture-measured rects and existing shared done shortcut remain unchanged.
The phase-0x3d5 done registration is not evidence for those painted regions.

Both assets have the same wooden panel, with index-zero padding at y=460–479.
The eight-row menu font's existing lowercase captions use indices 124 and
126, RGB `(215,163,67)` and `(239,207,87)` in both palettes. Override index
224 varies by side and is unsuitable here. The port now uses preserve ink
at the recovered origin and repaints the backdrop to clear hover text.
The four existing caption strings remain the gameplay.md §4 capture-based
port strings; this repair does not claim a new original-string audit.
Armory remains deferred with the visible not-implemented notice; its tips
modal and weapons UI remain outside this repair.

```

Do not revise the hotspot table or add annotations for the missing handler.

- [ ] **Step 5: Prove green, then three independent semantic mutations.**

Rebuild and run the Step 3 commands; expect pass, no warnings/skips. Save the
fixed cpp bytes in the worker's own evidence directory. For each mutation,
change only the draw expression below, rebuild, rerun `[command-tent]`, and
require the designated assertion failure; restore the fixed bytes using a
normal write (fresh mtime), rebuild, and require green before the next mutation.
Do not use timestamp-preserving copies or reuse a stale executable.

| Mutant draw expression | Intended failed assertion |
|---|---|
| `ctx.menuFont->drawTextPreserve(fb, 217, 456, cap);` | y bounds and panel containment |
| `ctx.menuFont->drawTextPreserve(fb, 320 - ctx.menuFont->textWidthPreserve(cap) / 2, 445, cap);` | x bounds / caption containment |
| `ctx.menuFont->drawText(fb, 217, 445, cap, 224);` | ink counts / forbidden ink index 224 |

Record each build/test exit and failed assertion. A mutation compilation error
or missing test is not evidence. Confirm no mutation remains in `git diff`.

- [ ] **Step 6: Run full acceptance and commit the explicit code batch.**

After the final restored targeted pass, run sequentially in the foreground:

```sh
cmake --build engine/build -j8
CWG2_DATA=/Users/aaymeloglu/git/cwg2/iso ctest --test-dir engine/build --output-on-failure
python3 re/scripts/LintAnnotations.py re/annotations
python3 re/scripts/CheckCoverage.py re/functions.txt re/annotations --strict
python3 re/scripts/CheckCoverage.py re/functions-promoted.txt re/annotations --strict
python3 -m unittest discover -s re/scripts -p 'test_*.py'
git diff --check
```

Require zero warnings, discovery-count guard success, full suite pass with
actual count and zero skips recorded, lint clean, both coverage checks passing,
and all RE Python tests passing. Inspect ctest's `Testing/Temporary/LastTest.log`
for corpus skip messages as well as ctest status. No grind or repeated corpus
runs are required for this caption-only change unless a new concern warrants
one. Do not claim manual play. Review the final file list, then explicitly stage:

```sh
git add -- engine/src/shell/screens/command_tent_screen.cpp engine/src/shell/screens/command_tent_screen.h engine/tests/command_tent_test.cpp re/notes/menu.md
git commit -m "fix: restore original Command Tent caption placement and ink"
```

- [ ] **Step 7: Review, integrate, and deliver the exact reviewed result.**

Coordinator dispatches a separate spec-compliance reviewer first, then a
code-quality reviewer. The spec reviewer builds/tests the committed head in
its own fresh worktree with independently network-fetched dependencies and
runs the full acceptance commands. Quality reviews that exact head and its
artifacts; any reviewer running code also uses its own independent build.
Address findings through the implementer and repeat the affected review.

Integrate the accepted commit. Delegate the root play build at that exact
reviewed integration head and await completion without launching it. Prepare
the PR with the concrete placement/color correction and real validation;
wait for both CI checks to pass. Andy merges. Preserve worktrees, user files,
and evidence; report any unresolved limitation rather than widening scope.
