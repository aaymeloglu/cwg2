#include "gamedata/scenario.h"

#include <stdexcept>

#include "assets/file_bytes.h"
#include "assets/ini.h"
#include "assets/parse_util.h"
#include "assets/table.h"  // splitList

namespace cwg2 {
namespace {

// fyear/lyear store a 0-based offset from 1861, not the calendar year itself
// (measured: every shipped SCF has fyear/lyear in {0,1,2,3}; cross-checked
// against 2Fred1.scf, which is historically May 1863 and stores fyear=2).
int toYear(const std::string& s, const std::string& context) {
    return kScfYearBase + parseInt(s, context);
}

std::vector<int> toIntList(const std::string& s, const std::string& context) {
    std::vector<int> out;
    for (const std::string& part : splitList(s)) out.push_back(parseInt(part, context));
    return out;
}

}  // namespace

ScenarioManifest parseScenarioManifest(const uint8_t* data, size_t size,
                                       const std::string& name) {
    const IniDoc doc = parseIni(data, size, name);
    ScenarioManifest m;
    m.scenario = doc.value("scenario");
    m.maplabel = doc.value("maplabel");
    m.terrmod = doc.value("terrmod");
    m.maphex = doc.value("maphex");
    m.mapdesc = doc.value("mapdesc");
    m.leader = doc.value("leader");
    m.unitdata = doc.value("unitdata");
    m.org = doc.value("org");
    return m;
}

ScenarioManifest loadScenarioManifest(const std::filesystem::path& path) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parseScenarioManifest(bytes.data(), bytes.size(), path.string());
}

ScenarioInfo parseScenarioInfo(const uint8_t* data, size_t size, const std::string& name) {
    const IniDoc doc = parseIni(data, size, name);
    ScenarioInfo s;
    s.fullName = doc.value("full_filename");
    // 00471f80 strcats each description= line verbatim (4720b2..472101; pins-s52-text.md §1).
    s.shortDescription = doc.concatenated("description");
    s.fullDescription = doc.lastRaw("text");
    s.firstPlayer = parseInt(doc.value("first_player"), name + " first_player");
    s.historical = parseInt(doc.value("f_historical"), name + " f_historical");
    s.level = parseInt(doc.value("level"), name + " level");
    s.firstTurn = GameDate{.month = 1 + parseInt(doc.value("fmonth"), name + " fmonth"),
                           .day = 1 + parseInt(doc.value("fday"), name + " fday"),
                           .year = toYear(doc.value("fyear"), name + " fyear"),
                           .hour = parseInt(doc.value("ftime"), name + " ftime")};
    s.lastTurn = GameDate{.month = 1 + parseInt(doc.value("lmonth"), name + " lmonth"),
                          .day = 1 + parseInt(doc.value("lday"), name + " lday"),
                          .year = toYear(doc.value("lyear"), name + " lyear"),
                          .hour = parseInt(doc.value("ltime"), name + " ltime")};
    s.vp = toIntList(doc.value("VP"), name + " VP");
    s.supply = toIntList(doc.value("supply"), name + " supply");
    s.morale = toIntList(doc.value("morale"), name + " morale");
    // Leader keys are present in every shipped .SCF (measured across all 213
    // scenarios), but the .SAF save format may omit them entirely — observed
    // in both shipped .SAF saves (Tutorial), which track no named commander.
    // Default to empty/0 rather than throw so loadScenarioInfo also serves SAF.
    s.rebLeaderName = doc.optValue("r_leader_name", "");
    s.rebLeaderGfxId = parseInt(doc.optValue("r_leader_gfx_id", "0"), name + " r_leader_gfx_id");
    s.unionLeaderName = doc.optValue("u_leader_name", "");
    s.unionLeaderGfxId = parseInt(doc.optValue("u_leader_gfx_id", "0"), name + " u_leader_gfx_id");
    return s;
}

ScenarioInfo loadScenarioInfo(const std::filesystem::path& path) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parseScenarioInfo(bytes.data(), bytes.size(), path.string());
}

MapInfo parseMapInfo(const uint8_t* data, size_t size, const std::string& name) {
    const IniDoc doc = parseIni(data, size, name);
    MapInfo m;
    m.xsize = parseInt(doc.value("xsize"), name + " xsize");
    m.ysize = parseInt(doc.value("ysize"), name + " ysize");
    m.description = doc.lastRaw("description");
    return m;
}

MapInfo loadMapInfo(const std::filesystem::path& path) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parseMapInfo(bytes.data(), bytes.size(), path.string());
}

}  // namespace cwg2
