#include "rules/leader_replacement.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <unordered_set>
#include <vector>

#include "gamedata/roster.h"      // organizationStrength
#include "rules/combat_basics.h"  // unitClassOf

namespace cwg2 {

LeaderHealthBand leaderHealthBand(int health) {
    if (health <= 40) return LeaderHealthBand::kForcedReplacement;  // <=0 dead or 1-40 badly wounded
    if (health <= 60) return LeaderHealthBand::kMortallyWounded;
    return LeaderHealthBand::kNoEffect;
}

namespace {

constexpr int kNone = -1;               // the original's 99999 for a leader or org index
constexpr int kRankSentinel = kNoneId;  // 0x1869f, every tier's initial best rank id

bool validLeader(const BattleState& s, int idx) { return idx >= 0 && size_t(idx) < s.leaders.size(); }
bool validOrg(const BattleState& s, int idx) { return idx >= 0 && size_t(idx) < s.orgs.size(); }

// 00408b70 joins leaders by id, not by row: a slot "names" every row with its id.
bool slotNamesId(const BattleState& s, int slotIdx, int id) {
    return validLeader(s, slotIdx) && s.leaders[size_t(slotIdx)].id == id;
}

bool orgNamesId(const BattleState& s, const OrgState& org, int id) {
    return slotNamesId(s, org.commanderIdx, id) || slotNamesId(s, org.u18LeaderIdx, id) ||
           std::any_of(org.poolIdx.begin(), org.poolIdx.end(), [&](int idx) { return slotNamesId(s, idx, id); });
}

// Leader +0x88 as 00408b70 leaves it for a leader some org names: the org pass gives
// +0x84 the id of the LAST org in index order whose commander (408d3e), f18 slot
// (408d60) or a pool slot (408d93) carries the leader's id, and the leader pass sets
// +0x88 to the first org with that id (408e61..408e78). The chain reads +0x88 only
// for leaders an org names; kNone otherwise.
int leaderOrgIdx(const BattleState& s, int leaderIdx) {
    const int id = s.leaders[size_t(leaderIdx)].id;
    int lastNaming = kNone;
    for (size_t o = 0; o < s.orgs.size(); ++o)
        if (orgNamesId(s, s.orgs[o], id)) lastNaming = int(o);
    if (lastNaming == kNone) return kNone;
    for (size_t o = 0; o < s.orgs.size(); ++o)
        if (s.orgs[o].id == s.orgs[size_t(lastNaming)].id) return int(o);
    return kNone;
}

// A unit whose outcome is 5 is gone from the original's roster: every combat wrapper
// tests +0xac == 5 after the attack and calls 0046c670 (48b7da/48b7e4 and the matching
// sites in each wrapper), which deletes the unit and re-runs 00408b70. The port keeps the
// slot (BattleUnit::outcomeCode kOutcomeRemoved). Port bound: the other 0046c670 callers
// (0044d075, 0046bca2, 0046c5ba, 00497832, 00497fd5, 004bc5f5, 004dc089) are not mapped,
// and a unit destroyed by casualties alone (men 0, outcome unchanged) stays counted.
bool removedFromRoster(const BattleUnit& u) { return u.outcomeCode == kOutcomeRemoved; }

// Org +0xd0 as 00408b70 re-derives it (408c05/408c1b): a unit names the org in .UDT f1
// or f22. OrgState::hasUnit is that fact at load; once every kept unit whose own org this
// is has been removed, the org has none. Port bound: an org also named by an f22
// attachment or by a unit dropped at load (3 of 15,943 such orgs in the corpus) would
// still have one in the original.
bool orgHasUnit(const BattleState& s, int orgIdx) {
    if (!s.orgs[size_t(orgIdx)].hasUnit) return false;
    bool named = false;
    for (const auto* units : {&s.units, &s.pendingReinforcements})
        for (const BattleUnit& u : *units) {
            if (u.orgIdx != orgIdx) continue;
            if (!removedFromRoster(u)) return true;
            named = true;
        }
    return !named;
}

// 00408b70 +0x80 (reset 408b8c): set on every row whose id a unit's leader (408c9c),
// an org commander, f18 slot or pool slot (408d46/408d6e/408d9a) carries. The port
// counts the units it keeps (placed and pending) and not yet removed; units dropped at
// load are not counted.
std::vector<bool> referencedLeaders(const BattleState& s) {
    std::unordered_set<int> ids;
    const auto mark = [&](int idx) {
        if (validLeader(s, idx)) ids.insert(s.leaders[size_t(idx)].id);
    };
    for (const auto* units : {&s.units, &s.pendingReinforcements})
        for (const BattleUnit& u : *units)
            if (!removedFromRoster(u)) mark(u.leaderIdx);
    for (const OrgState& org : s.orgs) {
        mark(org.commanderIdx);
        mark(org.u18LeaderIdx);
        for (int idx : org.poolIdx) mark(idx);
    }
    std::vector<bool> referenced(s.leaders.size());
    for (size_t i = 0; i < s.leaders.size(); ++i) referenced[i] = ids.count(s.leaders[i].id) != 0;
    return referenced;
}

// The row 00408b70 resolves a leader id to: the last row holding it (no break).
int lastLeaderRowWithId(const BattleState& s, int id) {
    for (size_t i = s.leaders.size(); i-- > 0;)
        if (s.leaders[i].id == id) return int(i);
    return kNone;
}

// The casualty org's BRANCH band at its own level, read for `side`; both bounds
// inclusive (00463720 4637b0/4637b8; 004631d0 46326c/463274). The senior (max) rank
// has the lower RANK index.
bool rankInBand(const OrgState& casualtyOrg, int side, const LeaderState& l) {
    if (side != 0 && side != 1) return false;
    const int senior = casualtyOrg.bandMaxRankIdx[size_t(side)];
    const int junior = casualtyOrg.bandMinRankIdx[size_t(side)];
    return senior >= 0 && junior >= 0 && l.rankIdx >= senior && l.rankIdx <= junior;
}

// Tier 1, 004636b0 (4636b0..463716): the org's four pool slots; lowest rank id,
// earliest slot on a tie (463704 cmp best,rank; jle skip). No health, flag or band
// test: a wounded or dead pool leader is eligible.
int tier1OwnPool_004636b0(const BattleState& s, int orgIdx) {
    int best = kNone, bestRank = kRankSentinel;
    for (int idx : s.orgs[size_t(orgIdx)].poolIdx) {
        if (!validLeader(s, idx) || s.leaders[size_t(idx)].rankId >= bestRank) continue;
        best = idx;
        bestRank = s.leaders[size_t(idx)].rankId;
    }
    return best;
}

// Tier 2, 004634e0 (4634e0..4635f8): the commander of a directly subordinate,
// same-branch org, health >= 99, whose +0x88 is not this org; lowest rank id, earliest
// org on a tie. A regiment (level 3) never promotes.
int tier2Subordinate_004634e0(const BattleState& s, int orgIdx) {
    const OrgState& org = s.orgs[size_t(orgIdx)];
    if (org.level == 3) return kNone;  // 46351d/46352e
    int best = kNone, bestRank = kRankSentinel;
    for (size_t c = 0; c < s.orgs.size(); ++c) {
        if (int(c) == orgIdx) continue;  // 463559
        const OrgState& sub = s.orgs[c];
        if (sub.level - org.level != 1) continue;  // 463563
        // 46356e/46357a/463586: level 0 tests +0x90, 1 +0x98, 2 +0xa0, each behind its
        // own level compare, so any other level has no parent test.
        if (org.level >= 0 && org.level <= 2 && sub.ancestorIds[size_t(org.level)] != org.id) continue;
        if (sub.branchId != org.branchId) continue;  // 4635a1
        const int L = sub.commanderIdx;
        if (!validLeader(s, L) || leaderOrgIdx(s, L) == orgIdx) continue;  // 4635ba
        const LeaderState& l = s.leaders[size_t(L)];
        if (l.health < 99) continue;          // 4635c2 cmp 0x63; jl
        if (l.rankId >= bestRank) continue;   // 4635cb jge
        best = L;
        bestRank = l.rankId;
    }
    return best;
}

// 00463720 (463720..4637d9): the lowest rank id among a candidate org's pool slots
// inside the casualty org's band, read at the candidate's side (463751; the callers
// require equal levels and branches, so the band row and level are the casualty's).
int poolPickInBand_00463720(const BattleState& s, int candOrgIdx, const OrgState& casualtyOrg) {
    const OrgState& cand = s.orgs[size_t(candOrgIdx)];
    int best = kNone, bestRank = kRankSentinel;
    for (int idx : cand.poolIdx) {
        if (!validLeader(s, idx)) continue;
        const LeaderState& l = s.leaders[size_t(idx)];
        if (l.rankId >= bestRank) continue;                    // 463789 jle skip
        if (!rankInBand(casualtyOrg, cand.side, l)) continue;  // 4637b0/4637b8
        best = idx;
        bestRank = l.rankId;
    }
    return best;
}

// Tier 3, 00463390 (463390..4634d7): the first org in index order (the casualty's
// own org is not excluded) with a unit, the casualty's level, the same parent one
// level up and the same branch, whose pool holds an in-band leader. A corps never
// looks.
int tier3SiblingPool_00463390(const BattleState& s, int orgIdx) {
    const OrgState& org = s.orgs[size_t(orgIdx)];
    if (org.level == 0) return kNone;  // 4633bb
    // 463424..46346d: level 1 compares +0x90, 2 +0x98, 3 +0xa0, each behind its own
    // level compare; any other level has no parent test.
    const bool parentTest = org.level >= 1 && org.level <= 3;
    const size_t parent = parentTest ? size_t(org.level - 1) : 0;
    for (size_t c = 0; c < s.orgs.size(); ++c) {
        const OrgState& cand = s.orgs[c];
        if (cand.level != org.level || !orgHasUnit(s, int(c))) continue;  // 463418, 463404/46340c
        if (parentTest && cand.ancestorIds[parent] != org.ancestorIds[parent]) continue;
        if (cand.branchId != org.branchId) continue;  // 463485
        if (const int L = poolPickInBand_00463720(s, int(c), org); L != kNone) return L;  // 4634a9
    }
    return kNone;
}

// Tier 4, 004632a0 (4632a0..46338e): as tier 3 with the same side instead of the
// same parent, and no corps refusal.
int tier4EchelonPool_004632a0(const BattleState& s, int orgIdx) {
    const OrgState& org = s.orgs[size_t(orgIdx)];
    for (size_t c = 0; c < s.orgs.size(); ++c) {
        const OrgState& cand = s.orgs[c];
        if (cand.level != org.level || !orgHasUnit(s, int(c))) continue;  // 463312, 463302/46330c
        if (cand.side != org.side) continue;                     // 463328
        if (cand.branchId != org.branchId) continue;             // 463342
        if (const int L = poolPickInBand_00463720(s, int(c), org); L != kNone) return L;  // 463360
    }
    return kNone;
}

// Tier 5, 004631d0 (4631d0..463297): the first leader by index that nothing
// references, of the org's side, alive, without +0x90, of the org's branch, with a
// real rank in the org's own band. No rank ordering.
int tier5FreeLeader_004631d0(const BattleState& s, int orgIdx) {
    const OrgState& org = s.orgs[size_t(orgIdx)];
    const std::vector<bool> referenced = referencedLeaders(s);
    for (size_t i = 0; i < s.leaders.size(); ++i) {
        const LeaderState& l = s.leaders[i];
        if (referenced[i]) continue;                  // 46322b
        if (l.side != org.side) continue;             // 463231
        if (l.health <= 0) continue;                  // 463236 jle
        if (l.outOfAction) continue;                  // 46323c
        if (l.branchId != org.branchId) continue;     // 463242
        if (l.rankId >= kRankSentinel) continue;      // 463247
        if (!rankInBand(org, org.side, l)) continue;  // 46326c/463274
        return int(i);
    }
    return kNone;
}

// Tier 6, 00462f90: builds a leader record, appends it (4631a6) and returns its
// index (4631b5). It never fails.
int tier6Mint_00462f90(BattleState& s, int orgIdx, Rng& rng) {
    const OrgState& org = s.orgs[size_t(orgIdx)];
    LeaderState minted;
    minted.side = org.side;          // 462fd7
    minted.branchId = org.branchId;  // 462fdb
    minted.rankId = org.mintRankId;  // 462ff3/462ffd: BRANCH min rank for (side, level)
    // 00408b70's leader pass resolves +0x64 from that rank id (408eb2..408ec7).
    minted.rankIdx = (org.side == 0 || org.side == 1) ? org.bandMinRankIdx[size_t(org.side)] : kNone;
    minted.u6 = minted.u7 = minted.u8 = 50;  // 463038..463048
    minted.health = 99;                      // 46304f..46305b (+0x78; +0x74 is not modelled)
    minted.outOfAction = false;              // 46306b
    // 463084..463098: the portrait id rand()%20, one draw at this point in the stream.
    // The HUD draws portraits and names only for .LDR leaders, so the value is
    // discarded and the generated name (463094..46314d) is not built.
    (void)rng.roll(0, 19);
    minted.id = nextMintedLeaderId(s.leaders, org.side);  // 463154 -> 0041de30
    s.leaders.push_back(minted);
    return int(s.leaders.size()) - 1;
}

// 004637e0 (4637e0..46383c): in the org at leader L's +0x88, every pool slot whose
// resolved index is L is emptied (46382b sets the id to 99999; the stale index is
// harmless because every reader tests the id first).
void removeFromOrgPool_004637e0(BattleState& s, int L) {
    const int orgIdx = leaderOrgIdx(s, L);
    if (orgIdx == kNone) return;
    for (int& slot : s.orgs[size_t(orgIdx)].poolIdx)
        if (slot == L) slot = kNone;
}

// 00463600 (463600..4636aa): writes L's id into the org's commander (463630) and,
// when a unit is given, into that unit's leader (46366f); the re-resolve (4636a1)
// turns each id into the last row holding it. Nothing is written to the outgoing
// leader. L's +0x84 (463643) is not modelled: the re-resolve overwrites it for every
// leader an org names, and L is now the org's commander.
void applyReplacement_00463600(BattleState& s, int orgIdx, int unitIdx, int L) {
    const int row = lastLeaderRowWithId(s, s.leaders[size_t(L)].id);
    s.orgs[size_t(orgIdx)].commanderIdx = row;
    if (unitIdx >= 0 && size_t(unitIdx) < s.units.size()) s.units[size_t(unitIdx)].leaderIdx = row;
}

// 00462e60 (462e60..462f87): tiers in order, first hit wins. unitIdx -1 is the
// tier-2 refill, which replaces only the org's commander. `depth` counts refills: the
// original recurses without a bound (462ec8..462edd push -1 and L's +0x88), nothing is
// written before the recursive call and tier 2's only exclusion is 4635ba, so more
// refills than orgs is a cycle the original never leaves (only a corrupt or hand-edited
// save can hold one). Port guard: it throws instead.
void replaceOrgLeader_00462e60(BattleState& s, int orgIdx, int unitIdx, Rng& rng, size_t depth) {
    if (!validOrg(s, orgIdx)) return;
    if (depth > s.orgs.size()) throw std::logic_error("leader replacement: tier-2 refill cycle");
    const auto takeFromPool = [&](int L) {
        removeFromOrgPool_004637e0(s, L);
        applyReplacement_00463600(s, orgIdx, unitIdx, L);
    };
    if (const int L = tier1OwnPool_004636b0(s, orgIdx); L != kNone) return takeFromPool(L);  // 462e8b
    if (const int L = tier2Subordinate_004634e0(s, orgIdx); L != kNone) {                   // 462eb6
        replaceOrgLeader_00462e60(s, leaderOrgIdx(s, L), -1, rng, depth + 1);  // 462edd: refill first, no pool removal
        return applyReplacement_00463600(s, orgIdx, unitIdx, L);
    }
    if (const int L = tier3SiblingPool_00463390(s, orgIdx); L != kNone) return takeFromPool(L);  // 462ef5
    if (const int L = tier4EchelonPool_004632a0(s, orgIdx); L != kNone) return takeFromPool(L);  // 462f20
    if (const int L = tier5FreeLeader_004631d0(s, orgIdx); L != kNone)                          // 462f4b
        return applyReplacement_00463600(s, orgIdx, unitIdx, L);                                   // no pool removal
    applyReplacement_00463600(s, orgIdx, unitIdx, tier6Mint_00462f90(s, orgIdx, rng));            // 462f6a
}

}  // namespace

int nextMintedLeaderId(std::span<const LeaderState> leaders, int side) {
    if (side != 0 && side != 1) return kNoneId;  // 0041de65: no counter for another side
    int counter = side == 0 ? 40000 : 80000;     // 004ed154 / 004ed158 initial values
    for (const LeaderState& l : leaders)
        if (l.side == side) counter = std::max(counter, l.id);  // 4d99e7..4d9a2f, and every earlier mint
    return counter + 1;                                         // 0041de3e / 0041de54
}

bool selectAndReplaceLeader(BattleState& state, int unitIdx, Rng& rng) {
    if (unitIdx < 0 || size_t(unitIdx) >= state.units.size()) return false;
    const int orgIdx = state.units[size_t(unitIdx)].orgIdx;  // roster +0x08 (462e80)
    if (!validOrg(state, orgIdx)) return false;              // a hand-built unit with no org
    replaceOrgLeader_00462e60(state, orgIdx, unitIdx, rng, 0);
    return true;
}

LeaderCasualtyOutcome rollLeaderCasualty(BattleState& state, int unitIdx, double severity, bool rearAttack,
                                         const SpreadTable& unitTypes, Rng& rng) {
    BattleUnit& unit = state.units[size_t(unitIdx)];
    LeaderCasualtyOutcome outcome;
    if (unit.leaderIdx < 0 || size_t(unit.leaderIdx) >= state.leaders.size()) return outcome;

    // CURRENT men (roster +0xbc), not origMen -- Task 15 item 10 (see
    // firePowerCore's own citation).
    const int strength = organizationStrength(unit.stat7, unit.stat8, unit.men);
    double pctWound = (strength * 3.0 + 1500.0) * (1.0 / 6000.0) * severity;
    if (rearAttack) pctWound += 0.05;
    // class==4 (HQ) halves the chance -- combat.md's own pinned citation.
    // Fixed (Task 10 fix round, team-lead's own review item): the
    // SpreadTable this needed was threaded into applyCasualtySeverity's own
    // call chain rather than left as an unimplemented gap.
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

    // 00462cf0: 1..40 sets +0x90 and replaces; 0 replaces without +0x90 (462d07..462dd9);
    // 41..60 asks Yes/No (modal 0x67, 462dda..462e56) and sets +0x90 on Yes. The port
    // shows leader casualties after the attack (presentAttackResult), not here, so it
    // keeps the AI's answer, Yes (00477660), for both seats.
    if (leaderHealthBand(leader.health) != LeaderHealthBand::kNoEffect) {
        if (leader.health > 0) leader.outOfAction = true;
        // `leader` may dangle after this call: a mint appends to state.leaders.
        outcome.replaced = selectAndReplaceLeader(state, unitIdx, rng);
    }
    return outcome;
}

}  // namespace cwg2
