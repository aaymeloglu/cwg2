#include "rules/campaign_interlude.h"

#include <algorithm>
#include <initializer_list>
#include <optional>
#include <stdexcept>
#include <unordered_set>
#include <utility>
#include <vector>

#include "rules/leader_replacement.h"  // fillOrgCommand, leaderOrgIdx, orgHasUnit, lastLeaderRowWithId
#include "rules/org_chart.h"           // firstOrgWithId, validOrg

// 004ab480, the between-battles leader pass (re/export/stage40-evidence/pins-interlude.md §2).
// Section references below are that file's.

namespace cwg2 {

namespace {

// The report's RT_STRING resources (Cwg2.exe; text via re/export/stage38-evidence/rsrc_string.py),
// loaded into g_ResourceStringCache (0x5e0ab0). The %s/%d slots are filled in order by fill().
constexpr const char* kStrDiedInCombat = "Died in Combat";                     // 619
constexpr const char* kStrHealthHeader = "Name\tHealth\tCondition\n\n";        // 620
constexpr const char* kStrDiedInHospital = "Died in Hospital";                 // 621
constexpr const char* kStrRetired = "Retired From Active Duty";                // 622
constexpr const char* kStrCriticalWorse = "Critical and Deteriorating";        // 623
constexpr const char* kStrCriticalStable = "Critical, but Stable";             // 624
constexpr const char* kStrSeriousWorse = "Serious and Deteriorating";          // 625
constexpr const char* kStrSeriousBetter = "Serious but Improving";             // 626
constexpr const char* kStrFurlough = "Granted Furlough";                       // 627
constexpr const char* kStrRecovered = "Fully Recovered";                       // 628
constexpr const char* kStrPromotions = "Promotions\n";                         // 629
constexpr const char* kStrReturns =                                            // 632
    "%s %s has fully recovered and will return to active duty.  The temporary commander of %s, %s %s, "
    "will return to his former post.\n\n";
constexpr const char* kStrTemporaryCommand =  // 633
    "%s %s has temporarily assumed command of %s due to the hospitalization of %s %s.\n\n";
constexpr const char* kStrMortalWound =  // 634
    "\n%s %s of %s suffered a mortal wound while courageously leading his troops in battle.\n";
constexpr const char* kStrPerished =  // 636
    "\n%s %s of %s, after a valiant struggle, perished in a field hospital, having finally succumbed to the "
    "horrible wounds he received in combat.\n";
constexpr const char* kStrAmputation =  // 637
    "\n%s %s of %s, fortunate to have survived the amputation of his leg, has retired from active service.\n";
constexpr const char* kStrHospitalised =  // 638
    "\n%s %s of %s had to be hospitalized due to the severity of the wounds that he suffered in combat.\n";
constexpr const char* kStrTemporarilyLed = "While recovering, %s will be temporarily led by %s %s.\n\n";  // 639
constexpr const char* kStrRenamed =  // 640
    "%s %s has been transferred to take command of %s, which will now be known as %s.\n\n";
constexpr const char* kStrNowLedBy = "His unit is now led by %s %s.\n";            // 648
constexpr const char* kStrPromotionColumns = "Name\tUnit\tPromoted To\n\n";        // 699
constexpr const char* kStrReplacementsHeader = "\n\n\tReplacements\n\n";           // 700
constexpr const char* kStrThe = "the ";                                            // 701

// The format strings in the image: "%s\t%d\t%s\n" (4fb964, 004acac0) and "%s\t%s\t%s\n" (4fb8f4).
constexpr const char* kFmtHealthRow = "%s\t%d\t%s\n";
constexpr const char* kFmtPromotionRow = "%s\t%s\t%s\n";

// 004ab480's 0x27 strncpy into org +0x04 (4ac441).
constexpr size_t kOrgNameCopy = 0x27;
// 004acc40: below this health the leader is wounded (+0x94) and, if not yet, out (+0x90): 4acc9a/4accba.
constexpr int kHospitalThreshold = 61;

// sprintf with %s and %d slots only, each taking the next argument as text.
std::string fill(const char* fmt, std::initializer_list<std::string> args) {
    std::string out;
    auto arg = args.begin();
    for (const char* p = fmt; *p; ++p) {
        if (p[0] == '%' && (p[1] == 's' || p[1] == 'd')) {
            if (arg == args.end()) throw std::logic_error("hospital report: too few arguments");
            out += *arg++;
            ++p;
            continue;
        }
        out += *p;
    }
    return out;
}

// A leader slot "names" a leader id when it resolves to a row holding that id: the original
// compares the slot's id (org +0x64/+0xa8) with the leader's +0x00.
bool slotHoldsId(const BattleState& s, int slotIdx, int id) {
    return validLeader(s, slotIdx) && s.leaders[size_t(slotIdx)].id == id;
}

}  // namespace

// Leader +0x9c at the interlude: the resolver's final pass (00408b70, decomp) flags the commander
// (+0x68) of every org a unit's f22 (+0xc4) names. Read the live attachments, including 0044d610.
// Port bound: the original keeps the value of its last resolve, so a unit deleted after it
// (0046c670 does not resolve) still flags its commander there; the port reads the units still in
// the battle, as orgHasUnit does.
std::vector<bool> attachedCommanders(const BattleState& s) {
    std::vector<bool> flag(s.leaders.size());
    for (const BattleUnit& u : s.rosterRecords()) {
        if (s.removedFromRoster(u) || !validOrg(s, u.attachedOrgIdx)) continue;
        const int c = s.orgs[size_t(u.attachedOrgIdx)].commanderIdx;
        if (validLeader(s, c)) flag[size_t(c)] = true;
    }
    return flag;
}

namespace {

class HospitalPass {
public:
    HospitalPass(BattleState& s, const CampaignArmy& army, const InterludeInputs& in, Rng& rng)
        : s_(s), army_(army), in_(in), rng_(rng) {}

    InterludeReport run() {
        healRolls();
        healthTable();
        promotions();
        startSection();  // §2.5-§2.8 share one "Replacements" header per side (2.1)
        returnsToDuty();
        temporaryCommands();
        deathsAndRetirements();
        newHospitalisations();
        for (LeaderState& l : s_.leaders) l.woundedThisBattle = false;  // 4ac72c..4ac747
        // The delta tables by army index, mints included (#202; pins-gaps §1.3). No org row is written
        // here: 004aae70 is growth's.
        leaderDeltas_.resize(s_.leaders.size());
        return InterludeReport{text_, std::move(leaderDeltas_), std::vector<OrgDelta>(s_.orgs.size())};
    }

private:
    BattleState& s_;
    const CampaignArmy& army_;
    const InterludeInputs& in_;
    Rng& rng_;
    std::array<std::string, 2> text_;
    std::array<bool, 2> headerPending_{true, true};
    // The leader delta table [0x516da0] (2.1), zeroed at the pass's start (4ab4ba..4ab4e7). The pass
    // writes +0 the heal delta and +0x10 "newly hospitalised" (004acc40) and +4/+8/+0xc the
    // promotion's stat gains (004ac990); growth adds to it afterwards. It grows with the mints the
    // fills append.
    std::vector<LeaderDelta> leaderDeltas_;

    // --- reading the tables ------------------------------------------------------------------

    LeaderState& leader(int i) { return s_.leaders[size_t(i)]; }
    OrgState& org(int o) { return s_.orgs[size_t(o)]; }
    int healDelta(int i) const { return size_t(i) < leaderDeltas_.size() ? leaderDeltas_[size_t(i)].heal : 0; }
    bool newlyOut(int i) const { return size_t(i) < leaderDeltas_.size() && leaderDeltas_[size_t(i)].newlyOut; }
    LeaderDelta& delta(int i) {
        if (size_t(i) >= leaderDeltas_.size()) leaderDeltas_.resize(size_t(i) + 1);
        return leaderDeltas_[size_t(i)];
    }

    // Leader +0x04: a panel edit (including blank), a mint's built name or the army record.
    std::string name(int i) const {
        const LeaderState& l = s_.leaders[size_t(i)];
        if (l.renamed || !l.name.empty() || size_t(i) >= army_.leaders.size()) return l.name;
        return army_.leaders[size_t(i)].name;
    }
    // RANK +0x04 of the leader's rank index (+0x64). The original's name keeps the line's trailing
    // "\r" (docs/formats/branch-rank.md), which the report screen does not draw; the port's reader
    // strips it.
    std::string rankName(int i) const {
        const int r = s_.leaders[size_t(i)].rankIdx;
        if (r < 0 || size_t(r) >= in_.ranks.rows.size() || in_.ranks.rows[size_t(r)].raw.size() < 2) return "";
        return in_.ranks.rows[size_t(r)].raw[1];
    }
    int branchRow(int i) const { return in_.branches.indexOfId(s_.leaders[size_t(i)].branchId); }
    // org' in the sentences: the name for a level-2 org (4aba18), else 701 "the " + the name.
    std::string orgPhrase(int o) const {
        const OrgState& g = s_.orgs[size_t(o)];
        return g.level == 2 ? g.name : kStrThe + g.name;
    }

    // --- writing the report ------------------------------------------------------------------

    // The original writes leader i's lines to the file of side +0x54 (2.1). Port bound: a side
    // other than 0/1 indexes past the two FILE pointers there; here its lines are dropped.
    void write(int side, const std::string& text) {
        if (validSide(side)) text_[size_t(side)] += text;
    }
    void startSection() { headerPending_ = {true, true}; }
    void header(int side, const std::string& text) {
        if (!validSide(side) || !headerPending_[size_t(side)]) return;
        headerPending_[size_t(side)] = false;
        write(side, text);
    }

    // --- 2.2: heal rolls (4ab59f..4ab5d3, 004acc40) -------------------------------------------

    void healRolls() {
        for (int i = 0; size_t(i) < s_.leaders.size(); ++i) {  // g_NumLeaders re-read: mints join
            const int h = leader(i).health;
            if (h == 99 || h <= 0) continue;  // 4ab5b4..4ab5bb
            int d = rng_.roll(0, 99) - 25;    // 4acc43..4acc54
            if (h + d > 99)
                d = 99 - h;
            else if (h + d < 0)
                d = -h;
            delta(i).heal = d;
            leader(i).health = h + d;
            if (leader(i).health < kHospitalThreshold) leader(i).woundedThisBattle = true;
            if (!leader(i).outOfAction && leader(i).health < kHospitalThreshold) {
                leader(i).outOfAction = true;
                delta(i).newlyOut = true;
                // 004ad5b0(+0x88) with no check (pins-interlude §11 draft 4: a wounded pool leader
                // refills the pool's org). Port bound: an unresolved +0x88 fills nothing. The healthy
                // commander this displaces, if he was the org's f18, is left f18 only; the next reload frees him
                // (DEVIATION #201). A displaced commander who was not its f18 is simply free.
                fillOrgCommand(s_, leaderOrgIdx(s_, i), rng_);
            }
        }
    }

    // --- 2.3: Name / Health / Condition (4ab5d5..4ab675, 004acac0) ----------------------------

    // 004acac0's ladder, in its order (bytes 4acac0..4acc3a).
    const char* condition(int i) const {
        const LeaderState& l = s_.leaders[size_t(i)];
        const int h = l.health;
        const bool worse = healDelta(i) < 0;
        if (h < 1) return l.outOfAction ? kStrDiedInHospital : kStrDiedInCombat;
        if (h < 20) return kStrRetired;
        if (h < 50) return worse ? kStrCriticalWorse : kStrCriticalStable;
        if (h < 75 && l.outOfAction) return worse ? kStrSeriousWorse : kStrSeriousBetter;
        if (h < 99 && l.outOfAction) return kStrFurlough;
        if (h == 99 && l.outOfAction) return kStrRecovered;
        return nullptr;
    }

    void healthTable() {
        startSection();
        for (int i = 0; size_t(i) < s_.leaders.size(); ++i) {
            const LeaderState& l = leader(i);
            if (l.health <= 0 && !l.woundedThisBattle) continue;
            header(l.side, kStrHealthHeader);
            if (const char* c = condition(i))
                write(l.side, fill(kFmtHealthRow, {name(i), std::to_string(l.health), c}));
        }
    }

    // --- 2.4: promotions (4ab67b..4ab914, 004ac990) -------------------------------------------

    // 004ac990: one step toward the BRANCH target rank of the level of L's own org (+0x88), read
    // at L's side and branch row, then nine rand()%3 stat gains. Port bounds: an unresolved +0x88
    // org, branch row or side promotes nothing (the original reads past the tables); an
    // unresolved target rank reads index 0, the zero 004a11e0 leaves (ledger S15-C6).
    bool promote(int L) {
        const int home = leaderOrgIdx(s_, L);
        const int row = branchRow(L);
        const int side = leader(L).side;
        if (!validOrg(s_, home) || row < 0 || !validSide(side)) return false;
        const int level = org(home).level;
        if (level < 0 || level >= kOrgLevels) return false;
        const int targetId = in_.branches.rows[size_t(row)].targetRankId[branchEchelonSlot(side, level)];
        const int target = std::max(in_.ranks.indexOfId(targetId), 0);
        if (target >= leader(L).rankIdx) return false;
        LeaderState& l = leader(L);
        l.rankIdx -= 1;
        l.rankId = in_.ranks.rows[size_t(l.rankIdx)].id;
        LeaderDelta& d = delta(L);
        for (int k = 0; k < 9; ++k) {  // rand()%3: 0 u6 +0x68, 1 u7 +0x6c, 2 u8 +0x70, each capped at 99
            const int r = rng_.roll(0, 2);
            int* const stat = r == 0 ? &l.u6 : r == 1 ? &l.u7 : r == 2 ? &l.u8 : nullptr;
            int* const gain = r == 0 ? &d.u6 : r == 1 ? &d.u7 : r == 2 ? &d.u8 : nullptr;  // delta +4/+8/+0xc
            if (stat && *stat < 99) {
                ++*stat;
                ++*gain;
            }
        }
        return true;
    }

    // The org loop's gate (4ab67b..4ab755): the org has a unit (+0xd0) or its f18 leader commands
    // an attached org (+0x9c); a regiment at scale != 3 asks only whether its brigade has a unit.
    bool promotionEligible(int o, int L, const std::vector<bool>& attached) const {
        const OrgState& g = s_.orgs[size_t(o)];
        if (in_.scenarioLevel != 3 && g.level == 3) {
            const std::optional<int> brigade = firstOrgWithId(s_, g.ancestorIds[2]);  // +0xa4
            return brigade && orgHasUnit(s_, *brigade);
        }
        return orgHasUnit(s_, o) || attached[size_t(L)];
    }

    void promotions() {
        startSection();
        const std::vector<bool> attached = attachedCommanders(s_);
        for (int o = 0; size_t(o) < s_.orgs.size(); ++o) {
            const int L = org(o).u18LeaderIdx;  // +0xac
            // DEVIATION (#189): a vacated f18 is vacant here. The original reads the dropped
            // stand-in's stale index (4ab6c1/4ab6fa) and can promote him.
            if (!validLeader(s_, L)) continue;
            if (!promotionEligible(o, L, attached)) continue;
            if (leader(L).health <= 0 || leader(L).outOfAction) continue;  // 4ab787, 4ab791
            if (!promote(L)) continue;  // 4ab79f; the draws happen even when the line is suppressed
            if (org(o).level == 3 && in_.scenarioLevel == 2) continue;  // 4ab7b8: regiments at scale 2
            const int side = leader(L).side;
            header(side, std::string("\n\n\n\t") + kStrPromotions + "\n" + kStrPromotionColumns);
            write(side, fill(kFmtPromotionRow, {name(L), org(o).name, rankName(L)}));
        }
    }

    // --- 2.5: returns to duty (4ab914..4abb57, 004ac790) --------------------------------------

    // 004add00 / 004adca0: the first empty pool slot (id 99999; the port's -1) takes `id`, and
    // nothing happens when the pool is full. The id resolves to its last row, as the next
    // resolve does. Port bound: the original tests the slot's id, the port its index, so a slot
    // whose id names no leader row would count as free here and as taken there. Unreachable: every
    // shipped .ORG pool has four parts, and the reload's merged pool ids resolve once mergeLeaders
    // has run (pins-reload §2.3, §11).
    bool hasFreePoolSlot(int o) const {
        for (int slot : s_.orgs[size_t(o)].poolIdx)
            if (slot == -1) return true;
        return false;
    }
    void addToPool(int o, int id) {
        for (int& slot : org(o).poolIdx)
            if (slot == -1) {
                slot = lastLeaderRowWithId(s_, id);
                return;
            }
    }
    // L +0x84/+0x88 := 99999 (and +0x80 := 0, which the port derives: referencedLeaders).
    void clearHome(int i) { leader(i).homeOrgId = kNoneId; }

    // 004ac790 (bytes 4ac790..4ac98c): L back at his post. No resolve runs here: +0x84 is written
    // directly and read by the recursion. A return follows just one temporary commander.
    void returnToPost(int L, std::unordered_set<int> posts = {}) {
        const int homeId = leader(L).homeOrgId;  // 4ac7b1
        const std::optional<int> o2 = firstOrgWithId(s_, homeId);
        if (!o2) return clearHome(L);  // 4ac7d8..4ac7f9
        if (!slotHoldsId(s_, org(*o2).u18LeaderIdx, leader(L).id)) {  // 4ac827: f18 is not L
            if (!hasFreePoolSlot(*o2)) return clearHome(L);            // 4ac84e..4ac872
            // DEVIATION (#197): the pool takes L, once. The original pushes L's +0x84, an org id
            // (4ac7b1, 4ac83c..4ac83e), which names no leader; the not-found branch below pushes
            // T's id, as intended. 004adca0 does not test for duplicates, so a leader already
            // in the pool is not pushed again.
            if (std::find(org(*o2).poolIdx.begin(), org(*o2).poolIdx.end(), L) != org(*o2).poolIdx.end()) return;
            return addToPool(*o2, leader(L).id);
        }
        // DEVIATION (#424): if the post is already being restored, let its pending
        // assignment finish on the way back out. Dalton4h swaps Slocumb and Vaught.
        if (!posts.insert(*o2).second) return;
        const int T = org(*o2).commanderIdx;  // 4ac883: +0x68, the temporary commander
        // DEVIATION (#189, #201): restore L at a vacancy where 004ac790 reads a dropped stand-in.
        if (!validLeader(s_, T)) {
            // A temporary commander still holds the post his caller is taking back.
            // If he also commands another formation, leave this vacancy for the reload.
            // Restoring him here creates a tier-2 refill cycle on BIGEAST (#417).
            const auto commands = [&](const OrgState& candidate) {
                return slotHoldsId(s_, candidate.commanderIdx, leader(L).id);
            };
            if (posts.size() > 1 && std::count_if(s_.orgs.begin(), s_.orgs.end(), commands) > 1) return;
            org(*o2).commanderIdx = L;
            return;
        }
        const int tId = leader(T).id;
        for (int o3 = 0; size_t(o3) < s_.orgs.size(); ++o3) {
            if (!slotHoldsId(s_, org(o3).u18LeaderIdx, tId)) continue;  // the first org whose f18 is T
            leader(T).homeOrgId = org(o3).id;                           // T +0x84/+0x88 := o3
            if (T != L) {
                returnToPost(T, std::move(posts));
                org(*o2).commanderIdx = L;  // o2 +0x64/+0x68 := L
            }
            return;
        }
        // Not found (T is no org's f18: a pool leader or a mint): T into o2's pool if it has room,
        // else T's +0x84/+0x88 cleared (4ac933..4ac985).
        if (hasFreePoolSlot(*o2))
            addToPool(*o2, tId);
        else
            clearHome(T);
        // DEVIATION (#201): L takes o2 back, as 632 says and as the found branch does (o2 +0x64/+0x68
        // := L). The original leaves T in command, and the next reload does not reinstate L either:
        // its relink 004addd0 finds L first through o2's f18 (flag 1), and 4ad91a's `cmp eax,ebp; je`
        // skips the install, so L would stay o2's f18 with no command and no pool slot for good.
        org(*o2).commanderIdx = L;
    }

    void returnsToDuty() {
        for (int i = 0; size_t(i) < s_.leaders.size(); ++i) {
            if (leader(i).health < 99 || !leader(i).outOfAction) continue;  // 4ab948, 4ab952
            const int o = leaderOrgIdx(s_, i);
            if (!validOrg(s_, o)) continue;
            const int C = org(o).commanderIdx;
            if (C == i) continue;  // 4ab996
            const int side = leader(i).side;
            // DEVIATION (#189): no line, and so no 700 header for it, when the post is vacant; the
            // original names the dropped stand-in as the temporary commander.
            if (validLeader(s_, C)) {
                header(side, kStrReplacementsHeader);
                write(side, fill(kStrReturns, {rankName(i), name(i), orgPhrase(o), rankName(C), name(C)}));
            }
            returnToPost(i);
            leader(i).outOfAction = false;
        }
    }

    // --- 2.6: temporary commands (4abb57..4abd61) ---------------------------------------------

    void temporaryCommands() {
        for (int i = 0; size_t(i) < s_.leaders.size(); ++i) {
            const LeaderState& l = leader(i);
            if (!l.outOfAction || !l.woundedThisBattle || l.health < 20 || l.health >= 99) continue;
            const int o = leaderOrgIdx(s_, i);
            if (!validOrg(s_, o)) continue;  // port bound: the original reads +0x88 unchecked
            const int C = org(o).commanderIdx;
            // DEVIATION (#189): no line, and so no 700 header for it, when the post is vacant (the
            // original names the stand-in).
            if (!validLeader(s_, C)) continue;
            header(l.side, kStrReplacementsHeader);
            write(l.side, fill(kStrTemporaryCommand, {rankName(C), name(C), orgPhrase(o), rankName(i), name(i)}));
        }
    }

    // --- 2.7: deaths and retirements (4abd61..4ac501) -----------------------------------------

    enum class Departure { kNone, kMortalWound, kPerished, kRetired };

    Departure departureOf(const LeaderState& l) const {
        if (l.health <= 0) {
            if (l.woundedThisBattle) return Departure::kMortalWound;  // 634
            return l.outOfAction ? Departure::kPerished : Departure::kNone;  // 636
        }
        return l.health < 20 ? Departure::kRetired : Departure::kNone;  // 637
    }

    void deathsAndRetirements() {
        for (int i = 0; size_t(i) < s_.leaders.size(); ++i) {
            const Departure kind = departureOf(leader(i));
            if (kind == Departure::kNone) continue;
            const int o = leaderOrgIdx(s_, i);
            if (!validOrg(s_, o)) continue;  // asserted in range (4abdc4, 4abf61, 4ac117)
            const int side = leader(i).side;
            leader(i).outOfAction = false;
            if (kind == Departure::kRetired) leader(i).health = 0;
            header(side, kStrReplacementsHeader);
            const char* line = kind == Departure::kMortalWound ? kStrMortalWound
                               : kind == Departure::kPerished  ? kStrPerished
                                                               : kStrAmputation;
            write(side, fill(line, {rankName(i), name(i), orgPhrase(o)}));
            // DEVIATION (#189): a vacated post is filled. The original reads the dropped stand-in
            // as the next commander (4abf37, 4ac2c3) and reinstalls him as f18; 637 also skips its
            // fill when the stale index is not L (4ac2af).
            const bool vacant = !validLeader(s_, org(o).commanderIdx);
            const bool fills = kind == Departure::kPerished ||
                               (kind == Departure::kRetired && org(o).commanderIdx == i) || vacant;
            if (fills) fillOrgCommand(s_, o, rng_);
            const int N = org(o).commanderIdx;  // read after the fill
            if (!validLeader(s_, N)) continue;
            write(side, fill(kStrNowLedBy, {rankName(N), name(N)}));
            rename(o, i, N, side);
            org(o).commanderIdx = N;  // +0x68/+0x64 := N (4ac4bb)
            org(o).u18LeaderIdx = N;  // +0xac/+0xa8 := N (4ac4de): N is now the permanent commander
        }
    }

    // The 640 rename (00474170 twice, strncpy 4ac441): an org still named for the departed leader L is renamed
    // for N. Exact compare, no trimming; the copy keeps 0x27 characters (strncpy into the
    // 40-byte +0x04, whose last byte is the old name's terminator or zero fill).
    void rename(int o, int L, int N, int side) {
        const int level = org(o).level;
        const std::string old = genericOrgName(name(L), in_.branches, branchRow(L), level);
        if (old != org(o).name) return;
        const std::string renamed = genericOrgName(name(N), in_.branches, branchRow(N), level);
        org(o).name = renamed.substr(0, kOrgNameCopy);
        write(side, fill(kStrRenamed, {rankName(N), name(N), old, renamed}));
    }

    // --- 2.8: new hospitalisations (4ac501..4ac72c) -------------------------------------------

    void newHospitalisations() {
        for (int i = 0; size_t(i) < s_.leaders.size(); ++i) {
            if (!newlyOut(i)) continue;
            const int o = leaderOrgIdx(s_, i);
            if (!validOrg(s_, o)) continue;  // port bound: the original reads +0x88 unchecked
            const int side = leader(i).side;
            header(side, kStrReplacementsHeader);
            write(side, fill(kStrHospitalised, {rankName(i), name(i), orgPhrase(o)}));
            const int C = org(o).commanderIdx;
            // DEVIATION (#189): no 639 when the post is vacant (the original names the stand-in).
            if (validLeader(s_, C)) write(side, fill(kStrTemporarilyLed, {orgPhrase(o), rankName(C), name(C)}));
        }
    }
};

}  // namespace

std::string genericOrgName(const std::string& leaderName, const BranchTable& branches, int branchRow, int level) {
    const size_t space = leaderName.rfind(' ');
    std::string out = (space == std::string::npos ? leaderName : leaderName.substr(space + 1)) + "'s ";
    if (level < 0 || level >= kOrgLevels || branchRow < 0 || size_t(branchRow) >= branches.rows.size()) return out;
    const std::vector<std::string>& raw = branches.rows[size_t(branchRow)].raw;
    if (raw.size() > size_t(2 + level)) out += raw[size_t(2 + level)];
    return out;
}

InterludeReport runHospitalPass(BattleState& state, const CampaignArmy& army, const InterludeInputs& inputs,
                                Rng& rng) {
    return HospitalPass(state, army, inputs, rng).run();
}

}  // namespace cwg2
