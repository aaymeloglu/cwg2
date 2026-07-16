// ResupplyModal (shell/resupply_modal.h, Stage 6 Task 8.5): the shared
// per-unit-rest/end-turn-bulk radio-choice modal. Discrete-action dismiss
// keys (same convention as notice_test.cpp), OK/Enter confirms with the
// selected tier, Escape cancels without confirming, mouse selection of a
// radio row changes the confirmed tier.
#include <catch2/catch_test_macros.hpp>

#include "render/palette.h"
#include "shell/resupply_modal.h"
#include "shell/screen.h"  // AppContext
#include "ui/font_atlas.h"
#include "ui/widget.h"
#include "ui/wood_style.h"

using namespace cwg2;

namespace {
IndexedImage fontSheet() {
    IndexedImage img;
    img.width = 640;
    img.height = 32;
    img.pixels.assign(size_t(img.width) * img.height, 1);
    for (auto& c : img.palette) c = Color{200, 200, 200};
    return img;
}

// kOver..kNo, matching gameplay.md's own capture: Full costs something,
// Half/Qrtr/No are already free, Over unavailable (not at capacity).
std::array<SupplyTierOption, 5> sampleLadder() {
    return {
        SupplyTierOption{SupplyTier::kOver, 0, 0, false},
        SupplyTierOption{SupplyTier::kFull, 8, 157, true},
        SupplyTierOption{SupplyTier::kHalf, 4, 0, true},
        SupplyTierOption{SupplyTier::kQrtr, 2, 0, true},
        SupplyTierOption{SupplyTier::kNo, 0, 0, true},
    };
}
}  // namespace

TEST_CASE("Escape cancels without confirming; a held Escape (auto-repeat) does not dismiss") {
    AppContext ctx{};
    ResupplyModal held(2105, "Enter amount to resupply:", sampleLadder());
    held.handleEvent(ctx, UiEvent::key(UiKey::Escape, false, /*isRepeat=*/true));
    CHECK_FALSE(held.dismissed());

    ResupplyModal m(2105, "Enter amount to resupply:", sampleLadder());
    m.handleEvent(ctx, UiEvent::key(UiKey::Escape, false, false));
    CHECK(m.dismissed());
    CHECK_FALSE(m.confirmed());
}

TEST_CASE("Enter confirms with the DEFAULT selection (Full, matching gameplay.md's common case)") {
    AppContext ctx{};
    ResupplyModal m(2105, "Enter amount to resupply:", sampleLadder());
    m.handleEvent(ctx, UiEvent::key(UiKey::Enter, false, false));
    CHECK(m.dismissed());
    CHECK(m.confirmed());
    CHECK(m.selectedTier() == SupplyTier::kFull);
}

TEST_CASE("clicking a different radio row changes the tier OK/Enter later confirms") {
    AppContext ctx{};
    ctx.menuFont = std::make_unique<FontAtlas>(FontAtlas::carve(fontSheet(), kMenuFontSpec));
    ctx.style.resolve(ctx.palette.master());

    ResupplyModal m(2105, "Enter amount to resupply:", sampleLadder());
    IndexedFramebuffer fb;
    m.render(ctx, fb);  // lazy layout -- builds the real radio-row rects

    // Row 3 = "Qrtr Supply" (kOver=0,kFull=1,kHalf=2,kQrtr=3,kNo=4 -- the
    // array order every SupplyTierOption list in this codebase uses).
    const Rect row = m.optionRect(3);
    REQUIRE(row.w > 0);
    m.handleEvent(ctx, UiEvent::mouseDown(row.x + 5, row.y + row.h / 2));
    m.handleEvent(ctx, UiEvent::mouseUp(row.x + 5, row.y + row.h / 2));

    m.handleEvent(ctx, UiEvent::key(UiKey::Enter, false, false));
    CHECK(m.dismissed());
    CHECK(m.confirmed());
    CHECK(m.selectedTier() == SupplyTier::kQrtr);
}

TEST_CASE("clicking the OK button confirms with whatever tier is currently selected") {
    AppContext ctx{};
    ctx.menuFont = std::make_unique<FontAtlas>(FontAtlas::carve(fontSheet(), kMenuFontSpec));
    ctx.style.resolve(ctx.palette.master());

    ResupplyModal m(1371, "Enter amount to resupply all units that did not move this turn",
                    sampleLadder());
    IndexedFramebuffer fb;
    m.render(ctx, fb);
    CHECK_FALSE(m.dismissed());

    const Rect ok = m.okButtonRect();
    REQUIRE(ok.w > 0);
    m.handleEvent(ctx, UiEvent::mouseDown(ok.x + ok.w / 2, ok.y + ok.h / 2));
    m.handleEvent(ctx, UiEvent::mouseUp(ok.x + ok.w / 2, ok.y + ok.h / 2));
    CHECK(m.dismissed());
    CHECK(m.confirmed());
    CHECK(m.selectedTier() == SupplyTier::kFull);  // default, unchanged
}

// Stage 5 Task 13-style fidelity note: the resupply modal is a wood-styled
// dialog in the original (gameplay.md's own captures), matching the battle
// turn modal's own setStyle() precedent.
TEST_CASE("setStyle overrides the panel style and body ink for this instance only") {
    AppContext ctx{};
    ctx.menuFont = std::make_unique<FontAtlas>(FontAtlas::carve(fontSheet(), kMenuFontSpec));
    ctx.style.resolve(ctx.palette.master());  // all-zero master -> every Win95Style index is 0

    std::array<Color, 256> pal{};
    pal[9] = {123, 51, 15};  // WoodStyle's frame_ target
    WoodStyle wood;
    wood.resolve(pal);

    ResupplyModal styled(2105, "Enter amount to resupply:", sampleLadder());
    styled.setStyle(&wood, wood.bodyTextInk());
    IndexedFramebuffer fb;
    fb.clear(200);  // distinct from both ctx.style's (0) and wood's (9) resolved indices
    styled.render(ctx, fb);
    const Rect panel = styled.panelRect();
    REQUIRE(panel.w > 0);
    // The panel's own corner is WoodStyle's frame_ (9), never ctx.style's
    // (Win95Style, resolved to 0 here) -- proves the override reaches
    // drawPanel(), matching notice_test.cpp's own precedent for this check.
    CHECK(fb.pixel(panel.x, panel.y) == 9);
}

// Regression guard (playtest bug 7): the radio-row tier labels are BODY text,
// gold in oracle 36-resupply-modal.png -- they must render in the wood skin's
// gold body ink, NOT WoodStyle::textColor()'s dark-brown OK-button ink that a
// plain RadioGroup would pull. With this palette bodyTextInk() (239,207,87)
// resolves to index 9 and textColor(true) (39,23,0) resolves to index 0, so a
// gold label pixel is unambiguous.
TEST_CASE("wood-styled radio row labels render in the gold body ink, not the dark button ink") {
    AppContext ctx{};
    ctx.menuFont = std::make_unique<FontAtlas>(FontAtlas::carve(fontSheet(), kMenuFontSpec));
    ctx.style.resolve(ctx.palette.master());

    std::array<Color, 256> pal{};
    pal[9] = {239, 207, 87};  // WoodStyle's bodyText_ (gold) target
    WoodStyle wood;
    wood.resolve(pal);
    REQUIRE(wood.bodyTextInk() == 9);
    REQUIRE(wood.textColor(true) == 0);  // dark-brown OK-button ink -> black here

    ResupplyModal styled(2105, "Enter amount to resupply:", sampleLadder());
    styled.setStyle(&wood, wood.bodyTextInk());
    IndexedFramebuffer fb;
    fb.clear(200);
    styled.render(ctx, fb);

    // A pixel inside the first tier row's label glyphs (past the 12px radio box
    // + 2px gap) must be the gold body ink, proving the row label bypassed the
    // dark-brown textColor() a bare RadioGroup would have used.
    const Rect row = styled.optionRect(0);
    REQUIRE(row.w > 0);
    const int h = ctx.menuFont->height();
    CHECK(fb.pixel(row.x + 15, row.y + (row.h - h) / 2 + 1) == 9);
}
