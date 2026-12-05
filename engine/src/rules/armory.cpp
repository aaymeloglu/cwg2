#include "rules/armory.h"

#include <array>
#include <unordered_map>

#include "rules/battle_state.h"
#include "rules/campaign_run.h"
#include "rules/campaign_writeback.h"
#include "rules/combat_basics.h"  // ceilAwaySlack
#include "rules/leader_replacement.h"

// The Armory's logic, pc_weap.c (re/export/stage42-evidence/pins-armory-logic.md, "AL"). Section
// references below are that file's.

namespace cwg2 {

namespace {

using namespace org_level;  // kCorps..kRegiment (campaign_army.h)

// [0x4ea5a0], the availability percent's scale (AL §3, bytes).
constexpr double kAvailScale = 0.01;

// The first UNITTYPE row whose ID is `id` (4ae5ab..4ae5d1's scan; 00408b70's org +0x58), or -1.
int unitTypeRow(const SpreadTable& unitTypes, int id) {
    const int col = findColumn(unitTypes, "ID");
    for (int r = 0; size_t(r) < unitTypes.rows.size(); ++r)
        if (cellIntAt(unitTypes, r, col, 0) == id) return r;
    return -1;
}

// UNITTYPE "class" (+0x2c) of an org's type row (+0x58), or -1.
int orgClass(const OrgRecord& o, const SpreadTable& unitTypes) {
    return cellIntAt(unitTypes, unitTypeRow(unitTypes, o.unitTypeId), findColumn(unitTypes, "class"), -1);
}

// A brigade the Armory lists and counts: level 2, f24 set (4ae500..4ae53d; 4ae870..4ae881).
bool foughtBrigade(const OrgRecord& o) { return o.orgLevel == kBrigade && o.f24 != 0; }

bool validWeapon(const std::vector<CompactWeapon>& weapons, int w) { return w >= 0 && size_t(w) < weapons.size(); }

// 004ae6f0 / 004ae790's inner test: per org, whether a fought brigade's ancestor `slot` (0 corps
// +0x94, 1 division +0x9c) is that org.
std::vector<bool> holdsFoughtBrigade(const std::vector<OrgRecord>& orgs,
                                     const std::vector<std::array<int, 3>>& ancestors, int slot) {
    std::vector<bool> holds(orgs.size());
    for (size_t j = 0; j < orgs.size(); ++j)
        if (const int a = ancestors[j][size_t(slot)]; foughtBrigade(orgs[j]) && a >= 0) holds[size_t(a)] = true;
    return holds;
}

// W[org.+0x60].+0x70. Port bound: an org whose f4 names no weapon row (TUTOR1.ORG's nine id-152
// rows) has no +0x60 to read; its current weapon costs 0 here.
int currentCost(const OrgRecord& brigade, const std::vector<CompactWeapon>& weapons) {
    const int cur = armoryCurrentWeapon(brigade, weapons);
    return validWeapon(weapons, cur) ? weapons[size_t(cur)].cost : 0;
}

}  // namespace

void armoryFightMarks(std::vector<OrgRecord>& orgs, const std::vector<int>& unitOrgIdx, int scenarioLevel) {
    // 004ae240 (bytes 4ae2a0..4ae3b4): every org's +0xe4 zeroed, then one mark per unit in the table.
    for (OrgRecord& o : orgs) o.f24 = 0;
    const std::vector<std::array<int, 3>> ancestors = orgAncestorIndices(orgs);
    const auto valid = [&orgs](int j) { return j >= 0 && size_t(j) < orgs.size(); };
    for (const int j : unitOrgIdx) {
        if (!valid(j)) continue;  // the original has no bounds test; the port skips an unresolved org
        if (scenarioLevel == kBrigadeScale) {
            orgs[size_t(j)].f24 = 1;
        } else if (orgs[size_t(j)].orgLevel == kRegiment && valid(ancestors[size_t(j)][2])) {
            orgs[size_t(ancestors[size_t(j)][2])].f24 = 1;  // org[org.+0xa4], the regiment's brigade
        }
    }
}

std::vector<int> armoryStock(const std::vector<OrgRecord>& orgs, const std::vector<CompactWeapon>& weapons,
                             const SpreadTable& unitTypes, int side, int yearIndex) {
    std::vector<int> stock(weapons.size(), 0);  // 4ae552: calloc(g_NumWeapons, 4)
    // The original asserts 0 <= y < 5 (4ae487); the port lists nothing outside it.
    if (yearIndex < 0 || yearIndex >= 5) return stock;
    // count[t] by unit-type row, over the side's fought brigades in table order (4ae500..4ae53d).
    // Port bound: an org type that resolves nowhere has no +0x58 row to count under; none is shipped.
    std::unordered_map<int, int> count;
    for (const OrgRecord& o : orgs)
        if (foughtBrigade(o) && o.side == side)
            if (const int t = unitTypeRow(unitTypes, o.unitTypeId); t >= 0) ++count[t];
    for (size_t i = 0; i < weapons.size(); ++i) {
        const CompactWeapon& w = weapons[i];
        if (w.side != side) continue;
        // When no row has the weapon's UnitType, the original indexes count[] by the id itself
        // (4ae5ab..4ae5d1); every shipped weapon's type resolves, so that read never happens. The
        // port finds no row and stocks 0.
        const auto it = count.find(unitTypeRow(unitTypes, w.unitTypeId));
        const int n = it == count.end() ? 0 : it->second;
        // 00475280, a ceiling: capture 47's 13 brigades x 70% = 9.1 shows "Avail: 10" (AL §3, §12).
        stock[i] = ceilAwaySlack(n * w.avail[size_t(yearIndex)] * kAvailScale);
    }
    return stock;
}

std::vector<int> armoryCorps(const std::vector<OrgRecord>& orgs, int side) {
    // 004ae6f0 (decomp): the side's corps with a fought brigade whose +0x94 is the corps.
    const std::vector<bool> hasBrigade = holdsFoughtBrigade(orgs, orgAncestorIndices(orgs), 0);
    std::vector<int> out;
    for (size_t i = 0; i < orgs.size(); ++i)
        if (orgs[i].side == side && orgs[i].orgLevel == kCorps && hasBrigade[i]) out.push_back(int(i));
    return out;
}

std::vector<int> armoryDivisions(const std::vector<OrgRecord>& orgs, int corpsIdx) {
    // 004ae790 (decomp): the corps' divisions (+0x94) with a fought brigade whose +0x9c is the
    // division. No side test: the corps already has one.
    const std::vector<std::array<int, 3>> ancestors = orgAncestorIndices(orgs);
    const std::vector<bool> hasBrigade = holdsFoughtBrigade(orgs, ancestors, 1);
    std::vector<int> out;
    for (size_t i = 0; i < orgs.size(); ++i)
        if (orgs[i].orgLevel == kDivision && ancestors[i][0] == corpsIdx && hasBrigade[i]) out.push_back(int(i));
    return out;
}

std::vector<int> armoryBrigades(const std::vector<OrgRecord>& orgs, const SpreadTable& unitTypes, int side,
                                int divisionIdx, ArmoryFilter filter) {
    // 004ae830 (bytes 4ae830..4ae925): the side's fought brigades, then by mode (jump table 0x4ae928):
    // 0 the division's (+0x9c); 1 infantry, class 1; 2 cavalry, class 5; 3 specialist, class 3;
    // 4 artillery, class 7 (the type row's +0x2c). A mode above 4 takes every brigade (4ae88a ja);
    // the screen never passes one.
    const std::vector<std::array<int, 3>> ancestors =
        filter == ArmoryFilter::kChain ? orgAncestorIndices(orgs) : std::vector<std::array<int, 3>>{};
    const auto keeps = [&](size_t i) {
        switch (filter) {
            case ArmoryFilter::kChain: return ancestors[i][1] == divisionIdx;
            case ArmoryFilter::kInfantry: return orgClass(orgs[i], unitTypes) == 1;
            case ArmoryFilter::kCavalry: return orgClass(orgs[i], unitTypes) == 5;
            case ArmoryFilter::kSpecialist: return orgClass(orgs[i], unitTypes) == 3;
            case ArmoryFilter::kArtillery: return orgClass(orgs[i], unitTypes) == 7;
        }
        return true;
    };
    std::vector<int> out;
    for (size_t i = 0; i < orgs.size(); ++i)
        if (orgs[i].side == side && foughtBrigade(orgs[i]) && keeps(i)) out.push_back(int(i));
    return out;
}

int armoryCurrentWeapon(const OrgRecord& brigade, const std::vector<CompactWeapon>& weapons) {
    // +0x60: 00408b70's weapon join by f4, first match. Every duplicated weapon id is an HQ weapon
    // with no availability, and no level-2 org has an HQ type, so the original's stored row equals
    // this at every Armory read (AL §5.2, corpus).
    return firstWeaponRowById(weapons, brigade.weaponId);
}

std::vector<int> armoryCards(const OrgRecord& brigade, const std::vector<int>& stock,
                             const std::vector<CompactWeapon>& weapons) {
    // 004cde90 / 004ce1f0 (decomp): compact order; the brigade's type id (+0x54) and side, with stock,
    // or its current weapon even at stock 0.
    const int cur = armoryCurrentWeapon(brigade, weapons);
    std::vector<int> out;
    for (size_t i = 0; i < weapons.size(); ++i) {
        const CompactWeapon& w = weapons[i];
        const bool inStock = i < stock.size() && stock[i] != 0;
        if ((w.unitTypeId == brigade.unitTypeId && w.side == brigade.side && inStock) || int(i) == cur)
            out.push_back(int(i));
    }
    return out;
}

int armoryTradeIn(const OrgRecord& brigade, int newWeapon, const std::vector<CompactWeapon>& weapons) {
    // 004ae690 (bytes 4ae690..4ae6e6): (W[org.+0x60].+0x70 - W[new].+0x70) x org.+0x88.
    if (!validWeapon(weapons, newWeapon)) return 0;  // port bound: the screen passes a card's weapon
    return (currentCost(brigade, weapons) - weapons[size_t(newWeapon)].cost) * brigade.men;
}

int armoryFullSupplyCost(const OrgRecord& brigade, int weapon, const std::vector<CompactWeapon>& weapons) {
    // 004ae650 (bytes 4ae650..4ae686): org.+0x88 x W[w].+0x6c, with the selected card's weapon.
    if (!validWeapon(weapons, weapon)) return 0;  // port bound, as armoryTradeIn
    return brigade.men * weapons[size_t(weapon)].bulletCost;
}

ArmoryPurchase armoryPurchase(OrgRecord& brigade, int newWeapon, std::vector<int>& stock, int& money,
                              const std::vector<CompactWeapon>& weapons, bool midBattle) {
    // 004cf560 (bytes 4cf560..4cf6c2). Step 1, 0 <= sel < cardCount, is the screen's: it passes a
    // card's weapon and the stock armoryStock built. An invalid card or a stock of another size is
    // unreachable from the screen; the original's step 1 returns silently there, and the port bound
    // refuses it as unaffordable, writing nothing.
    if (midBattle) return ArmoryPurchase::kRefusedMidBattle;  // [0x4fe538]: message 681
    if (!validWeapon(weapons, newWeapon) || stock.size() != weapons.size()) return ArmoryPurchase::kRefusedFunds;
    const int t = armoryTradeIn(brigade, newWeapon, weapons);
    if (money + t < 0) return ArmoryPurchase::kRefusedFunds;  // `jns`: message 220; exactly 0 is allowed
    money += t;
    const int old = armoryCurrentWeapon(brigade, weapons);
    // org +0x60 := the card, +0x5c := its id. The port stores only the id; resolveOrgWeapons
    // re-derives the row (AL §5.2, plan ruling 6).
    brigade.weaponId = weapons[size_t(newWeapon)].id;
    // No stock test: the card list admits only stock != 0 or the current weapon, so the stock never
    // goes below 0, and buying the current weapon nets to the same count. Port bound: an
    // unresolved current weapon has no row to return the stock to.
    if (validWeapon(weapons, old)) ++stock[size_t(old)];
    --stock[size_t(newWeapon)];
    return ArmoryPurchase::kDone;
}

bool armoryCanDismiss(const CampaignRun& run, int orgIdx, bool midBattle) {
    // 004ce9d0 / 004cea30 / 004cea90 (decomp): false mid-battle ([0x4fe538]) or with no delta table,
    // else delta[org].+8 == 0. The port's table is run.report.orgDeltas, live with the parked battle;
    // a row it has not grown to yet reads 0, as the original's calloc. An org of -1 (an empty list)
    // would read delta[-1] in the original, unreachable after a battle the player fought: refused.
    if (midBattle || !run.endedBattle) return false;
    if (orgIdx < 0 || size_t(orgIdx) >= run.army.orgs.size() || size_t(orgIdx) >= run.endedBattle->state.orgs.size())
        return false;
    return size_t(orgIdx) >= run.report.orgDeltas.size() || !run.report.orgDeltas[size_t(orgIdx)].dismissed;
}

bool armoryDismiss(CampaignRun& run, int orgIdx) {
    // 004cea00 / 004cea60 / 004ceac0 (decomp): the gate again, 00462e60(org, -1), delta[org].+8 := 1.
    if (!armoryCanDismiss(run, orgIdx, /*midBattle=*/false)) return false;
    EndedBattle& ended = *run.endedBattle;
    // Plan ruling 3: the chain runs on the parked state (the ended battle's units still present, the
    // post-hospital posts, growth's u6..u8 mirrored by growEndedBattle), drawing a mint's rand()%20
    // from its Rng (AL §6.3); the dismissed commander is not written, and stays in f18 (AL §6.2).
    // The incumbent is never re-picked: no pool holds a commander (corpus), tier 2 skips a leader
    // whose home org is this org, tier 5 skips a referenced leader, and a mint is a new row.
    fillOrgCommand(ended.state, orgIdx, ended.rng, /*writeF18=*/false);
    // The fold writes only the posts that moved, the leaders whole (equal to growth's) and the mints.
    foldBattleIntoArmy(run.army, ended.state);
    if (run.report.orgDeltas.size() < run.army.orgs.size()) run.report.orgDeltas.resize(run.army.orgs.size());
    run.report.orgDeltas[size_t(orgIdx)].dismissed = true;
    // The ratings box indexes the leader deltas by leader row, so a mint gets its (zero) row.
    if (run.report.leaderDeltas.size() < run.army.leaders.size())
        run.report.leaderDeltas.resize(run.army.leaders.size());
    return true;
}

}  // namespace cwg2
