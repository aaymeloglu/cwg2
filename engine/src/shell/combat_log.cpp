#include "shell/combat_log.h"

#include <cstdio>

namespace cwg2 {

std::string combatLogUnitLabel(const BattleModel& model, int stateIdx) {
    if (stateIdx < 0 || size_t(stateIdx) >= model.state.units.size()) return "?";
    const BattleUnit& bu = model.state.units[size_t(stateIdx)];
    const UnitRecord* rec = unitRecordOf(bu, model.set.roster);
    return rec ? rec->name : "?";
}

int combatLogStat9For(const BattleModel& model, int stateIdx) {
    if (stateIdx < 0 || size_t(stateIdx) >= model.state.units.size()) return 0;
    return model.state.units[size_t(stateIdx)].stat9;
}

CombatLogSideSummary combatLogSideSummaryFor(const BattleModel& model, int side) {
    CombatLogSideSummary s;
    for (const BattleUnit& bu : model.state.units) {
        if (bu.side != side || bu.men <= 0) continue;
        ++s.units;
        s.men += bu.men;
    }
    s.supply = (side == 0 || side == 1) ? model.state.supplyPool[size_t(side)] : 0;
    s.vp = (side == 0 || side == 1) ? model.state.vpAccrued[size_t(side)] : 0;
    return s;
}

std::string signedField(int v) { return std::to_string(v); }
std::string signedFieldDiagnostic(int v) { return (v > 0 ? "+" : "") + std::to_string(v); }

const char* outcomeKindStr(CombatOutcomeKind k) {
    switch (k) {
        case CombatOutcomeKind::kNone: return "none";
        case CombatOutcomeKind::kRout: return "rout";
        case CombatOutcomeKind::kRetreat: return "retreat";
        case CombatOutcomeKind::kSurrenderDestroy: return "destroy";
    }
    return "?";
}

std::string meleeLogFields(const AttackResult& r) {
    const auto slot = [](int v) { return v < 0 ? std::string("-") : std::to_string(v); };
    return "reason=" + std::to_string(static_cast<int>(r.meleeReason)) +
           "|reasonOriginal=" + std::to_string(static_cast<int>(r.meleeReasonOriginal)) +
           "|preFire=d0:" + slot(r.defenderPreFireOutcome[0]) + ",d1:" + slot(r.defenderPreFireOutcome[1]) +
           "|ao=" + std::to_string(r.attackerSlotOutcome) + "|exch=" + std::to_string(r.exchanges) +
           "|captured=" + (r.captured ? "1" : "0") + "|attHex=" + std::to_string(r.attackerHexIdAtStart) +
           "->" + std::to_string(r.attackerFinalHexId) + "|defSupply=" + std::to_string(r.defenderSupplyCost) +
           "|n=" + std::to_string(r.defenderCount) + "|charge=" + (r.charged ? "1" : "0");
}

namespace {
const char* decrementSourceStr(DecrementSource s) {
    switch (s) {
        case DecrementSource::kTerrain: return "terrain";
        case DecrementSource::kHotLead: return "hotlead";
        case DecrementSource::kFoundBranch: return "found";
        case DecrementSource::kFormFatigue: return "form";
        case DecrementSource::kRest: return "rest";
        case DecrementSource::kDigIn: return "digin";
        case DecrementSource::kRallySettle: return "settle";
        case DecrementSource::kRoutHealth: return "rout";
    }
    return "?";
}

}  // namespace

std::string decrementLogFields(const DecrementRecord& d) {
    return "unit=" + std::to_string(d.unitIdx) + "|src=" + decrementSourceStr(d.source) +
           "|kind=" + std::to_string(d.kind) + "|stat=" + std::to_string(d.stat) + "|n=" + std::to_string(d.n) +
           "|p=" + std::to_string(d.p) + "|" + std::to_string(d.before) + "->" + std::to_string(d.after);
}

namespace {

const char* dispatchStr(CombatDispatch d) {
    switch (d) {
        case CombatDispatch::kMelee: return "melee";
        case CombatDispatch::kRearAttack: return "rearAttack";
        case CombatDispatch::kShortNoReturn: return "shortNoReturn";
        case CombatDispatch::kRangedMutual: return "rangedMutual";
    }
    return "?";
}

std::string turnHalfStamp(int turn, int half) { return "t" + std::to_string(turn) + "h" + std::to_string(half); }

}  // namespace

bool CombatLog::open(const std::filesystem::path& path, const std::string& headerLine) {
    out_.open(path, std::ios::out | std::ios::trunc);
    if (!out_.is_open()) {
        std::fprintf(stderr, "combat-log: cannot open %s -- combat logging disabled\n", path.string().c_str());
        return false;
    }
    writeLine(headerLine);
    return true;
}

void CombatLog::writeLine(const std::string& line) {
    if (!out_.is_open()) return;
    out_ << line << "\n";
    out_.flush();
}

void CombatLog::logAttack(int turn, int half, const std::string& attackerLabel,
                          const std::string& defenderLabel, const std::string& secondAttackerLabel,
                          const AttackResult& result, int attackerStat9, int defenderStat9) {
    if (!out_.is_open()) return;
    const std::string stamp = turnHalfStamp(turn, half);
    writeLine("ATK|" + stamp + "|att=" + std::to_string(result.attackerIdx) + "(" + attackerLabel +
              ") def=" + std::to_string(result.defenderIdx) + "(" + defenderLabel + ")" +
              "|kind=" + dispatchStr(result.dispatch) +
              "|cas=att:" + std::to_string(result.attackerCasualties) +
              "/def:" + std::to_string(result.defenderCasualties) +
              "|fp=att:" + signedFieldDiagnostic(result.attackerFirePowerDelta) +
              "/def:" + signedFieldDiagnostic(result.defenderFirePowerDelta) +
              "|morale=att:" + signedFieldDiagnostic(result.attackerMoraleChange) +
              "/def:" + signedFieldDiagnostic(result.defenderMoraleChange) +
              "|supply=" + std::to_string(result.supplyCost) +
              "|leaders=att:" + (result.attackerLeaderReplaced ? "1" : "0") +
              "/def:" + (result.defenderLeaderReplaced ? "1" : "0") +
              "|out=att:" + outcomeKindStr(result.attackerOutcomeKind) +
              "/def:" + outcomeKindStr(result.defenderOutcomeKind) +
              "|stat9=att:" + std::to_string(attackerStat9) +
              "/def:" + std::to_string(defenderStat9));
    if (isMeleeDispatch(result.dispatch)) writeLine("MELEE|" + stamp + "|" + meleeLogFields(result));
    for (const DecrementRecord& d : result.decrementLog) writeLine("DEC|" + stamp + "|" + decrementLogFields(d));

    if (result.attackerOutcomeKind != CombatOutcomeKind::kNone) {
        writeLine("BRK|" + stamp + "|side=att|unit=" + std::to_string(result.attackerIdx) + "(" +
                  attackerLabel + ")|outcome=" + outcomeKindStr(result.attackerOutcomeKind) +
                  "|toHex=" + std::to_string(result.attackerRetreatHexId));
    }
    for (const AttackResult::AttackerBreak& b : result.attackerBreaks) {
        if (b.unitIdx != result.secondAttackerIdx || b.unitIdx < 0) continue;
        writeLine("BRK|" + stamp + "|side=att|unit=" + std::to_string(b.unitIdx) + "(" + secondAttackerLabel +
                  ")|outcome=" + outcomeKindStr(b.kind) + "|toHex=" + std::to_string(b.retreatHexId));
    }
    if (result.defenderOutcomeKind != CombatOutcomeKind::kNone) {
        writeLine("BRK|" + stamp + "|side=def|unit=" + std::to_string(result.defenderIdx) + "(" +
                  defenderLabel + ")|outcome=" + outcomeKindStr(result.defenderOutcomeKind) +
                  "|toHex=" + std::to_string(result.defenderRetreatHexId));
    }
}

void CombatLog::logMove(int turn, int half, int unitIdx, const std::string& unitLabel, int fromHex, int toHex,
                        int mpAfter, int outcomeCodeBefore, int outcomeCodeAfter) {
    if (!out_.is_open()) return;
    writeLine("MOV|" + turnHalfStamp(turn, half) + "|unit=" + std::to_string(unitIdx) + "(" + unitLabel + ")" +
              "|from=" + std::to_string(fromHex) + " to=" + std::to_string(toHex) +
              "|mp=" + std::to_string(mpAfter) + "|outcomeCode=" + std::to_string(outcomeCodeBefore) + "->" +
              std::to_string(outcomeCodeAfter));
}

void CombatLog::logRally(int turn, int half, int unitIdx, const std::string& unitLabel, bool succeeded,
                         int rollsUsed, int cost) {
    if (!out_.is_open()) return;
    writeLine("RALLY|" + turnHalfStamp(turn, half) + "|unit=" + std::to_string(unitIdx) + "(" + unitLabel + ")" +
              "|result=" + (succeeded ? "success" : "fail") + "|rolls=" + std::to_string(rollsUsed) +
              "|cost=" + std::to_string(cost));
}

void CombatLog::logCharge(int turn, int half, int attackerIdx, const std::string& attackerLabel, int rolls,
                          int cost, int pool) {
    if (!out_.is_open()) return;
    writeLine("CHARGE|" + turnHalfStamp(turn, half) + "|unit=" + std::to_string(attackerIdx) + "(" +
              attackerLabel + ")" + "|rolls=" + std::to_string(rolls) + "|cost=" + std::to_string(cost) +
              "|pool=" + std::to_string(pool));
}

void CombatLog::logTurnTransition(int turn, int half, bool turnAdvanced, const CombatLogSideSummary& side0Summary,
                                  const CombatLogSideSummary& side1Summary) {
    if (!out_.is_open()) return;
    auto sideField = [](const CombatLogSideSummary& s) {
        return "units:" + std::to_string(s.units) + ",men:" + std::to_string(s.men) +
               ",supply:" + std::to_string(s.supply) + ",vp:" + std::to_string(s.vp);
    };
    writeLine("TURN|" + turnHalfStamp(turn, half) + "|turnAdvanced=" + (turnAdvanced ? "1" : "0") +
              "|side0=" + sideField(side0Summary) + "|side1=" + sideField(side1Summary));
}

}  // namespace cwg2
