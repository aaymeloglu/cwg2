#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <set>
#include <string>

#include "assets/lbm.h"
#include "corpus_util.h"
#include "shell/screens/credits_screen.h"
#include "shell_test_util.h"
#include "ui/widget.h"

namespace fs = std::filesystem;
using namespace cwg2;
using cwg2::test::corpusDataRoot;
using cwg2::test::RecordingScreenManager;

// --- CreditsPager: pure timed page cursor (no art, no SDL) ---

TEST_CASE("CreditsPager dwells the configured time on each page") {
    CreditsPager p(3, 6.0);
    CHECK(p.page() == 0);
    CHECK_FALSE(p.finished());

    p.update(5.9);              // still within page 0's dwell
    CHECK(p.page() == 0);
    p.update(0.1);              // crosses 6 s → page 1
    CHECK(p.page() == 1);
    CHECK_FALSE(p.finished());

    p.update(6.0);              // page 2 (the last)
    CHECK(p.page() == 2);
    CHECK_FALSE(p.finished());

    p.update(6.0);              // last page's dwell elapsed → finished
    CHECK(p.finished());
}

TEST_CASE("CreditsPager can advance several pages in one big step") {
    CreditsPager p(6, 6.0);
    p.update(20.0);             // 20 s = past pages 0,1,2 → on page 3
    CHECK(p.page() == 3);
    CHECK_FALSE(p.finished());
}

TEST_CASE("CreditsPager caps at the last page and never overruns the index") {
    CreditsPager p(2, 6.0);
    p.update(1000.0);
    CHECK(p.page() == 1);       // clamped to the last page
    CHECK(p.finished());
}

TEST_CASE("CreditsPager with no pages finishes immediately") {
    CreditsPager p(0, 6.0);
    CHECK(p.finished());
    p.update(6.0);
    CHECK(p.finished());
    CHECK(p.page() == 0);
}

// --- Repeat-gate (Task 21): a genuine keypress ends the credits, but a held
// key's auto-repeat must not. main() now forwards key auto-repeat, so the
// advance/skip screens filter it themselves (see credits_screen handleEvent). ---

TEST_CASE("a real keypress ends the credits early, but auto-repeat does not") {
    RecordingScreenManager rec;
    AppContext ctx{};
    ctx.screens = &rec;
    CreditsScreen s;

    // A held key repeating must NOT skip the credits.
    s.handleEvent(ctx, UiEvent::key(UiKey::Space, /*shift=*/false, /*isRepeat=*/true));
    CHECK_FALSE(rec.lastRequested.has_value());

    // The genuine (non-repeat) press does.
    s.handleEvent(ctx, UiEvent::key(UiKey::Space, /*shift=*/false, /*isRepeat=*/false));
    REQUIRE(rec.lastRequested.has_value());
    CHECK(*rec.lastRequested == GamePhase::MainMenu);
}

// --- Corpus-gated: the CREDIT art family loads and matches the page count ---

TEST_CASE("corpus: the CREDIT*.LBM family matches kCreditsPageCount and decodes",
          "[corpus]") {
    const fs::path root = corpusDataRoot();
    // The CREDIT*.LBM files live under the CWG2DATA level (PICS/), so guard
    // on that -- not just the iso/ top level -- so a partial iso/ (present
    // but no CWG2DATA/ subfolder) SKIPs cleanly here instead of scanning an
    // empty tree and failing the page-count check below.
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());

    std::set<int> pages;
    for (const auto& e : fs::recursive_directory_iterator(root)) {
        if (!e.is_regular_file()) continue;
        std::string stem = e.path().stem().string();  // e.g. "CREDIT3"
        std::string ext = e.path().extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(),
                       [](unsigned char c) { return char(std::tolower(c)); });
        std::transform(stem.begin(), stem.end(), stem.begin(),
                       [](unsigned char c) { return char(std::toupper(c)); });
        if (ext != ".lbm" || stem.rfind("CREDIT", 0) != 0) continue;
        const std::string num = stem.substr(6);
        if (num.empty() ||
            !std::all_of(num.begin(), num.end(),
                         [](unsigned char c) { return std::isdigit(c); }))
            continue;
        const int page = std::stoi(num);
        pages.insert(page);
        const IndexedImage img = loadLbm(e.path());  // full-screen credit painting
        CHECK(img.width == 640);
        CHECK(img.height == 480);
    }

    // Exactly CREDIT0…CREDIT{N-1}, contiguous from 0, matching the page count the
    // screen flips through.
    CHECK(int(pages.size()) == kCreditsPageCount);
    for (int i = 0; i < kCreditsPageCount; ++i) {
        INFO("expected CREDIT" << i << ".LBM");
        CHECK(pages.count(i) == 1);
    }
}

TEST_CASE("Stage 55 #290: a right press does not end the credits (00431240 acts on 0x201 only)", "[stage55]") {
    RecordingScreenManager rec;
    AppContext ctx{};
    ctx.screens = &rec;
    CreditsScreen s;
    s.handleEvent(ctx, UiEvent::mouseDown(320, 240, /*right=*/true));
    CHECK_FALSE(rec.lastRequested.has_value());
    s.handleEvent(ctx, UiEvent::mouseDown(320, 240));
    REQUIRE(rec.lastRequested.has_value());
    CHECK(*rec.lastRequested == GamePhase::MainMenu);
}
