#include <catch2/catch_test_macros.hpp>

#include "battle_screen_test_util.h"
#include "shell/name_change_modal.h"

using namespace cwg2;

TEST_CASE("Dialog 124 limits typing without shortening its prefill", "[namedialog149]") {
    NameChangeModal modal("0123456789012345678901");
    modal.handleEvent(UiEvent::text('Z'));
    CHECK(modal.text() == "0123456789012345678901");
    for (int i = 0; i < 3; ++i) modal.handleEvent(UiEvent::key(UiKey::Backspace));
    modal.handleEvent(UiEvent::key(UiKey::Home));
    modal.handleEvent(UiEvent::text('X'));
    modal.handleEvent(UiEvent::text('Y'));
    CHECK(modal.text() == "X0123456789012345678");
    modal.handleEvent(UiEvent::key(UiKey::Enter, false, true));
    CHECK_FALSE(modal.dismissed());
    modal.handleEvent(UiEvent::key(UiKey::Enter));
    CHECK(modal.confirmed());
    CHECK(modal.dismissed());
}

TEST_CASE("Dialog 124 can clear or cancel a name with keys and buttons", "[namedialog149]") {
    NameChangeModal blank("A");
    blank.handleEvent(UiEvent::key(UiKey::Backspace));
    blank.handleEvent(UiEvent::key(UiKey::Enter));
    CHECK(blank.confirmed());
    CHECK(blank.text().empty());
    NameChangeModal cancel("B");
    cancel.handleEvent(UiEvent::key(UiKey::Escape));
    CHECK(cancel.dismissed());
    CHECK_FALSE(cancel.confirmed());

    AppContext ctx{};
    test::installMenuFont(ctx);
    IndexedFramebuffer fb;
    NameChangeModal close("Unit");
    close.render(ctx, fb, ctx.dialogStyle(), 0);
    close.handleEvent(UiEvent::mouseDown(535, 182));
    close.handleEvent(UiEvent::mouseUp(535, 182));
    REQUIRE(close.dismissed());
    CHECK_FALSE(close.confirmed());
    for (int x : {375, 486}) {
        NameChangeModal modal("Unit");
        modal.render(ctx, fb, ctx.dialogStyle(), 0);
        modal.handleEvent(UiEvent::mouseDown(x, 280));
        modal.handleEvent(UiEvent::mouseUp(x, 280));
        REQUIRE(modal.dismissed());
        CHECK(modal.confirmed() == (x == 486));
    }
}
