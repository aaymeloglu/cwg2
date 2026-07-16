#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <vector>

#include "shell/sfx_player.h"
#include "shell_test_util.h"

using namespace cwg2;

namespace {

// Minimal RIFF/WAVE PCM writer for exercising SfxPlayer against real files on
// disk (wav_test.cpp's makeWav builds the same bytes in memory only; that
// helper is private to its own TU, and SfxPlayer loads by path).
void writeMinimalWav(const std::filesystem::path& path, uint32_t rate, uint16_t channels,
                     uint16_t bits, const std::vector<uint8_t>& samples) {
    auto push16 = [](std::vector<uint8_t>& v, uint16_t x) {
        v.push_back(uint8_t(x & 0xFF));
        v.push_back(uint8_t(x >> 8));
    };
    auto push32 = [](std::vector<uint8_t>& v, uint32_t x) {
        v.push_back(uint8_t(x & 0xFF));
        v.push_back(uint8_t((x >> 8) & 0xFF));
        v.push_back(uint8_t((x >> 16) & 0xFF));
        v.push_back(uint8_t((x >> 24) & 0xFF));
    };
    auto pushTag = [](std::vector<uint8_t>& v, const char* tag) { v.insert(v.end(), tag, tag + 4); };

    std::vector<uint8_t> v;
    pushTag(v, "RIFF");
    push32(v, 0);  // RIFF size — parseWav doesn't rely on it
    pushTag(v, "WAVE");
    pushTag(v, "fmt ");
    push32(v, 16);
    push16(v, 1);  // PCM
    push16(v, channels);
    push32(v, rate);
    push32(v, rate * channels * (bits / 8));  // byte rate
    push16(v, uint16_t(channels * (bits / 8)));  // block align
    push16(v, bits);
    pushTag(v, "data");
    push32(v, uint32_t(samples.size()));
    v.insert(v.end(), samples.begin(), samples.end());

    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<const char*>(v.data()), std::streamsize(v.size()));
}

}  // namespace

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

TEST_CASE("per-file failures skip without disabling the player, and don't stick") {
    // [INV resilience contract] Unlike MusicPlayer's single stream (where any
    // failure is fatal to the only thing it can play), a bad SFX file must not
    // silence every other sound: missing/corrupt/unsupported-format files are
    // logged once and skipped; enabled() must stay true throughout so a
    // DIFFERENT, later, good file is still evaluated on its own merits (not
    // short-circuited by earlier failures).
    cwg2::test::TempDir dir("sfx_perfile");
    writeMinimalWav(dir / "stereo16.wav", 11025, /*channels=*/2, /*bits=*/16, {0, 0, 0, 0});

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
    writeMinimalWav(dir / "good.wav", SfxPlayer::kDeviceSampleRate, /*channels=*/1, /*bits=*/8,
                    {128, 200, 0, 255});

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
