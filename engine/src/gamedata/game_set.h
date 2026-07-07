#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "gamedata/campaign.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/map.h"
#include "gamedata/scenario.h"

namespace cwg2 {

// One-call aggregate loaders over the typed gamedata layer, for the Stage 4
// menu screens: the scenario-select list needs every scenario's .SCF metadata,
// the campaign-select list every campaign's .CMP + branch table, and opening a
// scenario needs its map with the MHX↔MPF cross-check that used to live only in
// the corpus test. No roster (UDT/LDR/ORG) here — Stage 5 adds it.

struct ScenarioListEntry {
    std::filesystem::path manifestPath;  // the .NSC
    ScenarioInfo info;                   // parsed from the sibling .SCF
};

struct CampaignListEntry {
    std::filesystem::path cmpPath;  // the .CMP
    CampaignInfo info;
    BattleTable battles;  // the sibling .BTL named by info.database
};

// Listing is resilient per entry: a bad file yields a problem string (file +
// reason, carried verbatim from the parser's loud error) instead of aborting
// the whole listing — a menu must still show the 200-odd good scenarios when
// one is corrupt. `entries` is sorted by info.fullName (the UI list order).
template <typename T>
struct Listing {
    std::vector<T> entries;
    std::vector<std::string> problems;
};

// One scenario's map: the .MPF metadata (mapdesc) plus every .MHX hex row
// (maphex). loadScenarioSet cross-validates the two — hex count == xsize*ysize.
struct ScenarioMap {
    MapInfo info;
    std::vector<MapHex> hexes;
};

struct ScenarioSet {
    ScenarioManifest manifest;
    ScenarioInfo info;  // .SCF (scenario)
    ScenarioMap map;
};

// Enumerate scenarioDir() for .NSC manifests, loading each one's sibling .SCF.
// Per-entry failures become `problems`; survivors are sorted by fullName.
Listing<ScenarioListEntry> listScenarios(const GameDataPaths& paths);

// Load one scenario's manifest + .SCF + map (.MPF and .MHX), resolving the
// siblings relative to the manifest's own directory. Throws loudly (naming both
// files and both hex counts) if the .MHX row count disagrees with the .MPF
// dimensions — a single explicit load, so a hard failure is correct here. The
// GameDataPaths handle is unused today (the scenario's own siblings resolve
// relative to manifestPath); it is kept for the shared/cross-scenario tables a
// fuller load will join against, e.g. tileId → SPREAD/TILEINFO.TXT.
ScenarioSet loadScenarioSet(const GameDataPaths&,
                            const std::filesystem::path& manifestPath);

// Enumerate campaignDir() for .CMP files, loading each one's .BTL branch table
// (named by info.database). Same per-entry resilience; sorted by fullName.
Listing<CampaignListEntry> listCampaigns(const GameDataPaths& paths);

}  // namespace cwg2
