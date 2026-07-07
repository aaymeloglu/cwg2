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
