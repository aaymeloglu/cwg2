#include "rules/leader_replacement.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include "rules/combat.h"         // unitLeaderRecordIdx (0044aed0's record pick)
#include "rules/combat_basics.h"  // unitClassOf, effectiveStrength
#include "rules/org_chart.h"      // firstOrgWithId

namespace cwg2 {

LeaderHealthBand leaderHealthBand(int health) {
    if (health <= 40) return LeaderHealthBand::kForcedReplacement;  // <=0 dead or 1-40 badly wounded
    if (health <= 60) return LeaderHealthBand::kMortallyWounded;
    return LeaderHealthBand::kNoEffect;
}

namespace {

// "No leader / no org" as an index; the original stores 99999 (kNoneId). kNoneId
// (0x1869f) is also every tier's initial best rank id, so it never wins a compare.
constexpr int kNoIndex = -1;

bool validUnit(const BattleState& s, int idx) { return idx >= 0 && size_t(idx) < s.units.size(); }

}  // namespace

// Leader +0x88: the leader pass of 00408b70 sets it to the first org whose id is +0x84
// (408e61..408e78). +0x84 is LeaderState::homeOrgId, which the org pass gives, for a
// leader some org names, the id of the LAST org naming it (deriveHomeOrgIds); every
// writer below that changes which org names a leader re-runs that pass.
int leaderOrgIdx(const BattleState& s, int leaderIdx) {
    if (!validLeader(s, leaderIdx)) return kNoIndex;
    return firstOrgWithId(s, s.leaders[size_t(leaderIdx)].homeOrgId).value_or(kNoIndex);
}

int lastLeaderRowWithId(const BattleState& s, int id) {
    for (size_t i = s.leaders.size(); i-- > 0;)
        if (s.leaders[i].id == id) return int(i);
    return kNoIndex;
}

// Org +0xd0 as 00408b70 re-derives it (408c05/408c1b): a unit names the org in .UDT f1
// or f22. OrgState::hasUnit is that fact at load; once every kept unit whose own org this
// is has been removed, the org has none. Port bounds: an org also named by an f22
// attachment or by a unit dropped at load (3 orgs in the corpus) would still have one in
// the original; and an org whose only unit is a kept unit's f22 attachment keeps its unit
// here after that unit is removed, where the original drops it (3,148 such orgs).
bool orgHasUnit(const BattleState& s, int orgIdx) {
    if (!s.orgs[size_t(orgIdx)].hasUnit) return false;
    bool named = false;
    for (const BattleUnit& u : s.rosterRecords()) {
        if (u.orgIdx != orgIdx) continue;
        if (!s.removedFromRoster(u)) return true;
        named = true;
    }
    return !named;
}

namespace {

// 00408b70 +0x80 (reset 408b8c): set on every row whose id a unit's leader (408c9c),
// an org commander, f18 slot or pool slot (408d46/408d6e/408d9a) carries. The port
// counts the units it keeps (placed and pending) and not yet removed; units dropped at
// load are not counted.
std::vector<bool> referencedLeaders(const BattleState& s) {
    std::unordered_set<int> ids;
    const auto mark = [&](int idx) {
        if (validLeader(s, idx)) ids.insert(s.leaders[size_t(idx)].id);
    };
    for (const BattleUnit& u : s.rosterRecords())
        if (!s.removedFromRoster(u)) mark(u.leaderIdx);
    for (const OrgState& org : s.orgs) {
        mark(org.commanderIdx);
        mark(org.u18LeaderIdx);
        for (int idx : org.poolIdx) mark(idx);
    }
    std::vector<bool> referenced(s.leaders.size());
    for (size_t i = 0; i < s.leaders.size(); ++i) referenced[i] = ids.count(s.leaders[i].id) != 0;
    return referenced;
}

// The casualty org's BRANCH band at its own level, read for `side`; both bounds
// inclusive (00463720 4637b0/4637b8; 004631d0 46326c/463274). The senior (max) rank
// has the lower RANK index.
bool rankInBand(const OrgState& casualtyOrg, int side, const LeaderState& l) {
    if (!validSide(side)) return false;
    const int senior = casualtyOrg.bandMaxRankIdx[size_t(side)];
    const int junior = casualtyOrg.bandMinRankIdx[size_t(side)];
    return senior >= 0 && junior >= 0 && l.rankIdx >= senior && l.rankIdx <= junior;
}

// The lowest rank id among a pool's leaders that `accept` admits, earliest slot on a
// tie (a strict `<` against the best so far: 004636b0 463704, 00463720 463789).
template <typename Accept>
int lowestRankIdInPool(const BattleState& s, const std::array<int, 4>& pool, Accept accept) {
    int best = kNoIndex, bestRank = kNoneId;
    for (int idx : pool) {
        if (!validLeader(s, idx)) continue;
        const LeaderState& l = s.leaders[size_t(idx)];
        if (l.rankId >= bestRank || !accept(l)) continue;
        best = idx;
        bestRank = l.rankId;
    }
    return best;
}

// Tier 1, 004636b0 (4636b0..463716): the org's four pool slots. No health, flag or band
// test: a wounded or dead pool leader is eligible.
int tier1OwnPool(const BattleState& s, int orgIdx) {
    return lowestRankIdInPool(s, s.orgs[size_t(orgIdx)].poolIdx, [](const LeaderState&) { return true; });
}

// Tier 2, 004634e0 (4634e0..4635f8): the commander of a directly subordinate,
// same-branch org, health >= 99, whose +0x88 is not this org; lowest rank id, earliest
// org on a tie. A regiment (level 3) never promotes.
int tier2Subordinate(const BattleState& s, int orgIdx, const std::unordered_set<int>& vacancies) {
    const OrgState& org = s.orgs[size_t(orgIdx)];
    if (org.level == 3) return kNoIndex;  // 46351d/46352e
    int best = kNoIndex, bestRank = kNoneId;
    for (size_t c = 0; c < s.orgs.size(); ++c) {
        if (int(c) == orgIdx) continue;  // 463559
        const OrgState& sub = s.orgs[c];
        if (sub.level - org.level != 1) continue;  // 463563
        // 46356e/46357a/463586: level 0 tests +0x90, 1 +0x98, 2 +0xa0, each behind its
        // own level compare, so any other level has no parent test.
        if (org.level >= 0 && org.level <= 2 && sub.ancestorIds[size_t(org.level)] != org.id) continue;
        if (sub.branchId != org.branchId) continue;  // 4635a1
        const int L = sub.commanderIdx;
        // DEVIATION (#417): extend 4635ba to every open vacancy on this chain.
        // Promoting this commander would have to fill the same post twice.
        if (!validLeader(s, L) || vacancies.contains(leaderOrgIdx(s, L))) continue;
        const LeaderState& l = s.leaders[size_t(L)];
        if (l.health < 99) continue;         // 4635c2 cmp 0x63; jl
        if (l.rankId >= bestRank) continue;  // 4635cb jge
        best = L;
        bestRank = l.rankId;
    }
    return best;
}

// Tiers 3 and 4 share their scan: the first org in index order (the casualty's own org
// is not excluded) with the casualty's level, a unit, the casualty's branch and
// `inGroup`, whose pool holds a leader inside the casualty org's band read at the
// candidate's side (00463720 463751; equal levels and branches make the band row and
// level the casualty's, 46376b).
template <typename InGroup>
int firstEchelonPool(const BattleState& s, int orgIdx, InGroup inGroup) {
    const OrgState& org = s.orgs[size_t(orgIdx)];
    for (size_t c = 0; c < s.orgs.size(); ++c) {
        const OrgState& cand = s.orgs[c];
        if (cand.level != org.level || cand.branchId != org.branchId || !inGroup(cand)) continue;
        if (!orgHasUnit(s, int(c))) continue;
        const int L = lowestRankIdInPool(s, cand.poolIdx,
                                         [&](const LeaderState& l) { return rankInBand(org, cand.side, l); });
        if (L != kNoIndex) return L;
    }
    return kNoIndex;
}

// Tier 3, 00463390 (463390..4634d7): unit 463404/46340c, level 463418, branch 463485,
// pool 4634a9, and the same parent one level up: level 1 compares +0x90, 2 +0x98, 3 +0xa0
// (463424..46346d, each behind its own level compare; any other level has no parent
// test). A corps never looks.
int tier3SiblingPool(const BattleState& s, int orgIdx) {
    const OrgState& org = s.orgs[size_t(orgIdx)];
    if (org.level == 0) return kNoIndex;  // 4633bb
    const bool parentTest = org.level >= 1 && org.level <= 3;
    const size_t parent = parentTest ? size_t(org.level - 1) : 0;
    return firstEchelonPool(s, orgIdx, [&](const OrgState& cand) {
        return !parentTest || cand.ancestorIds[parent] == org.ancestorIds[parent];
    });
}

// Tier 4, 004632a0 (4632a0..46338e): unit 463302/46330c, level 463312, branch 463342,
// pool 463360, and the same side (463328) instead of the same parent; no corps refusal.
int tier4EchelonPool(const BattleState& s, int orgIdx) {
    const OrgState& org = s.orgs[size_t(orgIdx)];
    return firstEchelonPool(s, orgIdx, [&](const OrgState& cand) { return cand.side == org.side; });
}

// Tier 5, 004631d0 (4631d0..463297): the first leader by index that nothing
// references, of the org's side, alive, without +0x90, of the org's branch, with a
// real rank in the org's own band. No rank ordering.
int tier5FreeLeader(const BattleState& s, int orgIdx) {
    const OrgState& org = s.orgs[size_t(orgIdx)];
    const std::vector<bool> referenced = referencedLeaders(s);
    for (size_t i = 0; i < s.leaders.size(); ++i) {
        const LeaderState& l = s.leaders[i];
        if (referenced[i]) continue;                  // 46322b
        if (l.side != org.side) continue;             // 463231
        if (l.health <= 0) continue;                  // 463236 jle
        if (l.outOfAction) continue;                  // 46323c
        if (l.branchId != org.branchId) continue;     // 463242
        if (l.rankId >= kNoneId) continue;            // 463247
        if (!rankInBand(org, org.side, l)) continue;  // 46326c/463274
        return int(i);
    }
    return kNoIndex;
}

// Tier 6, 00462f90: builds a leader record, appends it (4631a6) and returns its
// index (4631b5). It never fails.
int tier6Mint(BattleState& s, int orgIdx, Rng& rng) {
    const OrgState& org = s.orgs[size_t(orgIdx)];
    LeaderState minted;
    minted.side = org.side;          // 462fd7
    minted.branchId = org.branchId;  // 462fdb
    minted.rankId = org.mintRankId;  // 462ff3/462ffd: BRANCH min rank for (side, level)
    // 00408b70's leader pass resolves +0x64 from that rank id (408eb2..408ec7).
    minted.rankIdx = validSide(org.side) ? org.bandMinRankIdx[size_t(org.side)] : kNoIndex;
    minted.u6 = minted.u7 = minted.u8 = 50;  // 463038..463048
    minted.health = 99;                      // 46304f..46305b (+0x78; +0x74 is not modelled)
    minted.outOfAction = false;              // 46306b
    minted.minted = true;                    // 463072 (+0x98); +0x94 stays 0 (46307d)
    // 463084..463098: the portrait id rand()%20 (+0x7c), one draw at this point in the stream. The
    // HUD reads it immediately, and the campaign carries it into the next battle.
    minted.portraitGfxId = rng.roll(0, 19);
    // 4630a2..46314d: "<suffix> Leader #k" (BRANCH +0x2c + level*0x28, format 004f495c), k from 0
    // until 0041d5a0 finds no leader of the side with that exact name (41d60b..41d653; its
    // space-stripped empty-name test cannot fire on this format; its 41d614 skip of the row whose
    // id equals the stack record's +0 reads an id not yet set here, so it is omitted). Only mints and officers renamed in battle have a
    // live name here. Other file names remain in the scenario records.
    for (int k = 0;; ++k) {
        std::string name = org.mintNameSuffix + " Leader #" + std::to_string(k);
        const bool inUse = std::any_of(s.leaders.begin(), s.leaders.end(), [&](const LeaderState& l) {
            return l.side == org.side && l.name == name;
        });
        if (!inUse) {
            minted.name = std::move(name);
            break;
        }
    }
    minted.id = nextMintedLeaderId(s.leaders, org.side);  // 463154 -> 0041de30
    s.leaders.push_back(minted);
    // No org names this row yet, so 4631ad would leave its home org unset.
    return int(s.leaders.size()) - 1;
}

// 004637e0 (4637e0..46383c): in the org at leader L's +0x88, every pool slot whose
// resolved index is L is emptied (46382b sets the id to 99999; the stale index is
// harmless because every reader tests the id first). The original re-resolves only at
// the apply that follows.
void removeFromOrgPool(BattleState& s, int L) {
    const int orgIdx = leaderOrgIdx(s, L);
    if (orgIdx == kNoIndex) return;
    for (int& slot : s.orgs[size_t(orgIdx)].poolIdx)
        if (slot == L) slot = kNoIndex;
}

// The two apply steps the tier chain runs with.
enum class Apply {
    // 00463600 (463600..4636aa), from 00462e60: L's id into the org's commander (463630)
    // and, when a unit is given, into that unit's leader (46366f).
    kCommanderAndUnit,
    // 004ad510 (4ad510..4ad5af), from 004ad5b0: L's id into the org's commander
    // (4ad540), and into its f18 slot only when that holds 99999 (4ad566..4ad576); no unit.
    kCommanderAndEmptyF18,
};

// Either apply step, then its re-resolve (4636a1; 4ad5a6), which turns
// each id into the last row holding it and re-derives every named leader's +0x84.
// Nothing is written to the outgoing leader. L's +0x84 store (463643; 4ad553) is not
// modelled: the re-resolve overwrites it, as L is now the org's commander.
void applyReplacement(BattleState& s, int orgIdx, int unitIdx, int L, Apply apply) {
    const int row = lastLeaderRowWithId(s, s.leaders[size_t(L)].id);
    OrgState& org = s.orgs[size_t(orgIdx)];
    org.commanderIdx = row;
    // f18 is "empty" when it does not resolve: every shipped f18 id resolves (pins-interlude
    // §2.4), and the battle-end vacate clears the index with the id (DEVIATION #189).
    if (apply == Apply::kCommanderAndEmptyF18 && org.u18LeaderIdx == kNoIndex) org.u18LeaderIdx = row;
    if (apply == Apply::kCommanderAndUnit && validUnit(s, unitIdx)) s.units[size_t(unitIdx)].leaderIdx = row;
    deriveHomeOrgIds(s);
}

// 00462e60 (462e60..462f87) with Apply::kCommanderAndUnit, or 004ad5b0 (4ad5b0..4ad6a6)
// with Apply::kCommanderAndEmptyF18: the same tiers in the same order, first hit wins.
// Tier 2 refills one subordinate before installing its commander (462edd, 4ad606).
// Only one path is active. Every caller installs its choice as the recursion unwinds.
void replaceOrgLeader(BattleState& s, int orgIdx, int unitIdx, Rng& rng, Apply apply,
                      std::unordered_set<int> vacancies = {}) {
    if (!validOrg(s, orgIdx)) return;
    const auto install = [&](int L) { applyReplacement(s, orgIdx, unitIdx, L, apply); };
    const auto takeFromPool = [&](int L) {
        removeFromOrgPool(s, L);
        install(L);
    };
    if (const int L = tier1OwnPool(s, orgIdx); L != kNoIndex) return takeFromPool(L);  // 462e8b
    vacancies.insert(orgIdx);
    if (const int L = tier2Subordinate(s, orgIdx, vacancies); L != kNoIndex) {  // 462eb6
        replaceOrgLeader(s, leaderOrgIdx(s, L), -1, rng, apply, std::move(vacancies));
        return install(L);
    }
    if (const int L = tier3SiblingPool(s, orgIdx); L != kNoIndex) return takeFromPool(L);  // 462ef5
    if (const int L = tier4EchelonPool(s, orgIdx); L != kNoIndex) return takeFromPool(L);  // 462f20
    if (const int L = tier5FreeLeader(s, orgIdx); L != kNoIndex) return install(L);  // 462f4b, no pool removal
    install(tier6Mint(s, orgIdx, rng));  // 462f6a
}

}  // namespace

int nextMintedLeaderId(std::span<const LeaderState> leaders, int side) {
    if (!validSide(side)) return kNoneId;     // 0041de65: no counter for another side
    int counter = side == 0 ? 40000 : 80000;  // 004ed154 / 004ed158 initial values
    for (const LeaderState& l : leaders)
        if (l.side == side) counter = std::max(counter, l.id);  // 4d99e7..4d9a2f, and every earlier mint
    return counter + 1;                                         // 0041de3e / 0041de54
}

bool fillOrgCommand(BattleState& state, int orgIdx, Rng& rng, bool writeF18) {
    if (!validOrg(state, orgIdx)) return false;
    // 004ad5b0 with 004ad510, or 00462e60(org, -1) with 00463600 and unit -1 (no unit write).
    replaceOrgLeader(state, orgIdx, -1, rng, writeF18 ? Apply::kCommanderAndEmptyF18 : Apply::kCommanderAndUnit);
    return true;
}

bool moveLeaderQuestionDue(const BattleState& state, int unitIdx) {
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    const int leader = unitLeaderRecordIdx(state, unit, LeaderPick::kAttachedAlways);
    return validLeader(state, leader) && state.leaders[size_t(leader)].health < 61;  // 4754b1: cmp +0x78, 0x3d; jge
}

bool selectAndReplaceLeader(BattleState& state, int unitIdx, Rng& rng) {
    if (!validUnit(state, unitIdx)) return false;
    const int orgIdx = state.units[size_t(unitIdx)].orgIdx;  // roster +0x08 (462e80)
    if (!validOrg(state, orgIdx)) return false;              // a hand-built unit with no org
    replaceOrgLeader(state, orgIdx, unitIdx, rng, Apply::kCommanderAndUnit);
    return true;
}

bool replaceMoveQuestionLeader(BattleState& state, int unitIdx, Rng& rng) {
    if (!validUnit(state, unitIdx)) return false;
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    const int attached = unit.attachedOrgIdx;
    // A carrier of its own org (MCDL2, MCDL4H) is asked about its own org's commander: 00462e60(-1, unit).
    if (!validOrg(state, attached) || attached == unit.orgIdx) return selectAndReplaceLeader(state, unitIdx, rng);
    // DEVIATION (#460): replace the attached org's commander, not the unit's own org's leader.
    const int outgoing = state.orgs[size_t(attached)].commanderIdx;
    fillOrgCommand(state, attached, rng, /*writeF18=*/false);
    // A unit leads its own org's commander at load (15,943 of 15,943 shipped units; the 004ad3b0
    // copy from battle 2 on), and 00463600 keeps the unit it is given so. A unit of the attached org
    // still led by the outgoing commander (MCDL1's Campbell's Brigade) follows him out; otherwise its
    // own question would replace the new commander. A unit whose leader had already diverged (an
    // earlier tier-2 refill) keeps him.
    const int commander = state.orgs[size_t(attached)].commanderIdx;
    for (BattleUnit& u : state.rosterRecords())
        if (u.orgIdx == attached && u.leaderIdx == outgoing) u.leaderIdx = commander;
    return true;
}

LeaderCasualtyOutcome rollLeaderCasualty(BattleState& state, int unitIdx, double severity, bool rearAttack,
                                         const SpreadTable& unitTypes, Rng& rng) {
    BattleUnit& unit = state.units[size_t(unitIdx)];
    LeaderCasualtyOutcome outcome;
    if (!validLeader(state, unit.leaderIdx)) return outcome;

    // 00462b80: chance from the effective strength (00475180) on CURRENT men (+0xbc),
    // the severity and a rear-attack bonus; an HQ (class 4) halves it.
    const int strength = effectiveStrength(unit);
    double pctWound = (strength * 3.0 + 1500.0) * (1.0 / 6000.0) * severity;
    if (rearAttack) pctWound += 0.05;
    if (unitClassOf(unit, unitTypes) == 4) pctWound *= 0.5;
    pctWound = std::round(pctWound * 100.0);
    pctWound = std::clamp(pctWound, 0.0, 100.0);

    const int roll = rng.roll(0, 99);
    if (double(roll) >= pctWound) return outcome;

    outcome.rolled = true;
    LeaderState& leader = state.leaders[size_t(unit.leaderIdx)];
    const int dmg = rng.roll(0, 129);
    leader.health = std::max(0, leader.health - dmg);
    if (leader.health == 0)
        state.losses.leadersKilled[size_t(unit.side)]++;
    else
        state.losses.leadersWounded[size_t(unit.side)]++;

    // 00462cf0: 1..40 shows 0x78, sets +0x90 and replaces; 0 shows 0x78 and replaces
    // without +0x90 (462d07..462dd9); 41..60 asks Yes/No 0x67 and sets +0x90 and replaces
    // only on IDYES (462dda..462e56). Each band sets +0x94 first (462d65 for 1..40, 462dce
    // for 0, 462e3f for 41..60, before the answer test at 462e46), which the interlude
    // reads (pins-writeback §6). The shell presents the boxes from `casualty`.
    const LeaderHealthBand band = leaderHealthBand(leader.health);
    if (band == LeaderHealthBand::kNoEffect) return outcome;
    LeaderCasualtyEvent casualty{unitIdx, unit.leaderIdx, unit.side, leader.health};
    leader.woundedThisBattle = true;
    bool replace = true;
    // 0x67 goes to audience 3 when the unit's side is g_CurrentPlayer (462dfa..462e25), else 2:
    // in 00483e50 that is the box on the leader's owner's half when that owner is human, and
    // 00477660's Yes (4776c5, no draw) when the computer owns him. Two computer seats take
    // the owner's answer as well (the original's case is unverified; the #11 precedent).
    if (band == LeaderHealthBand::kMortallyWounded && validSide(unit.side) && !state.aiControlled[size_t(unit.side)]) {
        casualty.asked = true;
        auto& answers = state.leaderAnswersThisAttack;
        if (answers.used < answers.answers.size())
            replace = answers.answers[answers.used++];
        else
            casualty.unanswered = true;
    }
    if (replace) {
        if (leader.health > 0) leader.outOfAction = true;
        // `leader` may dangle after this call: a mint appends to state.leaders.
        outcome.replaced = selectAndReplaceLeader(state, unitIdx, rng);
    }
    casualty.replaced = outcome.replaced;
    outcome.casualty = casualty;
    return outcome;
}

}  // namespace cwg2
