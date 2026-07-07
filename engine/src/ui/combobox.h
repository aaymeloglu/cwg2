#pragma once

#include <functional>
#include <string>
#include <vector>

#include "ui/listbox.h"   // for the shared row pitch (kRowHeight)
#include "ui/widget.h"

namespace cwg2 {

// Drop-down list (select-only; no inline editing). Closed, it is a sunken field
// showing the current item plus a right-hand arrow-button zone; clicking either
// opens a dropdown of up to dropRows rows below the field. Clicking a row
// selects it and closes; Escape or a click outside closes without changing the
// selection, and while open Enter also closes keeping the current selection.
// While closed, Up/Down change the selection directly. (Clamps at the
// ends — no wrap. Whether the original combo wrapped is an original-behavior
// check deferred to the Task 22 fidelity pass.) Long lists are truncated to the
// first dropRows rows (menus use short lists — no dropdown scrollbar, per YAGNI).
//
// Capture reliance (verified against widget.cpp): WidgetGroup releases its
// captured_ widget on EVERY MouseUp, so capture only routes a single
// press-drag; it does NOT keep the dropdown clickable across separate clicks.
// The dropdown lies BELOW the field's rect, so for WidgetGroup::hitTest to route
// a dropdown MouseDown here, this widget's `bounds` is expanded to the union of
// the field and the open dropdown while open (see updateBounds), and restored to
// the field on close.
//
// Close obligation for the owning screen (Task 15/17): while open, this widget
// must get a close-chance on EVERY mouse-down outside its expanded bounds — NOT
// just clicks nothing else handled. A click on a sibling widget outside the
// bounds is consumed by that sibling and never reaches the combo, which would
// otherwise leave the dropdown stuck open beside the just-executed action. So the
// screen must, while open() is true, route/peek every mouse-down to the combo
// (or check open() before its normal dispatch and close first) rather than only
// forwarding unhandled events. (A cleaner fix under consideration for Task 15 is
// a WidgetGroup modal-widget hook that captures all input while a widget is open,
// which would delete this obligation — an integrator should check whether that
// landed before wiring the manual close path.) Direct handleEvent (as the tests
// drive) already closes on an outside click.
//
// Do NOT disable a combo while it is open: hitTest skips disabled widgets, so it
// can never receive its own closing click, yet render keeps drawing the dropdown
// — it would be stuck open. Close it first, then disable.
class ComboBox : public Widget {
public:
    static constexpr int kRowHeight = ListBox::kRowHeight;  // structurally coupled row pitch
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
