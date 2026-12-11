#pragma once

#include <SDL.h>

#include <cstddef>
#include <cstdint>

// SDL-backed platform code lives in cwg2::sdl alongside the window/renderer
// RAII (platform/sdl_raii.h); AudioOutput is the audio half of that surface.
namespace cwg2::sdl {

// Single-stream PCM output on SDL's queue API. No mixing — Stage 1 plays one
// sound at a time; a mixer arrives when gameplay needs simultaneous streams.
// Requires SDL_INIT_AUDIO before construction. Starts paused; call pause(false).
class AudioOutput {
public:
    // bitsPerSample: 8 (unsigned) or 16 (signed little-endian) — the two
    // formats present in the game data. Throws std::runtime_error on failure.
    AudioOutput(int sampleRate, int channels, int bitsPerSample);
    ~AudioOutput();
    AudioOutput(const AudioOutput&) = delete;
    AudioOutput& operator=(const AudioOutput&) = delete;

    void queue(const uint8_t* data, size_t bytes);
    size_t queuedBytes() const;
    void clearQueued();  // drops the audio queued but not yet played (SDL_ClearQueuedAudio)
    void pause(bool paused);

private:
    SDL_AudioDeviceID dev_ = 0;
};

}  // namespace cwg2::sdl
