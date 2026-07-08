#pragma once

#include <cstdint>

#include "ui/list_skin.h"

namespace cwg2 {

class FontAtlas;

// Skins for the gold "well" lists whose frame + scrollbar gutter are baked into
// the select/load background art. All three share the same well metrics — a 12px
// gold frame, a 20px scrollbar gutter on the right, 13px rows — lifted from the
// former parchment:: list helpers so the migrated ListBox hit-tests and scrolls
// exactly where the hand-rolled model did. drawWell() is a no-op (the frame is
// art); rows render in the caller-supplied font and inks; a selection bar fills
// slightly past the content on both sides (as the hand-rolled draw did). Only the
// thumb look differs between screens, so it is the one virtual left to subclasses.
class WellListSkin : public ListSkin {
public:
    // rowInk/selInk are the row text colours (normal / selected); selBar is the
    // selection-bar fill. font is borrowed (must outlive the skin) and may be
    // null: geometry and hit-testing never touch it, so a headless screen with
    // no fonts loaded still builds a skin for its well metrics; rowFont() is only
    // read during render, which the screen guards on the font being present.
    WellListSkin(const FontAtlas* font, uint8_t rowInk, uint8_t selInk,
                 uint8_t selBar)
        : font_(font), rowInk_(rowInk), selInk_(selInk), selBar_(selBar) {}

    int rowHeight() const override { return kRowHeight; }
    Rect contentRect(Rect bounds) const override;
    Rect gutterRect(Rect bounds) const override;
    Rect thumbRect(Rect bounds, int itemCount, int topIndex,
                   int visibleRows) const override;

    void drawWell(IndexedFramebuffer&, Rect) const override {}  // baked art
    const FontAtlas& rowFont() const override { return *font_; }
    uint8_t rowInk(bool) const override { return rowInk_; }
    uint8_t selectedInk() const override { return selInk_; }
    void drawSelectionBar(IndexedFramebuffer&, Rect rowRect) const override;
    // drawScrollThumb stays pure — each screen's thumb look differs.

    // Shared well metrics (framebuffer px). kThumbW widened from the old faint
    // 8px bar to a substantial gold tab (Task 22 FIX: scrollbar-thumb).
    static constexpr int kFrameInset = 12;
    static constexpr int kGutter = 20;
    static constexpr int kRowHeight = 13;
    static constexpr int kThumbW = 12;
    static constexpr int kThumbInset = 4;   // x offset into the gutter
    static constexpr int kThumbMinH = 10;   // shortest thumb; bumped 8->10 alongside
                                            // the kThumbW widening for a chunkier tab

protected:
    const FontAtlas* font_;
    uint8_t rowInk_, selInk_, selBar_;
};

// Battle/campaign parchment wells: a raised gold thumb (face fill under a 1px
// top/left highlight and bottom/right shadow) so it reads as a raised bar, not a
// flat block, matching 04/05 (Task 22 FIX: scrollbar-thumb).
class ParchmentListSkin : public WellListSkin {
public:
    ParchmentListSkin(const FontAtlas* font, uint8_t rowInk, uint8_t selInk,
                      uint8_t selBar, uint8_t thumbFace, uint8_t thumbLite,
                      uint8_t thumbDark)
        : WellListSkin(font, rowInk, selInk, selBar),
          thumbFace_(thumbFace), thumbLite_(thumbLite), thumbDark_(thumbDark) {}
    void drawScrollThumb(IndexedFramebuffer&, Rect thumbRect) const override;

private:
    uint8_t thumbFace_, thumbLite_, thumbDark_;
};

// Load/save wood well: a flat gold-dark tab (the wood screen draws the whole
// scrollbar procedurally in TITLE's palette; it keeps the simpler flat bar the
// hand-rolled version drew, just wider).
class WoodListSkin : public WellListSkin {
public:
    WoodListSkin(const FontAtlas* font, uint8_t rowInk, uint8_t selInk,
                 uint8_t selBar, uint8_t thumbFill)
        : WellListSkin(font, rowInk, selInk, selBar), thumbFill_(thumbFill) {}
    void drawScrollThumb(IndexedFramebuffer&, Rect thumbRect) const override;

private:
    uint8_t thumbFill_;
};

}  // namespace cwg2
