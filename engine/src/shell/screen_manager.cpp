#include "shell/screen_manager.h"

#include <iterator>
#include <utility>

#include "shell/music_player.h"
#include "shell/notice.h"
#include "shell/prefs.h"

namespace cwg2 {

const char* musicFileForId(int musicId) {
    // MUSIC.TXT's one-tune rows, verbatim names uppercased to match iso/CWG2DATA/MUSIC/ (the
    // corpus-data-is-hardcodable precedent battleMusicList follows). Ids 13 and 15-18 are lists.
    static constexpr const char* kOneTune[] = {
        "BATLCRY.WAV",   // 0  Credits/Main Menu
        "JOHNY.WAV",     // 1  Battle/Campaign Selection
        "BATCRY_F.WAV",  // 2  Full Description
        "BATCRY_C.WAV",  // 3  Union Command Tent
        "DIXIE_C.WAV",   // 4  Rebel Command Tent
        "BATCRY_R.WAV",  // 5  Reinforcement Report
        "TAPS.WAV",      // 6  Casualty Report
        "BATLHYMN.WAV",  // 7  Union Victory Screen
        "DIXIE.WAV",     // 8  Rebel Victory Screen
        "JOHNYSAD.WAV",  // 9  Union Defeat Screen
        "JOHNYSAD.WAV",  // 10 Rebel Defeat Screen
        "JOHNYSAD.WAV",  // 11 Draw Screen
        "GRACE.WAV",     // 12 Hospital
        nullptr,         // 13 Weapon Purchase: Intmusic/Batlcry/Johny/Intmusic
        "NIGHT.WAV",     // 14 Night turn scroll tune
    };
    if (musicId < 0 || musicId >= int(std::size(kOneTune))) return nullptr;
    return kOneTune[musicId];
}

// Music track (WAV filename in musicDir) for a phase, or nullptr to keep
// whatever is already playing. The original runs continuous menu music unless a
// phase overrides it; state_ChangePhase (0043cce0) fires the track switch after
// Activate.
//
// Tracks come from SPREAD/MUSIC.TXT (g_MusicDescTable), the game's own cue
// sheet. Screen 0 = "Credits/Main Menu" → BATLCRY.WAV, annotated in the file
// itself: "This tune will start after the intro smack and play through the
// credits and the main menu." The Load panel opens over the menu art, so it
// keeps the menu track. Screen 1 = "Battle/Campaign Selection" → JOHNY.WAV.
//
// shellflow.md row 12 (oracle) heard ONE continuous track across credits →
// menu → battle/campaign select. MUSIC.TXT is the authoritative source and
// splits menu (0) from select (1), so we follow it; the two martial tunes may
// simply have sounded alike. TODO(fidelity: ear-check at Task 22 to reconcile).
// MusicPlayer::play() no-ops when the named track is already playing, so the
// credits → menu transition (both BATLCRY.WAV) never restarts the track.
const char* phaseMusic(GamePhase p) {
    switch (p) {
        case GamePhase::Credits:
        case GamePhase::MainMenu:
        case GamePhase::LoadSaveShell:
            return musicFileForId(0);
        case GamePhase::ScenarioSelect:
        case GamePhase::CampaignSelect:
            return musicFileForId(1);
        case GamePhase::Briefing:
            // 0x3e0/0x3e2 (00449030): 0043cce0 plays music id 2 on entry, MUSIC.TXT "Full Description" =
            // Batcry_F.wav, for standalone and campaign briefings alike (pins-screens.md §3, D5).
            return musicFileForId(2);
        case GamePhase::HospitalReport:
            // 0x3d8: MUSIC.TXT id 12, "Hospital" = Grace.wav (pins-screens §2.5, pins-interlude §4).
            return musicFileForId(12);
        case GamePhase::Intro:    // intro movies carry their own soundtrack
        case GamePhase::Options:  // modal over a select screen — keep playing
        case GamePhase::CampaignEnd:  // Stage 39 lane C sets its track (pins-screens §3)
        case GamePhase::Armory:       // id 13 is a four-tune list: ArmoryScreen::enter plays it
        case GamePhase::Battle:   // BattleScreen::enter() picks its own track
                                  // directly — the choice depends on side/
                                  // night (MUSIC.TXT's scroll-tune rows),
                                  // not just the phase, so it can't live in
                                  // this phase-only table.
        case GamePhase::Quit:
            return nullptr;
    }
    return nullptr;
}

namespace {
bool musicOff(const AppContext& ctx) { return ctx.prefs && ctx.prefs->music == MusicMode::None; }
}  // namespace

void playMusic(AppContext& ctx, const std::string& track) {
    if (!ctx.music) return;
    if (musicOff(ctx))
        ctx.music->stop();
    else
        ctx.music->play(track);  // no-op when this track is already playing
}

void playMusicList(AppContext& ctx, const std::vector<std::string>& tracks) {
    if (!ctx.music) return;
    if (musicOff(ctx))
        ctx.music->stop();
    else if (ctx.music->playlist() != tracks)
        ctx.music->playList(tracks);
}

void continueMusicList(AppContext& ctx, const std::vector<std::string>& tracks) {
    if (!ctx.music) return;
    if (musicOff(ctx))
        ctx.music->stop();
    else
        ctx.music->continueWithList(tracks);
}

ScreenManager::ScreenManager(Factory f) : factory_(std::move(f)) {}

ScreenManager::~ScreenManager() = default;

void ScreenManager::requestPhase(GamePhase p) {
    pending_ = p;
    hasPending_ = true;  // last request before applyPending() wins
}

// Options uses DialogBoxParamA (004d6cb0). Load/Save runs its own
// message loop (004d4f90 -> ui_LoadSaveCreate). Returning to the caller
// is dialog dismissal. A successful load enters a real battle phase.
bool ScreenManager::dialogTransition() const {
    const auto dialog = [](GamePhase p) { return p == GamePhase::Options || p == GamePhase::LoadSaveShell; };
    return dialog(pending_) || (current_ && dialog(current_->phase()) && pending_ == previous_);
}

void ScreenManager::applyPending(AppContext& ctx) {
    if (!hasPending_) return;
    const GamePhase p = pending_;
    hasPending_ = false;

    // Quit is not a Screen: it raises the app-loop's exit flag and leaves the
    // current screen untouched (the loop tears everything down on the next
    // iteration). The factory is never asked for a Quit screen. By design,
    // screens set ctx.quitRequested directly (MainMenuScreen's QUIT/Escape;
    // Task 21 copies this) rather than routing through requestPhase(Quit) — so
    // this path handles a Quit request only if one is ever made explicitly.
    if (p == GamePhase::Quit) {
        ctx.quitRequested = true;
        return;
    }

    // Exit-before-enter, matching state_ChangePhase (0043cce0): the outgoing
    // screen's exit() runs fully before the incoming screen's enter(). The input
    // drain runs first and last (43cce6/43cceb, 43cded/43cdf2; setInputDrain).
    const bool drain = !dialogTransition();
    if (drain) drainPhaseInput();
    if (current_) {
        previous_ = current_->phase();  // the caller Options returns to
        current_->exit(ctx);
    }
    current_ = factory_(p);
    if (current_) current_->enter(ctx);

    // Music trigger fires after enter(): switch only if the phase names a track
    // different from what is already playing (nullptr = keep playing).
    if (const char* track = phaseMusic(p)) playMusic(ctx, track);
    if (drain) drainPhaseInput();
}

Screen* ScreenManager::current() { return current_.get(); }

void ScreenManager::showNotice(AppContext&, const std::string& message) {
    notice_ = std::make_unique<NoticeBox>(message);
    noticeDismissed_ = {};
}

void ScreenManager::showNoticeThen(AppContext& ctx, const std::string& message,
                                    std::function<void(AppContext&)> onDismiss) {
    showNotice(ctx, message);
    noticeDismissed_ = std::move(onDismiss);
}

bool ScreenManager::noticeOpen() const { return notice_ != nullptr; }

void ScreenManager::handleEvent(AppContext& ctx, const UiEvent& e) {
    // A second click queued behind the opener belongs to the dialog.
    // Switch here after the preceding event handler has returned.
    if (hasPending_ && dialogTransition()) applyPending(ctx);
    // A requested phase change has, in the original, already drained the rest of the queue (setInputDrain).
    if (hasPending_ && e.type != UiEvent::MouseMove && e.type != UiEvent::MouseWheel) return;
    // A modal notice swallows everything until dismissed; the screen never sees
    // the event.
    if (notice_) {
        notice_->handleEvent(ctx, e);
        if (notice_->dismissed()) {
            notice_.reset();
            if (auto done = std::exchange(noticeDismissed_, {})) done(ctx);
        }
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
