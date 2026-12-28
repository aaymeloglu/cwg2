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
//   A separate semantic layer maps the game's cursor ids onto these raw frames:
//   input_LoadCursors registers 45 {id, frame} defs into g_CursorShapeDefs
//   (input_DefineCursorShape 0044f7d0), and input_CursorIdForUiMode (0044e6c0)
//   resolves a screen's id through it (frameForCursorId). setShape() takes the
//   raw frame.
class SpriteCursor {
public:
    // Loads mouse02.lbm from picsDir and cuts the 0x2e frames. Throws
    // std::runtime_error (naming the file) on missing or malformed art.
    static SpriteCursor load(const std::filesystem::path& picsDir);

    // The raw frame the original draws for cursor id `id` (an id a screen stores, such as the
    // result screen's [0x583b40]): the first g_CursorShapeDefs entry with that id, or entry 0's
    // frame when none matches.
    static constexpr int frameForCursorId(int id) {
        // input_FindCursorDefIndex (0044e8b0) returns the first def whose id matches, or def 0 when
        // none does; input_OnMouseMove (0044e4f0, 44e516..44e527) passes that def's frame (+0xc) to
        // input_ShapeCursor.
        for (const CursorShapeDef& d : kCursorShapeDefs)
            if (d.id == id) return d.frame;
        return kCursorShapeDefs[0].frame;
    }

    int frameCount() const { return static_cast<int>(frames_.size()); }
    void setShape(int index);  // clamps to [0, frameCount())
    int shape() const { return shape_; }
    void setVisible(bool visible) { visible_ = visible; }
    bool visible() const { return visible_; }

    // Composites the current shape into fb with index-0 transparency, its
    // top-left at (x,y) — matching input_DrawCursorSprite (0044ef60). Clips at
    // every screen edge.
    void draw(IndexedFramebuffer& fb, int x, int y) const;

private:
    // g_CursorShapeDefs (0x5f450c) as input_LoadCursors registers it, in call order (0044f3f0,
    // input_DefineCursorShape calls at 44f4cf..44f78f): {cursor id, frame}. Every shape is 32x32. Ids
    // 0x11 and 0x12 are registered twice; the lookup takes the first.
    struct CursorShapeDef {
        int id;
        int frame;
    };
    static constexpr CursorShapeDef kCursorShapeDefs[] = {
        {0x00, 0x00}, {0x01, 0x00}, {0x02, 0x01}, {0x03, 0x02}, {0x04, 0x03}, {0x05, 0x04},
        {0x06, 0x05}, {0x07, 0x06}, {0x08, 0x07}, {0x09, 0x08}, {0x0a, 0x09}, {0x0b, 0x0a},
        {0x0c, 0x0b}, {0x0e, 0x0c}, {0x0d, 0x00}, {0x10, 0x00}, {0x0f, 0x00}, {0x11, 0x0e},
        {0x12, 0x0f}, {0x11, 0x10}, {0x12, 0x11}, {0x13, 0x12}, {0x14, 0x13}, {0x15, 0x14},
        {0x16, 0x15}, {0x17, 0x16}, {0x18, 0x17}, {0x19, 0x18}, {0x1a, 0x19}, {0x1b, 0x1a},
        {0x1c, 0x1b}, {0x1d, 0x1c}, {0x1e, 0x1d}, {0x1f, 0x1e}, {0x20, 0x1f}, {0x21, 0x20},
        {0x22, 0x21}, {0x23, 0x22}, {0x24, 0x23}, {0x25, 0x24}, {0x26, 0x25}, {0x27, 0x26},
        {0x28, 0x27}, {0x29, 0x28}, {0x2a, 0x29},
    };

    // Only load() constructs a usable instance; a default-constructed cursor has
    // no frames, which setShape()/draw() would index out of bounds.
    SpriteCursor() = default;

    std::vector<IndexedImage> frames_;  // 32x32 each
    int shape_ = 0;
    bool visible_ = true;
};

}  // namespace cwg2
