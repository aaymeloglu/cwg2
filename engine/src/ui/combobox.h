#pragma once

#include <functional>
#include <string>
#include <vector>

#include "ui/widget.h"

namespace cwg2 {

// Drop-down list (select-only; no inline editing). Closed, it is a sunken field
// showing the current item plus a right-hand arrow-button zone; clicking either
// opens a dropdown of up to dropRows rows below the field. Clicking a row
// selects it and closes; Escape or a click outside closes without changing the
// selection. While closed, Up/Down change the selection directly (Win32 combo
// behavior). Long lists are truncated to the first dropRows rows (menus use
// short lists — no dropdown scrollbar, per YAGNI).
//
// Capture reliance (verified against widget.cpp): WidgetGroup releases its
// captured_ widget on EVERY MouseUp, so capture only routes a single
// press-drag; it does NOT keep the dropdown clickable across separate clicks.
// The dropdown lies BELOW the field's rect, so for WidgetGroup::hitTest to route
// a dropdown MouseDown here, this widget's `bounds` is expanded to the union of
// the field and the open dropdown while open (see updateBounds), and restored to
// the field on close. Consequence for the owning screen (Task 15/17): a click
// truly outside the expanded bounds never reaches this widget, so the shell must
// forward unhandled clicks to close an open combo (or none will). Direct
// handleEvent (as the tests drive) already closes on an outside click.
class ComboBox : public Widget {
public:
    static constexpr int kRowHeight = 13;   // matches ListBox row pitch
    static constexpr int kArrowW = 16;      // right-hand arrow-button zone width

    ComboBox(Rect field, int dropRows);

    void setItems(std::vector<std::string> items);
    const std::vector<std::string>& items() const { return items_; }
    int selected() const { return selected_; }
    void setSelected(int i);                 // clamps; silent
    bool open() const { return open_; }

    std::function<void(int)> onSelect;

    bool focusable() const override { return enabled && visible; }
    bool handleEvent(const UiEvent&) override;
    void render(IndexedFramebuffer&, const WidgetStyle&,
                const FontAtlas&) const override;

private:
    int rowsShown() const;      // min(dropRows_, items_)
    int dropTop() const { return field_.y + field_.h; }
    void updateBounds();        // bounds = field_ (closed) or union (open)
    void select(int i, bool notify);

    Rect field_;
    std::vector<std::string> items_;
    int selected_ = -1;
    int dropRows_ = 4;
    bool open_ = false;
};

}  // namespace cwg2
