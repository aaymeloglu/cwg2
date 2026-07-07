#pragma once

#include <filesystem>
#include <vector>

#include "assets/indexed_image.h"
#include "platform/framebuffer.h"

namespace cwg2 {

// The game-drawn mouse cursor: the original hides the Win32 arrow inside the
// map window and blits its own 32x32 sprite each frame at the pointer position.
//
// RE ground truth (CSPMOUS1.C / GRAPHICS.C; av.md "Sprite cursor"):
//   input_LoadCursors (0044f3f0) decodes mouse02.lbm into a 640x480 buffer
//   (FUN_004b3400) and calls the cell-sheet builder FUN_004b4460(0x2e, buf,
//   0x68, 0x20, 0x20, 1, ...): 0x2e (46) frames of 0x20x0x20 (32x32), transparency
//   flag 1. The builder packs cells left-to-right across the 640-wide image and
//   wraps to a new 32px-tall band when the next cell would overflow (640/32 = 20
//   cells per row), starting at row 0x68 (104). So frame f lives at
//   (32*(f%20), 104 + 32*(f/20)) in mouse02.lbm — 3 bands (rows 104/136/168),
//   the last holding frames 40..45.
//
//   Note: input_LoadCursors ALSO loads mouse01.lbm, but into a separate shared
//   640x480 scratch buffer (DAT_005f3dc4) reused by the overview / battle-result
//   screens — NOT part of the cursor sheet. All cursor frames come from mouse02.
//
//   Transparency: sprite_PutSprite (004b4530) with the sheet's transparency flag
//   set skips source index 0 (`if (*src != 0)`), i.e. palette index 0 is the
//   color key. Matches blitImage(..., colorKey0=true).
//
//   Hotspot: input_DrawCursorSprite (0044ef60) blits the sprite with its
//   top-left AT the mouse position (sprite_PutSprite x=g_MouseXFrame,
//   y=g_MouseYFrame); the per-shape fields it reads (record+8/+0xc) are the
//   cell width/height used for edge clipping, not a hotspot offset. No hotspot
//   table exists in the decomp, so every frame anchors at (0,0) — draw() takes
//   the frame's top-left. (If a fidelity pass ever recovers per-shape hotspots,
//   re-adding a parallel offset table and subtracting it in draw() is trivial.)
//
//   A separate semantic layer (input_DefineCursorShape 0044f7d0 into
//   g_CursorShapeDefs, and input_ShapeCursor 0044f350) maps UI-mode "shape ids"
//   onto these raw frame indices. That id->frame indirection is a caller concern
//   (the app loop / Task 15); this class exposes the 0x2e raw frames directly.
class SpriteCursor {
public:
    // Loads mouse02.lbm from picsDir and cuts the 0x2e frames. Throws
    // std::runtime_error (naming the file) on missing or malformed art.
    static SpriteCursor load(const std::filesystem::path& picsDir);

    int frameCount() const { return static_cast<int>(frames_.size()); }
    void setShape(int index);  // clamps to [0, frameCount())
    int shape() const { return shape_; }

    // Composites the current shape into fb with index-0 transparency, its
    // top-left at (x,y) — matching input_DrawCursorSprite (0044ef60). Clips at
    // every screen edge.
    void draw(IndexedFramebuffer& fb, int x, int y) const;

private:
    // Only load() constructs a usable instance; a default-constructed cursor has
    // no frames, which setShape()/draw() would index out of bounds.
    SpriteCursor() = default;

    std::vector<IndexedImage> frames_;  // 32x32 each
    int shape_ = 0;
};

}  // namespace cwg2
