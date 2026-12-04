#include "rules/campaign_growth.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <unordered_map>

#include "rules/combat_basics.h"       // roundHalfAway
#include "rules/leader_replacement.h"  // leaderOrgIdx, orgHasUnit, validLeader
#include "rules/org_chart.h"           // validOrg

// 004aab80, between-battles growth (re/export/stage40-evidence/pins-interlude.md §3, "PI"; and
// re/export/stage41-evidence/pins-gaps.md, "PG"). Section references below are those files'.

namespace cwg2 {

namespace {

// 0x4fb870, the Quality target T by side*5 + lyear (PI §3.4, bytes): side 0 (Confederate) declines,
// side 1 (Union) less so.
constexpr std::array<int, 10> kQualityTarget{60, 53, 46, 39, 32, 55, 53, 51, 49, 47};
// The roll count's cap (4aade8..4aae17; 004aab80's org call).
constexpr int kMaxRolls = 20;
// Fewer total turns than this select the tight step clamp (PI §3.3, §3.4).
constexpr int kShortBattleTurns = 30;
// The scales (.SCF level=, [0x4ec18c]) and the org levels (+0xd4) growth tests.
constexpr int kBrigadeScale = 2, kRegimentScale = 3;
constexpr int kCorps = 0, kDivision = 1, kBrigade = 2, kRegiment = 3;

// 00475250 on an x87 quotient: a non-finite value rounds to 0 (PI §0.9: fistp of inf/NaN under the
// masked invalid exception, low dword 0).
int roundFinite(double x) { return std::isfinite(x) ? roundHalfAway(x) : 0; }

// The step's clamp: [-3, 5], then [-2, 3] when the battle had fewer than 30 turns (PI §3.3).
int clampStep(int step, int totalTurns) {
    step = std::clamp(step, -3, 5);
    if (totalTurns < kShortBattleTurns) step = std::clamp(step, -2, 3);
    return step;
}

// A stat's clamp: <= 99 first, then >= 1 (PI §3.3).
int clampStat(int v) {
    if (v > 99) v = 99;
    if (v < 1) v = 1;
    return v;
}

// The draw loop of 004ab0f0 and 004aae70: n x rand()%100, three independent tests per draw: r == 0
// gives -1, r == 1 gives -2, and s < r gives +1 (PI §3.3; s is re-read each draw, and nothing in
// the loop writes it).
int rollSum(Rng& rng, int n, int s) {
    int sum = 0;
    for (int k = 0; k < n; ++k) {
        const int r = rng.roll(0, 99);
        if (r == 0) sum -= 1;
        if (r == 1) sum -= 2;
        if (s < r) sum += 1;
    }
    return sum;
}

class Growth {
public:
    Growth(CampaignArmy& army, const BattleState& s, const std::vector<OrgGrowthMen>& men,
           const InterludeInputs& in, Rng& rng, InterludeReport& report)
        : army_(army), s_(s), men_(men), in_(in), rng_(rng), report_(report) {
        if (report_.leaderDeltas.size() < army_.leaders.size()) report_.leaderDeltas.resize(army_.leaders.size());
        if (report_.orgDeltas.size() < army_.orgs.size()) report_.orgDeltas.resize(army_.orgs.size());
        resolveAncestors();
        for (int j = 0; size_t(j) < army_.orgs.size(); ++j) hasUnit_.push_back(validOrg(s_, j) && orgHasUnit(s_, j));
    }

    void run() {
        propagate();
        const std::vector<bool> attached = attachedCommanders(s_);
        for (int i = 0; size_t(i) < army_.leaders.size(); ++i) growCommander(i, attached);
        const std::vector<bool> fought = foughtOrgs();
        for (int j = 0; size_t(j) < army_.orgs.size(); ++j) {
            // DEVIATION (#190, deviations.md row 19): only an org that fought regrows. The original
            // runs 004aae70 for every org (4aae1d..4aae5c, bytes), so a formation that sat out takes its
            // stale loss penalty and f9 pull at every interlude.
            if (!fought[size_t(j)]) continue;
            growOrg(j, std::min(army_.orgs[size_t(j)].f23 / 2, kMaxRolls));
        }
    }

private:
    CampaignArmy& army_;
    const BattleState& s_;
    const std::vector<OrgGrowthMen>& men_;
    const InterludeInputs& in_;
    Rng& rng_;
    InterludeReport& report_;
    // Org +0x94/+0x9c/+0xa4: the resolved corps, division and brigade indices of .ORG f15/f16/f17,
    // -1 when the id names no org.
    std::vector<std::array<int, 3>> ancestors_;
    // Org +0xd0 != 99999 at the interlude (orgHasUnit), by army index.
    std::vector<bool> hasUnit_;

    OrgRecord& org(int j) { return army_.orgs[size_t(j)]; }
    int corpsOf(int j) const { return ancestors_[size_t(j)][0]; }
    int divisionOf(int j) const { return ancestors_[size_t(j)][1]; }
    int brigadeOf(int j) const { return ancestors_[size_t(j)][2]; }

    // 00408b70 resolves each ancestor id by the last org holding it (decomp lines 174-181: no
    // break; PG §1.2). Port bound: an id naming no org leaves the original's index as it was; here
    // it is -1, and every reader skips it. Every shipped ancestor resolves (PI §3.1, corpus).
    void resolveAncestors() {
        std::unordered_map<int, int> last;
        for (int j = 0; size_t(j) < army_.orgs.size(); ++j) last[army_.orgs[size_t(j)].id] = j;
        const auto find = [&](int id) {
            const auto it = last.find(id);
            return it == last.end() ? -1 : it->second;
        };
        for (const OrgRecord& o : army_.orgs)
            ancestors_.push_back({find(o.corpsOrgId), find(o.divisionOrgId), find(o.brigadeOrgId)});
    }

    // --- 3.1: propagation (4aab80..4aac4d, bytes), one pass in table order -----------------------------

    void propagate() {
        for (int j = 0; size_t(j) < army_.orgs.size(); ++j) {
            const int level = org(j).orgLevel;
            if (in_.scenarioLevel == kBrigadeScale && level == kBrigade) {
                if (divisionOf(j) >= 0) org(divisionOf(j)).f23 += org(j).f23;
                if (corpsOf(j) >= 0) org(corpsOf(j)).f23 += org(j).f23;
            } else if (in_.scenarioLevel == kRegimentScale && level == kRegiment) {
                // The division (+0x9c), not the brigade: the brigade took its regiments' mean in the
                // write-back (004ae0a0).
                if (divisionOf(j) >= 0) org(divisionOf(j)).f23 += org(j).f23;
            }
        }
    }

    // --- 3.2: the commanders (4aac53..4aae17, bytes) ----------------------------------------------------

    // 004ab3e0 / 004ab390 / 004ab430: the orgs of `level` whose ancestor (`which`: 0 corps +0x94,
    // 1 division +0x9c) is o, with a unit.
    int countWithUnit(int o, int level, int which) const {
        int n = 0;
        for (int j = 0; size_t(j) < army_.orgs.size(); ++j)
            if (army_.orgs[size_t(j)].orgLevel == level && ancestors_[size_t(j)][size_t(which)] == o &&
                hasUnit_[size_t(j)])
                ++n;
        return n;
    }

    int averaged(int o, int level, int which) const {
        return roundFinite(double(army_.orgs[size_t(o)].f23) / double(countWithUnit(o, level, which)));
    }

    // The roll count before the halving (PI §3.2's table).
    int rawCount(int i, int o, const std::vector<bool>& attached) const {
        const int level = army_.orgs[size_t(o)].orgLevel;
        // Leader +0x9c is the leader's own flag, not the #194 slip: it stays (plan choice 1).
        if (in_.scenarioLevel == kBrigadeScale && level == kDivision && attached[size_t(i)])
            return averaged(o, kBrigade, 1);  // 004ab3e0
        // DEVIATION (#194, deviations.md row 21): a corps commander at brigade scale and a division
        // commander at regiment scale always take the per-formation average. The original takes it
        // only when org[leader index].+0xd0 != 99999 (4aad2d, 4aad93), an org picked by his row in
        // the leader table, and the raw total otherwise.
        if (in_.scenarioLevel == kBrigadeScale && level == kCorps) return averaged(o, kBrigade, 0);  // 004ab390
        if (in_.scenarioLevel == kRegimentScale && level == kDivision) return averaged(o, kRegiment, 1);  // 004ab430
        return army_.orgs[size_t(o)].f23;
    }

    // For leader i with o = +0x88 in range and o's commander (+0x64) him; n = raw / 2 (truncating),
    // capped at 20 with no floor, then 004ab0f0(i, n).
    void growCommander(int i, const std::vector<bool>& attached) {
        if (!validLeader(s_, i)) return;  // port bound: a leader the parked state lacks
        const int o = leaderOrgIdx(s_, i);
        if (!validOrg(s_, o) || size_t(o) >= army_.orgs.size()) return;
        // Port bound: the original compares ids (org +0x64 == leader +0, 4aac97..4aaca9); the index
        // test agrees unless two leaders share an id.
        if (s_.orgs[size_t(o)].commanderIdx != i) return;
        growLeader(i, std::min(rawCount(i, o, attached) / 2, kMaxRolls));
    }

    // --- 3.3: 004ab0f0(leader, n): u7 +0x6c, u8 +0x70, u6 +0x68, in that order ------------------

    void growStat(int n, int& stat, int& delta) {
        const int step = clampStep(roundHalfAway(rollSum(rng_, n, stat) * 0.5), in_.totalTurns);
        const int grown = clampStat(stat + step);
        delta += grown - stat;  // 4ab204 / 4ab2c3 / 4ab381
        stat = grown;
    }

    void growLeader(int i, int n) {
        LeaderRecord& l = army_.leaders[size_t(i)];
        LeaderDelta& d = report_.leaderDeltas[size_t(i)];
        growStat(n, l.u7, d.u7);
        growStat(n, l.u8, d.u8);
        growStat(n, l.u6, d.u6);
    }

    // --- 3.4: 004aae70(org, n): f10, then f9 ----------------------------------------------------

    // DEVIATION (#190): "fought" is a unit slot of the parked battle (arrived or not, removed or not)
    // naming the org by f1, or the org being an ancestor of one that does: +0x94, +0x9c and, at
    // regiment scale, the brigade +0xa4 (plan choice 2).
    std::vector<bool> foughtOrgs() const {
        std::vector<bool> fought(army_.orgs.size());
        for (const auto* units : {&s_.units, &s_.pendingReinforcements})
            for (const BattleUnit& u : *units) {
                const int o = u.orgIdx;
                if (o < 0 || size_t(o) >= army_.orgs.size()) continue;
                fought[size_t(o)] = true;
                for (int k = 0; k < 3; ++k) {
                    const int a = ancestors_[size_t(o)][size_t(k)];
                    if (a < 0 || (k == 2 && in_.scenarioLevel != kRegimentScale)) continue;
                    fought[size_t(a)] = true;
                }
            }
        return fought;
    }

    void growOrg(int j, int n) {
        OrgRecord& g = org(j);
        OrgDelta& d = report_.orgDeltas[size_t(j)];
        // DEVIATION (#206, deviations.md row 22): the loss and the f9 dilution read the men this
        // battle's units started and ended with (the write-back's pair) in place of f13/f14, when
        // the pair has a start. Otherwise f13 (+0x88) and f14 (+0x8c), faithfully.
        const bool pair = size_t(j) < men_.size() && men_[size_t(j)].start > 0;
        const int start = pair ? men_[size_t(j)].start : g.men;
        const int end = pair ? men_[size_t(j)].end : g.f14;

        int step = roundHalfAway(rollSum(rng_, n, g.f6) * 0.5);  // s = f6 (+0x6c)
        // fild f14, fidiv f13, fmul 100.0: f13 == 0 rounds to 0, so the loss is 100 (PI §0.9).
        const int loss = 100 - roundFinite(double(end) / double(start) * 100.0);
        if (loss > 20) step -= 1;
        if (loss > 40) step -= 1;
        step = clampStep(step, in_.totalTurns);
        const int f10 = clampStat(g.f10 + step);
        d.f10 += f10 - g.f10;  // 4aafea
        g.f10 = f10;

        const int t = g.side * 5 + in_.lyear;
        // Port bound: an index off the ten-entry table reads past it in the original; here the f9
        // block is skipped. Unreachable: lyear is 0..3 and side 0/1 in every shipped .SCF/.ORG (PI §3.4).
        if (t < 0 || size_t(t) >= kQualityTarget.size()) return;
        const int T = kQualityTarget[size_t(t)];
        // An integer numerator over an x87 divide by f13.
        int d9 = roundFinite(double(T * (start - end) + g.f9 * end) / double(start)) - g.f9;
        if (roundHalfAway(n * 0.5) > loss) d9 += 1;
        if (roundHalfAway(n * 0.2) > loss) d9 += 1;
        const int f9 = clampStat(g.f9 + d9);
        d.f9 += f9 - g.f9;  // 4ab0e2
        g.f9 = f9;
    }
};

}  // namespace

void growArmy(CampaignArmy& army, const BattleState& state, const std::vector<OrgGrowthMen>& growthMen,
              const InterludeInputs& inputs, Rng& rng, InterludeReport& report) {
    Growth(army, state, growthMen, inputs, rng, report).run();
}

void growEndedBattle(CampaignRun& run) {
    if (!run.endedBattle) return;
    EndedBattle& ended = *run.endedBattle;
    // The parked battle stays: the reload draws from the same Rng after growth (PG §1.1).
    growArmy(run.army, ended.state, ended.growthMen, ended.inputs, ended.rng, run.report);
}

}  // namespace cwg2
