// Corpus + referential-integrity tests for the typed game-data layer.
// Same CWG2_DATA/SKIP convention as corpus_test.cpp.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

#include "gamedata/map.h"
#include "gamedata/roster.h"
#include "gamedata/scenario.h"

namespace fs = std::filesystem;
using namespace cwg2;

namespace {

fs::path dataRoot() {
    if (const char* env = std::getenv("CWG2_DATA")) return fs::path(env);
    return fs::path(CWG2_REPO_ROOT) / "iso";
}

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

}  // namespace

TEST_CASE("corpus: every NSC manifest parses and its targets exist", "[corpus]") {
    const fs::path root = dataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const auto files = collect(root, ".nsc");
    CHECK(files.size() == 213);
    for (const auto& f : files) {
        INFO(f.string());
        const ScenarioManifest m = loadScenarioManifest(f);
        const fs::path dir = f.parent_path();
        for (const std::string& target :
             {m.scenario, m.maplabel, m.terrmod, m.maphex, m.mapdesc, m.leader,
              m.unitdata, m.org}) {
            INFO("target: " + target);
            CHECK(fs::exists(dir / target));
        }
    }
}

TEST_CASE("corpus: every SCF parses", "[corpus]") {
    const fs::path root = dataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const auto files = collect(root, ".scf");
    CHECK(files.size() == 213);
    for (const auto& f : files) {
        INFO(f.string());
        const ScenarioInfo s = loadScenarioInfo(f);
        CHECK(!s.fullName.empty());
        CHECK((s.firstPlayer == 0 || s.firstPlayer == 1));
        CHECK(s.firstTurn.year >= 1861);
        CHECK(s.firstTurn.year <= 1866);
        CHECK(s.firstTurn.month >= 1);
        CHECK(s.firstTurn.month <= 12);
        CHECK(s.firstTurn.day >= 1);
        CHECK(s.firstTurn.day <= 31);
        CHECK(s.vp.size() == 2);
        CHECK(s.supply.size() == 2);
        CHECK(s.morale.size() == 2);
    }
}

TEST_CASE("corpus: every MPF parses with sane dimensions", "[corpus]") {
    const fs::path root = dataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const auto files = collect(root, ".mpf");
    CHECK(files.size() == 213);
    for (const auto& f : files) {
        INFO(f.string());
        const MapInfo m = loadMapInfo(f);
        // Editor limits per Read_Map.wri: 25x20 min, 100x100 max (+1 slack
        // observed in shipped data — assert the loose bound and record reality).
        CHECK(m.xsize >= 20);
        CHECK(m.xsize <= 101);
        CHECK(m.ysize >= 19);
        CHECK(m.ysize <= 101);
    }
}

TEST_CASE("corpus: every MHX parses and matches its MPF dimensions", "[corpus]") {
    const fs::path root = dataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const auto files = collect(root, ".mhx");
    CHECK(files.size() == 215);  // 213 scenarios + 2 saves
    for (const auto& f : files) {
        INFO(f.string());
        const auto hexes = loadMapHexes(f);
        CHECK(!hexes.empty());
        // Scenario MHX pairs with an MPF of the same stem; save MHX pairs via
        // its SAF, so only check when the sibling MPF exists.
        fs::path mpf = f;
        mpf.replace_extension(".MPF");
        if (fs::exists(mpf)) {
            const MapInfo info = loadMapInfo(mpf);
            CHECK(hexes.size() == size_t(info.xsize) * info.ysize);
        }
    }
}

TEST_CASE("corpus: every TMD and MLB parses", "[corpus]") {
    const fs::path root = dataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const auto tmds = collect(root, ".tmd");
    CHECK(tmds.size() == 213);
    for (const auto& f : tmds) {
        INFO(f.string());
        (void)loadTerrainMods(f);
    }
    const auto mlbs = collect(root, ".mlb");
    CHECK(mlbs.size() == 213);
    for (const auto& f : mlbs) {
        INFO(f.string());
        (void)loadMapLabels(f);
    }
}

TEST_CASE("corpus: UDT/LDR/ORG parse; unit references resolve", "[corpus]") {
    const fs::path root = dataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const auto udts = collect(root, ".udt");
    const auto ldrs = collect(root, ".ldr");
    const auto orgs = collect(root, ".org");
    CHECK(udts.size() == 215);
    CHECK(ldrs.size() == 215);
    CHECK(orgs.size() == 215);
    // Per-scenario referential integrity: unit.parentOrgId exists in the
    // sibling ORG; unit.leaderId exists in the sibling LDR (99999 = none).
    //
    // Referential joins characterized against the shipped corpus (measured
    // 2026-07-05). The column identification is verified correct — e.g.
    // 2FRED1.UDT unit 1000's leaderId 10077 and parentOrgId 1001 resolve
    // exactly to 2FRED1.LDR id 10077 and 2FRED1.ORG id 1001 — and standalone
    // scenarios resolve fully. Campaign-series scenarios (Vicksburg, NHOPE,
    // CHICK, ...) reference (a) a closed set of 15 org ids never
    // materialized in their sibling ORG files (checked: none appear in ANY
    // of NHOPE1-5's five .ORG files) — suspected fixed corps/army echelon
    // codes; cross-reference against RANK/BRANCH rule tables is a Task 9/10
    // question — and (b) senior leaders defined in earlier battles of the
    // series (96 distinct ids, mostly >=10000; campaign databases carry over
    // per Read_Arm.wri). Totals pinned so any regression in either direction
    // fails loudly; revisit once the echelon-code hypothesis is resolved.
    static const std::set<int> kEchelonOrgIds = {1001, 1002, 1003, 1004, 1005,
                                                 1006, 1007, 1008, 1009, 1010,
                                                 1011, 1012, 2001, 2002, 2003};
    size_t unresolvedLeaders = 0, unresolvedOrgs = 0;
    for (const auto& u : udts) {
        INFO(u.string());
        const auto units = loadUnits(u);
        CHECK(!units.empty());
        fs::path ldr = u, org = u;
        ldr.replace_extension(".LDR");
        org.replace_extension(".ORG");
        if (!fs::exists(ldr) || !fs::exists(org)) continue;  // save-dir naming differs
        std::set<int> leaderIds, orgIds;
        for (const auto& l : loadLeaders(ldr)) leaderIds.insert(l.id);
        for (const auto& o : loadOrgs(org)) orgIds.insert(o.id);
        for (const auto& unit : units) {
            if (unit.leaderId != 99999 && leaderIds.count(unit.leaderId) == 0)
                ++unresolvedLeaders;
            if (unit.parentOrgId != 99999 && orgIds.count(unit.parentOrgId) == 0) {
                INFO(u.string() + ": unit " + std::to_string(unit.id) +
                     " parentOrgId " + std::to_string(unit.parentOrgId));
                CHECK(kEchelonOrgIds.count(unit.parentOrgId) == 1);  // misses stay in the closed set
                ++unresolvedOrgs;
            }
        }
    }
    CHECK(unresolvedLeaders == 1477);
    CHECK(unresolvedOrgs == 7181);
}
