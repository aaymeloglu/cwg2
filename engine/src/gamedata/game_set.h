#pragma once

#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

#include "gamedata/branch_rank.h"
#include "gamedata/campaign.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/map.h"
#include "gamedata/roster.h"
#include "gamedata/scenario.h"
#include "gamedata/spread.h"
#include "gamedata/vp_rules.h"

namespace cwg2 {

// One-call aggregate loaders over the typed gamedata layer, for the Stage 4
// menu screens: the scenario-select list needs every scenario's .SCF metadata,
// the campaign-select list every campaign's .CMP + branch table, and opening a
// scenario needs its map with the MHX↔MPF cross-check that used to live only in
// the corpus test. Stage 5 adds the roster (UDT/LDR/ORG) and hex placement.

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

// One scenario's map: the .MPF metadata (mapdesc), every .MHX hex row
// (maphex), and the scenario's own .TMD terrain-modifier table (terrmod).
// loadScenarioSet cross-validates the first two — hex count ==
// xsize*ysize; `terrainMods` has no such cross-check here (the port's own
// `.TMD` parser is row-count-agnostic; the shipped corpus's fixed 72-row
// shape is enforced by the ORIGINAL engine's reader, not this one --
// docs/formats/tmd.md's own "Stage 3 cross-check" section). A hand-built
// test fixture that skips loadScenarioSet leaves this empty, which
// `rules::terrainEffectSum`'s own overlay treats as "no terrain mod on any
// hex" -- never a crash (Stage 10 Task 4).
struct ScenarioMap {
    MapInfo info;
    std::vector<MapHex> hexes;
    std::vector<TerrainMod> terrainMods;
};

// A scenario's roster (units/leaders/orgs) plus the resolved cross-references
// a unit needs for rendering: its type (sprite set/size), its weapon, its
// commanding leader, and its own org node. Resolution follows
// `loader_ResolveRosterRefs` (Cwg2.exe 00408b70): a plain per-table linear id
// search, id spaces never overlapping across tables once joined against the
// code-correct target (docs/formats/udt.md, "the id-overlap trap"). Indices
// are into the SPREAD/UNITTYPE.TXT and SPREAD/WEAPON.TXT rows the caller
// loaded to build this roster (`resolveRoster`'s `unitTypes`/`weapons`
// arguments) — not stored here, so a renderer that needs the full row
// re-loads the same file and gets the same row order. -1 means the id didn't
// resolve: loud in tests (Stage 3 found zero corpus exceptions for any of
// these joins), but rendering must treat it as "skip decoration," never a
// crash — user mods and hand-edited scenarios are not corpus-guaranteed.
struct Roster {
    std::vector<UnitRecord> units;
    std::vector<LeaderRecord> leaders;
    std::vector<OrgRecord> orgs;

    int unitTypeIndex(const UnitRecord&) const;  // vs the loaded SPREAD/UNITTYPE.TXT rows
    int weaponIndex(const UnitRecord&) const;    // vs the loaded SPREAD/WEAPON.TXT rows
    int leaderIndex(const UnitRecord&) const;    // vs this->leaders, last row with the id
    int orgIndex(const UnitRecord&) const;       // vs this->orgs
    // The same leaderId->index join as leaderIndex, by raw id: the org commander,
    // f18 and pool joins. A duplicated .LDR id resolves to its last row, as in
    // 00408b70 (no break in any of its leader loops).
    int leaderIndexById(int leaderId) const;
    // .ORG/.UDT org id -> index (the same join as orgIndex), for .UDT field 22.
    int orgIndexById(int orgId) const;
    // UNITTYPE.TXT "Branch" (+0x44) for a unit-type id; -1 when the id or the column
    // does not resolve. The leader chain reads an org's branch through its .ORG f3.
    int branchIdOfUnitType(int unitTypeId) const;

private:
    friend Roster resolveRoster(std::vector<UnitRecord>, std::vector<LeaderRecord>,
                                std::vector<OrgRecord>, const SpreadTable&, const SpreadTable&);
    std::unordered_map<int, int> unitTypeIdToIndex_;
    std::unordered_map<int, int> weaponIdToIndex_;
    std::unordered_map<int, int> leaderIdToIndex_;
    std::unordered_map<int, int> orgIdToIndex_;
    std::unordered_map<int, int> unitTypeIdToBranchId_;
};

// Build a Roster from already-parsed units/leaders/orgs and the two rule
// tables their type/weapon fields join against. Exposed directly (not just
// via loadScenarioSet) since the resolution step is a clean unit of RE
// behavior worth testing and reusing on its own.
Roster resolveRoster(std::vector<UnitRecord> units, std::vector<LeaderRecord> leaders,
                     std::vector<OrgRecord> orgs, const SpreadTable& unitTypes,
                     const SpreadTable& weapons);

// At-start hex occupancy: which roster units sit on which hex before turn 1.
// A unit is placed iff `hexId != 99999` (on-board) and `arrivalTurn == 0`
// (not a later reinforcement) — docs/formats/udt.md fields 12/13; the
// placement gate matches `sprite_DrawUnit`'s `placementGate` field
// (+0x98 = arrivalTurn, Task 2 RE). Reinforcements and off-board units are
// simply absent from every hex until Stage 6 gameplay moves them.
struct Placement {
    const std::vector<int>& unitsAt(int col, int row) const;  // empty ref if none

private:
    friend Placement buildPlacement(const std::vector<UnitRecord>&);
    // Keyed by the unit's own hexId encoding (col*100+row) rather than a
    // (col,row) pair, so building and looking up use the identical encoding
    // the roster data already carries.
    std::unordered_map<int, std::vector<int>> unitsByHex_;
};

Placement buildPlacement(const std::vector<UnitRecord>& units);

// A scenario's .MLB rows plus id -> text resolution, mirroring FUN_00412950's
// per-hex label-id cache (docs/formats/mlb.md "Label placement on the map"):
// a hex's own MapHex::labelId is looked up here at render time (Task 7),
// rather than resolved once per hex at load like the original does — same
// result, since the id space never changes after load.
struct MapLabels {
    std::vector<MapLabel> entries;
    // nullptr if id doesn't resolve (the 99999 "no label" sentinel, or an id
    // absent from this scenario's .MLB — never a crash, per every other
    // resolution in this file).
    const std::string* textForId(int id) const;

private:
    friend MapLabels buildMapLabels(std::vector<MapLabel>);
    std::unordered_map<int, int> idToIndex_;
};

MapLabels buildMapLabels(std::vector<MapLabel> labels);

struct ScenarioSet {
    ScenarioManifest manifest;
    ScenarioInfo info;  // .SCF (scenario)
    ScenarioMap map;
    Roster roster;
    Placement placement;
    MapLabels labels;  // .MLB (manifest.maplabel)
    // SPREAD/BRANCH.TXT and SPREAD/RANK.TXT (004a0de0 loads both unconditionally).
    // buildBattleState copies the rank bands the leader chain needs into each org.
    BranchTable branches;
    RankTable ranks;
    // Civilwar.ini's [main] VP constants (loadVpRules(paths.execDir)), a process-wide fact carried here so
    // every battle built or restored from this set takes them; buildBattleState copies them into the state.
    // A set built by hand holds VpRules{} (all 0), as a missing INI does.
    VpRules vpRules;
    // Stage 9 T4: the .NSC path this set was loaded from (loadScenarioSet's
    // own `manifestPath` argument, stashed here) -- ScenarioManifest itself
    // only names its SIBLING files (scenario=.scf, maphex=.mhx, ...), never
    // its own path, and nothing downstream of loadScenarioSet (BattleModel,
    // BattleScreen) carried it either until this field closed that gap.
    // Needed for save/load's own scenario identity: `shell/save_file.h`'s
    // `SaveGame::scenarioStem` is this path's stem (e.g. "BULL1"), not the
    // full path -- a save must stay portable across data-dir relocations, so
    // the load path (Stage 9 Task 5) re-resolves stem -> manifest path via
    // `ctx.paths` the same way `listScenarios` enumerates .NSC files, rather
    // than trusting a stored absolute path. Empty for a `ScenarioSet` a test
    // fixture builds by hand rather than through `loadScenarioSet` (the same
    // "never learned it" degrade `BattleScreen::buildSaveGame`'s own
    // citation documents) -- callers must treat empty as "no scenario
    // identity", not a scenario literally named "".
    std::filesystem::path manifestPath;
};

// Enumerate scenarioDir() for .NSC manifests, loading each one's sibling .SCF.
// Per-entry failures become `problems`; survivors are sorted by fullName.
Listing<ScenarioListEntry> listScenarios(const GameDataPaths& paths);

// Stage 9 Task 5: resolves a save's own `SaveGame::scenarioStem` (the .NSC
// stem, e.g. "BULL1") to its manifest path by scanning scenarioDir() --
// this file's own `ScenarioSet::manifestPath` citation above ("the same
// way listScenarios enumerates .NSC files"). Deliberately NOT `listScenarios`
// itself: that function also loads each entry's sibling .SCF (needed for
// `fullName`/sort order, irrelevant to a stem lookup), so a corrupt sibling
// .SCF elsewhere in the directory would otherwise drop an unrelated,
// perfectly-loadable stem out of the list. Case-insensitive match (shipped
// filenames are uppercase on disk, `game_set.cpp`'s own `hasExtension`
// convention). Empty path = no match -- never throws; degrading a "no such
// scenario" result to a shell notice (or a CLI error line) is the caller's
// job, not this function's (main.cpp's `--scenario`/`--load-save` flags and
// `LoadSaveShellScreen::doLoad()` are its three callers).
std::filesystem::path findScenarioManifestByStem(const GameDataPaths& paths, const std::string& stem);

// Load one scenario's manifest + .SCF + map (.MPF and .MHX) + roster (.UDT,
// .LDR, .ORG) + at-start placement, resolving the manifest's siblings
// case-insensitively relative to its own directory (shipped files are
// uppercase, but user mods and campaign-series siblings have been seen in
// mixed case). Throws loudly (naming both files and both hex counts) if the
// .MHX row count disagrees with the .MPF dimensions — a single explicit load,
// so a hard failure is correct here. `paths` supplies the shared,
// cross-scenario SPREAD/UNITTYPE.TXT and SPREAD/WEAPON.TXT rule tables the
// roster's unit-type/weapon references join against. Tile-id resolution
// (tileId/list3 vs SPREAD/TILEINFO.TXT) is deliberately NOT checked here: a
// bad tile id is a render-time concern (Task 7's renderTerrain skips it
// rather than crashing the frame), not a load-time one — see the corpus test
// for the coverage proving it never actually happens in the shipped data.
ScenarioSet loadScenarioSet(const GameDataPaths& paths,
                            const std::filesystem::path& manifestPath);

// Stage 40 (re/export/stage40-evidence/pins-reload.md §8): battle 2+ of a campaign (004057a0) reads
// only the map parts from files; its roster is the carried army.

// A roster's three record tables before resolution: a manifest's .UDT, .LDR and .ORG, or a
// campaign's carried orgs and leaders with the next battle's units.
struct RosterRecords {
    std::vector<UnitRecord> units;
    std::vector<LeaderRecord> leaders;
    std::vector<OrgRecord> orgs;
};

// The manifest's .UDT, .LDR and .ORG, parsed (loadScenarioSet's roster files).
RosterRecords loadRosterRecords(const std::filesystem::path& manifestPath);

// loadScenarioSet's map part: manifest, .SCF, .MPF/.MHX (cross-checked), .TMD, .MLB, BRANCH/RANK,
// vpRules and manifestPath. The roster and placement are left empty. Battle 1 and standalone
// battles load the map part and the roster part (loadScenarioSet).
// Seam body (Stage 40): loads the whole set and drops the roster; lane A splits it.
ScenarioSet loadScenarioMap(const GameDataPaths& paths, const std::filesystem::path& manifestPath);

// A campaign battle 2+: the map part, then the roster resolved over `records` (every carried org
// and leader, in table order, and the units after the reload's 004ad3b0 copy), then the placement.
ScenarioSet loadCampaignBattleSet(const GameDataPaths& paths, const std::filesystem::path& manifestPath,
                                  RosterRecords records);

// Enumerate campaignDir() for .CMP files, loading each one's .BTL branch table
// (named by info.database). Same per-entry resilience; sorted by fullName.
Listing<CampaignListEntry> listCampaigns(const GameDataPaths& paths);

}  // namespace cwg2
