#include "rules/leader_replacement.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <unordered_set>
#include <vector>

#include "gamedata/roster.h"      // organizationStrength
#include "rules/combat_basics.h"  // unitClassOf
#include "rules/movement.h"       // hexDistance (00434080)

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

bool validLeader(const BattleState& s, int idx) { return idx >= 0 && size_t(idx) < s.leaders.size(); }
bool validOrg(const BattleState& s, int idx) { return idx >= 0 && size_t(idx) < s.orgs.size(); }
bool validUnit(const BattleState& s, int idx) { return idx >= 0 && size_t(idx) < s.units.size(); }
bool validSide(int side) { return side == 0 || side == 1; }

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
// for leaders an org names; kNoIndex otherwise.
int leaderOrgIdx(const BattleState& s, int leaderIdx) {
    const int id = s.leaders[size_t(leaderIdx)].id;
    int lastNaming = kNoIndex;
    for (size_t o = 0; o < s.orgs.size(); ++o)
        if (orgNamesId(s, s.orgs[o], id)) lastNaming = int(o);
    if (lastNaming == kNoIndex) return kNoIndex;
    for (size_t o = 0; o < s.orgs.size(); ++o)
        if (s.orgs[o].id == s.orgs[size_t(lastNaming)].id) return int(o);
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
    for (const auto* units : {&s.units, &s.pendingReinforcements})
        for (const BattleUnit& u : *units) {
            if (u.orgIdx != orgIdx) continue;
            if (!s.removedFromRoster(u)) return true;
            named = true;
        }
    return !named;
}

// The org index 00408b70 stores for an ancestor id (+0x94 from +0x90, +0x9c from +0x98): the
// matching row, else 0 -- the table is zero-allocated and the store is skipped on no match
// (re/notes/orders.md "Stage 23"). The corpus never reaches the 0 case.
int ancestorOrgIndex(const BattleState& s, int ancestorId) {
    for (size_t o = 0; o < s.orgs.size(); ++o)
        if (s.orgs[o].id == ancestorId) return int(o);
    return 0;
}

}  // namespace

// 0044acf0 (44acf0..44ad72). The partner is org +0xd0 as 00408b70 re-derives it: the last unit in
// roster order naming the org in .UDT f1 or f22. Unlike orgHasUnit it counts f22 (QUALITY-LEDGER
// S23-1). Port bound: units dropped at load are not searched.
const BattleUnit* commandingHqUnit(const BattleState& s, const BattleUnit& unit) {
    if (!validOrg(s, unit.orgIdx)) return nullptr;  // port guard: hand-built fixtures without orgs
    const OrgState& org = s.orgs[size_t(unit.orgIdx)];
    const int ancestor = ancestorOrgIndex(s, org.ancestorIds[s.scenarioLevel == 2 ? 0 : 1]);
    if (ancestor == unit.orgIdx) return nullptr;
    const BattleUnit* partner = nullptr;
    for (const auto* units : {&s.units, &s.pendingReinforcements})
        for (const BattleUnit& u : *units)
            if ((u.orgIdx == ancestor || u.attachedOrgIdx == ancestor) && !s.removedFromRoster(u) &&
                (!partner || u.rosterIndex > partner->rosterIndex))
                partner = &u;
    return partner;
}

// 466bf6..466c58 (+15) and 466f3c..466f96 / 4670ec..467146 (settle x3.0): 00434080 <= 3, then the
// partner's +0xb0 == 1. A pending partner is measured from its stored hex and formation.
bool commandingHqNearInLine(const BattleState& s, const BattleUnit& unit) {
    const BattleUnit* partner = commandingHqUnit(s, unit);
    return partner && hexDistance(partner->hexId, unit.hexId) <= 3 && partner->formation == 1;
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
    for (const auto* units : {&s.units, &s.pendingReinforcements})
        for (const BattleUnit& u : *units)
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

// The row 00408b70 resolves a leader id to: the last row holding it (no break).
int lastLeaderRowWithId(const BattleState& s, int id) {
    for (size_t i = s.leaders.size(); i-- > 0;)
        if (s.leaders[i].id == id) return int(i);
    return kNoIndex;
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
int tier2Subordinate(const BattleState& s, int orgIdx) {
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
        if (!validLeader(s, L) || leaderOrgIdx(s, L) == orgIdx) continue;  // 4635ba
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
void removeFromOrgPool(BattleState& s, int L) {
    const int orgIdx = leaderOrgIdx(s, L);
    if (orgIdx == kNoIndex) return;
    for (int& slot : s.orgs[size_t(orgIdx)].poolIdx)
        if (slot == L) slot = kNoIndex;
}

// 00463600 (463600..4636aa): writes L's id into the org's commander (463630) and,
// when a unit is given, into that unit's leader (46366f); the re-resolve (4636a1)
// turns each id into the last row holding it. Nothing is written to the outgoing
// leader. L's +0x84 (463643) is not modelled: the re-resolve overwrites it for every
// leader an org names, and L is now the org's commander.
void applyReplacement(BattleState& s, int orgIdx, int unitIdx, int L) {
    const int row = lastLeaderRowWithId(s, s.leaders[size_t(L)].id);
    s.orgs[size_t(orgIdx)].commanderIdx = row;
    if (validUnit(s, unitIdx)) s.units[size_t(unitIdx)].leaderIdx = row;
}

// 00462e60 (462e60..462f87): tiers in order, first hit wins. unitIdx -1 is the
// tier-2 refill, which replaces only the org's commander. `depth` counts refills: the
// original recurses without a bound (462ec8..462edd push -1 and L's +0x88), nothing is
// written before the recursive call and tier 2's only exclusion is 4635ba, so more
// refills than orgs is a cycle the original never leaves (only a corrupt or hand-edited
// save can hold one). Port guard: it throws instead.
void replaceOrgLeader(BattleState& s, int orgIdx, int unitIdx, Rng& rng, size_t depth) {
    if (!validOrg(s, orgIdx)) return;
    if (depth > s.orgs.size()) throw std::logic_error("leader replacement: tier-2 refill cycle");
    const auto takeFromPool = [&](int L) {
        removeFromOrgPool(s, L);
        applyReplacement(s, orgIdx, unitIdx, L);
    };
    if (const int L = tier1OwnPool(s, orgIdx); L != kNoIndex) return takeFromPool(L);  // 462e8b
    if (const int L = tier2Subordinate(s, orgIdx); L != kNoIndex) {  // 462eb6
        replaceOrgLeader(s, leaderOrgIdx(s, L), -1, rng, depth + 1);  // 462edd: refill first, no pool removal
        return applyReplacement(s, orgIdx, unitIdx, L);
    }
    if (const int L = tier3SiblingPool(s, orgIdx); L != kNoIndex) return takeFromPool(L);  // 462ef5
    if (const int L = tier4EchelonPool(s, orgIdx); L != kNoIndex) return takeFromPool(L);  // 462f20
    if (const int L = tier5FreeLeader(s, orgIdx); L != kNoIndex)  // 462f4b
        return applyReplacement(s, orgIdx, unitIdx, L);  // no pool removal
    applyReplacement(s, orgIdx, unitIdx, tier6Mint(s, orgIdx, rng));  // 462f6a
}

}  // namespace

int nextMintedLeaderId(std::span<const LeaderState> leaders, int side) {
    if (!validSide(side)) return kNoneId;     // 0041de65: no counter for another side
    int counter = side == 0 ? 40000 : 80000;  // 004ed154 / 004ed158 initial values
    for (const LeaderState& l : leaders)
        if (l.side == side) counter = std::max(counter, l.id);  // 4d99e7..4d9a2f, and every earlier mint
    return counter + 1;                                         // 0041de3e / 0041de54
}

bool selectAndReplaceLeader(BattleState& state, int unitIdx, Rng& rng) {
    if (!validUnit(state, unitIdx)) return false;
    const int orgIdx = state.units[size_t(unitIdx)].orgIdx;  // roster +0x08 (462e80)
    if (!validOrg(state, orgIdx)) return false;              // a hand-built unit with no org
    replaceOrgLeader(state, orgIdx, unitIdx, rng, 0);
    return true;
}

LeaderCasualtyOutcome rollLeaderCasualty(BattleState& state, int unitIdx, double severity, bool rearAttack,
                                         const SpreadTable& unitTypes, Rng& rng) {
    BattleUnit& unit = state.units[size_t(unitIdx)];
    LeaderCasualtyOutcome outcome;
    if (!validLeader(state, unit.leaderIdx)) return outcome;

    // 00462b80: chance from the effective strength (00475180) on CURRENT men (+0xbc),
    // the severity and a rear-attack bonus; an HQ (class 4) halves it.
    const int strength = organizationStrength(unit.stat7, unit.stat8, unit.men);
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

    // 00462cf0: 1..40 sets +0x90 and replaces; 0 replaces without +0x90 (462d07..462dd9);
    // 41..60 asks Yes/No (modal 0x67, 462dda..462e56) and sets +0x90 on Yes. The port
    // shows leader casualties after the attack (presentAttackResult), not here, so it
    // keeps the AI's answer, Yes (00477660), for both seats. Port bound: the +0x94 flag
    // 00462cf0 also sets (462d65, 462dce, 462e3f) has no reader in the chain and is not
    // modelled.
    if (leaderHealthBand(leader.health) != LeaderHealthBand::kNoEffect) {
        if (leader.health > 0) leader.outOfAction = true;
        // `leader` may dangle after this call: a mint appends to state.leaders.
        outcome.replaced = selectAndReplaceLeader(state, unitIdx, rng);
    }
    return outcome;
}

}  // namespace cwg2
