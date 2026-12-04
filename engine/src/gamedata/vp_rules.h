#pragma once

#include <filesystem>
#include <string>

namespace cwg2 {

// The six [main] VP constants of Civilwar.ini, as 0045ab90 stores them (re/export/stage38-evidence/
// pins-vp.md §1). Read once per process in the original (WinMain -> 004a0c60 -> 4a0dc1); the port reads
// them with each scenario load (loadScenarioSet), which is the same while the file does not change.
// A missing file or key leaves 0 (GetPrivateProfileStringA's "error" default through atoi/atof).
struct VpRules {
    int attacksToCreate = 0;   // VP_attacks_to_create [0x581190]; shipped 3
    int attackRegiment = 0;    // VP_attack_regiment [0x581194] (level 3); shipped 3
    int attackBrigade = 0;     // VP_attack_brigade [0x581198] (other levels); shipped 6
    int creationRegiment = 0;  // VP_creation_regiment / 2 [0x5811a0] (45acb5..45acc6); shipped 10 -> 5
    int creationBrigade = 0;   // VP_creation_brigade / 2 [0x58119c] (45accb..45ace0); shipped 20 -> 10
    float hold = 0.0f;         // VP_hold x 0.5f, stored as float [0x5811a8] (45acac..45acd1); shipped .05 -> 0.025f
    bool operator==(const VpRules&) const = default;
};

// 0045ab90: `execDir`/civilwar.ini (the original's cwd, built by 00486b50; the name is matched
// case-insensitively), section [main]. Integers parse as atoi, VP_hold as atof (leading numeric prefix,
// else 0); the creation values are halved with C truncation, VP_hold is multiplied by 0.5 and rounded to
// float. Never throws: a missing or unreadable file gives VpRules{}. Port bound: a line without '=' makes
// the port's INI parser reject the file (all zeros), where GetPrivateProfileStringA skips that line.
VpRules loadVpRules(const std::filesystem::path& execDir);

// One line naming the six loaded values, for the dev logs (--grind-unit, --combat-log).
std::string describeVpRules(const VpRules& rules);

}  // namespace cwg2
