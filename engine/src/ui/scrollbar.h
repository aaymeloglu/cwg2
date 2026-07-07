#pragma once

#include <functional>

#include "ui/widget.h"

namespace cwg2 {

// Vertical scrollbar: 16px arrow buttons at each end, a proportional draggable
// thumb between them. Arrows step +/-1, track clicks page +/-page, dragging the
// thumb maps position to value proportionally. onChange fires on every value
// change from user input only (programmatic setValue is silent, mirroring
// Win32 SetScrollPos). Horizontal is not needed yet; if it ever is, the axis
// math here is the only thing to generalize (kept vertical-only for now).
class ScrollBar : public Widget {
public:
    ScrollBar(Rect r, bool vertical);

    // Clamps the current value into [min, max]; page sizes the thumb and the
    // track-click step. Requires max >= min and page >= 1.
    void setRange(int min, int max, int page);
    void setValue(int v);  // programmatic; clamps; does NOT fire onChange
    int value() const { return value_; }

    bool handleEvent(const UiEvent&) override;
    void render(IndexedFramebuffer&, const WidgetStyle&,
                const FontAtlas&) const override;

    std::function<void(int)> onChange;

private:
    static constexpr int kArrow = 16;
    int trackStart() const;     // first pixel of the track (past the near arrow)
    int trackLen() const;       // track length between the two arrows
    int thumbLen() const;       // proportional thumb length, >= 12
    int thumbStart() const;     // track-space position of the thumb's near edge
    int coordOf(const UiEvent&) const;  // event position along the scroll axis
    void applyDelta(int d);     // user-driven change; fires onChange on change
    void setValueInternal(int v, bool fireChange);

    bool vertical_;
    int min_ = 0, max_ = 0, page_ = 1, value_ = 0;
    bool dragging_ = false;
    int dragOffset_ = 0;        // grab point inside the thumb, in track space
};

}  // namespace cwg2
