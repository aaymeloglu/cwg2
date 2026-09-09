#include "shell/save_file.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

#include "assets/ini.h"
#include "assets/parse_util.h"

namespace cwg2 {
namespace {

// ---- Small text helpers --------------------------------------------------
// [format doc: docs/formats/sav.md:23 -- the .SAF session-key vocabulary
// `[session]` below reuses names from, per spec Decision 2]

std::string trim(const std::string& s) {
    size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

std::string boolStr(bool b) { return b ? "1" : "0"; }

// Missing key -> `fallback` (the field's own struct default, passed by the
// caller). Present-but-unparseable key -> `parseIntLenient`'s atoi
// semantics (leading digits parsed, no leading digits -> 0) -- a garbage
// value degrades to 0, NOT back to `fallback`; this matches
// `assets/parse_util.h`'s documented tolerance and keeps this file from
// growing its own second "clamp to default on any junk" policy alongside
// the one `parseIntLenient` already implements.
int readIntLenient(const IniDoc& sec, const std::string& key, int fallback) {
    const std::string s = sec.optValue(key, "");
    if (s.empty()) return fallback;
    return parseIntLenient(s);
}

bool readBoolLenient(const IniDoc& sec, const std::string& key, bool fallback) {
    const std::string s = sec.optValue(key, "");
    if (s.empty()) return fallback;
    return parseIntLenient(s) != 0;
}

std::string csvJoinInts(const std::vector<int>& v) {
    std::string out;
    for (size_t i = 0; i < v.size(); ++i) {
        if (i) out += ',';
        out += std::to_string(v[i]);
    }
    return out;
}

// Tolerant: blank/whitespace-only tokens (empty string, trailing comma) are
// skipped rather than parsed into a spurious 0 entry -- an absent key
// (`optValue` fallback `""`) yields an empty vector, matching a fresh
// unit's own default-constructed `leaderPoolIdx`/`phase0`.
// Raw trimmed tokens (blank tokens dropped) -- the shared splitter both
// `csvSplitInts` and the `[vp]` section's "hex:side" pair list build on.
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
    for (const std::string& tok : csvSplitStrings(s)) out.push_back(parseIntLenient(tok));
    return out;
}

// Reads a "[confederate],[union]" comma pair into `dest`; a short/absent
// value leaves the corresponding side at its incoming (struct-default)
// value rather than zeroing it.
void readPairInto(const IniDoc& sec, const char* key, std::array<int, 2>& dest) {
    const std::vector<int> v = csvSplitInts(sec.optValue(key, ""));
    if (v.size() > 0) dest[0] = v[0];
    if (v.size() > 1) dest[1] = v[1];
}

// `BattleUnit::attackedFromDir` as a 6-char '0'/'1' mask, index order ==
// array order (this port's own hex-direction enumeration, battle_state.h's
// own citation -- only "opposite"/"the other five" are behaviorally
// load-bearing, so the mask's own character order just needs to be
// self-consistent between writer and reader here, which it is).
std::string maskToStr(const std::array<bool, 6>& mask) {
    std::string out(6, '0');
    for (size_t i = 0; i < 6; ++i)
        if (mask[i]) out[i] = '1';
    return out;
}

// A mask that isn't exactly 6 characters (missing key -> "", or hand-edited
// junk) degrades to all-false -- the same "fresh battle has no combat
// history yet" default `BattleUnit::attackedFromDir`'s own struct
// initializer documents.
std::array<bool, 6> maskFromStr(const std::string& s) {
    std::array<bool, 6> out{};
    if (s.size() != 6) return out;
    for (size_t i = 0; i < 6; ++i) out[i] = (s[i] == '1');
    return out;
}

// True iff a top-level section named `name` exists (case-insensitive, per
// `IniDoc::sections`'s own matching) -- the non-throwing existence probe
// this file uses for genuinely OPTIONAL sections (`[vp]`, `[rng]`,
// `[ai0]`/`[ai1]`), as opposed to `IniDoc::section()` (throws -- used below
// for sections a declared count promises must exist).
bool hasSection(const IniDoc& root, const std::string& name) {
    return !root.sections(name).empty();
}

// ---- [unit N] / [reinforcement N] ---------------------------------------
// Enumerates EVERY `BattleUnit` field (battle_state.h is authoritative);
// no field found there beyond this list.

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

// Every field defaults per the header's documented rule (missing key ->
// `BattleUnit{}`'s own struct default; present-but-garbage -> 0/false via
// `readIntLenient`/`readBoolLenient`) -- a `[unit N]` section that exists
// but is missing individual keys is a forward-compat read, not malformed.
BattleUnit parseUnit(const IniDoc& sec) {
    BattleUnit u;
    u.rosterIndex = readIntLenient(sec, "rosterindex", u.rosterIndex);
    u.side = readIntLenient(sec, "side", u.side);
    u.stat7 = readIntLenient(sec, "stat7", u.stat7);
    u.stat8 = readIntLenient(sec, "stat8", u.stat8);
    u.stat9 = readIntLenient(sec, "stat9", u.stat9);
    u.stat10 = readIntLenient(sec, "stat10", u.stat10);
    u.stat11 = readIntLenient(sec, "stat11", u.stat11);
    u.hexId = readIntLenient(sec, "hexid", u.hexId);
    u.supply = readIntLenient(sec, "supply", u.supply);
    u.mp = readIntLenient(sec, "mp", u.mp);
    u.formation = readIntLenient(sec, "formation", u.formation);
    u.origMen = readIntLenient(sec, "origmen", u.origMen);
    u.men = readIntLenient(sec, "men", u.men);
    u.dugIn = readBoolLenient(sec, "dugin", u.dugIn);
    u.fleeing = readBoolLenient(sec, "fleeing", u.fleeing);
    u.fired = readBoolLenient(sec, "fired", u.fired);
    u.movedThisHalf = readBoolLenient(sec, "movedthishalf", u.movedThisHalf);
    u.weaponIdx = readIntLenient(sec, "weaponidx", u.weaponIdx);
    u.leaderIdx = readIntLenient(sec, "leaderidx", u.leaderIdx);
    u.unitTypeIdx = readIntLenient(sec, "unittypeidx", u.unitTypeIdx);
    u.arrivalTurn = readIntLenient(sec, "arrivalturn", u.arrivalTurn);
    u.leaderPoolIdx = csvSplitInts(sec.optValue("leaderpoolidx", ""));
    u.attackedFromDir = maskFromStr(sec.optValue("attackedfromdir", ""));
    u.outcomeCode = readIntLenient(sec, "outcomecode", u.outcomeCode);
    u.historyStat = readIntLenient(sec, "historystat", u.historyStat);
    return u;
}

// ---- [leader N] -----------------------------------------------------------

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
    l.health = readIntLenient(sec, "health", l.health);
    l.assigned = readBoolLenient(sec, "assigned", l.assigned);
    l.side = readIntLenient(sec, "side", l.side);
    l.u6 = readIntLenient(sec, "u6", l.u6);
    l.u7 = readIntLenient(sec, "u7", l.u7);
    l.u8 = readIntLenient(sec, "u8", l.u8);
    return l;
}

// ---- [ai<side>] + its "order N"/"group N" children -----------------------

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
    o.unitNum = readIntLenient(sec, "unitnum", o.unitNum);
    o.action = readIntLenient(sec, "action", o.action);
    o.auxTarget = readIntLenient(sec, "auxtarget", o.auxTarget);
    o.targetHex = readIntLenient(sec, "targethex", o.targetHex);
    o.skipFlag = readBoolLenient(sec, "skipflag", o.skipFlag);
    o.groupIndex = readIntLenient(sec, "groupindex", o.groupIndex);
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
    g.active = readBoolLenient(sec, "active", g.active);
    g.objectiveHex = readIntLenient(sec, "objectivehex", g.objectiveHex);
    g.posture = static_cast<AiPosture>(readIntLenient(sec, "posture", static_cast<int>(g.posture)));
    g.order = readIntLenient(sec, "order", g.order);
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

// The `[ai<side> order N]`/`[ai<side> group N]` sections a plan's declared
// `orders`/`groups` counts promise are STRUCTURALLY required (a truncation
// signal, per this file's own required-vs-lenient rule) -- `root.section`
// throws (caught by `parseSaveText`'s outer try) if one is missing.
AiPlan parseAiPlan(const IniDoc& root, const IniDoc& sec, const std::string& prefix) {
    AiPlan plan;
    plan.globalStrategy = readIntLenient(sec, "globalstrategy", plan.globalStrategy);
    const int orderCount = readIntLenient(sec, "orders", 0);
    const int groupCount = readIntLenient(sec, "groups", 0);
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

    // [save] -- the only fully-required section/keys (see header's
    // documented failure contract).
    out << "; CWG2 port save file -- format version " << kSaveFormatVersion
        << ". Human-readable INI; [session] key names align with the\n"
        << "; original's own .SAF vocabulary where a port field corresponds\n"
        << "; [format doc: docs/formats/sav.md:23].\n"
        << "[save]\n"
        << "version=" << save.version << "\n"
        << "scenario=" << save.scenarioStem << "\n"
        << "name=" << save.displayName << "\n";

    // [session] -- .SAF-aligned identity keys + LossTotals (all comma pairs
    // [confederate,union], per LossTotals's own per-side array shape) +
    // port-only bookkeeping. `gametype` is deliberately OMITTED as its own
    // key: the original's g_GameType conflates TWO things (re/notes/ai.md's
    // "Seat encoding" section, ~:424-448) -- (1) which side is human/AI/
    // hotseat (standalone values 0/1/2/3: human plays side 0, human plays
    // side 1, Computer-vs-Computer, two-human hotseat) and (2) a parallel
    // campaign-mode value range (10/0xb/0xc, roughly 9-0x10) this port has
    // no equivalent for (no campaign concept is ported). Part (1) -- the
    // seat-encoding portion -- IS represented, via `aicontrolled`/
    // `humanside` below: `aiControlled` is this port's own static
    // per-battle equivalent of the SAME g_GameType x g_CurrentPhase
    // recomputation g_AiAutoPlay performs every half (battle/battle_model.h
    // :44-47's own citation: "equivalent for the one-AI-seat scope"). Only
    // part (2), the campaign-only value range, has no port field to
    // round-trip -- a fixed marker for it would be dead weight with no
    // reader. Cited here so a future .SAV-export effort doesn't have to
    // re-derive this split.
    const LossTotals& loss = save.state.losses;
    out << "\n[session]\n"
        << "units=" << save.state.units.size() << "\n"
        << "reinforcements=" << save.state.pendingReinforcements.size() << "\n"
        << "leaders=" << save.state.leaders.size() << "\n"
        << "currentturn=" << save.state.turn << "\n"                    // [format doc sav.md:23]
        << "currentplayer=" << save.state.currentSide << "\n"           // [format doc sav.md:23]
        << "first_player=" << save.state.firstPlayer << "\n"            // [format doc sav.md:23]
        // .SAF's `humanside` key, in the ORIGINAL, is written from
        // g_CampaignSideFlag (campaign bookkeeping, save_WriteSafState.c
        // :1121, tentative pin) -- a DIFFERENT global from the one that
        // decides which side a human actually plays interactively
        // (g_LocalPlayerSide, 005f3de4, re/notes/ai.md's "Seat encoding"
        // section, ~:424-448). This port has no campaign concept, so there
        // is only ONE port-side value for "which side does the human play"
        // (`SaveGame::playerSide`, == `BattleModel::playerSide`) -- reusing
        // the `humanside` key NAME for it (rather than also writing a
        // second, always-identical `playerside` key, which could only ever
        // drift from this one, never add information) is a deliberate
        // port-side simplification, not a claim that the two original
        // fields correspond.
        << "humanside=" << save.playerSide << "\n"                      // [format doc sav.md:23]
        << "night=" << boolStr(save.night) << "\n"
        << "selectedunit=" << save.selectedUnit.value_or(-1) << "\n"
        << "aicontrolled=" << boolStr(save.aiControlled[0]) << "," << boolStr(save.aiControlled[1]) << "\n"
        << "men_killed=" << loss.killed[0] << "," << loss.killed[1] << "\n"                    // [format doc sav.md:23]
        << "men_wounded=" << loss.wounded[0] << "," << loss.wounded[1] << "\n"                 // [format doc sav.md:23]
        // .SAF's ldrs_killed/ldrs_wounded map to the LIVE per-outcome pair
        // (battle_state.h: "Task 13's report screen should prefer these two
        // over `leadersLost`") -- `leadersLost` (the dead CR-pipeline's ONE
        // combined tally) has no .SAF twin of its own; serialized below
        // under a port-only key purely for round-trip completeness.
        << "ldrs_killed=" << loss.leadersKilled[0] << "," << loss.leadersKilled[1] << "\n"     // [format doc sav.md:23]
        << "ldrs_wounded=" << loss.leadersWounded[0] << "," << loss.leadersWounded[1] << "\n"  // [format doc sav.md:23]
        << "men_deserted=" << loss.deserted[0] << "," << loss.deserted[1] << "\n"              // [format doc sav.md:23]
        // .SAF's men_surrendered == LossTotals::eliminated (battle_state.h:
        // "ALSO catches a defender's surrendered strength -- surrender is
        // bookkept as a form of elimination, not a fourth counter").
        << "men_surrendered=" << loss.eliminated[0] << "," << loss.eliminated[1] << "\n"       // [format doc sav.md:23]
        << "supply_captured=" << loss.supplyCaptured[0] << "," << loss.supplyCaptured[1] << "\n"        // [format doc sav.md:23]
        << "weapons_captured=" << loss.weaponCostCaptured[0] << "," << loss.weaponCostCaptured[1] << "\n"  // [format doc sav.md:23]
        // Port-only: the dead CR-pipeline's own combined leader-casualty
        // tally (battle_state.h's `leadersLost`), no .SAF key names this
        // specifically -- kept for exact round-trip fidelity, not report use.
        << "leaderslost=" << loss.leadersLost[0] << "," << loss.leadersLost[1] << "\n";

    // [unit N] / [reinforcement N]
    for (size_t i = 0; i < save.state.units.size(); ++i)
        writeUnit(out, "unit " + std::to_string(i), save.state.units[i]);
    for (size_t i = 0; i < save.state.pendingReinforcements.size(); ++i)
        writeUnit(out, "reinforcement " + std::to_string(i), save.state.pendingReinforcements[i]);

    // [leader N]
    for (size_t i = 0; i < save.state.leaders.size(); ++i)
        writeLeader(out, static_cast<int>(i), save.state.leaders[i]);

    // [stacks] -- per-hex occupant ORDER (Stage 9 T3 fix round, coordinator-
    // ruled 76781e4 -- see save_file.h's own SaveGame::hexOrders citation
    // for WHY this is separate from [unit N]'s own hexid field: membership
    // is reconstructible from hexId, arrival ORDER is not). One `hex<id>=
    // idx0,idx1,...` line per multi-occupant hex, `save.hexOrders` already
    // sorted by hexId (BattleState::multiOccupantHexOrders()'s own
    // contract) for a deterministic, fixpoint-stable text output. Omitted
    // entirely when empty (no stacked hexes this battle).
    if (!save.hexOrders.empty()) {
        out << "\n[stacks]\n";
        for (const auto& [hexId, order] : save.hexOrders)
            out << "hex" << hexId << "=" << csvJoinInts(order) << "\n";
    }

    // [vp] -- vpOwner pairs (sorted by hexId for a deterministic, fixpoint-
    // stable text output regardless of the source `unordered_map`'s own
    // bucket order) + the two victory-point accumulators + supplyPool.
    // `victory_pts` is .SAF's own name for `vpAccrued` (battle_state.h:
    // `vpAccrued == g_BattleVpBySide`, the endgame VP total the .SAF row
    // documents); `vphexvalue`/`supplypool` are port-only (no .SAF twin
    // named for either). Spec's Milestone 1 groups vpAccrued/vpHexValue/
    // supplyPool under `[vp]` alongside vpOwner -- resolved here in favor
    // of that grouping over duplicating `victory_pts` into `[session]` too.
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

    // [rng] -- verbatim single-line mt19937 stream dumps (Task 3); may be
    // empty (unset).
    out << "\n[rng]\n"
        << "rngstate=" << save.rngState << "\n"
        << "airngstate=" << save.aiRngState << "\n";

    // [ai0] / [ai1] -- only when present (spec Decision 6).
    if (save.aiPlans[0]) writeAiPlan(out, "ai0", *save.aiPlans[0]);
    if (save.aiPlans[1]) writeAiPlan(out, "ai1", *save.aiPlans[1]);

    return out.str();
}

std::optional<SaveGame> parseSaveText(const std::string& text, std::string* err) {
    auto fail = [&](const std::string& message) -> std::optional<SaveGame> {
        if (err) *err = message;
        return std::nullopt;
    };

    try {
        const IniDoc root = parseIni(reinterpret_cast<const uint8_t*>(text.data()), text.size(), "save");

        SaveGame save;

        // [save] -- required section + required keys (throws -> caught below).
        const IniDoc& saveSec = root.section("save");
        save.version = parseInt(saveSec.value("version"), "save.version");
        save.scenarioStem = saveSec.value("scenario");
        save.displayName = saveSec.value("name");

        // [session] -- required to EXIST; every individual key defaults.
        const IniDoc& sessionSec = root.section("session");
        const int unitCount = readIntLenient(sessionSec, "units", 0);
        const int reinforcementCount = readIntLenient(sessionSec, "reinforcements", 0);
        const int leaderCount = readIntLenient(sessionSec, "leaders", 0);

        save.state.turn = readIntLenient(sessionSec, "currentturn", save.state.turn);
        save.state.currentSide = readIntLenient(sessionSec, "currentplayer", save.state.currentSide);
        save.state.firstPlayer = readIntLenient(sessionSec, "first_player", save.state.firstPlayer);
        save.playerSide = readIntLenient(sessionSec, "humanside", save.playerSide);
        save.night = readBoolLenient(sessionSec, "night", save.night);
        {
            const int selected = readIntLenient(sessionSec, "selectedunit", -1);
            save.selectedUnit = (selected < 0) ? std::nullopt : std::optional<int>(selected);
        }
        {
            const std::vector<int> ac = csvSplitInts(sessionSec.optValue("aicontrolled", ""));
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

        // [unit N] / [reinforcement N] -- the declared counts' sections are
        // structurally required (truncation signal); `root.section` throws
        // if one is missing, caught below.
        save.state.units.reserve(static_cast<size_t>(std::max(unitCount, 0)));
        for (int i = 0; i < unitCount; ++i)
            save.state.units.push_back(parseUnit(root.section("unit " + std::to_string(i))));
        save.state.pendingReinforcements.reserve(static_cast<size_t>(std::max(reinforcementCount, 0)));
        for (int i = 0; i < reinforcementCount; ++i)
            save.state.pendingReinforcements.push_back(
                parseUnit(root.section("reinforcement " + std::to_string(i))));

        // [leader N]
        save.state.leaders.reserve(static_cast<size_t>(std::max(leaderCount, 0)));
        for (int i = 0; i < leaderCount; ++i)
            save.state.leaders.push_back(parseLeader(root.section("leader " + std::to_string(i))));

        // [stacks] -- optional; per-hex occupant ORDER (Stage 9 T3 fix
        // round, save_file.h's own SaveGame::hexOrders citation). Rebuilds
        // the membership index FIRST (units/reinforcements above are fully
        // populated by this point, so `unitsAt()` reads real membership,
        // not a stale/empty map) -- `applyHexOrder` then validates each
        // stored entry against that membership and applies it in the same
        // call, so `save.state` itself comes out of this function already
        // order-consistent even for a caller that uses it directly without
        // going through `BattleModel`'s own restore constructor (which
        // re-derives the SAME order from `save.hexOrders` below, since its
        // own unconditional `rebuildUnitIndex()` call flattens order back
        // to ascending first -- see that constructor's own citation).
        // A stored entry that ISN'T a permutation of its hex's real
        // membership is hard failure (5) from this file's header comment
        // -- unlike a lenient missing/garbage FIELD default, there is no
        // safe default order to fall back to that doesn't risk silently
        // picking the wrong return-fire shooter.
        save.state.rebuildUnitIndex();
        if (hasSection(root, "stacks")) {
            const IniDoc& stacksSec = root.section("stacks");
            for (const IniDoc::Entry& entry : stacksSec.entries) {
                std::string key = entry.key;
                for (char& c : key) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                if (key.rfind("hex", 0) != 0) continue;  // unknown key, tolerated (forward-compat)
                const int hexId = parseIntLenient(key.substr(3));
                const std::vector<int> order = csvSplitInts(entry.value);
                if (!save.state.applyHexOrder(hexId, order))
                    return fail("stacks: hex " + std::to_string(hexId) +
                                " order doesn't match its own unit membership");
                save.hexOrders.emplace_back(hexId, order);
            }
        }

        // [vp] -- optional; absent means every field keeps BattleState's
        // own fresh-battle defaults.
        if (hasSection(root, "vp")) {
            const IniDoc& vpSec = root.section("vp");
            for (const std::string& tok : csvSplitStrings(vpSec.optValue("vpowner", ""))) {
                const size_t colon = tok.find(':');
                if (colon == std::string::npos) continue;  // malformed entry, tolerated (skip)
                const int hex = parseIntLenient(tok.substr(0, colon));
                const int side = parseIntLenient(tok.substr(colon + 1));
                save.state.vpOwner[hex] = side;
            }
            readPairInto(vpSec, "victory_pts", save.state.vpAccrued);
            readPairInto(vpSec, "vphexvalue", save.state.vpHexValue);
            readPairInto(vpSec, "supplypool", save.state.supplyPool);
        }

        // [rng] -- optional; absent -> both streams stay empty (unset).
        if (hasSection(root, "rng")) {
            const IniDoc& rngSec = root.section("rng");
            save.rngState = rngSec.optValue("rngstate", "");
            save.aiRngState = rngSec.optValue("airngstate", "");
        }

        // [ai0] / [ai1] -- optional per side.
        for (int side = 0; side < 2; ++side) {
            const std::string prefix = "ai" + std::to_string(side);
            if (hasSection(root, prefix))
                save.aiPlans[side] = parseAiPlan(root, root.section(prefix), prefix);
        }

        return save;
    } catch (const std::exception& e) {
        return fail(e.what());
    }
}

bool writeSaveFile(const std::filesystem::path& path, const SaveGame& save) {
    std::error_code ec;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);  // ec swallowed; the
        // open below is the real success test (Prefs::save's own idiom --
        // a race that creates the dir still lets the write through).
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
