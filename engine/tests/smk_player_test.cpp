#include <catch2/catch_test_macros.hpp>

#include "shell/smk_player.h"
#include "ui/widget.h"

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

TEST_CASE("centeredNativeRect centers unscaled at scale=1, matching av.md's native-centered "
          "pin [RE 00403d50/av.md:476-481]") {
    // 272x204: a combat clip's own stored size (SMK2 header, av.md's own
    // corpus note). scale=1 must be byte-identical to the pre-Wave-4 (no
    // scale param) behavior -- plain center, no stretch.
    const Rect r = centeredNativeRect(640, 480, 272, 204, 1);
    CHECK(r.w == 272);
    CHECK(r.h == 204);
    CHECK(r.x == (640 - 272) / 2);
    CHECK(r.y == (480 - 204) / 2);
}

TEST_CASE("centeredNativeRect scales the dest by `scale` before centering, staying centered "
          "on the output [INV]") {
    // Wave 4 fix: the port upscales its whole 640x480 logical content by an
    // integer `scale` to fill the real window (main.cpp's integerScaleFactor,
    // no SDL logical size set) -- "native size" for a combat clip must mean
    // native to that LOGICAL content, so the dest must grow by the SAME
    // factor as everything else on screen, not stay pinned to raw output
    // pixels.
    constexpr int kScale = 2;
    const Rect r = centeredNativeRect(1280, 960, 272, 204, kScale);
    CHECK(r.w == 272 * kScale);
    CHECK(r.h == 204 * kScale);
    CHECK(r.x == (1280 - r.w) / 2);
    CHECK(r.y == (960 - r.h) / 2);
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
