#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "shell/screen_manager.h"

using namespace cwg2;

namespace {
std::vector<std::string> calls;
struct StubScreen : Screen {
    GamePhase ph;
    explicit StubScreen(GamePhase p) : ph(p) {}
    GamePhase phase() const override { return ph; }
    void enter(AppContext&) override { calls.push_back("enter"); }
    void exit(AppContext&) override { calls.push_back("exit"); }
    void handleEvent(AppContext&, const UiEvent&) override {
        calls.push_back("event");
    }
    void render(AppContext&, IndexedFramebuffer&) override {}
};

ScreenManager makeStubManager() {
    return ScreenManager(
        [](GamePhase p) { return std::make_unique<StubScreen>(p); });
}
}  // namespace

TEST_CASE("transition runs exit before enter, deferred to applyPending") {
    calls.clear();
    AppContext ctx{};  // default-constructible: paths empty, no fonts, no SDL
    ScreenManager sm = makeStubManager();
    sm.requestPhase(GamePhase::Credits);
    sm.applyPending(ctx);
    REQUIRE(calls == std::vector<std::string>{"enter"});
    sm.requestPhase(GamePhase::MainMenu);
    REQUIRE(calls.size() == 1);  // nothing yet — deferred
    sm.applyPending(ctx);
    REQUIRE(calls == std::vector<std::string>{"enter", "exit", "enter"});
}

TEST_CASE("applyPending with no request is a no-op") {
    calls.clear();
    AppContext ctx{};
    ScreenManager sm = makeStubManager();
    sm.applyPending(ctx);  // nothing requested
    REQUIRE(calls.empty());
    REQUIRE(sm.current() == nullptr);
}

TEST_CASE("the last requestPhase before applyPending wins") {
    calls.clear();
    AppContext ctx{};
    ScreenManager sm = makeStubManager();
    sm.requestPhase(GamePhase::Credits);
    sm.requestPhase(GamePhase::Options);  // supersedes Credits
    sm.applyPending(ctx);
    REQUIRE(sm.current() != nullptr);
    REQUIRE(sm.current()->phase() == GamePhase::Options);
    REQUIRE(calls == std::vector<std::string>{"enter"});  // Credits never entered
}

TEST_CASE("requestPhase(Quit) raises quitRequested without building a screen") {
    calls.clear();
    AppContext ctx{};
    ScreenManager sm = makeStubManager();
    sm.requestPhase(GamePhase::Credits);
    sm.applyPending(ctx);
    REQUIRE(sm.current()->phase() == GamePhase::Credits);
    sm.requestPhase(GamePhase::Quit);
    sm.applyPending(ctx);
    REQUIRE(ctx.quitRequested);
    // Quit is not a Screen: the current screen is left intact (no exit call),
    // the loop tears down on the next iteration.
    REQUIRE(sm.current()->phase() == GamePhase::Credits);
    REQUIRE(calls == std::vector<std::string>{"enter"});
}

TEST_CASE("previousPhase tracks the phase transitioned away from") {
    calls.clear();
    AppContext ctx{};
    ScreenManager sm = makeStubManager();
    REQUIRE(sm.previousPhase() == GamePhase::MainMenu);  // default before any swap

    sm.requestPhase(GamePhase::ScenarioSelect);
    sm.applyPending(ctx);
    // First transition builds the initial screen (no outgoing screen), so the
    // default caller still stands.
    REQUIRE(sm.previousPhase() == GamePhase::MainMenu);

    sm.requestPhase(GamePhase::Options);
    sm.applyPending(ctx);
    // Options was reached FROM ScenarioSelect — that is where Confirm returns.
    REQUIRE(sm.previousPhase() == GamePhase::ScenarioSelect);

    sm.requestPhase(GamePhase::CampaignSelect);
    sm.applyPending(ctx);
    REQUIRE(sm.previousPhase() == GamePhase::Options);
}

TEST_CASE("open notice swallows events until dismissed") {
    calls.clear();
    AppContext ctx{};
    ScreenManager sm = makeStubManager();
    sm.requestPhase(GamePhase::Credits);
    sm.applyPending(ctx);
    // Notice needs style/fonts to render but not to handle events; showNotice
    // with no font is legal (it only lays out on first render).
    sm.showNotice(ctx, "boom");
    REQUIRE(sm.noticeOpen());
    sm.handleEvent(ctx, UiEvent::mouseMove(1, 1));
    REQUIRE(calls.back() == "enter");  // screen never saw the event
    sm.handleEvent(ctx, UiEvent::key(UiKey::Escape));  // dismiss
    REQUIRE(!sm.noticeOpen());
    sm.handleEvent(ctx, UiEvent::mouseMove(1, 1));
    REQUIRE(calls.back() == "event");
}

TEST_CASE("notice dismisses on Enter as well as Escape") {
    AppContext ctx{};
    ScreenManager sm = makeStubManager();
    sm.requestPhase(GamePhase::Credits);
    sm.applyPending(ctx);

    sm.showNotice(ctx, "boom");
    sm.handleEvent(ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(!sm.noticeOpen());

    sm.showNotice(ctx, "again");
    sm.handleEvent(ctx, UiEvent::key(UiKey::Escape));
    REQUIRE(!sm.noticeOpen());
}
