#include "ui/cursor.h"

#include <algorithm>
#include <stdexcept>
#include <string>

#include "assets/lbm.h"
#include "render/blit.h"

namespace cwg2 {

namespace {

// FUN_004b4460(0x2e, mouse02, 0x68, 0x20, 0x20, 1) layout, per cursor.h.
constexpr int kFrameCount = 0x2e;  // 46
constexpr int kCell = 0x20;        // 32x32
constexpr int kFirstRow = 0x68;    // sheet band starts at y=104 in mouse02.lbm

// g_CursorShapeDefs (0x5f450c) as input_LoadCursors registers it, in call order (0044f3f0,
// input_DefineCursorShape calls at 44f4cf..44f78f): {cursor id, frame}. Every shape is 32x32. Ids
// 0x11 and 0x12 are registered twice; the lookup takes the first.
struct CursorShapeDef {
    int id;
    int frame;
};
constexpr CursorShapeDef kCursorShapeDefs[] = {
    {0x00, 0x00}, {0x01, 0x00}, {0x02, 0x01}, {0x03, 0x02}, {0x04, 0x03}, {0x05, 0x04},
    {0x06, 0x05}, {0x07, 0x06}, {0x08, 0x07}, {0x09, 0x08}, {0x0a, 0x09}, {0x0b, 0x0a},
    {0x0c, 0x0b}, {0x0e, 0x0c}, {0x0d, 0x00}, {0x10, 0x00}, {0x0f, 0x00}, {0x11, 0x0e},
    {0x12, 0x0f}, {0x11, 0x10}, {0x12, 0x11}, {0x13, 0x12}, {0x14, 0x13}, {0x15, 0x14},
    {0x16, 0x15}, {0x17, 0x16}, {0x18, 0x17}, {0x19, 0x18}, {0x1a, 0x19}, {0x1b, 0x1a},
    {0x1c, 0x1b}, {0x1d, 0x1c}, {0x1e, 0x1d}, {0x1f, 0x1e}, {0x20, 0x1f}, {0x21, 0x20},
    {0x22, 0x21}, {0x23, 0x22}, {0x24, 0x23}, {0x25, 0x24}, {0x26, 0x25}, {0x27, 0x26},
    {0x28, 0x27}, {0x29, 0x28}, {0x2a, 0x29},
};

}  // namespace

int SpriteCursor::frameForCursorId(int id) {
    // input_FindCursorDefIndex (0044e8b0) returns the first def whose id matches, or def 0 when
    // none does; input_OnMouseMove (0044e4f0, 44e516..44e527) passes that def's frame (+0xc) to
    // input_ShapeCursor.
    for (const CursorShapeDef& d : kCursorShapeDefs)
        if (d.id == id) return d.frame;
    return kCursorShapeDefs[0].frame;
}

SpriteCursor SpriteCursor::load(const std::filesystem::path& picsDir) {
    const std::filesystem::path path = picsDir / "MOUSE02.LBM";
    LbmImage sheet = loadLbm(path);

    // The builder packs cells across the image width and wraps to the next band
    // (mouse02.lbm is asserted 640 wide, giving 640/32 = 20 cells per band).
    const int cols = sheet.width / kCell;
    const int neededH = kFirstRow + kCell * ((kFrameCount + std::max(cols, 1) - 1) /
                                             std::max(cols, 1));
    if (cols < 1 || sheet.height < neededH) {
        throw std::runtime_error(path.string() + ": cursor sheet too small (" +
                                 std::to_string(sheet.width) + "x" +
                                 std::to_string(sheet.height) + "), need at least " +
                                 std::to_string(kCell) + " wide and " +
                                 std::to_string(neededH) + " tall");
    }

    SpriteCursor cur;
    cur.frames_.reserve(kFrameCount);
    for (int f = 0; f < kFrameCount; ++f) {
        const int sx = kCell * (f % cols);
        const int sy = kFirstRow + kCell * (f / cols);

        IndexedImage frame;
        frame.width = kCell;
        frame.height = kCell;
        frame.pixels.resize(static_cast<size_t>(kCell) * kCell);
        frame.palette = sheet.palette;
        for (int row = 0; row < kCell; ++row) {
            const uint8_t* src = sheet.pixels.data() + (sy + row) * sheet.width + sx;
            std::copy(src, src + kCell, frame.pixels.begin() + static_cast<size_t>(row) * kCell);
        }
        cur.frames_.push_back(std::move(frame));
    }
    return cur;
}

void SpriteCursor::setShape(int index) {
    shape_ = std::clamp(index, 0, frameCount() - 1);
}

void SpriteCursor::draw(IndexedFramebuffer& fb, int x, int y) const {
    blitImage(fb, frames_[shape_], x, y, /*colorKey0=*/true);
}

}  // namespace cwg2
