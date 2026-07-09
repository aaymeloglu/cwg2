#include "shell/music_player.h"

#include <algorithm>
#include <cstdio>
#include <exception>

#include "platform/audio_output.h"

namespace cwg2 {

MusicPlayer::MusicPlayer(std::filesystem::path musicDir)
    : dir_(std::move(musicDir)) {}

MusicPlayer::~MusicPlayer() = default;  // AudioOutput complete here

std::size_t MusicPlayer::bytesPerSecond(const WavSound& w) {
    return static_cast<std::size_t>(w.sampleRate) * w.channels *
           (w.bitsPerSample / 8);
}

std::size_t MusicPlayer::chunkSpan(std::size_t total, std::size_t cursor,
                                   std::size_t maxChunk) {
    if (cursor >= total) return 0;
    return std::min(maxChunk, total - cursor);
}

void MusicPlayer::play(const std::string& wavName) {
    if (!enabled_) return;
    if (out_ && wavName == playing_) return;  // already playing it

    WavSound sound;
    try {
        sound = loadWav(dir_ / wavName);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "music: cannot load %s: %s — music disabled\n",
                     wavName.c_str(), e.what());
        setEnabled(false);
        return;
    }

    std::unique_ptr<sdl::AudioOutput> out;
    try {
        out = std::make_unique<sdl::AudioOutput>(sound.sampleRate, sound.channels,
                                                 sound.bitsPerSample);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "music: cannot open audio device for %s: %s — "
                             "music disabled\n",
                     wavName.c_str(), e.what());
        setEnabled(false);
        return;
    }

    sound_ = std::move(sound);
    out_ = std::move(out);
    playing_ = wavName;
    cursorBytes_ = 0;
    out_->pause(false);
    pump();  // prime the queue so playback starts without a gap
}

void MusicPlayer::stop() {
    out_.reset();
    playing_.clear();
    cursorBytes_ = 0;
}

void MusicPlayer::setEnabled(bool on) {
    enabled_ = on;
    if (!on) stop();
}

void MusicPlayer::pump() {
    if (!enabled_ || !out_ || sound_.samples.empty()) return;

    const std::size_t total = sound_.samples.size();
    const std::size_t frame =
        std::max<std::size_t>(1, static_cast<std::size_t>(sound_.channels) *
                                     (sound_.bitsPerSample / 8));
    const std::size_t target = bytesPerSecond(sound_);  // keep ~1s queued
    // ~250ms refills, rounded down to a whole sample frame so a queue never
    // splits a sample (which would click at the loop wrap).
    std::size_t chunk = (target / 4 / frame) * frame;
    if (chunk == 0) chunk = frame;

    while (out_->queuedBytes() < target) {
        if (cursorBytes_ >= total) cursorBytes_ = 0;  // loop back to the start
        const std::size_t span = chunkSpan(total, cursorBytes_, chunk);
        out_->queue(sound_.samples.data() + cursorBytes_, span);
        cursorBytes_ += span;
    }
}

}  // namespace cwg2
