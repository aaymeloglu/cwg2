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
    // Investigated finding (this is a corpus characteristic, not a mapping
    // bug): of ~15,982 units across all 215 UDT files, 1,477 leaderId joins
    // (180 files) and 7,181 parentOrgId joins (110 files) fail to resolve.
    // The column identification itself is verified correct — e.g. 2FRED1.UDT
    // unit 1000's leaderId 10077 and parentOrgId 1001 resolve exactly to
    // 2FRED1.LDR id 10077 and 2FRED1.ORG id 1001 — and most single-battle
    // scenarios (2FRED1, WILDER5, ...) resolve cleanly or nearly so. The
    // failures concentrate in multi-stage campaign series (VICKS/2VICKS/
    // 3VICKS "Vicksburg", NHOPE "New Hope Church", CHICK "Chickamauga", ...).
    // Every one of the 7,181 missing parentOrgId values is drawn from the
    // same small closed set {1001..1012, 2001..2003} (checked: none of these
    // ids appear in ANY of NHOPE1-5's five sibling .ORG files), consistent
    // with those being fixed corps/division "echelon slot" codes the engine
    // recognizes structurally rather than literal per-scenario ORG rows —
    // those scenarios simply never declare an ORG record for the top
    // echelons, only for numbered leaf brigades/regiments. The 1,477 missing
    // leaderId values are more scattered (96 distinct ids, mostly >=10000)
    // but cluster in the same campaign families, consistent with senior
    // leaders being defined once (elsewhere, not yet located) rather than
    // redeclared per stage. Left as CHECK (not REQUIRE, per plan) so this
    // documents the finding without masking it or guessing at a fix.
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
            INFO("unit " + std::to_string(unit.id) + " '" + unit.name + "'");
            if (unit.leaderId != 99999) CHECK(leaderIds.count(unit.leaderId) == 1);
            if (unit.parentOrgId != 99999) CHECK(orgIds.count(unit.parentOrgId) == 1);
        }
    }
}
