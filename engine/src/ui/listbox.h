#pragma once

#include <functional>
#include <string>
#include <vector>

#include "ui/list_skin.h"
#include "ui/scrollbar.h"
#include "ui/widget.h"

namespace cwg2 {

// Single-select vertical list. Rows of text in a sunken well; the selected row
// draws a selection bar with inverted ink. An embedded ScrollBar appears in the
// well's right gutter when the items overflow the visible rows.
//
// Coordinate model: the well's 2px border means content starts at bounds.y + 2,
// and each row is kRowHeight tall, so the row under a click at py is
// (py - (bounds.y + 2)) / kRowHeight + topIndex().
//
// Scrollbar embed (per scrollbar.h's recipe): mouse events landing in the bar's
// rect are forwarded to scrollbar_ directly; top_ is then read back from
// scrollbar_.value() (no onChange callback — one capturing `this` would dangle
// on a move/copy). A selection that scrolls the view pushes top_ back with the
// silent setValue so there is no feedback echo. onSelect fires only on
// user-driven selection changes (click / arrow keys); setSelected is silent.
//
// Focus visuals (all Task 13 composite widgets): focus rings are deliberately
// absent on ListBox/ComboBox/RadioGroup/Checkbox pending the Task 22 fidelity
// pass — only the Button face and the EditBox caret react to `focused`.
class ListBox : public Widget {
public:
    static constexpr int kRowHeight = 13;  // menu-font height 8 + padding; revisit at integration
    static constexpr int kScrollW = 16;    // embedded scrollbar gutter width
    static constexpr int kWheelRows = 3;   // rows scrolled per wheel notch (Win95 default)

    explicit ListBox(Rect r);

    void setItems(std::vector<std::string> items);  // resets selection + top
    const std::vector<std::string>& items() const { return items_; }

    int selected() const { return selected_; }  // -1 = none
    void setSelected(int i);                     // clamps; scrolls into view; silent
    void clearSelection();                       // back to none; silent; keeps top_
    int topIndex() const { return top_; }
    // Captured lists move the view separately, one row per timer tick.
    void scrollBy(int rows);
    bool selectPointerRow(int row);

    // Install a skin (borrowed; must outlive the ListBox). A skinned ListBox
    // draws its chrome, font, geometry, and thumb through the skin instead of
    // the Win95 sunken field, and scrolls its gutter by proportional jump rather
    // than the embedded arrow ScrollBar. Passing nullptr restores the default.
    void setSkin(const ListSkin* skin);

    std::function<void(int)> onSelect;
    std::function<void(int)> onActivate;  // double-click / Enter

    bool focusable() const override { return enabled && visible; }
    bool handleEvent(const UiEvent&) override;
    void render(IndexedFramebuffer&, const WidgetStyle&,
                const FontAtlas&) const override;

private:
    // Geometry, resolved through the skin when one is set and from the built-in
    // Win95 constants otherwise (so the default path is byte-for-byte unchanged).
    int rowH() const;
    Rect contentRect() const;      // where rows draw (inside frame, left of gutter)
    int visibleRows() const;
    bool scrollbarShown() const;
    void syncScrollbar();          // range + value from items_/visibleRows/top_
    void scrollIntoView();         // pull top_ so selected_ is visible
    void moveSelection(int to, bool notify);  // clamp, scroll, optional onSelect

    const ListSkin* skin_ = nullptr;
    std::vector<std::string> items_;
    int selected_ = -1;
    int top_ = 0;
    ScrollBar scrollbar_;
    bool scrollDragging_ = false;  // a press landed in the bar; route move/up there
};

}  // namespace cwg2
