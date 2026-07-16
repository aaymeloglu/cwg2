// Tests for the carved bitmap fonts (ui/font_atlas.h). Corpus-gated: the carve
// needs the real FONTS.LBM, so these SKIP when the shipped data is absent,
// using the same CWG2_DATA convention as the other corpus tests. Exact-value
// assertions are sourced from re/notes/fonts.md (recovered from
// render_BuildFont 004d55c0 and the width scanner FUN_004d5550).
#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <filesystem>

#include "assets/indexed_image.h"
#include "assets/lbm.h"
#include "ui/font_atlas.h"

namespace fs = std::filesystem;
using namespace cwg2;

namespace {

// A solid-ink sheet -> every glyph carves to the full fixed cell width, giving
// deterministic textWidth metrics without the corpus FONTS.LBM. Used by the
// wrapText cases below (which must run regardless of shipped data).
FontAtlas syntheticFont() {
    IndexedImage sheet;
    sheet.width = 640;
    sheet.height = 32;
    sheet.pixels.assign(size_t(sheet.width) * sheet.height, 1);
    for (auto& c : sheet.palette) c = Color{200, 200, 200};
    return FontAtlas::carve(sheet, kMenuFontSpec);
}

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

    // Exact measured advances (fonts.md "Measured advances"): these pin the
    // carve ORIGIN — an off-by-one row/column shift would change them.
    REQUIRE(f.glyphWidth('A') == 8);
    REQUIRE(f.glyphWidth('i') == 5);
    REQUIRE(f.glyphWidth('W') == 10);
    REQUIRE(f.glyphWidth('i') < f.glyphWidth('W'));  // proportional, not fixed
    REQUIRE(f.glyphWidth('A') <= kMenuFontSpec.cellWidth);  // clamped to cell
    // No separate spacing: textWidth is the plain sum of glyph advances.
    REQUIRE(f.textWidth("AB") ==
            f.glyphWidth('A') + f.glyphWidth('B') + f.spacing());
}

TEST_CASE("carve origin is pinned by a known ink pixel") {
    auto sheet = loadLbm(corpusFontsLbmOrSkip());
    FontAtlas f = FontAtlas::carve(sheet, kMenuFontSpec);
    IndexedFramebuffer fb;
    fb.clear(0);
    f.drawText(fb, 0, 0, "A", 200);
    // 'A' has its top-row ink at glyph-relative (2,0); columns 0-1 are blank
    // (fonts.md). A shifted origin would move or blank this pixel.
    REQUIRE(fb.pixel(2, 0) == 200);
    REQUIRE(fb.pixel(0, 0) == 0);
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

TEST_CASE("drawTextPreserve keeps the baked sheet index and differs from override") {
    auto sheet = loadLbm(corpusFontsLbmOrSkip());
    FontAtlas f = FontAtlas::carve(sheet, kMenuFontSpec);

    IndexedFramebuffer pres;
    pres.clear(0);
    f.drawTextPreserve(pres, 0, 0, "A");
    // Exact: 'A' ink is baked as palette index 121 (fonts.md). Preserve writes
    // that source index verbatim, not a recolor.
    REQUIRE(pres.pixel(2, 0) == 121);
    REQUIRE(pres.pixel(0, 0) == 0);  // background stays transparent

    IndexedFramebuffer ovr;
    ovr.clear(0);
    f.drawText(ovr, 0, 0, "A", 200);
    // Same glyph, same pixel: the two paths disagree (baked 121 vs override 200).
    REQUIRE(ovr.pixel(2, 0) == 200);
    REQUIRE(pres.pixel(2, 0) != ovr.pixel(2, 0));
}

TEST_CASE("preserve-ink kerning shortens the advance for f/j/y") {
    auto sheet = loadLbm(corpusFontsLbmOrSkip());
    FontAtlas f = FontAtlas::carve(sheet, kMenuFontSpec);

    // Exact kerning (fonts.md): 'f' -2, 'j' -1, 'y' -1; other chars unchanged.
    REQUIRE(f.textWidthPreserve("f") == f.glyphWidth('f') - 2);
    REQUIRE(f.textWidthPreserve("j") == f.glyphWidth('j') - 1);
    REQUIRE(f.textWidthPreserve("y") == f.glyphWidth('y') - 1);
    REQUIRE(f.textWidthPreserve("A") == f.glyphWidth('A'));  // no kern
    // The color path does not kern, so it is wider on a kerned string.
    REQUIRE(f.textWidthPreserve("fjy") < f.textWidth("fjy"));
    REQUIRE(f.textWidth("fjy") == f.textWidthPreserve("fjy") + 4);  // 2+1+1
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

// --- wrapText (shared modal word-wrap helper) -------------------------------

TEST_CASE("wrapText keeps a fitting string on one line") {
    const FontAtlas f = syntheticFont();
    const std::vector<std::string> lines = wrapText(f, "hello world", 10000);
    REQUIRE(lines.size() == 1);
    CHECK(lines[0] == "hello world");
}

TEST_CASE("wrapText breaks hard on an explicit newline") {
    const FontAtlas f = syntheticFont();
    const std::vector<std::string> lines = wrapText(f, "one\ntwo", 10000);
    REQUIRE(lines.size() == 2);
    CHECK(lines[0] == "one");
    CHECK(lines[1] == "two");
}

TEST_CASE("wrapText wraps on width, one word per line when the budget is tight") {
    const FontAtlas f = syntheticFont();
    // maxWidth = one word's own width -> each following word overflows and
    // starts a new line.
    const int w = f.textWidth("one");
    const std::vector<std::string> lines = wrapText(f, "one two three", w);
    REQUIRE(lines.size() == 3);
    CHECK(lines[0] == "one");
    CHECK(lines[1] == "two");
    CHECK(lines[2] == "three");
}

TEST_CASE("wrapText always yields at least one (possibly empty) line") {
    const FontAtlas f = syntheticFont();
    const std::vector<std::string> lines = wrapText(f, "", 10000);
    REQUIRE(lines.size() == 1);
    CHECK(lines[0].empty());
}
