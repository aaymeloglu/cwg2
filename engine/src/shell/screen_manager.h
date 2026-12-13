#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "shell/screen.h"

namespace cwg2 {

class NoticeBox;

// The WAV of a one-tune MUSIC.TXT id (SPREAD/MUSIC.TXT, g_MusicDescTable): 0 menu, 1 select, 2 briefing,
// 3-6 tents/reports, 7 Union Victory, 8 Rebel Victory, 9 Union Defeat, 10 Rebel Defeat, 11 Draw,
// 12 Hospital, 14 Night. nullptr for the multi-tune ids (13 Weapon Purchase, 15-18 scroll tunes; see
// BattleScreen::battleMusicList) and anything out of range.
const char* musicFileForId(int musicId);

// The WAV ScreenManager starts on entering `p` (MUSIC.TXT screen rows), or nullptr to keep the current
// track. Phases whose music depends on more than the phase (Battle, the result screen) pick their own.
const char* phaseMusic(GamePhase p);

// Every screen starts its music through these two, which apply the No Music preference once (#184).
// Under No Music audio_PlayMusicFile (004b0060) starts nothing, and audio_StreamService (004afa10) stops
// refilling the track already playing, so it runs dry: both are modelled as stop(). Otherwise they start
// `track` (looped) or `tracks` (MUSIC.TXT's multi-tune rows), and leave a track or list already playing
// alone (004aff71 returns on an unchanged music id). No-ops without a player.
void playMusic(AppContext& ctx, const std::string& track);
void playMusicList(AppContext& ctx, const std::vector<std::string>& tracks);
// The same, through MusicPlayer::continueWithList: a list of the playing list's shape takes over at the
// next entry instead of cutting the one playing.
void continueMusicList(AppContext& ctx, const std::vector<std::string>& tracks);

// Owns the single active screen plus an optional modal notice box. Phase
// transitions wait for applyPending() at the frame boundary (or before the
// next event for dialog entry and dismissal, #305) so a
// button callback can requestPhase() without destroying the widgets running
// under its own feet.
//
// requestPhase() and showNotice() are virtual so Tasks 17-21 can drive their
// screen tests through a RecordingScreenManager stub (null factory; records the
// requested phase / shown notice) without a real screen graph.
class ScreenManager {
public:
    using Factory = std::function<std::unique_ptr<Screen>(GamePhase)>;
    explicit ScreenManager(Factory f);
    virtual ~ScreenManager();

    virtual void requestPhase(GamePhase p);  // takes effect at applyPending()
    void applyPending(AppContext&);          // exit old -> enter new (+ music)
    Screen* current();

    // The phase the current screen was reached FROM — the phase() of the screen
    // that applyPending() last swapped out. Options (and any future modal-ish
    // screen) returns here on Confirm/Escape so it lands back on whichever
    // select screen opened it, rather than a fixed phase. Virtual so a test
    // stub can report a canned caller. Defaults to MainMenu before the first
    // transition.
    virtual GamePhase previousPhase() const { return previous_; }

    // Modal notice: while open it swallows all events; OK (click), Enter, Space,
    // or Escape closes it. Screens wrap risky asset loads in try/catch and call
    // showNotice(ctx, e.what()) instead of crashing (spec Error handling).
    virtual void showNotice(AppContext&, const std::string& message);
    void showNoticeThen(AppContext&, const std::string& message, std::function<void(AppContext&)> onDismiss);
    bool noticeOpen() const;

    // The phase change's input drain (#294). state_ChangePhase (0043cce0) discards queued mouse messages
    // 0x200..0x209 (00486e70) and key messages 0x100..0x108 (00486e30) on entry, before state_ExitPhase,
    // and again after the new phase's setup and music. Two halves here:
    //   - handleEvent drops button presses and releases, keys and text while a phase request is pending
    //     (the rest of the batch that held the click; the original drained it inside that click);
    //   - applyPending calls this hook before exit() and after enter() and the music, for what queued up
    //     meanwhile (main installs discardQueuedInput, input_util.h). Unset in headless runs and tests.
    // Motion and the wheel are kept so the cursor stays current. 0x20a is outside 00486e70's range, so the
    // original leaves a queued wheel for the new screen; a wheel in the click's own batch here still
    // reaches the outgoing screen.
    // Battle phases hosted inside one screen use this same hook (#305).
    void drainPhaseInput() const { if (drainInput_) drainInput_(); }
    void setInputDrain(std::function<void()> drain) { drainInput_ = std::move(drain); }

    void handleEvent(AppContext&, const UiEvent&);
    void update(AppContext&, double dt);
    void render(AppContext&, IndexedFramebuffer&);

private:
    bool dialogTransition() const;
    Factory factory_;
    std::unique_ptr<Screen> current_;
    GamePhase pending_ = GamePhase::Intro;
    GamePhase previous_ = GamePhase::MainMenu;
    bool hasPending_ = false;
    std::unique_ptr<NoticeBox> notice_;
    std::function<void(AppContext&)> noticeDismissed_;
    std::function<void()> drainInput_;
};

}  // namespace cwg2
