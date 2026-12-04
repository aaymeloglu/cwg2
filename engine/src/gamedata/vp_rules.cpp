#include "gamedata/vp_rules.h"

#include <cstdio>
#include <cstdlib>
#include <exception>

#include "assets/ini.h"
#include "gamedata/resolve_sibling.h"

namespace cwg2 {

VpRules loadVpRules(const std::filesystem::path& execDir) {
    VpRules rules;
    try {
        const IniDoc doc = loadIni(resolveSiblingCaseInsensitive(execDir, "civilwar.ini"));
        const std::vector<const IniDoc*> mains = doc.sections("main");
        if (mains.empty()) return rules;
        const IniDoc& main = *mains.front();
        // GetPrivateProfileStringA("main", key, "error", ...): the first matching key; "error" parses as 0.
        const auto text = [&](const char* key) { return main.optValue(key, "error"); };
        const auto atoiKey = [&](const char* key) { return std::atoi(text(key).c_str()); };
        rules.attacksToCreate = atoiKey("VP_attacks_to_create");
        rules.attackRegiment = atoiKey("VP_attack_regiment");
        rules.attackBrigade = atoiKey("VP_attack_brigade");
        rules.creationRegiment = atoiKey("VP_creation_regiment") / 2;  // cdq; sub; sar 1: truncates toward 0
        rules.creationBrigade = atoiKey("VP_creation_brigade") / 2;
        rules.hold = float(std::strtod(text("VP_hold").c_str(), nullptr) * 0.5);  // fmul [0x4ea1a0]; fstp dword
    } catch (const std::exception&) {
        return VpRules{};
    }
    return rules;
}

std::string describeVpRules(const VpRules& r) {
    char buf[160];
    std::snprintf(buf, sizeof(buf),
                  "vp-rules attacks_to_create=%d attack_regiment=%d attack_brigade=%d creation_regiment=%d "
                  "creation_brigade=%d hold=%.9g",
                  r.attacksToCreate, r.attackRegiment, r.attackBrigade, r.creationRegiment, r.creationBrigade,
                  double(r.hold));
    return buf;
}

}  // namespace cwg2
