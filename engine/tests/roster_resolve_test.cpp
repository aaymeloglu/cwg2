// Tests for the Stage 5 roster-resolution + placement layer (game_set.h's
// Roster/Placement, added to ScenarioSet). Follows game_set_test.cpp's
// TempDir + synthetic-file pattern exactly: a fully synthetic scenario (3
// units, a 3x3 map, a matching SPREAD dir) run through the real
// loadScenarioSet pipeline, so these tests exercise the same code path the
// corpus tests do without depending on CWG2_DATA.
#include <catch2/catch_test_macros.hpp>

#include <unistd.h>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "gamedata/game_set.h"

namespace fs = std::filesystem;
using namespace cwg2;

namespace {

// RAII temp directory (game_set_test.cpp precedent).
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
        fs::remove_all(path_, ec);
    }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;

    const fs::path& path() const { return path_; }
    fs::path operator/(const std::string& child) const { return path_ / child; }

private:
    fs::path path_;
};

void writeFile(const fs::path& path, const std::string& contents) {
    std::ofstream f(path, std::ios::binary);
    f << contents;
}

// Tab-joins `fields`, adds the trailing delimiter every UDT/LDR/ORG/MHX row
// carries, and CRLF-terminates (assets/table.h's parseTable convention).
std::string joinRow(const std::vector<std::string>& fields) {
    std::string out;
    for (const std::string& f : fields) {
        out += f;
        out += '\t';
    }
    out += "\r\n";
    return out;
}

std::string mhxRow(int hexId, int tileId) {
    return joinRow({std::to_string(hexId), std::to_string(tileId), "0",
                    "99999,99999,99999,99999,", "0", "0", "0", "0",
                    "99999,99999,99999,99999,", "0", "99999,99999,99999,99999,", "0", "0", "0",
                    "0", "0", "0", "0", "99999,99999,99999,99999,", "0", "0"});
}

struct TestUnit {
    int id, orgNodeId, unitTypeId, weaponId, leaderId, hexId, arrivalTurn, movePoints, side, men;
};

std::string udtRow(const TestUnit& u) {
    std::vector<std::string> f(35, "0");
    f[0] = std::to_string(u.id);
    f[1] = std::to_string(u.orgNodeId);
    f[2] = "Unit" + std::to_string(u.id);
    f[3] = "corps/div/bde";
    f[4] = std::to_string(u.unitTypeId);
    f[5] = std::to_string(u.weaponId);
    f[6] = std::to_string(u.leaderId);
    f[12] = std::to_string(u.hexId);
    f[13] = std::to_string(u.arrivalTurn);
    f[15] = std::to_string(u.movePoints);
    f[19] = std::to_string(u.side);
    f[20] = std::to_string(u.men);
    f[21] = std::to_string(u.men);
    f[22] = "99999";  // attachedOrgId sentinel
    f[34] = "99999";
    return joinRow(f);
}

std::string ldrRow(int id) {
    std::vector<std::string> f(19, "0");
    f[0] = std::to_string(id);
    f[1] = "Leader" + std::to_string(id);
    f[2] = "Leader's Command";
    f[4] = "1001";   // branchId (unchecked by Roster)
    f[5] = "1001";   // rankId (unchecked by Roster)
    f[12] = "99999";  // commandId sentinel
    return joinRow(f);
}

std::string orgRow(int id) {
    std::vector<std::string> f(25, "0");
    f[0] = std::to_string(id);
    f[1] = "Org" + std::to_string(id);
    f[3] = "1001";  // unitTypeId (this node's own; unchecked by Roster)
    f[4] = "5";     // weaponId (unchecked by Roster)
    f[5] = "7";     // leaderId (unchecked by Roster)
    f[19] = "99999,99999,99999,99999,";
    return joinRow(f);
}

// Writes a full synthetic scenario (3x3 map, 3 units, a matching SPREAD dir)
// under `root` and returns the manifest path. `diskMaphexName` lets the
// case-insensitivity test give the on-disk file a different case than the
// manifest names.
fs::path buildFixture(const fs::path& root, const std::vector<TestUnit>& units,
                     const std::string& manifestMaphexName = "TEST.MHX",
                     const std::string& diskMaphexName = "TEST.MHX") {
    fs::create_directories(root / "SPREAD");

    writeFile(root / "SPREAD" / "UNITTYPE.TXT", "ID\tDescription\r\n1001\tInfantry\r\n");
    writeFile(root / "SPREAD" / "WEAPON.TXT", "ID\tDescription\r\n5\tOld Musket\r\n");
    writeFile(root / "SPREAD" / "RANK.TXT", "Rank ID\tName\r\n1001\tAdmiral\r\n");
    writeFile(root / "SPREAD" / "BRANCH.TXT",
              "1001\tInfantry\tCorps\tDiv\tBde\tReg" + [] { std::string s; for (int i = 0; i < 24; ++i) s += "\t1005"; return s; }() + "\r\n");
    writeFile(root / "SPREAD" / "TILEINFO.TXT",
              "ID\tTerrFx ID\tPage\tX\tY\tOverlay\r\n1\t1\t0\t0\t0\t0\r\n");

    writeFile(root / "TEST.SCF",
              "full_filename=Test Scenario\r\n"
              "description=Test\r\n"
              "text=Test battle\r\n"
              "first_player=0\r\n"
              "f_historical=0\r\n"
              "level=0\r\n"
              "fmonth=0\r\nfday=0\r\nfyear=0\r\nftime=0\r\n"
              "lmonth=0\r\nlday=0\r\nlyear=0\r\nltime=0\r\n"
              "VP=0,0\r\nsupply=0,0\r\nmorale=0,0\r\n");
    writeFile(root / "TEST.MPF", "xsize=3\r\nysize=3\r\ndescription=Test\r\n");

    std::string mhx;
    for (int col = 0; col < 3; ++col)
        for (int row = 0; row < 3; ++row) mhx += mhxRow(col * 100 + row, 1);
    writeFile(root / diskMaphexName, mhx);

    std::string udt;
    for (const TestUnit& u : units) udt += udtRow(u);
    writeFile(root / "TEST.UDT", udt);
    writeFile(root / "TEST.LDR", ldrRow(7));
    writeFile(root / "TEST.ORG", orgRow(900));
    writeFile(root / "TEST.MLB", "1\tTest Label\t\r\n");
    // Stage 10 Task 4: loadScenarioSet now resolves the manifest's own
    // terrmod= sibling unconditionally (game_set.cpp) -- a single all-zero
    // row is enough (parseTerrainMods is row-count-agnostic; the shipped
    // corpus's own 72-row shape is enforced by the ORIGINAL's reader, not
    // this port's parser, docs/formats/tmd.md).
    writeFile(root / "TEST.TMD", "0\t0\t0\t0\t0\t\r\n");

    const fs::path manifestPath = root / "TEST.NSC";
    std::ofstream f(manifestPath, std::ios::binary);
    f << "scenario=TEST.SCF\r\n"
      << "maplabel=TEST.MLB\r\n"
      << "terrmod=TEST.TMD\r\n"
      << "maphex=" << manifestMaphexName << "\r\n"
      << "mapdesc=TEST.MPF\r\n"
      << "leader=TEST.LDR\r\n"
      << "unitdata=TEST.UDT\r\n"
      << "org=TEST.ORG\r\n";
    return manifestPath;
}

// The three-unit fixture the resolve and placement tests share: unit A is
// on-map at (col 1, row 2) from the start; unit B sits on the same hex but is
// a turn-3 reinforcement; unit C is off-board (hexId 99999). All three link
// to the same unitType/weapon/leader/org so the resolve test can check any of
// them.
std::vector<TestUnit> sharedUnits() {
    return {
        {10, 900, 1001, 5, 7, 102, 0, 6, 0, 100},  // A: on hex (1,2) at start
        {11, 900, 1001, 5, 7, 102, 3, 6, 0, 50},   // B: same hex, arrives turn 3
        {12, 900, 1001, 5, 7, 99999, 0, 6, 0, 75},  // C: off-board
    };
}

}  // namespace

TEST_CASE("resolveRoster links unit -> unittype/weapon/leader/org indices") {
    const TempDir tmp{"roster_resolve"};
    const fs::path manifestPath = buildFixture(tmp.path(), sharedUnits());
    const GameDataPaths paths{tmp.path()};

    const ScenarioSet set = loadScenarioSet(paths, manifestPath);
    REQUIRE(set.roster.units.size() == 3);
    const UnitRecord& u = set.roster.units[0];
    REQUIRE(u.id == 10);
    CHECK(set.roster.unitTypeIndex(u) == 0);
    CHECK(set.roster.weaponIndex(u) == 0);
    CHECK(set.roster.leaderIndex(u) == 0);
    CHECK(set.roster.orgIndex(u) == 0);

    // .MLB loading (buildFixture writes TEST.MLB with a single id-1 label):
    // the manifest's maplabel sibling resolves through the same loader path
    // as every other sibling, and MapLabels::textForId behaves like every
    // other id->index resolution in this file (nullptr on a miss).
    const std::string* label = set.labels.textForId(1);
    REQUIRE(label != nullptr);
    CHECK(*label == "Test Label");
    CHECK(set.labels.textForId(999) == nullptr);
}

TEST_CASE("resolveRoster resolution is -1 for an id that doesn't join") {
    std::vector<TestUnit> units = sharedUnits();
    units[0].weaponId = 999999;  // not in the synthetic WEAPON.TXT
    const TempDir tmp{"roster_resolve_miss"};
    const fs::path manifestPath = buildFixture(tmp.path(), units);
    const GameDataPaths paths{tmp.path()};

    const ScenarioSet set = loadScenarioSet(paths, manifestPath);
    CHECK(set.roster.weaponIndex(set.roster.units[0]) == -1);
    CHECK(set.roster.unitTypeIndex(set.roster.units[0]) == 0);  // untouched fields still resolve
}

TEST_CASE("placement: at-start units land on their hex; late arrivals and off-board don't") {
    const TempDir tmp{"placement"};
    const fs::path manifestPath = buildFixture(tmp.path(), sharedUnits());
    const GameDataPaths paths{tmp.path()};

    const ScenarioSet set = loadScenarioSet(paths, manifestPath);
    const std::vector<int>& occ = set.placement.unitsAt(1, 2);
    REQUIRE(occ.size() == 1);
    CHECK(set.roster.units[occ[0]].id == 10);  // A only: B is a reinforcement, C is off-board

    // No other hex on this 3x3 map has anyone on it.
    for (int col = 0; col < 3; ++col)
        for (int row = 0; row < 3; ++row)
            if (col != 1 || row != 2) CHECK(set.placement.unitsAt(col, row).empty());
}

TEST_CASE("sibling resolution is case-insensitive") {
    // Manifest names "TEST.mhx" (mixed case); the file actually lives on disk
    // as "TEST.MHX" (shipped-style uppercase) — resolveSibling must find it
    // via a case-insensitive directory scan rather than the exact-case path.
    const TempDir tmp{"case_insensitive"};
    const fs::path manifestPath =
        buildFixture(tmp.path(), sharedUnits(), /*manifestMaphexName=*/"TEST.mhx",
                    /*diskMaphexName=*/"TEST.MHX");
    const GameDataPaths paths{tmp.path()};

    const ScenarioSet set = loadScenarioSet(paths, manifestPath);
    CHECK(set.map.hexes.size() == 9);
    CHECK(set.roster.units.size() == 3);
}
