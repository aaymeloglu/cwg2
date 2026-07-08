#include "shell/screen_manager.h"

#include "shell/music_player.h"
#include "shell/notice.h"

namespace cwg2 {

namespace {

// Music track (WAV filename in musicDir) for a phase, or nullptr to keep
// whatever is already playing. The original runs continuous menu music unless a
// phase overrides it; state_ChangePhase (0043cce0) fires the track switch after
// Activate.
//
// TODO(shellflow.md row 12): fill these in once the Task 1 oracle capture pins
// which WAV plays on the title/menus and whether it changes per screen. All
// nullptr for now (keep playing). No shell test drives this switch yet — it
// starts mattering once a screen actually names a track.
const char* phaseMusic(GamePhase p) {
    switch (p) {
        case GamePhase::Intro:
        case GamePhase::Credits:
        case GamePhase::MainMenu:
        case GamePhase::ScenarioSelect:
        case GamePhase::CampaignSelect:
        case GamePhase::Options:
        case GamePhase::LoadSaveShell:
        case GamePhase::Quit:
            return nullptr;
    }
    return nullptr;
}

}  // namespace

ScreenManager::ScreenManager(Factory f) : factory_(std::move(f)) {}

ScreenManager::~ScreenManager() = default;

void ScreenManager::requestPhase(GamePhase p) {
    pending_ = p;
    hasPending_ = true;  // last request before applyPending() wins
}

void ScreenManager::applyPending(AppContext& ctx) {
    if (!hasPending_) return;
    const GamePhase p = pending_;
    hasPending_ = false;

    // Quit is not a Screen: it raises the app-loop's exit flag and leaves the
    // current screen untouched (the loop tears everything down on the next
    // iteration). The factory is never asked for a Quit screen.
    if (p == GamePhase::Quit) {
        ctx.quitRequested = true;
        return;
    }

    // Exit-before-enter, matching state_ChangePhase (0043cce0): the outgoing
    // screen's exit() runs fully before the incoming screen's enter().
    if (current_) current_->exit(ctx);
    current_ = factory_(p);
    if (current_) current_->enter(ctx);

    // Music trigger fires after enter(): switch only if the phase names a track
    // different from what is already playing (nullptr = keep playing).
    if (ctx.music) {
        if (const char* track = phaseMusic(p)) {
            if (ctx.music->playing() != track) ctx.music->play(track);
        }
    }
}

Screen* ScreenManager::current() { return current_.get(); }

void ScreenManager::showNotice(AppContext&, const std::string& message) {
    notice_ = std::make_unique<NoticeBox>(message);
}

bool ScreenManager::noticeOpen() const { return notice_ != nullptr; }

void ScreenManager::handleEvent(AppContext& ctx, const UiEvent& e) {
    // A modal notice swallows everything until dismissed; the screen never sees
    // the event.
    if (notice_) {
        notice_->handleEvent(ctx, e);
        if (notice_->dismissed()) notice_.reset();
        return;
    }
    if (current_) current_->handleEvent(ctx, e);
}

void ScreenManager::update(AppContext& ctx, double dt) {
    if (current_) current_->update(ctx, dt);
}

void ScreenManager::render(AppContext& ctx, IndexedFramebuffer& fb) {
    if (current_) current_->render(ctx, fb);
    if (notice_) notice_->render(ctx, fb);  // modal overlay on top
}

}  // namespace cwg2
