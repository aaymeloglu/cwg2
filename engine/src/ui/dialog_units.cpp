#include "ui/dialog_units.h"

namespace cwg2 {

namespace {
// MulDiv(a, b, c) with round-half-away-from-zero, matching the Win32 helper the
// dialog manager uses. Inputs here are non-negative (dialog units and font
// bases), so the (a*b + c/2)/c form rounds correctly without sign handling.
int mulDiv(int a, int b, int c) {
    return (a * b + c / 2) / c;
}
}  // namespace

int DialogUnits::toPixelsX(int du) const { return mulDiv(du, baseX, 4); }

int DialogUnits::toPixelsY(int du) const { return mulDiv(du, baseY, 8); }

Rect DialogUnits::toPixels(int x, int y, int w, int h) const {
    return Rect{toPixelsX(x), toPixelsY(y), toPixelsX(w), toPixelsY(h)};
}

}  // namespace cwg2
