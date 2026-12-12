#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#define SDL_MAIN_HANDLED  // a test TU: keep SDL's main() shim out
#include <SDL.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "assets/smk_video.h"
#include "corpus_util.h"
#include "gamedata/gamedata_paths.h"
#include "platform/hd_video_reader.h"
#include "rules_test_util.h"  // TempDir, writeTextFile
#include "shell/smk_player.h"
#include "ui/widget.h"

using namespace cwg2;
using rules_test::TempDir;
using rules_test::writeTextFile;
namespace fs = std::filesystem;

namespace {

const fs::path kRepo = CWG2_REPO_ROOT;
// The corpus check's ceiling on the mean |HD - SMK| per channel (0-255) after box-averaging the HD frame
// down to the SMK's size. Measured worst over all 141 videos' probes: 16.3 (2026-12-08).
constexpr double kMaxMeanDiff = 24;
// The middle HD frame must match its own SMK frame at least as well as either neighbour, give or take
// this much (static shots make neighbours near-identical), and strictly better in this many clips.
constexpr double kMidTieSlack = 0.5;
constexpr int kMinMidBest = 135;  // measured: 141 of 141 (2026-12-08)

// The BGRA pixel at (x, y) of the reader's current frame, as {r, g, b}.
std::array<int, 3> rgbAt(const HdVideoReader& r, int x, int y) {
    const uint8_t* p = r.pixels() + size_t(y) * r.pitch() + size_t(x) * 4;
    return {p[2], p[1], p[0]};
}

bool near(std::array<int, 3> got, std::array<int, 3> want) {
    for (int i = 0; i < 3; ++i)
        if (std::abs(got[i] - want[i]) > 24) return false;
    return true;
}

}  // namespace

TEST_CASE("HdVideoReader decodes every frame of an MP4 as BGRA, rows read through pitch()") {
    // fixtures/hd-video-bands-3frames.mp4: 130x130, three frames, each with its left 64 columns one
    // colour and its right 66 another: red/blue, green/red, blue/green (intra-only H.264 High, crf 1,
    // 4:2:0; VideoToolbox misdecodes such frames at 34 px and rejects the lossless profile). A 130 px
    // row is 520 bytes, padded to 576: reading (2, 64) at a width*4 stride lands at (114, 57), in the
    // right band. Probes keep a few columns clear of the edge, where 4:2:0 chroma bleeds.
    HdVideoReader r(kRepo / "engine/tests/fixtures/hd-video-bands-3frames.mp4");
    CHECK(r.width() == 130);
    CHECK(r.height() == 130);
    CHECK(r.fps() == Catch::Approx(12.0));
    CHECK_FALSE(r.audioTrack().has_value());
    CHECK(r.readAudioUntil(-1.0).empty());
    using Rgb = std::array<int, 3>;
    const Rgb red{255, 0, 0}, green{0, 255, 0}, blue{0, 0, 255};
    const std::array<std::array<Rgb, 2>, 3> bands{{{red, blue}, {green, red}, {blue, green}}};
    for (const auto& [left, right] : bands) {
        REQUIRE(r.nextFrame());
        REQUIRE(r.pitch() >= 130 * 4);
        if (r.pitch() == 130 * 4) WARN("rows are unpadded here, so the stride probe proves nothing");
        CHECK(near(rgbAt(r, 2, 1), left));
        CHECK(near(rgbAt(r, 2, 64), left));
        CHECK(near(rgbAt(r, 127, 64), right));
        CHECK(near(rgbAt(r, 129, 129), right));  // the last pixel of the last row
    }
    CHECK_FALSE(r.nextFrame());
}

TEST_CASE("HdVideoReader decodes MP4 audio as 16-bit PCM alongside video frames") {
    // fixtures/hd-video-tone-3frames.mp4: 64x64, 3 frames at 12 fps (0.25 s) + 22050 Hz mono AAC
    // 440 Hz sine wave.
    HdVideoReader r(kRepo / "engine/tests/fixtures/hd-video-tone-3frames.mp4");
    CHECK(r.width() == 64);
    CHECK(r.height() == 64);
    CHECK(r.fps() == Catch::Approx(12.0));
    const auto track = r.audioTrack();
    REQUIRE(track.has_value());
    CHECK(track->sampleRate == 22050);
    CHECK(track->channels == 1);
    CHECK(track->bitsPerSample == 16);

    const std::vector<uint8_t> first = r.readAudioUntil(0.10);
    CHECK(first.size() >= size_t(22050 * 2 * 0.10));
    int frames = 0;
    while (r.nextFrame()) ++frames;
    CHECK(frames == 3);
    const std::vector<uint8_t> rest = r.readAudioUntil(-1.0);
    CHECK(r.readAudioUntil(-1.0).empty());

    std::vector<uint8_t> all = first;
    all.insert(all.end(), rest.begin(), rest.end());
    REQUIRE(all.size() % 2 == 0);
    const double audioSec = double(all.size()) / double(track->sampleRate * track->channels * 2);
    CHECK(std::abs(audioSec - 0.25) < 0.05);

    int peak = 0;
    for (size_t i = 0; i + 1 < all.size(); i += 2) {
        int16_t s = 0;
        std::memcpy(&s, all.data() + i, 2);
        peak = std::max(peak, std::abs(int(s)));
    }
    CHECK(peak > 2000);  // ffmpeg sine defaults to 0.125 amplitude (~4096)
}

TEST_CASE("HdVideoReader throws on a missing file and on a Git LFS pointer") {
    CHECK_THROWS_AS(HdVideoReader("/no/such/video.mp4"), std::runtime_error);
    const TempDir dir("hd_video");
    writeTextFile(dir / "pointer.mp4",
                  "version https://git-lfs.github.com/spec/v1\n"
                  "oid sha256:0000000000000000000000000000000000000000000000000000000000000000\n"
                  "size 6264855\n");
    CHECK_THROWS_AS(HdVideoReader(dir / "pointer.mp4"), std::runtime_error);
}

TEST_CASE("hdVideoFor maps VIDEO/<STEM>.SMK to <binDir>/video_hd/<STEM>.mp4, whatever the exec dir") {
    // --exec-dir (e.g. gamefiles/WIN95 for the original's aiprefs.txt) must not move the videos.
    const GameDataPaths paths{"/data/CWG2DATA", "/repo/gamefiles/WIN95", "/build"};
    CHECK(paths.hdVideoFor("/data/CWG2DATA/VIDEO/CI_FG_7R.SMK") == fs::path("/build/video_hd/CI_FG_7R.mp4"));
    CHECK(paths.hdVideoFor(paths.videoDir() / "INTRO2.SMK") == fs::path("/build/video_hd/INTRO2.mp4"));
}

namespace {

// Downscales the reader's current frame to w x h by box averaging, as interleaved r, g, b floats.
std::vector<float> boxDown(const HdVideoReader& hd, int w, int h) {
    std::vector<float> out(size_t(w) * h * 3);
    for (int y = 0; y < h; ++y) {
        const int y0 = y * hd.height() / h, y1 = std::max(y0 + 1, (y + 1) * hd.height() / h);
        for (int x = 0; x < w; ++x) {
            const int x0 = x * hd.width() / w, x1 = std::max(x0 + 1, (x + 1) * hd.width() / w);
            double rgb[3] = {0, 0, 0};
            for (int yy = y0; yy < y1; ++yy)
                for (int xx = x0; xx < x1; ++xx) {
                    const auto c = rgbAt(hd, xx, yy);
                    for (int i = 0; i < 3; ++i) rgb[i] += c[i];
                }
            const double area = double(y1 - y0) * (x1 - x0);
            for (int i = 0; i < 3; ++i) out[(size_t(y) * w + x) * 3 + i] = float(rgb[i] / area);
        }
    }
    return out;
}

// The SMK's current frame as interleaved r, g, b floats.
std::vector<float> smkRgb(const SmkVideo& v) {
    const auto pal = v.palette();
    const uint8_t* idx = v.pixels();
    std::vector<float> out(size_t(v.width()) * v.height() * 3);
    for (size_t i = 0; i < size_t(v.width()) * v.height(); ++i) {
        const Color c = pal[idx[i]];
        out[i * 3] = c.r, out[i * 3 + 1] = c.g, out[i * 3 + 2] = c.b;
    }
    return out;
}

// Mean |a - b| per channel; `swapRB` compares a's red with b's blue and the reverse.
double meanDiff(const std::vector<float>& a, const std::vector<float>& b, bool swapRB = false) {
    double sum = 0;
    for (size_t i = 0; i < a.size(); i += 3) {
        sum += std::abs(a[i + (swapRB ? 2 : 0)] - b[i]) + std::abs(a[i + 1] - b[i + 1]) +
               std::abs(a[i + (swapRB ? 0 : 2)] - b[i + 2]);
    }
    return sum / double(a.size());
}

bool hdVideosPulled(const fs::path& hdDir) {
    return fs::exists(hdDir / "INTRO1.mp4") && fs::file_size(hdDir / "INTRO1.mp4") > 4096;
}

}  // namespace

// Every SMK has an HD video with the same frame count, and frame N of the MP4 is frame N of the SMK:
// the first, middle and last HD frames, box-averaged down to the SMK's stored size, match the SMK's
// pixels closely and much better than with red and blue swapped, and the middle one matches SMK frame
// N better than frames N-1 and N+1 (an off-by-one shift keeps the count but fails that). Skips without
// the game data or before `git lfs pull` (the MP4s are then ~130-byte pointer files). Hidden: it
// decodes all 6,144 HD frames (about 17 s), so run it by tag when the videos change:
// ./build/cwg2_tests "[hdvideo]".
TEST_CASE("corpus: every SMK's HD video has its frame count and matching pictures", "[.][corpus][hdvideo]") {
    const fs::path root = test::corpusDataRoot();
    const GameDataPaths paths{root / "CWG2DATA"};
    if (!fs::is_directory(paths.videoDir())) SKIP("game data not present at " + paths.videoDir().string());
    const fs::path hdDir = kRepo / "engine/data/video_hd";
    if (!hdVideosPulled(hdDir)) SKIP("HD videos not pulled (git lfs pull)");

    std::vector<fs::path> smks;
    for (const auto& e : fs::directory_iterator(paths.videoDir()))
        if (e.path().extension() == ".SMK") smks.push_back(e.path());
    std::sort(smks.begin(), smks.end());
    REQUIRE(smks.size() == 141);

    double worst = 0, sumDiff = 0, sumSwapped = 0;
    int midBest = 0;
    for (const fs::path& smk : smks) {
        INFO(smk.filename().string());
        SmkVideo video(smk);
        HdVideoReader hd(hdDir / smk.stem().concat(".mp4"));
        const int vw = video.width(), vh = video.height();
        const long frames = video.frameCount(), mid = frames / 2;

        // Display geometry and timing invariants that let playback drop the SMK files.
        const std::string stem = smk.stem().string();
        if (stem == "INTRO1" || stem == "INTRO2") {
            const Rect hdR = letterboxRect(640, 480, hd.width(), hd.height());
            const Rect smkR = letterboxRect(640, 480, video.width(), video.displayHeight());
            CHECK(hdR.x == smkR.x);
            CHECK(hdR.y == smkR.y);
            CHECK(hdR.w == smkR.w);
            CHECK(hdR.h == smkR.h);
        } else {
            CHECK(video.width() == kCombatClipWidth);
            CHECK(video.displayHeight() == kCombatClipHeight);
        }
        CHECK(hd.fps() == Catch::Approx(video.fps()).margin(0.05));
        const auto smkAudio = video.audioTrack();
        const auto hdAudio = hd.audioTrack();
        REQUIRE(smkAudio.has_value() == hdAudio.has_value());
        if (hdAudio) {
            CHECK(hdAudio->channels == smkAudio->channels);
            CHECK(hdAudio->bitsPerSample == 16);
            CHECK(hdAudio->sampleRate == smkAudio->sampleRate);
        }

        std::vector<float> smkAt[5], hdAt[3];  // SMK: 0, mid-1, mid, mid+1, last; HD: 0, mid, last
        long n = 0;
        while (video.nextFrame()) {
            REQUIRE(hd.nextFrame());
            const long smkSlots[5] = {0, mid - 1, mid, mid + 1, frames - 1};
            for (int i = 0; i < 5; ++i)
                if (n == smkSlots[i]) smkAt[i] = smkRgb(video);
            const long hdSlots[3] = {0, mid, frames - 1};
            for (int i = 0; i < 3; ++i)
                if (n == hdSlots[i]) hdAt[i] = boxDown(hd, vw, vh);
            ++n;
        }
        CHECK(n == frames);
        CHECK_FALSE(hd.nextFrame());
        if (hdAudio) {
            const std::vector<uint8_t> pcm = hd.readAudioUntil(-1.0);
            const double audioSec =
                double(pcm.size()) / double(hdAudio->sampleRate * hdAudio->channels * 2);
            const double videoSec = double(frames) / hd.fps();
            CHECK(std::abs(audioSec - videoSec) < 0.05);
        }

        const std::vector<float>* same[3] = {&smkAt[0], &smkAt[2], &smkAt[4]};
        for (int i = 0; i < 3; ++i) {
            const double d = meanDiff(hdAt[i], *same[i]);
            INFO("probe " << i << " mean |diff| " << d);
            CHECK(d < kMaxMeanDiff);
            worst = std::max(worst, d);
            sumDiff += d;
            sumSwapped += meanDiff(hdAt[i], *same[i], /*swapRB=*/true);
        }
        const double dMid = meanDiff(hdAt[1], smkAt[2]);
        const double dNeighbour = std::min(meanDiff(hdAt[1], smkAt[1]), meanDiff(hdAt[1], smkAt[3]));
        INFO("middle frame: " << dMid << " against its own SMK frame, " << dNeighbour << " against a neighbour");
        CHECK(dMid <= dNeighbour + kMidTieSlack);  // static shots make neighbours near-identical
        if (dMid < dNeighbour) ++midBest;
    }
    std::printf("hd video corpus: worst mean |diff| %.2f, all probes %.1f vs %.1f with red/blue swapped, "
                "middle frame strictly best in %d of 141\n", worst, sumDiff, sumSwapped, midBest);
    CHECK(sumDiff * 2 < sumSwapped);
    CHECK(midBest >= kMinMidBest);
}

// The player draws the HD frame directly from the MP4 without touching any SMK file:
// - combat clip (nativeSize=true): lands in the centred 408x306 rect (272x204 times the
//   owner-ruled 3/2), black outside it, matching HD frame 0.
// - intro clip (nativeSize=false): INTRO2.mp4 (1458x1078) letterboxes to 640x473 at y=3,
//   matching its original Y-doubled 400x296 display shape, with black bars top and bottom.
// A missing HD file is a skip ({.fileMissing}).
TEST_CASE("playSmk draws HD combat and intro MP4s into the right rects without SMK files", "[hdvideo]") {
    const fs::path hdDir = kRepo / "engine/data/video_hd";
    if (!hdVideosPulled(hdDir)) SKIP("HD videos not pulled (git lfs pull)");
    const fs::path hdFile = hdDir / "CI_FG_5R.mp4";  // opens on a bright, warm frame

    SDL_Surface* surface = SDL_CreateRGBSurfaceWithFormat(0, 640, 480, 32, SDL_PIXELFORMAT_RGBA32);
    REQUIRE(surface);
    SDL_Renderer* renderer = SDL_CreateSoftwareRenderer(surface);
    REQUIRE(renderer);

    CHECK(playSmk("/no/such/CI_FG_5R.mp4", renderer, [] { return false; }, true).fileMissing);

    int polls = 0;  // the first poll comes before frame 0 is drawn, the second after: skip there
    const SmkPlayResult r = playSmk(hdFile, renderer, [&] { return polls++ >= 1; }, true);
    CHECK(r.skipped);
    CHECK_FALSE(r.fileMissing);

    const Rect dst = centeredNativeRect(640, 480, kCombatClipWidth, kCombatClipHeight, 1);
    REQUIRE(dst.w == 408);
    REQUIRE(dst.h == 306);
    auto at = [&](int x, int y) {
        const uint8_t* p = static_cast<const uint8_t*>(surface->pixels) + y * surface->pitch + x * 4;
        return std::array<int, 3>{p[0], p[1], p[2]};  // RGBA32: bytes r, g, b, a
    };
    CHECK(at(dst.x - 4, dst.y - 4) == std::array<int, 3>{0, 0, 0});
    CHECK(at(dst.x + dst.w + 3, dst.y + dst.h + 3) == std::array<int, 3>{0, 0, 0});

    HdVideoReader hd(hdFile);
    REQUIRE(hd.nextFrame());
    const std::vector<float> want = boxDown(hd, dst.w, dst.h);
    std::vector<float> got(want.size());
    for (int y = 0; y < dst.h; ++y)
        for (int x = 0; x < dst.w; ++x) {
            const auto c = at(dst.x + x, dst.y + y);
            for (int i = 0; i < 3; ++i) got[(size_t(y) * dst.w + x) * 3 + i] = float(c[i]);
        }
    const double d = meanDiff(got, want), swapped = meanDiff(got, want, /*swapRB=*/true);
    INFO("drawn vs HD frame 0: " << d << ", with red/blue swapped " << swapped);
    CHECK(d < 12);
    CHECK(d * 2 < swapped);

    // Intro letterbox check: INTRO2.mp4 (1458x1078) letterboxes to 640x473 at y=3 (bars at y<3, y>=476).
    int introPolls = 0;
    const SmkPlayResult rIntro =
        playSmk(hdDir / "INTRO2.mp4", renderer, [&] { return introPolls++ >= 1; }, false);
    CHECK(rIntro.skipped);
    CHECK_FALSE(rIntro.fileMissing);
    CHECK(at(320, 0) == std::array<int, 3>{0, 0, 0});
    CHECK(at(320, 479) == std::array<int, 3>{0, 0, 0});

    SDL_DestroyRenderer(renderer);
    SDL_FreeSurface(surface);
}
