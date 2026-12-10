#include "shell/music_player.h"

#include <algorithm>
#include <cstdio>
#include <exception>

#include "platform/audio_output.h"
#include "shell/audio_chunk.h"

namespace cwg2 {

MusicPlayer::MusicPlayer(std::filesystem::path musicDir)
    : dir_(std::move(musicDir)) {}

MusicPlayer::~MusicPlayer() = default;  // AudioOutput complete here

std::size_t MusicPlayer::bytesPerSecond(const WavSound& w) {
    return static_cast<std::size_t>(w.sampleRate) * w.channels *
           (w.bitsPerSample / 8);
}

MusicPlayer::LoadResult MusicPlayer::loadAndOpen(const std::string& wavName) {
    WavSound sound;
    try {
        sound = loadWav(dir_ / wavName);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "music: cannot load %s: %s\n", wavName.c_str(), e.what());
        return LoadResult::kFileError;
    }

    std::unique_ptr<sdl::AudioOutput> out;
    try {
        out = std::make_unique<sdl::AudioOutput>(sound.sampleRate, sound.channels,
                                                 sound.bitsPerSample);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "music: cannot open audio device for %s: %s\n",
                     wavName.c_str(), e.what());
        return LoadResult::kDeviceError;
    }

    sound_ = std::move(sound);
    out_ = std::move(out);
    playing_ = wavName;
    cursorBytes_ = 0;
    out_->pause(false);
    return LoadResult::kOk;
}

void MusicPlayer::play(const std::string& wavName) {
    if (!enabled_) return;
    clearPaused();
    // "Already playing it" only applies when NOT mid-playlist -- switching
    // from playlist mode to single-track play() of a name that happens to
    // match the currently-loaded entry is still a real mode change.
    if (out_ && playlist_.empty() && wavName == playing_) return;
    rememberPlaylist();
    playlist_.clear();
    playlistIndex_ = 0;

    if (loadAndOpen(wavName) != LoadResult::kOk) {
        std::fprintf(stderr, "music: disabling after failure to play %s\n", wavName.c_str());
        setEnabled(false);
        return;
    }
    pump();  // prime the queue so playback starts without a gap
}

std::optional<std::size_t> MusicPlayer::nextPlaylistIndex(
    const std::vector<std::string>& list, std::optional<std::size_t> currentIndex,
    const std::function<LoadResult(const std::string&)>& tryLoad) {
    if (list.empty()) return std::nullopt;
    std::size_t idx = currentIndex ? (*currentIndex + 1) % list.size() : 0;
    for (std::size_t tries = 0; tries < list.size(); ++tries) {
        const LoadResult r = tryLoad(list[idx]);
        if (r == LoadResult::kOk) return idx;
        if (r == LoadResult::kDeviceError) return std::nullopt;
        idx = (idx + 1) % list.size();  // kFileError: skip to the next entry
    }
    return std::nullopt;  // every entry failed to load
}

void MusicPlayer::advancePlaylist() {
    const auto next = nextPlaylistIndex(playlist_, playlistIndex_,
                                        [this](const std::string& name) { return loadAndOpen(name); });
    if (!next) {
        std::fprintf(stderr, "music: disabling -- playlist exhausted or device failed mid-list\n");
        setEnabled(false);
        return;
    }
    playlistIndex_ = *next;
}

void MusicPlayer::playList(const std::vector<std::string>& tracks) {
    if (!enabled_) return;
    clearPaused();
    if (tracks.empty()) return;  // nothing to play; defensive no-op
    if (!playlist_.empty() && tracks == playlist_) return;  // already running this list

    rememberPlaylist();
    playlist_ = tracks;
    const auto left = resumeIndex_.find(tracks);
    const std::optional<std::size_t> from =
        left == resumeIndex_.end() ? std::nullopt : std::optional<std::size_t>(left->second);
    const auto first = nextPlaylistIndex(playlist_, from,
                                         [this](const std::string& name) { return loadAndOpen(name); });
    if (!first) {
        std::fprintf(stderr, "music: disabling -- no entry in the playlist could be played\n");
        playlist_.clear();  // never started, so nothing to remember
        setEnabled(false);
        return;
    }
    playlistIndex_ = *first;
    if (out_) pump();  // prime the queue, same as play()
}

void MusicPlayer::continueWithList(const std::vector<std::string>& tracks) {
    if (playlist_.empty() || tracks.size() != playlist_.size()) {
        playList(tracks);
        return;
    }
    // No enabled_ test: a disabled player has no list (setEnabled(false) stops), so it took playList above.
    if (tracks == playlist_) return;
    sharedIndexLists_.insert(playlist_);
    sharedIndexLists_.insert(tracks);
    rememberPlaylist();
    playlist_ = tracks;  // playlistIndex_ and the entry playing stay; advancePlaylist reads the new list
}

void MusicPlayer::rememberPlaylist() {
    if (playlist_.empty()) return;
    resumeIndex_[playlist_] = playlistIndex_;
    // 004aff50's one counter (004fbb20): the lists continueWithList has swapped between are left together.
    if (sharedIndexLists_.count(playlist_))
        for (const auto& list : sharedIndexLists_) resumeIndex_[list] = playlistIndex_;
}

void MusicPlayer::stop() {
    rememberPlaylist();
    out_.reset();  // destroys the device outright -- no need to un-pause it first
    playing_.clear();
    cursorBytes_ = 0;
    playlist_.clear();
    playlistIndex_ = 0;
    paused_ = false;
}

void MusicPlayer::setEnabled(bool on) {
    enabled_ = on;
    if (!on) stop();
}

void MusicPlayer::pause() {
    if (playing_.empty()) return;  // nothing to pause -- no-op
    paused_ = true;
    if (out_) out_->pause(true);
}

void MusicPlayer::resume() {
    if (!paused_) return;  // no-op: nothing was paused
    paused_ = false;
    if (out_) out_->pause(false);
}

void MusicPlayer::clearPaused() {
    if (!paused_) return;
    paused_ = false;
    if (out_) out_->pause(false);
}

void MusicPlayer::pump() {
    if (!enabled_ || !out_ || paused_ || sound_.samples.empty()) return;

    // Recomputes total/frame/chunk every iteration rather than once up
    // front: a playlist advance (below) swaps sound_ out from under this
    // loop mid-call, and a single pump() (target ~1s queued) can walk
    // through several short entries -- e.g. MUSIC.TXT's own Silence.wav
    // pauses -- in one call.
    for (;;) {
        const std::size_t target = bytesPerSecond(sound_);  // keep ~1s queued
        if (out_->queuedBytes() >= target) return;

        const std::size_t total = sound_.samples.size();
        if (cursorBytes_ >= total) {
            if (!playlist_.empty()) {
                advancePlaylist();
                if (!enabled_ || !out_ || sound_.samples.empty()) return;
                continue;  // sound_/total/out_ all changed; re-check from the top
            }
            cursorBytes_ = 0;  // single-track: loop back to the start
        }

        const std::size_t frame =
            std::max<std::size_t>(1, static_cast<std::size_t>(sound_.channels) *
                                         (sound_.bitsPerSample / 8));
        // ~250ms refills, rounded down to a whole sample frame so a queue
        // never splits a sample (which would click at the loop/track wrap).
        std::size_t chunk = (target / 4 / frame) * frame;
        if (chunk == 0) chunk = frame;

        const std::size_t span = audioChunkSpan(total, cursorBytes_, chunk);
        out_->queue(sound_.samples.data() + cursorBytes_, span);
        cursorBytes_ += span;
    }
}

}  // namespace cwg2
