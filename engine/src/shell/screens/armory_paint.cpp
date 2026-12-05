#include "shell/screens/armory_paint.h"

// Stage 42 seam: stubs. Lane D ports the painters from pins-armory-paint.md.

namespace cwg2 {

bool ArmoryPainter::load(AppContext&) { return false; }
void ArmoryPainter::paint(const ArmoryView&, IndexedFramebuffer&) const {}

}  // namespace cwg2
