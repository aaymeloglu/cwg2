#include <catch2/catch_test_macros.hpp>

#include "shell/smk_player.h"
#include "ui/widget.h"

using namespace cwg2;

TEST_CASE("playSmk on a nonexistent path returns fileMissing without throwing") {
    // No SDL, null renderer: HdVideoReader's open fails first, so playSmk returns
    // before it touches the device - the intro's silent-skip path.
    SmkPlayResult r = playSmk("/no/such/file.mp4", nullptr, [] { return false; });
    REQUIRE(r.fileMissing);
    REQUIRE_FALSE(r.skipped);
}

TEST_CASE("letterboxRect preserves INTRO1 and INTRO2 display rects from their HD MP4 sizes") {
    // INTRO1.mp4 is 1440x1080 (matching INTRO1.SMK's 400x300 4:3 shape).
    const Rect r1 = letterboxRect(640, 480, 1440, 1080);
    const Rect smk1 = letterboxRect(640, 480, 400, 300);
    CHECK(r1.x == smk1.x);
    CHECK(r1.y == smk1.y);
    CHECK(r1.w == smk1.w);
    CHECK(r1.h == smk1.h);
    CHECK(r1.x == 0);
    CHECK(r1.y == 0);
    CHECK(r1.w == 640);
    CHECK(r1.h == 480);

    // INTRO2.mp4 is 1458x1078 (matching INTRO2.SMK's Y-doubled 400x296 display shape).
    const Rect r2 = letterboxRect(640, 480, 1458, 1078);
    const Rect smk2 = letterboxRect(640, 480, 400, 296);
    CHECK(r2.x == smk2.x);
    CHECK(r2.y == smk2.y);
    CHECK(r2.w == smk2.w);
    CHECK(r2.h == smk2.h);
    CHECK(r2.x == 0);
    CHECK(r2.y == 3);
    CHECK(r2.w == 640);
    CHECK(r2.h == 473);
}

TEST_CASE("videoFrameDeadline paces off the wall clock when there is no audio") {
    // bytesPerSec <= 0 -> startTick + framesShown*msPerFrame, ignoring now/played.
    REQUIRE(videoFrameDeadline(0, 40.0, 1000, 999999, 0, 0) == 1000);
    REQUIRE(videoFrameDeadline(3, 40.0, 1000, 999999, 0, 0) == 1120);
}

TEST_CASE("centeredNativeRect centers at scale=1, applying the Wave 6 Task A owner-ruled 3/2 "
          "factor on top of the (here, identity) window scale [RE 00403d50/av.md:476-481 base "
          "size; owner ruling, smk_player.h's own citation, for the 3/2]") {
    // 272x204: a combat clip's own stored size (SMK2 header, av.md's own
    // corpus note). Exact integers so a dropped 3/2 factor (mutation: back
    // to plain center, no stretch) fails this -- 272*3/2=408, 204*3/2=306.
    const Rect r = centeredNativeRect(640, 480, 272, 204, 1);
    CHECK(r.w == 408);
    CHECK(r.h == 306);
    CHECK(r.x == (640 - 408) / 2);
    CHECK(r.y == (480 - 306) / 2);
}

TEST_CASE("centeredNativeRect scales the dest by `scale` AND the owner-ruled 3/2 factor before "
          "centering, staying centered on the output [INV]") {
    // Wave 4 fix: the port upscales its whole 640x480 logical content by an
    // integer `scale` to fill the real window (main.cpp's integerScaleFactor,
    // no SDL logical size set) -- "native size" for a combat clip must mean
    // native to that LOGICAL content, so the dest must grow by the SAME
    // factor as everything else on screen, not stay pinned to raw output
    // pixels. Wave 6 Task A then stacks its own 3/2 factor on top (owner
    // ruling, smk_player.h's own citation): 272*2*3/2=816, 204*2*3/2=612.
    constexpr int kScale = 2;
    const Rect r = centeredNativeRect(1280, 960, 272, 204, kScale);
    CHECK(r.w == 816);
    CHECK(r.h == 612);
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
