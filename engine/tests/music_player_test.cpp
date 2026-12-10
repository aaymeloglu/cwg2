#include <catch2/catch_test_macros.hpp>

#include <filesystem>

#include "shell/audio_chunk.h"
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

TEST_CASE("audioChunkSpan clamps to the buffer end and never overruns") {
    REQUIRE(audioChunkSpan(1000, 0, 256) == 256);
    REQUIRE(audioChunkSpan(1000, 900, 256) == 100);  // clipped at end
    REQUIRE(audioChunkSpan(1000, 1000, 256) == 0);   // at/past end
    REQUIRE(audioChunkSpan(1000, 1200, 256) == 0);   // past end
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

// --- pause()/resume() (Stage 8 W2-C) ---------------------------------------
// Fixes the clip-seam bug where main.cpp's ctx.playClip used to stop() then
// replay via play()/playList(), which RESTARTS the track at byte 0 (play())
// or the list at entry 0 (playList()) -- with combat clips firing on most
// attacks and every battle music list a multi-tune playList(), that collapsed
// the first track into an infinite loop for the rest of the half (the
// owner's own root-cause report). pause()/resume() must leave
// cursorBytes_/playlistIndex_ untouched instead. This test binary never
// calls SDL_Init(SDL_INIT_AUDIO) (this file's own citation above), so no real
// play()/playList() call here ever reaches a successfully-opened device --
// seedPlaybackStateForTest (music_player.h) drives cursorBytes_/
// playlistIndex_ to a nonzero value directly, the same "ForTest" seed idiom
// nextPlaylistIndex's own sibling tests use for LoadResult scripting.

TEST_CASE("pause() preserves the playlist index and byte cursor; resume() continues the "
          "SAME track at the SAME cursor") {
    MusicPlayer m(std::filesystem::temp_directory_path());
    m.seedPlaybackStateForTest("b.wav", {"a.wav", "b.wav", "c.wav"}, /*playlistIndex=*/1,
                               /*cursorBytes=*/777);

    m.pause();
    CHECK(m.paused());
    CHECK(m.playing() == "b.wav");            // unchanged while paused
    CHECK(m.playlistIndexForTest() == 1u);    // unchanged while paused
    CHECK(m.cursorBytesForTest() == 777u);    // unchanged while paused

    m.resume();
    CHECK_FALSE(m.paused());
    // [INV] Mutation target (a): a resume() that restarts the cursor at 0
    // instead of continuing from the saved byte would fail this line.
    CHECK(m.cursorBytesForTest() == 777u);
    // [INV] Mutation target (b): a resume() that restarts the LIST at entry
    // 0 instead of continuing from the saved index would fail this line.
    CHECK(m.playlistIndexForTest() == 1u);
    CHECK(m.playing() == "b.wav");
}

TEST_CASE("pause()/resume() around a playlist's LAST entry doesn't skip or repeat an entry") {
    // [INV] Entry 2 of 3 is the boundary where an ADVANCE would normally
    // wrap back to 0 (nextPlaylistIndex's own wrap test above) -- pausing
    // and resuming here must land back on entry 2 unchanged, neither
    // performing that wrap early nor skipping ahead to a different entry.
    MusicPlayer m(std::filesystem::temp_directory_path());
    m.seedPlaybackStateForTest("c.wav", {"a.wav", "b.wav", "c.wav"}, /*playlistIndex=*/2,
                               /*cursorBytes=*/42);
    m.pause();
    m.resume();
    CHECK(m.playlistIndexForTest() == 2u);
    CHECK(m.cursorBytesForTest() == 42u);
    CHECK(m.playing() == "c.wav");
}

TEST_CASE("pause()/resume() on a single-track (non-playlist) play preserves the cursor") {
    MusicPlayer m(std::filesystem::temp_directory_path());
    m.seedPlaybackStateForTest("solo.wav", /*playlist=*/{}, /*playlistIndex=*/0,
                               /*cursorBytes=*/12345);
    m.pause();
    CHECK(m.paused());
    m.resume();
    CHECK_FALSE(m.paused());
    CHECK(m.cursorBytesForTest() == 12345u);
    CHECK(m.playing() == "solo.wav");
    CHECK(m.playlist().empty());
}

TEST_CASE("pause() on an idle player (nothing playing) is a no-op") {
    MusicPlayer m(std::filesystem::temp_directory_path());
    REQUIRE(m.playing().empty());
    m.pause();
    CHECK_FALSE(m.paused());
}

TEST_CASE("resume() without a prior pause() is a no-op") {
    MusicPlayer m(std::filesystem::temp_directory_path());
    m.seedPlaybackStateForTest("a.wav", {}, 0, /*cursorBytes=*/55);
    m.resume();  // never paused
    CHECK_FALSE(m.paused());
    CHECK(m.cursorBytesForTest() == 55u);  // untouched
}

TEST_CASE("stop() clears paused state") {
    MusicPlayer m(std::filesystem::temp_directory_path());
    m.seedPlaybackStateForTest("a.wav", {}, 0, /*cursorBytes=*/100);
    m.pause();
    REQUIRE(m.paused());
    m.stop();
    CHECK_FALSE(m.paused());
    CHECK(m.playing().empty());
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

TEST_CASE("Stage 46: a list keeps the index it was left at, so the battle's tunes go on after an overlay's own "
          "tune (004aff50's counter carries over within one list)") {
    const std::vector<std::string> battle{"BATLHYMN.WAV", "SILENCE.WAV", "BATLCRY.WAV"};
    const std::vector<std::string> armory{"INTMUSIC.WAV", "BATLCRY.WAV"};
    MusicPlayer m(std::filesystem::temp_directory_path() / "cwg2-no-such-dir");
    CHECK_FALSE(m.resumeIndexForTest(battle));

    m.seedPlaybackStateForTest("BATLCRY.WAV", battle, 2, 0);
    m.play("TAPS.WAV");  // a single tune (fails here, after the list is left)
    CHECK(m.resumeIndexForTest(battle) == 2);

    MusicPlayer s(std::filesystem::temp_directory_path() / "cwg2-no-such-dir");
    s.seedPlaybackStateForTest("SILENCE.WAV", battle, 1, 0);
    s.stop();
    CHECK(s.resumeIndexForTest(battle) == 1);

    MusicPlayer l(std::filesystem::temp_directory_path() / "cwg2-no-such-dir");
    l.seedPlaybackStateForTest("BATLHYMN.WAV", battle, 0, 0);
    l.playList(armory);  // another list (fails here: never started, so not remembered)
    CHECK(l.resumeIndexForTest(battle) == 0);
    CHECK_FALSE(l.resumeIndexForTest(armory));

    // The restart point is the entry after the one left (nextPlaylistIndex from it). On MUSIC.TXT's
    // Union scroll row (id 15) a tent visit during the first tune resumes on its Silence entry, as the
    // original's one bump on re-entering the battle does.
    const std::vector<std::string> union15{"BATLHYMN.WAV", "SILENCE.WAV", "BATLCRY.WAV",
                                           "SILENCE.WAV",  "JOHNY.WAV",   "SILENCE.WAV"};
    const auto ok = [](const std::string&) { return MusicPlayer::LoadResult::kOk; };
    CHECK(MusicPlayer::nextPlaylistIndex(union15, std::size_t{0}, ok) == 1u);
    CHECK(MusicPlayer::nextPlaylistIndex(union15, std::size_t{5}, ok) == 0u);
}

TEST_CASE("#159: continueWithList swaps a same-shape list without cutting the playing entry; the next advance "
          "reads the new list (004afef0 re-asks the id at a tune's end, 004aff50's one counter)",
          "[stage48]") {
    const std::vector<std::string> rebel{"DIXIE.WAV", "SILENCE.WAV", "BONN.WAV"};
    const std::vector<std::string> unionList{"BATLHYMN.WAV", "SILENCE.WAV", "BATLCRY.WAV"};
    MusicPlayer m(std::filesystem::temp_directory_path() / "cwg2-no-such-dir");
    m.seedPlaybackStateForTest("BONN.WAV", rebel, /*playlistIndex=*/2, /*cursorBytes=*/321);
    m.continueWithList(unionList);
    CHECK(m.enabled());
    CHECK(m.playlist() == unionList);
    CHECK(m.playing() == "BONN.WAV");  // the tune in progress plays on
    CHECK(m.playlistIndexForTest() == 2u);
    CHECK(m.cursorBytesForTest() == 321u);
    CHECK(m.resumeIndexForTest(rebel) == 2);  // the list left is remembered, as playList does

    m.continueWithList(unionList);  // the same list: nothing changes
    CHECK(m.playlistIndexForTest() == 2u);

    // Another shape is a new id: playList, which fails here (no files) and disables.
    m.continueWithList({"NIGHT.WAV"});
    CHECK_FALSE(m.enabled());

    // Outside playlist mode too.
    MusicPlayer single(std::filesystem::temp_directory_path() / "cwg2-no-such-dir");
    single.seedPlaybackStateForTest("TAPS.WAV", {}, 0, 0);
    single.continueWithList(unionList);
    CHECK_FALSE(single.enabled());
}

TEST_CASE("#159: the two day families share one index across the night, as 004aff50's one counter 004fbb20 does "
          "(night, id 0xe, is one tune and does not bump it)",
          "[stage48]") {
    // MUSIC.TXT ids 16 (Rebel) and 15 (Union).
    const std::vector<std::string> rebel{"DIXIE.WAV", "SILENCE.WAV", "BONN.WAV", "SILENCE.WAV", "TRAMP.WAV", "SILENCE.WAV"};
    const std::vector<std::string> unionList{"BATLHYMN.WAV", "SILENCE.WAV", "BATLCRY.WAV",
                                             "SILENCE.WAV",  "JOHNY.WAV",   "SILENCE.WAV"};
    MusicPlayer m(std::filesystem::temp_directory_path() / "cwg2-no-such-dir");
    // Hotseat: the Rebels hand over at index 2; the Union's family plays on to index 4.
    m.seedPlaybackStateForTest("BONN.WAV", rebel, 2, 0);
    m.continueWithList(unionList);
    m.seedPlaybackStateForTest("JOHNY.WAV", unionList, 4, 0);
    // Night: a one-tune list (fails here, after the day list is left).
    m.playList({"NIGHT.WAV"});
    // Dawn re-picks the Rebels at the entry after 4: index 5 (Silence), then DIXIE. Not 3 (from the stale 2).
    CHECK(m.resumeIndexForTest(unionList) == 4);
    CHECK(m.resumeIndexForTest(rebel) == 4);
    const auto ok = [](const std::string&) { return MusicPlayer::LoadResult::kOk; };
    CHECK(MusicPlayer::nextPlaylistIndex(rebel, m.resumeIndexForTest(rebel), ok) == 5u);
}
