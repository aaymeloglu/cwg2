#include "gamedata/scenario.h"

#include <charconv>
#include <stdexcept>

#include "assets/file_bytes.h"
#include "assets/ini.h"
#include "assets/table.h"  // splitList

namespace cwg2 {
namespace {

int toInt(const std::string& s, const std::string& context) {
    int value = 0;
    const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), value);
    if (ec != std::errc() || ptr != s.data() + s.size())
        throw std::runtime_error(context + ": not an integer: '" + s + "'");
    return value;
}

// fyear/lyear store a 0-based offset from 1861, not the calendar year itself
// (measured: every shipped SCF has fyear/lyear in {0,1,2,3}; cross-checked
// against 2Fred1.scf, which is historically May 1863 and stores fyear=2).
int toYear(const std::string& s, const std::string& context) {
    return 1861 + toInt(s, context);
}

std::vector<int> toIntList(const std::string& s, const std::string& context) {
    std::vector<int> out;
    for (const std::string& part : splitList(s)) out.push_back(toInt(part, context));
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
    s.shortDescription = doc.joined("description");
    s.fullDescription = doc.joined("text");
    s.firstPlayer = toInt(doc.value("first_player"), name + " first_player");
    s.historical = toInt(doc.value("f_historical"), name + " f_historical");
    s.level = toInt(doc.value("level"), name + " level");
    s.firstTurn = GameDate{.month = 1 + toInt(doc.value("fmonth"), name + " fmonth"),
                           .day = 1 + toInt(doc.value("fday"), name + " fday"),
                           .year = toYear(doc.value("fyear"), name + " fyear"),
                           .hour = toInt(doc.value("ftime"), name + " ftime")};
    s.lastTurn = GameDate{.month = 1 + toInt(doc.value("lmonth"), name + " lmonth"),
                          .day = 1 + toInt(doc.value("lday"), name + " lday"),
                          .year = toYear(doc.value("lyear"), name + " lyear"),
                          .hour = toInt(doc.value("ltime"), name + " ltime")};
    s.vp = toIntList(doc.value("VP"), name + " VP");
    s.supply = toIntList(doc.value("supply"), name + " supply");
    s.morale = toIntList(doc.value("morale"), name + " morale");
    // Leader keys are present in every shipped .SCF (measured across all 213
    // scenarios), but the .SAF save format may omit them entirely — observed
    // in both shipped .SAF saves (Tutorial), which track no named commander.
    // Default to empty/0 rather than throw so loadScenarioInfo also serves SAF.
    s.rebLeaderName = doc.optValue("r_leader_name", "");
    s.rebLeaderGfxId = toInt(doc.optValue("r_leader_gfx_id", "0"), name + " r_leader_gfx_id");
    s.unionLeaderName = doc.optValue("u_leader_name", "");
    s.unionLeaderGfxId = toInt(doc.optValue("u_leader_gfx_id", "0"), name + " u_leader_gfx_id");
    return s;
}

ScenarioInfo loadScenarioInfo(const std::filesystem::path& path) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parseScenarioInfo(bytes.data(), bytes.size(), path.string());
}

MapInfo parseMapInfo(const uint8_t* data, size_t size, const std::string& name) {
    const IniDoc doc = parseIni(data, size, name);
    MapInfo m;
    m.xsize = toInt(doc.value("xsize"), name + " xsize");
    m.ysize = toInt(doc.value("ysize"), name + " ysize");
    m.description = doc.joined("description");
    return m;
}

MapInfo loadMapInfo(const std::filesystem::path& path) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parseMapInfo(bytes.data(), bytes.size(), path.string());
}

}  // namespace cwg2
