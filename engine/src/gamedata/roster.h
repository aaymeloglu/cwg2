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
    int men = 0;                   // field 20 ("Men" per Read_Arm.wri)
    int origMen = 0;               // field 21 ("Orig Men")
    std::vector<std::string> raw;  // all 35 fields, verbatim
};

// One .LDR row = one leader. 19 canonical fields.
struct LeaderRecord {
    int id = 0;            // field 0
    std::string name;      // field 1
    std::string unitName;  // field 2
    std::vector<std::string> raw;  // all 19 fields
};

// One .ORG row = one command-structure node. 25 canonical fields; field 19 is
// a comma sub-list.
struct OrgRecord {
    int id = 0;        // field 0
    std::string name;  // field 1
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
