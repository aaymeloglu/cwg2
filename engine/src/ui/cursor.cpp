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
}  // namespace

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
    if (!visible_) return;
    blitImage(fb, frames_[shape_], x, y, /*colorKey0=*/true);
}

}  // namespace cwg2
