#pragma once

#include <functional>
#include <string>
#include <vector>

#include "ui/widget.h"

namespace cwg2 {

// A set of mutually-exclusive radio options owned by ONE widget (so single-
// selection is enforced internally rather than by coordinating N widgets). Each
// option carries a rect and a label; per style.h, drawRadio gets only the small
// glyph box, and this widget lays out the glyph + label inside the option rect
// and hit-tests the WHOLE rect (so a click on the label selects too). Up/Down
// move the selection, clamping at the ends — no wrap. (Real Win32 radio groups
// wrap; matching that is an original-behavior check deferred to the Task 22
// fidelity pass.) Selection acts on MouseDown (Win32 acts on MouseUp; also a
// fidelity-pass check). onChange fires only when the selection actually changes.
// bounds is the union of the option rects, so WidgetGroup::hitTest routes clicks
// anywhere in the group here.
class RadioGroup : public Widget {
public:
    RadioGroup() = default;

    void addOption(Rect r, std::string label);
    int selectedIndex() const { return selected_; }
    void setSelected(int i);            // clamps; silent

    std::function<void(int)> onChange;

    bool focusable() const override { return enabled && visible && !options_.empty(); }
    bool handleEvent(const UiEvent&) override;
    void render(IndexedFramebuffer&, const WidgetStyle&,
                const FontAtlas&) const override;

private:
    struct Option { Rect rect; std::string label; };
    void select(int i, bool notify);

    std::vector<Option> options_;
    int selected_ = -1;
};

}  // namespace cwg2
