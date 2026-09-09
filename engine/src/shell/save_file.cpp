#include "shell/save_file.h"
#include "shell/battle_restore.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <unordered_set>

#include "assets/ini.h"
#include "assets/parse_util.h"
#include "rules/movement.h"
#include "rules/rng.h"

namespace cwg2 {
namespace {

std::string trim(const std::string& s) {
    size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

std::string boolStr(bool b) { return b ? "1" : "0"; }

int readInt(const IniDoc& sec, const std::string& key, int fallback) {
    const auto values = sec.values(key);
    if (values.empty()) return fallback;
    if (values.size() != 1) throw std::runtime_error(key + ": duplicate key");
    return parseInt(values.front(), sec.sectionName + "." + key);
}

bool readBool(const IniDoc& sec, const std::string& key, bool fallback) {
    const int value = readInt(sec, key, fallback ? 1 : 0);
    if (value != 0 && value != 1) throw std::runtime_error(key + ": expected 0 or 1");
    return value != 0;
}

// Counts cannot exceed the number of sections physically present in the file.
int readCount(const IniDoc& root, const IniDoc& sec, const std::string& key) {
    const int count = readInt(sec, key, 0);
    if (count < 0 || size_t(count) > root.children.size())
        throw std::runtime_error(key + ": invalid section count");
    return count;
}

void validateSaveState(const SaveGame& save) {
    auto require = [](bool valid, const char* message) {
        if (!valid) throw std::runtime_error(message);
    };
    auto side = [](int value) { return value == 0 || value == 1; };
    const auto& state = save.state;
    require(save.version == kSaveFormatVersion, "unsupported save version");
    require(!save.scenarioStem.empty() &&
            save.scenarioStem.find_first_of("/\\\\:") == std::string::npos &&
            save.scenarioStem != "." && save.scenarioStem != "..", "invalid scenario name");
    require(!save.displayName.empty() &&
            save.displayName.find_first_of("/\\\\:\r\n") == std::string::npos &&
            save.displayName != "." && save.displayName != "..", "invalid save name");
    require(side(state.currentSide) && side(state.firstPlayer) && side(save.playerSide),
            "invalid battle side");
    require(state.turn >= 1, "invalid turn");
    require(!save.selectedUnit || (*save.selectedUnit >= 0 && size_t(*save.selectedUnit) < state.units.size()),
            "selected unit is out of range");
    for (const auto* units : {&state.units, &state.pendingReinforcements}) {
        for (const auto& unit : *units) {
            require(side(unit.side), "invalid unit side");
            require(unit.men >= 0 && unit.origMen >= 0 && unit.supply >= 0 && unit.mp >= 0,
                    "negative unit strength, supply or movement points");
            require(unit.formation == 0 || unit.formation == 1, "invalid unit formation");
            require(unit.arrivalTurn >= 0, "invalid arrival turn");
            require((unit.hexId >= 0 && unit.hexId < 10000) || unit.hexId == 99999, "invalid unit hex");
        }
    }
    for (const auto& leader : state.leaders) require(side(leader.side), "invalid leader side");
    for (const auto& [hex, owner] : state.vpOwner)
        require(hex >= 0 && hex < 10000 && side(owner), "invalid victory hex ownership");
    require(state.hasValidUnitIndex(), "invalid occupancy index");
}

std::string csvJoinInts(const std::vector<int>& v) {
    std::string out;
    for (size_t i = 0; i < v.size(); ++i) {
        if (i) out += ',';
        out += std::to_string(v[i]);
    }
    return out;
}

std::vector<std::string> csvSplitStrings(const std::string& s) {
    std::vector<std::string> out;
    size_t start = 0;
    while (start <= s.size()) {
        size_t comma = s.find(',', start);
        const std::string tok = trim(s.substr(start, comma == std::string::npos ? std::string::npos : comma - start));
        if (!tok.empty()) out.push_back(tok);
        if (comma == std::string::npos) break;
        start = comma + 1;
    }
    return out;
}

std::vector<int> csvSplitInts(const std::string& s) {
    std::vector<int> out;
    for (const std::string& tok : csvSplitStrings(s)) out.push_back(parseInt(tok, "integer list"));
    return out;
}

void readPairInto(const IniDoc& sec, const char* key, std::array<int, 2>& dest) {
    const std::vector<int> v = csvSplitInts(sec.optValue(key, ""));
    if (v.size() > 0) dest[0] = v[0];
    if (v.size() > 1) dest[1] = v[1];
}

std::string maskToStr(const std::array<bool, 6>& mask) {
    std::string out(6, '0');
    for (size_t i = 0; i < 6; ++i)
        if (mask[i]) out[i] = '1';
    return out;
}

std::array<bool, 6> maskFromStr(const std::string& s) {
    std::array<bool, 6> out{};
    if (s.empty()) return out;
    if (s.size() != 6 || s.find_first_not_of("01") != std::string::npos)
        throw std::runtime_error("attackedfromdir: expected six binary digits");
    for (size_t i = 0; i < 6; ++i) out[i] = (s[i] == '1');
    return out;
}

bool hasSection(const IniDoc& root, const std::string& name) {
    return !root.sections(name).empty();
}

void writeUnit(std::ostringstream& out, const std::string& header, const BattleUnit& u) {
    out << "\n[" << header << "]\n"
        << "rosterindex=" << u.rosterIndex << "\n"
        << "side=" << u.side << "\n"
        << "stat7=" << u.stat7 << "\n"
        << "stat8=" << u.stat8 << "\n"
        << "stat9=" << u.stat9 << "\n"
        << "stat10=" << u.stat10 << "\n"
        << "stat11=" << u.stat11 << "\n"
        << "hexid=" << u.hexId << "\n"
        << "supply=" << u.supply << "\n"
        << "mp=" << u.mp << "\n"
        << "formation=" << u.formation << "\n"
        << "origmen=" << u.origMen << "\n"
        << "men=" << u.men << "\n"
        << "dugin=" << boolStr(u.dugIn) << "\n"
        << "fleeing=" << boolStr(u.fleeing) << "\n"
        << "fired=" << boolStr(u.fired) << "\n"
        << "movedthishalf=" << boolStr(u.movedThisHalf) << "\n"
        << "weaponidx=" << u.weaponIdx << "\n"
        << "leaderidx=" << u.leaderIdx << "\n"
        << "unittypeidx=" << u.unitTypeIdx << "\n"
        << "arrivalturn=" << u.arrivalTurn << "\n"
        << "leaderpoolidx=" << csvJoinInts(u.leaderPoolIdx) << "\n"
        << "attackedfromdir=" << maskToStr(u.attackedFromDir) << "\n"
        << "outcomecode=" << u.outcomeCode << "\n"
        << "historystat=" << u.historyStat << "\n";
}

BattleUnit parseUnit(const IniDoc& sec) {
    BattleUnit u;
    u.rosterIndex = readInt(sec, "rosterindex", u.rosterIndex);
    u.side = readInt(sec, "side", u.side);
    u.stat7 = readInt(sec, "stat7", u.stat7);
    u.stat8 = readInt(sec, "stat8", u.stat8);
    u.stat9 = readInt(sec, "stat9", u.stat9);
    u.stat10 = readInt(sec, "stat10", u.stat10);
    u.stat11 = readInt(sec, "stat11", u.stat11);
    u.hexId = readInt(sec, "hexid", u.hexId);
    u.supply = readInt(sec, "supply", u.supply);
    u.mp = readInt(sec, "mp", u.mp);
    u.formation = readInt(sec, "formation", u.formation);
    u.origMen = readInt(sec, "origmen", u.origMen);
    u.men = readInt(sec, "men", u.men);
    u.dugIn = readBool(sec, "dugin", u.dugIn);
    u.fleeing = readBool(sec, "fleeing", u.fleeing);
    u.fired = readBool(sec, "fired", u.fired);
    u.movedThisHalf = readBool(sec, "movedthishalf", u.movedThisHalf);
    u.weaponIdx = readInt(sec, "weaponidx", u.weaponIdx);
    u.leaderIdx = readInt(sec, "leaderidx", u.leaderIdx);
    u.unitTypeIdx = readInt(sec, "unittypeidx", u.unitTypeIdx);
    u.arrivalTurn = readInt(sec, "arrivalturn", u.arrivalTurn);
    u.leaderPoolIdx = csvSplitInts(sec.optValue("leaderpoolidx", ""));
    u.attackedFromDir = maskFromStr(sec.optValue("attackedfromdir", ""));
    u.outcomeCode = readInt(sec, "outcomecode", u.outcomeCode);
    u.historyStat = readInt(sec, "historystat", u.historyStat);
    return u;
}

void writeLeader(std::ostringstream& out, int index, const LeaderState& l) {
    out << "\n[leader " << index << "]\n"
        << "health=" << l.health << "\n"
        << "assigned=" << boolStr(l.assigned) << "\n"
        << "side=" << l.side << "\n"
        << "u6=" << l.u6 << "\n"
        << "u7=" << l.u7 << "\n"
        << "u8=" << l.u8 << "\n";
}

LeaderState parseLeader(const IniDoc& sec) {
    LeaderState l;
    l.health = readInt(sec, "health", l.health);
    l.assigned = readBool(sec, "assigned", l.assigned);
    l.side = readInt(sec, "side", l.side);
    l.u6 = readInt(sec, "u6", l.u6);
    l.u7 = readInt(sec, "u7", l.u7);
    l.u8 = readInt(sec, "u8", l.u8);
    return l;
}

void writeAiOrder(std::ostringstream& out, const std::string& header, const AiOrder& o) {
    out << "\n[" << header << "]\n"
        << "unitnum=" << o.unitNum << "\n"
        << "action=" << o.action << "\n"
        << "auxtarget=" << o.auxTarget << "\n"
        << "targethex=" << o.targetHex << "\n"
        << "skipflag=" << boolStr(o.skipFlag) << "\n"
        << "groupindex=" << o.groupIndex << "\n";
}

AiOrder parseAiOrder(const IniDoc& sec) {
    AiOrder o;
    o.unitNum = readInt(sec, "unitnum", o.unitNum);
    o.action = readInt(sec, "action", o.action);
    o.auxTarget = readInt(sec, "auxtarget", o.auxTarget);
    o.targetHex = readInt(sec, "targethex", o.targetHex);
    o.skipFlag = readBool(sec, "skipflag", o.skipFlag);
    o.groupIndex = readInt(sec, "groupindex", o.groupIndex);
    return o;
}

void writeAiGroup(std::ostringstream& out, const std::string& header, const AiGroup& g) {
    out << "\n[" << header << "]\n"
        << "active=" << boolStr(g.active) << "\n"
        << "objectivehex=" << g.objectiveHex << "\n"
        << "posture=" << static_cast<int>(g.posture) << "\n"
        << "order=" << g.order << "\n"
        << "phase0=" << csvJoinInts(g.phase0) << "\n";
}

AiGroup parseAiGroup(const IniDoc& sec) {
    AiGroup g;
    g.active = readBool(sec, "active", g.active);
    g.objectiveHex = readInt(sec, "objectivehex", g.objectiveHex);
    g.posture = static_cast<AiPosture>(readInt(sec, "posture", static_cast<int>(g.posture)));
    g.order = readInt(sec, "order", g.order);
    g.phase0 = csvSplitInts(sec.optValue("phase0", ""));
    return g;
}

void writeAiPlan(std::ostringstream& out, const std::string& prefix, const AiPlan& plan) {
    out << "\n[" << prefix << "]\n"
        << "globalstrategy=" << plan.globalStrategy << "\n"
        << "orders=" << plan.orders.size() << "\n"
        << "groups=" << plan.groups.size() << "\n";
    for (size_t i = 0; i < plan.orders.size(); ++i)
        writeAiOrder(out, prefix + " order " + std::to_string(i), plan.orders[i]);
    for (size_t i = 0; i < plan.groups.size(); ++i)
        writeAiGroup(out, prefix + " group " + std::to_string(i), plan.groups[i]);
}

AiPlan parseAiPlan(const IniDoc& root, const IniDoc& sec, const std::string& prefix) {
    AiPlan plan;
    plan.globalStrategy = readInt(sec, "globalstrategy", plan.globalStrategy);
    const int orderCount = readCount(root, sec, "orders");
    const int groupCount = readCount(root, sec, "groups");
    plan.orders.reserve(static_cast<size_t>(std::max(orderCount, 0)));
    plan.groups.reserve(static_cast<size_t>(std::max(groupCount, 0)));
    for (int i = 0; i < orderCount; ++i)
        plan.orders.push_back(parseAiOrder(root.section(prefix + " order " + std::to_string(i))));
    for (int i = 0; i < groupCount; ++i)
        plan.groups.push_back(parseAiGroup(root.section(prefix + " group " + std::to_string(i))));
    return plan;
}

}  // namespace

std::string writeSaveText(const SaveGame& save) {
    std::ostringstream out;

    out << "; CWG2 port save file -- format version " << kSaveFormatVersion
        << ". Human-readable INI; [session] key names align with the\n"
        << "; original's own .SAF vocabulary where a port field corresponds\n"
        << "; [format doc: docs/formats/sav.md:23].\n"
        << "[save]\n"
        << "version=" << save.version << "\n"
        << "scenario=" << save.scenarioStem << "\n"
        << "name=" << save.displayName << "\n";

    const LossTotals& loss = save.state.losses;
    out << "\n[session]\n"
        << "units=" << save.state.units.size() << "\n"
        << "reinforcements=" << save.state.pendingReinforcements.size() << "\n"
        << "leaders=" << save.state.leaders.size() << "\n"
        << "currentturn=" << save.state.turn << "\n"                    // [format doc sav.md:23]
        << "currentplayer=" << save.state.currentSide << "\n"           // [format doc sav.md:23]
        << "first_player=" << save.state.firstPlayer << "\n"            // [format doc sav.md:23]
        << "humanside=" << save.playerSide << "\n"                      // [format doc sav.md:23]
        << "night=" << boolStr(save.night) << "\n"
        << "selectedunit=" << save.selectedUnit.value_or(-1) << "\n"
        << "aicontrolled=" << boolStr(save.aiControlled[0]) << "," << boolStr(save.aiControlled[1]) << "\n"
        << "men_killed=" << loss.killed[0] << "," << loss.killed[1] << "\n"                    // [format doc sav.md:23]
        << "men_wounded=" << loss.wounded[0] << "," << loss.wounded[1] << "\n"                 // [format doc sav.md:23]
        << "ldrs_killed=" << loss.leadersKilled[0] << "," << loss.leadersKilled[1] << "\n"     // [format doc sav.md:23]
        << "ldrs_wounded=" << loss.leadersWounded[0] << "," << loss.leadersWounded[1] << "\n"  // [format doc sav.md:23]
        << "men_deserted=" << loss.deserted[0] << "," << loss.deserted[1] << "\n"              // [format doc sav.md:23]
        << "men_surrendered=" << loss.eliminated[0] << "," << loss.eliminated[1] << "\n"       // [format doc sav.md:23]
        << "supply_captured=" << loss.supplyCaptured[0] << "," << loss.supplyCaptured[1] << "\n"        // [format doc sav.md:23]
        << "weapons_captured=" << loss.weaponCostCaptured[0] << "," << loss.weaponCostCaptured[1] << "\n"  // [format doc sav.md:23]
        << "leaderslost=" << loss.leadersLost[0] << "," << loss.leadersLost[1] << "\n";

    for (size_t i = 0; i < save.state.units.size(); ++i)
        writeUnit(out, "unit " + std::to_string(i), save.state.units[i]);
    for (size_t i = 0; i < save.state.pendingReinforcements.size(); ++i)
        writeUnit(out, "reinforcement " + std::to_string(i), save.state.pendingReinforcements[i]);

    for (size_t i = 0; i < save.state.leaders.size(); ++i)
        writeLeader(out, static_cast<int>(i), save.state.leaders[i]);

    const auto hexOrders = save.state.multiOccupantHexOrders();
    if (!hexOrders.empty()) {
        out << "\n[stacks]\n";
        for (const auto& [hexId, order] : hexOrders)
            out << "hex" << hexId << "=" << csvJoinInts(order) << "\n";
    }

    {
        std::vector<std::pair<int, int>> vpOwnerSorted(save.state.vpOwner.begin(), save.state.vpOwner.end());
        std::sort(vpOwnerSorted.begin(), vpOwnerSorted.end());
        std::string vpOwnerCsv;
        for (size_t i = 0; i < vpOwnerSorted.size(); ++i) {
            if (i) vpOwnerCsv += ',';
            vpOwnerCsv += std::to_string(vpOwnerSorted[i].first) + ":" + std::to_string(vpOwnerSorted[i].second);
        }
        out << "\n[vp]\n"
            << "vpowner=" << vpOwnerCsv << "\n"
            << "victory_pts=" << save.state.vpAccrued[0] << "," << save.state.vpAccrued[1] << "\n"  // [format doc sav.md:23]
            << "vphexvalue=" << save.state.vpHexValue[0] << "," << save.state.vpHexValue[1] << "\n"
            << "supplypool=" << save.state.supplyPool[0] << "," << save.state.supplyPool[1] << "\n";
    }

    out << "\n[rng]\n"
        << "rngstate=" << save.rngState << "\n"
        << "airngstate=" << save.aiRngState << "\n";

    if (save.aiPlans[0]) writeAiPlan(out, "ai0", *save.aiPlans[0]);
    if (save.aiPlans[1]) writeAiPlan(out, "ai1", *save.aiPlans[1]);

    return out.str();
}

std::optional<SaveGame> parseSaveText(const std::string& text, std::string* err) {
    if (err) err->clear();
    auto fail = [&](const std::string& message) -> std::optional<SaveGame> {
        if (err) *err = message;
        return std::nullopt;
    };

    try {
        const IniDoc root = parseIni(reinterpret_cast<const uint8_t*>(text.data()), text.size(), "save");
        std::unordered_set<std::string> sectionNames;
        for (const auto& section : root.children) {
            std::string name = section.sectionName;
            for (char& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (!sectionNames.insert(name).second) return fail("duplicate save section " + name);
        }

        SaveGame save;

        const IniDoc& saveSec = root.section("save");
        save.version = parseInt(saveSec.value("version"), "save.version");
        if (save.version != kSaveFormatVersion) return fail("unsupported save version " + std::to_string(save.version));
        save.scenarioStem = saveSec.value("scenario");
        save.displayName = saveSec.value("name");

        const IniDoc& sessionSec = root.section("session");
        const int unitCount = readCount(root, sessionSec, "units");
        const int reinforcementCount = readCount(root, sessionSec, "reinforcements");
        const int leaderCount = readCount(root, sessionSec, "leaders");

        save.state.turn = readInt(sessionSec, "currentturn", save.state.turn);
        save.state.currentSide = readInt(sessionSec, "currentplayer", save.state.currentSide);
        save.state.firstPlayer = readInt(sessionSec, "first_player", save.state.firstPlayer);
        save.playerSide = readInt(sessionSec, "humanside", save.playerSide);
        save.night = readBool(sessionSec, "night", save.night);
        {
            const int selected = readInt(sessionSec, "selectedunit", -1);
            if (selected < -1) return fail("invalid selected unit");
            save.selectedUnit = (selected < 0) ? std::nullopt : std::optional<int>(selected);
        }
        {
            const std::vector<int> ac = csvSplitInts(sessionSec.optValue("aicontrolled", ""));
            if (ac.size() > 2 || std::any_of(ac.begin(), ac.end(), [](int v) { return v != 0 && v != 1; }))
                return fail("invalid AI seats");
            save.aiControlled[0] = ac.size() > 0 && ac[0] != 0;
            save.aiControlled[1] = ac.size() > 1 && ac[1] != 0;
        }

        LossTotals& loss = save.state.losses;
        readPairInto(sessionSec, "men_killed", loss.killed);
        readPairInto(sessionSec, "men_wounded", loss.wounded);
        readPairInto(sessionSec, "ldrs_killed", loss.leadersKilled);
        readPairInto(sessionSec, "ldrs_wounded", loss.leadersWounded);
        readPairInto(sessionSec, "men_deserted", loss.deserted);
        readPairInto(sessionSec, "men_surrendered", loss.eliminated);
        readPairInto(sessionSec, "supply_captured", loss.supplyCaptured);
        readPairInto(sessionSec, "weapons_captured", loss.weaponCostCaptured);
        readPairInto(sessionSec, "leaderslost", loss.leadersLost);

        save.state.units.reserve(static_cast<size_t>(std::max(unitCount, 0)));
        for (int i = 0; i < unitCount; ++i)
            save.state.units.push_back(parseUnit(root.section("unit " + std::to_string(i))));
        save.state.pendingReinforcements.reserve(static_cast<size_t>(std::max(reinforcementCount, 0)));
        for (int i = 0; i < reinforcementCount; ++i)
            save.state.pendingReinforcements.push_back(
                parseUnit(root.section("reinforcement " + std::to_string(i))));

        save.state.leaders.reserve(static_cast<size_t>(std::max(leaderCount, 0)));
        for (int i = 0; i < leaderCount; ++i)
            save.state.leaders.push_back(parseLeader(root.section("leader " + std::to_string(i))));

        save.state.rebuildUnitIndex();
        if (hasSection(root, "stacks")) {
            const IniDoc& stacksSec = root.section("stacks");
            std::unordered_set<int> seenHexes;
            for (const IniDoc::Entry& entry : stacksSec.entries) {
                std::string key = entry.key;
                for (char& c : key) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                if (key.rfind("hex", 0) != 0) continue;  // unknown key, tolerated (forward-compat)
                const int hexId = parseInt(key.substr(3), "stack hex");
                if (!seenHexes.insert(hexId).second) return fail("duplicate stack hex");
                const std::vector<int> order = csvSplitInts(entry.value);
                if (!save.state.applyHexOrder(hexId, order))
                    return fail("stacks: hex " + std::to_string(hexId) +
                                " order doesn't match its own unit membership");
            }
        }

        if (hasSection(root, "vp")) {
            const IniDoc& vpSec = root.section("vp");
            for (const std::string& tok : csvSplitStrings(vpSec.optValue("vpowner", ""))) {
                const size_t colon = tok.find(':');
                if (colon == std::string::npos) return fail("invalid victory hex entry");
                const int hex = parseInt(tok.substr(0, colon), "vp hex");
                const int side = parseInt(tok.substr(colon + 1), "vp side");
                save.state.vpOwner[hex] = side;
            }
            readPairInto(vpSec, "victory_pts", save.state.vpAccrued);
            readPairInto(vpSec, "vphexvalue", save.state.vpHexValue);
            readPairInto(vpSec, "supplypool", save.state.supplyPool);
        }

        if (hasSection(root, "rng")) {
            const IniDoc& rngSec = root.section("rng");
            save.rngState = rngSec.optValue("rngstate", "");
            save.aiRngState = rngSec.optValue("airngstate", "");
        }

        for (int side = 0; side < 2; ++side) {
            const std::string prefix = "ai" + std::to_string(side);
            if (hasSection(root, prefix))
                save.aiPlans[side] = parseAiPlan(root, root.section(prefix), prefix);
        }

        validateSaveState(save);
        return save;
    } catch (const std::exception& e) {
        return fail(e.what());
    }
}

RestoredBattle restoreBattle(const SaveGame& save, ScenarioSet scenario) {
    validateSaveState(save);
    auto require = [](bool valid, const char* message) {
        if (!valid) throw std::runtime_error(message);
    };
    const BattleState& state = save.state;
    require(state.firstPlayer == scenario.info.firstPlayer, "save does not match the scenario's opening side");
    require(state.leaders.size() == scenario.roster.leaders.size(), "save leader table does not match the scenario");
    require(scenario.manifestPath.empty() ||
            equalsIgnoreCase(scenario.manifestPath.stem().string(), save.scenarioStem),
            "save does not match the scenario name");
    std::vector<bool> seen(scenario.roster.units.size());
    for (const auto* units : {&state.units, &state.pendingReinforcements}) {
        const bool pending = units == &state.pendingReinforcements;
        for (const auto& unit : *units) {
            require(unit.rosterIndex >= 0 && size_t(unit.rosterIndex) < seen.size(),
                    "save unit references an absent roster entry");
            require(!seen[size_t(unit.rosterIndex)], "duplicate saved roster entry");
            seen[size_t(unit.rosterIndex)] = true;
            const auto& authored = scenario.roster.units[size_t(unit.rosterIndex)];
            require(unit.side == authored.side, "save unit side does not match its roster");
            // These joins are immutable in the current port. Leader assignment
            // changes during combat and is validated by bounds instead.
            require(unit.unitTypeIdx == scenario.roster.unitTypeIndex(authored) &&
                    unit.weaponIdx == scenario.roster.weaponIndex(authored),
                    "save unit type or weapon does not match the scenario tables");
            require(unit.leaderIdx >= -1 &&
                    (unit.leaderIdx == -1 || size_t(unit.leaderIdx) < state.leaders.size()),
                    "save unit references an absent leader");
            for (int idx : unit.leaderPoolIdx)
                require(idx >= 0 && size_t(idx) < state.leaders.size(), "invalid saved leader pool");
            require(pending ? unit.arrivalTurn > 0 : unit.arrivalTurn == 0,
                    "save unit is in the wrong arrival list");
            require((pending && unit.hexId == 99999) || hexAt(scenario.map, unit.hexId),
                    "save unit is outside the scenario map");
        }
    }
    for (size_t i = 0; i < seen.size(); ++i) {
        const auto& unit = scenario.roster.units[i];
        require(seen[i] == (unit.hexId != 99999 || unit.arrivalTurn != 0),
                "save roster membership does not match the scenario");
    }
    for (const auto& [hex, owner] : state.vpOwner) {
        (void)owner;
        require(hexAt(scenario.map, hex) != nullptr, "saved victory hex is outside the scenario map");
    }
    for (const auto& unit : state.units) {
        const auto& occupants = state.unitsAt(unit.hexId);
        require(occupants.size() <= 2, "saved hex exceeds the stacking limit");
        for (int idx : occupants)
            require(state.units[size_t(idx)].side == state.units[size_t(occupants.front())].side,
                    "saved hex contains opposing units");
    }
    auto unitIndex = [&](int idx) { return idx >= 0 && size_t(idx) < state.units.size(); };
    for (const auto& plan : save.aiPlans) {
        if (!plan) continue;
        require(plan->globalStrategy == 0 || plan->globalStrategy == 1, "invalid saved AI strategy");
        for (const auto& group : plan->groups) {
            for (int idx : group.phase0) require(unitIndex(idx), "invalid saved AI group member");
        }
        for (const auto& order : plan->orders) {
            require(order.action == AiAction::kTerminator || unitIndex(order.unitNum),
                    "invalid saved AI order unit");
            require(order.groupIndex >= -1 &&
                    (order.groupIndex == -1 || size_t(order.groupIndex) < plan->groups.size()),
                    "invalid saved AI order group");
        }
    }
    StdRng rng(0), aiRng(0);
    require(rng.deserializeState(save.rngState) && aiRng.deserializeState(save.aiRngState),
            "save has missing or invalid random-generator state");

    BattleModel model(std::move(scenario), state);
    model.playerSide = save.playerSide;
    model.night = save.night;
    model.selectedUnit = save.selectedUnit;
    model.aiControlled = save.aiControlled;
    return {std::move(model), {save.rngState, save.aiRngState, save.aiPlans, save.displayName}};
}

bool writeSaveFile(const std::filesystem::path& path, const SaveGame& save) {
    std::error_code ec;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec); // open below reports failure
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    const std::string text = writeSaveText(save);
    out << text;
    return out.good();
}

std::optional<SaveGame> loadSaveFile(const std::filesystem::path& path, std::string* err) {
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) {
        if (err) *err = path.string() + ": no such file";
        return std::nullopt;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        if (err) *err = path.string() + ": could not open";
        return std::nullopt;
    }
    std::ostringstream buf;
    buf << in.rdbuf();
    return parseSaveText(buf.str(), err);
}

bool looksLikeOriginalSav(const std::string& text) {
    try {
        const IniDoc root = parseIni(reinterpret_cast<const uint8_t*>(text.data()), text.size(), "sniff");
        const bool hasSavegameKey = !root.optValue("savegame", "").empty();
        return hasSavegameKey && !hasSection(root, "save");
    } catch (...) {
        return false;  // not even valid INI -- neither an original save nor ours
    }
}

}  // namespace cwg2
