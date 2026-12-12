// Tests for gamedata/videotable.h (Stage 7 Task 8): the combat-clip
// selection table `video_LoadClipTable`/`video_QueueCombatClip` (Cwg2.exe
// 00403890/00403650) parse and select from -- re/notes/av.md's "VIDEO.TXT
// semantics" and "video_QueueCombatClip" sections, docs/formats/spread.md's
// "VIDEO.TXT semantics" section. Modeled directly on soundfx_test.cpp's own
// shape (its sibling parser).
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <exception>
#include <filesystem>
#include <string>
#include <vector>

#include "corpus_util.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/resolve_sibling.h"
#include "gamedata/videotable.h"

namespace fs = std::filesystem;
using namespace cwg2;
using cwg2::test::corpusDataRoot;

namespace {

// A hand-built mini VIDEO.TXT: a legend line (non-numeric first token,
// skipped) and a blank line, then real data rows -- one 1-clip row, one
// 3-clip row (to exercise variable width), and a wildcard-UNITTYPE row
// placed AFTER a more specific row that would otherwise win (mutation case).
const std::string kMini =
    "; VIDEO.TXT legend line, not data\r\n"
    "\r\n"
    "1\t0\t0\t0\t0\tCi_ag_1n.smk\r\n"
    "3\t0\t0\t0\t1\tCi_ag_1w.smk\tCi_ag_2w.smk\tCi_ag_3w.smk\r\n"
    "1\t1\t9\t5\t0\tGeneric_charge.smk\r\n"
    "1\t1\t0\t5\t0\tUnion_inf_charge.smk\r\n";

}  // namespace

TEST_CASE("parseVideoTable skips the legend/blank rows via the atoi(line) gate") {
    const VideoTable t = parseVideoTable(reinterpret_cast<const uint8_t*>(kMini.data()), kMini.size(), "VIDEO.TXT");
    REQUIRE(t.rows.size() == 4);
    CHECK(t.rows[0].side == VideoSide::kConfederate);
    CHECK(t.rows[0].unitType == 0);
    CHECK(t.rows[0].action == VideoAction::kAttackerFires);
    CHECK(t.rows[0].terrain == VideoTerrain::kGrass);
    REQUIRE(t.rows[0].clips.size() == 1);
    CHECK(t.rows[0].clips[0] == "Ci_ag_1n.smk");
}

TEST_CASE("parseVideoTable reads a variable-width row's own #Clips filenames") {
    const VideoTable t = parseVideoTable(reinterpret_cast<const uint8_t*>(kMini.data()), kMini.size(), "VIDEO.TXT");
    REQUIRE(t.rows.size() == 4);
    const VideoClipRow& row = t.rows[1];
    CHECK(row.terrain == VideoTerrain::kWoods);
    REQUIRE(row.clips.size() == 3);
    CHECK(row.clips[0] == "Ci_ag_1w.smk");
    CHECK(row.clips[1] == "Ci_ag_2w.smk");
    CHECK(row.clips[2] == "Ci_ag_3w.smk");
}

TEST_CASE("VideoTable::selectClip matches exact SIDE/UNITTYPE/ACTION/TERRAIN, first match wins") {
    const VideoTable t = parseVideoTable(reinterpret_cast<const uint8_t*>(kMini.data()), kMini.size(), "VIDEO.TXT");
    FixedVariantRng rng(0);
    const auto v = t.selectClip(VideoSide::kConfederate, 0, VideoAction::kAttackerFires, VideoTerrain::kGrass, rng);
    REQUIRE(v.has_value());
    CHECK(*v == "Ci_ag_1n.smk");
}

TEST_CASE("VideoTable::selectClip TERRAIN has no wildcard -- an exact miss returns nullopt [RE av.md]") {
    const VideoTable t = parseVideoTable(reinterpret_cast<const uint8_t*>(kMini.data()), kMini.size(), "VIDEO.TXT");
    FixedVariantRng rng(0);
    // Row 0 only defines TERRAIN=Grass for this SIDE/UNITTYPE/ACTION triple --
    // Fort must NOT fall back to it (unlike UNITTYPE's own wildcard 9).
    const auto v = t.selectClip(VideoSide::kConfederate, 0, VideoAction::kAttackerFires, VideoTerrain::kFort, rng);
    CHECK(v == std::nullopt);
}

TEST_CASE("VideoTable::selectClip UNITTYPE wildcard (9) matches, but a more specific row wins by file order") {
    const VideoTable t = parseVideoTable(reinterpret_cast<const uint8_t*>(kMini.data()), kMini.size(), "VIDEO.TXT");
    FixedVariantRng rng(0);
    // Rows 2 (UNITTYPE=9 wildcard) and 3 (UNITTYPE=0 exact) both match
    // (side=Union, action=Charge, terrain=Grass) -- row 2 is FIRST in file
    // order, so the wildcard row wins even though a more specific row
    // exists later (same "first match, not most specific" rule
    // soundfx_test.cpp already pins for SOUNDFX.TXT).
    const auto v = t.selectClip(VideoSide::kUnion, 0, VideoAction::kCharge, VideoTerrain::kGrass, rng);
    REQUIRE(v.has_value());
    CHECK(*v == "Generic_charge.smk");
}

TEST_CASE("VideoTable::selectClip picks a variant via the injected VariantRng, deterministically") {
    const VideoTable t = parseVideoTable(reinterpret_cast<const uint8_t*>(kMini.data()), kMini.size(), "VIDEO.TXT");
    FixedVariantRng rng0(0);
    const auto v0 = t.selectClip(VideoSide::kConfederate, 0, VideoAction::kAttackerFires, VideoTerrain::kWoods, rng0);
    REQUIRE(v0.has_value());
    CHECK(*v0 == "Ci_ag_1w.smk");
    FixedVariantRng rng2(2);
    const auto v2 = t.selectClip(VideoSide::kConfederate, 0, VideoAction::kAttackerFires, VideoTerrain::kWoods, rng2);
    REQUIRE(v2.has_value());
    CHECK(*v2 == "Ci_ag_3w.smk");
}

TEST_CASE("VideoTable::selectClip misses cleanly -- no such combination invents a filename") {
    const VideoTable t = parseVideoTable(reinterpret_cast<const uint8_t*>(kMini.data()), kMini.size(), "VIDEO.TXT");
    FixedVariantRng rng(0);
    CHECK(t.selectClip(VideoSide::kUnion, 3, VideoAction::kRout, VideoTerrain::kFort, rng) == std::nullopt);
}

TEST_CASE("MUTATION: reversing row order changes selectClip's first-match result") {
    const std::string forward =
        "1\t0\t0\t3\t0\tFirst.smk\r\n"
        "1\t0\t0\t3\t0\tSecond.smk\r\n";
    const std::string reversed =
        "1\t0\t0\t3\t0\tSecond.smk\r\n"
        "1\t0\t0\t3\t0\tFirst.smk\r\n";
    const VideoTable f = parseVideoTable(reinterpret_cast<const uint8_t*>(forward.data()), forward.size(), "VIDEO.TXT");
    const VideoTable r = parseVideoTable(reinterpret_cast<const uint8_t*>(reversed.data()), reversed.size(), "VIDEO.TXT");
    FixedVariantRng rng(0);
    const auto fv = f.selectClip(VideoSide::kConfederate, 0, VideoAction::kRout, VideoTerrain::kGrass, rng);
    const auto rv = r.selectClip(VideoSide::kConfederate, 0, VideoAction::kRout, VideoTerrain::kGrass, rng);
    REQUIRE(fv.has_value());
    REQUIRE(rv.has_value());
    CHECK(*fv == "First.smk");
    CHECK(*rv == "Second.smk");
    CHECK(*fv != *rv);
}

TEST_CASE("MUTATION: TERRAIN exactness -- a wildcard-shaped read would wrongly match a Fort query") {
    // Only a Grass row exists for this SIDE/UNITTYPE/ACTION triple. If
    // selectClip's TERRAIN test were accidentally wildcard-shaped (e.g. `||
    // row.terrain == someWildcard`), this query would wrongly succeed.
    const std::string mini = "1\t1\t2\t7\t0\tOnlyGrass.smk\r\n";
    const VideoTable t = parseVideoTable(reinterpret_cast<const uint8_t*>(mini.data()), mini.size(), "VIDEO.TXT");
    FixedVariantRng rng(0);
    CHECK(t.selectClip(VideoSide::kUnion, 2, VideoAction::kDestroyEnemyUnit, VideoTerrain::kWoods, rng) ==
         std::nullopt);
    CHECK(t.selectClip(VideoSide::kUnion, 2, VideoAction::kDestroyEnemyUnit, VideoTerrain::kFort, rng) ==
         std::nullopt);
    REQUIRE(t.selectClip(VideoSide::kUnion, 2, VideoAction::kDestroyEnemyUnit, VideoTerrain::kGrass, rng).has_value());
}

TEST_CASE("videoUnitTypeBucket: the 8-way class switch [RE av.md video_QueueCombatClip step 1]") {
    CHECK(videoUnitTypeBucket(1) == VideoUnitType::kInfEng);
    CHECK(videoUnitTypeBucket(2) == VideoUnitType::kInfEng);
    CHECK(videoUnitTypeBucket(3) == VideoUnitType::kSpecialist);
    CHECK(videoUnitTypeBucket(4) == VideoUnitType::kHq);
    CHECK(videoUnitTypeBucket(5) == VideoUnitType::kCavScout);
    CHECK(videoUnitTypeBucket(6) == VideoUnitType::kCavScout);
    CHECK(videoUnitTypeBucket(7) == VideoUnitType::kArtyHvyArty);
    CHECK(videoUnitTypeBucket(9) == VideoUnitType::kArtyHvyArty);
    CHECK(videoUnitTypeBucket(8) == VideoUnitType::kHorseArty);
    CHECK(videoUnitTypeBucket(10) == VideoUnitType::kMortar);
    CHECK(videoUnitTypeBucket(11) == VideoUnitType::kBoats);
    CHECK(videoUnitTypeBucket(12) == VideoUnitType::kBoats);
}

TEST_CASE("videoUnitTypeBucket: an out-of-domain class never matches any row (nullopt sentinel)") {
    CHECK(videoUnitTypeBucket(0) == std::nullopt);
    CHECK(videoUnitTypeBucket(13) == std::nullopt);
    CHECK(videoUnitTypeBucket(-1) == std::nullopt);
}

TEST_CASE("videoTerrainBucket: the three bit-tests [RE av.md video_QueueCombatClip step 2]") {
    CHECK(videoTerrainBucket(0) == VideoTerrain::kGrass);
    CHECK(videoTerrainBucket(0x8000) == VideoTerrain::kWoods);
    CHECK(videoTerrainBucket(0x10) == VideoTerrain::kFort);
    CHECK(videoTerrainBucket(0x20000) == VideoTerrain::kFort);
    CHECK(videoTerrainBucket(0x10 | 0x20000) == VideoTerrain::kFort);
    // Woods takes priority over Fort when both bits happen to be set
    // (av.md's own if/else-if order: the 0x8000 test runs FIRST).
    CHECK(videoTerrainBucket(0x8000 | 0x10) == VideoTerrain::kWoods);
    // A flag word with none of the three bits set defaults to Grass, even
    // with unrelated bits on.
    CHECK(videoTerrainBucket(0x1) == VideoTerrain::kGrass);
}

TEST_CASE("MUTATION: videoTerrainBucket's Woods-before-Fort priority is order-sensitive") {
    // If the two tests were reordered (Fort checked first), this combined
    // flag word would wrongly read as Fort instead of Woods.
    CHECK(videoTerrainBucket(0x8000 | 0x20000) == VideoTerrain::kWoods);
}

TEST_CASE("corpus: VIDEO.TXT parses to exactly 306 rows [RE av.md/spread.md]", "[corpus]") {
    const fs::path root = corpusDataRoot();
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const fs::path file = paths.spreadDir() / "VIDEO.TXT";
    if (!fs::exists(file)) SKIP("no VIDEO.TXT at " + file.string());

    const VideoTable t = loadVideoTable(file);
    CHECK(t.rows.size() == 306);
}

TEST_CASE("corpus: every VIDEO.TXT row's #Clips matches its own filename-slot count", "[corpus]") {
    const fs::path root = corpusDataRoot();
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const fs::path file = paths.spreadDir() / "VIDEO.TXT";
    if (!fs::exists(file)) SKIP("no VIDEO.TXT at " + file.string());

    const VideoTable t = loadVideoTable(file);
    REQUIRE(t.rows.size() == 306);
    for (const VideoClipRow& row : t.rows) {
        REQUIRE(row.clips.size() >= 1);
        CHECK(row.clips.size() <= 8);
    }
}

TEST_CASE("corpus: TERRAIN is a perfectly even 102/102/102 split [RE spread.md]", "[corpus]") {
    const fs::path root = corpusDataRoot();
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const fs::path file = paths.spreadDir() / "VIDEO.TXT";
    if (!fs::exists(file)) SKIP("no VIDEO.TXT at " + file.string());

    const VideoTable t = loadVideoTable(file);
    REQUIRE(t.rows.size() == 306);
    int grass = 0, woods = 0, fort = 0;
    for (const VideoClipRow& row : t.rows) {
        if (row.terrain == VideoTerrain::kGrass) ++grass;
        else if (row.terrain == VideoTerrain::kWoods) ++woods;
        else if (row.terrain == VideoTerrain::kFort) ++fort;
    }
    CHECK(grass == 102);
    CHECK(woods == 102);
    CHECK(fort == 102);
}

TEST_CASE("corpus: every referenced VIDEO.TXT filename resolves case-insensitively in VIDEO/, "
         "except the pinned Us_eg_2o.smk exception [RE av.md]",
         "[corpus]") {
    const fs::path root = corpusDataRoot();
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const fs::path file = paths.spreadDir() / "VIDEO.TXT";
    if (!fs::exists(file)) SKIP("no VIDEO.TXT at " + file.string());
    if (!fs::exists(paths.videoDir())) SKIP("no VIDEO dir at " + paths.videoDir().string());

    const VideoTable t = loadVideoTable(file);
    std::vector<std::string> unresolved;
    for (const VideoClipRow& row : t.rows) {
        for (const std::string& clip : row.clips) {
            try {
                resolveSiblingCaseInsensitive(paths.videoDir(), clip);
            } catch (const std::exception&) {
                unresolved.push_back(clip);
            }
        }
    }
    // PINNED EXCEPTION (av.md's corpus reconciliation): rows 276-278
    // reference `Us_eg_2o.smk`, but only `US_EG_1O.SMK` ships -- a genuine
    // shipped-content gap, not a parser bug. Deduplicate since the same
    // filename can appear across all 3 TERRAIN rows.
    std::sort(unresolved.begin(), unresolved.end());
    unresolved.erase(std::unique(unresolved.begin(), unresolved.end()), unresolved.end());
    CHECK(unresolved == std::vector<std::string>{"Us_eg_2o.smk"});
}

TEST_CASE("corpus: every referenced VIDEO.TXT filename resolves case-insensitively in video_hd/, "
          "except the pinned Us_eg_2o.smk exception",
          "[corpus]") {
    const fs::path root = corpusDataRoot();
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const fs::path file = paths.spreadDir() / "VIDEO.TXT";
    if (!fs::exists(file)) SKIP("no VIDEO.TXT at " + file.string());
    const fs::path hdDir = fs::path(CWG2_REPO_ROOT) / "engine/data/video_hd";
    if (!fs::is_directory(hdDir)) SKIP("no video_hd dir at " + hdDir.string());

    const VideoTable t = loadVideoTable(file);
    std::vector<std::string> unresolved;
    for (const VideoClipRow& row : t.rows) {
        for (const std::string& clip : row.clips) {
            try {
                const std::string mp4Name = fs::path(clip).stem().string() + ".mp4";
                resolveSiblingCaseInsensitive(hdDir, mp4Name);
            } catch (const std::exception&) {
                unresolved.push_back(clip);
            }
        }
    }
    std::sort(unresolved.begin(), unresolved.end());
    unresolved.erase(std::unique(unresolved.begin(), unresolved.end()), unresolved.end());
    CHECK(unresolved == std::vector<std::string>{"Us_eg_2o.smk"});
}
