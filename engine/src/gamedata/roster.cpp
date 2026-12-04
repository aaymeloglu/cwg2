#include "gamedata/roster.h"

#include <charconv>
#include <cmath>
#include <stdexcept>

#include "assets/file_bytes.h"
#include "assets/table.h"

namespace cwg2 {

// See roster.h's own citation for the full derivation.
int organizationStrength(int stat7, int stat8, int men) {
    const auto f = [](int x) { return (x + (100.0 - x) * 0.25) * 0.01; };
    const int result = static_cast<int>(std::lround(f(stat7) * f(stat8) * men));
    return (men > 0 && result < 1) ? 1 : result;
}

namespace {

// .ORG field 19 (the leader-pool comma sub-list) is wrapped in a literal
// leading/trailing '"' in 149,921 of 234,923 corpus rows (117 of 215 files,
// e.g. 2VICKS1.ORG) and bare in the rest — always both-or-neither, never a
// partial quote. Read_Arm.wri doesn't explain it; likely a re-export quirk
// from a tool that quotes comma-containing fields. Stripped here rather than
// in the generic Table/splitList reader, since no other tabular format in the
// corpus shows this pattern (docs/formats/org.md).
std::vector<int> parseLeaderPool(const Table& t, size_t row, size_t col) {
    std::string field = fieldStr(t, row, col);
    if (field.size() >= 2 && field.front() == '"' && field.back() == '"')
        field = field.substr(1, field.size() - 2);
    std::vector<int> out;
    for (const std::string& part : splitList(field)) {
        int value = 0;
        const auto [ptr, ec] = std::from_chars(part.data(), part.data() + part.size(), value);
        if (ec != std::errc() || ptr != part.data() + part.size())
            throw std::runtime_error(t.name + " row " + std::to_string(row) + " col " +
                                     std::to_string(col) + ": bad list entry '" + part + "'");
        out.push_back(value);
    }
    return out;
}

}  // namespace

std::vector<UnitRecord> parseUnits(const uint8_t* data, size_t size, const std::string& name) {
    const Table t = parseTable(data, size, name, '\t');
    std::vector<UnitRecord> out;
    out.reserve(t.rows.size());
    for (size_t r = 0; r < t.rows.size(); ++r) {
        requireCols(t, r, 35);
        UnitRecord u;
        u.id = fieldInt(t, r, 0);
        u.orgNodeId = fieldInt(t, r, 1);
        u.name = fieldStr(t, r, 2);
        u.commandStructure = fieldStr(t, r, 3);
        u.unitTypeId = fieldInt(t, r, 4);
        u.weaponId = fieldInt(t, r, 5);
        u.leaderId = fieldInt(t, r, 6);
        u.u7 = fieldInt(t, r, 7);
        u.u8 = fieldInt(t, r, 8);
        u.formation = fieldInt(t, r, 18);
        u.hexId = fieldInt(t, r, 12);
        u.arrivalTurn = fieldInt(t, r, 13);
        u.movePoints = fieldInt(t, r, 15);
        u.side = fieldInt(t, r, 19);
        u.men = fieldInt(t, r, 20);
        u.origMen = fieldInt(t, r, 21);
        u.attachedOrgId = fieldInt(t, r, 22);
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
        l.side = fieldInt(t, r, 3);
        l.branchId = fieldInt(t, r, 4);
        l.rankId = fieldInt(t, r, 5);
        l.u6 = fieldInt(t, r, 6);
        l.u7 = fieldInt(t, r, 7);
        l.u8 = fieldInt(t, r, 8);
        l.health = fieldInt(t, r, 10);
        l.outOfAction = fieldInt(t, r, 14) == 1;
        l.portraitGfxId = fieldInt(t, r, 11);
        l.commandId = fieldInt(t, r, 12);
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
        o.unitTypeId = fieldInt(t, r, 3);
        o.weaponId = fieldInt(t, r, 4);
        o.leaderId = fieldInt(t, r, 5);
        o.side = fieldInt(t, r, 12);
        o.corpsOrgId = fieldInt(t, r, 15);
        o.divisionOrgId = fieldInt(t, r, 16);
        o.brigadeOrgId = fieldInt(t, r, 17);
        o.u18 = fieldInt(t, r, 18);
        o.orgLevel = fieldInt(t, r, 20);
        // The four fixed slots take the list's first four entries (every shipped row has exactly
        // four). Seam placeholder: lane A pins the loader's rule for a shorter or longer list.
        const std::vector<int> pool = parseLeaderPool(t, r, 19);
        for (size_t k = 0; k < o.leaderPool.size() && k < pool.size(); ++k) o.leaderPool[k] = pool[k];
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
