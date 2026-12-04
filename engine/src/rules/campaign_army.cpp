#include "rules/campaign_army.h"

#include <algorithm>
#include <optional>
#include <set>
#include <unordered_map>

#include "assets/parse_util.h"
#include "rules/battle_state.h"
#include "rules/combat_basics.h"  // roundHalfAway
#include "rules/leader_replacement.h"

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

std::vector<CompactWeapon> compactWeapons(const SpreadTable& weapons) {
    const int id = findColumn(weapons, "ID"), side = findColumn(weapons, "Side");
    const int type = findColumn(weapons, "UnitType"), supply = findColumn(weapons, "Full Supply");
    std::vector<CompactWeapon> out;
    for (size_t r = 0; r < weapons.rows.size(); ++r) {
        if (!legendGatedRowKey(weapons.rows[r], 10000)) continue;  // 00406960: atoi 1..9999
        const int row = int(r);
        out.push_back({cellIntAt(weapons, row, id, 0), cellIntAt(weapons, row, side, 0),
                       cellIntAt(weapons, row, type, 0), cellIntAt(weapons, row, supply, 0)});
    }
    return out;
}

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

LeaderRecord mintedLeaderRecord(const LeaderState& minted) {
    LeaderRecord l;
    l.id = minted.id;
    l.name = minted.name;
    l.side = minted.side;
    l.branchId = minted.branchId;
    l.rankId = minted.rankId;
    l.u6 = minted.u6;
    l.u7 = minted.u7;
    l.u8 = minted.u8;
    l.f9 = 99;
    l.f13 = 0;
    l.health = minted.health;
    l.outOfAction = minted.outOfAction;
    l.woundedThisBattle = minted.woundedThisBattle;
    l.minted = minted.minted;
    l.commandId = minted.homeOrgId;
    return l;
}

void fillVacancies(CampaignArmy& army, const ArmyTables& tables, Rng& rng) {
    // The fill runs after `g_NumUnits = 0` (4aa904), so the transient state has no units.
    ScenarioSet set;
    set.roster = resolveRoster({}, army.leaders, army.orgs, tables.unitTypes, tables.weapons);
    set.branches = tables.branches;
    set.ranks = tables.ranks;
    const BattleState before = buildBattleState(set);
    BattleState state = before;
    // 004ad4d0 tests the id (+0x64 == 99999). A commander id that names no leader row also resolves
    // to -1 here but is not vacant; a fill never clears a post it does not refill.
    for (size_t i = 0; i < state.orgs.size(); ++i) {
        const bool vacantId = army.orgs[i].leaderId == kNoneId;
        if (state.orgs[i].commanderIdx < 0 && (vacantId || before.orgs[i].commanderIdx >= 0))
            fillOrgCommand(state, int(i), rng);  // a tier-2 refill fills a later org inside it
    }

    // Fold back what the fill wrote: an index that changed becomes its leader's id (99999 for -1).
    const auto idOf = [&state](int idx) { return idx < 0 ? kNoneId : state.leaders[size_t(idx)].id; };
    for (size_t i = 0; i < army.orgs.size(); ++i) {
        const OrgState& was = before.orgs[i];
        const OrgState& now = state.orgs[i];
        OrgRecord& o = army.orgs[i];
        if (now.commanderIdx != was.commanderIdx) o.leaderId = idOf(now.commanderIdx);
        if (now.u18LeaderIdx != was.u18LeaderIdx) o.u18 = idOf(now.u18LeaderIdx);
        for (size_t k = 0; k < o.leaderPool.size(); ++k)
            if (now.poolIdx[k] != was.poolIdx[k]) o.leaderPool[k] = idOf(now.poolIdx[k]);
    }
    for (size_t k = 0; k < army.leaders.size(); ++k)
        if (state.leaders[k].homeOrgId != before.leaders[k].homeOrgId) army.leaders[k].commandId = state.leaders[k].homeOrgId;
    for (size_t k = army.leaders.size(); k < state.leaders.size(); ++k)
        army.leaders.push_back(mintedLeaderRecord(state.leaders[k]));
}

std::vector<int> resolveOrgWeapons(const CampaignArmy& army, const std::vector<CompactWeapon>& weapons) {
    std::unordered_map<int, int> firstRow;
    for (size_t w = 0; w < weapons.size(); ++w) firstRow.emplace(weapons[w].id, int(w));
    std::vector<int> out;
    out.reserve(army.orgs.size());
    for (const OrgRecord& o : army.orgs) {
        const auto it = firstRow.find(o.weaponId);
        out.push_back(it == firstRow.end() ? -1 : it->second);
    }
    return out;
}

std::vector<int> regenerateRegiments(CampaignArmy& army, const std::vector<CompactWeapon>& weapons,
                                     std::vector<int>& orgWeapons, Rng& rng, ReloadCounts* counts) {
    ReloadCounts scratch;
    ReloadCounts& c = counts ? *counts : scratch;
    std::vector<OrgRecord>& orgs = army.orgs;
    // 00408b70's +0xa4: the LAST org whose id is f17 (no break). An unresolved f17 keeps the
    // original's previous index; the port counts it under no brigade (corpus: never on a regiment,
    // pins-reload §10).
    std::unordered_map<int, int> lastById;
    for (size_t j = 0; j < orgs.size(); ++j) lastById[orgs[j].id] = int(j);
    // 0046c0f0's n per brigade index, and 4ace28's collected list per brigade id (+0xa0 == id, no
    // level test), both in table order. Regeneration writes no id, level or f17, so both hold for
    // the whole pass.
    std::unordered_map<int, int> regimentCount;
    std::unordered_map<int, std::vector<int>> collected;
    for (size_t j = 0; j < orgs.size(); ++j) {
        if (const auto it = lastById.find(orgs[j].brigadeOrgId); it != lastById.end() && orgs[j].orgLevel == 3)
            ++regimentCount[it->second];
        collected[orgs[j].brigadeOrgId].push_back(int(j));
    }

    std::vector<int> regenerated;
    for (size_t p = 0; p < orgs.size(); ++p) {
        if (orgs[p].orgLevel != 2) continue;  // 004acd00
        ++c.brigades;
        const OrgRecord b = orgs[p];
        const int bWeapon = orgWeapons[p];
        const int n = regimentCount[int(p)];
        if (n == 0) {
            ++c.brigN0;
            continue;
        }
        std::vector<int> regiments;
        for (const int j : collected[b.id])
            if (j != int(p)) regiments.push_back(j);
        // The original asserts 0x44a here; the port walks the first n when there are that many and
        // skips the brigade otherwise. No shipped transition reaches it (pins-reload §10).
        if (int(regiments.size()) != n) ++c.assert44a;
        if (int(regiments.size()) < n) continue;
        regiments.resize(size_t(n));

        if (n == 1) {
            // 4ace6e..4acf29: a straight copy, f8 := 99, no draws.
            ++c.brigN1;
            OrgRecord& r = orgs[size_t(regiments[0])];
            r.f6 = b.f6;
            r.f7 = b.f7;
            r.f9 = b.f9;
            r.f10 = b.f10;
            r.f11 = b.f11;
            r.men = b.men;
            r.f14 = b.f14;
            r.unitTypeId = b.unitTypeId;
            r.weaponId = b.weaponId;
            orgWeapons[size_t(regiments[0])] = bWeapon;
            r.f8 = 99;
            regenerated.push_back(regiments[0]);
            continue;
        }

        ++c.brigN2plus;
        // The four spreads are indexed by the brigade's side (4acd46..4acda1, 4acde7). A side other
        // than 0/1 would read past them; never shipped (pins-reload §5 item 9), so the port skips it.
        const int s = b.side;
        if (s != 0 && s != 1) continue;
        c.draws += 6 * n - 1;
        constexpr int kWeaponSpread[2] = {2, 1};
        constexpr int kStatSpread[2] = {10, 5};  // f6, f7
        constexpr int kRatingSpread[2] = {4, 2};  // f9, f10
        constexpr double kMenFraction[2] = {0.5, 0.25};
        // 004ad320: once a running sum exists, the next value moves toward the base: up when the
        // running mean is at or below it, else down. Otherwise symmetric about the base.
        const auto draw = [&rng](int base, int i, int spread, int sum) {
            if (sum != 0 && i != 0) {
                const int sign = roundHalfAway(double(sum) / i) <= base ? 1 : -1;
                // rand() % 0 is the original's integer divide by zero (a zero men spread with n >= 3,
                // pins-reload §5 item 9); never shipped. The port keeps the base and draws nothing.
                if (spread == 0) return base;
                return base + sign * rng.roll(0, spread - 1);
            }
            return rng.roll(base - spread, base + spread);
        };
        const int menShare = roundHalfAway(double(b.men) / n);
        const int menSpread = roundHalfAway(double(b.men) / n * kMenFraction[s]);  // 4ad1d7..4ad207
        int s6 = 0, s7 = 0, s9 = 0, s10 = 0, sMen = 0;
        for (int i = 0; i < n; ++i) {
            const int j = regiments[size_t(i)];
            OrgRecord& r = orgs[size_t(j)];
            r.unitTypeId = b.unitTypeId;
            // The sums take each value before its clamp (4acfea..4ad06b).
            r.f6 = draw(b.f6, i, kStatSpread[s], s6);
            s6 += r.f6;
            r.f7 = draw(b.f7, i, kStatSpread[s], s7);
            s7 += r.f7;
            r.f9 = draw(b.f9, i, kRatingSpread[s], s9);
            s9 += r.f9;
            r.f10 = draw(b.f10, i, kRatingSpread[s], s10);
            s10 += r.f10;
            for (int* v : {&r.f6, &r.f7, &r.f9, &r.f10}) *v = std::clamp(*v, 1, 99);
            // The weapon row: always the symmetric draw (sum 0). It is kept only inside the table, not
            // row 0, and of the brigade's unit type (4ad123..4ad168); index 0 can never be drawn.
            const int w = draw(std::max(bWeapon, 0), i, kWeaponSpread[s], 0);
            if (w > 0 && w < int(weapons.size()) && weapons[size_t(w)].unitTypeId == b.unitTypeId) {
                orgWeapons[size_t(j)] = w;
                r.weaponId = weapons[size_t(w)].id;
            } else {
                orgWeapons[size_t(j)] = bWeapon;
                r.weaponId = b.weaponId;
            }
            r.f11 = b.f11;  // capped at the regiment's weapon's Full Supply (4ad188..4ad1c5)
            if (const int wr = orgWeapons[size_t(j)]; wr >= 0) r.f11 = std::min(r.f11, weapons[size_t(wr)].fullSupply);
            // Men: the last regiment takes the remainder and draws nothing.
            r.men = (n - i == 1) ? b.men - sMen : draw(menShare, i, menSpread, sMen);
            sMen += r.men;
            // fild/fidiv/fimul (4ad286..4ad2c9) on f13 before its clamp. b.f13 == 0 divides by zero in
            // the original (never shipped); the port's f14 then takes the clamp below.
            r.f14 = b.men != 0 ? roundHalfAway(double(b.f14) / b.men * r.men) : 0;
            r.men = std::max(r.men, 1);
            r.f14 = std::max(r.f14, 1);
            regenerated.push_back(j);  // f8 is not written for n >= 2
        }
    }
    return regenerated;
}

void copyOrgToUnits(const CampaignArmy& army, const std::vector<int>& orgWeapons, std::vector<UnitRecord>& units,
                    const std::vector<CompactWeapon>& weapons, ReloadCounts* counts) {
    ReloadCounts scratch;
    ReloadCounts& c = counts ? *counts : scratch;
    // The unit's org +0x08: 00408b70's unit join, the LAST org with the id (no break).
    std::unordered_map<int, int> lastById;
    for (size_t j = 0; j < army.orgs.size(); ++j) lastById[army.orgs[j].id] = int(j);
    for (UnitRecord& u : units) {
        ++c.units;
        const auto it = lastById.find(u.orgNodeId);
        if (it == lastById.end()) {
            ++c.assert4b5;  // the original asserts 0x4b5; never shipped (pins-reload §10). Left as loaded.
            continue;
        }
        const OrgRecord& o = army.orgs[size_t(it->second)];
        if (o.orgLevel == 3) ++c.unitsOnLevel3;
        u.weaponId = o.weaponId;
        u.leaderId = o.leaderId;
        u.u7 = o.f6;
        u.u8 = o.f7;
        u.stat10 = o.f9;
        u.stat11 = o.f10;
        // +0x9c = W[unit +0x68].+0x68 with unit +0x68 = org +0x60. An org whose weapon resolves nowhere
        // has no row to read; the unit keeps its .UDT supply.
        if (const int w = orgWeapons[size_t(it->second)]; w >= 0) u.supply = weapons[size_t(w)].fullSupply;
    }
}

std::vector<UnitRecord> reloadRoster(CampaignArmy& army, const RosterRecords& next, int playerSide,
                                     const ArmyTables& tables, Rng& rng) {
    // 004aa7d0's call list (§1): the org merge, then the leader merge (so the org relinks read the
    // leader table before it), the vacancy fill with no units, the next .UDT, regeneration and the
    // org->unit copy. The resolves and file reads between them draw nothing (§12 item 1).
    mergeOrgs(army, next.orgs, playerSide);
    mergeLeaders(army, next.leaders);
    fillVacancies(army, tables, rng);
    std::vector<UnitRecord> units = next.units;
    const std::vector<CompactWeapon> weapons = compactWeapons(tables.weapons);
    std::vector<int> orgWeapons = resolveOrgWeapons(army, weapons);
    regenerateRegiments(army, weapons, orgWeapons, rng);
    copyOrgToUnits(army, orgWeapons, units, weapons);
    return units;
}

}  // namespace cwg2
