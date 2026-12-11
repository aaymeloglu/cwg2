#include "shell/sfx_player.h"

#include <algorithm>
#include <cstdio>
#include <exception>

#include "gamedata/resolve_sibling.h"
#include "platform/audio_output.h"
#include "shell/audio_chunk.h"

namespace cwg2 {

SfxPlayer::SfxPlayer(std::filesystem::path soundDir) : dir_(std::move(soundDir)) {}

SfxPlayer::~SfxPlayer() = default;  // AudioOutput complete here

std::vector<uint8_t> SfxPlayer::mixChunk(std::size_t chunkBytes,
                                         const std::vector<std::vector<uint8_t>>& voiceChunks) {
    std::vector<int> acc(chunkBytes, 0);  // signed domain, centered at 0 (byte-128)
    for (const auto& v : voiceChunks) {
        const std::size_t n = std::min(chunkBytes, v.size());
        for (std::size_t i = 0; i < n; ++i) acc[i] += static_cast<int>(v[i]) - 128;
        // bytes beyond n: a voice that finished mid-chunk contributes silence (+0)
    }
    std::vector<uint8_t> out(chunkBytes);
    for (std::size_t i = 0; i < chunkBytes; ++i)
        out[i] = static_cast<uint8_t>(std::clamp(acc[i] + 128, 0, 255));
    return out;
}

std::size_t SfxPlayer::chooseSlot(const std::array<bool, kVoiceSlots>& busy,
                                  const std::array<std::uint64_t, kVoiceSlots>& age) {
    for (std::size_t i = 0; i < kVoiceSlots; ++i)
        if (!busy[i]) return i;
    std::size_t oldest = 0;
    for (std::size_t i = 1; i < kVoiceSlots; ++i)
        if (age[i] < age[oldest]) oldest = i;
    return oldest;
}

std::vector<uint8_t> SfxPlayer::resample(const std::vector<uint8_t>& samples, int fromRate,
                                         int toRate) {
    if (fromRate == toRate) return samples;
    if (fromRate <= 0 || toRate <= 0)
        throw std::runtime_error("resample: non-positive rate " + std::to_string(fromRate) +
                                 "->" + std::to_string(toRate));

    if (fromRate > toRate) {
        if (fromRate % toRate != 0)
            throw std::runtime_error("resample: non-integer downsample ratio " +
                                     std::to_string(fromRate) + "/" + std::to_string(toRate));
        const std::size_t factor = static_cast<std::size_t>(fromRate / toRate);
        std::vector<uint8_t> out;
        out.reserve(samples.size() / factor + 1);
        for (std::size_t i = 0; i < samples.size(); i += factor) out.push_back(samples[i]);
        return out;
    }

    if (toRate % fromRate != 0)
        throw std::runtime_error("resample: non-integer upsample ratio " +
                                 std::to_string(toRate) + "/" + std::to_string(fromRate));
    const std::size_t factor = static_cast<std::size_t>(toRate / fromRate);
    std::vector<uint8_t> out;
    out.reserve(samples.size() * factor);
    for (const uint8_t s : samples)
        for (std::size_t i = 0; i < factor; ++i) out.push_back(s);
    return out;
}

void SfxPlayer::setEnabled(bool on) {
    // Clear failedNames_ only on the off->on edge, not on every call with
    // on==true: a prefs-apply path may call setEnabled(true) unconditionally
    // on every Confirm (even when already enabled), and an unconditional
    // clear would re-arm stderr logging for every already-known-bad name on
    // each such call.
    if (on && !enabled_) failedNames_.clear();
    enabled_ = on;
    if (!on) {
        out_.reset();
        stopAll();
    }
}

void SfxPlayer::skipFile(const std::string& wavName, const std::string& reason) {
    // play() checks failedNames_ before ever calling this, so each name logs
    // exactly once per enable cycle.
    std::fprintf(stderr, "sfx: %s: %s — skipped\n", wavName.c_str(), reason.c_str());
    failedNames_.insert(wavName);
}

std::optional<WavSound> SfxPlayer::load(const std::string& wavName) {
    if (!enabled_) return std::nullopt;
    if (failedNames_.count(wavName)) return std::nullopt;  // already logged; stay quiet on repeats

    WavSound sound;
    try {
        sound = loadWav(resolveSiblingCaseInsensitive(dir_, wavName));
    } catch (const std::exception& e) {
        skipFile(wavName, e.what());
        return std::nullopt;
    }

    // The corpus (iso/CWG2DATA/SOUND/*.wav) is entirely mono 8-bit unsigned
    // PCM; mixChunk's signed-domain math assumes an 8-bit center and one byte
    // per sample. Nothing shipped needs more, so reject rather than mix
    // garbage if that ever changes.
    if (sound.bitsPerSample != 8 || sound.channels != 1) {
        skipFile(wavName, std::to_string(sound.bitsPerSample) + "-bit/" +
                              std::to_string(sound.channels) +
                              "-channel (only 8-bit mono supported)");
        return std::nullopt;
    }

    if (sound.sampleRate != kDeviceSampleRate) {
        try {
            sound.samples = resample(sound.samples, sound.sampleRate, kDeviceSampleRate);
        } catch (const std::exception& e) {
            skipFile(wavName, e.what());
            return std::nullopt;
        }
        sound.sampleRate = kDeviceSampleRate;
    }

    // Device failure, unlike everything above, is not this file's fault and
    // no other file would fare any better — self-disable the whole player
    // (MusicPlayer's contract) rather than skip just this one play().
    if (!out_) {
        try {
            out_ = std::make_unique<sdl::AudioOutput>(kDeviceSampleRate, /*channels=*/1,
                                                      /*bitsPerSample=*/8);
        } catch (const std::exception& e) {
            std::fprintf(stderr, "sfx: cannot open audio device: %s — sfx disabled\n", e.what());
            setEnabled(false);
            return std::nullopt;
        }
        out_->pause(false);
    }
    return sound;
}

void SfxPlayer::start(const std::string& wavName, WavSound sound, bool loop, std::size_t loopBudgetBytes) {
    stop(wavName);  // 004af510 4af545: 004af5f0 before the slot is taken
    std::array<bool, kVoiceSlots> busy{};
    std::array<std::uint64_t, kVoiceSlots> age{};
    for (std::size_t i = 0; i < kVoiceSlots; ++i) {
        busy[i] = voices_[i].active();
        age[i] = voices_[i].age;
    }
    Voice& v = voices_[chooseSlot(busy, age)];
    v.name = wavName;
    v.sound = std::move(sound);
    v.cursorBytes = 0;
    v.age = nextAge_++;
    v.loop = loop;
    v.loopBudgetBytes = loopBudgetBytes;
}

void SfxPlayer::play(const std::string& wavName) {
    if (std::optional<WavSound> sound = load(wavName)) start(wavName, std::move(*sound), false, 0);
}

void SfxPlayer::playLooped(const std::string& wavName, std::optional<double> maxSeconds) {
    std::optional<WavSound> sound = load(wavName);
    if (!sound) return;
    const std::size_t budget =
        maxSeconds ? static_cast<std::size_t>(std::max(0.0, *maxSeconds) * kDeviceSampleRate) : kUnbounded;
    start(wavName, std::move(*sound), true, budget);
}

void SfxPlayer::stop(const std::string& wavName) {
    for (Voice& v : voices_)
        if (v.name == wavName) v = Voice{};
}

void SfxPlayer::stopAll() {
    for (Voice& v : voices_) v = Voice{};
    // AIL_end_sample is immediate; up to ~0.1 s of mixed audio (pump's window) would still sound from the
    // device queue, so it is dropped too. Only here: the queue is one mix of every voice, so the per-name
    // stop() cannot clear it without cutting the other voices; it leaves that tail to play out.
    if (out_) out_->clearQueued();
}

std::vector<uint8_t> SfxPlayer::takeLooped(const std::vector<uint8_t>& samples, std::size_t& cursor,
                                           std::size_t& budgetBytes, std::size_t chunkBytes) {
    std::vector<uint8_t> out;
    if (samples.empty()) return out;
    const std::size_t n = std::min(chunkBytes, budgetBytes);
    out.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
        cursor %= samples.size();
        out.push_back(samples[cursor++]);
    }
    cursor %= samples.size();
    if (budgetBytes != kUnbounded) budgetBytes -= n;
    return out;
}

void SfxPlayer::pump() {
    if (!enabled_ || !out_) return;

    // Unlike MusicPlayer's ~1s loop-ahead buffer (fine for a continuous
    // stream), a freshly play()'d voice only becomes audible once whatever is
    // already queued finishes draining — so this keeps a much shorter
    // ~100ms window queued, refilled in ~50ms chunks, to keep one-shot SFX
    // responsive.
    const std::size_t target = kDeviceSampleRate / 10;  // 1 byte/sample, 8-bit mono
    std::size_t chunk = target / 2;
    if (chunk == 0) chunk = 1;

    while (out_->queuedBytes() < target) {
        std::vector<std::vector<uint8_t>> voiceChunks;
        bool anyActive = false;
        for (auto& v : voices_) {
            if (!v.active()) continue;
            anyActive = true;
            if (v.loop) {
                voiceChunks.push_back(takeLooped(v.sound.samples, v.cursorBytes, v.loopBudgetBytes, chunk));
                continue;
            }
            const std::size_t total = v.sound.samples.size();
            const std::size_t span = audioChunkSpan(total, v.cursorBytes, chunk);
            voiceChunks.emplace_back(v.sound.samples.begin() + static_cast<std::ptrdiff_t>(v.cursorBytes),
                                     v.sound.samples.begin() +
                                         static_cast<std::ptrdiff_t>(v.cursorBytes + span));
            v.cursorBytes += span;
        }
        if (!anyActive) break;  // nothing left to play; don't queue silence forever
        const auto mixed = mixChunk(chunk, voiceChunks);
        out_->queue(mixed.data(), mixed.size());
    }
}

}  // namespace cwg2
