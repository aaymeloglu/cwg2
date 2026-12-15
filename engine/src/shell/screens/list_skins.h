#pragma once

#include <cstdint>

#include "ui/list_skin.h"

namespace cwg2 {

class FontAtlas;

// Shared 004d89b0 list and scrollbar geometry. The wood panel and the
// parchment wells differ only in their origins and drawing styles.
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
    Rect gutterRect(Rect bounds) const override;
    Rect thumbRect(Rect bounds, int itemCount, int topIndex,
                   int visibleRows) const override;

    void drawWell(IndexedFramebuffer&, Rect) const override {}  // baked art
    const FontAtlas& rowFont() const override { return *font_; }
    uint8_t rowInk(bool) const override { return rowInk_; }
    uint8_t selectedInk() const override { return selInk_; }
    void drawSelectionBar(IndexedFramebuffer&, Rect rowRect) const override;
    // drawScrollThumb stays pure — each screen's thumb look differs.

    static constexpr int kRowHeight = 11;  // DAT_005e0618 height 9 + 2
    static constexpr int kRowsWidth = 184, kRowsHeight = 110;
    static constexpr int kThumbW = 11;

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
    Rect contentRect(Rect bounds) const override;
    void drawScrollThumb(IndexedFramebuffer&, Rect thumbRect) const override;
    static constexpr int kContentTop = 28;
    static constexpr int kContentBot = 14;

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
    Rect contentRect(Rect bounds) const override;
    static constexpr int kContentLeft = 18, kContentTop = 1;

private:
    uint8_t thumbFill_;
};

}  // namespace cwg2
