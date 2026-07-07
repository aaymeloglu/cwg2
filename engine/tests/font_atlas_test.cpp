// Tests for the carved bitmap fonts (ui/font_atlas.h). Corpus-gated: the carve
// needs the real FONTS.LBM, so these SKIP when the shipped data is absent,
// using the same CWG2_DATA convention as the other corpus tests. Exact-value
// assertions are sourced from re/notes/fonts.md (recovered from
// render_BuildFont 004d55c0 and the width scanner FUN_004d5550).
#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <filesystem>

#include "assets/lbm.h"
#include "ui/font_atlas.h"

namespace fs = std::filesystem;
using namespace cwg2;

namespace {

// FONTS.LBM lives at <root>/CWG2DATA/PICS/FONTS.LBM.
fs::path corpusFontsLbmOrSkip() {
    fs::path root;
    if (const char* env = std::getenv("CWG2_DATA"))
        root = fs::path(env);
    else
        root = fs::path(CWG2_REPO_ROOT) / "iso";
    fs::path lbm = root / "CWG2DATA" / "PICS" / "FONTS.LBM";
    if (!fs::exists(lbm)) SKIP("font sheet not present at " + lbm.string());
    return lbm;
}

}  // namespace

TEST_CASE("carve produces glyphs with sane metrics") {
    auto sheet = loadLbm(corpusFontsLbmOrSkip());
    FontAtlas f = FontAtlas::carve(sheet, kMenuFontSpec);

    // Exact: kMenuFontSpec is cellHeight 8 (render_LoadFonts 0049fa20:20).
    REQUIRE(f.height() == 8);
    // Exact: space is synthesized as (cellW>>2)+1 = (10>>2)+1 = 3
    // (FUN_004d5550 space case; re/notes/fonts.md).
    REQUIRE(f.glyphWidth(' ') == 3);
    REQUIRE(f.spacing() == 0);  // advance gap is baked into glyph widths

    REQUIRE(f.glyphWidth('A') > 0);
    REQUIRE(f.glyphWidth('A') <= kMenuFontSpec.cellWidth);  // clamped to cell
    // No separate spacing: textWidth is the plain sum of glyph advances.
    REQUIRE(f.textWidth("AB") ==
            f.glyphWidth('A') + f.glyphWidth('B') + f.spacing());
}

TEST_CASE("small font has its own recovered height") {
    auto sheet = loadLbm(corpusFontsLbmOrSkip());
    FontAtlas f = FontAtlas::carve(sheet, kSmallFontSpec);
    // Exact: kSmallFontSpec is cellHeight 9 (render_LoadFonts 0049fa20:21).
    REQUIRE(f.height() == 9);
    REQUIRE(f.glyphWidth(' ') == 3);  // same cellW 10 → same space width
}

TEST_CASE("drawText writes ink pixels as the override color") {
    auto sheet = loadLbm(corpusFontsLbmOrSkip());
    FontAtlas f = FontAtlas::carve(sheet, kMenuFontSpec);
    IndexedFramebuffer fb;
    fb.clear(0);
    f.drawText(fb, 10, 10, "A", 200);

    bool anyInk = false;
    for (int y = 10; y < 10 + f.height(); ++y)
        for (int x = 10; x < 10 + f.glyphWidth('A'); ++x)
            if (fb.pixel(x, y) == 200) anyInk = true;
    REQUIRE(anyInk);
}

TEST_CASE("drawText paints only the passed color and leaves background clear") {
    auto sheet = loadLbm(corpusFontsLbmOrSkip());
    FontAtlas f = FontAtlas::carve(sheet, kMenuFontSpec);
    IndexedFramebuffer fb;
    fb.clear(7);  // non-zero canvas
    f.drawText(fb, 0, 0, "A", 200);

    // Every touched pixel is either untouched canvas (7) or the ink color (200);
    // the glyph never writes any other index (no baked source colors leak in).
    for (int y = 0; y < f.height(); ++y)
        for (int x = 0; x < f.glyphWidth('A'); ++x) {
            uint8_t p = fb.pixel(x, y);
            REQUIRE((p == 7 || p == 200));
        }
}

TEST_CASE("textWidth of empty string is zero; unknown glyphs fall back") {
    auto sheet = loadLbm(corpusFontsLbmOrSkip());
    FontAtlas f = FontAtlas::carve(sheet, kMenuFontSpec);
    REQUIRE(f.textWidth("") == 0);
    // Control char 0x01 is outside the carved range: width 0, no advance, no
    // crash when drawn.
    REQUIRE(f.textWidth("\x01") == 0);
    IndexedFramebuffer fb;
    fb.clear(0);
    f.drawText(fb, 5, 5, "\x01", 200);  // must not crash or paint
    REQUIRE(f.glyphWidth(0x7f) == 0);   // just past the last carved glyph '~'
}
