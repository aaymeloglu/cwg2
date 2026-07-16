#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <filesystem>
#include <vector>

#include "shell/sfx_player.h"

using namespace cwg2;

TEST_CASE("mixChunk sums two 8-bit voices in the signed domain, clamped") {
    // [INV] naive unsigned summing doubles the 128 center (128+128=256 before
    // any signal is added); mixed as (a-128)+(b-128)+128, then clamped 0..255.
    const std::vector<uint8_t> voiceA = {128, 200, 0};  // silence, near-max, min
    const std::vector<uint8_t> voiceB = {128, 200, 0};
    const auto mixed = SfxPlayer::mixChunk(3, {voiceA, voiceB});
    REQUIRE(mixed[0] == 128);  // silence + silence = silence
    REQUIRE(mixed[1] == 255);  // [INV] 200+200-128=272, clamped to 255
    REQUIRE(mixed[2] == 0);    // [INV] 0+0-128=-128, clamped to 0
}

TEST_CASE("mixChunk treats a voice that finishes mid-chunk as silence for the rest") {
    const std::vector<uint8_t> longVoice = {200, 200, 200};
    const std::vector<uint8_t> shortVoice = {200};  // finishes after 1 byte
    const auto mixed = SfxPlayer::mixChunk(3, {longVoice, shortVoice});
    REQUIRE(mixed[0] == 255);  // [INV] 200+200-128=272, clamped
    REQUIRE(mixed[1] == 200);  // [INV] finished voice contributes silence: 200 + 0 unchanged
    REQUIRE(mixed[2] == 200);  // [INV] same
}

TEST_CASE("mixChunk with no voices is pure silence") {
    const auto mixed = SfxPlayer::mixChunk(4, {});
    REQUIRE(mixed == std::vector<uint8_t>{128, 128, 128, 128});  // [INV] no signal in -> center out
}

TEST_CASE("chooseSlot picks the first free slot before stealing anything") {
    const std::array<bool, SfxPlayer::kVoiceSlots> busy = {true, false, true, true};
    const std::array<std::uint64_t, SfxPlayer::kVoiceSlots> age = {5, 0, 7, 9};
    REQUIRE(SfxPlayer::chooseSlot(busy, age) == 1);  // [INV] a free slot is always preferred over stealing
}

TEST_CASE("chooseSlot steals the oldest slot when all four are busy") {
    const std::array<bool, SfxPlayer::kVoiceSlots> busy = {true, true, true, true};
    const std::array<std::uint64_t, SfxPlayer::kVoiceSlots> age = {5, 2, 9, 7};  // slot 1 is oldest
    // [RE av.md "Cached SFX"] Sound.c caches SFX in 4 g_SampleSlots (00516c40);
    // the port models that as a 4-voice mixer that steals the oldest once full.
    REQUIRE(SfxPlayer::chooseSlot(busy, age) == 1);
}

TEST_CASE("resample decimates by an integer downsample ratio") {
    // [RE corpus scan, iso/CWG2DATA/SOUND/*.wav] 62/63 files are 11025 Hz mono
    // 8-bit; the one outlier (PLACE.WAV) is 22050 Hz -- an exact 2x ratio, so
    // decimation (drop every other sample) needs no filtering.
    const std::vector<uint8_t> in = {10, 20, 30, 40, 50, 60};
    const auto out = SfxPlayer::resample(in, 22050, 11025);
    REQUIRE(out == std::vector<uint8_t>{10, 30, 50});
}

TEST_CASE("resample duplicates by an integer upsample ratio") {
    const std::vector<uint8_t> in = {10, 20, 30};
    const auto out = SfxPlayer::resample(in, 11025, 22050);
    REQUIRE(out == std::vector<uint8_t>{10, 10, 20, 20, 30, 30});  // [INV] symmetric with decimation
}

TEST_CASE("resample is identity when rates already match") {
    const std::vector<uint8_t> in = {1, 2, 3};
    REQUIRE(SfxPlayer::resample(in, 11025, 11025) == in);  // [INV] no-op fast path
}

TEST_CASE("a missing sfx file self-disables without throwing (no SDL)") {
    // [INV resilience contract] mirrors MusicPlayer's contract
    // (music_player_test.cpp): play() must fail at file load -- before any
    // audio device -- log, and disable itself. No SDL_INIT_AUDIO here.
    SfxPlayer s(std::filesystem::temp_directory_path() / "cwg2-no-such-sound-dir");
    REQUIRE(s.enabled());
    s.play("nope.wav");
    REQUIRE_FALSE(s.enabled());
    // Once disabled, further play() calls stay no-ops.
    s.play("also-nope.wav");
    REQUIRE_FALSE(s.enabled());
}

TEST_CASE("pump on an idle (never-played) SfxPlayer is a harmless no-op") {
    SfxPlayer s(std::filesystem::temp_directory_path());
    s.pump();  // [INV] no device, no voices -- must not crash
    REQUIRE(s.enabled());
}

TEST_CASE("pump on a disabled player stays a no-op end to end (no SDL)") {
    // [INV resilience contract] integration-lite: missing file -> disabled ->
    // pump() still safe with no device ever built, exercising play()+pump()
    // together against a temp dir, the same shape as music_player_test's
    // "pump on an idle player" case.
    SfxPlayer s(std::filesystem::temp_directory_path() / "cwg2-no-such-sound-dir");
    s.play("boom.wav");
    REQUIRE_FALSE(s.enabled());
    s.pump();
    REQUIRE_FALSE(s.enabled());
}
