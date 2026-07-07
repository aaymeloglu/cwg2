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
// Closing while open (resolved in Task 15 via the WidgetGroup modal hook): the
// combo reports isModal()==true while open(), so once it opens WidgetGroup
// routes EVERY event to it first until it closes — an outside mouse-down reaches
// the combo, closes it, and is swallowed (never activates the sibling beneath).
// This means an owning screen that dispatches through a WidgetGroup needs no
// special handling; the old per-screen "close on every outside mouse-down"
// obligation is gone. Direct handleEvent (as the tests drive) still closes on an
// outside click on its own. NOTE: the bounds expansion below (updateBounds) is
// now redundant for group dispatch — the modal hook routes dropdown clicks here
// regardless of bounds — but it is retained so the widget behaves correctly for
// callers that hit-test against bounds directly.
//
// Do NOT disable a combo while it is open. A mouse-down still closes it (the
// modal hook routes outside clicks here, bypassing hitTest's disabled skip), but
// its KeyDown handler bails early on !enabled, so Escape/Enter become no-ops.
// Since it stays modal (isModal() == open_, ignoring enabled), the WidgetGroup
// routes every key to it and it swallows them all — the group is keyboard-frozen
// until a mouse click closes it. Close it first, then disable.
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
    bool isModal() const override { return open_; }   // WidgetGroup modal hook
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
