#include "rules/campaign_writeback.h"

#include <stdexcept>
#include <unordered_map>
#include <vector>

#include "rules/armory.h"
#include "rules/combat_basics.h"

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

// Every LeaderState field with a record column. Panel edits and minted names live in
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
    if (l.renamed || !l.name.empty()) r.name = l.name;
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
        r.name = o.name;  // panel edits and the 640 rename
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

namespace {

// The men 004ae1d0 stores for a slot. A deleted slot's are its men at 0046c670, where the port keeps
// the slot but zeroes men (the board exit, the 48cd74 attacker-5 delete; #172). DEVIATION (#191): a
// trapped slot and a unit 00497760 deletes (its early delete and no-path removal) store no menAtRemoval
// and their men are already 0 (removeFromField, retreat.cpp), so they report 0; the original's paths
// store no +0xbc and record the full men.
int menRecorded(const BattleUnit& u) { return u.menAtRemoval >= 0 ? u.menAtRemoval : u.men; }

// 004ae1d0 (bytes 4ae1d0..4ae23f; pins-writeback §3): org[unit +0x08] f14 <- +0xbc, f23 <- +0xd4,
// f24 <- 1, ungated. +0x08 is the .UDT f1 org (BattleUnit::orgIdx), not the f22 attachment. The
// original has no bounds check; the port skips an index that names no org (none in the corpus,
// pins-writeback finding 7). Returns whether the org resolved.
bool storeUnitInOrg(std::vector<OrgRecord>& orgs, const BattleUnit& u) {
    if (u.orgIdx < 0 || size_t(u.orgIdx) >= orgs.size()) return false;
    OrgRecord& r = orgs[size_t(u.orgIdx)];
    r.f14 = menRecorded(u);
    r.f23 = u.combatCounter;
    r.f24 = 1;
    return true;
}

// The battle-end pass's 004ae1d0, plus the port-only pair.
// DEVIATION (#206): the pair gains the same unit's starting men and the men written to f14, so
// growth's loss for the org is measured over the units that fought it.
void recordUnitInOrg(CampaignArmy& army, std::vector<OrgGrowthMen>& growthMen, std::vector<bool>& named,
                     const BattleUnit& u) {
    if (!storeUnitInOrg(army.orgs, u)) return;
    const size_t o = size_t(u.orgIdx);
    const int men = menRecorded(u);
    growthMen[o].start += u.menAtStart;
    growthMen[o].end += men;
    named[o] = true;
}

}  // namespace

std::vector<OrgGrowthMen> writeBackUnits(CampaignArmy& army, const BattleState& state, int scenarioLevel) {
    std::vector<OrgGrowthMen> growthMen(army.orgs.size());  // zeroed for every org (DEVIATION #206)
    std::vector<bool> named(army.orgs.size(), false);
    // The original writes a unit's org twice over a battle: at its delete (0046c670 calls 004ae1d0
    // before the roster shift, 46c6f3; pins-writeback §4), and for every record still in the roster
    // at the end pass (4adf81..4adf91, bound g_NumUnits, unarrived reinforcements included; §1).
    // "Removed first" is that: the slots the original deleted in play (removedFromRoster: trapped,
    // the attacker-5 delete, the board exit) write before every slot still in its roster. The port
    // keeps no removal sequence, so removed slots go in slot order, and the rest go units first,
    // then pendingReinforcements, where the original walks its table order (pins-gaps §1.6). Order
    // shows only in an org named by two units, the last write winning f14/f23; no campaign stem
    // has one (pins-writeback finding 7).
    for (const BattleUnit& u : state.units)
        if (state.removedFromRoster(u)) recordUnitInOrg(army, growthMen, named, u);
    for (const BattleUnit& u : state.units)
        if (!state.removedFromRoster(u)) recordUnitInOrg(army, growthMen, named, u);
    for (const BattleUnit& u : state.pendingReinforcements) recordUnitInOrg(army, growthMen, named, u);
    // DEVIATION (#190): f23 is never cleared in the original (pins-writeback finding 10), so an org
    // that sat out keeps its last fight's count into growth. The port zeroes it for every org no
    // unit slot names, before the brigade mean reads it.
    for (size_t o = 0; o < army.orgs.size(); ++o)
        if (!named[o]) army.orgs[o].f23 = 0;
    // 004adf70's org pass calls 004ae0a0 for each level-2 org when [0x4ec18c] (the .SCF level=)
    // is 3 (4ae04b..4ae068; pins-writeback §1). That pass's vacate touches no field the aggregate
    // reads or writes, so running every aggregate before vacateStandIns is the same.
    if (scenarioLevel == kRegimentScale) aggregateBrigade(army, growthMen);
    return growthMen;
}

void rebuildFightFlags(std::vector<OrgRecord>& orgs, const BattleState& state, int scenarioLevel) {
    std::vector<int> unitOrgIdx;
    for (const auto* units : {&state.units, &state.pendingReinforcements})
        for (const BattleUnit& u : *units) unitOrgIdx.push_back(u.orgIdx);  // +0x08, the .UDT f1 org
    // The port keeps removed units as slots in state.units, so the marks above cover them. The
    // delete-time stores (0046c670 -> 004ae1d0) are recordMidBattleDeletes', which the mid-battle
    // Armory runs after this; at closeEndedBattle the write-back repeats them for every slot.
    armoryFightMarks(orgs, unitOrgIdx, scenarioLevel);
}

void recordMidBattleDeletes(std::vector<OrgRecord>& orgs, const BattleState& state) {
    // 0046c670 calls 004ae1d0 at each in-play delete when g_EditorMode == 0 (bytes 46c6e4..46c6f3), so
    // by a mid-battle Armory open every deleted unit's org holds its f14 (the men at the delete), f23
    // and f24 = 1. The Armory's strip, expanded block and underline cap read f14 (pins-armory-paint
    // §7; Stage 42 audit S1). Slot order stands in for the delete order (as writeBackUnits).
    for (const BattleUnit& u : state.units)
        if (state.removedFromRoster(u)) storeUnitInOrg(orgs, u);
}

void aggregateBrigade(CampaignArmy& army, std::vector<OrgGrowthMen>& growthMen) {
    // 004ae0a0 (bytes 4ae0a0..4ae1cc; pins-writeback §3), for every level-2 org in table order (the
    // caller's +0xd4 == 2 test, 4ae04b): over the whole table, the orgs with f17 == the brigade's id
    // and level 3 sum f13, f14 and f23, and any f24 sets it. With n > 0 the brigade takes the sums,
    // the OR and f23 = 00475250(sum / n) (round half away); with n == 0 it is untouched. Writes go
    // only to level 2 and reads only to level 3, so the order of brigades does not matter.
    // A brigade's own unit is overwritten: McDl1's Campbell's Brigade (unit 1008 on 1095, 1400 men)
    // never reaches its org's f13/f14/f23, which take its four regiments' units (1123 men; corpus,
    // MCDL1.UDT). A harmless quirk, ported (§3).
    if (growthMen.size() != army.orgs.size()) throw std::logic_error("aggregateBrigade: growthMen is not sized to the orgs");
    for (size_t b = 0; b < army.orgs.size(); ++b) {
        OrgRecord& brigade = army.orgs[b];
        if (brigade.orgLevel != 2) continue;
        int n = 0, f13 = 0, f14 = 0, f23 = 0, f24 = 0;
        OrgGrowthMen pair;
        for (size_t r = 0; r < army.orgs.size(); ++r) {
            const OrgRecord& reg = army.orgs[r];
            if (reg.brigadeOrgId != brigade.id || reg.orgLevel != 3) continue;
            ++n;
            f13 += reg.men;
            f14 += reg.f14;
            f23 += reg.f23;
            if (reg.f24 != 0) f24 = 1;
            pair.start += growthMen[r].start;
            pair.end += growthMen[r].end;
        }
        if (n == 0) continue;
        brigade.men = f13;
        brigade.f14 = f14;
        brigade.f23 = roundHalfAway(double(f23) / n);
        brigade.f24 = f24;
        // DEVIATION (#206): the pair covers the same rows as f13/f14, so it replaces the brigade's
        // own (its unit's men are lost, as from f13/f14) with its regiments' sum. Growth's loss for
        // the brigade then measures the same men the original's does, with only regeneration's
        // phantom removed. A unit-less regiment adds 0 to both sides.
        growthMen[b] = pair;
    }
}

}  // namespace cwg2
