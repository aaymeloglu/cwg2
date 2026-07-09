// NoticeBox (shell/notice.h): the modal message box shells put up on a risky
// asset load or a Stage-boundary action. Dismiss is a discrete action — a held
// Enter/Space/Escape (auto-repeat) must not dismiss-then-reopen, the failure the
// Task 21 repeat-gate move introduced when main() started forwarding repeats.
#include <catch2/catch_test_macros.hpp>

#include "shell/notice.h"
#include "shell/screen.h"  // AppContext
#include "ui/widget.h"

using namespace cwg2;

TEST_CASE("a genuine dismiss key closes the notice; its auto-repeat does not") {
    AppContext ctx{};  // dismiss keys never touch the font (notice.cpp)

    // Auto-repeat alone never dismisses (the key that opened the box could
    // otherwise repeat straight through it).
    NoticeBox held("held Enter");
    held.handleEvent(ctx, UiEvent::key(UiKey::Enter, /*shift=*/false, /*isRepeat=*/true));
    CHECK_FALSE(held.dismissed());

    // The genuine press dismisses.
    NoticeBox real("real Enter");
    real.handleEvent(ctx, UiEvent::key(UiKey::Enter, /*shift=*/false, /*isRepeat=*/false));
    CHECK(real.dismissed());
}

TEST_CASE("every dismiss key ignores auto-repeat but acts on a real press") {
    AppContext ctx{};
    for (UiKey k : {UiKey::Escape, UiKey::Enter, UiKey::Space}) {
        NoticeBox n("x");
        n.handleEvent(ctx, UiEvent::key(k, false, /*isRepeat=*/true));
        CHECK_FALSE(n.dismissed());
        n.handleEvent(ctx, UiEvent::key(k, false, /*isRepeat=*/false));
        CHECK(n.dismissed());
    }
}
