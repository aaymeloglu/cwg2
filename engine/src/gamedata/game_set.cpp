#include "gamedata/game_set.h"

#include <algorithm>
#include <cctype>
#include <stdexcept>
#include <string>
#include <vector>

namespace cwg2 {
namespace {

// Case-insensitive extension match. Shipped filenames are uppercase on disk;
// mirror the corpus tests' tolerance rather than assume a case.
bool hasExtension(const std::filesystem::path& p, const char* wantLowerExt) {
    std::string ext = p.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return char(std::tolower(c)); });
    return ext == wantLowerExt;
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

}  // namespace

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

ScenarioSet loadScenarioSet(const GameDataPaths&,
                            const std::filesystem::path& manifestPath) {
    const std::filesystem::path dir = manifestPath.parent_path();
    ScenarioSet set;
    set.manifest = loadScenarioManifest(manifestPath);
    set.info = loadScenarioInfo(dir / set.manifest.scenario);
    set.map.info = loadMapInfo(dir / set.manifest.mapdesc);
    set.map.hexes = loadMapHexes(dir / set.manifest.maphex);
    // Cross-validate the two map files against each other: the .MHX must hold
    // exactly one row per grid cell. This is the referential check that used to
    // live only in the corpus test; a single explicit load throws loudly rather
    // than swallowing the mismatch.
    const size_t expected = size_t(set.map.info.xsize) * set.map.info.ysize;
    if (set.map.hexes.size() != expected)
        throw std::runtime_error(
            (dir / set.manifest.maphex).string() + " has " +
            std::to_string(set.map.hexes.size()) + " hexes but " +
            (dir / set.manifest.mapdesc).string() + " gives " +
            std::to_string(set.map.info.xsize) + "x" +
            std::to_string(set.map.info.ysize) + " = " + std::to_string(expected));
    return set;
}

Listing<CampaignListEntry> listCampaigns(const GameDataPaths& paths) {
    Listing<CampaignListEntry> out;
    for (const auto& cmp :
         filesWithExtension(paths.campaignDir(), ".cmp", "CAMPAIGN", out.problems)) {
        try {
            CampaignInfo info = loadCampaignInfo(cmp);
            BattleTable battles = loadBattleTable(cmp.parent_path() / info.database);
            out.entries.push_back({cmp, std::move(info), std::move(battles)});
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
