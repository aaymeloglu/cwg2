#pragma once

#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

#include "assets/indexed_image.h"
#include "platform/framebuffer.h"

namespace cwg2 {

// One carved bitmap font: per-glyph rects and drawn widths sliced from a font
// sheet (fonts.lbm / font5.lbm), plus a private copy of the sheet pixels to
// blit from. Carving rules recovered from render_BuildFont (004d55c0), the
// width scanner FUN_004d5550, and the color-override draw path FUN_004d59c0 /
// FUN_004d5b70 — see re/notes/fonts.md.
//
// drawText paints every ink pixel (source index != 0) as one palette color and
// leaves index-0 pixels transparent, matching the game's color-override text
// path. Inter-glyph spacing is baked into each glyph's advance by the scanner
// (a +1px trailing gap), so textWidth is the plain sum of glyph widths and
// spacing() is 0.
class FontAtlas {
public:
    // A CarveSpec names one render_BuildFont invocation on a font sheet. Fields
    // mirror that function's args (see re/notes/fonts.md); every shipped call
    // passes primaryCol == 0.
    struct CarveSpec {
        int primaryCol;    // start column (x) of the printable-ASCII block
        int primaryRow;    // start row (y) of the printable-ASCII block
        int extCol;        // start column of the accented block, or kNoExtended
        int extRow;        // start row of the accented block
        int cellWidth;     // fixed cell width / max glyph advance
        int cellHeight;    // glyph height and vertical stride
        int lineAdvance;   // stored line-leading hint; unused by drawText
        const char* name;  // documentation only
    };

    // extCol sentinel: no accented block (render_BuildFont's param_4 == -1).
    static constexpr int kNoExtended = -1;

    // First and last char codes of the printable-ASCII block (space..'~').
    static constexpr unsigned char kFirstGlyph = 0x20;
    static constexpr unsigned char kLastGlyph = 0x7e;

    static FontAtlas carve(const IndexedImage& sheet, const CarveSpec& spec);

    int height() const { return cellHeight_; }
    int spacing() const { return 0; }  // advance gap is baked into glyph widths
    int glyphWidth(unsigned char ch) const { return glyphs_[ch].width; }
    int textWidth(std::string_view s) const;

    // Draws s with its top-left at (x, y). Every ink pixel becomes `color`;
    // background (index 0) stays transparent. Pixels outside the framebuffer
    // are clipped. Unknown glyphs (width 0) draw nothing and advance nothing.
    void drawText(IndexedFramebuffer& fb, int x, int y, std::string_view s,
                  uint8_t color) const;

private:
    struct Glyph {
        int srcX = 0;    // top-left column in the sheet copy
        int srcY = 0;    // top-left row in the sheet copy
        int width = 0;   // measured advance; 0 = absent
    };

    int stride_ = 0;       // sheet row stride (== sheet width)
    int cellWidth_ = 0;
    int cellHeight_ = 0;
    int lineAdvance_ = 0;
    std::vector<uint8_t> sheet_;          // private copy of the source pixels
    std::array<Glyph, 256> glyphs_{};     // indexed by char code
};

// The two general-purpose text fonts the menu shell uses, from FONTS.LBM
// (g_FontSheetMain). Values + citations in re/notes/fonts.md.
extern const FontAtlas::CarveSpec kMenuFontSpec;   // DAT_005f28d4, body/UI, h8
extern const FontAtlas::CarveSpec kSmallFontSpec;  // DAT_005e0660, list, h9

}  // namespace cwg2
