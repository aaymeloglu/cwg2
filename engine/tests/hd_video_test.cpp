#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "assets/smk_video.h"
#include "corpus_util.h"
#include "gamedata/gamedata_paths.h"
#include "platform/hd_video_reader.h"

using namespace cwg2;
namespace fs = std::filesystem;

namespace {

const fs::path kRepo = CWG2_REPO_ROOT;
// The corpus check's ceiling on the mean |HD - SMK| per channel (0-255) after box-averaging the HD frame
// down to the SMK's size. Measured worst over all 141 videos' probes: 16.3 (2026-12-08).
constexpr double kMaxMeanDiff = 24;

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
    using Rgb = std::array<int, 3>;
    const Rgb red{255, 0, 0}, green{0, 255, 0}, blue{0, 0, 255};
    const std::array<std::array<Rgb, 2>, 3> bands{{{red, blue}, {green, red}, {blue, green}}};
    for (const auto& [left, right] : bands) {
        REQUIRE(r.nextFrame());
        REQUIRE(r.pitch() >= 130 * 4);
        CHECK(near(rgbAt(r, 2, 1), left));
        CHECK(near(rgbAt(r, 2, 64), left));
        CHECK(near(rgbAt(r, 127, 64), right));
        CHECK(near(rgbAt(r, 129, 129), right));  // the last pixel of the last row
    }
    CHECK_FALSE(r.nextFrame());
}

TEST_CASE("HdVideoReader throws on a missing file and on a Git LFS pointer") {
    CHECK_THROWS_AS(HdVideoReader("/no/such/video.mp4"), std::runtime_error);
    const fs::path pointer = fs::temp_directory_path() / "cwg2-hd-video-pointer.mp4";
    {
        std::ofstream out(pointer);
        out << "version https://git-lfs.github.com/spec/v1\n"
               "oid sha256:0000000000000000000000000000000000000000000000000000000000000000\n"
               "size 6264855\n";
    }
    CHECK_THROWS_AS(HdVideoReader(pointer), std::runtime_error);
    fs::remove(pointer);
}

TEST_CASE("hdVideoFor maps VIDEO/<STEM>.SMK to <execDir>/video_hd/<STEM>.mp4") {
    const GameDataPaths paths{"/data/CWG2DATA", "/build"};
    CHECK(paths.hdVideoFor("/data/CWG2DATA/VIDEO/CI_FG_7R.SMK") == fs::path("/build/video_hd/CI_FG_7R.mp4"));
    CHECK(paths.hdVideoFor(paths.videoDir() / "INTRO2.SMK") == fs::path("/build/video_hd/INTRO2.mp4"));
}

// Every SMK has an HD video with the same frame count, and frame N of the MP4 is frame N of the SMK:
// the first, middle and last HD frames, box-averaged down to the SMK's stored size, match the SMK's
// pixels closely, and much better than with red and blue swapped. Skips without the game data or
// before `git lfs pull` (the MP4s are then ~130-byte pointer files). Hidden: it decodes all 6,144 HD
// frames (about 17 s), so run it by tag when the videos change: ./build/cwg2_tests "[hdvideo]".
TEST_CASE("corpus: every SMK's HD video has its frame count and matching pictures", "[.][corpus][hdvideo]") {
    const fs::path root = test::corpusDataRoot();
    const GameDataPaths paths{root / "CWG2DATA"};
    if (!fs::is_directory(paths.videoDir())) SKIP("game data not present at " + paths.videoDir().string());
    const fs::path hdDir = kRepo / "engine/data/video_hd";
    if (!fs::exists(hdDir / "INTRO1.mp4") || fs::file_size(hdDir / "INTRO1.mp4") < 4096)
        SKIP("HD videos not pulled (git lfs pull)");

    std::vector<fs::path> smks;
    for (const auto& e : fs::directory_iterator(paths.videoDir()))
        if (e.path().extension() == ".SMK") smks.push_back(e.path());
    std::sort(smks.begin(), smks.end());
    REQUIRE(smks.size() == 141);

    double worst = 0, sumDiff = 0, sumSwapped = 0;
    for (const fs::path& smk : smks) {
        INFO(smk.filename().string());
        SmkVideo video(smk);
        HdVideoReader hd(hdDir / smk.stem().concat(".mp4"));
        const int vw = video.width(), vh = video.height();
        const long frames = video.frameCount();
        const long probes[] = {0, frames / 2, frames - 1};

        long n = 0;
        while (video.nextFrame()) {
            REQUIRE(hd.nextFrame());
            if (std::find(std::begin(probes), std::end(probes), n) != std::end(probes)) {
                const auto pal = video.palette();
                const uint8_t* idx = video.pixels();
                double diff = 0, swapped = 0;
                for (int y = 0; y < vh; ++y) {
                    const int y0 = y * hd.height() / vh, y1 = std::max(y0 + 1, (y + 1) * hd.height() / vh);
                    for (int x = 0; x < vw; ++x) {
                        const int x0 = x * hd.width() / vw, x1 = std::max(x0 + 1, (x + 1) * hd.width() / vw);
                        double rgb[3] = {0, 0, 0};
                        for (int yy = y0; yy < y1; ++yy)
                            for (int xx = x0; xx < x1; ++xx) {
                                const auto c = rgbAt(hd, xx, yy);
                                for (int i = 0; i < 3; ++i) rgb[i] += c[i];
                            }
                        const double area = double(y1 - y0) * (x1 - x0);
                        const Color s = pal[idx[y * vw + x]];
                        diff += std::abs(rgb[0] / area - s.r) + std::abs(rgb[1] / area - s.g) +
                                std::abs(rgb[2] / area - s.b);
                        swapped += std::abs(rgb[2] / area - s.r) + std::abs(rgb[1] / area - s.g) +
                                   std::abs(rgb[0] / area - s.b);
                    }
                }
                diff /= 3.0 * vw * vh;
                swapped /= 3.0 * vw * vh;
                INFO("frame " << n << " mean |diff| " << diff);
                CHECK(diff < kMaxMeanDiff);
                worst = std::max(worst, diff);
                sumDiff += diff;
                sumSwapped += swapped;
            }
            ++n;
        }
        CHECK(n == frames);
        CHECK_FALSE(hd.nextFrame());
    }
    std::printf("hd video corpus: worst mean |diff| %.2f, all probes %.1f vs %.1f with red/blue swapped\n",
                worst, sumDiff, sumSwapped);
    CHECK(sumDiff * 2 < sumSwapped);
}
