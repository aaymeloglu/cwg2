#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "assets/indexed_image.h"
#include "platform/framebuffer.h"

namespace cwg2 {

// One carved bitmap font: per-glyph rects and drawn widths sliced from a font
// sheet (fonts.lbm / font5.lbm), plus a private copy of the sheet pixels to
// blit from. Carving rules recovered from render_BuildFont (004d55c0) and the
// width scanner FUN_004d5550 — see re/notes/fonts.md.
//
// Each FontAtlas owns a full copy of its source sheet so its glyph pointers
// outlive the caller's IndexedImage — simple and lifetime-independent, at the
// cost of ~300 KB per font. If many fonts ever materialize at once, the escape
// hatch is a single shared immutable sheet the atlases index into.
//
// The game has two text draw paths and this class mirrors both:
//   drawText / textWidth      → color-override path FUN_004d59c0 / FUN_004d5b70:
//        every ink pixel (source index != 0) becomes one passed color; copies
//        the measured glyphWidth; no kerning; advance = sum of glyph widths.
//   drawTextPreserve /        → preserve-ink path FUN_004d5760 / FUN_004d5970:
//     textWidthPreserve          ink pixels keep their baked sheet index; copies
//        the full cell width; applies f/j/y italic kerning (kern = false
//        drops it, for FUN_004d5cb0's aligned text). This is the game's
//        DEFAULT in-frame text path (message bar, reports, weapons panel).
// Both leave index-0 pixels transparent. Inter-glyph spacing is baked into each
// glyph's advance by the scanner (a +1px trailing gap), so spacing() is 0.
class FontAtlas {
public:
    // A CarveSpec names one render_BuildFont invocation on a font sheet. Fields
    // mirror that function's args (see re/notes/fonts.md); every shipped call
    // passes primaryCol == 0. NOTE: carve() currently ignores extCol/extRow/
    // kNoExtended — the accented-Latin-1 block is not carved in the port (the
    // shell is ASCII-only; see re/notes/fonts.md). They are kept so a later
    // stage that needs accented text can wire them up without a spec change.
    struct CarveSpec {
        int primaryCol;    // start column (x) of the printable-ASCII block
        int primaryRow;    // start row (y) of the printable-ASCII block
        int extCol;        // accented block start column, or kNoExtended (unused)
        int extRow;        // accented block start row (unused; see note above)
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

    int cellWidth() const { return cellWidth_; }
    int height() const { return cellHeight_; }
    int lineAdvance() const { return lineAdvance_; }
    int spacing() const { return 0; }  // advance gap is baked into glyph widths
    int glyphWidth(unsigned char ch) const { return glyphs_[ch].width; }

    // Advance of s under each draw path. textWidth is the plain sum of glyph
    // widths (color-override path). textWidthPreserve subtracts the f/j/y
    // kerning (preserve-ink path): 'f' -2, 'j' -1, 'y' -1 per occurrence,
    // assuming the pen is past x=2 (true for any normal layout).
    int textWidth(std::string_view s) const;
    int textWidthPreserve(std::string_view s) const;

    // Color-override draw (FUN_004d59c0): every ink pixel becomes `color`,
    // background (index 0) stays transparent, copying the measured glyph width;
    // no kerning. Pixels outside the framebuffer are clipped; unknown glyphs
    // (width 0) draw nothing and advance nothing.
    void drawText(IndexedFramebuffer& fb, int x, int y, std::string_view s,
                  uint8_t color) const;

    // Preserve-ink draw (FUN_004d5760), the game's default in-frame text path:
    // ink pixels keep their baked sheet index (no recolor), copying the full
    // cell; f/j/y are kerned 1px left before drawing (and 'f' 1px after) when
    // the pen is past x=2. Background stays transparent; clipping and unknown-
    // glyph handling as drawText. `kern = false` is the FUN_004d5cb0 path
    // (FUN_004d5bc0's aligned text): preserve ink, advancing by glyph width,
    // no f/j/y kerning. 5cb0 blits each glyph by its glyph width where 5760
    // blits the full cell; since the width scanner puts the last ink column
    // inside the glyph width, the result looks the same, so both use the cell.
    void drawTextPreserve(IndexedFramebuffer& fb, int x, int y,
                          std::string_view s, bool kern = true) const;

    // FUN_004d5760 with a clip rect whose right edge is `clipRight` (inclusive; the
    // Armory's card and leader names, pins-armory-paint.md §3.1): nothing when
    // clipRight < cellWidth + x - 1; otherwise the first glyph draws, and each next
    // one only while its glyph width + pen - 1 <= clipRight (tested after the
    // previous glyph's advance and 'f' after-kern, before its own before-kern).
    // Kerned, as drawTextPreserve.
    void drawTextPreserveClipped(IndexedFramebuffer& fb, int x, int y,
                                 std::string_view s, int clipRight) const;

    // Copies a raw w x h rect of the source sheet, colour 0 transparent and
    // out-of-sheet pixels skipped. For render_BuildFontFixed strips, whose
    // cells are not laid out as the ASCII block carve() walks. drawTextPreserve
    // blits each glyph cell through this too.
    void drawSheetRect(IndexedFramebuffer& fb, int srcX, int srcY, int w, int h,
                       int dstX, int dstY) const;

private:
    // drawTextPreserve's loop; with a clipRight, drawTextPreserveClipped's stop test.
    void drawPreserve(IndexedFramebuffer& fb, int x, int y, std::string_view s,
                      bool kern, const int* clipRight) const;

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

// Word-wraps `text` into lines no wider than `maxWidth` px under
// font.textWidth (the plain glyph-width sum the shell's modal bodies draw
// with). Splits on spaces; a '\n' forces a hard break. A single word too wide
// to fit still gets its own line (never dropped). Always returns at least one
// line (an empty/whitespace-only string yields one empty line). The ONE wrap
// algorithm for the shell's modal boxes -- NoticeBox, ConfirmModal and
// ResupplyModal all route their body/header/prompt text through this rather
// than each carrying a byte-identical copy (the standing DRY directive; this
// is the fold the third copy triggered).
std::vector<std::string> wrapText(const FontAtlas& font, const std::string& text, int maxWidth);

// One line produced by wrapCentered: its text plus the pixel width to center
// it under (see wrapCentered's own doc for why `width` can differ from
// `font.textWidth(text)`).
struct CenteredLine {
    std::string text;
    int width;
};

enum class WrapMode { Paint, Count };

// Greedy word/hyphen wrap, RE-exact to FUN_004d5cb0's scan loop (the
// nameplate title's word-wrap-and-center-draw routine; re/export/decomp/
// 004d5cb0_FUN_004d5cb0.c) in its param_6==1 (center-align) mode, minus the
// actual drawing -- callers wrap then draw each returned line themselves.
//
// Break points are ONLY space (0x20) and hyphen (0x2d) -- comma and
// apostrophe are NOT breaks (the decomp's `bVar1 == 0x20 || bVar1 == 0x2d`
// check). A run of characters with no breakpoint that alone exceeds
// maxWidth gets a hard cut right after the character that overflowed it (no
// hyphenation, the decomp's `iVar5 < iVar7` branch, checked BEFORE the
// whole-line check so it always wins on a single long word). Otherwise, once
// the accumulated line width exceeds maxWidth, the line breaks at its last
// recorded breakpoint (local_14/local_18 in the decomp): that break
// character (the space or hyphen itself) stays ON the line -- the decomp
// snapshots width/cut *after* consuming it, not before -- and the run of
// spaces starting the next line is hidden. Painters still measure those spaces.
// The scroll counter (004d63b0) discards them before measuring (#200).
//
// `width` is the decomp's own local_18 snapshot, taken at the moment a
// breakpoint is recorded (or at end-of-string/'\n'). In the hard-cut branch
// above, the decomp does NOT refresh local_18 to include the just-cut
// partial word -- it keeps whatever the PRIOR breakpoint set (0 if this is
// the line's first word) -- so `width` there is deliberately NOT
// `font.textWidth(text)`; callers must center on the returned `width`, never
// re-measure the text.
//
// An empty `text` yields zero lines (the decomp's own `if (*param_2 != 0)`
// outer guard), unlike wrapText's always-at-least-one-line contract.
std::vector<CenteredLine> wrapCentered(const FontAtlas& font, const std::string& text, int maxWidth,
                                       WrapMode mode = WrapMode::Paint);

// The two general-purpose text fonts the menu shell uses, from FONTS.LBM
// (g_FontSheetMain). Values + citations in re/notes/fonts.md.
extern const FontAtlas::CarveSpec kMenuFontSpec;   // DAT_005f28d4, body/UI, h8
extern const FontAtlas::CarveSpec kSmallFontSpec;  // DAT_005e0660, list, h9
// The briefing nameplate title's own font (Wave 5 fix, owner bug: the
// nameplate previously drew with kMenuFontSpec, the wrong font -- see
// briefing_screen.cpp's nameplate citation). render_LoadFonts (0049fa20:30):
// `DAT_005e0618 = render_BuildFont(g_FontSheetMain,0,0xac,300,0xb5,10,9,9)`.
// re/notes/fonts.md: row 0xac is a pixel-identical recolor of row 0x7d
// (DAT_005e05c8), distinct from the row-0x23/0xd4 family -- so this is its
// own carve, not a reuse of kSmallFontSpec.
extern const FontAtlas::CarveSpec kNameplateFontSpec;  // DAT_005e0618, nameplate title, h9
// The unit panel's expanded terrain lines (FUN_0049b420): render_LoadFonts
// (0049fa20:29) `DAT_005e05c8 = render_BuildFont(g_FontSheetMain,0,0x7d,300,0x86,
// 10,9,9)`, row 0x7d's own gold ink (body 127, shadow 112). kNameplateFontSpec is
// its recolour twin, so it is not a reuse.
extern const FontAtlas::CarveSpec kTerrainDataFontSpec;  // DAT_005e05c8, h9
// The campaign end's headline and Battles Fought summary (004015f0, 00402010; pins-screens §2.8, §4):
// render_LoadFonts (0049fa20:41) `DAT_005f2904 = render_BuildFont(g_FontSheetAlt,0,0x18e,0xe0,0x1aa,
// 0x10,0xe,0xe)`. Carved from FONT5.LBM (g_FontSheetAlt), not FONTS.LBM.
extern const FontAtlas::CarveSpec kCampaignSummaryFontSpec;  // DAT_005f2904, h14
// The hospital report's text (004d5ee0 from 00401560; pins-interlude §4): render_LoadFonts (bytes
// 49fba6..49fbc5) `DAT_005f4128 = render_BuildFont(g_FontSheetMain,0,0x41,0xe0,0x5d,0x10,0xe,0xe)`, row
// 0x41 of FONTS.LBM.
extern const FontAtlas::CarveSpec kHospitalReportFontSpec;  // DAT_005f4128, h14

// 004306e0 body faces from render_LoadFonts (0049fa20). Reinforcements also use 005f4144.
extern const FontAtlas::CarveSpec kReportRowFontSpec;  // DAT_005f4144, FONTS
extern const FontAtlas::CarveSpec kResultRowFontSpec;  // DAT_005e05fc, FONT5

}  // namespace cwg2
