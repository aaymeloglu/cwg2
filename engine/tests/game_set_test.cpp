// Tests for the Stage 4 aggregate loaders (game_set.h). The corpus-backed
// cases use the same CWG2_DATA/skip convention as corpus_gamedata_test.cpp;
// the resilience/failure cases synthesize small trees under a temp dir so they
// run even without the shipped data present.
#include <catch2/catch_test_macros.hpp>

#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <string>

#include "catch2/matchers/catch_matchers_string.hpp"
#include "corpus_util.h"
#include "gamedata/game_set.h"
#include "gamedata/resolve_sibling.h"

namespace fs = std::filesystem;
using namespace cwg2;
using Catch::Matchers::ContainsSubstring;
using cwg2::test::corpusDataRoot;

namespace {

// RAII temp directory: created with a name unique to this process and call
// (pid + a process-wide counter, so parallel `ctest -j` runs of the same binary
// don't collide), and removed on destruction so a failed REQUIRE never leaks
// it. Tasks 18–21 copy this file's tmp-tree pattern, so the hygiene is load-
// bearing precedent.
class TempDir {
public:
    explicit TempDir(const std::string& label) {
        static std::atomic<int> counter{0};
        path_ = fs::temp_directory_path() /
                ("cwg2_" + label + "_" + std::to_string(::getpid()) + "_" +
                 std::to_string(counter.fetch_add(1)));
        fs::remove_all(path_);
        fs::create_directories(path_);
    }
    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path_, ec);  // best-effort; a destructor must not throw
    }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;

    const fs::path& path() const { return path_; }
    fs::path operator/(const std::string& child) const { return path_ / child; }

private:
    fs::path path_;
};

// The gamedata root is .../CWG2DATA (GameDataPaths::root), one level below the
// iso image root the corpus tests walk.
fs::path corpusRootOrSkip() {
    fs::path root = corpusDataRoot() / "CWG2DATA";
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    return root;
}

// Serialize a manifest back to .NSC text (all eight keys are required by the
// parser). Used to synthesize a manifest that names a file we did not create.
void writeManifest(const fs::path& path, const ScenarioManifest& m) {
    std::ofstream f(path, std::ios::binary);
    f << "scenario=" << m.scenario << "\r\n"
      << "maplabel=" << m.maplabel << "\r\n"
      << "terrmod=" << m.terrmod << "\r\n"
      << "maphex=" << m.maphex << "\r\n"
      << "mapdesc=" << m.mapdesc << "\r\n"
      << "leader=" << m.leader << "\r\n"
      << "unitdata=" << m.unitdata << "\r\n"
      << "org=" << m.org << "\r\n";
}

void writeFile(const fs::path& path, const std::string& contents) {
    std::ofstream f(path, std::ios::binary);
    f << contents;
}

}  // namespace

TEST_CASE("listScenarios enumerates every bundled .NSC with its .SCF metadata") {
    const GameDataPaths paths = cwg2::test::bundledGamePaths();
    const auto list = listScenarios(paths);
    REQUIRE(list.entries.size() == 213);
    REQUIRE(list.problems.empty());  // the shipped corpus is clean
    for (const auto& e : list.entries) {
        REQUIRE(!e.info.fullName.empty());
        REQUIRE(!e.manifestPath.empty());
        INFO(e.manifestPath.string());
        REQUIRE_NOTHROW(loadScenarioSet(paths, e.manifestPath));
    }
    // Sorted by fullName (the UI list order).
    REQUIRE(std::is_sorted(
        list.entries.begin(), list.entries.end(),
        [](const ScenarioListEntry& a, const ScenarioListEntry& b) {
            return a.info.fullName < b.info.fullName;
        }));
}

TEST_CASE("loadScenarioSet cross-validates MHX against MPF dimensions") {
    const fs::path root = corpusRootOrSkip();
    const GameDataPaths paths{root};
    const auto list = listScenarios(paths);
    REQUIRE(list.entries.size() >= 3);
    for (size_t i = 0; i < 3; ++i) {
        const auto set = loadScenarioSet(paths, list.entries[i].manifestPath);
        REQUIRE(set.map.info.xsize > 0);
        REQUIRE(set.map.info.ysize > 0);
        REQUIRE(set.map.hexes.size() ==
                size_t(set.map.info.xsize) * set.map.info.ysize);
        // Stage 9 T4: the .NSC path this set was loaded from, stashed for
        // save/load's own scenario identity (game_set.h's manifestPath
        // citation) -- must be the EXACT path passed in, not merely
        // non-empty.
        CHECK(set.manifestPath == list.entries[i].manifestPath);
    }
}

TEST_CASE("loadScenarioSet fails loudly on a manifest naming a missing file") {
    const fs::path root = corpusRootOrSkip();
    const GameDataPaths paths{root};
    const auto list = listScenarios(paths);
    REQUIRE(!list.entries.empty());
    const fs::path realNsc = list.entries.front().manifestPath;
    const ScenarioManifest real = loadScenarioManifest(realNsc);
    const fs::path srcDir = realNsc.parent_path();

    const TempDir tmp{"missing"};
    // Copy the siblings loadScenarioSet reads first (scenario .SCF, map .MPF) so
    // that the load only stumbles on the deliberately-absent .MHX.
    fs::copy_file(srcDir / real.scenario, tmp / real.scenario);
    fs::copy_file(srcDir / real.mapdesc, tmp / real.mapdesc);
    ScenarioManifest broken = real;
    broken.maphex = "MISSING.MHX";
    const fs::path brokenNsc = tmp / "BROKEN.NSC";
    writeManifest(brokenNsc, broken);

    REQUIRE_THROWS_WITH(loadScenarioSet(paths, brokenNsc),
                        ContainsSubstring("MISSING.MHX"));
}

TEST_CASE("loadScenarioSet's cross-check names both files and both hex counts") {
    const fs::path root = corpusRootOrSkip();
    const GameDataPaths paths{root};
    const auto list = listScenarios(paths);
    REQUIRE(!list.entries.empty());
    const fs::path realNsc = list.entries.front().manifestPath;
    const ScenarioManifest real = loadScenarioManifest(realNsc);
    const fs::path srcDir = realNsc.parent_path();
    // The real, consistent map: its hex count is what the doctored MPF will
    // disagree with.
    const ScenarioSet good = loadScenarioSet(paths, realNsc);
    const size_t hexCount = good.map.hexes.size();
    const int xsize = good.map.info.xsize;
    const int ysize = good.map.info.ysize;
    const size_t wrongProduct = size_t(xsize) * (ysize + 1);  // ysize+1 => count mismatch
    REQUIRE(wrongProduct != hexCount);

    const TempDir tmp{"crosscheck"};
    // Real .SCF and .MHX (so hexCount stays intact); a doctored .MPF whose
    // dimensions no longer match the hex count.
    fs::copy_file(srcDir / real.scenario, tmp / real.scenario);
    fs::copy_file(srcDir / real.maphex, tmp / real.maphex);
    writeFile(tmp / real.mapdesc, "xsize=" + std::to_string(xsize) + "\r\nysize=" +
                                      std::to_string(ysize + 1) + "\r\ndescription=BROKEN\r\n");
    const fs::path brokenNsc = tmp / "BROKEN.NSC";
    writeManifest(brokenNsc, real);

    REQUIRE_THROWS_WITH(loadScenarioSet(paths, brokenNsc),
                        ContainsSubstring(real.maphex) && ContainsSubstring(real.mapdesc) &&
                            ContainsSubstring(std::to_string(hexCount)) &&
                            ContainsSubstring(std::to_string(wrongProduct)));
}

TEST_CASE("listScenarios reports unparseable entries without aborting the listing") {
    const fs::path root = corpusRootOrSkip();
    const GameDataPaths srcPaths{root};
    const auto real = listScenarios(srcPaths);
    REQUIRE(!real.entries.empty());
    const fs::path realNsc = real.entries.front().manifestPath;
    const ScenarioManifest realManifest = loadScenarioManifest(realNsc);
    const fs::path srcDir = realNsc.parent_path();

    const TempDir tmp{"resilience"};
    const fs::path sceneDir = tmp / "SCENARIO";
    fs::create_directories(sceneDir);
    // One good scenario: copy its .NSC and the .SCF it names (listScenarios only
    // reads those two of the eight siblings).
    fs::copy_file(realNsc, sceneDir / "GOOD.NSC");
    fs::copy_file(srcDir / realManifest.scenario, sceneDir / realManifest.scenario);
    // One broken scenario: a manifest whose .SCF is not parseable.
    ScenarioManifest bad = realManifest;
    bad.scenario = "BAD.SCF";
    writeManifest(sceneDir / "BAD.NSC", bad);
    writeFile(sceneDir / "BAD.SCF", "this is not a valid scf\r\n");

    const GameDataPaths paths{tmp.path()};
    const auto list = listScenarios(paths);
    REQUIRE(list.entries.size() == 1);
    REQUIRE(list.problems.size() == 1);
    REQUIRE_THAT(list.problems.front(), ContainsSubstring("BAD.SCF"));
}

TEST_CASE("listScenarios on a nonexistent root reports the directory as a problem") {
    // No corpus needed: a bad data root must degrade to an empty, annotated
    // listing instead of throwing (Tasks 17/18 call this at menu open).
    const TempDir tmp{"noroot"};
    const GameDataPaths paths{tmp / "does-not-exist"};
    const auto list = listScenarios(paths);
    REQUIRE(list.entries.empty());
    REQUIRE(list.problems.size() == 1);
    REQUIRE_THAT(list.problems.front(), ContainsSubstring("SCENARIO"));
}

TEST_CASE("listCampaigns enumerates all bundled .CMP files with battle tables") {
    const GameDataPaths paths = cwg2::test::bundledGamePaths();
    const auto list = listCampaigns(paths);
    REQUIRE(list.entries.size() == 17);
    REQUIRE(list.problems.empty());
    for (const auto& c : list.entries) {
        REQUIRE(!c.info.fullName.empty());
        REQUIRE(!c.battles.rows.empty());
        CHECK(fs::is_regular_file(resolveSiblingCaseInsensitive(paths.campaignDir(), c.info.portrait)));
    }
    REQUIRE(std::is_sorted(
        list.entries.begin(), list.entries.end(),
        [](const CampaignListEntry& a, const CampaignListEntry& b) {
            return a.info.fullName < b.info.fullName;
        }));
}

TEST_CASE("listCampaigns reports unparseable entries without aborting the listing") {
    const fs::path root = corpusRootOrSkip();
    const GameDataPaths srcPaths{root};
    const auto real = listCampaigns(srcPaths);
    REQUIRE(!real.entries.empty());
    const fs::path realCmp = real.entries.front().cmpPath;
    const std::string btlName = real.entries.front().info.database;
    const fs::path srcDir = realCmp.parent_path();

    const TempDir tmp{"camp_resilience"};
    const fs::path campDir = tmp / "CAMPAIGN";
    fs::create_directories(campDir);
    // One good campaign: copy its .CMP and the .BTL it names (listCampaigns
    // reads exactly those two).
    fs::copy_file(realCmp, campDir / "GOOD.CMP");
    fs::copy_file(srcDir / btlName, campDir / btlName);
    // One broken campaign: a .CMP that is not parseable.
    writeFile(campDir / "BAD.CMP", "this is not a valid cmp\r\n");

    const GameDataPaths paths{tmp.path()};
    const auto list = listCampaigns(paths);
    REQUIRE(list.entries.size() == 1);
    REQUIRE(list.problems.size() == 1);
    REQUIRE_THAT(list.problems.front(), ContainsSubstring("BAD.CMP"));
}

TEST_CASE("loadScenarioMap reads no roster file (pins-reload §8)", "[stage40]") {
    const fs::path root = corpusRootOrSkip();
    const GameDataPaths paths{root};
    const fs::path realNsc = findScenarioManifestByStem(paths, "BULL1");
    REQUIRE(!realNsc.empty());
    const ScenarioManifest m = loadScenarioManifest(realNsc);
    const fs::path srcDir = realNsc.parent_path();
    const TempDir tmp{"mapOnly"};
    for (const std::string& f : {m.scenario, m.mapdesc, m.maphex, m.terrmod, m.maplabel})
        fs::copy_file(resolveSiblingCaseInsensitive(srcDir, f), tmp / f);
    const fs::path nsc = tmp / "MAPONLY.NSC";
    writeManifest(nsc, m);  // names the .UDT, .LDR and .ORG, which are absent here

    const ScenarioSet map = loadScenarioMap(paths, nsc);
    CHECK(map.roster.units.empty());
    CHECK(map.roster.orgs.empty());
    CHECK(map.manifestPath == nsc);
    CHECK_THROWS(loadScenarioSet(paths, nsc));
    const ScenarioSet full = loadScenarioSet(paths, realNsc);
    CHECK(map.map.hexes.size() == full.map.hexes.size());
    CHECK(map.info.fullName == full.info.fullName);
    CHECK(map.labels.entries.size() == full.labels.entries.size());
    CHECK(map.ranks.rows.size() == full.ranks.rows.size());
}

TEST_CASE("loadCampaignBattleSet resolves the given records over the map part", "[stage40]") {
    const fs::path root = corpusRootOrSkip();
    const GameDataPaths paths{root};
    const fs::path nsc = findScenarioManifestByStem(paths, "BULL1");
    REQUIRE(!nsc.empty());
    const ScenarioSet full = loadScenarioSet(paths, nsc);
    RosterRecords records = loadRosterRecords(nsc);
    // A carried org absent from this battle's files still joins the roster, in table order.
    OrgRecord carried = records.orgs.front();
    carried.id = 99000;
    records.orgs.push_back(carried);
    const ScenarioSet set = loadCampaignBattleSet(paths, nsc, records);
    REQUIRE(set.roster.orgs.size() == full.roster.orgs.size() + 1);
    CHECK(set.roster.orgs.back().id == 99000);
    CHECK(set.roster.orgIndexById(99000) == int(full.roster.orgs.size()));
    REQUIRE(set.roster.units.size() == full.roster.units.size());
    CHECK(set.roster.leaders == full.roster.leaders);
    CHECK(set.map.hexes.size() == full.map.hexes.size());
    for (size_t i = 0; i < set.roster.units.size(); ++i)
        CHECK(set.roster.weaponIndex(set.roster.units[i]) == full.roster.weaponIndex(full.roster.units[i]));
}
