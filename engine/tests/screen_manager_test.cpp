#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "shell/music_player.h"
#include "shell/prefs.h"
#include "shell/screen_manager.h"
#include "shell_test_util.h"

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

// Mirrors main.cpp's BlankScreen defensive fallback: renders grey and QUITS the
// app on Escape. This is the screen the real factory falls back to when a phase
// that needs a consumed one-shot handoff (Briefing/Battle) is re-requested after
// the handoff was already spent.
struct BlankFallback : Screen {
    GamePhase ph;
    explicit BlankFallback(GamePhase p) : ph(p) {}
    GamePhase phase() const override { return ph; }
    void enter(AppContext&) override {}
    void handleEvent(AppContext& ctx, const UiEvent& e) override {
        if (e.type == UiEvent::KeyDown && e.keycode == UiKey::Escape)
            ctx.quitRequested = true;  // == main.cpp BlankScreen::handleEvent
    }
    void render(AppContext&, IndexedFramebuffer&) override {}
};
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

// Stage 6 playtest pass 3, BUG 3a root-cause reproduction. The battle map's
// Escape handler used to do `requestPhase(previousPhase())`. From Battle,
// previousPhase() is Briefing (battle is entered FROM the briefing). But the
// factory builds Briefing (and Battle) by CONSUMING a one-shot pendingBattle
// handoff -- already spent when Battle was entered -- so re-requesting Briefing
// can only produce the grey BlankScreen defensive fallback, whose own Escape
// then quits the whole app. That is the owner's "grey screen then crash": not a
// null-deref, a logic bug that drops into the blank fallback and exits.
TEST_CASE("BUG 3a: requestPhase(previousPhase()) from a battle-entered state "
          "lands on the grey blank fallback, which then quits the app") {
    AppContext ctx{};
    // `pending` stands in for the one-shot AppContext::pendingBattle the real
    // factory std::move()s out and resets; Briefing/Battle consume it, the blank
    // fallback is built when it is already spent.
    bool pending = false;
    int blankFallbacksBuilt = 0;
    ScreenManager sm([&](GamePhase p) -> std::unique_ptr<Screen> {
        if (p == GamePhase::Briefing || p == GamePhase::Battle) {
            if (pending) {  // handoff present -> real screen built, handoff spent
                pending = false;
                return std::make_unique<StubScreen>(p);
            }
            ++blankFallbacksBuilt;  // spent -> grey defensive fallback (== main.cpp)
            return std::make_unique<BlankFallback>(p);
        }
        return std::make_unique<StubScreen>(p);
    });

    // Reach Battle the way the real flow does: ScenarioSelect START stages the
    // handoff and opens Briefing; the briefing's own start re-stages it and opens
    // Battle. previous_ therefore ends up == Briefing.
    pending = true;
    sm.requestPhase(GamePhase::Briefing);
    sm.applyPending(ctx);
    pending = true;  // BriefingScreen::start re-stages the handoff before Battle
    sm.requestPhase(GamePhase::Battle);
    sm.applyPending(ctx);
    REQUIRE(sm.previousPhase() == GamePhase::Briefing);
    REQUIRE(blankFallbacksBuilt == 0);  // both real screens got the handoff

    // The exact transition the old battle_screen.cpp Escape handler performed:
    sm.requestPhase(sm.previousPhase());  // == requestPhase(Briefing)
    sm.applyPending(ctx);

    // Root cause reproduced: the handoff is spent, so the factory returned the
    // grey blank fallback, not a usable Briefing/Battle screen.
    CHECK(blankFallbacksBuilt == 1);
    REQUIRE(sm.current() != nullptr);
    CHECK_FALSE(ctx.quitRequested);  // grey screen shown, not yet crashed

    // ...and one more Escape on that grey screen exits the whole application --
    // the owner's "crash".
    sm.handleEvent(ctx, UiEvent::key(UiKey::Escape));
    CHECK(ctx.quitRequested);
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

TEST_CASE("Stage 39 B4: the briefing plays MUSIC.TXT id 2 (Batcry_F.wav) on entry; the select screens keep "
          "id 1 (pins-screens.md §3, D5)") {
    CHECK(std::string(phaseMusic(GamePhase::Briefing)) == "BATCRY_F.WAV");
    CHECK(std::string(phaseMusic(GamePhase::ScenarioSelect)) == "JOHNY.WAV");
    CHECK(std::string(phaseMusic(GamePhase::CampaignSelect)) == "JOHNY.WAV");
    CHECK(phaseMusic(GamePhase::Battle) == nullptr);  // BattleScreen::enter picks its own
}

TEST_CASE("Stage 39: musicFileForId reads MUSIC.TXT's one-tune rows; list ids and out-of-range give nullptr") {
    CHECK(std::string(musicFileForId(0)) == "BATLCRY.WAV");
    CHECK(std::string(musicFileForId(2)) == "BATCRY_F.WAV");
    CHECK(std::string(musicFileForId(6)) == "TAPS.WAV");
    CHECK(std::string(musicFileForId(7)) == "BATLHYMN.WAV");
    CHECK(std::string(musicFileForId(8)) == "DIXIE.WAV");
    for (int id : {9, 10, 11}) CHECK(std::string(musicFileForId(id)) == "JOHNYSAD.WAV");
    CHECK(std::string(musicFileForId(12)) == "GRACE.WAV");
    CHECK(std::string(musicFileForId(14)) == "NIGHT.WAV");
    for (int id : {-1, 13, 15, 18, 19}) CHECK(musicFileForId(id) == nullptr);
}

TEST_CASE("Stage 46: No Music stops instead of starting, for every phase track and screen tune (004b0060, "
          "004afa10; #184)") {
    // A player over an empty directory self-disables when asked to play (the file load fails before any
    // audio device). Each player is seeded as if a track were playing, so a stop() shows as an emptied
    // playing() on a still-enabled player, and doing nothing as the seeded name left in place.
    cwg2::test::TempDir dir("stage46_no_music");
    const auto missing = dir.path() / "no-such-music-subdir";
    Prefs prefs;
    AppContext ctx{};
    ctx.prefs = &prefs;

    // The menu phases: ScreenManager's phase track.
    for (MusicMode mode : {MusicMode::Historical, MusicMode::None}) {
        prefs.music = mode;
        MusicPlayer music(missing);
        music.seedPlaybackStateForTest("JOHNY.WAV", {}, 0, 0);
        ctx.music = &music;
        ScreenManager sm = makeStubManager();
        sm.requestPhase(GamePhase::MainMenu);
        sm.applyPending(ctx);
        CHECK(music.enabled() == (mode == MusicMode::None));
        CHECK(music.playing().empty());  // stopped, or the failed play cleared it
    }

    // The screens' own tunes go through the same gate.
    for (MusicMode mode : {MusicMode::Alternate, MusicMode::None}) {
        prefs.music = mode;
        MusicPlayer one(missing), list(missing);
        one.seedPlaybackStateForTest("JOHNY.WAV", {}, 0, 0);
        list.seedPlaybackStateForTest("JOHNY.WAV", {}, 0, 0);
        ctx.music = &one;
        playMusic(ctx, musicFileForId(6));
        CHECK(one.enabled() == (mode == MusicMode::None));
        CHECK(one.playing().empty());
        ctx.music = &list;
        playMusicList(ctx, {"INTMUSIC.WAV", "BATLCRY.WAV"});
        CHECK(list.enabled() == (mode == MusicMode::None));
        CHECK(list.playing().empty());
    }

    // No player is a no-op.
    ctx.music = nullptr;
    playMusic(ctx, "TAPS.WAV");
    playMusicList(ctx, {"TAPS.WAV"});
}

TEST_CASE("Options and Load deliver queued input to the dialog and back to its caller", "[drain305]") {
    for (const auto dialog : {GamePhase::Options, GamePhase::LoadSaveShell}) {
        AppContext ctx{};
        ScreenManager sm = makeStubManager();
        sm.setInputDrain([] { calls.push_back("drain"); });
        sm.requestPhase(GamePhase::MainMenu);
        sm.applyPending(ctx);
        for (const auto to : {dialog, GamePhase::MainMenu}) {
            calls.clear();
            sm.requestPhase(to);
            sm.handleEvent(ctx, UiEvent::mouseDown(7, 8));
            REQUIRE(sm.current()->phase() == to);
            CHECK(calls == std::vector<std::string>{"exit", "enter", "event"});
        }
        sm.requestPhase(dialog);
        sm.applyPending(ctx);
        calls.clear();
        sm.requestPhase(GamePhase::Battle);
        sm.applyPending(ctx);
        CHECK(calls == std::vector<std::string>{"drain", "exit", "enter", "drain"});
    }
}

TEST_CASE("Stage 55 #294: a press or key queued behind a phase change is discarded; motion and the wheel are not",
          "[stage55]") {
    calls.clear();
    AppContext ctx{};
    ScreenManager sm = makeStubManager();
    sm.setInputDrain([] { calls.push_back("drain"); });
    sm.requestPhase(GamePhase::Credits);
    sm.applyPending(ctx);
    calls.clear();

    // The click that changed the phase was the last event the old screen gets: 0043cce0 drains the rest of
    // the queue before state_ExitPhase.
    sm.requestPhase(GamePhase::MainMenu);
    for (const UiEvent& e : {UiEvent::mouseDown(1, 1), UiEvent::mouseUp(1, 1), UiEvent::mouseDown(1, 1, true),
                             UiEvent::key(UiKey::Enter), UiEvent::text('a')})
        sm.handleEvent(ctx, e);
    CHECK(calls.empty());
    sm.handleEvent(ctx, UiEvent::mouseMove(2, 2));
    sm.handleEvent(ctx, UiEvent::mouseWheel(2, 2, 1));
    CHECK(calls == std::vector<std::string>{"event", "event"});

    // Both drains: on entry (before exit) and after the new phase's setup.
    calls.clear();
    sm.applyPending(ctx);
    CHECK(calls == std::vector<std::string>{"drain", "exit", "enter", "drain"});

    // Once the switch is done, input reaches the new screen again.
    calls.clear();
    sm.handleEvent(ctx, UiEvent::mouseDown(1, 1));
    sm.handleEvent(ctx, UiEvent::key(UiKey::Enter));
    CHECK(calls == std::vector<std::string>{"event", "event"});
}

TEST_CASE("Stage 55 #294: the drain does not hold back an open notice's input once the switch is done", "[stage55]") {
    AppContext ctx{};
    ScreenManager sm = makeStubManager();
    sm.requestPhase(GamePhase::Credits);
    sm.applyPending(ctx);
    sm.showNotice(ctx, "x");
    sm.requestPhase(GamePhase::MainMenu);
    sm.handleEvent(ctx, UiEvent::key(UiKey::Enter));  // queued behind the change: discarded
    CHECK(sm.noticeOpen());
    sm.applyPending(ctx);
    sm.handleEvent(ctx, UiEvent::key(UiKey::Enter));
    CHECK_FALSE(sm.noticeOpen());
}
