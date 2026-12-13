#include "rules/campaign_run.h"

#include <algorithm>
#include <stdexcept>
#include <string_view>

#include "assets/parse_util.h"
#include "rules/campaign_writeback.h"

namespace cwg2 {
namespace {

// strtok(field, " "): runs of spaces collapse, so a trailing space adds no token (38 corpus fields
// end in one or two).
std::vector<std::string> spaceTokens(const std::string& field) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : field) {
        if (c == ' ') {
            if (!cur.empty()) out.push_back(std::move(cur));
            cur.clear();
        } else {
            cur += c;
        }
    }
    if (!cur.empty()) out.push_back(std::move(cur));
    return out;
}

// _strnicmp(line, stem, strlen(stem)) == 0: the row's line starts with the stem, any case. A row's
// field 0 is followed by a tab in the line, so comparing against `current` alone is the same test.
bool startsWithNoCase(const std::string& s, const std::string& prefix) {
    return s.size() >= prefix.size() && equalsIgnoreCase(std::string_view(s).substr(0, prefix.size()), prefix);
}

// strncmp(line, marker, strlen(marker)) == 0 over the marker row's field 0 (004a6590's seek).
const BattleMarker* findMarker(const BattleTable& table, const std::string& marker) {
    for (const BattleMarker& m : table.markers)
        if (m.label.compare(0, marker.size(), marker) == 0) return &m;
    return nullptr;
}

// campaign_PickNextBattleName 004aa150 (bytes 4aa150..4aa1bf; pins-flow §3.3). A draw counts as won
// for both sides.
std::string pickNextName(const std::string& field, int column, int side) {
    const std::vector<std::string> toks = spaceTokens(field);
    if (toks.empty()) return {};
    const bool won = side == 0 ? column <= 3 : column >= 3;
    // A single-token field: the original copies the whole field, trailing spaces included; the token is
    // the same on the corpus, where all 38 fields with stray whitespace hold several tokens.
    if (!won || toks.size() == 1) return toks[0];
    if (toks[0].compare(0, 2, "EC") == 0) return toks[1];
    if (toks[1].compare(0, 2, "EC") == 0) return toks[1];
    return field;  // more than one stem: the choice screen
}

}  // namespace

std::string firstBattleStem(const BattleTable& table) {
    // 004a6810: the first line whose first 7 chars are "#Battle", then field 0 of the next line.
    for (const BattleMarker& m : table.markers) {
        if (m.label.compare(0, 7, "#Battle") != 0) continue;
        return m.firstRow < table.rows.size() ? table.rows[m.firstRow].current : std::string{};
    }
    return {};
}

CampaignRun startCampaign(CampaignInfo info, BattleTable table, int side) {
    CampaignRun run;
    run.info = std::move(info);
    run.table = std::move(table);
    run.side = side;
    run.battleNum = 0;  // 4d753a
    run.currentStem = firstBattleStem(run.table);
    // DEVIATION (#180): the original never clears the campaign totals (4ed170/178/180: written only by
    // 00430da0 and the .SAF read) or the history (7d0fd0: zeroed only by the .CPS read 004aa490), so a
    // second campaign in one session starts with the first one's. A new run starts empty.
    return run;
}

int outcomeColumn(int playerTier, int playerSide) {
    // pins-flow G2: 00430da0's grade is side-absolute (Confederate VP over Union VP); the port's grade
    // is the player's. Exact over every VP pair (grade_mirror.py).
    return playerSide == 0 ? playerTier : 6 - playerTier;
}

void recordBattle(CampaignRun& run, const std::string& fullName, int column,
                  const std::array<int, 2>& killed, const std::array<int, 2>& wounded,
                  const std::array<int, 2>& vp) {
    // 00430da0 (430f7b..430fa5): the campaign totals, once per battle.
    for (size_t s = 0; s < 2; ++s) {
        run.killed[s] += killed[s];
        run.wounded[s] += wounded[s];
        run.vp[s] += vp[s];
    }
    // 004aa710: keyed by full_filename; a repeated name overwrites its slot, else a new row.
    const auto it = std::find_if(run.history.begin(), run.history.end(),
                                 [&](const CampaignBattleRecord& r) { return r.fullName == fullName; });
    if (it != run.history.end())
        it->column = column;
    else
        run.history.push_back({fullName, column});
}

CampaignAdvance advanceCampaign(CampaignRun& run, int column) {
    if (column < 1 || column > 5) throw std::invalid_argument("advanceCampaign: column out of range");
    CampaignAdvance out;
    // 0042d020 at the second click: battlenum + 1 (42d4be..42d4d3), then 004a6590 seeks
    // "#Battle<max(1, n)>" and prefix-matches the current stem from there to EOF (not bounded by the
    // next marker).
    ++run.battleNum;
    const BattleMarker* marker = findMarker(run.table, "#Battle" + std::to_string(std::max(1, run.battleNum)));
    if (!marker) return out;  // kNotFound: "Next Battle not found"
    const BattleRow* row = nullptr;
    for (size_t r = marker->firstRow; r < run.table.rows.size() && !row; ++r)
        if (startsWithNoCase(run.table.rows[r].current, run.currentStem)) row = &run.table.rows[r];
    if (!row) return out;

    const BattleOutcome& outcome = row->outcome[size_t(column - 1)];
    // 004a6590 counts literal spaces in the value token independently
    // of the scenario names. Side 0 takes the first part, side 1 the second.
    if (!outcome.value.empty())
        out.textId = outcome.value.find(' ') == std::string::npos
                         ? parseIntLenient(outcome.value)
                         : numericSubfield(outcome.value, ' ', run.side != 0);
    const std::string name = pickNextName(outcome.next, column, run.side);
    if (name.empty()) return out;
    // 0042d020: an exact "WC"/"LC"/"EC" ends the campaign (0x3db, 42d62e); more than one token is the
    // choice (0x3e3, 42d5eb).
    if (name == "WC" || name == "LC" || name == "EC") {
        out.step = CampaignStep::kCampaignEnd;
        return out;
    }
    std::vector<std::string> toks = spaceTokens(name);
    if (toks.size() > 1) {
        out.step = CampaignStep::kChoice;
        out.choices = std::move(toks);
        run.pendingChoices = out.choices;
        return out;
    }
    out.step = CampaignStep::kNextBattle;
    out.nextStem = name;
    run.currentStem = name;
    return out;
}

void commitBattleChoice(CampaignRun& run, const std::string& stem) {
    run.currentStem = stem;  // 45a6e5: the pick -> g_NextBattleName
    run.pendingChoices.clear();
}

void closeEndedBattle(CampaignRun& run) {
    if (!run.endedBattle) throw std::logic_error("no ended battle is parked on the campaign");
    EndedBattle& ended = *run.endedBattle;
    // 004ae240 at this battle's load (pins-armory-logic.md §7; plan ruling, Stage 42 A2): the army's f24
    // zeroed, then marked from every unit slot of the battle, then the write-back's 004ae1d0 marks and,
    // at scale 3, aggregateBrigade's OR, in the original's order. Run here rather than at the build:
    // nothing reads OrgRecord::f24 between a battle's build and its close (grep, 2026-12-04: the only
    // other touches are the .ORG loader and the save's write/read round-trip of the army, which carry
    // it unchanged; BattleState has no f24, so the battle, the AI and the mid-battle Armory, which
    // marks the battle's own orgs, never see the army's), and the unit slots and their orgs are the
    // build's. A restored battle closes here too.
    rebuildFightFlags(run.army.orgs, ended.state, ended.inputs.scenarioLevel);
    ended.growthMen = writeBackUnits(run.army, ended.state, ended.inputs.scenarioLevel);  // 004adf70 units
    vacateStandIns(ended.state);                                                   // 004adf70
    run.report = runHospitalPass(ended.state, run.army, ended.inputs, ended.rng);  // 004ab480
    foldBattleIntoArmy(run.army, ended.state);
}

int campaignGrade(const CampaignRun& run) {
    // 004019b0: fild sum, fidiv count, then fcom against the doubles at 4ea000..4ea018 (1.5, 2.5,
    // 3.5, 4.5) with masks 0x41, 0x41, 0x01, 0x01. The quotient is never rounded; integer cross-
    // multiplication gives the same answers. An empty history divides 0/0 there; the NaN compares
    // unordered, which takes the first arm (1). Unreachable after one battle.
    const long long n = static_cast<long long>(run.history.size());
    if (n == 0) return 1;
    long long sum = 0;
    for (const CampaignBattleRecord& r : run.history) sum += r.column;
    if (2 * sum <= 3 * n) return 1;
    if (2 * sum <= 5 * n) return 2;
    if (2 * sum < 7 * n) return 3;
    if (2 * sum < 9 * n) return 4;
    return 5;
}

CampaignSave campaignSaveOf(const CampaignRun& run) {
    return CampaignSave{run.info.fileName, run.side, run.battleNum, run.currentStem, run.history, run.killed,
                        run.wounded,       run.vp,   false,         run.army,        run.report.text};
}

CampaignRun resumeCampaign(CampaignFiles files, const CampaignSave& saved) {
    CampaignRun run;
    run.info = std::move(files.info);
    run.table = std::move(files.table);
    run.side = saved.side;
    run.battleNum = saved.battleNum;
    run.currentStem = saved.currentStem;
    run.history = saved.history;
    run.killed = saved.killed;
    run.wounded = saved.wounded;
    run.vp = saved.vp;
    run.resumeAtResult = saved.atBattleEnd;
    run.army = saved.army;
    run.report.text = saved.reportText;
    return run;
}

}  // namespace cwg2
