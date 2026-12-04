#include "rules/campaign_writeback.h"

#include <stdexcept>
#include <unordered_map>
#include <vector>

namespace cwg2 {

namespace {

bool isMinted(const BattleState& s, int leaderIdx) {
    return leaderIdx >= 0 && size_t(leaderIdx) < s.leaders.size() && s.leaders[size_t(leaderIdx)].minted;
}

// The record id of a post: the leader's id, or 99999 for a vacant post. No campaign .ORG holds an
// unresolved commander, f18 or pool id (pins-writeback §1, corpus), so an index of -1 is a vacancy.
int leaderIdAt(const BattleState& s, int leaderIdx) {
    return leaderIdx >= 0 && size_t(leaderIdx) < s.leaders.size() ? s.leaders[size_t(leaderIdx)].id : kNoneId;
}

// Each post's leader index as buildBattleState derived it from the army's ids: ids join by last
// match, and 99999 or an id naming no leader row (a missing pool part reads 0) gives -1. The fold
// writes a post back only where the state's index differs, so an unchanged state folds back to the
// same ids: an id that never resolved survives (lane A's vacancy fill folds back through here).
std::vector<OrgState> postsAsBuilt(const CampaignArmy& army) {
    std::unordered_map<int, int> row;
    for (size_t i = 0; i < army.leaders.size(); ++i) row[army.leaders[i].id] = int(i);
    const auto index = [&row](int id) {
        const auto it = row.find(id);
        return it == row.end() ? -1 : it->second;
    };
    std::vector<OrgState> built(army.orgs.size());
    for (size_t i = 0; i < army.orgs.size(); ++i) {
        const OrgRecord& r = army.orgs[i];
        OrgState& o = built[i];
        o.commanderIdx = index(r.leaderId);
        o.u18LeaderIdx = index(r.u18);
        for (size_t k = 0; k < o.poolIdx.size() && k < r.leaderPool.size(); ++k) o.poolIdx[k] = index(r.leaderPool[k]);
    }
    return built;
}

// Every LeaderState field with a record column. A file leader's name is its record's; a mint's is
// LeaderState::name. `homeOrgId` is +0x84, which the .LDR loads from f12 and 00408b70 then sets to
// the last naming org's id (408d58, 408d80, 408dac); nothing resets it once no org names him
// (pins-writeback finding 9). The reload's first resolve (4aa937) runs before its fill (4aa93f), so
// the original's table holds the derived id. f12 carries the table's +0x84, written whether or not
// it changed: a named leader's f12 often differs from the resolve's (59,471 of 300,165 campaign
// rows, mostly f12 = 99999 in a pool, homeorg_corpus.py), and once he is replaced his next build
// must still give the org 004ac790's return to duty looks up.
void writeLeader(LeaderRecord& r, const LeaderState& l) {
    r.id = l.id;
    r.health = l.health;
    r.side = l.side;
    r.u6 = l.u6;
    r.u7 = l.u7;
    r.u8 = l.u8;
    r.branchId = l.branchId;
    r.rankId = l.rankId;
    r.outOfAction = l.outOfAction;
    r.minted = l.minted;
    r.woundedThisBattle = l.woundedThisBattle;
    r.commandId = l.homeOrgId;
    if (!l.name.empty()) r.name = l.name;
    if (l.minted) r.portraitGfxId = l.portraitGfxId;  // +0x7c, 00462f90's draw
}

}  // namespace

void vacateStandIns(BattleState& state) {
    // 004adf70's org pass (4adfb4..4ae049): the commander, the f18 slot and each pool slot held by a
    // minted leader is vacated. The pool test also requires an in-range index (4ae000..4ae049); the
    // commander and f18 reads are unchecked in the original, and isMinted bounds them here.
    // DEVIATION (#189): the original clears only the ids (+0x64, +0xa8, +0xb0..), so 004ab480's
    // readers of the stale indices still see the dropped stand-in (pins-interlude §12.1). The port
    // clears the indices, which are its posts: a vacated post is vacant at every reader.
    for (OrgState& org : state.orgs) {
        if (isMinted(state, org.commanderIdx)) org.commanderIdx = -1;
        if (isMinted(state, org.u18LeaderIdx)) org.u18LeaderIdx = -1;
        for (int& slot : org.poolIdx)
            if (isMinted(state, slot)) slot = -1;
    }
    // The leaders are untouched: a mint keeps its +0x84, and its record stays in the table until the
    // next battle's merge (pins-writeback §1).
}

void foldBattleIntoArmy(CampaignArmy& army, const BattleState& state) {
    // The battle was built over the whole army in table order (pins-reload §8), so army index ==
    // state index. The original has one table, so nothing is copied there; the port copies every
    // field the battle and the hospital pass may have written (pins-interlude §9). A post is written
    // only where the state's index differs from the build's (postsAsBuilt).
    if (state.orgs.size() != army.orgs.size() || state.leaders.size() < army.leaders.size())
        throw std::logic_error("the ended battle's org and leader tables do not match the campaign army");
    const std::vector<OrgState> built = postsAsBuilt(army);
    const auto post = [&state](int& id, int builtIdx, int idx) {
        if (idx != builtIdx) id = leaderIdAt(state, idx);
    };
    for (size_t i = 0; i < army.orgs.size(); ++i) {
        OrgRecord& r = army.orgs[i];
        const OrgState& o = state.orgs[i];
        const OrgState& b = built[i];
        post(r.leaderId, b.commanderIdx, o.commanderIdx);
        post(r.u18, b.u18LeaderIdx, o.u18LeaderIdx);
        for (size_t k = 0; k < r.leaderPool.size() && k < o.poolIdx.size(); ++k)
            post(r.leaderPool[k], b.poolIdx[k], o.poolIdx[k]);
        r.name = o.name;  // the 640 rename
    }
    for (size_t i = 0; i < army.leaders.size(); ++i) writeLeader(army.leaders[i], state.leaders[i]);
    // The battle's, the pass's and the fill's mints (00462f90 appends to g_LeaderTable): the mint's
    // own stores +0x74 = 99 (f9) and +0x8c = 0 (f13) (pins-writeback §6), the minted flag, its
    // built name and its +0x7c portrait (rand()%20, through writeLeader).
    for (size_t i = army.leaders.size(); i < state.leaders.size(); ++i) {
        const LeaderState& l = state.leaders[i];
        LeaderRecord r;
        writeLeader(r, l);
        r.minted = true;
        r.f9 = 99;
        r.f13 = 0;
        army.leaders.push_back(std::move(r));
    }
}

// Stage 41 seam: lane C implements these (plan, lane C).
std::vector<OrgGrowthMen> writeBackUnits(CampaignArmy& army, const BattleState&, int) {
    return std::vector<OrgGrowthMen>(army.orgs.size());
}

void aggregateBrigade(CampaignArmy&, std::vector<OrgGrowthMen>&) {}

}  // namespace cwg2
