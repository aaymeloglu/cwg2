#pragma once

#include <cstddef>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "assets/wav.h"

// AudioOutput is forward-declared (not included) so this header stays SDL-free:
// music_player.h can be pulled into unit tests without dragging in <SDL.h> and
// its main() redefinition. The device is built lazily in play()/playList() and
// destroyed through the out-of-line destructor in the .cpp, where the type is
// complete.
namespace cwg2::sdl {
class AudioOutput;
}

namespace cwg2 {

// Music streamer, chunked into an AudioOutput (~250ms refills) so stop() and
// phase switches stay responsive. Two modes:
//   - play(name): one WAV, looped forever (menus/select screens, and any
//     MUSIC.TXT id whose own tune list is length-1).
//   - playList(tracks): MUSIC.TXT's own multi-tune ids (15/16/17/18) --  an
//     ordered list that advances to the NEXT entry (wrapping the list) each
//     time the CURRENT entry's data completes, rather than re-looping it.
//     Silence.wav entries are ordinary list entries (real WAV files -- the
//     pause between tunes IS a track), not a sentinel this class treats
//     specially. Rotation index is PER-PLAYLIST (playlistIndex_), NOT the
//     original's ONE shared global counter (`DAT_004fbb20`,
//     `audio_PlayMusicId`/004aff50): the original's cross-screen index
//     carryover -- e.g. leaving a battle mid-way through the Union scroll's
//     3rd tune and having a LATER, unrelated id's rotation pick up from that
//     same stale index -- is an emergent quirk of sharing one counter across
//     every music id, not a design worth replicating. JUDGED divergence,
//     cited here. Within one list the counter does carry over: 004aff50 bumps
//     it only for a multi-tune id, so a single-tune overlay (the tent's 3/4,
//     Taps 6, the objectives' 2) leaves it alone, and re-entering the battle
//     bumps it once. The battle's list therefore goes on at the entry after
//     the one it left, which after a tune is the Silence.wav that follows it
//     (as in the original; a harmless quirk). The player keeps each list's
//     index when it leaves the list (resumeIndex_), and playList starts a
//     list it has played before at the entry after it. Lists continueWithList
//     has swapped between share one index (sharedIndexLists_), as the hotseat
//     day families share 004fbb20.
//
// Constructible without SDL — the audio device is created only on the first
// successful play()/playList(), so tests can exercise the missing-file path
// (which fails at file load, before any device) with no SDL_INIT_AUDIO.
//
// Resilience contract: play()'s single file, or a device that will not open
// in EITHER mode, logs to stderr and self-disables (music failure never
// propagates -- it must not kill the shell). playList() is more forgiving of
// a single bad ENTRY: a missing/corrupt file encountered while starting or
// advancing the list logs once and is skipped in favor of the next entry
// (wrapping the list at most once); only a device-open failure, or every
// entry in the list failing to load, self-disables.
class MusicPlayer {
public:
    explicit MusicPlayer(std::filesystem::path musicDir);
    ~MusicPlayer();
    MusicPlayer(const MusicPlayer&) = delete;
    MusicPlayer& operator=(const MusicPlayer&) = delete;

    void play(const std::string& wavName);  // no-op if already playing it
    // No-op if this exact list is already running (compares tracks == the
    // list in progress) -- same idempotency idiom as play(), so a caller
    // that recomputes its desired list every enter()/frame doesn't restart
    // it from entry 0 each time. A caller wanting to know whether ITS
    // candidate list is already playing before calling can compare against
    // playlist() itself, the same way callers already compare against
    // playing() before calling play().
    void playList(const std::vector<std::string>& tracks);
    // Replaces the list in progress with `tracks` without cutting the entry playing: when it ends,
    // the player goes on at the next index of `tracks`. That is 004aff50's rotation over its one
    // shared counter when the music pump (004afef0) re-asks a remapped id at a tune's end and the
    // remap now picks the other family of the same shape (the hotseat day tunes, BattleScreen). The two
    // lists share one index from then on (sharedIndexLists_). Outside playlist mode, or for a list of
    // another length, it is playList.
    void continueWithList(const std::vector<std::string>& tracks);
    void stop();

    // Pauses playback in place -- no-op if nothing is playing (playing_
    // empty). Halts the device (out_->pause(true), when a device is open)
    // and sets paused_; does NOT touch cursorBytes_/playlistIndex_/sound_/
    // playing_/playlist_ -- SDL_PauseAudioDevice (audio_output.h's own
    // pause()) stops the device from DRAINING its queue at all, so the
    // already-buffered audio simply idles rather than needing to "finish
    // draining" first. pump() itself also skips queueing more while
    // paused_ (music_player.cpp), so the queue neither grows nor shrinks
    // while paused. This is the Stage 8 W2-C fix for main.cpp's ctx.playClip
    // seam: the ORIGINAL's video mode (av.md's video_EnterVideoMode/
    // audio_PauseMusic pin) pauses music instantly and resumes mid-track --
    // the previous stop()-then-replay dance here restarted the track/list
    // from byte 0/entry 0 on every combat clip, which (combat clips firing
    // on most attacks) meant the first playlist track looped forever.
    void pause();
    // Resumes a paused player from the EXACT byte/track/list-entry it
    // paused at -- no reload, no restart. No-op if not currently paused
    // (pause() was never called, or a stop()/play()/playList() already
    // cleared it -- see below).
    void resume();
    bool paused() const { return paused_; }

    void setEnabled(bool on);  // Prefs toggle; false stops current
    bool enabled() const { return enabled_; }
    const std::string& playing() const { return playing_; }  // empty = none
    // The list passed to the most recent playList() call still in progress;
    // empty when not in playlist mode (including after play() or stop()).
    const std::vector<std::string>& playlist() const { return playlist_; }
    void pump();  // call once per frame: refill the queue, looping/advancing

    // Exposed for unit tests (pure arithmetic, no SDL): PCM bytes for one second of `w`.
    static std::size_t bytesPerSecond(const WavSound& w);

    // The three outcomes one track load can produce -- shared vocabulary
    // between the real IO (loadAndOpen, private, wraps loadWav + AudioOutput)
    // and nextPlaylistIndex below, so a test can script results without any
    // real file or SDL device (this test binary never calls
    // SDL_Init(SDL_INIT_AUDIO), so a genuine AudioOutput always throws here
    // -- sfx_player_test.cpp's own "no SDL_INIT_AUDIO" tests hit the same
    // wall -- meaning pump()'s real advance path can't be integration-tested
    // at all without this injection seam).
    enum class LoadResult { kOk, kFileError, kDeviceError };

    // Exposed for unit tests (pure search, no SDL, no real files, no
    // MusicPlayer instance needed): given `list` and the index that most
    // recently finished playing (nullopt for a FRESH start, which searches
    // from index 0), tries `tryLoad` on each subsequent entry -- in
    // production, the real loadAndOpen -- wrapping the list at most once.
    // Returns the index of the first kOk candidate. A kDeviceError stops
    // the search immediately (nullopt): the output device is shared by
    // every entry, so a different file wouldn't fare any better. Returns
    // nullopt too if every entry in the list is a kFileError (list
    // exhausted). This is the SAME function playList()/advancePlaylist()
    // call for real playback -- not a parallel test-only reimplementation,
    // so a test scripting `tryLoad` exercises the identical control flow
    // production hits.
    static std::optional<std::size_t> nextPlaylistIndex(
        const std::vector<std::string>& list, std::optional<std::size_t> currentIndex,
        const std::function<LoadResult(const std::string&)>& tryLoad);

    // ---- Test seams (Stage 8 W2-C) --------------------------------------
    // pause()/resume()'s whole job is to leave cursorBytes_/playlistIndex_
    // untouched, but this test binary never calls SDL_Init(SDL_INIT_AUDIO)
    // (this header's own citation on loadAndOpen/nextPlaylistIndex above), so
    // no real play()/playList() call here ever reaches a successfully-opened
    // device to DRIVE those fields to a nonzero value first. Seeds them
    // directly instead -- the same "ForTest" direct-seed idiom as
    // shell/screens/ai_turn_driver.h's setPlanForTest /
    // BattleScreenTestApi::setSupplyPoolForTest, bypassing
    // loadAndOpen entirely rather than reinventing it as a parallel fake.
    void seedPlaybackStateForTest(std::string playing, std::vector<std::string> playlist,
                                  std::size_t playlistIndex, std::size_t cursorBytes) {
        playing_ = std::move(playing);
        playlist_ = std::move(playlist);
        playlistIndex_ = playlistIndex;
        cursorBytes_ = cursorBytes;
    }
    std::size_t cursorBytesForTest() const { return cursorBytes_; }
    std::size_t playlistIndexForTest() const { return playlistIndex_; }
    // The index a list was left at, if it has played.
    std::optional<std::size_t> resumeIndexForTest(const std::vector<std::string>& list) const {
        const auto it = resumeIndex_.find(list);
        if (it == resumeIndex_.end()) return std::nullopt;
        return it->second;
    }

private:
    // Shared load-and-open core of play()/playList(): loads `wavName` under
    // dir_, opens a fresh AudioOutput matching its format, and on success
    // makes it the current track (sound_/out_/playing_/cursorBytes_). Does
    // NOT touch enabled_/playlist state -- callers decide what a failure
    // means for their own mode.
    LoadResult loadAndOpen(const std::string& wavName);
    void advancePlaylist();  // nextPlaylistIndex from playlistIndex_, real IO
    // Un-pauses the device (if one is open) and clears paused_ -- shared by
    // play()/playList(), both of which are a deliberate mode change that
    // must never leave a stale device-level pause behind (stop() doesn't
    // need this: out_.reset() destroys the device outright).
    void clearPaused();
    // Records the running list's index in resumeIndex_ (no-op outside playlist mode); every path that
    // leaves a list calls it first.
    void rememberPlaylist();

    std::filesystem::path dir_;
    std::string playing_;
    WavSound sound_;
    std::size_t cursorBytes_ = 0;
    std::unique_ptr<sdl::AudioOutput> out_;
    bool enabled_ = true;
    std::vector<std::string> playlist_;   // empty when not in playlist mode
    std::size_t playlistIndex_ = 0;
    std::map<std::vector<std::string>, std::size_t> resumeIndex_;  // list -> index it was left at
    // The lists continueWithList has swapped between (the hotseat day families). They share one index, as
    // 004aff50's one counter 004fbb20 does: leaving any of them leaves them all at that index, so a family
    // swapped out at a half start resumes, after the night, where the other left off.
    std::set<std::vector<std::string>> sharedIndexLists_;
    bool paused_ = false;
};

}  // namespace cwg2
