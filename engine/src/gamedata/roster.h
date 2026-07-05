#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace cwg2 {

// One .UDT row = one unit. 35 canonical tab fields. Pinned columns are named
// per evidence (see docs/formats/udt.md); the rest await Stage 3. The full raw
// row is retained so semantics can be added without reparsing.
struct UnitRecord {
    int id = 0;                    // field 0: unique unit id
    int leaderId = 0;              // field 1: joins .LDR field 0
    std::string name;              // field 2
    std::string commandStructure;  // field 3: "corps/division/brigade" path
    int parentOrgId = 0;           // field 4: joins .ORG field 0
    // field 5: joins SPREAD/WEAPON.TXT's id column (verified corpus-wide,
    // 15,982 of 15,982 rows, zero exceptions — docs/formats/udt.md).
    int weaponId = 0;
    int men = 0;                   // field 20 ("Men" per Read_Arm.wri)
    int origMen = 0;               // field 21 ("Orig Men")
    std::vector<std::string> raw;  // all 35 fields, verbatim
};

// One .LDR row = one leader. 19 canonical fields.
struct LeaderRecord {
    int id = 0;            // field 0
    std::string name;      // field 1
    std::string unitName;  // field 2
    // field 4: joins SPREAD/BRANCH.TXT's id column (verified corpus-wide,
    // 413,027 of 413,027 rows, zero exceptions — docs/formats/ldr.md).
    int branchId = 0;
    // field 5: joins SPREAD/RANK.TXT's id column (verified corpus-wide,
    // 413,027 of 413,027 rows, zero exceptions — docs/formats/ldr.md).
    int rankId = 0;
    // field 12: the id of the unit or org node this leader commands — joins
    // sibling .UDT (14,234) or .ORG (326,182) ids, or the 99999 "none"
    // sentinel (71,492); 1,119 of 413,027 (0.27%) resolve to neither, the
    // same campaign-carryover phenomenon documented for UDT::parentOrgId —
    // docs/formats/ldr.md.
    int commandId = 0;
    std::vector<std::string> raw;  // all 19 fields
};

// One .ORG row = one command-structure node. 25 canonical fields; field 19 is
// a comma sub-list.
struct OrgRecord {
    int id = 0;        // field 0
    std::string name;  // field 1
    // field 3: this node's own parent reference. Resolves to a sibling .ORG
    // id (88,762 of 234,923) or one of a closed 16-value set {1001..1012,
    // 2001..2004} matching SPREAD/UNITTYPE.TXT's id column exactly
    // (146,116 + 45) — zero rows resolve to neither. See docs/formats/org.md
    // and the campaign-series echelon-id finding in udt.md.
    int parentOrgId = 0;
    // field 4: joins SPREAD/WEAPON.TXT's id column (234,914 of 234,923; the 9
    // exceptions are all weapon id 152 in TUTOR1.ORG, which SPREAD/WEAPON.TXT
    // does not define — docs/formats/org.md).
    int weaponId = 0;
    // field 5: joins sibling .LDR id (verified corpus-wide, 234,923 of
    // 234,923 rows, zero exceptions, zero use of the 99999 sentinel — every
    // org node has a leader — docs/formats/org.md).
    int leaderId = 0;
    // field 19 (comma sub-list): leader pool. Every non-99999 entry resolves
    // to a sibling .LDR id (67,338 of 67,338 non-sentinel entries; 872,354
    // sentinel entries of 939,692 total) — docs/formats/org.md.
    std::vector<int> leaderPool;
    std::vector<std::string> raw;  // all 25 fields
};

std::vector<UnitRecord> parseUnits(const uint8_t* data, size_t size, const std::string& name);
std::vector<UnitRecord> loadUnits(const std::filesystem::path& path);
std::vector<LeaderRecord> parseLeaders(const uint8_t* data, size_t size,
                                       const std::string& name);
std::vector<LeaderRecord> loadLeaders(const std::filesystem::path& path);
std::vector<OrgRecord> parseOrgs(const uint8_t* data, size_t size, const std::string& name);
std::vector<OrgRecord> loadOrgs(const std::filesystem::path& path);

}  // namespace cwg2
