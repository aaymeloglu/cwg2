// Corpus + referential-integrity tests for the typed game-data layer.
// Same CWG2_DATA/SKIP convention as corpus_test.cpp.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdlib>
#include <filesystem>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "assets/file_bytes.h"
#include "assets/ini.h"
#include "assets/lbm.h"
#include "gamedata/campaign.h"
#include "gamedata/game_set.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/map.h"
#include "gamedata/roster.h"
#include "gamedata/scenario.h"
#include "gamedata/spread.h"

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

// Column 0 of a SPREAD rule table, as an id set. Several tables (WEAPON.TXT
// notably) interleave non-numeric comment/section rows with real id rows;
// those are silently skipped rather than treated as an error here — this
// helper builds a *lookup set* for join-checking, not a strict parse.
std::set<int> idColumn(const SpreadTable& t) {
    std::set<int> out;
    for (const auto& row : t.rows) {
        if (row.empty()) continue;
        int value = 0;
        const auto [ptr, ec] = std::from_chars(row[0].data(), row[0].data() + row[0].size(), value);
        if (ec == std::errc() && ptr == row[0].data() + row[0].size()) out.insert(value);
    }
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

TEST_CASE("corpus: every MHX parses; scenario maps cross-validate via loadScenarioSet",
          "[corpus]") {
    const fs::path root = dataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    CHECK(collect(root, ".mhx").size() == 215);  // 213 scenarios + 2 saves
    const GameDataPaths paths{root / "CWG2DATA"};
    // tileId (field 1) ⊆ SPREAD/TILEINFO.TXT's id column — verified
    // corpus-wide (docs/formats/mhx.md).
    const std::set<int> tileIds =
        idColumn(loadSpreadTable(paths.spreadDir() / "TILEINFO.TXT"));

    // Scenario maps go through the library aggregate, which performs the
    // MHX↔MPF hex-count cross-check internally (a mismatch throws, naming both
    // files and both counts). We then verify the two invariants the aggregate
    // deliberately does NOT: tileId ⊆ TILEINFO, and the grid orientation.
    const auto manifests = collect(root, ".nsc");
    CHECK(manifests.size() == 213);
    size_t hexesChecked = 0;
    for (const auto& nsc : manifests) {
        INFO(nsc.string());
        const ScenarioSet set = loadScenarioSet(paths, nsc);
        CHECK(!set.map.hexes.empty());
        for (const auto& h : set.map.hexes) CHECK(tileIds.count(h.tileId) == 1);
        // hexId == column*100 + row, using this map's own dimensions and the
        // file's column-major storage order (index i -> column = i/ysize,
        // row = i%ysize) — verified corpus-wide, pins the grid orientation per
        // Read_Map.wri (docs/formats/mhx.md).
        for (size_t i = 0; i < set.map.hexes.size(); ++i) {
            const int column = int(i / size_t(set.map.info.ysize));
            const int row = int(i % size_t(set.map.info.ysize));
            CHECK(set.map.hexes[i].hexId == column * 100 + row);
        }
        hexesChecked += set.map.hexes.size();
    }
    CHECK(hexesChecked == 615462);  // 213 scenario MHX files' total hex count

    // Save-game MHX have no .NSC/.MPF pairing (they load via their .SAF), so the
    // aggregate never reaches them; parse them directly for the same
    // tile-id/non-empty coverage the scenario pass gives.
    size_t saveMhx = 0;
    for (const auto& f : collect(root, ".mhx")) {
        fs::path mpf = f;
        mpf.replace_extension(".MPF");
        if (fs::exists(mpf)) continue;  // scenario MHX, covered above
        INFO(f.string());
        const auto hexes = loadMapHexes(f);
        CHECK(!hexes.empty());
        for (const auto& h : hexes) CHECK(tileIds.count(h.tileId) == 1);
        ++saveMhx;
    }
    CHECK(saveMhx == 2);  // 215 total MHX − 213 scenario MHX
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
    // Rule-table id sets for the joins pinned this stage (docs/formats/udt.md,
    // ldr.md, org.md): UDT/ORG weaponId -> WEAPON.TXT; LDR branchId ->
    // BRANCH.TXT; LDR rankId -> RANK.TXT; ORG's own parentOrgId, when it isn't
    // a sibling .ORG id, falls in UNITTYPE.TXT's id set exactly (the
    // campaign-series echelon-id finding below).
    const GameDataPaths paths{root / "CWG2DATA"};
    const fs::path spread = paths.spreadDir();
    const std::set<int> weaponIds = idColumn(loadSpreadTable(spread / "WEAPON.TXT"));
    const std::set<int> branchIds = idColumn(loadSpreadTable(spread / "BRANCH.TXT"));
    const std::set<int> rankIds = idColumn(loadSpreadTable(spread / "RANK.TXT"));
    const std::set<int> unitTypeIds = idColumn(loadSpreadTable(spread / "UNITTYPE.TXT"));
    size_t unresolvedLeaders = 0, unresolvedOrgs = 0;
    size_t unresolvedUdtWeapon = 0;
    size_t unresolvedOrgWeapon = 0, unresolvedOrgLeader = 0, unresolvedOrgParent = 0,
           unresolvedOrgPool = 0;
    size_t unresolvedLdrBranch = 0, unresolvedLdrRank = 0, unresolvedLdrCommand = 0;
    for (const auto& u : udts) {
        INFO(u.string());
        const auto units = loadUnits(u);
        CHECK(!units.empty());
        for (const auto& unit : units)
            if (weaponIds.count(unit.weaponId) == 0) ++unresolvedUdtWeapon;
        fs::path ldr = u, org = u;
        ldr.replace_extension(".LDR");
        org.replace_extension(".ORG");
        if (!fs::exists(ldr) || !fs::exists(org)) continue;  // save-dir naming differs
        std::set<int> leaderIds, orgIds, unitIds;
        const auto leaders = loadLeaders(ldr);
        const auto orgRecords = loadOrgs(org);
        for (const auto& l : leaders) leaderIds.insert(l.id);
        for (const auto& o : orgRecords) orgIds.insert(o.id);
        for (const auto& unit : units) unitIds.insert(unit.id);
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
        // LDR: branchId/rankId are unconditional rule-table joins; commandId
        // resolves to a sibling unit/org id or the 99999 "none" sentinel.
        for (const auto& l : leaders) {
            if (branchIds.count(l.branchId) == 0) ++unresolvedLdrBranch;
            if (rankIds.count(l.rankId) == 0) ++unresolvedLdrRank;
            if (l.commandId != 99999 && unitIds.count(l.commandId) == 0 &&
                orgIds.count(l.commandId) == 0)
                ++unresolvedLdrCommand;
        }
        // ORG: weaponId is a rule-table join; leaderId is unconditional
        // (never 99999); parentOrgId resolves to a sibling .ORG id or the
        // UNITTYPE.TXT echelon-id set; leaderPool entries resolve to a
        // sibling .LDR id or the 99999 "none" sentinel.
        for (const auto& o : orgRecords) {
            if (weaponIds.count(o.weaponId) == 0) ++unresolvedOrgWeapon;
            if (leaderIds.count(o.leaderId) == 0) ++unresolvedOrgLeader;
            if (orgIds.count(o.parentOrgId) == 0 && unitTypeIds.count(o.parentOrgId) == 0)
                ++unresolvedOrgParent;
            for (int poolId : o.leaderPool)
                if (poolId != 99999 && leaderIds.count(poolId) == 0) ++unresolvedOrgPool;
        }
    }
    CHECK(unresolvedLeaders == 1477);
    CHECK(unresolvedOrgs == 7181);
    CHECK(unresolvedUdtWeapon == 0);
    CHECK(unresolvedOrgWeapon == 9);    // all 9 are weapon id 152 in TUTOR1.ORG
    CHECK(unresolvedOrgLeader == 0);
    CHECK(unresolvedOrgParent == 0);
    CHECK(unresolvedOrgPool == 0);
    CHECK(unresolvedLdrBranch == 0);
    CHECK(unresolvedLdrRank == 0);
    CHECK(unresolvedLdrCommand == 1119);
}

TEST_CASE("corpus: campaigns — CMP, BTL, MRT-as-PBM, empty TXT", "[corpus]") {
    const fs::path root = dataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const auto cmps = collect(root, ".cmp");
    CHECK(cmps.size() == 17);
    for (const auto& f : cmps) {
        INFO(f.string());
        const CampaignInfo c = loadCampaignInfo(f);
        CHECK(!c.fullName.empty());
        // "database" (-> .BTL) and "portrait" (-> .MRT) both reference real
        // sibling files (case-insensitive filesystem makes exists() sufficient).
        CHECK(fs::exists(f.parent_path() / c.database));
        CHECK(fs::exists(f.parent_path() / c.portrait));
    }
    const auto btls = collect(root, ".btl");
    CHECK(btls.size() == 17);
    // BTL targets are mixed-case ("KernH") while scenario stems are uppercase
    // on disk — compare case-insensitively via lowercase normalization.
    auto lower = [](std::string s) {
        std::transform(s.begin(), s.end(), s.begin(),
                       [](unsigned char c) { return char(std::tolower(c)); });
        return s;
    };
    std::set<std::string> scenarioStems;
    for (const auto& s : collect(root, ".nsc"))
        scenarioStems.insert(lower(s.stem().string()));
    // BTL referential check, refined against corpus evidence (2026-07-05):
    //  - 13 of 17 files end with a fixed, byte-identical 5-row block whose
    //    "Current Battle" field is blank and whose outcome values are bare
    //    small integers ("1".."5") — a vestigial reference/legend table, not
    //    branching data (confirmed identical across e.g. 62_EAST.BTL and
    //    WILDERN.BTL). Rows with an empty `current` are that block; skipped.
    //  - "EC" ("End Campaign") is a sentinel outcome meaning no next battle,
    //    same role as the "99999" sentinel in the value column; skipped.
    //  - Some outcome fields name more than one scenario separated by
    //    whitespace (e.g. "Cross1 HarpFic1", "3Vicks4 Chick3h "): split on
    //    whitespace and resolve each token independently.
    size_t checkedOutcomes = 0;
    for (const auto& f : btls) {
        INFO(f.string());
        const BattleTable t = loadBattleTable(f);
        CHECK(!t.rows.empty());
        for (const auto& row : t.rows) {
            if (row.current.empty()) continue;  // trailing reference-table rows
            for (const auto& o : row.outcome) {
                if (o.next.empty() || o.next == "99999") continue;
                std::istringstream iss(o.next);
                std::string tok;
                while (iss >> tok) {
                    if (lower(tok) == "ec") continue;  // End Campaign sentinel
                    INFO(row.current + " -> " + tok + " (field: " + o.next + ")");
                    CHECK(scenarioStems.count(lower(tok)) == 1);
                    ++checkedOutcomes;
                }
            }
        }
    }
    CHECK(checkedOutcomes == 14301);  // pinned so a parsing regression fails loudly
    const auto mrts = collect(root, ".mrt");
    CHECK(mrts.size() == 21);
    for (const auto& f : mrts) {
        INFO(f.string());
        const LbmImage img = loadLbm(f);  // MRT files are IFF PBM images
        CHECK(img.width > 0);
    }
}

TEST_CASE("corpus: all 13 SPREAD tables parse with their measured shapes", "[corpus]") {
    const fs::path root = dataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const fs::path dir = paths.spreadDir();
    if (!fs::exists(dir)) SKIP("no SPREAD dir at " + dir.string());
    // Counts are post-parseTable widths (row[0].size() after the generic
    // "strip one trailing empty field" convention — see table.h). Four files'
    // first row ends with a genuine double trailing tab in the shipped bytes
    // (MUSIC.TXT/SOUNDFX.TXT are commented rule listings, not header+data;
    // TERRMOD.TXT has no header row at all, every row is plain data;
    // VIDEO.TXT's row is a long quoted comment): only one trailing tab is
    // absorbed as the row terminator, so their parsed width is one less than
    // a naive raw-tab-count would suggest. Verified against the raw bytes
    // 2026-07-05.
    const std::vector<std::pair<std::string, size_t>> expected = {
        {"BRANCH.TXT", 30},  {"CAMPAIGN.TXT", 11}, {"MUSIC.TXT", 2},   {"RANK.TXT", 2},
        {"SOUNDFX.TXT", 2},  {"TERRFX.TXT", 29},   {"TERRMOD.TXT", 5}, {"TILEINFO.TXT", 16},
        {"TRANSFX.TXT", 7},  {"TURNTIME.TXT", 2},  {"UNITTYPE.TXT", 15}, {"VIDEO.TXT", 11},
        {"WEAPON.TXT", 38}};
    for (const auto& [file, cols] : expected) {
        INFO(file);
        const SpreadTable t = loadSpreadTable(dir / file);
        CHECK(t.header.size() == cols);
        CHECK(!t.rows.empty());
    }
}

TEST_CASE("corpus: saves and Data.dat parse", "[corpus]") {
    const fs::path root = dataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    // SAV manifests: NSC keys + savegame/campsum.
    const auto savs = collect(root, ".sav");
    CHECK(savs.size() == 2);
    for (const auto& f : savs) {
        INFO(f.string());
        const IniDoc doc = loadIni(f);
        for (const char* key : {"savegame", "maphex", "leader", "unitdata", "org",
                                "maplabel", "terrmod", "mapdesc"})
            CHECK(!doc.value(key).empty());
    }
    // SAF: SCF-superset with campaign state — parse as ScenarioInfo plus
    // spot-check a campaign-state key via raw INI.
    const auto safs = collect(root, ".saf");
    CHECK(safs.size() == 2);
    for (const auto& f : safs) {
        INFO(f.string());
        const ScenarioInfo s = loadScenarioInfo(f);
        CHECK(!s.fullName.empty());
        const IniDoc doc = loadIni(f);
        CHECK(!doc.value("currentturn").empty());
    }
    // Data.dat: 2 [Campaign] + 20 [Battle] sections (measured).
    const fs::path dataDat = fs::path(CWG2_REPO_ROOT) / "gamefiles" / "WIN95" / "Data.dat";
    if (fs::exists(dataDat)) {
        const IniDoc doc = loadIni(dataDat);
        CHECK(doc.sections("Campaign").size() == 2);
        CHECK(doc.sections("Battle").size() == 20);
    } else {
        WARN("Data.dat not present at " + dataDat.string());
    }
    // Empty placeholders parse as empty.
    const auto cpss = collect(root, ".cps");
    CHECK(cpss.size() == 2);
    for (const auto& f : cpss) CHECK(fs::file_size(f) == 0);
}

TEST_CASE("corpus: every FTD is a readable blob", "[corpus]") {
    const fs::path root = dataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const auto ftds = collect(root, ".ftd");
    CHECK(ftds.size() == 230);
    for (const auto& f : ftds) {
        INFO(f.string());
        const std::vector<uint8_t> bytes = readFileBytes(f);
        CHECK(!bytes.empty());
    }
}
