#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include "assets/wav.h"

// AudioOutput is forward-declared (not included) so this header stays SDL-free
// — see music_player.h's comment; the same reasoning applies here.
namespace cwg2::sdl {
class AudioOutput;
}

namespace cwg2 {

// One-shot fire-and-forget sound effects: the port shape of Sound.c's cached
// SFX (RE av.md "Cached SFX" — 4 `g_SampleSlots` 00516c40, audio_PlaySfx
// 004af790 -> audio_StartSample -> audio_LoadWavIntoSlot). Unlike MusicPlayer
// (one continuous stream), several one-shots can be in flight at once, so
// this is 4 voice slots software-mixed into a single lazily-built
// AudioOutput, rather than one device per sound.
//
// Device rate: a scan of iso/CWG2DATA/SOUND/*.wav found 62 of 63 files at
// 11025 Hz mono 8-bit unsigned PCM, with one outlier (PLACE.WAV) at 22050 Hz
// mono 8-bit — an exact 2x ratio. The device opens once at the dominant rate
// (kDeviceSampleRate); any file at a different (integer-ratio) rate is
// resampled to match at load time (see resample()) so every voice's bytes
// line up 1:1 for mixChunk's elementwise sum.
//
// Resilience contract: constructible without SDL — the device is built
// lazily on the first successful play(). Two failure classes, two responses
// (unlike MusicPlayer's single stream, where any failure is fatal to the
// whole subsystem — here a bad sound shouldn't silence every other one):
//   - Per-file (missing/corrupt WAV, unsupported format, bad resample ratio):
//     logs once, skips that play() call, player stays enabled(). The bad
//     name is remembered (failedNames_) so a caller that retries the same
//     play() every frame doesn't spam stderr.
//   - Device (AudioOutput fails to open on the first play()): logs and
//     self-disables the whole player — MusicPlayer-style, since with no
//     device nothing can play regardless of file.
// Never throws out of play() or pump().
class SfxPlayer {
public:
    static constexpr int kDeviceSampleRate = 11025;
    static constexpr std::size_t kVoiceSlots = 4;

    explicit SfxPlayer(std::filesystem::path soundDir);
    ~SfxPlayer();
    SfxPlayer(const SfxPlayer&) = delete;
    SfxPlayer& operator=(const SfxPlayer&) = delete;

    void play(const std::string& wavName);  // fire-and-forget; no-op if disabled
    void pump();  // call once per frame: mix active voices into the device queue
    void setEnabled(bool on);
    bool enabled() const { return enabled_; }

    // Exposed for unit tests (pure arithmetic, no SDL):

    // Elementwise-sums up to kVoiceSlots 8-bit-unsigned PCM chunks into one
    // `chunkBytes`-long output. A chunk shorter than chunkBytes (a voice that
    // finishes mid-refill) contributes silence for the remainder. Summed in a
    // signed accumulator centered at 0 (byte-128) so N overlapping voices
    // don't compound each other's clamping, then re-centered and clamped to
    // 0..255 once at the end.
    static std::vector<uint8_t> mixChunk(std::size_t chunkBytes,
                                         const std::vector<std::vector<uint8_t>>& voiceChunks);

    // Index of a free slot, else (all kVoiceSlots busy) the slot with the
    // lowest age — RE av.md's 4-slot cache steals the oldest when full.
    static std::size_t chooseSlot(const std::array<bool, kVoiceSlots>& busy,
                                  const std::array<std::uint64_t, kVoiceSlots>& age);

    // Integer-ratio nearest-neighbor rate conversion: decimation (drop every
    // Nth-of-N sample) when downsampling, duplication when upsampling. Covers
    // the one corpus file whose rate doesn't already match kDeviceSampleRate.
    // Throws std::runtime_error if neither rate evenly divides the other.
    static std::vector<uint8_t> resample(const std::vector<uint8_t>& samples, int fromRate,
                                         int toRate);

private:
    // Logs a per-file failure once, remembers `wavName` in failedNames_ so
    // repeat play() calls for it stay silent, and returns (player stays
    // enabled() — see the class comment's two-tier resilience contract).
    void skipFile(const std::string& wavName, const std::string& reason);

    struct Voice {
        WavSound sound;
        std::size_t cursorBytes = 0;
        std::uint64_t age = 0;
        bool active() const { return cursorBytes < sound.samples.size(); }
    };

    std::filesystem::path dir_;
    std::array<Voice, kVoiceSlots> voices_;
    std::uint64_t nextAge_ = 0;
    std::unique_ptr<sdl::AudioOutput> out_;
    bool enabled_ = true;
    // Names that failed to load/decode/resample, so a caller that fires the
    // same play() every frame (e.g. while a state persists) doesn't re-log
    // the same failure every frame. Cleared on the off->on setEnabled() edge
    // so a genuine re-toggle (prefs re-apply) gets a clean retry.
    std::unordered_set<std::string> failedNames_;
};

}  // namespace cwg2
