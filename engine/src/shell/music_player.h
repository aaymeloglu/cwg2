#pragma once

#include <cstddef>
#include <filesystem>
#include <memory>
#include <string>

#include "assets/wav.h"

// AudioOutput is forward-declared (not included) so this header stays SDL-free:
// music_player.h can be pulled into unit tests without dragging in <SDL.h> and
// its main() redefinition. The device is built lazily in play() and destroyed
// through the out-of-line destructor in the .cpp, where the type is complete.
namespace cwg2::sdl {
class AudioOutput;
}

namespace cwg2 {

// Looping menu-music streamer: one WAV at a time, chunked into an AudioOutput
// (~250ms refills) so stop() and phase switches stay responsive, looping until
// stopped. Constructible without SDL — the audio device is created only on the
// first successful play(), so tests can exercise the missing-file path (which
// fails at file load, before any device) with no SDL_INIT_AUDIO.
//
// Resilience contract: a missing or corrupt music file, or a device that will
// not open, logs to stderr and self-disables. Music failure never propagates —
// it must not kill the shell.
class MusicPlayer {
public:
    explicit MusicPlayer(std::filesystem::path musicDir);
    ~MusicPlayer();
    MusicPlayer(const MusicPlayer&) = delete;
    MusicPlayer& operator=(const MusicPlayer&) = delete;

    void play(const std::string& wavName);  // no-op if already playing it
    void stop();
    void setEnabled(bool on);  // Prefs toggle; false stops current
    bool enabled() const { return enabled_; }
    const std::string& playing() const { return playing_; }  // empty = none
    void pump();  // call once per frame: refill the queue, looping

    // Exposed for unit tests (pure arithmetic, no SDL):
    //   bytesPerSecond: PCM bytes for one second of `w`.
    //   chunkSpan: bytes to copy from `cursor` in one queue without crossing
    //     `total` (the caller wraps cursor to 0 when it reaches total).
    static std::size_t bytesPerSecond(const WavSound& w);
    static std::size_t chunkSpan(std::size_t total, std::size_t cursor,
                                 std::size_t maxChunk);

private:
    std::filesystem::path dir_;
    std::string playing_;
    WavSound sound_;
    std::size_t cursorBytes_ = 0;
    std::unique_ptr<sdl::AudioOutput> out_;
    bool enabled_ = true;
};

}  // namespace cwg2
