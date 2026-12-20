#include "shell/save_file.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
#include <functional>
#include <sstream>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

#include "assets/ini.h"
#include "assets/parse_util.h"
#include "battle/battle_names.h"
#include "rules/rout_flight.h"

namespace cwg2 {
namespace {

std::string trim(const std::string& s) {
    size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

std::string boolStr(bool b) { return b ? "1" : "0"; }

// A name in double quotes: the INI reader trims values, and .ORG names can end in a space (60,213
// corpus rows, e.g. VICKS3 "11th LA Reg ").
std::string quotedStr(const std::string& s) { return "\"" + s + "\""; }
std::string readQuotedStr(const IniDoc& sec, const std::string& key) {
    const std::string v = sec.optValue(key, "");
    return v.size() >= 2 && v.front() == '"' && v.back() == '"' ? v.substr(1, v.size() - 2) : v;
}

// A multi-line text as one INI value (the reader is line-based and trims): quoted, with backslash, line
// breaks and tabs escaped. readEscapedStr inverts it; an unknown escape keeps its character.
std::string escapedStr(const std::string& s) {
    std::string out = "\"";
    for (char ch : s) {
        switch (ch) {
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default: out += ch; break;
        }
    }
    return out + "\"";
}
std::string readEscapedStr(const IniDoc& sec, const std::string& key) {
    const std::string v = readQuotedStr(sec, key);
    std::string out;
    out.reserve(v.size());
    for (size_t i = 0; i < v.size(); ++i) {
        if (v[i] != '\\' || i + 1 == v.size()) {
            out += v[i];
            continue;
        }
        const char e = v[++i];
        out += e == 'n' ? '\n' : e == 'r' ? '\r' : e == 't' ? '\t' : e;
    }
    return out;
}

// Versions 1 and 2 load too: version 1's removed keys are ignored as unknown keys, and
// restoreBattle completes what either lacks.
bool supportedSaveVersion(int version) {
    return version >= kFirstSaveFormatVersion && version <= kSaveFormatVersion;
}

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

// A hex-keyed map as `hex:value,...`, ascending by hex.
template <class V, class F>
std::string joinSortedByHex(const std::unordered_map<int, V>& byHex, F formatValue) {
    std::vector<std::pair<int, V>> sorted(byHex.begin(), byHex.end());
    std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::string out;
    for (size_t i = 0; i < sorted.size(); ++i) {
        if (i) out += ',';
        out += std::to_string(sorted[i].first) + ":" + formatValue(sorted[i].second);
    }
    return out;
}

// Every field between `sep`s, empty ones included (a malformed entry then fails parseInt).
std::vector<std::string> splitOn(const std::string& s, char sep) {
    std::vector<std::string> out;
    size_t start = 0;
    for (size_t at = s.find(sep); at != std::string::npos; at = s.find(sep, start)) {
        out.push_back(s.substr(start, at - start));
        start = at + 1;
    }
    out.push_back(s.substr(start));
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

// ASCII lower-case, the fold equalsIgnoreCase (parse_util.h) compares under.
std::string toLowerAscii(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// The numbered-section shape every repeated record uses: "[<prefix> <i>]".
template <typename T, typename WriteFn>
void writeNumberedSections(std::ostringstream& out, const std::string& prefix, const std::vector<T>& items,
                           WriteFn write) {
    for (size_t i = 0; i < items.size(); ++i) write(out, prefix + " " + std::to_string(i), items[i]);
}

template <typename T, typename ParseFn>
std::vector<T> parseNumberedSections(const IniDoc& root, const std::string& prefix, int count, ParseFn parse) {
    std::vector<T> out;
    out.reserve(static_cast<size_t>(std::max(count, 0)));
    // One pass over the file's sections, then a lookup per record. IniDoc::section scans every
    // section per call, which made a late-campaign load quadratic: a 3.8 MB save (3,067 army orgs,
    // 6,281 leaders) took over 5 s to parse. Same answer as section(): the first section of a name,
    // matched without case; a missing one throws there.
    std::unordered_map<std::string, const IniDoc*> byName;
    const std::string lead = toLowerAscii(prefix) + " ";
    for (const IniDoc& c : root.children) {
        std::string name = toLowerAscii(c.sectionName);
        if (name.compare(0, lead.size(), lead) == 0) byName.emplace(std::move(name), &c);  // emplace keeps the first
    }
    for (int i = 0; i < count; ++i) {
        const std::string name = prefix + " " + std::to_string(i);
        const auto it = byName.find(toLowerAscii(name));
        out.push_back(parse(it != byName.end() ? *it->second : root.section(name)));
    }
    return out;
}

template <size_t N>
std::string csvJoinInts(const std::array<int, N>& a) {
    return csvJoinInts(std::vector<int>(a.begin(), a.end()));
}

template <size_t N>
std::array<int, N> readIntArray(const IniDoc& sec, const char* key, std::array<int, N> fallback) {
    const std::vector<int> v = csvSplitInts(sec.optValue(key, ""));
    if (v.empty()) return fallback;
    if (v.size() != N) throw std::runtime_error(std::string(key) + ": expected " + std::to_string(N) + " values");
    std::array<int, N> out{};
    std::copy(v.begin(), v.end(), out.begin());
    return out;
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
        << "fired=" << boolStr(u.fired) << "\n"
        << "spotted=" << boolStr(u.spotted) << "\n"
        << "movedthishalf=" << boolStr(u.movedThisHalf) << "\n"
        << "weaponidx=" << u.weaponIdx << "\n"
        << "leaderidx=" << u.leaderIdx << "\n"
        << "unittypeidx=" << u.unitTypeIdx << "\n"
        << "orgidx=" << u.orgIdx << "\n"
        << "attachedorgidx=" << u.attachedOrgIdx << "\n"
        << "arrivalturn=" << u.arrivalTurn << "\n"
        << "attackedfromdir=" << maskToStr(u.attackedFromDir) << "\n"
        << "defensesthisturn=" << u.defensesThisTurn << "\n"
        << "outcomecode=" << u.outcomeCode << "\n"
        << "historystat=" << u.historyStat << "\n"
        // Stage 41, under version 7 (save_file.h): +0xd4, which the original's .SAF writes as .udt f26
        // (407eb8), and the port-only men at removal and at the battle's start.
        << "combatcounter=" << u.combatCounter << "\n"
        << "menatremoval=" << u.menAtRemoval << "\n"
        << "menatstart=" << u.menAtStart << "\n"
        // Stage 44, under version 7: the rout flight's +0xe4 and +0xe8, which the original's .SAF writes
        // as .udt f30 and f34 (00407be0 407ed8, 407ef8).
        << "fleemode=" << u.fleeMode << "\n"
        << "fleetarget=" << u.fleeTargetHexId << "\n";
    if (u.nameEdit) out << "nameedit=" << quotedStr(*u.nameEdit) << "\n";
}

BattleUnit parseUnit(const IniDoc& sec) {
    BattleUnit u;
    if (!sec.values("nameedit").empty()) u.nameEdit = readQuotedStr(sec, "nameedit");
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
    u.fired = readBool(sec, "fired", u.fired);
    u.spotted = readBool(sec, "spotted", true);
    u.movedThisHalf = readBool(sec, "movedthishalf", u.movedThisHalf);
    u.weaponIdx = readInt(sec, "weaponidx", u.weaponIdx);
    u.leaderIdx = readInt(sec, "leaderidx", u.leaderIdx);
    u.unitTypeIdx = readInt(sec, "unittypeidx", u.unitTypeIdx);
    u.orgIdx = readInt(sec, "orgidx", u.orgIdx);
    u.attachedOrgIdx = readInt(sec, "attachedorgidx", u.attachedOrgIdx);
    u.arrivalTurn = readInt(sec, "arrivalturn", u.arrivalTurn);
    u.attackedFromDir = maskFromStr(sec.optValue("attackedfromdir", ""));
    u.defensesThisTurn = readInt(sec, "defensesthisturn", u.defensesThisTurn);
    u.outcomeCode = readInt(sec, "outcomecode", u.outcomeCode);
    u.historyStat = readInt(sec, "historystat", u.historyStat);
    // A file written before Stage 41 has none of the three: no combat yet counted, no removal
    // recorded, and the saved men as the start.
    u.combatCounter = readInt(sec, "combatcounter", u.combatCounter);
    u.menAtRemoval = readInt(sec, "menatremoval", u.menAtRemoval);
    u.menAtStart = readInt(sec, "menatstart", u.men);
    // A file written before Stage 44 has neither: no flight begun (0) and no target (99999). A pre-Stage-44
    // file's fleeing= key is ignored as unknown.
    u.fleeMode = readInt(sec, "fleemode", u.fleeMode);
    u.fleeTargetHexId = readInt(sec, "fleetarget", u.fleeTargetHexId);
    return u;
}

void writeLeader(std::ostringstream& out, const std::string& header, const LeaderState& l) {
    out << "\n[" << header << "]\n"
        << "id=" << l.id << "\n"
        << "health=" << l.health << "\n"
        << "side=" << l.side << "\n"
        << "u6=" << l.u6 << "\n"
        << "u7=" << l.u7 << "\n"
        << "u8=" << l.u8 << "\n"
        << "branchid=" << l.branchId << "\n"
        << "rankid=" << l.rankId << "\n"
        << "rankidx=" << l.rankIdx << "\n"
        << "outofaction=" << boolStr(l.outOfAction) << "\n"
        // Version 7 (pins-writeback §6); restoreBattle defaults them for an older file.
        << "minted=" << boolStr(l.minted) << "\n"
        << "woundedthisbattle=" << boolStr(l.woundedThisBattle) << "\n"
        << "homeorgid=" << l.homeOrgId << "\n"
        << "name=" << quotedStr(l.name) << "\n"
        << "renamed=" << boolStr(l.renamed) << "\n"
        << "portrait=" << l.portraitGfxId << "\n";
}

LeaderState parseLeader(const IniDoc& sec) {
    LeaderState l;
    l.id = readInt(sec, "id", l.id);
    l.health = readInt(sec, "health", l.health);
    l.side = readInt(sec, "side", l.side);
    l.u6 = readInt(sec, "u6", l.u6);
    l.u7 = readInt(sec, "u7", l.u7);
    l.u8 = readInt(sec, "u8", l.u8);
    l.branchId = readInt(sec, "branchid", l.branchId);
    l.rankId = readInt(sec, "rankid", l.rankId);
    l.rankIdx = readInt(sec, "rankidx", l.rankIdx);
    l.outOfAction = readBool(sec, "outofaction", l.outOfAction);
    l.minted = readBool(sec, "minted", l.minted);
    l.woundedThisBattle = readBool(sec, "woundedthisbattle", l.woundedThisBattle);
    l.homeOrgId = readInt(sec, "homeorgid", l.homeOrgId);
    l.name = readQuotedStr(sec, "name");
    l.renamed = readBool(sec, "renamed", false);
    l.portraitGfxId = readInt(sec, "portrait", l.portraitGfxId);
    return l;
}

void writeOrg(std::ostringstream& out, const std::string& header, const OrgState& o) {
    out << "\n[" << header << "]\n"
        << "id=" << o.id << "\n"
        << "side=" << o.side << "\n"
        << "level=" << o.level << "\n"
        << "ancestorids=" << csvJoinInts(o.ancestorIds) << "\n"
        << "branchid=" << o.branchId << "\n"
        << "hasunit=" << boolStr(o.hasUnit) << "\n"
        << "u18leaderidx=" << o.u18LeaderIdx << "\n"
        << "bandmaxrankidx=" << csvJoinInts(o.bandMaxRankIdx) << "\n"
        << "bandminrankidx=" << csvJoinInts(o.bandMinRankIdx) << "\n"
        << "mintrankid=" << o.mintRankId << "\n"
        << "commanderidx=" << o.commanderIdx << "\n"
        << "poolidx=" << csvJoinInts(o.poolIdx) << "\n"
        << "name=" << quotedStr(o.name) << "\n";  // version 7: see writeLeader
}

OrgState parseOrg(const IniDoc& sec) {
    OrgState o;
    o.id = readInt(sec, "id", o.id);
    o.side = readInt(sec, "side", o.side);
    o.level = readInt(sec, "level", o.level);
    o.ancestorIds = readIntArray(sec, "ancestorids", o.ancestorIds);
    o.branchId = readInt(sec, "branchid", o.branchId);
    o.hasUnit = readBool(sec, "hasunit", o.hasUnit);
    o.u18LeaderIdx = readInt(sec, "u18leaderidx", o.u18LeaderIdx);
    o.bandMaxRankIdx = readIntArray(sec, "bandmaxrankidx", o.bandMaxRankIdx);
    o.bandMinRankIdx = readIntArray(sec, "bandminrankidx", o.bandMinRankIdx);
    o.mintRankId = readInt(sec, "mintrankid", o.mintRankId);
    o.commanderIdx = readInt(sec, "commanderidx", o.commanderIdx);
    o.poolIdx = readIntArray(sec, "poolidx", o.poolIdx);
    o.name = readQuotedStr(sec, "name");
    return o;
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
    writeNumberedSections(out, prefix + " order", plan.orders, writeAiOrder);
    writeNumberedSections(out, prefix + " group", plan.groups, writeAiGroup);
}

AiPlan parseAiPlan(const IniDoc& root, const IniDoc& sec, const std::string& prefix) {
    AiPlan plan;
    plan.globalStrategy = readInt(sec, "globalstrategy", plan.globalStrategy);
    const int orderCount = readCount(root, sec, "orders");
    const int groupCount = readCount(root, sec, "groups");
    plan.orders = parseNumberedSections<AiOrder>(root, prefix + " order", orderCount, parseAiOrder);
    plan.groups = parseNumberedSections<AiGroup>(root, prefix + " group", groupCount, parseAiGroup);
    return plan;
}

void writeCampaignBattle(std::ostringstream& out, const std::string& name, const CampaignBattleRecord& r) {
    out << "\n[" << name << "]\n"
        << "name=" << r.fullName << "\n"
        << "column=" << r.column << "\n";
}

CampaignBattleRecord parseCampaignBattle(const IniDoc& sec) {
    return CampaignBattleRecord{sec.value("name"), readInt(sec, "column", 0)};
}

// The army's records (version 7): every typed field. `raw`, the file row, is not saved: nothing reads
// an org's or a leader's (the typed fields replaced it, Stage 40 lane A), so a restored record has none.
void writeArmyOrg(std::ostringstream& out, const std::string& header, const OrgRecord& o) {
    out << "\n[" << header << "]\n"
        << "id=" << o.id << "\n"
        << "name=" << quotedStr(o.name) << "\n"
        << "unittypeid=" << o.unitTypeId << "\n"
        << "weaponid=" << o.weaponId << "\n"
        << "leaderid=" << o.leaderId << "\n"
        << "side=" << o.side << "\n"
        << "ancestorids=" << o.corpsOrgId << "," << o.divisionOrgId << "," << o.brigadeOrgId << "\n"
        << "u18=" << o.u18 << "\n"
        << "level=" << o.orgLevel << "\n"
        << "pool=" << csvJoinInts(o.leaderPool) << "\n"
        << "f6_11=" << o.f6 << "," << o.f7 << "," << o.f8 << "," << o.f9 << "," << o.f10 << "," << o.f11 << "\n"
        << "men=" << o.men << "\n"
        << "f14=" << o.f14 << "\n"
        << "f21_24=" << o.f21 << "," << o.f22 << "," << o.f23 << "," << o.f24 << "\n";
}

OrgRecord parseArmyOrg(const IniDoc& sec) {
    OrgRecord o;
    o.id = readInt(sec, "id", o.id);
    o.name = readQuotedStr(sec, "name");
    o.unitTypeId = readInt(sec, "unittypeid", o.unitTypeId);
    o.weaponId = readInt(sec, "weaponid", o.weaponId);
    o.leaderId = readInt(sec, "leaderid", o.leaderId);
    o.side = readInt(sec, "side", o.side);
    const auto ancestors = readIntArray(sec, "ancestorids", std::array<int, 3>{o.corpsOrgId, o.divisionOrgId,
                                                                               o.brigadeOrgId});
    o.corpsOrgId = ancestors[0];
    o.divisionOrgId = ancestors[1];
    o.brigadeOrgId = ancestors[2];
    o.u18 = readInt(sec, "u18", o.u18);
    o.orgLevel = readInt(sec, "level", o.orgLevel);
    o.leaderPool = readIntArray(sec, "pool", o.leaderPool);
    const auto f6to11 = readIntArray(sec, "f6_11", std::array<int, 6>{o.f6, o.f7, o.f8, o.f9, o.f10, o.f11});
    o.f6 = f6to11[0];
    o.f7 = f6to11[1];
    o.f8 = f6to11[2];
    o.f9 = f6to11[3];
    o.f10 = f6to11[4];
    o.f11 = f6to11[5];
    o.men = readInt(sec, "men", o.men);
    o.f14 = readInt(sec, "f14", o.f14);
    const auto f21to24 = readIntArray(sec, "f21_24", std::array<int, 4>{o.f21, o.f22, o.f23, o.f24});
    o.f21 = f21to24[0];
    o.f22 = f21to24[1];
    o.f23 = f21to24[2];
    o.f24 = f21to24[3];
    return o;
}

void writeArmyLeader(std::ostringstream& out, const std::string& header, const LeaderRecord& l) {
    out << "\n[" << header << "]\n"
        << "id=" << l.id << "\n"
        << "name=" << quotedStr(l.name) << "\n"
        << "unitname=" << quotedStr(l.unitName) << "\n"
        << "branchid=" << l.branchId << "\n"
        << "rankid=" << l.rankId << "\n"
        << "side=" << l.side << "\n"
        << "commandid=" << l.commandId << "\n"
        << "portrait=" << l.portraitGfxId << "\n"
        << "u6=" << l.u6 << "\n"
        << "u7=" << l.u7 << "\n"
        << "u8=" << l.u8 << "\n"
        << "f9=" << l.f9 << "\n"
        << "health=" << l.health << "\n"
        << "f13=" << l.f13 << "\n"
        << "outofaction=" << boolStr(l.outOfAction) << "\n"
        << "woundedthisbattle=" << boolStr(l.woundedThisBattle) << "\n"
        << "minted=" << boolStr(l.minted) << "\n";
}

LeaderRecord parseArmyLeader(const IniDoc& sec) {
    LeaderRecord l;
    l.id = readInt(sec, "id", l.id);
    l.name = readQuotedStr(sec, "name");
    l.unitName = readQuotedStr(sec, "unitname");
    l.branchId = readInt(sec, "branchid", l.branchId);
    l.rankId = readInt(sec, "rankid", l.rankId);
    l.side = readInt(sec, "side", l.side);
    l.commandId = readInt(sec, "commandid", l.commandId);
    l.portraitGfxId = readInt(sec, "portrait", l.portraitGfxId);
    l.u6 = readInt(sec, "u6", l.u6);
    l.u7 = readInt(sec, "u7", l.u7);
    l.u8 = readInt(sec, "u8", l.u8);
    l.f9 = readInt(sec, "f9", l.f9);
    l.health = readInt(sec, "health", l.health);
    l.f13 = readInt(sec, "f13", l.f13);
    l.outOfAction = readBool(sec, "outofaction", l.outOfAction);
    l.woundedThisBattle = readBool(sec, "woundedthisbattle", l.woundedThisBattle);
    l.minted = readBool(sec, "minted", l.minted);
    return l;
}

void writeCampaign(std::ostringstream& out, const CampaignSave& c) {
    out << "\n[campaign]\n"
        << "cmp=" << c.cmpFile << "\n"
        << "side=" << c.side << "\n"
        << "battlenum=" << c.battleNum << "\n"
        << "current=" << c.currentStem << "\n"
        << "battles=" << c.history.size() << "\n"
        << "killed=" << c.killed[0] << "," << c.killed[1] << "\n"
        << "wounded=" << c.wounded[0] << "," << c.wounded[1] << "\n"
        << "vp=" << c.vp[0] << "," << c.vp[1] << "\n"
        << "atbattleend=" << boolStr(c.atBattleEnd) << "\n"
        << "armyorgs=" << c.army.orgs.size() << "\n"
        << "armyleaders=" << c.army.leaders.size() << "\n"
        << "reporttext0=" << escapedStr(c.reportText[0]) << "\n"
        << "reporttext1=" << escapedStr(c.reportText[1]) << "\n";
    writeNumberedSections(out, "campaignbattle", c.history, writeCampaignBattle);
    writeNumberedSections(out, "armyorg", c.army.orgs, writeArmyOrg);
    writeNumberedSections(out, "armyleader", c.army.leaders, writeArmyLeader);
}

CampaignSave parseCampaign(const IniDoc& root) {
    const IniDoc& sec = root.section("campaign");
    CampaignSave c;
    c.cmpFile = sec.value("cmp");
    c.side = readInt(sec, "side", -1);
    c.battleNum = readInt(sec, "battlenum", -1);
    c.currentStem = sec.value("current");
    c.history = parseNumberedSections<CampaignBattleRecord>(root, "campaignbattle", readCount(root, sec, "battles"),
                                                            parseCampaignBattle);
    readPairInto(sec, "killed", c.killed);
    readPairInto(sec, "wounded", c.wounded);
    readPairInto(sec, "vp", c.vp);
    c.atBattleEnd = readBool(sec, "atbattleend", false);
    // Stage 51 (#193), under version 7 with no bump: absent in an older file, read as empty.
    c.reportText[0] = readEscapedStr(sec, "reporttext0");
    c.reportText[1] = readEscapedStr(sec, "reporttext1");
    c.army.orgs = parseNumberedSections<OrgRecord>(root, "armyorg", readCount(root, sec, "armyorgs"), parseArmyOrg);
    c.army.leaders =
        parseNumberedSections<LeaderRecord>(root, "armyleader", readCount(root, sec, "armyleaders"), parseArmyLeader);
    return c;
}

// A name the save puts into a path or an INI line: non-empty, no separator, drive colon or line break,
// and not "." or "..".
bool isPlainName(const std::string& s) {
    return !s.empty() && s.find_first_of("/\\:\r\n") == std::string::npos && s != "." && s != "..";
}

}  // namespace

void validateSaveState(const SaveGame& save) {
    auto require = [](bool valid, const char* message) {
        if (!valid) throw std::runtime_error(message);
    };
    auto side = [](int value) { return value == 0 || value == 1; };
    const auto& state = save.state;
    require(supportedSaveVersion(save.version), "unsupported save version");
    const auto validEdit = [&](const std::string& name, size_t limit) {
        return save.version >= 9 && name.size() <= limit &&
               std::none_of(name.begin(), name.end(), [](unsigned char c) { return c < 32 || c == 127; });
    };
    // Transient (resolveAttack clears it before returning); never written or parsed.
    require(state.removalsPendingThisAttack.empty(), "save holds an attack in progress");
    require(isPlainName(save.scenarioStem), "invalid scenario name");
    require(isPlainName(save.displayName), "invalid save name");
    require(side(state.currentSide) && side(state.firstPlayer) && side(save.playerSide),
            "invalid battle side");
    require(state.turn >= 1, "invalid turn");
    require(!save.selectedUnit || (*save.selectedUnit >= 0 && size_t(*save.selectedUnit) < state.units.size()),
            "selected unit is out of range");
    for (const auto& unit : state.rosterRecords()) {
        require(side(unit.side), "invalid unit side");
        if (unit.nameEdit) require(validEdit(*unit.nameEdit, kUnitNameLimit), "invalid unit name edit");
        require(unit.men >= 0 && unit.origMen >= 0 && unit.supply >= 0 && unit.mp >= 0,
                "negative unit strength, supply or movement points");
        require(unit.formation == 0 || unit.formation == 1, "invalid unit formation");
        require(unit.arrivalTurn >= 0, "invalid arrival turn");
        require((unit.hexId >= 0 && unit.hexId < 10000) || unit.hexId == 99999, "invalid unit hex");
        require(unit.orgIdx == -1 || (unit.orgIdx >= 0 && size_t(unit.orgIdx) < state.orgs.size()),
                "unit references an absent org");
        require(unit.attachedOrgIdx == -1 ||
                    (unit.attachedOrgIdx >= 0 && size_t(unit.attachedOrgIdx) < state.orgs.size()),
                "unit is attached to an absent org");
        require(unit.defensesThisTurn >= 0, "negative defenses this turn");
        require(unit.combatCounter >= 0 && unit.menAtRemoval >= -1 && unit.menAtStart >= 0,
                "negative combat counter or recorded men");
        // The domains 00405ff0 clamps .udt f30 and f34 to.
        require(unit.fleeMode >= 0 && unit.fleeMode <= 2 &&
                    ((unit.fleeTargetHexId >= 0 && unit.fleeTargetHexId < 10000) ||
                     unit.fleeTargetHexId == kNoFleeTarget),
                "invalid unit flee state");
    }
    for (const auto& leader : state.leaders) {
        require(side(leader.side), "invalid leader side");
        if (leader.renamed) require(validEdit(leader.name, kLeaderNameLimit), "invalid leader name edit");
    }
    auto leaderRef = [&](int idx) { return idx == -1 || (idx >= 0 && size_t(idx) < state.leaders.size()); };
    for (const auto& org : state.orgs) {
        require(side(org.side) && org.level >= 0 && org.level < kOrgLevels, "invalid org side or level");
        require(leaderRef(org.commanderIdx) && leaderRef(org.u18LeaderIdx) &&
                    std::all_of(org.poolIdx.begin(), org.poolIdx.end(), leaderRef),
                "org references an absent leader");
    }
    for (const auto& [hex, owner] : state.vpOwner)
        require(hex >= 0 && hex < 10000 && side(owner), "invalid victory hex ownership");
    const auto validHexes = [](const std::vector<int>& ids) {
        return std::all_of(ids.begin(), ids.end(), [](int id) { return id >= 0 && id < 10000; }) &&
               std::adjacent_find(ids.begin(), ids.end(), std::greater_equal<>()) == ids.end();
    };
    require(validHexes(state.abatisStrippedHexes), "invalid stripped abatis hexes");
    require(validHexes(state.abatisBuiltHexes) && validHexes(state.ruinedFortHexes), "invalid works hexes");
    require(save.version >= 8 || (state.abatisBuiltHexes.empty() && state.ruinedFortHexes.empty()),
            "works require save version 8");
    require(std::all_of(state.pontoonEdits.begin(), state.pontoonEdits.end(),
                        [](int id) { return id >= 0 && id < 10000; }),
            "invalid pontoon hexes");
    require(save.version >= 10 || state.pontoonEdits.empty(), "pontoons require save version 10");
    for (int id : state.abatisBuiltHexes)
        require(!std::binary_search(state.abatisStrippedHexes.begin(), state.abatisStrippedHexes.end(), id),
                "conflicting abatis edits");
    require(state.hasValidUnitIndex(), "invalid occupancy index");
    if (const auto& c = save.campaign) {
        require(isPlainName(c->cmpFile) && isPlainName(c->currentStem), "invalid campaign file or battle name");
        require(side(c->side) && c->battleNum >= 0, "invalid campaign side or battle number");
        require(std::all_of(c->history.begin(), c->history.end(),
                            [](const CampaignBattleRecord& r) {
                                return !r.fullName.empty() && r.column >= 1 && r.column <= 5;
                            }),
                "invalid campaign battle record");
    }
}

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
        << "orgs=" << save.state.orgs.size() << "\n"
        << "currentturn=" << save.state.turn << "\n"                    // [format doc sav.md:23]
        << "currentplayer=" << save.state.currentSide << "\n"           // [format doc sav.md:23]
        << "first_player=" << save.state.firstPlayer << "\n"            // [format doc sav.md:23]
        << "humanside=" << save.playerSide << "\n"                      // [format doc sav.md:23]
        << "night=" << boolStr(save.night) << "\n"
        << "selectedunit=" << save.selectedUnit.value_or(-1) << "\n"
        << "fogofwar=" << boolStr(save.state.fogOfWar) << "\n"
        << "lineofsight=" << boolStr(save.state.lineOfSight) << "\n"
        << "aicontrolled=" << boolStr(save.state.aiControlled[0]) << "," << boolStr(save.state.aiControlled[1]) << "\n"
        << "men_killed=" << loss.killed[0] << "," << loss.killed[1] << "\n"                    // [format doc sav.md:23]
        << "men_wounded=" << loss.wounded[0] << "," << loss.wounded[1] << "\n"                 // [format doc sav.md:23]
        << "ldrs_killed=" << loss.leadersKilled[0] << "," << loss.leadersKilled[1] << "\n"     // [format doc sav.md:23]
        << "ldrs_wounded=" << loss.leadersWounded[0] << "," << loss.leadersWounded[1] << "\n"  // [format doc sav.md:23]
        << "men_deserted=" << loss.deserted[0] << "," << loss.deserted[1] << "\n"              // [format doc sav.md:23]
        << "men_surrendered=" << loss.surrendered[0] << "," << loss.surrendered[1] << "\n"       // [format doc sav.md:23]
        << "supply_captured=" << loss.supplyCaptured[0] << "," << loss.supplyCaptured[1] << "\n"        // [format doc sav.md:23]
        << "weapons_captured=" << loss.weaponCostCaptured[0] << "," << loss.weaponCostCaptured[1] << "\n"  // [format doc sav.md:23]
        << "leaderslost=" << loss.leadersLost[0] << "," << loss.leadersLost[1] << "\n";

    writeNumberedSections(out, "unit", save.state.units, writeUnit);
    writeNumberedSections(out, "reinforcement", save.state.pendingReinforcements, writeUnit);
    writeNumberedSections(out, "leader", save.state.leaders, writeLeader);
    writeNumberedSections(out, "org", save.state.orgs, writeOrg);

    const auto hexOrders = save.state.multiOccupantHexOrders();
    if (!hexOrders.empty()) {
        out << "\n[stacks]\n";
        for (const auto& [hexId, order] : hexOrders)
            out << "hex" << hexId << "=" << csvJoinInts(order) << "\n";
    }

    if (!save.state.abatisStrippedHexes.empty() || !save.state.abatisBuiltHexes.empty() ||
        !save.state.ruinedFortHexes.empty() || !save.state.pontoonEdits.empty()) {
        out << "\n[map]\n";
        const auto writeHexes = [&](const char* key, const std::vector<int>& ids) {
            if (!ids.empty()) out << key << "=" << csvJoinInts(ids) << "\n";
        };
        writeHexes("abatisstripped", save.state.abatisStrippedHexes);
        writeHexes("abatisbuilt", save.state.abatisBuiltHexes);
        writeHexes("ruinedforts", save.state.ruinedFortHexes);
        writeHexes("pontoonedits", save.state.pontoonEdits);
    }

    {
        // Every entry, sorted, including those equal to the map: the round trip is exact.
        const auto intText = [](int v) { return std::to_string(v); };
        const std::string vpOwnerCsv = joinSortedByHex(save.state.vpOwner, intText);
        const std::string hexVpCsv = joinSortedByHex(save.state.vpPairs, [](const std::array<int, 2>& p) {
            return std::to_string(p[0]) + ":" + std::to_string(p[1]);
        });
        const std::string countsCsv = joinSortedByHex(save.state.meleeVpCounts, intText);
        out << "\n[vp]\n"
            << "vpowner=" << vpOwnerCsv << "\n";
        if (save.origVpSaved)
            out << "orig_VP=" << save.state.origVp[0] << "," << save.state.origVp[1] << "\n";
        out << "victory_pts=" << save.state.vpAccrued[0] << "," << save.state.vpAccrued[1] << "\n"  // [format doc sav.md:23]
            << "vphexvalue=" << save.state.vpHexValue[0] << "," << save.state.vpHexValue[1] << "\n"
            << "pts_from_VPs=" << save.state.vpFromHexes[0] << "," << save.state.vpFromHexes[1] << "\n"  // [format doc sav.md:23]
            << "hexvp=" << hexVpCsv << "\n"
            << "meleevpcount=" << countsCsv << "\n"
            << "supplypool=" << save.state.supplyPool[0] << "," << save.state.supplyPool[1] << "\n"
            // Per-side morale pool (battle_state.h's own moralePool citation,
            // Stage 10 Task 7/8): the SAME `.SAF` `morale=` key the original
            // round-trips (save_WriteSafState/save_ReadSafState, Task 7's own
            // pin) -- given its own key name here to avoid colliding with
            // Scenario::morale's own on-disk key, which this struct doesn't
            // otherwise touch.
            << "moralepool=" << save.state.moralePool[0] << "," << save.state.moralePool[1] << "\n";
    }

    out << "\n[rng]\n"
        << "rngstate=" << save.rngState << "\n"
        << "airngstate=" << save.aiRngState << "\n";

    if (save.aiPlans[0]) writeAiPlan(out, "ai0", *save.aiPlans[0]);
    if (save.aiPlans[1]) writeAiPlan(out, "ai1", *save.aiPlans[1]);
    if (save.campaign) writeCampaign(out, *save.campaign);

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
        if (!supportedSaveVersion(save.version))
            return fail("unsupported save version " + std::to_string(save.version));
        save.scenarioStem = saveSec.value("scenario");
        save.displayName = saveSec.value("name");

        const IniDoc& sessionSec = root.section("session");
        const int unitCount = readCount(root, sessionSec, "units");
        const int reinforcementCount = readCount(root, sessionSec, "reinforcements");
        const int leaderCount = readCount(root, sessionSec, "leaders");
        const int orgCount = readCount(root, sessionSec, "orgs");

        save.state.fogOfWar = readBool(sessionSec, "fogofwar", false);
        save.state.lineOfSight = readBool(sessionSec, "lineofsight", false);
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
            save.state.aiControlled[0] = ac.size() > 0 && ac[0] != 0;
            save.state.aiControlled[1] = ac.size() > 1 && ac[1] != 0;
            if (save.state.aiControlled[0] && save.state.aiControlled[1]) save.state.spectatorSide = save.playerSide;
        }

        LossTotals& loss = save.state.losses;
        readPairInto(sessionSec, "men_killed", loss.killed);
        readPairInto(sessionSec, "men_wounded", loss.wounded);
        readPairInto(sessionSec, "ldrs_killed", loss.leadersKilled);
        readPairInto(sessionSec, "ldrs_wounded", loss.leadersWounded);
        readPairInto(sessionSec, "men_deserted", loss.deserted);
        readPairInto(sessionSec, "men_surrendered", loss.surrendered);
        readPairInto(sessionSec, "supply_captured", loss.supplyCaptured);
        readPairInto(sessionSec, "weapons_captured", loss.weaponCostCaptured);
        readPairInto(sessionSec, "leaderslost", loss.leadersLost);

        save.state.units = parseNumberedSections<BattleUnit>(root, "unit", unitCount, parseUnit);
        save.state.pendingReinforcements =
            parseNumberedSections<BattleUnit>(root, "reinforcement", reinforcementCount, parseUnit);
        save.state.leaders = parseNumberedSections<LeaderState>(root, "leader", leaderCount, parseLeader);
        // The seam wrote the Stage 40 keys on every leader at version 6; a file older still has none.
        save.leaderFieldsSaved = save.version >= kFirstArmySaveVersion ||
                                 (leaderCount > 0 && !root.section("leader 0").optValue("homeorgid", "").empty());
        save.state.orgs = parseNumberedSections<OrgState>(root, "org", orgCount, parseOrg);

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

        if (hasSection(root, "map")) {
            const IniDoc& terrain = root.section("map");
            save.state.abatisStrippedHexes = csvSplitInts(terrain.optValue("abatisstripped", ""));
            save.state.abatisBuiltHexes = csvSplitInts(terrain.optValue("abatisbuilt", ""));
            save.state.ruinedFortHexes = csvSplitInts(terrain.optValue("ruinedforts", ""));
            save.state.pontoonEdits = csvSplitInts(terrain.optValue("pontoonedits", ""));
        }

        save.origVpSaved = false;
        if (hasSection(root, "vp")) {
            const IniDoc& vpSec = root.section("vp");
            for (const std::string& tok : csvSplitStrings(vpSec.optValue("vpowner", ""))) {
                const size_t colon = tok.find(':');
                if (colon == std::string::npos) return fail("invalid victory hex entry");
                const int hex = parseInt(tok.substr(0, colon), "vp hex");
                const int side = parseInt(tok.substr(colon + 1), "vp side");
                save.state.vpOwner[hex] = side;
            }
            save.origVpSaved = !vpSec.optValue("orig_VP", "").empty();
            readPairInto(vpSec, "orig_VP", save.state.origVp);
            readPairInto(vpSec, "victory_pts", save.state.vpAccrued);
            readPairInto(vpSec, "vphexvalue", save.state.vpHexValue);
            readPairInto(vpSec, "pts_from_VPs", save.state.vpFromHexes);
            // hexvp= hex:a:b and meleevpcount= hex:n (version 5); absent in older files.
            for (const std::string& tok : csvSplitStrings(vpSec.optValue("hexvp", ""))) {
                const std::vector<std::string> parts = splitOn(tok, ':');
                if (parts.size() != 3) return fail("invalid hex VP entry");
                const int hex = parseInt(parts[0], "hex VP hex");
                if (!save.state.vpPairs.emplace(hex, std::array<int, 2>{parseInt(parts[1], "hex VP value"),
                                                                       parseInt(parts[2], "hex VP value")})
                         .second)
                    return fail("duplicate hex VP entry");
            }
            for (const std::string& tok : csvSplitStrings(vpSec.optValue("meleevpcount", ""))) {
                const std::vector<std::string> parts = splitOn(tok, ':');
                if (parts.size() != 2) return fail("invalid melee VP count entry");
                if (!save.state.meleeVpCounts
                         .emplace(parseInt(parts[0], "melee VP hex"), parseInt(parts[1], "melee VP count"))
                         .second)
                    return fail("duplicate melee VP count entry");
            }
            readPairInto(vpSec, "supplypool", save.state.supplyPool);
            readPairInto(vpSec, "moralepool", save.state.moralePool);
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

        // Version 6. An older file is standalone even if it carries the section. A version-6 campaign
        // save holds no army (Stage 40), and a battle 2+ cannot be rebuilt without it: refused.
        if (save.version >= 6 && hasSection(root, "campaign")) {
            if (save.version < kFirstArmySaveVersion)
                return fail("this campaign save predates the army carried between battles (version " +
                            std::to_string(save.version) + ") and cannot be continued");
            save.campaign = parseCampaign(root);
        }

        validateSaveState(save);
        return save;
    } catch (const std::exception& e) {
        return fail(e.what());
    }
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
