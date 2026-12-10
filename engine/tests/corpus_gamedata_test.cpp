// Corpus + referential-integrity tests for the typed game-data layer.
// Same CWG2_DATA/SKIP convention as corpus_test.cpp.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <filesystem>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "assets/file_bytes.h"
#include "assets/ini.h"
#include "assets/lbm.h"
#include "corpus_util.h"
#include "gamedata/campaign.h"
#include "gamedata/game_set.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/map.h"
#include "gamedata/roster.h"
#include "gamedata/scenario.h"
#include "gamedata/spread.h"
#include "gamedata/videotable.h"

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
    const fs::path root = corpusDataRoot();
    // The exists() guard checks the CWG2DATA level, not just iso/ -- this
    // file's own GameDataPaths construction (where present) always reads at
    // that level, so a partial iso/ (present but no CWG2DATA/ subfolder)
    // SKIPs cleanly here instead of sailing past the guard and failing
    // messily.
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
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
    const fs::path root = corpusDataRoot();
    // The exists() guard checks the CWG2DATA level, not just iso/ -- this
    // file's own GameDataPaths construction (where present) always reads at
    // that level, so a partial iso/ (present but no CWG2DATA/ subfolder)
    // SKIPs cleanly here instead of sailing past the guard and failing
    // messily.
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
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
    const fs::path root = corpusDataRoot();
    // The exists() guard checks the CWG2DATA level, not just iso/ -- this
    // file's own GameDataPaths construction (where present) always reads at
    // that level, so a partial iso/ (present but no CWG2DATA/ subfolder)
    // SKIPs cleanly here instead of sailing past the guard and failing
    // messily.
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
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
    const fs::path root = corpusDataRoot();
    // The exists() guard checks the CWG2DATA level, not just iso/ -- this
    // file's own GameDataPaths construction (where present) always reads at
    // that level, so a partial iso/ (present but no CWG2DATA/ subfolder)
    // SKIPs cleanly here instead of sailing past the guard and failing
    // messily.
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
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

TEST_CASE("corpus: BULL1's own terrain-flags word (MapHex::u2) partitions into VIDEO.TXT's "
          "Grass/Woods/Fort buckets plausibly -- fort rare, woods common, grass majority "
          "[RE av.md/mhx.md field-2 pin, Stage 7 Task 9]",
          "[corpus]") {
    const fs::path root = corpusDataRoot();
    // The exists() guard checks the CWG2DATA level, not just iso/ -- this
    // file's own GameDataPaths construction (where present) always reads at
    // that level, so a partial iso/ (present but no CWG2DATA/ subfolder)
    // SKIPs cleanly here instead of sailing past the guard and failing
    // messily.
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const fs::path bull1 = root / "CWG2DATA" / "SCENARIO" / "BULL1.MHX";
    if (!fs::exists(bull1)) SKIP("no BULL1.MHX at " + bull1.string());

    const std::vector<MapHex> hexes = loadMapHexes(bull1);
    REQUIRE(hexes.size() == 4400);  // this file's own xsize*ysize total
    int grass = 0, woods = 0, fort = 0;
    for (const MapHex& h : hexes) {
        switch (videoTerrainBucket(h.u2)) {
            case VideoTerrain::kGrass: ++grass; break;
            case VideoTerrain::kWoods: ++woods; break;
            case VideoTerrain::kFort: ++fort; break;
        }
    }
    // Pinned EXACT counts for this one file (docs/formats/mhx.md field-2 row,
    // Stage 7 Task 9's own corpus check -- computed directly off the shipped
    // BULL1.MHX, not a recorded/replayed blob: any regression in either the
    // u2 load path or videoTerrainBucket's own bit tests trips this). BULL1
    // itself has zero fort hexes -- unsurprising for a single battlefield (74
    // of the corpus's 213 scenario files carry any at all, docs/formats/
    // mhx.md's own full-corpus citation: 27.1%/0.2%/72.6% Woods/Fort/Grass) --
    // "fort rare" is a corpus-wide fact, not a per-file guarantee, so this
    // file's own 0 is the correct, cited expectation here, not a red flag.
    CHECK(grass == 3119);
    CHECK(woods == 1281);
    CHECK(fort == 0);
    CHECK(grass + woods + fort == 4400);
}

TEST_CASE("[corpus] BULL1's own MapHex::roadCode/railCode 7-digit codes are mutually consistent "
          "across the three-hex road-following anchor [RE orders.md STATIC PIN step 3]",
          "[corpus]") {
    const fs::path root = corpusDataRoot();
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const fs::path bull1 = root / "CWG2DATA" / "SCENARIO" / "BULL1.MHX";
    if (!fs::exists(bull1)) SKIP("no BULL1.MHX at " + bull1.string());

    const std::vector<MapHex> hexes = loadMapHexes(bull1);
    auto findHex = [&](int hexId) -> const MapHex* {
        for (const MapHex& h : hexes)
            if (h.hexId == hexId) return &h;
        return nullptr;
    };

    // side k = digit at 10^(5-k) of the six TRAILING digits of the 7-digit
    // code (the leading digit is the road TYPE, e.g. 2 = Major Road --
    // re/notes/orders.md's own citation).
    auto sideDigit = [](int code, int side) -> int {
        static const int kPow10[6] = {1, 10, 100, 1000, 10000, 100000};
        const int trailing = code % 1000000;  // drop the leading type digit
        return (trailing / kPow10[5 - side]) % 10;
    };

    const MapHex* h6837 = findHex(6837);
    const MapHex* h6938 = findHex(6938);
    const MapHex* h6738 = findHex(6738);
    REQUIRE(h6837 != nullptr);
    REQUIRE(h6938 != nullptr);
    REQUIRE(h6738 != nullptr);

    // 6837's road code is EXACTLY 2101010 (leading digit 2 = Major Road),
    // per the pin's own corpus citation.
    CHECK(h6837->roadCode == 2101010);
    // 6938's road code has a nonzero side-5 digit (NW, toward 6837 --
    // directionToward(6938,6837)==5, movement_test.cpp's own derivation).
    CHECK(sideDigit(h6938->roadCode, 5) > 0);
    // 6738's road code has a nonzero side-1 digit (NE, toward 6837 --
    // directionToward(6738,6837)==1 by the same even/odd parity reasoning).
    CHECK(sideDigit(h6738->roadCode, 1) > 0);
}

TEST_CASE("corpus: every TMD and MLB parses", "[corpus]") {
    const fs::path root = corpusDataRoot();
    // The exists() guard checks the CWG2DATA level, not just iso/ -- this
    // file's own GameDataPaths construction (where present) always reads at
    // that level, so a partial iso/ (present but no CWG2DATA/ subfolder)
    // SKIPs cleanly here instead of sailing past the guard and failing
    // messily.
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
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
    const fs::path root = corpusDataRoot();
    // The exists() guard checks the CWG2DATA level, not just iso/ -- this
    // file's own GameDataPaths construction (where present) always reads at
    // that level, so a partial iso/ (present but no CWG2DATA/ subfolder)
    // SKIPs cleanly here instead of sailing past the guard and failing
    // messily.
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const auto udts = collect(root, ".udt");
    const auto ldrs = collect(root, ".ldr");
    const auto orgs = collect(root, ".org");
    CHECK(udts.size() == 215);
    CHECK(ldrs.size() == 215);
    CHECK(orgs.size() == 215);
    // Per-scenario referential integrity, code-correct joins (Stage 3
    // `loader_ResolveRosterRefs` 00408b70 — see docs/formats/udt.md's
    // "id-overlap trap"): unit.orgNodeId (field 1) exists in the sibling ORG;
    // unit.unitTypeId (field 4) is one of SPREAD/UNITTYPE.TXT's 16 ids;
    // unit.leaderId (field 6) exists in the sibling LDR (99999 = none). All
    // three resolve 100% corpus-wide, zero exceptions — the Stage 2 reading
    // (leaderId->LDR field 1, unitTypeId->ORG field 4, with a closed-set
    // "echelon id" carve-out and a 1,477-row LDR gap) was a join-target
    // artifact of heavy per-scenario .ORG/.LDR id-space overlap, dissolved
    // once the fields are joined against the tables the engine actually uses.
    //
    // Rule-table id sets for the joins pinned this stage (docs/formats/udt.md,
    // ldr.md, org.md): UDT weaponId -> WEAPON.TXT; UDT unitTypeId ->
    // UNITTYPE.TXT; LDR branchId -> BRANCH.TXT; LDR rankId -> RANK.TXT; ORG's
    // own unitTypeId, when it isn't a sibling .ORG id, falls in
    // UNITTYPE.TXT's id set exactly (the campaign-series echelon-id finding
    // below — this is OrgRecord's own field 3, a separate, not-yet-renamed
    // reference).
    const GameDataPaths paths{root / "CWG2DATA"};
    const fs::path spread = paths.spreadDir();
    const std::set<int> weaponIds = idColumn(loadSpreadTable(spread / "WEAPON.TXT"));
    const std::set<int> branchIds = idColumn(loadSpreadTable(spread / "BRANCH.TXT"));
    const std::set<int> rankIds = idColumn(loadSpreadTable(spread / "RANK.TXT"));
    const std::set<int> unitTypeIds = idColumn(loadSpreadTable(spread / "UNITTYPE.TXT"));
    size_t unresolvedUdtOrgNode = 0, unresolvedUdtUnitType = 0, unresolvedUdtLeader = 0;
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
            if (orgIds.count(unit.orgNodeId) == 0) ++unresolvedUdtOrgNode;
            if (unitTypeIds.count(unit.unitTypeId) == 0) ++unresolvedUdtUnitType;
            if (unit.leaderId != 99999 && leaderIds.count(unit.leaderId) == 0)
                ++unresolvedUdtLeader;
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
        // (never 99999); unitTypeId resolves to a sibling .ORG id or the
        // UNITTYPE.TXT echelon-id set; leaderPool entries resolve to a
        // sibling .LDR id or the 99999 "none" sentinel.
        for (const auto& o : orgRecords) {
            if (weaponIds.count(o.weaponId) == 0) ++unresolvedOrgWeapon;
            if (leaderIds.count(o.leaderId) == 0) ++unresolvedOrgLeader;
            if (orgIds.count(o.unitTypeId) == 0 && unitTypeIds.count(o.unitTypeId) == 0)
                ++unresolvedOrgParent;
            for (int poolId : o.leaderPool)
                if (poolId != 99999 && leaderIds.count(poolId) == 0) ++unresolvedOrgPool;
        }
    }
    CHECK(unresolvedUdtOrgNode == 0);
    CHECK(unresolvedUdtUnitType == 0);
    CHECK(unresolvedUdtLeader == 0);
    CHECK(unresolvedUdtWeapon == 0);
    CHECK(unresolvedOrgWeapon == 9);    // all 9 are weapon id 152 in TUTOR1.ORG
    CHECK(unresolvedOrgLeader == 0);
    CHECK(unresolvedOrgParent == 0);
    CHECK(unresolvedOrgPool == 0);
    CHECK(unresolvedLdrBranch == 0);
    CHECK(unresolvedLdrRank == 0);
    CHECK(unresolvedLdrCommand == 1119);
}

TEST_CASE("corpus: LDR field 11 -> portraitGfxId, range + SCF cross-check (battlefield.md "
         "\"Leader portrait graphic id\")",
         "[corpus]") {
    const fs::path root = corpusDataRoot();
    // The exists() guard checks the CWG2DATA level, not just iso/ -- this
    // file's own GameDataPaths construction (where present) always reads at
    // that level, so a partial iso/ (present but no CWG2DATA/ subfolder)
    // SKIPs cleanly here instead of sailing past the guard and failing
    // messily.
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};

    // Corpus-wide range check: docs/formats/ldr.md's own pin (0-46, 47
    // distinct across 413,027 rows).
    size_t total = 0;
    int minId = 999, maxId = -999;
    for (const auto& ldr : collect(root, ".ldr")) {
        for (const auto& l : loadLeaders(ldr)) {
            ++total;
            minId = std::min(minId, l.portraitGfxId);
            maxId = std::max(maxId, l.portraitGfxId);
        }
    }
    CHECK(total > 0);
    CHECK(minId >= 0);
    CHECK(maxId <= 46);

    // Exact 2/2 cross-check against BULL1.SCF's independently-sourced
    // supreme-commander gfx ids (ldr.md's own evidence table): field 11 for
    // Beauregard (.LDR id 1000) and McDowell (.LDR id 15504) must match
    // BULL1.SCF's rebLeaderGfxId/unionLeaderGfxId exactly.
    const auto bull1Leaders = loadLeaders(paths.scenarioDir() / "BULL1.LDR");
    const auto findLeader = [&](int id) -> const LeaderRecord& {
        const auto it = std::find_if(bull1Leaders.begin(), bull1Leaders.end(),
                                     [id](const LeaderRecord& l) { return l.id == id; });
        REQUIRE(it != bull1Leaders.end());
        return *it;
    };
    const ScenarioInfo scf = loadScenarioInfo(paths.scenarioDir() / "BULL1.SCF");
    CHECK(findLeader(1000).portraitGfxId == scf.rebLeaderGfxId);      // Beauregard, 21
    CHECK(findLeader(15504).portraitGfxId == scf.unionLeaderGfxId);   // McDowell, 39
    CHECK(findLeader(1000).portraitGfxId == 21);
    CHECK(findLeader(15504).portraitGfxId == 39);
}

TEST_CASE("corpus: campaigns — CMP, BTL, MRT-as-PBM, empty TXT", "[corpus]") {
    const fs::path root = corpusDataRoot();
    // The exists() guard checks the CWG2DATA level, not just iso/ -- this
    // file's own GameDataPaths construction (where present) always reads at
    // that level, so a partial iso/ (present but no CWG2DATA/ subfolder)
    // SKIPs cleanly here instead of sailing past the guard and failing
    // messily.
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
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
    const fs::path root = corpusDataRoot();
    // The exists() guard checks the CWG2DATA level, not just iso/ -- this
    // file's own GameDataPaths construction (where present) always reads at
    // that level, so a partial iso/ (present but no CWG2DATA/ subfolder)
    // SKIPs cleanly here instead of sailing past the guard and failing
    // messily.
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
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
    const fs::path root = corpusDataRoot();
    // The exists() guard checks the CWG2DATA level, not just iso/ -- this
    // file's own GameDataPaths construction (where present) always reads at
    // that level, so a partial iso/ (present but no CWG2DATA/ subfolder)
    // SKIPs cleanly here instead of sailing past the guard and failing
    // messily.
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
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
    const fs::path root = corpusDataRoot();
    // The exists() guard checks the CWG2DATA level, not just iso/ -- this
    // file's own GameDataPaths construction (where present) always reads at
    // that level, so a partial iso/ (present but no CWG2DATA/ subfolder)
    // SKIPs cleanly here instead of sailing past the guard and failing
    // messily.
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const auto ftds = collect(root, ".ftd");
    CHECK(ftds.size() == 230);
    for (const auto& f : ftds) {
        INFO(f.string());
        const std::vector<uint8_t> bytes = readFileBytes(f);
        CHECK(!bytes.empty());
    }
}

namespace {

// The original's description=: every line that starts with exactly "description=" (00471f80 4720b2 and
// 004a6980 4a6b6a compare 12 bytes at column 0), its text after the '=' appended with no separator and no
// trimming, each line's terminator dropped ("rt" fopen, then util_StripChar '\n'). Computed from the bytes
// here, independent of IniDoc.
std::string verbatimDescription(const fs::path& f) {
    const std::vector<uint8_t> b = readFileBytes(f);
    const std::string s(b.begin(), b.end());
    std::string out;
    size_t pos = 0;
    while (pos < s.size()) {
        size_t nl = s.find('\n', pos);
        if (nl == std::string::npos) nl = s.size();
        std::string line = s.substr(pos, nl - pos);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("description=", 0) == 0) out += line.substr(12);
        pos = nl + 1;
    }
    return out;
}

}  // namespace

TEST_CASE("corpus: description= is the verbatim concatenation of its lines (#278)", "[corpus][stage52]") {
    const fs::path root = corpusDataRoot();
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const auto scfs = collect(root, ".scf");
    CHECK(scfs.size() >= 213);
    for (const auto& f : scfs) {
        INFO(f.string());
        CHECK(loadScenarioInfo(f).shortDescription == verbatimDescription(f));
    }
    const auto cmps = collect(root, ".cmp");
    CHECK(cmps.size() == 17);
    for (const auto& f : cmps) {
        INFO(f.string());
        CHECK(loadCampaignInfo(f).description == verbatimDescription(f));
    }

    // The shipped lines split words and carry their own spaces: the original reads these whole.
    const fs::path scn = root / "CWG2DATA" / "SCENARIO";
    const std::string bull2h = loadScenarioInfo(scn / "BULL2H.SCF").shortDescription;
    CHECK(bull2h.find("35,000 poorly-trained") != std::string::npos);
    CHECK(bull2h.find("the first major battle of") != std::string::npos);
    const std::string bullrun = loadCampaignInfo(root / "CWG2DATA" / "CAMPAIGN" / "BULLRUN.CMP").description;
    CHECK(bullrun.find("would change with the Bull Run Campaign") != std::string::npos);
}
