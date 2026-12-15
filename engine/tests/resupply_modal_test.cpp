// ResupplyModal (shell/resupply_modal.h, Stage 6 Task 8.5): the shared
// per-unit-rest/end-turn-bulk radio-choice modal. Discrete-action dismiss
// keys (same convention as notice_test.cpp), OK/Enter confirms with the
// selected tier once the OK's press flash ends (#280), Escape cancels only bulk resupply, mouse selection of a
// radio row changes the confirmed tier.
#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <vector>

#include "render/palette.h"
#include "shell/resupply_modal.h"
#include "shell/notice.h"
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

TEST_CASE("Bulk resupply: Escape cancels without confirming; a held Escape (auto-repeat) does not dismiss") {
    AppContext ctx{};
    ResupplyModal held(2105, "Enter amount to resupply:", sampleLadder());
    held.handleEvent(ctx, UiEvent::key(UiKey::Escape, false, /*isRepeat=*/true));
    CHECK_FALSE(held.dismissed());

    ResupplyModal m(2105, "Enter amount to resupply:", sampleLadder());
    m.handleEvent(ctx, UiEvent::key(UiKey::Escape, false, false));
    CHECK(m.dismissed());
    CHECK_FALSE(m.confirmed());
}

TEST_CASE("#303 Unit ladder permits lower rows but blocks higher ones by mouse or key", "[ladder303]") {
    AppContext ctx{};
    auto rows = sampleLadder();
    rows[2].cost = 80;
    rows[3].cost = 40;
    CHECK(unitResupplyDefault(rows, 39) == SupplyTier::kNo);
    CHECK(unitResupplyDefault(rows, 40) == SupplyTier::kQrtr);
    CHECK(unitResupplyDefault(rows, 80) == SupplyTier::kHalf);
    CHECK(unitResupplyDefault(rows, 157) == SupplyTier::kFull);
    ResupplyModal m(80, "Enter amount to resupply:", rows, unitResupplyDefault(rows, 80));
    m.handleEvent(ctx, UiEvent::key(UiKey::Up));
    CHECK(m.selectedTier() == SupplyTier::kHalf);
    m.handleEvent(ctx, UiEvent::key(UiKey::Tab));
    CHECK(m.selectedTier() == SupplyTier::kQrtr);
    m.handleEvent(ctx, UiEvent::key(UiKey::Down));
    CHECK(m.selectedTier() == SupplyTier::kNo);
    m.handleEvent(ctx, UiEvent::key(UiKey::Tab, true));
    CHECK(m.selectedTier() == SupplyTier::kQrtr);

    ctx.menuFont = std::make_unique<FontAtlas>(FontAtlas::carve(fontSheet(), kMenuFontSpec));
    ctx.style.resolve(ctx.palette.master());
    IndexedFramebuffer fb;
    m.render(ctx, fb);
    for (int row : {0, 1, 2, 4}) {
        const Rect r = m.optionRect(row);
        m.handleEvent(ctx, UiEvent::mouseDown(r.x + 5, r.y + 5));
        m.handleEvent(ctx, UiEvent::mouseUp(r.x + 5, r.y + 5));
        CHECK(m.selectedTier() == (row < 2 ? SupplyTier::kQrtr : SupplyTier(row)));
    }
}

TEST_CASE("#303 Over is selected at capacity and a zero-cost ladder never opens", "[ladder303]") {
    auto rows = sampleLadder();
    rows[1].cost = 0;
    rows[0] = {SupplyTier::kOver, 10, 20, true};
    CHECK(unitResupplyDefault(rows, 20) == SupplyTier::kOver);
    CHECK(unitResupplyDefault(rows, 19) == SupplyTier::kNo);
    rows[0].cost = 0;
    CHECK(unitResupplyDefault(rows, 20) == SupplyTier::kNo);
}

TEST_CASE("Enter confirms with the DEFAULT selection (Full, matching gameplay.md's common case)") {
    AppContext ctx{};
    ResupplyModal m(2105, "Enter amount to resupply:", sampleLadder());
    m.handleEvent(ctx, UiEvent::key(UiKey::Enter, false, false));
    REQUIRE(m.advanceOkPress(ctx, 0.12));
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
    REQUIRE(m.advanceOkPress(ctx, 0.12));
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
    REQUIRE(m.advanceOkPress(ctx, 0.12));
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

// #280: 004bc930 / 004bde40 run audio_PlayButtonFeedback (00485090) for OK 0x367 before confirming:
// Butpress, the pressed OK for 60 ms, the normal OK for 60 ms, then the confirm, with input held meanwhile.
TEST_CASE("#280 [RE 004bc930 OK 0x367, 00485090]: OK, Enter and Space sound, show the pressed OK for 60 ms, "
          "then the normal OK, and confirm after 120 ms; input in between is held",
          "[stage56]") {
    AppContext ctx{};
    ctx.menuFont = std::make_unique<FontAtlas>(FontAtlas::carve(fontSheet(), kMenuFontSpec));
    std::array<Color, 256> pal{};
    for (int i = 0; i < 256; ++i) pal[size_t(i)] = Color{uint8_t(i), uint8_t(255 - i), uint8_t(i / 2)};
    WoodStyle wood;
    wood.resolve(pal);

    const auto okPixels = [](const IndexedFramebuffer& fb, Rect r) {
        std::vector<uint8_t> px;
        for (int y = r.y; y < r.y + r.h; ++y)
            for (int x = r.x; x < r.x + r.w; ++x) px.push_back(fb.pixel(x, y));
        return px;
    };
    const auto press = [](ResupplyModal& m, AppContext& c, int route) {
        const Rect ok = m.okButtonRect();
        if (route == 0) {
            m.handleEvent(c, UiEvent::mouseDown(ok.x + ok.w / 2, ok.y + ok.h / 2));
            CHECK(m.okPressActive());  // WM_LBUTTONDOWN, before release
        } else {
            m.handleEvent(c, UiEvent::key(route == 1 ? UiKey::Enter : UiKey::Space, false, false));
        }
    };

    for (int route = 0; route < 3; ++route) {
        CAPTURE(route);  // 0 the OK click, 1 Enter, 2 Space
        ResupplyModal m(2105, "Enter amount to resupply:", sampleLadder());
        m.setStyle(&wood, wood.bodyTextInk());
        int sounds = 0;
        m.setPressSound([&] { ++sounds; });
        IndexedFramebuffer fb;
        m.render(ctx, fb);
        const Rect ok = m.okButtonRect();
        const std::vector<uint8_t> resting = okPixels(fb, ok);

        press(m, ctx, route);
        CHECK(sounds == 1);  // 00485090's audio_PlaySfx(3,1) comes first
        CHECK(m.okPressActive());
        CHECK(m.okPressedShowing());
        CHECK_FALSE(m.dismissed());
        m.render(ctx, fb);
        CHECK(okPixels(fb, ok) != resting);  // the pressed OK

        // Escape and a radio click arrive during the flash: held, not acted on.
        m.handleEvent(ctx, UiEvent::key(UiKey::Escape, false, false));
        const Rect row = m.optionRect(4);
        m.handleEvent(ctx, UiEvent::mouseDown(row.x + 5, row.y + row.h / 2));
        CHECK_FALSE(m.dismissed());
        CHECK(m.selectedTier() == SupplyTier::kFull);

        CHECK_FALSE(m.advanceOkPress(ctx, 0.07));
        CHECK_FALSE(m.okPressedShowing());
        m.render(ctx, fb);
        CHECK(okPixels(fb, ok) == resting);  // the normal OK's 60 ms
        CHECK_FALSE(m.dismissed());

        const std::optional<std::vector<UiEvent>> held = m.advanceOkPress(ctx, 0.05);
        REQUIRE(held);
        CHECK(held->size() == 2);
        CHECK(m.dismissed());
        CHECK(m.confirmed());  // the held Escape did not cancel
        CHECK(m.selectedTier() == SupplyTier::kFull);
        CHECK(sounds == 1);
    }
}

TEST_CASE("Supply and combat use MOUSE01 OK on mouse-down with a two-frame press", "[ok313]") {
    AppContext ctx{};
    ctx.menuFont = std::make_unique<FontAtlas>(FontAtlas::carve(fontSheet(), kMenuFontSpec));
    ctx.style.resolve(ctx.palette.master());
    IndexedImage sheet;
    sheet.width = 640;
    sheet.height = 480;
    sheet.pixels.assign(640 * 480, 0);
    sheet.pixels[137 * 640 + 370] = 216;
    sheet.pixels[137 * 640 + 405] = 217;
    sheet.pixels[154 * 640 + 404] = 218;
    int sounds = 0;
    auto sound = [&] { ++sounds; };
    IndexedFramebuffer fb;
    SECTION("supply") {
        ResupplyModal modal(2105, "Resupply", sampleLadder());
        modal.setOkSheet(&sheet);
        modal.setPressSound(sound);
        modal.render(ctx, fb);
        const Rect r = modal.okButtonRect();
        REQUIRE(r.w == 35);
        REQUIRE(r.h == 18);
        CHECK(fb.pixel(r.x, r.y) == 216);
        CHECK(fb.pixel(r.x + 34, r.y + 17) == 218);
        modal.handleEvent(ctx, UiEvent::mouseDown(r.x, r.y, true));
        CHECK_FALSE(modal.okPressActive());
        modal.handleEvent(ctx, UiEvent::mouseDown(r.x, r.y));
        modal.render(ctx, fb);
        CHECK(fb.pixel(r.x, r.y) == 217);
        CHECK_FALSE(modal.advanceOkPress(ctx, 0.061));
        CHECK_FALSE(modal.confirmed());
        modal.render(ctx, fb);
        CHECK(fb.pixel(r.x, r.y) == 216);
        REQUIRE(modal.advanceOkPress(ctx, 0.060));
        CHECK(modal.confirmed());
    }
    SECTION("attack report") {
        NoticeBox report("Attack");
        ModalTable table;
        table.headers = {"Men"};
        table.rows.push_back({"Losses", {"7"}});
        report.setTable(std::move(table));
        report.enableCombatOk(&sheet, sound);
        report.render(ctx, fb);
        const Rect r = report.combatOkRect();
        REQUIRE(fb.pixel(r.x, r.y) == 216);
        report.handleEvent(ctx, UiEvent::key(UiKey::Escape));
        CHECK_FALSE(report.dismissed());
        CHECK_FALSE(report.okPressActive());
        report.handleEvent(ctx, UiEvent::mouseDown(r.x + 34, r.y + 17));
        REQUIRE(report.okPressActive());
        report.render(ctx, fb);
        CHECK(fb.pixel(r.x, r.y) == 217);
        report.handleEvent(ctx, UiEvent::mouseUp(r.x, r.y));
        CHECK_FALSE(report.advanceOkPress(0.061));
        CHECK_FALSE(report.dismissed());
        report.render(ctx, fb);
        CHECK(fb.pixel(r.x, r.y) == 216);
        const auto held = report.advanceOkPress(0.060);
        REQUIRE(held);
        REQUIRE(held->size() == 1);
        CHECK(held->front().type == UiEvent::MouseUp);
        CHECK(report.dismissed());
    }
    CHECK(sounds == 1);
}
