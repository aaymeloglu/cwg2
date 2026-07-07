#include <catch2/catch_test_macros.hpp>

#include <array>

#include "render/palette.h"
#include "shell/smk_player.h"

using namespace cwg2;

TEST_CASE("playSmk on a nonexistent path returns fileMissing without throwing") {
    // No SDL, null renderer: SmkVideo's open fails first, so playSmk returns
    // before it touches the device — the intro's silent-skip path.
    SmkPlayResult r = playSmk("/no/such/file.smk", nullptr, [] { return false; });
    REQUIRE(r.fileMissing);
    REQUIRE_FALSE(r.skipped);
}

TEST_CASE("videoFrameDeadline paces off the wall clock when there is no audio") {
    // bytesPerSec <= 0 -> startTick + framesShown*msPerFrame, ignoring now/played.
    REQUIRE(videoFrameDeadline(0, 40.0, 1000, 999999, 0, 0) == 1000);
    REQUIRE(videoFrameDeadline(3, 40.0, 1000, 999999, 0, 0) == 1120);
}

TEST_CASE("videoFrameDeadline slaves to the audio drain when a track exists") {
    // 44100 Hz * 2 ch * 2 bytes/sample = 176400 bytes/sec; 10 fps -> 100 ms/frame.
    const int bps = 176400;
    // Frame 1 wants 100 ms of audio; only 8820 bytes (== 50 ms) drained, so we
    // still owe 50 ms from `now`.
    REQUIRE(videoFrameDeadline(1, 100.0, 0, 5000, 8820, bps) == 5000 + 50);
    // Audio already past the frame (20000 bytes ~ 113 ms) -> show it now.
    REQUIRE(videoFrameDeadline(1, 100.0, 0, 5000, 20000, bps) == 5000);
}

TEST_CASE("palette master() reflects setMaster and cycleStep") {
    // The accessor Win95Style::resolve needs (a whole-array view of the live
    // master), added for Task 16's screen palette bracket.
    PaletteManager pm;
    std::array<Color, 256> pal{};
    for (int i = 0; i < 256; ++i) pal[i] = {uint8_t(i), 0, 0};
    pm.setMaster(pal);
    REQUIRE(pm.master()[0].r == 0);
    REQUIRE(pm.master()[0x48].r == 0x48);
    pm.cycleStep();  // rotate-left of 0x48..0x4b
    REQUIRE(pm.master()[0x48].r == 0x49);
    REQUIRE(pm.master()[0x4b].r == 0x48);
}
