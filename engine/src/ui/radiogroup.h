#pragma once

#include <cstdint>
#include <functional>
#include <optional>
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
    int optionCount() const { return static_cast<int>(options_.size()); }
    // The label text of option i (empty Rect/string if out of range) -- lets
    // a caller (e.g. options_screen_test.cpp) assert every option actually
    // carries real text, since a caller passing "" for every addOption
    // compiles fine but silently renders bare boxes (GH #24).
    const std::string& label(int i) const {
        static const std::string kEmpty;
        return (i >= 0 && i < static_cast<int>(options_.size())) ? options_[static_cast<size_t>(i)].label : kEmpty;
    }

    // Overrides the label ink, bypassing style.textColor(). Same two-ink
    // problem NoticeBox/ResupplyModal already document: a wood-styled dialog's
    // body/option text is gold, but WidgetStyle's single textColor() is the
    // dark-brown BUTTON-label ink — so a radio group living on wood needs the
    // caller's gold body ink, not the style's. Unset -> style.textColor() as
    // before (every Win95 caller keeps its default gray).
    void setLabelInk(uint8_t ink) { labelInk_ = ink; }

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
    std::optional<uint8_t> labelInk_;  // setLabelInk() override; unset -> style.textColor()
};

}  // namespace cwg2
