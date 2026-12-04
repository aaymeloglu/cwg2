#include "gamedata/campaign.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <stdexcept>
#include <string_view>

#include "assets/file_bytes.h"
#include "assets/ini.h"
#include "assets/parse_util.h"
#include "assets/table.h"
#include "gamedata/resolve_sibling.h"

namespace cwg2 {
namespace {

const std::vector<std::string> kBtlHeader = {
    "Current Battle", "Confed Major", "CM text", "Confed Minor", "Cm text", "Draw",
    "Draw text",      "Union Minor",  "Um text", "Union Major",  "UM text"};

std::string upper(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::toupper(c)); });
    return s;
}

// DEVIATION (#179): ALLWEST.BTL's #Battle9 row 2Vicks5 sends a Union Major to "EC Stones4", but
// Stones4's only row is under #Battle3, so battle 10's lookup fails and the original goes on with
// uninitialised buffers (004a6590 "Next Battle not found"; pins-flow headline 10). Ruled a typo: the
// cell reads "EC 3Vicks5", as the #Battle8 copy of the row does. Keyed on the file, section, row,
// column and the shipped text, so nothing else (and no edited copy) is touched.
void applyBtlCorrections(const std::string& name, BattleTable& t) {
    if (upper(std::filesystem::path(name).filename().string()) != "ALLWEST.BTL") return;
    for (BattleRow& row : t.rows) {
        BattleOutcome& unionMajor = row.outcome[4];
        if (row.section == 9 && row.current == "2Vicks5" && unionMajor.next == "EC Stones4")
            unionMajor.next = "EC 3Vicks5";
    }
}

}  // namespace

CampaignInfo parseCampaignInfo(const uint8_t* data, size_t size, const std::string& name) {
    const IniDoc doc = parseIni(data, size, name);
    CampaignInfo c;
    c.fileName = doc.value("campaign");
    c.fullName = doc.value("fullname");
    c.database = doc.value("database");
    c.portrait = doc.value("portrait");
    c.rebLeaderName = doc.value("r_leader_name");
    c.rebLeaderGfxId = parseInt(doc.value("r_leader_gfx_id"), name + " r_leader_gfx_id");
    c.unionLeaderName = doc.value("u_leader_name");
    c.unionLeaderGfxId = parseInt(doc.value("u_leader_gfx_id"), name + " u_leader_gfx_id");
    c.description = doc.joined("description");
    c.text = doc.joined("text");
    c.endBattleText = doc.joined("End_battle_text");
    return c;
}

CampaignInfo loadCampaignInfo(const std::filesystem::path& path) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parseCampaignInfo(bytes.data(), bytes.size(), path.string());
}

BattleTable parseBattleTable(const uint8_t* data, size_t size, const std::string& name) {
    const Table t = parseTable(data, size, name, '\t');
    if (t.rows.empty() || t.rows[0] != kBtlHeader)
        throw std::runtime_error(name + ": unexpected BTL header row");
    BattleTable out;
    int section = 0;
    for (size_t r = 1; r < t.rows.size(); ++r) {
        if (!t.rows[r].empty() && !t.rows[r][0].empty() && t.rows[r][0][0] == '#') {
            // "#BattleN" seek markers; N as atoi reads it (0 for any other '#' row).
            const std::string& label = t.rows[r][0];
            constexpr std::string_view kPrefix = "#Battle";
            section = label.compare(0, kPrefix.size(), kPrefix) == 0
                          ? std::atoi(label.c_str() + kPrefix.size())
                          : 0;
            out.markers.push_back({label, out.rows.size()});
            continue;
        }
        if (t.rows[r].size() != 11)
            throw std::runtime_error(name + " row " + std::to_string(r) +
                                     ": expected 11 fields, got " +
                                     std::to_string(t.rows[r].size()));
        BattleRow row;
        row.current = t.rows[r][0];
        for (int o = 0; o < 5; ++o)
            row.outcome[o] = BattleOutcome{t.rows[r][1 + o * 2], t.rows[r][2 + o * 2]};
        row.section = section;
        out.rows.push_back(std::move(row));
    }
    applyBtlCorrections(name, out);
    return out;
}

BattleTable loadBattleTable(const std::filesystem::path& path) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parseBattleTable(bytes.data(), bytes.size(), path.string());
}

CampaignFiles loadCampaignFiles(const std::filesystem::path& cmpPath) {
    CampaignFiles out;
    out.info = loadCampaignInfo(cmpPath);
    out.table = loadBattleTable(resolveSiblingCaseInsensitive(cmpPath.parent_path(), out.info.database));
    return out;
}

}  // namespace cwg2
