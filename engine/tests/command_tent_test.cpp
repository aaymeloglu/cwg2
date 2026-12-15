#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "assets/lbm.h"
#include "corpus_util.h"
#include "shell/screens/command_tent_screen.h"
#include "shell/screen.h"
#include "shell_test_util.h"

using namespace cwg2;
using cwg2::test::RecordingScreenManager;

namespace {
// Center of a hotspot's measured rect, for a hit-test click.
UiEvent clickCenter(TentHotspot h) {
    const Rect r = CommandTentScreen::hotspotRect(h);
    return UiEvent::mouseDown(r.x + r.w / 2, r.y + r.h / 2);
}
void click(CommandTentScreen& s, AppContext& ctx, TentHotspot h) {
    const auto e = clickCenter(h);
    s.handleEvent(ctx, e);
    s.handleEvent(ctx, UiEvent::mouseUp(e.x, e.y));
}
std::vector<uint8_t> tentPixels(const IndexedFramebuffer& fb) {
    std::vector<uint8_t> pixels;
    pixels.reserve(640 * 480);
    for (int y = 0; y < 480; ++y)
        for (int x = 0; x < 640; ++x) pixels.push_back(fb.pixel(x, y));
    return pixels;
}
}  // namespace

TEST_CASE("#277 the Command Tent changes cursor on each painted region for both sides", "[corpus]") {
    const auto root = cwg2::test::corpusDataRoot() / "CWG2DATA";
    if (!std::filesystem::exists(root)) SKIP("game data not present at " + root.string());
    AppContext ctx{};
    ctx.paths = GameDataPaths{root};
    const auto pics = ctx.paths.picsDir();
    ctx.cursor = SpriteCursor::load(pics);
    for (int side : {0, 1}) {
        CAPTURE(side);
        const auto mask = loadLbm(pics / (side ? "U5COLOR.LBM" : "C5COLOR.LBM"));
        CommandTentScreen tent(side);
        tent.enter(ctx);
        const int idle = side ? 0x1c : 0x14;
        CHECK(ctx.cursor->shape() == idle);
        auto hover = [&](int index) {
            const auto it = std::find(mask.pixels.begin(), mask.pixels.end(), index);
            REQUIRE(it != mask.pixels.end());
            const int offset = int(it - mask.pixels.begin());
            tent.handleEvent(ctx, UiEvent::mouseMove(offset % mask.width, offset / mask.width));
        };
        for (int index = 1; index <= 5; ++index) {
            CAPTURE(index);
            hover(index);
            CHECK(ctx.cursor->shape() == idle + 1);
            hover(0);
            CHECK(ctx.cursor->shape() == idle);
        }
    }
}

TEST_CASE("four hotspots hit-test to their own regions") {
    for (TentHotspot h : {TentHotspot::kReturn, TentHotspot::kObjectives, TentHotspot::kCasualty,
                          TentHotspot::kArmory}) {
        const Rect r = CommandTentScreen::hotspotRect(h);
        CHECK(CommandTentScreen::hitTest(r.x + r.w / 2, r.y + r.h / 2) == h);
    }
    // A point in the empty foreground grass hits nothing.
    CHECK(CommandTentScreen::hitTest(320, 470) == TentHotspot::kNone);
}

TEST_CASE("hover captions are verbatim") {
    CHECK(std::string(CommandTentScreen::hotspotCaption(TentHotspot::kReturn)) == "return to game");
    CHECK(std::string(CommandTentScreen::hotspotCaption(TentHotspot::kObjectives)) ==
          "objectives report");
    CHECK(std::string(CommandTentScreen::hotspotCaption(TentHotspot::kCasualty)) ==
          "casualty report");
    CHECK(std::string(CommandTentScreen::hotspotCaption(TentHotspot::kArmory)) == "weapons report");
    CHECK(CommandTentScreen::hotspotCaption(TentHotspot::kNone) == nullptr);
}

TEST_CASE("hover updates the caption target on MouseMove") {
    CommandTentScreen s(0);
    AppContext ctx{};
    const Rect r = CommandTentScreen::hotspotRect(TentHotspot::kCasualty);
    s.handleEvent(ctx, UiEvent::mouseMove(r.x + r.w / 2, r.y + r.h / 2));
    CHECK(s.hovered() == TentHotspot::kCasualty);
    s.handleEvent(ctx, UiEvent::mouseMove(320, 470));  // empty grass
    CHECK(s.hovered() == TentHotspot::kNone);
}

TEST_CASE("return / objectives / casualty hotspots fire their route callbacks") {
    CommandTentScreen s(0);
    int ret = 0, obj = 0, cas = 0;
    s.setOnReturn([&](AppContext&) { ++ret; });
    s.setOnObjectives([&](AppContext&) { ++obj; });
    s.setOnCasualty([&](AppContext&) { ++cas; });

    AppContext ctx{};
    click(s, ctx, TentHotspot::kReturn);
    click(s, ctx, TentHotspot::kObjectives);
    click(s, ctx, TentHotspot::kCasualty);
    CHECK(ret == 1);
    CHECK(obj == 1);
    CHECK(cas == 1);
}

TEST_CASE("armory hotspot routes to the Armory, with no notice", "[stage42]") {
    // 004caeb0 case 0x69: [0x4fe46c] = [0x4fe538] = 1, then 0x3da, with no gate (pins-armory-screen.md §6.2).
    CommandTentScreen s(0);
    int armory = 0;
    bool objFired = false;
    s.setOnArmory([&](AppContext&) { ++armory; });
    s.setOnObjectives([&](AppContext&) { objFired = true; });

    RecordingScreenManager mgr;
    AppContext ctx{};
    ctx.screens = &mgr;
    click(s, ctx, TentHotspot::kArmory);
    CHECK(armory == 1);
    CHECK_FALSE(mgr.noticeShown);
    CHECK_FALSE(objFired);
}

TEST_CASE("Command Tent posts only on release inside the captured region", "[command-tent]") {
    CommandTentScreen s(0);
    AppContext ctx{};
    int fired = 0;
    s.setOnReturn([&](AppContext&) { ++fired; });
    s.setOnArmory([&](AppContext&) { ++fired; });
    const auto press = clickCenter(TentHotspot::kReturn);
    const auto other = clickCenter(TentHotspot::kArmory);
    s.handleEvent(ctx, press);
    CHECK(fired == 0);
    s.handleEvent(ctx, UiEvent::mouseMove(other.x, other.y));
    s.handleEvent(ctx, UiEvent::mouseUp(other.x, other.y));
    s.handleEvent(ctx, UiEvent::mouseUp(press.x, press.y));
    CHECK(fired == 0);
    click(s, ctx, TentHotspot::kReturn);
    CHECK(fired == 1);
}

TEST_CASE("Escape returns to the game") {
    CommandTentScreen s(0);
    int ret = 0;
    s.setOnReturn([&](AppContext&) { ++ret; });
    AppContext ctx{};
    s.handleEvent(ctx, UiEvent::key(UiKey::Escape));
    CHECK(ret == 1);
}

TEST_CASE("the code-exact done button routes to return") {
    const Rect r = CommandTentScreen::doneButtonRect();
    CHECK(CommandTentScreen::hitTest(r.x + r.w / 2, r.y + r.h / 2) == TentHotspot::kReturn);
}

TEST_CASE("backdrop art is side-keyed") {
    CHECK(std::string(CommandTentScreen::backdropArtName(0)) == "CCOMMAND.LBM");
    CHECK(std::string(CommandTentScreen::backdropArtName(1)) == "UCOMMAND.LBM");
}

TEST_CASE("corpus: Command Tent captions use original panel and ink",
          "[corpus][command-tent]") {
    const auto paths = cwg2::test::bundledGamePaths();
    const auto pics = paths.picsDir();
    const auto sheet = loadLbm(pics / "FONTS.LBM");
    struct CaptionPin {
        TentHotspot hotspot;
        int lastX;
        int gold124;
        int gold126;
    };
    // Original window (197,439,252,19) + text offset (20,6).
    // Bounds/counts independently measured from the real assets, not
    // production placement constants or an expected drawText call.
    const std::array<CaptionPin, 4> pins{{
        {TentHotspot::kReturn, 302, 95, 145},
        {TentHotspot::kObjectives, 316, 116, 172},
        {TentHotspot::kCasualty, 307, 103, 160},
        {TentHotspot::kArmory, 306, 100, 157},
    }};
    for (int side : {0, 1}) {
        CAPTURE(side);
        const auto art = loadLbm(pics / (side == 0 ? "CCOMMAND.LBM" : "UCOMMAND.LBM"));
        REQUIRE(art.width == 640);
        REQUIRE(art.height == 480);
        AppContext ctx{};
        ctx.paths = paths;
        ctx.menuFont = std::make_unique<FontAtlas>(FontAtlas::carve(sheet, kMenuFontSpec));
        RecordingScreenManager rec;
        ctx.screens = &rec;
        CommandTentScreen screen(side);
        screen.enter(ctx);
        REQUIRE_FALSE(rec.noticeShown);
        IndexedFramebuffer fb;
        fb.clear(255);
        screen.render(ctx, fb);
        const auto baseline = tentPixels(fb);
        REQUIRE(baseline == art.pixels);
        CHECK(packRgba(ctx.palette.color(124)) == packRgba(Color{215, 163, 67}));
        CHECK(packRgba(ctx.palette.color(126)) == packRgba(Color{239, 207, 87}));
        std::array<std::vector<uint8_t>, 4> cleanCaptions;
        const auto mask = loadLbm(pics / (side ? "U5COLOR.LBM" : "C5COLOR.LBM"));
        const auto hover = [&](TentHotspot hotspot) {
            const int code = hotspot == TentHotspot::kReturn ? 2 : hotspot == TentHotspot::kObjectives ? 1
                             : hotspot == TentHotspot::kCasualty ? 4 : 5;
            const auto it = std::find(mask.pixels.begin(), mask.pixels.end(), code);
            REQUIRE(it != mask.pixels.end());
            const int offset = int(it - mask.pixels.begin());
            screen.handleEvent(ctx, UiEvent::mouseMove(offset % mask.width, offset / mask.width));
        };
        for (size_t i = 0; i < pins.size(); ++i) {
            CAPTURE(i);
            const auto& pin = pins[i];
            hover(pin.hotspot);
            screen.render(ctx, fb);
            auto pixels = tentPixels(fb);
            int minX = 640, minY = 480, maxX = -1, maxY = -1;
            std::array<int, 256> counts{};
            bool insidePanel = true, insideCaption = true;
            for (int y = 0; y < 480; ++y) {
                for (int x = 0; x < 640; ++x) {
                    const size_t pos = size_t(y) * 640 + x;
                    if (pixels[pos] == baseline[pos]) continue;
                    ++counts[pixels[pos]];
                    minX = std::min(minX, x); maxX = std::max(maxX, x);
                    minY = std::min(minY, y); maxY = std::max(maxY, y);
                    insidePanel &= x >= 197 && x < 449 && y >= 439 && y < 458;
                    insideCaption &= x >= 217 && x <= pin.lastX && y >= 445 && y <= 452;
                }
            }
            CHECK(insidePanel);
            CHECK(insideCaption); // also protects every border/padding pixel
            CHECK(minX == 217); CHECK(maxX == pin.lastX);
            CHECK(minY == 445); CHECK(maxY == 452);
            CHECK(counts[124] == pin.gold124);
            CHECK(counts[126] == pin.gold126);
            for (size_t index = 0; index < counts.size(); ++index)
                if (index != 124 && index != 126) CHECK(counts[index] == 0);
            cleanCaptions[i] = pixels;
            screen.handleEvent(ctx, UiEvent::mouseMove(320, 470));
            screen.render(ctx, fb); // reuse the same framebuffer
            CHECK(tentPixels(fb) == baseline);
        }
        // Longer-to-shorter and other transitions without an intervening clear.
        for (size_t i : {size_t(1), size_t(0), size_t(2), size_t(3), size_t(0)}) {
            hover(pins[i].hotspot);
            screen.render(ctx, fb);
            CHECK(tentPixels(fb) == cleanCaptions[i]);
        }
        screen.handleEvent(ctx, UiEvent::mouseMove(320, 470));
        screen.render(ctx, fb);
        CHECK(tentPixels(fb) == baseline);
    }
}

TEST_CASE("Stage 55 #290: a right press on a hotspot does nothing (004caeb0's widgets take 0x201 only)",
          "[stage55]") {
    CommandTentScreen s(0);
    int fired = 0;
    s.setOnReturn([&](AppContext&) { ++fired; });
    s.setOnObjectives([&](AppContext&) { ++fired; });
    s.setOnCasualty([&](AppContext&) { ++fired; });
    s.setOnArmory([&](AppContext&) { ++fired; });
    AppContext ctx{};
    for (TentHotspot h : {TentHotspot::kReturn, TentHotspot::kObjectives, TentHotspot::kCasualty,
                          TentHotspot::kArmory}) {
        const UiEvent left = clickCenter(h);
        s.handleEvent(ctx, UiEvent::mouseDown(left.x, left.y, /*right=*/true));
    }
    CHECK(fired == 0);
    click(s, ctx, TentHotspot::kArmory);
    CHECK(fired == 1);
}
