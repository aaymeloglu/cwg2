// Tests for the Yes/No confirm modal (shell/confirm_modal.h, Stage 6 Task 14):
// the Exit/New guard the battle menu bar opens. Enter confirms, Escape cancels;
// both dismiss. Mirrors the NoticeBox keyless-dismiss precedent (no fonts).
#include <catch2/catch_test_macros.hpp>

#include "battle_screen_test_util.h"
#include "shell/confirm_modal.h"
#include "shell/screen.h"

using namespace cwg2;

TEST_CASE("Enter confirms and dismisses") {
    AppContext ctx{};
    ConfirmModal m("Exit the current battle?");
    CHECK_FALSE(m.dismissed());
    m.handleEvent(ctx, UiEvent::key(UiKey::Enter));
    CHECK(m.dismissed());
    CHECK(m.confirmed());
}

TEST_CASE("Escape cancels and dismisses") {
    AppContext ctx{};
    ConfirmModal m("Exit the current battle?");
    m.handleEvent(ctx, UiEvent::key(UiKey::Escape));
    CHECK(m.dismissed());
    CHECK_FALSE(m.confirmed());
}

TEST_CASE("auto-repeat keys do not dismiss") {
    AppContext ctx{};
    ConfirmModal m("Exit?");
    m.handleEvent(ctx, UiEvent::key(UiKey::Enter, /*shift=*/false, /*isRepeat=*/true));
    CHECK_FALSE(m.dismissed());
}

TEST_CASE("the panel keeps its 360 px default, and setPanelWidth widens it", "[stage42]") {
    AppContext ctx{};
    cwg2::test::installMenuFont(ctx);
    IndexedFramebuffer fb;
    ConfirmModal narrow("Is your weapon purchase complete?");
    narrow.render(ctx, fb);
    CHECK(narrow.panelRect().w == 360);

    ConfirmModal wide("Welcome to the Armory, General.\n\nThe lower left 3 portraits show the army's structure.");
    wide.setPanelWidth(560);
    wide.render(ctx, fb);
    CHECK(wide.panelRect().w == 560);
    CHECK(wide.panelRect().x == (IndexedFramebuffer::kWidth - 560) / 2);
    CHECK(wide.lineCount() == 3);  // the explicit breaks, the blank line included
}
