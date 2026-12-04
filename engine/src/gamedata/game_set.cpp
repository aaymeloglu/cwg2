#include "gamedata/game_set.h"

#include <algorithm>
#include <charconv>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "assets/parse_util.h"
#include "gamedata/resolve_sibling.h"

namespace cwg2 {
namespace {

// Case-insensitive extension match. Shipped filenames are uppercase on disk;
// mirror the corpus tests' tolerance rather than assume a case.
bool hasExtension(const std::filesystem::path& p, const char* wantLowerExt) {
    return equalsIgnoreCase(p.extension().string(), wantLowerExt);
}

// Enumerate `dir` for files with `wantLowerExt`, sorted for a deterministic
// `problems` order. A missing/unreadable directory is itself a listing problem
// (reported under `dirLabel`, e.g. "SCENARIO") rather than an exception that
// escapes the lister — opening a menu against a bad data root must degrade to
// an empty, problem-annotated list, never crash.
std::vector<std::filesystem::path> filesWithExtension(const std::filesystem::path& dir,
                                                      const char* wantLowerExt,
                                                      const std::string& dirLabel,
                                                      std::vector<std::string>& problems) {
    std::vector<std::filesystem::path> out;
    try {
        for (const auto& e : std::filesystem::directory_iterator(dir))
            if (e.is_regular_file() && hasExtension(e.path(), wantLowerExt))
                out.push_back(e.path());
    } catch (const std::exception& ex) {
        problems.push_back(dirLabel + ": " + ex.what());
        return {};
    }
    std::sort(out.begin(), out.end());
    return out;
}

// Build the id->index map `loader_ResolveRosterRefs` (00408b70) implies: a
// plain per-table linear id search over the "ID" column, first match wins on
// duplicate ids (mirrors TileInfoTable::parseTileInfo's tie-break). WEAPON.TXT
// (unlike UNITTYPE.TXT) mixes non-numeric section-header and ";"-separator
// rows into its data (148 of 330 rows corpus-wide, e.g. "Confederate
// Infantry", repeated "ID" sub-headers) — a spreadsheet-export artifact, not
// engine data; skip rows whose ID cell isn't a positive integer rather than
// throwing, the same tolerance the corpus tests' own `idColumn` helper uses.
std::unordered_map<int, int> buildSpreadIdIndex(const SpreadTable& t) {
    const size_t idCol = t.columnIndex("ID");
    std::unordered_map<int, int> out;
    for (size_t r = 0; r < t.rows.size(); ++r) {
        if (idCol >= t.rows[r].size()) continue;
        const std::string& field = t.rows[r][idCol];
        int value = 0;
        const auto [ptr, ec] = std::from_chars(field.data(), field.data() + field.size(), value);
        if (ec != std::errc() || ptr != field.data() + field.size() || value <= 0) continue;
        out.emplace(value, static_cast<int>(r));
    }
    return out;
}

enum class DuplicateId { kFirstWins, kLastWins };

template <typename Record>
std::unordered_map<int, int> buildRecordIdIndex(const std::vector<Record>& records, DuplicateId duplicates) {
    std::unordered_map<int, int> out;
    for (size_t i = 0; i < records.size(); ++i) {
        if (duplicates == DuplicateId::kLastWins) out[records[i].id] = static_cast<int>(i);
        else out.emplace(records[i].id, static_cast<int>(i));
    }
    return out;
}

int lookup(const std::unordered_map<int, int>& map, int id) {
    const auto it = map.find(id);
    return it == map.end() ? -1 : it->second;
}

}  // namespace

int Roster::unitTypeIndex(const UnitRecord& u) const {
    return lookup(unitTypeIdToIndex_, u.unitTypeId);
}
int Roster::weaponIndex(const UnitRecord& u) const { return lookup(weaponIdToIndex_, u.weaponId); }
int Roster::leaderIndex(const UnitRecord& u) const { return lookup(leaderIdToIndex_, u.leaderId); }
int Roster::orgIndex(const UnitRecord& u) const { return lookup(orgIdToIndex_, u.orgNodeId); }
int Roster::leaderIndexById(int leaderId) const { return lookup(leaderIdToIndex_, leaderId); }
int Roster::orgIndexById(int orgId) const { return lookup(orgIdToIndex_, orgId); }
int Roster::branchIdOfUnitType(int unitTypeId) const { return lookup(unitTypeIdToBranchId_, unitTypeId); }

Roster resolveRoster(std::vector<UnitRecord> units, std::vector<LeaderRecord> leaders,
                     std::vector<OrgRecord> orgs, const SpreadTable& unitTypes,
                     const SpreadTable& weapons) {
    Roster r;
    r.units = std::move(units);
    r.leaders = std::move(leaders);
    r.orgs = std::move(orgs);
    r.unitTypeIdToIndex_ = buildSpreadIdIndex(unitTypes);
    if (const int branchCol = findColumn(unitTypes, "Branch"); branchCol >= 0)
        for (const auto& [typeId, row] : r.unitTypeIdToIndex_)
            r.unitTypeIdToBranchId_.emplace(typeId, cellIntAt(unitTypes, row, branchCol, -1));
    r.weaponIdToIndex_ = buildSpreadIdIndex(weapons);
    // 00408b70 has no break in its leader loops (units 408c92..408caf, orgs 408d3e/408d60/
    // 408d93, back-edge 408dc5): a duplicated .LDR id resolves to its LAST row.
    r.leaderIdToIndex_ = buildRecordIdIndex(r.leaders, DuplicateId::kLastWins);
    r.orgIdToIndex_ = buildRecordIdIndex(r.orgs, DuplicateId::kFirstWins);
    return r;
}

const std::vector<int>& Placement::unitsAt(int col, int row) const {
    static const std::vector<int> kEmpty;
    const auto it = unitsByHex_.find(col * 100 + row);
    return it == unitsByHex_.end() ? kEmpty : it->second;
}

const std::string* MapLabels::textForId(int id) const {
    const auto it = idToIndex_.find(id);
    return it == idToIndex_.end() ? nullptr : &entries[it->second].text;
}

MapLabels buildMapLabels(std::vector<MapLabel> labels) {
    MapLabels m;
    m.entries = std::move(labels);
    // First id wins on duplicates, the same tie-break every other id->index
    // resolution in this file uses.
    for (size_t i = 0; i < m.entries.size(); ++i)
        m.idToIndex_.emplace(m.entries[i].id, static_cast<int>(i));
    return m;
}

Placement buildPlacement(const std::vector<UnitRecord>& units) {
    static constexpr int kOffBoard = 99999;
    Placement p;
    for (size_t i = 0; i < units.size(); ++i) {
        const UnitRecord& u = units[i];
        if (u.hexId == kOffBoard || u.arrivalTurn != 0) continue;
        p.unitsByHex_[u.hexId].push_back(static_cast<int>(i));
    }
    return p;
}

Listing<ScenarioListEntry> listScenarios(const GameDataPaths& paths) {
    Listing<ScenarioListEntry> out;
    for (const auto& nsc :
         filesWithExtension(paths.scenarioDir(), ".nsc", "SCENARIO", out.problems)) {
        try {
            const ScenarioManifest m = loadScenarioManifest(nsc);
            ScenarioInfo info = loadScenarioInfo(nsc.parent_path() / m.scenario);
            out.entries.push_back({nsc, std::move(info)});
        } catch (const std::exception& ex) {
            out.problems.push_back(nsc.filename().string() + ": " + ex.what());
        }
    }
    // Sort by fullName; tie-break on manifestPath so duplicate names (user mods)
    // get a stable, pinned order.
    std::sort(out.entries.begin(), out.entries.end(),
              [](const ScenarioListEntry& a, const ScenarioListEntry& b) {
                  if (a.info.fullName != b.info.fullName) return a.info.fullName < b.info.fullName;
                  return a.manifestPath < b.manifestPath;
              });
    return out;
}

std::filesystem::path findScenarioManifestByStem(const GameDataPaths& paths, const std::string& stem) {
    std::vector<std::string> problems;  // discarded -- see this function's own header citation
    for (const auto& p : filesWithExtension(paths.scenarioDir(), ".nsc", "SCENARIO", problems))
        if (equalsIgnoreCase(p.stem().string(), stem)) return p;
    return {};
}

ScenarioSet loadScenarioSet(const GameDataPaths& paths,
                            const std::filesystem::path& manifestPath) {
    const std::filesystem::path dir = manifestPath.parent_path();
    ScenarioSet set;
    set.manifestPath = manifestPath;  // Stage 9 T4: game_set.h's own citation
    set.manifest = loadScenarioManifest(manifestPath);
    const std::filesystem::path scenarioPath = resolveSiblingCaseInsensitive(dir, set.manifest.scenario);
    const std::filesystem::path mapdescPath = resolveSiblingCaseInsensitive(dir, set.manifest.mapdesc);
    const std::filesystem::path maphexPath = resolveSiblingCaseInsensitive(dir, set.manifest.maphex);
    set.info = loadScenarioInfo(scenarioPath);
    set.map.info = loadMapInfo(mapdescPath);
    set.map.hexes = loadMapHexes(maphexPath);
    // Cross-validate the two map files against each other: the .MHX must hold
    // exactly one row per grid cell. This is the referential check that used to
    // live only in the corpus test; a single explicit load throws loudly rather
    // than swallowing the mismatch.
    const size_t expected = size_t(set.map.info.xsize) * set.map.info.ysize;
    if (set.map.hexes.size() != expected)
        throw std::runtime_error(
            maphexPath.string() + " has " + std::to_string(set.map.hexes.size()) +
            " hexes but " + mapdescPath.string() + " gives " +
            std::to_string(set.map.info.xsize) + "x" +
            std::to_string(set.map.info.ysize) + " = " + std::to_string(expected));
    // Stage 10 Task 4: the scenario's own .TMD terrain-modifier table
    // (manifest's terrmod= key), consumed by rules::terrainEffectSum's own
    // [RE 00414bc0] overlay via MapHex::terrModIdx -- was parsed only by
    // ad-hoc corpus round-trip tests before this task, never actually
    // plumbed into ScenarioSet.
    set.map.terrainMods = loadTerrainMods(resolveSiblingCaseInsensitive(dir, set.manifest.terrmod));

    std::vector<UnitRecord> units = loadUnits(resolveSiblingCaseInsensitive(dir, set.manifest.unitdata));
    std::vector<LeaderRecord> leaders = loadLeaders(resolveSiblingCaseInsensitive(dir, set.manifest.leader));
    std::vector<OrgRecord> orgs = loadOrgs(resolveSiblingCaseInsensitive(dir, set.manifest.org));
    const SpreadTable unitTypes = loadSpreadTable(paths.spreadDir() / "UNITTYPE.TXT");
    const SpreadTable weapons = loadSpreadTable(paths.spreadDir() / "WEAPON.TXT");
    set.branches = loadBranchTable(paths.spreadDir() / "BRANCH.TXT");
    set.ranks = loadRankTable(paths.spreadDir() / "RANK.TXT");
    set.vpRules = loadVpRules(paths.execDir);
    set.roster = resolveRoster(std::move(units), std::move(leaders), std::move(orgs), unitTypes,
                               weapons);
    set.placement = buildPlacement(set.roster.units);
    set.labels = buildMapLabels(loadMapLabels(resolveSiblingCaseInsensitive(dir, set.manifest.maplabel)));
    return set;
}

RosterRecords loadRosterRecords(const std::filesystem::path& manifestPath) {
    const std::filesystem::path dir = manifestPath.parent_path();
    const ScenarioManifest manifest = loadScenarioManifest(manifestPath);
    RosterRecords out;
    out.units = loadUnits(resolveSiblingCaseInsensitive(dir, manifest.unitdata));
    out.leaders = loadLeaders(resolveSiblingCaseInsensitive(dir, manifest.leader));
    out.orgs = loadOrgs(resolveSiblingCaseInsensitive(dir, manifest.org));
    return out;
}

ScenarioSet loadScenarioMap(const GameDataPaths& paths, const std::filesystem::path& manifestPath) {
    // Seam body: lane A splits loadScenarioSet so the map part reads no roster file.
    ScenarioSet set = loadScenarioSet(paths, manifestPath);
    set.roster = Roster{};
    set.placement = Placement{};
    return set;
}

ScenarioSet loadCampaignBattleSet(const GameDataPaths& paths, const std::filesystem::path& manifestPath,
                                  RosterRecords records) {
    ScenarioSet set = loadScenarioMap(paths, manifestPath);
    const SpreadTable unitTypes = loadSpreadTable(paths.spreadDir() / "UNITTYPE.TXT");
    const SpreadTable weapons = loadSpreadTable(paths.spreadDir() / "WEAPON.TXT");
    set.roster = resolveRoster(std::move(records.units), std::move(records.leaders), std::move(records.orgs),
                               unitTypes, weapons);
    set.placement = buildPlacement(set.roster.units);
    return set;
}

Listing<CampaignListEntry> listCampaigns(const GameDataPaths& paths) {
    Listing<CampaignListEntry> out;
    for (const auto& cmp :
         filesWithExtension(paths.campaignDir(), ".cmp", "CAMPAIGN", out.problems)) {
        try {
            CampaignFiles files = loadCampaignFiles(cmp);
            out.entries.push_back({cmp, std::move(files.info), std::move(files.table)});
        } catch (const std::exception& ex) {
            out.problems.push_back(cmp.filename().string() + ": " + ex.what());
        }
    }
    // Sort by fullName; tie-break on cmpPath so duplicate names (user mods) get a
    // stable, pinned order.
    std::sort(out.entries.begin(), out.entries.end(),
              [](const CampaignListEntry& a, const CampaignListEntry& b) {
                  if (a.info.fullName != b.info.fullName) return a.info.fullName < b.info.fullName;
                  return a.cmpPath < b.cmpPath;
              });
    return out;
}

}  // namespace cwg2
