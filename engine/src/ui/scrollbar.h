#pragma once

#include <functional>

#include "ui/widget.h"

namespace cwg2 {

// Scrollbar: 16px arrow buttons at each end, a proportional draggable thumb
// between them. Arrows step +/-1, track clicks page +/-page, dragging the thumb
// maps position to value proportionally. onChange fires on every value change
// from user input only (programmatic setValue is silent, mirroring Win32
// SetScrollPos). The `vertical` ctor flag selects the axis: both orientations
// are implemented (coordOf + the vertical_ branches carry the whole axis
// difference), but only the vertical path is exercised by tests so far.
//
// Embed recipe (Task 13 pattern): a container widget owns a ScrollBar and
// forwards mouse events to it directly (bypassing WidgetGroup), so handleEvent
// gates its own MouseDown on enabled + bounds.contains. The container drives
// the viewport by reading value() in onChange, and pushes the position back
// with setValue() — which is deliberately silent, so there is no feedback echo.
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
    static constexpr int kArrow = 16;       // arrow-button length at each end
    static constexpr int kMinThumb = 12;     // floor on thumb length so a huge
                                             // range still leaves a grabbable tab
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
