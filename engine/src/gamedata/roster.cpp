#include "gamedata/roster.h"

#include <cmath>
#include <string>

#include "assets/file_bytes.h"
#include "assets/parse_util.h"
#include "assets/table.h"

namespace cwg2 {

// See roster.h's own citation for the full derivation.
int organizationStrength(int stat7, int stat8, int men) {
    const auto f = [](int x) { return (x + (100.0 - x) * 0.25) * 0.01; };
    const int result = static_cast<int>(std::lround(f(stat7) * f(stat8) * men));
    return (men > 0 && result < 1) ? 1 : result;
}

namespace {

// atoi on a typed column the Stage 40 reload reads (the loaders' `_atoi`; parseIntLenient is the
// port's atoi). The older typed columns keep the strict fieldInt.
int atoiField(const Table& t, size_t row, size_t col) { return parseIntLenient(fieldStr(t, row, col)); }

// 00406580 case 0x13 reads the four pool slots +0xb0..+0xbc with loader_GetSubField 00475560
// (field, ',', k) for k = 0..3 (decomp): the k-th ','-separated part keeps only its digits and '-',
// then atoi. So a missing part reads 0 (not 99999), parts past the fourth are ignored, and the
// literal '"' pair 117 of 215 files wrap the list in (docs/formats/org.md) drops out. Every shipped
// row has at least four parts (pins-reload §11).
std::array<int, 4> parseLeaderPool(const std::string& field) {
    std::array<int, 4> out{};
    size_t pos = 0;
    for (int& slot : out) {
        std::string kept;
        for (; pos < field.size() && field[pos] != ','; ++pos)
            if ((field[pos] >= '0' && field[pos] <= '9') || field[pos] == '-') kept += field[pos];
        if (pos < field.size()) ++pos;  // past the ','
        slot = parseIntLenient(kept);
    }
    return out;
}

// The loaders' 0/1 flag columns store 0 for any other value: .LDR f14..f17 (00407040,
// 407284..40728f) and .ORG f24 (00406580 case 0x18).
bool flag01(int v) { return v == 1; }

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
        // 00405ff0's cols 10, 11 and 14 (+0x84, +0x88, +0x9c), which the reload's 004ad3b0 rewrites.
        u.stat10 = atoiField(t, r, 10);
        u.stat11 = atoiField(t, r, 11);
        u.supply = atoiField(t, r, 14);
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
        // 00407040: f9 -> +0x74, f13 -> +0x8c, f15 -> +0x94 and f16 -> +0x98 (0/1 flags).
        l.f9 = atoiField(t, r, 9);
        l.f13 = atoiField(t, r, 13);
        l.woundedThisBattle = flag01(atoiField(t, r, 15));
        l.minted = flag01(atoiField(t, r, 16));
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
        o.leaderPool = parseLeaderPool(fieldStr(t, r, 19));
        // 00406580 cases 6..11, 13, 14 and 21..24 (pins-reload §11).
        o.f6 = atoiField(t, r, 6);
        o.f7 = atoiField(t, r, 7);
        o.f8 = atoiField(t, r, 8);
        o.f9 = atoiField(t, r, 9);
        o.f10 = atoiField(t, r, 10);
        o.f11 = atoiField(t, r, 11);
        o.men = atoiField(t, r, 13);
        o.f14 = atoiField(t, r, 14);
        o.f21 = atoiField(t, r, 21);
        o.f22 = atoiField(t, r, 22);
        const int f23 = atoiField(t, r, 23);
        o.f23 = (f23 < 0 || f23 > 40) ? 0 : f23;  // case 0x17: outside 0..40 stores 0
        o.f24 = flag01(atoiField(t, r, 24)) ? 1 : 0;  // case 0x18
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
