#include "gamedata/campaign.h"

#include <charconv>
#include <stdexcept>

#include "assets/file_bytes.h"
#include "assets/ini.h"
#include "assets/table.h"

namespace cwg2 {
namespace {

int toInt(const std::string& s, const std::string& context) {
    int value = 0;
    const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), value);
    if (ec != std::errc() || ptr != s.data() + s.size())
        throw std::runtime_error(context + ": not an integer: '" + s + "'");
    return value;
}

const std::vector<std::string> kBtlHeader = {
    "Current Battle", "Confed Major", "CM text", "Confed Minor", "Cm text", "Draw",
    "Draw text",      "Union Minor",  "Um text", "Union Major",  "UM text"};

}  // namespace

CampaignInfo parseCampaignInfo(const uint8_t* data, size_t size, const std::string& name) {
    const IniDoc doc = parseIni(data, size, name);
    CampaignInfo c;
    c.fileName = doc.value("campaign");
    c.fullName = doc.value("fullname");
    c.database = doc.value("database");
    c.portrait = doc.value("portrait");
    c.rebLeaderName = doc.value("r_leader_name");
    c.rebLeaderGfxId = toInt(doc.value("r_leader_gfx_id"), name + " r_leader_gfx_id");
    c.unionLeaderName = doc.value("u_leader_name");
    c.unionLeaderGfxId = toInt(doc.value("u_leader_gfx_id"), name + " u_leader_gfx_id");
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
    for (size_t r = 1; r < t.rows.size(); ++r) {
        if (!t.rows[r].empty() && !t.rows[r][0].empty() && t.rows[r][0][0] == '#')
            continue;  // "#BattleN" comment rows
        if (t.rows[r].size() != 11)
            throw std::runtime_error(name + " row " + std::to_string(r) +
                                     ": expected 11 fields, got " +
                                     std::to_string(t.rows[r].size()));
        BattleRow row;
        row.current = t.rows[r][0];
        for (int o = 0; o < 5; ++o)
            row.outcome[o] = BattleOutcome{t.rows[r][1 + o * 2], t.rows[r][2 + o * 2]};
        out.rows.push_back(std::move(row));
    }
    return out;
}

BattleTable loadBattleTable(const std::filesystem::path& path) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parseBattleTable(bytes.data(), bytes.size(), path.string());
}

}  // namespace cwg2
