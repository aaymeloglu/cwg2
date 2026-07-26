#include <catch2/catch_test_macros.hpp>

#include <filesystem>

#include "shell/music_player.h"

using namespace cwg2;

TEST_CASE("bytesPerSecond is rate * channels * bytes-per-sample") {
    WavSound w;
    w.sampleRate = 22050;
    w.channels = 2;
    w.bitsPerSample = 16;
    REQUIRE(MusicPlayer::bytesPerSecond(w) == 22050u * 2u * 2u);

    WavSound mono8;
    mono8.sampleRate = 11025;
    mono8.channels = 1;
    mono8.bitsPerSample = 8;
    REQUIRE(MusicPlayer::bytesPerSecond(mono8) == 11025u);
}

TEST_CASE("chunkSpan clamps to the buffer end and never overruns") {
    REQUIRE(MusicPlayer::chunkSpan(1000, 0, 256) == 256);
    REQUIRE(MusicPlayer::chunkSpan(1000, 900, 256) == 100);  // clipped at end
    REQUIRE(MusicPlayer::chunkSpan(1000, 1000, 256) == 0);   // at/past end
    REQUIRE(MusicPlayer::chunkSpan(1000, 1200, 256) == 0);   // past end
}

TEST_CASE("a missing music file self-disables without throwing (no SDL)") {
    // Point at a directory with no WAVs; play() must fail at file load — before
    // any audio device — log, and disable itself. No SDL_INIT_AUDIO here.
    MusicPlayer m(std::filesystem::temp_directory_path() / "cwg2-no-such-dir");
    REQUIRE(m.enabled());
    m.play("nope.wav");
    REQUIRE_FALSE(m.enabled());
    REQUIRE(m.playing().empty());
    // Once disabled, further play() calls stay no-ops.
    m.play("also-nope.wav");
    REQUIRE_FALSE(m.enabled());
    REQUIRE(m.playing().empty());
}

TEST_CASE("pump on an idle (never-played) player is a harmless no-op") {
    MusicPlayer m(std::filesystem::temp_directory_path());
    m.pump();  // no device, no sound — must not crash
    REQUIRE(m.playing().empty());
}

// --- nextPlaylistIndex (Stage 8 W1-D) --------------------------------------
// This test binary never calls SDL_Init(SDL_INIT_AUDIO) (sfx_player_test.cpp's
// own "no SDL_INIT_AUDIO" tests establish this), so a real AudioOutput always
// throws here — pump()'s actual advance path (which only runs once out_ is a
// successfully-opened device) can't be exercised end to end. nextPlaylistIndex
// is the exact search production uses (advancePlaylist()/playList() call it
// with the real loadAndOpen); these tests script LoadResult directly instead,
// with no real file and no device.

using LoadResult = MusicPlayer::LoadResult;

TEST_CASE("nextPlaylistIndex advances to the NEXT entry, not a re-loop of the same") {
    // [INV] Mutation target: an advance implementation that re-tries the
    // CURRENT index (a "re-loop" bug, exactly today's single-WAV wrap
    // behavior) would return 0 here instead of 1.
    const std::vector<std::string> list{"a.wav", "b.wav"};
    auto allOk = [](const std::string&) { return LoadResult::kOk; };
    const auto next = MusicPlayer::nextPlaylistIndex(list, /*currentIndex=*/0, allOk);
    REQUIRE(next.has_value());
    CHECK(*next == 1u);
}

TEST_CASE("nextPlaylistIndex wraps the list after the last entry") {
    // [INV] The last index (2 of 3) finishing must land back on entry 0, not
    // run off the end or return nullopt.
    const std::vector<std::string> list{"a.wav", "b.wav", "c.wav"};
    auto allOk = [](const std::string&) { return LoadResult::kOk; };
    const auto next = MusicPlayer::nextPlaylistIndex(list, /*currentIndex=*/2, allOk);
    REQUIRE(next.has_value());
    CHECK(*next == 0u);
}

TEST_CASE("nextPlaylistIndex starts at entry 0 on a fresh start (nullopt)") {
    const std::vector<std::string> list{"a.wav", "b.wav"};
    auto allOk = [](const std::string&) { return LoadResult::kOk; };
    const auto first = MusicPlayer::nextPlaylistIndex(list, std::nullopt, allOk);
    REQUIRE(first.has_value());
    CHECK(*first == 0u);
}

TEST_CASE("nextPlaylistIndex skips a missing entry in the list (resilience)") {
    // [INV resilience] A bad/missing file is an ordinary, recoverable event
    // for a LIST (unlike play()'s single stream) -- it's skipped in favor of
    // the next entry, not fatal to the whole player.
    const std::vector<std::string> list{"a.wav", "missing.wav", "c.wav"};
    auto tryLoad = [](const std::string& name) {
        return name == "missing.wav" ? LoadResult::kFileError : LoadResult::kOk;
    };
    // Entry 0 just finished -> search starts at 1 ("missing.wav", skipped),
    // lands on 2 ("c.wav").
    const auto next = MusicPlayer::nextPlaylistIndex(list, /*currentIndex=*/0, tryLoad);
    REQUIRE(next.has_value());
    CHECK(*next == 2u);
}

TEST_CASE("nextPlaylistIndex returns nullopt once every entry has failed to load") {
    const std::vector<std::string> list{"a.wav", "b.wav"};
    auto allMissing = [](const std::string&) { return LoadResult::kFileError; };
    CHECK_FALSE(MusicPlayer::nextPlaylistIndex(list, /*currentIndex=*/0, allMissing).has_value());
}

TEST_CASE("nextPlaylistIndex stops immediately on a device error, without trying later entries") {
    // A device failure isn't list-recoverable -- every entry shares the one
    // output device, so there's no point trying "b.wav" too. Fresh start
    // (nullopt) so the FIRST candidate tried is index 0 ("a.wav").
    const std::vector<std::string> list{"a.wav", "b.wav"};
    bool triedB = false;
    auto tryLoad = [&](const std::string& name) {
        if (name == "b.wav") triedB = true;
        return LoadResult::kDeviceError;
    };
    CHECK_FALSE(MusicPlayer::nextPlaylistIndex(list, std::nullopt, tryLoad).has_value());
    CHECK_FALSE(triedB);
}

// --- playList()/pump() integration (real loadAndOpen, no scripted results) --

TEST_CASE("playList with an empty list is a harmless no-op") {
    MusicPlayer m(std::filesystem::temp_directory_path());
    m.playList({});
    REQUIRE(m.enabled());
    REQUIRE(m.playlist().empty());
}

TEST_CASE("playList self-disables when every entry in the list fails to load (no SDL)") {
    // Integration-level, through the REAL playList()/loadAndOpen (not the
    // scripted nextPlaylistIndex above): a directory with no WAVs fails
    // every entry at file load, before any audio device is ever attempted --
    // the same "before any device" property the single-track test above
    // relies on to stay deterministic with no SDL_INIT_AUDIO.
    MusicPlayer m(std::filesystem::temp_directory_path() / "cwg2-no-such-dir");
    REQUIRE(m.enabled());
    m.playList({"a.wav", "b.wav"});
    REQUIRE_FALSE(m.enabled());
    REQUIRE(m.playlist().empty());
}
