#include "rules/campaign_army.h"

#include <algorithm>
#include <optional>
#include <set>
#include <unordered_map>

// The next battle's reload 004aa7d0 (re/export/stage40-evidence/pins-reload.md). Section numbers
// below are that file's.

namespace cwg2 {

namespace {

// The org merge's working view of the army (§2.2's helpers). Every lookup the original makes by a
// linear scan is first match in table order; `namedBy_` indexes, per leader id, the orgs naming him
// as commander, f18 or in the pool, so 004addd0's scan stays first-org-first without walking the
// table.
class OrgMerge {
public:
    OrgMerge(CampaignArmy& army, ReloadCounts& counts) : army_(army), counts_(counts) {
        // 004ade50 reads the leader table before 004ad6b0 runs, so this map is fixed for the merge.
        for (size_t k = 0; k < army.leaders.size(); ++k) leaderById_.emplace(army.leaders[k].id, int(k));
        for (size_t i = 0; i < army.orgs.size(); ++i) {
            orgById_.emplace(army.orgs[i].id, int(i));
            ref(int(i));
        }
    }

    void merge(const OrgRecord& n, int playerSide) {
        const auto found = orgById_.find(n.id);
        if (found == orgById_.end()) return append(n);
        const int i = found->second;
        OrgRecord& o = army_.orgs[size_t(i)];
        if (o.unitTypeId == n.unitTypeId) {
            // The update arm (4ad802..4ad8d2): this refresh set only; everything else is kept.
            ++counts_.orgUpdate;
            o.f6 = n.f6;
            o.f7 = n.f7;
            o.men = n.men;
            o.f14 = n.f14;
            o.f21 = n.f21;
            o.corpsOrgId = n.corpsOrgId;
            o.divisionOrgId = n.divisionOrgId;
            o.brigadeOrgId = n.brigadeOrgId;
            if (o.side != playerSide) o.weaponId = n.weaponId;  // 4ad8b6: g_CampaignSideFlag
        } else {
            // The replace arm (4ad7f6): the whole record from the file.
            ++counts_.orgReplace;
            unref(i);
            o = n;
            ref(i);
        }
        relinkCommander(i, n.leaderId, /*appending=*/false);
        relinkPool(i, n, int(army_.orgs.size()));
    }

private:
    struct Naming {
        int r = kNoneId;       // 004addd0's returned index: the org, 1 on a pool hit, 99999 for none
        bool flag = false;     // set for a commander or f18 hit
        int holder = kNoneId;  // the org whose pool holds the leader, on a pool hit (#192)
    };

    // The append arm (4ada1b..4adbbb). The record sits at index g_NumOrgs while its relinks run, but
    // g_NumOrgs is raised only after them, so every 004addd0 scan stops short of it.
    void append(const OrgRecord& n) {
        ++counts_.orgAppend;
        const int i = int(army_.orgs.size());
        army_.orgs.push_back(n);
        orgById_.emplace(n.id, i);
        ref(i);
        relinkCommander(i, n.leaderId, /*appending=*/true);
        relinkPool(i, n, i);
    }

    // 004ade50: the first leader with the id.
    std::optional<int> leaderById(int id) const {
        const auto it = leaderById_.find(id);
        return it == leaderById_.end() ? std::nullopt : std::optional<int>(it->second);
    }

    // 004adbf0.
    bool available(int k) const {
        const LeaderRecord& l = army_.leaders[size_t(k)];
        return !l.outOfAction && l.health > 0;
    }

    // 004addd0 over orgs [0, limit): the first org naming L; per org its commander, f18, then pool.
    Naming findNaming(int L, int limit) const {
        const auto it = namedBy_.find(L);
        if (it == namedBy_.end() || it->second.empty() || *it->second.begin() >= limit) return {};
        const int i = *it->second.begin();
        const OrgRecord& o = army_.orgs[size_t(i)];
        if (o.leaderId == L || o.u18 == L) return {i, true, kNoneId};  // 4ade27/4ade31
        return {1, false, i};  // 4ade3b: a pool hit returns the literal 1
    }

    // 004adc20 (with 004add40 for the pool slot): clears L from org r.
    void clearLeader(int L, int r) {
        if (r == kNoneId) return;
        unref(r);
        OrgRecord& o = army_.orgs[size_t(r)];
        if (o.leaderId == L) o.leaderId = kNoneId;
        if (o.u18 == L) o.u18 = kNoneId;
        if (const auto slot = std::find(o.leaderPool.begin(), o.leaderPool.end(), L); slot != o.leaderPool.end())
            *slot = kNoneId;
        ref(r);
    }

    // The commander install: +0x64 and f18 together (4ad977..4ad994, 4adafb..4adb33).
    void setCommander(int i, int L) {
        unref(i);
        army_.orgs[size_t(i)].leaderId = L;
        army_.orgs[size_t(i)].u18 = L;
        ref(i);
    }

    // §2.2's two tables. `appending` is the append arm, whose `cmp eax, ebp` (4ada8c) never holds.
    void relinkCommander(int i, int L, bool appending) {
        const std::optional<int> k = leaderById(L);
        if (!k) {
            ++counts_.cmdrNewLeader;
            return setCommander(i, L);
        }
        if (!available(*k)) {
            ++counts_.cmdrUnavailable;
            return setCommander(i, kNoneId);  // 004ad4d0 fills it later
        }
        const Naming hit = findNaming(L, appending ? i : int(army_.orgs.size()));
        if (!appending && hit.r == i) {
            ++counts_.cmdrSelf;  // also when the pool hit's literal 1 is this org's index
            return;
        }
        const bool poolHit = hit.r != kNoneId && !hit.flag;
        if (!appending && hit.r != kNoneId && hit.flag) {
            ++counts_.cmdrOtherKept;  // the update keeps the campaign's commander; a replace the file's
            return;
        }
        if (appending)
            ++(hit.r == kNoneId ? counts_.appendFree : poolHit ? counts_.appendPoolHit : counts_.appendTake);
        else
            ++(poolHit ? counts_.cmdrPoolHit : counts_.cmdrFree);
        // DEVIATION (#192): on a pool hit the original clears org 1 (004adc20(L, 1) with 004addd0's
        // literal 1), so L commands this org and stays in the holder's pool. The port clears him from
        // the holder's pool. A take (the append arm's flag-1 hit) clears his old org, as the original.
        clearLeader(L, poolHit ? hit.holder : hit.r);
        setCommander(i, L);
    }

    // §2.3: each of the file's pool slots, in slot order, is appended to org i's pool when no leader
    // has its id, or when he is available and no org (below `limit`) names him.
    void relinkPool(int i, const OrgRecord& n, int limit) {
        for (const int P : n.leaderPool) {
            if (P == kNoneId) continue;
            const std::optional<int> k = leaderById(P);
            if (k && !(available(*k) && findNaming(P, limit).r == kNoneId)) continue;
            addToPool(P, i);
        }
    }

    // 004adca0: the first free slot, or dropped. In the replace and append arms the record already
    // holds the file's pool, so this writes a second copy (the duplicate entries of §2.3).
    void addToPool(int P, int i) {
        OrgRecord& o = army_.orgs[size_t(i)];
        const auto free = std::find(o.leaderPool.begin(), o.leaderPool.end(), kNoneId);
        if (free == o.leaderPool.end()) {
            ++counts_.poolFull;
            return;
        }
        ++counts_.poolAdd;
        if (std::find(o.leaderPool.begin(), o.leaderPool.end(), P) != o.leaderPool.end()) ++counts_.poolDup;
        unref(i);
        *free = P;
        ref(i);
    }

    void ref(int i) {
        const OrgRecord& o = army_.orgs[size_t(i)];
        namedBy_[o.leaderId].insert(i);
        namedBy_[o.u18].insert(i);
        for (const int p : o.leaderPool) namedBy_[p].insert(i);
    }
    void unref(int i) {
        const OrgRecord& o = army_.orgs[size_t(i)];
        namedBy_[o.leaderId].erase(i);
        namedBy_[o.u18].erase(i);
        for (const int p : o.leaderPool) namedBy_[p].erase(i);
    }

    CampaignArmy& army_;
    ReloadCounts& counts_;
    std::unordered_map<int, int> leaderById_;
    std::unordered_map<int, int> orgById_;
    std::unordered_map<int, std::set<int>> namedBy_;
};

}  // namespace

CampaignArmy seedArmy(const Roster& roster) { return CampaignArmy{roster.orgs, roster.leaders}; }

ArmyTables loadArmyTables(const GameDataPaths& paths) {
    ArmyTables t;
    t.unitTypes = loadSpreadTable(paths.spreadDir() / "UNITTYPE.TXT");
    t.weapons = loadSpreadTable(paths.spreadDir() / "WEAPON.TXT");
    t.branches = loadBranchTable(paths.spreadDir() / "BRANCH.TXT");
    t.ranks = loadRankTable(paths.spreadDir() / "RANK.TXT");
    return t;
}

std::vector<CompactWeapon> compactWeapons(const SpreadTable&) { return {}; }

void mergeOrgs(CampaignArmy& army, const std::vector<OrgRecord>& next, int playerSide, ReloadCounts* counts) {
    ReloadCounts scratch;
    OrgMerge merge(army, counts ? *counts : scratch);
    for (const OrgRecord& n : next) merge.merge(n, playerSide);
}

void mergeLeaders(CampaignArmy& army, const std::vector<LeaderRecord>& next, ReloadCounts* counts) {
    ReloadCounts scratch;
    ReloadCounts& c = counts ? *counts : scratch;
    std::unordered_map<int, int> byId;  // first match, kept live: a repeated next-file id finds its own append
    for (size_t k = 0; k < army.leaders.size(); ++k) byId.emplace(army.leaders[k].id, int(k));
    for (const LeaderRecord& n : next) {
        const auto it = byId.find(n.id);
        if (it == byId.end()) {
            ++c.ldrAppend;
            byId.emplace(n.id, int(army.leaders.size()));
            army.leaders.push_back(n);
        } else if (army.leaders[size_t(it->second)].minted) {
            ++c.ldrReplaceMinted;
            army.leaders[size_t(it->second)] = n;  // 4ad6f9: rep movsd, the whole file record
        } else {
            ++c.ldrKept;
        }
    }
}

void fillVacancies(CampaignArmy&, const ArmyTables&, Rng&) {}

void regenerateRegiments(CampaignArmy&, const std::vector<CompactWeapon>&, Rng&) {}

void copyOrgToUnits(const CampaignArmy&, std::vector<UnitRecord>&, const std::vector<CompactWeapon>&) {}

std::vector<UnitRecord> reloadRoster(CampaignArmy&, const RosterRecords& next, int, const ArmyTables&, Rng&) {
    return next.units;
}

}  // namespace cwg2
