#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <filesystem>
#include <vector>

#include "shell/sfx_player.h"
#include "shell_test_util.h"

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

TEST_CASE("takeLooped wraps a looping voice to its start and spends a bounded budget (#262)", "[stage53]") {
    // [RE 0045c1e0 45c3e8 -> 004af510] the walk voice's loop count 0: the sample repeats until 004af080.
    const std::vector<uint8_t> s = {1, 2, 3};
    std::size_t cursor = 2, budget = SfxPlayer::kUnbounded;
    CHECK(SfxPlayer::takeLooped(s, cursor, budget, 5) == std::vector<uint8_t>{3, 1, 2, 3, 1});
    CHECK(cursor == 1);
    CHECK(budget == SfxPlayer::kUnbounded);  // unbounded: only stop() ends it
    // A bounded loop (a snapped walk) stops after its budget, mid-chunk.
    budget = 4;
    CHECK(SfxPlayer::takeLooped(s, cursor, budget, 3) == std::vector<uint8_t>{2, 3, 1});
    CHECK(budget == 1);
    CHECK(SfxPlayer::takeLooped(s, cursor, budget, 3) == std::vector<uint8_t>{2});
    CHECK(budget == 0);
    CHECK(SfxPlayer::takeLooped(s, cursor, budget, 3).empty());
    // An empty sample yields nothing and never divides by zero.
    std::size_t c0 = 0, b0 = SfxPlayer::kUnbounded;
    CHECK(SfxPlayer::takeLooped({}, c0, b0, 4).empty());
}

TEST_CASE("stop ends the voice of that name and leaves the others (#262)", "[stage53]") {
    // [RE 004af080 -> 004af5f0] the stop ends each slot holding the row; the port keys slots by filename.
    SfxPlayer p(std::filesystem::path{});
    p.startForTest("Inf_Mv_N.wav", {1, 2, 3}, /*loop=*/true);
    p.startForTest("Atk.wav", {1, 2, 3}, /*loop=*/false);
    REQUIRE(p.activeForTest("Inf_Mv_N.wav"));
    p.stop("Inf_Mv_N.wav");
    CHECK_FALSE(p.activeForTest("Inf_Mv_N.wav"));
    CHECK(p.activeForTest("Atk.wav"));
    p.stop("Missing.wav");  // no such voice: nothing happens
    CHECK(p.activeForTest("Atk.wav"));
}

TEST_CASE("#298: a start ends the copy of the same sound already playing, one-shot or looped", "[stage55]") {
    // [RE 004af510 4af544..4af545] audio_StartSample calls 004af5f0(row) before it loads and starts the row,
    // so one row never sounds twice at once. The port keys by filename.
    SfxPlayer p(std::filesystem::path{});
    p.startForTest("Atk.wav", {1, 2, 3}, /*loop=*/false);
    p.startForTest("Atk.wav", {1, 2, 3}, /*loop=*/false);  // two attacks back to back: the voice restarts
    CHECK(p.activeCountForTest("Atk.wav") == 1);
    p.startForTest("Inf_Rt.wav", {1, 2, 3}, /*loop=*/true);
    p.startForTest("Inf_Rt.wav", {1, 2, 3}, /*loop=*/true);
    CHECK(p.activeCountForTest("Inf_Rt.wav") == 1);
    // Another sound is left alone, and four starts of one sound never fill the four slots.
    CHECK(p.activeCountForTest("Atk.wav") == 1);
    for (int i = 0; i < 4; ++i) p.startForTest("Butpress.wav", {1, 2, 3}, /*loop=*/false);
    CHECK(p.activeCountForTest("Butpress.wav") == 1);
    CHECK(p.activeCountForTest("Atk.wav") == 1);
    CHECK(p.activeCountForTest("Inf_Rt.wav") == 1);
}

TEST_CASE("#300: stopAll ends every voice, as video-mode entry does", "[stage55]") {
    // [RE 00403aa0 403d37 -> 004af7b0 -> 004af630] audio_StopSfxAll ends all four slots.
    SfxPlayer p(std::filesystem::path{});
    p.startForTest("Atk.wav", {1, 2, 3}, /*loop=*/false);
    p.startForTest("Inf_Rt.wav", {1, 2, 3}, /*loop=*/true);
    p.stopAll();
    CHECK_FALSE(p.activeForTest("Atk.wav"));
    CHECK_FALSE(p.activeForTest("Inf_Rt.wav"));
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

TEST_CASE("per-file failures skip without disabling the player, and don't stick") {
    // [INV resilience contract] Unlike MusicPlayer's single stream (where any
    // failure is fatal to the only thing it can play), a bad SFX file must not
    // silence every other sound: missing/corrupt/unsupported-format files are
    // logged once and skipped; enabled() must stay true throughout so a
    // DIFFERENT, later, good file is still evaluated on its own merits (not
    // short-circuited by earlier failures).
    cwg2::test::TempDir dir("sfx_perfile");
    cwg2::test::writeMinimalWav(dir / "stereo16.wav", 11025, /*channels=*/2, /*bits=*/16, {0, 0, 0, 0});

    SfxPlayer s(dir.path());
    REQUIRE(s.enabled());

    s.play("missing.wav");  // no such file
    REQUIRE(s.enabled());

    s.play("stereo16.wav");  // wrong bit depth AND channel count
    REQUIRE(s.enabled());

    // failedNames_ dedup: replaying an already-failed name is a silent no-op,
    // not a re-log and not a fresh disable.
    s.play("missing.wav");
    REQUIRE(s.enabled());
}

TEST_CASE("a device-open failure disables the whole player (no SDL_INIT_AUDIO)") {
    // [INV resilience contract] The device stage is different: no other file
    // would fare any better once the device itself won't open, so THIS is what
    // self-disables (MusicPlayer's contract) -- never a single bad file. This
    // test never calls SDL_Init(SDL_INIT_AUDIO) (checked: no test TU in this
    // binary does), so AudioOutput's ctor deterministically fails with "audio
    // subsystem not initialized" -- the real failure path, not a mock. The WAV
    // itself is well-formed (matches the device rate/format), proving it
    // cleared every per-file check and failed only at the device.
    cwg2::test::TempDir dir("sfx_device");
    cwg2::test::writeMinimalWav(dir / "good.wav", SfxPlayer::kDeviceSampleRate, /*channels=*/1,
                                /*bits=*/8, {128, 200, 0, 255});

    SfxPlayer s(dir.path());
    REQUIRE(s.enabled());
    s.play("good.wav");
    REQUIRE_FALSE(s.enabled());
    // Once disabled, further play() calls (even of the same good file) stay no-ops.
    s.play("good.wav");
    REQUIRE_FALSE(s.enabled());
}

TEST_CASE("pump on an idle (never-played) SfxPlayer is a harmless no-op") {
    SfxPlayer s(std::filesystem::temp_directory_path());
    s.pump();  // [INV] no device, no voices -- must not crash
    REQUIRE(s.enabled());
}

TEST_CASE("pump after a per-file skip stays a harmless no-op (no device was ever built)") {
    // [INV resilience contract] integration-lite: a per-file skip must not
    // fabricate a device -- pump() has nothing to flush and must not crash.
    SfxPlayer s(std::filesystem::temp_directory_path() / "cwg2-no-such-sound-dir");
    s.play("boom.wav");
    REQUIRE(s.enabled());  // per-file failure -- still enabled
    s.pump();
    REQUIRE(s.enabled());
}
