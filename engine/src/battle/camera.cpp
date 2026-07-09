#include "battle/camera.h"

#include <algorithm>

#include "battle/hex_geometry.h"

namespace cwg2 {

namespace {

// Screen-centring offsets — the original's g_ScrollCenterX (005f4520) /
// g_ScrollCenterY (005e05e0). CAPTURE-PINNED LATER: derived from the oracle's
// 13-*.png captures (a selected unit's known hex vs. its screen position) at
// Task 10/13 — see re/notes/battlefield.md "Open items". Zero until then;
// nothing in this task's tests depends on their value, only on clamping
// monotonicity and per-call step size.
constexpr int kCenterX = 0;
constexpr int kCenterY = 0;

// Fixed game viewport (every Stage 5 screen surface is 640x480).
constexpr int kViewportW = 640;
constexpr int kViewportH = 480;

int ceilDiv(int num, int den) { return (num + den - 1) / den; }

}  // namespace

Camera::Camera(int mapCols, int mapRows) : mapCols_(mapCols), mapRows_(mapRows) {
    maxScrollCol_ = std::max(0, mapCols_ - viewportHalfSpanCols());
    maxScrollRow_ = std::max(0, mapRows_ - viewportHalfSpanRows());
}

void Camera::scrollTo(int col, int row) {
    scrollCol_ = std::clamp(col, 0, maxScrollCol_);
    scrollRow_ = std::clamp(row, 0, maxScrollRow_);
}

int Camera::pixelOffsetX() const { return HexGeometry::kXPitch * scrollCol_ - kCenterX; }

int Camera::pixelOffsetY() const { return HexGeometry::kYHalf * scrollRow_ * 2 - kCenterY; }

int Camera::viewportHalfSpanCols() const { return ceilDiv(kViewportW / 2, HexGeometry::kXPitch); }

int Camera::viewportHalfSpanRows() const { return ceilDiv(kViewportH / 2, HexGeometry::kCellH); }

}  // namespace cwg2
