#include "ui/font_atlas.h"

namespace cwg2 {

namespace {

// Reads one pixel from a sheet copy; out-of-bounds reads count as background
// (index 0), so a spec whose block runs off the sheet degrades instead of
// crashing.
uint8_t sheetAt(const std::vector<uint8_t>& px, int stride, int rows, int x,
                int y) {
    if (x < 0 || y < 0 || x >= stride || y >= rows) return 0;
    return px[static_cast<size_t>(y) * stride + x];
}

// The width scanner, FUN_004d5550 (see re/notes/fonts.md): space is
// synthesized as cellW/4 + 1; every other glyph's drawn width is the rightmost
// inked column (0-based, 0 if the cell is blank) + 2, clamped to the cell width.
int scanGlyphWidth(const std::vector<uint8_t>& px, int stride, int rows, int x,
                   int y, int cellW, int cellH, bool isSpace) {
    if (isSpace) return (cellW >> 2) + 1;
    int rightmost = 0;
    for (int row = 0; row < cellH; ++row) {
        int rowRight = 0;
        for (int col = 0; col < cellW; ++col)
            if (sheetAt(px, stride, rows, x + col, y + row) != 0) rowRight = col;
        if (rightmost < rowRight) rightmost = rowRight;
    }
    int w = rightmost + 2;
    return w > cellW ? cellW : w;
}

}  // namespace

FontAtlas FontAtlas::carve(const IndexedImage& sheet, const CarveSpec& spec) {
    FontAtlas f;
    f.stride_ = sheet.width;
    f.cellWidth_ = spec.cellWidth;
    f.cellHeight_ = spec.cellHeight;
    f.lineAdvance_ = spec.lineAdvance;
    f.sheet_ = sheet.pixels;  // private copy to blit from

    const int rows = sheet.height;
    const int rowWidth = sheet.width;  // the game's 0x280 row budget

    // Primary block: printable ASCII, left-to-right, wrapping at the row width.
    // Matches render_BuildFont's cell walk (004d55c0), including the quirk that
    // the budget resets to the full row width on wrap (harmless: primaryCol==0).
    int x = spec.primaryCol;
    int y = spec.primaryRow;
    int budget = rowWidth - spec.primaryCol;
    for (int c = kFirstGlyph; c <= kLastGlyph; ++c) {
        Glyph& g = f.glyphs_[static_cast<unsigned char>(c)];
        g.srcX = x;
        g.srcY = y;
        g.width = scanGlyphWidth(f.sheet_, f.stride_, rows, x, y, spec.cellWidth,
                                 spec.cellHeight, c == kFirstGlyph);
        budget -= spec.cellWidth;
        if (budget < spec.cellWidth) {
            budget = rowWidth;
            y += spec.cellHeight;
            x = spec.primaryCol;
        } else {
            x += spec.cellWidth;
        }
    }

    // Extended (accented Latin-1) block intentionally not carved: its char-code
    // list (DAT_004fc078) is a binary table not yet recovered, and the shell is
    // ASCII-only. See re/notes/fonts.md "Open questions".
    return f;
}

namespace {

// Per-char kerning the preserve-ink path applies (FUN_004d5760): 'f' loses 2px
// of advance (a 1px nudge before the blit and 1px after), 'j' and 'y' lose 1px
// (nudge before only). The original guards each nudge on pen x > 2; a measure
// function has no pen, so it assumes that guard holds (text not in the left 2px).
int preserveKern(unsigned char c) {
    if (c == 'f') return 2;
    if (c == 'j' || c == 'y') return 1;
    return 0;
}

}  // namespace

int FontAtlas::textWidth(std::string_view s) const {
    int w = 0;
    for (unsigned char c : s) w += glyphs_[c].width;
    return w;
}

int FontAtlas::textWidthPreserve(std::string_view s) const {
    int w = 0;
    for (unsigned char c : s) {
        if (glyphs_[c].width == 0) continue;  // absent glyph: no advance, no kern
        w += glyphs_[c].width - preserveKern(c);
    }
    return w;
}

void FontAtlas::drawText(IndexedFramebuffer& fb, int x, int y,
                         std::string_view s, uint8_t color) const {
    const int rows = static_cast<int>(sheet_.size() / (stride_ ? stride_ : 1));
    int penX = x;
    for (unsigned char c : s) {
        const Glyph& g = glyphs_[c];
        if (g.width == 0) continue;  // absent glyph: nothing drawn, no advance
        for (int row = 0; row < cellHeight_; ++row) {
            const int dy = y + row;
            if (dy < 0 || dy >= IndexedFramebuffer::kHeight) continue;
            for (int col = 0; col < g.width; ++col) {
                const int dx = penX + col;
                if (dx < 0 || dx >= IndexedFramebuffer::kWidth) continue;
                if (sheetAt(sheet_, stride_, rows, g.srcX + col, g.srcY + row) !=
                    0)
                    fb.putPixel(dx, dy, color);
            }
        }
        penX += g.width;
    }
}

void FontAtlas::drawTextPreserve(IndexedFramebuffer& fb, int x, int y,
                                 std::string_view s) const {
    const int rows = static_cast<int>(sheet_.size() / (stride_ ? stride_ : 1));
    int penX = x;
    for (unsigned char c : s) {
        const Glyph& g = glyphs_[c];
        if (g.width == 0) continue;  // absent glyph: nothing drawn, no advance
        // Before-blit kerning: f/j/y shift the pen 1px left (guarded on x > 2).
        if ((c == 'f' || c == 'j' || c == 'y') && penX > 2) --penX;
        // Blit the full cell (cellWidth wide), keeping each ink pixel's index.
        for (int row = 0; row < cellHeight_; ++row) {
            const int dy = y + row;
            if (dy < 0 || dy >= IndexedFramebuffer::kHeight) continue;
            for (int col = 0; col < cellWidth_; ++col) {
                const int dx = penX + col;
                if (dx < 0 || dx >= IndexedFramebuffer::kWidth) continue;
                const uint8_t src =
                    sheetAt(sheet_, stride_, rows, g.srcX + col, g.srcY + row);
                if (src != 0) fb.putPixel(dx, dy, src);
            }
        }
        penX += g.width;
        // After-blit kerning: 'f' shifts 1px left again (guarded on x > 2).
        if (c == 'f' && penX > 2) --penX;
    }
}

// render_LoadFonts (0049fa20) call sites; see re/notes/fonts.md.
const FontAtlas::CarveSpec kMenuFontSpec{
    /*primaryCol=*/0,  /*primaryRow=*/0,   /*extCol=*/300, /*extRow=*/8,
    /*cellWidth=*/10,  /*cellHeight=*/8,   /*lineAdvance=*/10,
    /*name=*/"menu-body (DAT_005f28d4)"};

const FontAtlas::CarveSpec kSmallFontSpec{
    /*primaryCol=*/0,  /*primaryRow=*/0x23, /*extCol=*/300, /*extRow=*/0x2c,
    /*cellWidth=*/10,  /*cellHeight=*/9,    /*lineAdvance=*/9,
    /*name=*/"list-row (DAT_005e0660)"};

}  // namespace cwg2
