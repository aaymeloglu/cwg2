// NoticeBox (shell/notice.h): the modal message box shells put up on a risky
// asset load or a Stage-boundary action. Dismiss is a discrete action — a held
// Enter/Space/Escape (auto-repeat) must not dismiss-then-reopen, the failure the
// Task 21 repeat-gate move introduced when main() started forwarding repeats.
#include <catch2/catch_test_macros.hpp>

#include "render/palette.h"
#include "shell/notice.h"
#include "shell/screen.h"  // AppContext
#include "ui/font_atlas.h"
#include "ui/widget.h"
#include "ui/wood_style.h"

using namespace cwg2;

namespace {
// A synthetic FONTS.LBM-shaped sheet, same precedent as
// briefing_screen_test.cpp's fontSheet(): FontAtlas::carve asserts a 640px-
// wide source, solid ink so render() has something to draw.
IndexedImage fontSheet() {
    IndexedImage img;
    img.width = 640;
    img.height = 32;
    img.pixels.assign(size_t(img.width) * img.height, 1);
    for (auto& c : img.palette) c = Color{200, 200, 200};
    return img;
}
}  // namespace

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

// Stage 5 Task 13 fidelity fix: setStyle() opts ONE instance into a
// non-default look (the battle turn modal's real wood-panel dialog --
// wood_style.h's citation) without touching every other NoticeBox call site.
TEST_CASE("setStyle overrides the panel style and the message-body ink for this instance only") {
    AppContext ctx{};
    ctx.menuFont = std::make_unique<FontAtlas>(FontAtlas::carve(fontSheet(), kMenuFontSpec));
    ctx.style.resolve(ctx.palette.master());  // all-zero master -> every Win95Style index is 0

    std::array<Color, 256> pal{};
    pal[9] = {123, 51, 15};   // WoodStyle's frame_ target
    pal[8] = {239, 207, 87};  // WoodStyle's bodyText_ target
    WoodStyle wood;
    wood.resolve(pal);

    // notice.cpp's own layout(): kPanelW=360 fixed; a one-line message (this
    // sheet's solid ink never triggers word-wrap for these short strings)
    // gives panelH = kPad(16) + lineH(font.height()+2=10) + kGap(12) +
    // kBtnH(22) + kPad(16) = 76, centered on the 640x480 framebuffer.
    constexpr Rect kPanel{(IndexedFramebuffer::kWidth - 360) / 2, (IndexedFramebuffer::kHeight - 76) / 2,
                          360, 76};

    IndexedFramebuffer fbWood;
    fbWood.clear(200);  // distinct from both ctx.style's (0) and wood's (9) resolved indices
    NoticeBox styled("Styled notice");
    styled.setStyle(&wood, wood.bodyTextInk());
    styled.render(ctx, fbWood);
    // The styled instance's panel corner is WoodStyle's own frame_ (9), never
    // ctx.style's (Win95Style, resolved to 0 here) -- proves the override
    // reaches drawPanel(), not just textColor().
    CHECK(fbWood.pixel(kPanel.x, kPanel.y) == 9);

    // A second, untouched NoticeBox (no setStyle call) still draws through
    // ctx.style as before -- the override is per-instance, not global.
    IndexedFramebuffer fbUnaffected;
    fbUnaffected.clear(200);
    NoticeBox stillPlain("Still plain");
    stillPlain.render(ctx, fbUnaffected);
    CHECK(fbUnaffected.pixel(kPanel.x, kPanel.y) != 9);
}
