#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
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

    // 004af510 with loop count 1: ends `wavName`'s voices first (004af510's own 004af5f0 call, 4af545), so a
    // restart cuts the earlier copy off. Fire-and-forget; no-op if disabled.
    void play(const std::string& wavName);
    // 004af510 with loop count 0 (AIL_set_sample_loop_count: repeat until ended), the executor's walk voice
    // (0045c1e0 45c3e8): ends `wavName`'s voices first, as play() does, then repeats it until stop(wavName),
    // or for at most `maxSeconds` when given.
    void playLooped(const std::string& wavName, std::optional<double> maxSeconds = std::nullopt);
    // 004af5f0: ends every voice playing `wavName`; up to ~0.1 s already mixed into the device queue still
    // plays out (stopAll clears it; a per-name clear would cut the other voices too). Port bound: the original keys slots by SOUNDFX row id; the
    // port keys them by filename, so rows sharing a file (21 files do, e.g. HQ_Mv.wav for 2001..2004) count as
    // one here, and a start of one cuts a copy of another.
    void stop(const std::string& wavName);
    // 004af7b0 -> 004af630 (audio_StopSfxAll): ends every voice and drops the device's queued audio.
    // video_EnterVideoMode (00403aa0) calls it as a clip queue starts (403d37).
    void stopAll();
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

    // One pump chunk of a looping voice: up to `chunkBytes` (and at most `budgetBytes`) from `cursor`,
    // wrapping to the start of `samples`. Advances `cursor` (mod size) and, unless it is kUnbounded,
    // spends `budgetBytes`. Empty for empty samples or a spent budget.
    static constexpr std::size_t kUnbounded = static_cast<std::size_t>(-1);
    static std::vector<uint8_t> takeLooped(const std::vector<uint8_t>& samples, std::size_t& cursor,
                                           std::size_t& budgetBytes, std::size_t chunkBytes);

    // Test seams, no device needed: start a decoded voice directly (play()'s slot step, stop-first
    // included), and ask whether, or how many, voices of that name are still playing.
    void startForTest(const std::string& wavName, std::vector<uint8_t> samples, bool loop) {
        WavSound sound;
        sound.samples = std::move(samples);
        start(wavName, std::move(sound), loop, loop ? kUnbounded : 0);
    }
    bool activeForTest(const std::string& wavName) const { return activeCountForTest(wavName) > 0; }
    int activeCountForTest(const std::string& wavName) const {
        int n = 0;
        for (const Voice& v : voices_)
            if (v.name == wavName && v.active()) ++n;
        return n;
    }

private:
    // Logs a per-file failure once, remembers `wavName` in failedNames_ so
    // repeat play() calls for it stay silent, and returns (player stays
    // enabled() — see the class comment's two-tier resilience contract).
    void skipFile(const std::string& wavName, const std::string& reason);
    // play()'s load/convert/device steps: the decoded sound, or nullopt (logged; skipped or disabled).
    std::optional<WavSound> load(const std::string& wavName);
    // The slot step of 004af510, shared by play() and playLooped(): ends `wavName`'s voices (004af5f0), then
    // takes a free slot or steals the oldest. The original stops before its load; a voice of a name exists
    // here only after that name loaded, so stopping after the load ends the same voices.
    void start(const std::string& wavName, WavSound sound, bool loop, std::size_t loopBudgetBytes);

    struct Voice {
        std::string name;
        WavSound sound;
        std::size_t cursorBytes = 0;
        std::uint64_t age = 0;
        bool loop = false;
        std::size_t loopBudgetBytes = 0;  // a looping voice's bytes left, or kUnbounded
        bool active() const {
            return loop ? loopBudgetBytes > 0 && !sound.samples.empty() : cursorBytes < sound.samples.size();
        }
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
