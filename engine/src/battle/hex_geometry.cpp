#include "battle/hex_geometry.h"

#include <array>

#include "battle/camera.h"

namespace cwg2 {

namespace {

// 00474b60 compares against the stored +6c/+70 coordinates. Undo
// 00443660's final blit offsets before testing the half-size body.
bool withinSlackRect(const Camera& cam, const ScreenXY& s, int px, int py) {
    const int near = cam.halfZoom() ? 8 : 15;
    const int far = cam.halfZoom() ? 5 : 10;
    return px > s.x - near && px < s.x + cam.cellW() + far &&
           py > s.y - near && py < s.y + cam.cellH() + far;
}

struct Candidate {
    HexRef ref;
    ScreenXY s;
};

}  // namespace

ScreenXY hexToScreen(const Camera& cam, int col, int row) {
    if (cam.halfZoom()) {
        const int x = cam.pitchX() * col - 6;
        const int y = cam.cellH() * row + ((col & 1) ? -13 : 2);
        return {x - cam.pixelOffsetX() - 3, y - cam.pixelOffsetY() - 5 + cam.contentTopY()};
    }
    // + contentTopY(): the menu-bar content shift (DAT_005f4de8) added to the
    // map's screen origin -- 0 unless the battle menu bar is visible.
    return {HexGeometry::absX(col) - cam.pixelOffsetX() + HexGeometry::kOriginBias,
            HexGeometry::absY(col, row) - cam.pixelOffsetY() + HexGeometry::kOriginBias +
                cam.contentTopY()};
}

std::optional<HexRef> pixelToHex(const Camera& cam, int px, int py) {
    // pad=1: the 70x60 cell body overhangs its 53/30 pitch, so a pixel just
    // past the last fully-visible column/row can still land in a
    // neighbour's body (before even considering the slack below).
    // visibleHexRange is pixel-derived (Camera::visibleHexRange, camera.cpp)
    // rather than a half-span guess, so this scan can't leave a blind strip
    // at the viewport's far edges. Already clamped to [0,mapCols-1] x
    // [0,mapRows-1], matching the shard's own `-1 < col`/`-1 < row` guards.
    VisibleHexRange range = cam.visibleHexRange(1);
    if (cam.halfZoom()) {
        range.colLo = cam.scrollCol();
        range.rowLo = cam.scrollRow();
        px -= 3;
        py -= 5;
    }

    std::array<Candidate, 3> hits{};
    int count = 0;

    // Primary scan: ROW-major, then COL-major (input_PixelToHex's own nested
    // loop order — see hex_geometry.h).
    for (int row = range.rowLo; row <= range.rowHi && count < 3; ++row) {
        for (int col = range.colLo; col <= range.colHi && count < 3; ++col) {
            const ScreenXY s = hexToScreen(cam, col, row);
            if (withinSlackRect(cam, s, px, py)) hits[size_t(count++)] = {{col, row}, s};
        }
    }

    // Edge fallback (input_PixelToHex's own second half), only when the
    // primary scan came up short: virtual col=-1 (west) THEN row=-1 (north)
    // strips, in that order — 004748d0:52-85's own two-table loop processes
    // &DAT_00625b24 (which assigns col=-1, i.e. WEST) before the second
    // table (which assigns row=-1, i.e. NORTH); an earlier version of this
    // port had the order backwards. See hex_geometry.h for why these close
    // the top-left notch, and for the note that this ORDER is currently
    // behaviorally inert under this port's own pinned slack/stagger
    // constants (ported for source fidelity regardless).
    if (count < 3) {
        for (int row = range.rowLo; row <= range.rowHi && count < 3; ++row) {
            const ScreenXY s = hexToScreen(cam, -1, row);
            if (withinSlackRect(cam, s, px, py)) hits[size_t(count++)] = {{-1, row}, s};
        }
    }
    if (count < 3) {
        for (int col = range.colLo; col <= range.colHi && count < 3; ++col) {
            const ScreenXY s = hexToScreen(cam, col, -1);
            if (withinSlackRect(cam, s, px, py)) hits[size_t(count++)] = {{col, -1}, s};
        }
    }

    if (count == 0) return std::nullopt;

    // Multi-candidate resolution: nearest cell-CENTER wins, ties favor the
    // LAST candidate in scan order — input_HitTestUnitsAtPixel's (00417a50)
    // own `<=` walk over input_PixelToHex's return (see hex_geometry.h).
    int best = 0;
    long long bestDist = -1;
    for (int i = 0; i < count; ++i) {
        const int cx = hits[size_t(i)].s.x + cam.cellW() / 2;
        const int cy = hits[size_t(i)].s.y + cam.cellH() / 2 - (cam.halfZoom() ? 4 : 0);
        const long long dx = px - cx, dy = py - cy;
        const long long dist = dx * dx + dy * dy;
        if (bestDist < 0 || dist <= bestDist) {
            best = i;
            bestDist = dist;
        }
    }
    return hits[size_t(best)].ref;
}

}  // namespace cwg2
