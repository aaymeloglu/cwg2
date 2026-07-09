#pragma once

#include "ui/widget.h"

namespace cwg2 {

// Win32 dialog-template units → pixels. Base values per template come from
// re/notes/resources.md (DS_SETFONT face/size → average char extents;
// reference bases for MS Sans Serif 8 are 6/13 — to be validated against the
// shipped screens in the fidelity pass). Dialog units are non-negative.
struct DialogUnits {
    int baseX = 6, baseY = 13;
    int toPixelsX(int du) const;   // MulDiv(du, baseX, 4), round-half-away
    int toPixelsY(int du) const;   // MulDiv(du, baseY, 8)
    Rect toPixels(int x, int y, int w, int h) const;
};

}  // namespace cwg2
