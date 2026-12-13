#include "ui/font_atlas.h"

#include <cassert>

namespace cwg2 {

namespace {

// The preserve-ink path's italic kerning (FUN_004d5760), single-sourced so the
// draw and the measure can't disagree: before drawing 'f'/'j'/'y' the pen moves
// 1px left; after drawing 'f' it moves 1px left again. drawTextPreserve applies
// these at the pen (guarded on x > 2 as the original does); textWidthPreserve
// sums them (assuming that guard holds — text not in the leftmost 2px).
int kernBefore(unsigned char c) { return (c == 'f' || c == 'j' || c == 'y') ? 1 : 0; }
int kernAfter(unsigned char c) { return c == 'f' ? 1 : 0; }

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
    // The carve arithmetic (and the game's render_RowByteOffset) assumes a
    // 640-byte row stride; both font sheets are 640x480. A different width would
    // shear the glyph grid and sheetAt would silently mask the overrun to
    // background, so fail loudly instead.
    assert(sheet.width == 640 && "font sheet must be 640px wide (see fonts.md)");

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

int FontAtlas::textWidth(std::string_view s) const {
    int w = 0;
    for (unsigned char c : s) w += glyphs_[c].width;
    return w;
}

int FontAtlas::textWidthPreserve(std::string_view s) const {
    int w = 0;
    for (unsigned char c : s) {
        if (glyphs_[c].width == 0) continue;  // absent glyph: no advance, no kern
        w += glyphs_[c].width - kernBefore(c) - kernAfter(c);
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
                                 std::string_view s, bool kern) const {
    drawPreserve(fb, x, y, s, kern, nullptr);
}

void FontAtlas::drawTextPreserveClipped(IndexedFramebuffer& fb, int x, int y,
                                        std::string_view s, int clipRight) const {
    // 004d5760: `clip.right < cellW + x - 1` returns before any glyph (param_7 == 0).
    if (clipRight < cellWidth_ + x - 1) return;
    drawPreserve(fb, x, y, s, /*kern=*/true, &clipRight);
}

void FontAtlas::drawPreserve(IndexedFramebuffer& fb, int x, int y, std::string_view s,
                             bool kern, const int* clipRight) const {
    int penX = x;
    bool first = true;
    for (unsigned char c : s) {
        const Glyph& g = glyphs_[c];
        if (g.width == 0) continue;  // absent glyph: nothing drawn, no advance
        // 004d5760's loop test, on the next glyph after an advance: width + pen - 1 <= clip.right.
        if (clipRight && !first && g.width + penX - 1 > *clipRight) return;
        first = false;
        // Before-blit kerning (guarded on pen x > 2, as the original).
        if (kern && penX > 2) penX -= kernBefore(c);
        // Blit the full cell (cellWidth wide), keeping each ink pixel's index.
        drawSheetRect(fb, g.srcX, g.srcY, cellWidth_, cellHeight_, penX, y);
        penX += g.width;
        // After-blit kerning (guarded on pen x > 2, as the original).
        if (kern && penX > 2) penX -= kernAfter(c);
    }
}

void FontAtlas::drawSheetRect(IndexedFramebuffer& fb, int srcX, int srcY, int w,
                              int h, int dstX, int dstY) const {
    const int rows = static_cast<int>(sheet_.size() / (stride_ ? stride_ : 1));
    for (int row = 0; row < h; ++row) {
        const int dy = dstY + row;
        if (dy < 0 || dy >= IndexedFramebuffer::kHeight) continue;
        for (int col = 0; col < w; ++col) {
            const int dx = dstX + col;
            if (dx < 0 || dx >= IndexedFramebuffer::kWidth) continue;
            const uint8_t src = sheetAt(sheet_, stride_, rows, srcX + col, srcY + row);
            if (src != 0) fb.putPixel(dx, dy, src);
        }
    }
}

std::vector<std::string> wrapText(const FontAtlas& font, const std::string& text, int maxWidth) {
    std::vector<std::string> lines;
    std::string line, word;
    auto flushWord = [&]() {
        if (word.empty()) return;
        std::string candidate = line.empty() ? word : line + " " + word;
        if (font.textWidth(candidate) > maxWidth && !line.empty()) {
            lines.push_back(line);
            line = word;
        } else {
            line = candidate;
        }
        word.clear();
    };
    for (char c : text) {
        if (c == '\n') {
            flushWord();
            lines.push_back(line);
            line.clear();
        } else if (c == ' ') {
            flushWord();
        } else {
            word.push_back(c);
        }
    }
    flushWord();
    if (!line.empty() || lines.empty()) lines.push_back(line);
    return lines;
}

std::vector<CenteredLine> wrapCentered(const FontAtlas& font, const std::string& text,
                                       int maxWidth, WrapMode mode) {
    std::vector<CenteredLine> lines;
    const size_t n = text.size();
    size_t pos = 0;
    size_t drawStart = 0;
    while (pos < n) {
        // 004d63b0 checks for end of text before it skips hidden spaces.
        if (mode == WrapMode::Count) pos = drawStart;
        int runWidth = 0;             // iVar7: width since the last breakpoint
        int lineWidth = 0;            // local_1c: width of the whole line so far
        int committedWidth = 0;       // local_18: the centering-width snapshot
        size_t breakPos = pos;        // local_14: cut point at the last breakpoint
        size_t textEnd = n;           // exclusive end of THIS line's text
        size_t nextStart = n;         // where the next line resumes scanning
        bool skipLeadingSpaces = false;  // bVar3: only set on the breakpoint-cut path

        size_t i = pos;
        for (; i < n; ++i) {
            const char c = text[i];
            if (c == '\n') {
                // A hard newline break: the newline itself is consumed but
                // not drawn (unlike the decomp's raw pointer arithmetic,
                // which leaves it in the draw range as a harmless 0-width
                // glyph -- excluding it here keeps returned text clean).
                committedWidth = lineWidth;
                textEnd = i;
                nextStart = i + 1;
                break;
            }
            const int w = font.glyphWidth(static_cast<unsigned char>(c));
            runWidth += w;
            lineWidth += w;
            if (maxWidth < runWidth) {
                // Hard mid-word cut: committedWidth is intentionally left
                // alone here (see wrapCentered's own doc).
                textEnd = nextStart = i + 1;
                break;
            }
            if (maxWidth < lineWidth) {
                // Break at the last recorded space/hyphen; committedWidth
                // already holds that breakpoint's width.
                textEnd = nextStart = breakPos;
                skipLeadingSpaces = true;
                break;
            }
            if (c == ' ' || c == '-') {
                runWidth = 0;
                committedWidth = lineWidth;
                breakPos = i + 1;
            }
        }
        if (i == n) {
            committedWidth = lineWidth;
            textEnd = nextStart = n;
        }

        // 004d5cb0/5ee0/6130 advance the draw pointer independently of the scan.
        const size_t start = std::min(drawStart, textEnd);
        lines.push_back({text.substr(start, textEnd - start), committedWidth});
        pos = std::max(drawStart, nextStart);
        drawStart = pos;
        if (skipLeadingSpaces)
            while (drawStart < n && text[drawStart] == ' ') ++drawStart;
    }
    return lines;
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

const FontAtlas::CarveSpec kNameplateFontSpec{
    /*primaryCol=*/0,  /*primaryRow=*/0xac, /*extCol=*/300, /*extRow=*/0xb5,
    /*cellWidth=*/10,  /*cellHeight=*/9,    /*lineAdvance=*/9,
    /*name=*/"nameplate-title (DAT_005e0618)"};

const FontAtlas::CarveSpec kTerrainDataFontSpec{
    /*primaryCol=*/0,  /*primaryRow=*/0x7d, /*extCol=*/300, /*extRow=*/0x86,
    /*cellWidth=*/10,  /*cellHeight=*/9,    /*lineAdvance=*/9,
    /*name=*/"terrain-data (DAT_005e05c8)"};

const FontAtlas::CarveSpec kCampaignSummaryFontSpec{
    /*primaryCol=*/0,  /*primaryRow=*/0x18e, /*extCol=*/0xe0, /*extRow=*/0x1aa,
    /*cellWidth=*/16,  /*cellHeight=*/14,    /*lineAdvance=*/14,
    /*name=*/"campaign-summary (DAT_005f2904, FONT5.LBM)"};

const FontAtlas::CarveSpec kReportRowFontSpec{0, 212, 300, 221, 10, 9, 9, "report row (005f4144)"};
const FontAtlas::CarveSpec kResultRowFontSpec{0, 346, 300, 355, 10, 9, 9, "result row (005e05fc)"};

const FontAtlas::CarveSpec kHospitalReportFontSpec{
    /*primaryCol=*/0,  /*primaryRow=*/0x41, /*extCol=*/0xe0, /*extRow=*/0x5d,
    /*cellWidth=*/16,  /*cellHeight=*/14,   /*lineAdvance=*/14,
    /*name=*/"hospital-report (DAT_005f4128)"};

}  // namespace cwg2
