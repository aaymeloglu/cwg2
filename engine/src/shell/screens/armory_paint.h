#pragma once

// Stage 42 lane D: the Armory's painting, 004cc100 and its painters (re/export/stage42-evidence/
// pins-armory-paint.md, "AP"). Seam: lane D fills it in.

#include "shell/screens/armory_view.h"

namespace cwg2 {

struct AppContext;
class IndexedFramebuffer;

class ArmoryPainter {
public:
    // The art (AP §1) and the fonts. False when an asset fails to load; paint() then draws nothing.
    bool load(AppContext& ctx);
    // 004cc100, in its order (AP §2).
    void paint(const ArmoryView& view, IndexedFramebuffer& fb) const;
};

}  // namespace cwg2
