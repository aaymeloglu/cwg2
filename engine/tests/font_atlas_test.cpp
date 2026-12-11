// Tests for the carved bitmap fonts (ui/font_atlas.h). Corpus-gated: the carve
// needs the real FONTS.LBM, so these SKIP when the shipped data is absent,
// using the same CWG2_DATA convention as the other corpus tests. Exact-value
// assertions are sourced from re/notes/fonts.md (recovered from
// render_BuildFont 004d55c0 and the width scanner FUN_004d5550).
#include <catch2/catch_test_macros.hpp>

#include <filesystem>

#include "assets/indexed_image.h"
#include "assets/lbm.h"
#include "corpus_util.h"
#include "ui/font_atlas.h"
#include "assets/ini.h"
#include "shell/screens/select_common.h"

namespace fs = std::filesystem;
using namespace cwg2;
using cwg2::test::corpusDataRoot;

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
    fs::path lbm = corpusDataRoot() / "CWG2DATA" / "PICS" / "FONTS.LBM";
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

// --- wrapCentered (RE-exact FUN_004d5cb0 wrap, Wave 5 nameplate fix) -------
//
// syntheticFont() gives every non-space glyph a fixed 10px advance (the
// carved cellWidth), so widths below are exact multiples of 10 -- easy to
// hand-verify against the decomp's own per-char accumulation.

// These two are deliberately shaped so a comma/apostrophe wrongly treated as
// a breakpoint produces a DIFFERENT observable result, not just an
// alternate valid split. With "a,bbbbbbb"/maxWidth=25 (10px/glyph): if ','
// is (correctly) not a breakpoint, no breakpoint has fired by the time the
// 3rd char overflows the run (30 > 25), so it's a MID-WORD hard cut -> line
// "a,b", snapshot width 0 (the decomp's local_18 never refreshed). If ','
// were (wrongly) treated as a breakpoint, it commits at char 2 (width 20,
// line "a,") BEFORE the run ever overflows, and the cut lands one character
// earlier with a nonzero snapshot -- both the text AND the width differ, so
// this fails immediately under that mutation (unlike "ab,cd"/maxWidth=25,
// where the hard-cut branch fires at the comma's own position regardless of
// its breakpoint status, making that shape non-discriminating).
TEST_CASE("wrapCentered [RE FUN_004d5cb0]: a comma is not a breakpoint") {
    const FontAtlas f = syntheticFont();
    const auto lines = wrapCentered(f, "a,bbbbbbb", 25);
    REQUIRE(lines.size() >= 2);
    CHECK(lines[0].text == "a,b");
    CHECK(lines[0].width == 0);
}

TEST_CASE("wrapCentered [RE FUN_004d5cb0]: an apostrophe is not a breakpoint") {
    const FontAtlas f = syntheticFont();
    const auto lines = wrapCentered(f, "a'bbbbbbb", 25);
    REQUIRE(lines.size() >= 2);
    CHECK(lines[0].text == "a'b");
    CHECK(lines[0].width == 0);
}

TEST_CASE("wrapCentered [RE FUN_004d5cb0]: breaks at a hyphen like a space") {
    const FontAtlas f = syntheticFont();
    // "foo-bar": the only break candidate is the '-' (no spaces). maxWidth=40
    // exactly fits "foo-" (4 glyphs * 10px); the 5th char ('b') pushes the
    // line to 50 > 40, so it breaks at the hyphen and "bar" starts line 2.
    const auto lines = wrapCentered(f, "foo-bar", 40);
    REQUIRE(lines.size() == 2);
    CHECK(lines[0].text == "foo-");  // the hyphen stays on line 1 (decomp snapshot)
    CHECK(lines[1].text == "bar");
}

TEST_CASE("wrapCentered [RE FUN_004d5cb0]: a single word wider than maxWidth "
          "gets a mid-word hard cut, no hyphenation") {
    const FontAtlas f = syntheticFont();
    // "abcdefgh" (8 glyphs, no breakpoints at all) with maxWidth=25: the run
    // exceeds 25 after the 3rd char (30 > 25) -> hard cut right there.
    const auto lines = wrapCentered(f, "abcdefgh", 25);
    REQUIRE(lines.size() >= 2);
    CHECK(lines[0].text == "abc");
    // No breakpoint has ever fired -> the decomp's local_18 snapshot never
    // updates off its line-initial value of 0 for this hard-cut branch.
    CHECK(lines[0].width == 0);
}

TEST_CASE("wrapCentered [RE FUN_004d5cb0]: per-line centering uses the width "
          "snapshotted at the break, not the drawn text's own width") {
    const FontAtlas f = syntheticFont();
    // "one " (3 letters + the trailing space, 3*10+3=33) fits maxWidth=35;
    // the next word "twothreefourfive" is one unbroken 16-glyph run (no
    // space/hyphen inside it) that itself exceeds 35, so line 2 hard-cuts
    // mid-word after its 4th char (40 > 35).
    const auto lines = wrapCentered(f, "one twothreefourfive", 35);
    REQUIRE(lines.size() >= 2);
    CHECK(lines[0].text == "one ");
    CHECK(lines[0].width == 33);  // "one " (30+3) committed at the space breakpoint
    // Line 2 hard-cuts mid-word: no breakpoint has fired since it started, so
    // its snapshot stays 0 (the decomp's local_18 initial value) even though
    // the drawn text "twot" is visibly 40px wide.
    CHECK(lines[1].text == "twot");
    CHECK(lines[1].width == 0);
    CHECK(lines[1].width != f.textWidth(lines[1].text));
}

TEST_CASE("wrapCentered [RE FUN_004d5cb0]: an explicit newline forces a hard break") {
    const FontAtlas f = syntheticFont();
    const auto lines = wrapCentered(f, "one\ntwo", 10000);
    REQUIRE(lines.size() == 2);
    CHECK(lines[0].text == "one");
    CHECK(lines[1].text == "two");
}

TEST_CASE("wrapCentered [RE FUN_004d5cb0]: leading spaces are dropped after a "
          "breakpoint-triggered wrap") {
    const FontAtlas f = syntheticFont();
    // Two spaces between "one" and "two", maxWidth=33 (exactly "one "):
    // the first space commits as a breakpoint (33 <= 33, no overflow yet);
    // the second space is what overflows (36 > 33), breaking at that first
    // breakpoint and marking the next line to skip leading spaces -- so the
    // still-unconsumed second space is dropped rather than starting line 2.
    const auto lines = wrapCentered(f, "one  two", 33);
    REQUIRE(lines.size() == 2);
    CHECK(lines[0].text == "one ");
    CHECK(lines[1].text == "two");  // not " two"
}

TEST_CASE("wrapCentered [RE FUN_004d5cb0]: empty text yields zero lines") {
    const FontAtlas f = syntheticFont();
    CHECK(wrapCentered(f, "", 10000).empty());
}

TEST_CASE("wrapCentered [RE FUN_004d5cb0]: a fitting title stays one line, "
          "self-centering width equal to its own textWidth") {
    const FontAtlas f = syntheticFont();
    const auto lines = wrapCentered(f, "hi", 10000);
    REQUIRE(lines.size() == 1);
    CHECK(lines[0].text == "hi");
    CHECK(lines[0].width == f.textWidth("hi"));
}

// --- kNameplateFontSpec + wrapCentered against the real corpus font --------

TEST_CASE("kNameplateFontSpec [RE 0049fa20:30 DAT_005e0618] carves its own row, height 9") {
    auto sheet = loadLbm(corpusFontsLbmOrSkip());
    FontAtlas f = FontAtlas::carve(sheet, kNameplateFontSpec);
    REQUIRE(f.height() == 9);
    REQUIRE(f.glyphWidth(' ') == 3);  // same cellW 10 -> same space width
}

TEST_CASE("Wave 5 fix [RE FUN_004d5cb0, predicted layout]: 'Atlanta, Hardee's Attack' wraps "
          "and centers exactly as predicted against the real FONTS.LBM -- line 1 'Atlanta, "
          "Hardee's ' (113px, x=468..581, y=33), line 2 'Attack' (43px, y=42)") {
    auto sheet = loadLbm(corpusFontsLbmOrSkip());
    FontAtlas f = FontAtlas::carve(sheet, kNameplateFontSpec);
    const int kNameplateRectX = 453, kNameplateRectW = 144, kNameplateRectY = 33;

    const auto lines = wrapCentered(f, "Atlanta, Hardee's Attack", kNameplateRectW);
    REQUIRE(lines.size() == 2);

    CHECK(lines[0].text == "Atlanta, Hardee's ");
    CHECK(lines[0].width == 113);
    const int x0 = (kNameplateRectW - lines[0].width) / 2 + kNameplateRectX;
    CHECK(x0 == 468);
    CHECK(x0 + lines[0].width == 581);
    const int y0 = kNameplateRectY;
    CHECK(y0 == 33);

    CHECK(lines[1].text == "Attack");
    CHECK(lines[1].width == 43);
    const int y1 = y0 + f.height();  // lineAdv == cellHeight == 9 for this spec
    CHECK(y1 == 42);

    // The alt-title family ("..., alt N") keeps the same line 1 and appends
    // to line 2, per the pin's own predicted layout.
    const auto altLines = wrapCentered(f, "Atlanta, Hardee's Attack, alt 3", kNameplateRectW);
    REQUIRE(altLines.size() == 2);
    CHECK(altLines[0].text == lines[0].text);
    CHECK(altLines[1].text == "Attack, alt 3");
}

TEST_CASE("fonts.md correction [INV, verified against the real FONTS.LBM]: row 0x7d/0xac "
          "(kNameplateFontSpec's row) are a same-shape recolor of each other, but row "
          "0x23/0xd4 are NOT -- matching cell size does not imply matching glyph art") {
    auto sheet = loadLbm(corpusFontsLbmOrSkip());
    // Direct pixel comparison of the two 10x9 cells FontAtlas::carve would
    // place each glyph in -- replicates its row-wrap (64 cells/row at
    // cellW=10, rowWidth=640) so glyph #64+ compares the correct wrapped
    // row, not a naive col*10 offset past the sheet's own row.
    auto glyphOrigin = [&](int primaryRow, int index) {
        const int perRow = sheet.width / 10;
        return std::pair<int, int>{(index % perRow) * 10, primaryRow + (index / perRow) * 9};
    };
    // Ink-mask equality (pixel != 0 vs == 0), NOT raw index equality: a true
    // recolor keeps the same ink SHAPE but bakes a different palette index,
    // so comparing exact byte values would call every recolored glyph
    // "different" too (its ink pixels genuinely have a different index).
    auto sameShape = [&](int rowA, int rowB, int index) {
        auto [ax0, ay0] = glyphOrigin(rowA, index);
        auto [bx0, by0] = glyphOrigin(rowB, index);
        for (int y = 0; y < 9; ++y)
            for (int x = 0; x < 10; ++x) {
                const bool ai = sheet.pixels[size_t(ay0 + y) * sheet.width + ax0 + x] != 0;
                const bool bi = sheet.pixels[size_t(by0 + y) * sheet.width + bx0 + x] != 0;
                if (ai != bi) return false;
            }
        return true;
    };
    int diff7dac = 0, diff23d4 = 0;
    for (int i = 0; i < 95; ++i) {  // 0x20..0x7e primary block, primaryCol=0
        if (!sameShape(0x7d, 0xac, i)) diff7dac++;
        if (!sameShape(0x23, 0xd4, i)) diff23d4++;
    }
    CHECK(diff7dac == 0);    // 0x7d (DAT_005e05c8) and 0xac (kNameplateFontSpec) match exactly
    CHECK(diff23d4 == 93);  // 0x23 (kSmallFontSpec) and 0xd4 (DAT_005f4144) are a different design
}

// --- GH #24 'c' vs 'o' glyph investigation ----------------------------------
//
// Ink-mask compare of one font's own 'c' against its own 'o' (same technique
// as the row-0x7d/0xac recolor-twin test above -- ink presence, not raw index,
// since a preserve-ink draw keeps each row's own baked color).
namespace {
bool cMatchesO(const FontAtlas& f, int cellW) {
    IndexedFramebuffer cFb, oFb;
    cFb.clear(0);
    oFb.clear(0);
    f.drawTextPreserve(cFb, 0, 0, "c");
    f.drawTextPreserve(oFb, 0, 0, "o");
    for (int y = 0; y < f.height(); ++y)
        for (int x = 0; x < cellW; ++x)
            if ((cFb.pixel(x, y) != 0) != (oFb.pixel(x, y) != 0)) return false;
    return true;
}
}  // namespace

TEST_CASE("[RE] kMenuFontSpec's 'c' is visually distinct from its 'o' -- the font "
          "options_screen.cpp now prefers for its own chrome text (GH #24 fix)") {
    auto sheet = loadLbm(corpusFontsLbmOrSkip());
    FontAtlas f = FontAtlas::carve(sheet, kMenuFontSpec);
    CHECK_FALSE(cMatchesO(f, kMenuFontSpec.cellWidth));
}

TEST_CASE("[INV, verified against the real FONTS.LBM] kSmallFontSpec's and "
          "kNameplateFontSpec's carved 'c' IS pixel-identical to their 'o' -- a baked "
          "ORIGINAL-ASSET defect (not a port carve bug), corroborated by a real in-game "
          "screenshot; pinned so it isn't mistaken for regressed/fixed later") {
    auto sheet = loadLbm(corpusFontsLbmOrSkip());
    // Every OTHER letter in these rows (a,b,d,e,f,g,h,i,j,k,l,m,n,p,q,r,s,t --
    // hand-checked against the shipped art) carves a distinct, sensible
    // letterform; only 'c' duplicates 'o' verbatim. That rules out a carve-
    // arithmetic bug (a wrong row/column offset would garble neighbors too),
    // leaving the shipped bitmap art itself as the source: 'c' and 'o' are
    // baked identically in this row of FONTS.LBM. re/oracle/
    // 47-armory-weapons-report.png's "Purchase:" label (a REAL screenshot of
    // the original 1997 game, this exact UI-text font in actual play) shows
    // the same closed 'c', so the original ships this, invisibly, because its
    // OWN Options dialog is a native Win32 GDI dialog (MS Sans Serif) that
    // never routes through this bitmap font at all -- only the port's
    // decision to substitute a bitmap font for that GDI dialog's text
    // surfaces it. See re/notes/fonts.md.
    FontAtlas small = FontAtlas::carve(sheet, kSmallFontSpec);
    FontAtlas nameplate = FontAtlas::carve(sheet, kNameplateFontSpec);
    CHECK(cMatchesO(small, kSmallFontSpec.cellWidth));
    CHECK(cMatchesO(nameplate, kNameplateFontSpec.cellWidth));
}

// FUN_004d5760 with a clip rect (Stage 42, pins-armory-paint.md §3.1): the Armory's card names stop at the
// last glyph whose width + pen - 1 fits the clip's right edge; capture 47 shows ".69 Farmer SB Musk".
TEST_CASE("drawTextPreserveClipped [RE 004d5760] stops before the first glyph past the clip edge",
          "[stage42]") {
    auto sheet = loadLbm(corpusFontsLbmOrSkip());
    FontAtlas f = FontAtlas::carve(sheet, kSmallFontSpec);
    // Card 0: name at (0x18 + 5, 0x12 + 0x1e), clip right 0x18 + 0x71.
    const int x = 0x1d, y = 0x30, right = 0x89;
    IndexedFramebuffer clipped, expected;
    clipped.clear(0);
    expected.clear(0);
    f.drawTextPreserveClipped(clipped, x, y, ".69 Farmer SB Musket", right);
    f.drawTextPreserve(expected, x, y, ".69 Farmer SB Musk");
    int differing = 0, inkPastEdge = 0;
    for (int yy = 0; yy < IndexedFramebuffer::kHeight; ++yy)
        for (int xx = 0; xx < IndexedFramebuffer::kWidth; ++xx) {
            differing += clipped.pixel(xx, yy) != expected.pixel(xx, yy);
            inkPastEdge += xx > right + f.glyphWidth('k') && clipped.pixel(xx, yy) != 0;
        }
    CHECK(differing == 0);
    CHECK(inkPastEdge == 0);
    // The width rule, not a pixel crop: 'e' would fit only if its width + pen - 1 <= right.
    CHECK(x + f.textWidthPreserve(".69 Farmer SB Musk") + f.glyphWidth('e') - 1 > right);
    CHECK(x + f.textWidthPreserve(".69 Farmer SB Mus") + f.glyphWidth('k') - 1 <= right);
}

TEST_CASE("drawTextPreserveClipped [RE 004d5760] draws nothing when the clip is narrower than one cell",
          "[stage42]") {
    auto sheet = loadLbm(corpusFontsLbmOrSkip());
    FontAtlas f = FontAtlas::carve(sheet, kMenuFontSpec);
    IndexedFramebuffer fb;
    fb.clear(0);
    // clip.right < cellW (10) + x - 1: returns before any glyph, even one that would fit.
    f.drawTextPreserveClipped(fb, 100, 50, "i", 108);
    int ink = 0;
    for (int yy = 0; yy < IndexedFramebuffer::kHeight; ++yy)
        for (int xx = 0; xx < IndexedFramebuffer::kWidth; ++xx) ink += fb.pixel(xx, yy) != 0;
    CHECK(ink == 0);
    // At clip.right == cellW + x - 1 the first glyph draws.
    f.drawTextPreserveClipped(fb, 100, 50, "i", 109);
    for (int yy = 0; yy < IndexedFramebuffer::kHeight; ++yy)
        for (int xx = 0; xx < IndexedFramebuffer::kWidth; ++xx) ink += fb.pixel(xx, yy) != 0;
    CHECK(ink > 0);
}

TEST_CASE("report painting measures a hidden space that scrolling discards (#200)") {
    const auto f = syntheticFont();
    const std::string s = "one  a-b";
    const auto paint = wrapCentered(f, s, 33);
    const auto count = wrapCentered(f, s, 33, WrapMode::Count);
    REQUIRE(count.size() == 2);
    REQUIRE(paint.size() == 2);
    CHECK(paint[1].text == "a-b");
    CHECK(paint[1].width == 33);
    CHECK(count[1].width == 30);
    CHECK(wrapCentered(f, "one  ", 33, WrapMode::Count).size() == 2);
    const auto extra = wrapCentered(f, "one   a-b", 33);
    REQUIRE(extra.size() == 3);
    CHECK(extra[1].text == "a-");
    CHECK(extra[2].text == "b");
    CHECK(wrapCentered(f, "one   a-b", 33, WrapMode::Count).size() == 2);
}

TEST_CASE("Manassas description follows oracle capture 10 (#293)", "[corpus]") {
    const auto font = FontAtlas::carve(loadLbm(corpusFontsLbmOrSkip()), kNameplateFontSpec);
    const auto scf = loadIni(corpusDataRoot() / "CWG2DATA/SCENARIO/BULL2H.SCF");
    const auto lines = wrapCentered(font, scf.concatenated("description"), 415);
    REQUIRE(lines.size() >= 5);
    CHECK(lines[0].text.ends_with("battle "));
    CHECK(lines[1].text.starts_with("of the Civil War.  The Union"));
    CHECK(lines[1].text.ends_with("Brigadier "));
    CHECK(lines[2].text.ends_with("ill-"));
    CHECK(lines[3].text.ends_with("was "));
    CHECK(lines[4].text.starts_with("the largest army"));
    IndexedFramebuffer expected, actual;
    parchment::drawDescription(actual, font, scf.concatenated("description"));
    for (int i = 0; i < 5; ++i)
        font.drawTextPreserve(expected, 111, 274 + 9 * i, lines[size_t(i)].text, false);
    for (int y = 267; y < 346; ++y)
        for (int x = 104; x < 536; ++x)
            REQUIRE(actual.pixel(x, y) == expected.pixel(x, y));
}
