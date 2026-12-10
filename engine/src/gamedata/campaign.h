#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace cwg2 {

// .CMP campaign metadata (keys measured across all 17 campaigns). The key
// names are misleading vs. their contents (corpus finding, all 17 files):
// "database" holds the sibling .BTL branch-table filename, and "portrait"
// holds the sibling .MRT overview-map filename — neither is what its key
// name suggests, and "portrait" is not the integer its name implies elsewhere
// in the game's data (e.g. leader portraits). Both are kept as plain string
// references here (loud-fail file-existence checks live in the corpus test).
struct CampaignInfo {
    std::string fileName;     // campaign
    std::string fullName;     // fullname
    std::string database;     // database (.BTL reference — the branch table)
    std::string portrait;     // portrait (.MRT reference — the overview map)
    std::string rebLeaderName;
    int rebLeaderGfxId = 0;
    std::string unionLeaderName;
    int unionLeaderGfxId = 0;
    std::string description;    // description= lines, concatenated verbatim (004a6980)
    std::string text;           // single value in shipped data (.FTD reference)
    // End_battle_text (.TXT reference). Empty in 16 of 17 shipped campaigns;
    // CAMPAIGN/63_TENN.TXT is the one exception — two tab-separated
    // "id\ttext" rows of end-of-campaign flavor text (docs/formats/cmp.md).
    std::string endBattleText;
};

// .BTL: campaign battle-outcome branching. Header row is fixed (validated);
// each data row maps a battle to the next battle per outcome, with an
// associated value column (observed always 99999 in shipped data; meaning
// recorded as unknown in docs/formats/btl.md).
//
// `next` is stored as the raw field text, not pre-split, because it carries
// several real quirks (corpus finding, 2026-07-05, all 17 files):
//   - "EC" ("End Campaign") is a sentinel meaning no next battle.
//   - Some fields name more than one scenario separated by whitespace (e.g.
//     "Cross1 HarpFic1") when a battle's outcome forks by an extra condition.
//   - 13 of 17 files end with a fixed, byte-identical 5-row block whose
//     `current` is blank and whose "next" values are bare digits ("1".."5")
//     — a vestigial reference/legend table, not branching data. Consumers
//     should skip rows with an empty `current`.
struct BattleOutcome {
    std::string next;
    std::string value;
};

struct BattleRow {
    std::string current;
    std::array<BattleOutcome, 5> outcome;  // ConfMajor, ConfMinor, Draw, UnionMinor, UnionMajor
    int section = 0;  // N of the nearest "#BattleN" marker above the row (0 = none)
};

// A "#Battle<n>" seek marker (field 0 of a '#' row), in file order. `firstRow` is the index into
// BattleTable::rows of the first data row below it (rows.size() if none follows).
struct BattleMarker {
    std::string label;
    size_t firstRow = 0;
};

// Data rows and markers both in file order: campaign_ReadBtlNextBattle (004a6590) seeks a marker and
// then scans every row below it to EOF (rules/campaign_run.cpp).
struct BattleTable {
    std::vector<BattleRow> rows;
    std::vector<BattleMarker> markers;
};

// A .CMP and the .BTL its database= key names (resolved case-insensitively beside it).
struct CampaignFiles {
    CampaignInfo info;
    BattleTable table;
};

CampaignInfo parseCampaignInfo(const uint8_t* data, size_t size, const std::string& name);
CampaignInfo loadCampaignInfo(const std::filesystem::path& path);
BattleTable parseBattleTable(const uint8_t* data, size_t size, const std::string& name);
BattleTable loadBattleTable(const std::filesystem::path& path);
CampaignFiles loadCampaignFiles(const std::filesystem::path& cmpPath);

}  // namespace cwg2
