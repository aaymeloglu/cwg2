#include "gamedata/roster.h"

#include "assets/file_bytes.h"
#include "assets/table.h"

namespace cwg2 {

std::vector<UnitRecord> parseUnits(const uint8_t* data, size_t size, const std::string& name) {
    const Table t = parseTable(data, size, name, '\t');
    std::vector<UnitRecord> out;
    out.reserve(t.rows.size());
    for (size_t r = 0; r < t.rows.size(); ++r) {
        requireCols(t, r, 35);
        UnitRecord u;
        u.id = fieldInt(t, r, 0);
        u.leaderId = fieldInt(t, r, 1);
        u.name = fieldStr(t, r, 2);
        u.commandStructure = fieldStr(t, r, 3);
        u.parentOrgId = fieldInt(t, r, 4);
        u.men = fieldInt(t, r, 20);
        u.origMen = fieldInt(t, r, 21);
        u.raw = t.rows[r];
        out.push_back(std::move(u));
    }
    return out;
}

std::vector<UnitRecord> loadUnits(const std::filesystem::path& path) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parseUnits(bytes.data(), bytes.size(), path.string());
}

std::vector<LeaderRecord> parseLeaders(const uint8_t* data, size_t size,
                                       const std::string& name) {
    const Table t = parseTable(data, size, name, '\t');
    std::vector<LeaderRecord> out;
    out.reserve(t.rows.size());
    for (size_t r = 0; r < t.rows.size(); ++r) {
        requireCols(t, r, 19);
        LeaderRecord l;
        l.id = fieldInt(t, r, 0);
        l.name = fieldStr(t, r, 1);
        l.unitName = fieldStr(t, r, 2);
        l.raw = t.rows[r];
        out.push_back(std::move(l));
    }
    return out;
}

std::vector<LeaderRecord> loadLeaders(const std::filesystem::path& path) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parseLeaders(bytes.data(), bytes.size(), path.string());
}

std::vector<OrgRecord> parseOrgs(const uint8_t* data, size_t size, const std::string& name) {
    const Table t = parseTable(data, size, name, '\t');
    std::vector<OrgRecord> out;
    out.reserve(t.rows.size());
    for (size_t r = 0; r < t.rows.size(); ++r) {
        requireCols(t, r, 25);
        OrgRecord o;
        o.id = fieldInt(t, r, 0);
        o.name = fieldStr(t, r, 1);
        o.raw = t.rows[r];
        out.push_back(std::move(o));
    }
    return out;
}

std::vector<OrgRecord> loadOrgs(const std::filesystem::path& path) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parseOrgs(bytes.data(), bytes.size(), path.string());
}

}  // namespace cwg2
