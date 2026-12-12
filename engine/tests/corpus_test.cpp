// The bundled artwork and audio are always available. Full CD scans use CWG2_DATA
// or <repo>/iso and skip when absent.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <string>
#include <vector>

#include "assets/lbm.h"
#include "assets/pcx.h"
#include "assets/smk_video.h"
#include "assets/wav.h"
#include "corpus_util.h"

namespace fs = std::filesystem;
using namespace cwg2;
using cwg2::test::corpusDataRoot;

namespace {

std::vector<fs::path> collect(const fs::path& root, const std::string& wantExt) {
    std::vector<fs::path> out;
    for (const auto& e : fs::recursive_directory_iterator(root)) {
        if (!e.is_regular_file()) continue;
        std::string ext = e.path().extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(),
                       [](unsigned char c) { return char(std::tolower(c)); });
        if (ext == wantExt) out.push_back(e.path());
    }
    std::sort(out.begin(), out.end());
    return out;
}

void checkPictures(const fs::path& root) {
    const auto files = collect(root, ".lbm");
    CHECK(files.size() == 173);
    for (const auto& f : files) {
        INFO(f.string());
        const LbmImage img = loadLbm(f);
        const bool knownDims = (img.width == 640 && img.height == 480) ||
                               (img.width == 320 && img.height == 240);
        CHECK(knownDims);
        CHECK(img.pixels.size() == size_t(img.width) * img.height);
    }
}

}  // namespace

TEST_CASE("all bundled pictures decode") {
    checkPictures(cwg2::test::bundledGamePaths().picsDir());
}

TEST_CASE("corpus: every shipped LBM decodes", "[corpus]") {
    const fs::path root = corpusDataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    checkPictures(root);
}

TEST_CASE("all bundled music tracks decode") {
    const auto files = collect(cwg2::test::bundledGamePaths().musicDir(), ".wav");
    REQUIRE(files.size() == 22);
    for (const auto& f : files) {
        INFO(f.string());
        const WavSound s = loadWav(f);
        CHECK(s.channels == 1);
        CHECK(s.bitsPerSample == 8);
        CHECK((s.sampleRate == 11025 || s.sampleRate == 22050));
        CHECK_FALSE(s.samples.empty());
    }
}

TEST_CASE("all bundled sound effects decode in the mixer's 8-bit mono format") {
    const auto files = collect(cwg2::test::bundledGamePaths().soundDir(), ".wav");
    REQUIRE(files.size() == 63);
    for (const auto& f : files) {
        INFO(f.string());
        const WavSound s = loadWav(f);
        CHECK(s.channels == 1);
        CHECK(s.bitsPerSample == 8);
        CHECK(s.sampleRate == (f.filename() == "PLACE.WAV" ? 22050 : 11025));
        CHECK_FALSE(s.samples.empty());
    }
}

TEST_CASE("corpus: every shipped WAV parses", "[corpus]") {
    const fs::path root = corpusDataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const auto files = collect(root, ".wav");
    CHECK(files.size() == 113);
    for (const auto& f : files) {
        INFO(f.string());
        const WavSound s = loadWav(f);
        CHECK((s.sampleRate == 11025 || s.sampleRate == 22050));
        CHECK(!s.samples.empty());
    }
}

TEST_CASE("corpus: every shipped SMK opens and decodes 10 frames", "[corpus]") {
    const fs::path root = corpusDataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const auto files = collect(root, ".smk");
    CHECK(files.size() == 141);
    for (const auto& f : files) {
        INFO(f.string());
        SmkVideo v(f);
        CHECK(v.width() > 0);
        CHECK(v.height() > 0);
        CHECK(v.fps() > 0);
        for (int i = 0; i < 10 && v.nextFrame(); ++i) {
            CHECK(v.pixels() != nullptr);
        }
    }
}

TEST_CASE("corpus: the intro movies report the right Y-scale display height",
          "[corpus]") {
    const fs::path root = corpusDataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    // INTRO2.SMK is stored 400×148 with the Smacker Y-DOUBLE flag, so it must
    // present at twice the stored height (400×296) — ignoring the flag renders
    // it vertically squished (shellflow.md port bug 1). INTRO1.SMK carries no
    // Y-scale, so its display height equals its stored 300.
    const auto files = collect(root, ".smk");
    bool sawIntro1 = false, sawIntro2 = false;
    for (const auto& f : files) {
        std::string name = f.filename().string();
        std::transform(name.begin(), name.end(), name.begin(),
                       [](unsigned char c) { return char(std::toupper(c)); });
        if (name == "INTRO2.SMK") {
            sawIntro2 = true;
            SmkVideo v(f);
            CHECK(v.height() == 148);
            CHECK(v.yScaleMode() == YScaleMode::Double);
            CHECK(v.displayHeight() == 296);
        } else if (name == "INTRO1.SMK") {
            sawIntro1 = true;
            SmkVideo v(f);
            CHECK(v.yScaleMode() == YScaleMode::None);
            CHECK(v.displayHeight() == v.height());
            CHECK(v.displayHeight() == 300);
        }
    }
    CHECK(sawIntro1);
    CHECK(sawIntro2);
}

TEST_CASE("corpus: every shipped OVW decodes as PCX", "[corpus]") {
    const fs::path root = corpusDataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const auto files = collect(root, ".ovw");
    CHECK(files.size() == 215);
    for (const auto& f : files) {
        INFO(f.string());
        const IndexedImage img = loadPcx(f);
        CHECK(img.width > 0);
        CHECK(img.height > 0);
        CHECK(img.pixels.size() == size_t(img.width) * img.height);
    }
}
