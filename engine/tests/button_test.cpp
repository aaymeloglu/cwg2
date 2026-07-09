#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <filesystem>

#include "assets/lbm.h"
#include "render/palette.h"
#include "ui/button.h"
#include "ui/font_atlas.h"
#include "ui/win95_style.h"

namespace fs = std::filesystem;
using namespace cwg2;

namespace {
std::array<Color, 256> vgaPalette() {
    std::array<Color, 256> p{};
    p[0] = {0, 0, 0};
    p[7] = {192, 192, 192};
    p[8] = {128, 128, 128};
    p[15] = {255, 255, 255};
    return p;
}

// The menu font, or SKIP — mirrors font_atlas_test's corpus convention.
FontAtlas menuFontOrSkip() {
    fs::path root = std::getenv("CWG2_DATA") ? fs::path(std::getenv("CWG2_DATA"))
                                             : fs::path(CWG2_REPO_ROOT) / "iso";
    fs::path lbm = root / "CWG2DATA" / "PICS" / "FONTS.LBM";
    if (!fs::exists(lbm)) SKIP("font sheet not present at " + lbm.string());
    return FontAtlas::carve(loadLbm(lbm), kMenuFontSpec);
}
}  // namespace

TEST_CASE("click fires on down+up inside; not on up outside") {
    int fired = 0;
    Button b({10, 10, 50, 20}, "OK", [&] { ++fired; });
    b.handleEvent(UiEvent::mouseDown(15, 15));
    REQUIRE(b.pressed());
    b.handleEvent(UiEvent::mouseUp(15, 15));
    REQUIRE(fired == 1);
    b.handleEvent(UiEvent::mouseDown(15, 15));
    b.handleEvent(UiEvent::mouseUp(200, 200));  // capture routes it here; outside = no fire
    REQUIRE(fired == 1);
    REQUIRE(!b.pressed());
}

TEST_CASE("Space/Enter fire when focused; disabled button never fires") {
    int fired = 0;
    Button b({0, 0, 10, 10}, "Go", [&] { ++fired; });
    b.focused = true;
    b.handleEvent(UiEvent::key(UiKey::Space));
    b.handleEvent(UiEvent::key(UiKey::Enter));
    REQUIRE(fired == 2);
    b.enabled = false;
    b.handleEvent(UiEvent::key(UiKey::Space));
    b.handleEvent(UiEvent::mouseDown(5, 5));
    b.handleEvent(UiEvent::mouseUp(5, 5));
    REQUIRE(fired == 2);
}

TEST_CASE("a held key's auto-repeat does not re-fire the button") {
    int fired = 0;
    Button b({0, 0, 10, 10}, "Go", [&] { ++fired; });
    // The genuine press fires; the repeats that follow a held key do not.
    b.handleEvent(UiEvent::key(UiKey::Enter, /*shift=*/false, /*isRepeat=*/false));
    b.handleEvent(UiEvent::key(UiKey::Enter, /*shift=*/false, /*isRepeat=*/true));
    b.handleEvent(UiEvent::key(UiKey::Enter, /*shift=*/false, /*isRepeat=*/true));
    CHECK(fired == 1);
    // The repeat is still consumed (a focused button owns Enter/Space).
    CHECK(b.handleEvent(UiEvent::key(UiKey::Space, false, /*isRepeat=*/true)));
    CHECK(fired == 1);
}

TEST_CASE("focusable() is false when disabled or invisible") {
    Button b({0, 0, 10, 10}, "X", [] {});
    REQUIRE(b.focusable());
    b.enabled = false;
    REQUIRE(!b.focusable());
    b.enabled = true;
    b.visible = false;
    REQUIRE(!b.focusable());
}

TEST_CASE("focused Button plants the dotted focus rectangle") {
    Win95Style style;
    style.resolve(vgaPalette());
    FontAtlas font;  // empty atlas: this is a chrome-only test, no glyphs needed
    Button b({10, 10, 60, 24}, "", [] {});
    b.focused = true;
    IndexedFramebuffer fb;
    fb.clear(0);
    b.render(fb, style, font);
    // Ring is inset 3px (top edge y=13), dotted dark (0) on every other column
    // over the silver (7) face.
    REQUIRE(fb.pixel(13, 13) == 0);  // a dot
    REQUIRE(fb.pixel(14, 13) == 7);  // the gap beside it stays face
}

TEST_CASE("disabled Button draws its label in disabled ink") {
    FontAtlas font = menuFontOrSkip();
    Win95Style style;
    style.resolve(vgaPalette());
    Button b({10, 10, 60, 24}, "Hi", [] {});
    REQUIRE(style.textColor(true) != style.textColor(false));

    IndexedFramebuffer en;
    en.clear(0);
    b.enabled = true;
    b.render(en, style, font);
    IndexedFramebuffer dis;
    dis.clear(0);
    b.enabled = false;
    b.render(dis, style, font);

    // The bevel is identical in both renders, so any pixel that is enabled-ink
    // in `en` yet disabled-ink in `dis` can only be a glyph pixel — proof the
    // label ink tracks textColor(enabled).
    bool labelTracksEnabled = false;
    for (int y = 10; y < 34 && !labelTracksEnabled; ++y)
        for (int x = 10; x < 70; ++x)
            if (en.pixel(x, y) == style.textColor(true) &&
                dis.pixel(x, y) == style.textColor(false)) {
                labelTracksEnabled = true;
                break;
            }
    REQUIRE(labelTracksEnabled);
}
