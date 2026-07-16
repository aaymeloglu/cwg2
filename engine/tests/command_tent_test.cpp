#include <catch2/catch_test_macros.hpp>

#include <string>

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
}  // namespace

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
    s.handleEvent(ctx, clickCenter(TentHotspot::kReturn));
    s.handleEvent(ctx, clickCenter(TentHotspot::kObjectives));
    s.handleEvent(ctx, clickCenter(TentHotspot::kCasualty));
    CHECK(ret == 1);
    CHECK(obj == 1);
    CHECK(cas == 1);
}

TEST_CASE("armory hotspot shows a not-implemented notice, not a route") {
    CommandTentScreen s(0);
    bool objFired = false;
    s.setOnObjectives([&](AppContext&) { objFired = true; });

    RecordingScreenManager mgr;
    AppContext ctx{};
    ctx.screens = &mgr;
    s.handleEvent(ctx, clickCenter(TentHotspot::kArmory));
    CHECK(mgr.noticeShown);
    CHECK(mgr.noticeText == std::string(CommandTentScreen::armoryNotice()));
    CHECK_FALSE(objFired);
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
