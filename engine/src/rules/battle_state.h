#pragma once

#include <array>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "gamedata/game_set.h"

namespace cwg2 {

// BattleUnit::outcomeCode (roster +0xac) values the port writes or tests. Tests assert
// the raw roster values (2, 5), not these names, so a wrong constant fails.
inline constexpr int kOutcomeActive = 0;
inline constexpr int kOutcomeRouted = 2;
inline constexpr int kOutcomeRemoved = 5;  // trapped and removed (00498be0 498e1f)
// Port-only: the record was deleted outside an attack (BattleState::deleteFromRoster): the unit left the
// board through its supply hex ('E', 0044cfa0; rules/board_exit.h) or became a pontoon bridge (004bc390,
// rules/river_works.h). The original deletes the record (0046c670); the port keeps the slot with this
// outcome and men 0. Not a casualty. Negative because +0xac can hold any count >= 0: besides 0..5, 0048c510's
// 48cd74 quirk stores a defender's men lost there (melee_resolution.cpp applyAttackerOutcome).
inline constexpr int kOutcomeExited = -1;

// The cell owner byte's "nobody" value: the grid reset 0049a090 stores it in every cell (49a19a) and
// .MHX field 7 carries it; no battle-time writer stores it.
inline constexpr int kUnownedHex = 2;

// Mutable roster fields used by the live DRL combat engine. Offsets below
// are in Cwg2UnitRosterRec (0xf8), verified by the BULL1 oracle capture:
// re/notes/combat.md, "Dyntrace 2026-07-11". Authored names and IDs remain
// in ScenarioSet::roster; rosterIndex connects the two index spaces.
struct BattleUnit {
    int rosterIndex = -1;
    int side = 0;              // +0xb4: 0 Confederate, 1 Union

    // .UDT columns 7..11. Preserve positional names while semantic
    // identification remains incomplete; refreshUnitMorale writes stat9.
    int stat7 = 0;             // +0x74
    int stat8 = 0;             // +0x78
    int stat9 = 0;             // +0x7c
    int stat10 = 0;            // +0x84
    int stat11 = 0;            // +0x88
    int hexId = 0;             // +0x8c: column*100+row; 99999 off-board
    int supply = 0;            // +0x9c: .UDT column 14
    int mp = 0;                // +0xa0: replenished from UNITTYPE.MP

    // +0xb0, .UDT column 18 (00405ff0; oracle 43/43 matches).
    // Infantry: 0 march, 1 line. Cavalry: 0 dismounted, 1 mounted.
    int formation = 0;
    int origMen = 0;           // +0xb8: starting strength
    int men = 0;               // +0xbc: current strength; 0 means destroyed
    bool dugIn = false;        // +0xd0; seeded from .UDT column 25 (00405ff0 case 0x19; #205)
    // +0xd4, the combat counter (#140): .UDT column 26 at load, raised in the wrapper tails, cap
    // 40 (pins-writeback §2). The battle end writes it to the org's f23; the leader box's pips
    // draw it (0049bf60).
    int combatCounter = 0;
    // Port-only. The men a unit had when 0046c670 deleted it, where the port keeps the slot but
    // zeroes `men` (the board exit, the 48cd74 attacker-5 delete): 004ae1d0 records them in the
    // org's f14 (#172). -1 = none, read `men`.
    int menAtRemoval = -1;
    // Port-only. The unit's men when the battle was built: the start of growth's loss ratio
    // (DEVIATION #206).
    int menAtStart = 0;

    // The rout flight's persistent flee state (Stage 44, #45; pins-rout-target.md headline 1):
    // roster +0xe4 mode (0 none yet, 1 toward the HQ partner, 2 toward a supply hex) and +0xe8 the
    // mode-2 target hex (kNoFleeTarget none). .UDT f30 / f34 (loader 00405ff0, writer 00407be0).
    int fleeMode = 0;
    int fleeTargetHexId = 99999;
    bool fired = false;        // +0xf0 flag family; exact bit unresolved
    // Port bookkeeping for the oracle's idle-unit bulk-resupply gate.
    bool movedThisHalf = false;

    // Resolved indices, not original IDs. -1 means unresolved.
    int weaponIdx = -1;
    int leaderIdx = -1;
    int unitTypeIdx = -1;
    // roster +0x08: index into BattleState::orgs of this unit's .UDT f1 org (00408b70
    // unit pass). 00462e60 replaces the leader of THIS org (462e67..462e86). -1 when
    // the org does not resolve.
    int orgIdx = -1;
    // roster +0xc4: index into BattleState::orgs of the org named by .UDT f22 (roster
    // +0xc0, 99999 = none), whose commander rides with this unit; -1 when none. 0044aed0
    // reads that commander's leader record instead of the unit's own (leaderInfluenceValue).
    // 0044d610 moves this reference between subordinates.
    int attachedOrgIdx = -1;
    // 0044abe0 on load and at half start. The next move or reassignment changes
    // the live partner but leaves these two bands alone until the next refresh.
    int hqBand = 0;           // +0xdc, 1 within three hexes, 2 within eight
    bool commanderNear = false;  // +0xe0, second echelon within three hexes
    int arrivalTurn = 0;       // .UDT column 13; cleared when placed

    // +0xa4..+0xa9: direction order from 004747e0; rear attacks read
    // the opposite slot. Retreat/rout clears the history (00498be0), and
    // 004c0970 clears every unit's at each half start.
    std::array<bool, 6> attackedFromDir{};

    // +0xcc: defenses this turn, the count 00466590 (firepower term5, fire_terms.h) discounts.
    // Each wrapper tail adds 1 per defender for which 00461fd0 holds (recordDefensesThisTurn,
    // defenses_this_turn.h); 004c0970 zeroes it for every unit at each half start.
    int defensesThisTurn = 0;

    // +0xac, values kOutcomeActive / kOutcomeRouted / kOutcomeRemoved, and the port's kOutcomeExited (above).
    // Writers: a rout -> 2 (the do_the_combat wrappers' `==2` stores, Q6,
    // retreat.cpp's collapse before the search); 00498990 step 3 -> 2 (498a70,
    // retreat.cpp relocateBrokenAttacker); a trapped retreat -> 5 (00498be0
    // 498e1f, retreat.cpp retreatOrDestroy), 00497760's removals -> 5 (rout_flight.cpp); a rally -> 0, automatic
    // (orders.cpp sweepRoutedUnitsForRally) or manual 'Y'
    // (orders::commitManualRally), both ports of input_ApplyRallyCommand
    // 0044c850. state_ResetUnitsForNewTurn never clears this field (#20): a
    // routed unit stays routed across turn boundaries until rallied.
    // [RE 0045bd70:30] state_ValidateMoveOrder hard-blocks ANY move order
    // for a routed unit before doing any path work -- ported as
    // movement.cpp's floodFillMoveRange/executeMove gates (movement.h's own
    // kRoutedMoveRefusal citation); the port's prior "a completed move also
    // clears this" compensating deviation is gone now that the real block
    // is in place.
    int outcomeCode = kOutcomeActive;
    // +0xd8: morale-history input (combat.h, historyTerm). The ending side's
    // history decays at 00467bf0. See re/notes/history.md for the writers under #42.
    int historyStat = 0;
    bool spotted = true;  // +0xf4, seen by the opposing side (00434300).

    // 47be04, roster +0xc. A blank edit differs from keeping the authored name.
    std::optional<std::string> nameEdit;

    bool operator==(const BattleUnit&) const = default;
};

// [RE 0045bd70:30] roster +0xac == 2, GH #20's own reading of BattleUnit::
// outcomeCode above -- the one predicate every routed-unit call site (the
// move-block, the AI planner filter, the render facing override) should
// share rather than re-spelling the magic number.
inline bool isRouted(const BattleUnit& u) { return u.outcomeCode == kOutcomeRouted; }

// Shared "full MP" column reader (Stage 10 Task 11 quality fold; hoisted
// here from rules/orders.h in the T11 quality-review fix round so a
// non-orders.cpp caller -- turn.cpp's own resetUnitsForNewTurn -- doesn't
// need to pull in the whole orders.h surface for one accessor): the SAME
// UNITTYPE.TXT "MP" column `turn.cpp`'s own `resetUnitsForNewTurn` and
// `orders.cpp`'s own `sweepIdleUnitsForAutoRest`/manual-Rally precondition A
// all need -- previously hand-rolled at two call sites (`findColumn
// (unitTypes, "MP")` + `cellIntAt(..., unit.mp)`, the "untouched this half"
// fallback), promoted to ONE reader (quality-review DRY fold; re/notes/
// orders.md's own "1a. Manual Rally" section citation). A missing "MP"
// column or unresolved type row degrades to the unit's CURRENT `mp` (never
// invents a number, never throws), matching both prior call sites' own
// contract.
int unitFullMp(const BattleUnit& unit, const SpreadTable& unitTypes);

// The authored roster record a battle unit was built from, or nullptr when its
// rosterIndex is out of range (bad mod data or a corrupt state degrades, never crashes).
const UnitRecord* unitRecordOf(const BattleUnit& unit, const Roster& roster);

struct BattleState;
// state.units index whose authored roster record (unitRecordOf) has .UDT id `rosterId`; nullopt if no
// unit in state.units resolves to it (pending reinforcements and off-board roster entries are not in
// state.units). The grind's --grind-unit lookup and the oracle replay test use it.
std::optional<int> unitIndexByRosterId(const BattleState& state, const Roster& roster, int rosterId);

// Original UNITTYPE ID via the authored roster, or -1 if unresolved.
int unitTypeIdOf(const BattleUnit& unit, const Roster& roster);

// One entry per leader, in .LDR order; a mint (00462f90) appends. Offsets are in
// g_LeaderTable records (stride 0xa0).
// buildBattleState copies every static .LDR column below; health and outOfAction
// then change in play.
struct LeaderState {
    int id = kNoneId;          // +0x00, .LDR f0; a mint takes 0041de30's per-side counter
    int health = 99;           // +0x78, live health = .LDR f10 (Q10); 99 matches the corpus and the mint
    int side = 0;              // +0x54, .LDR f3
    int u6 = 0;                // .LDR influence cluster -> +0x68
    int u7 = 0;                // -> +0x6c: damage probability/rest cap
    int u8 = 0;                // -> +0x70: break-point input
    int branchId = 0;          // +0x58, .LDR f4
    int rankId = kNoneId;      // +0x60, .LDR f5; 99999 never wins a rank compare
    int rankIdx = -1;          // +0x64, RANK.TXT row (00408b70 408eb2..408ec7); -1 unresolved
    bool outOfAction = false;  // +0x90, .LDR f14; set by 00462cf0
    // Stage 40 (re/export/stage40-evidence/pins-writeback.md §6, pins-interlude.md §2.7).
    // +0x98, .LDR f16: set only by the mint 00462f90; the battle-end vacate reads it.
    bool minted = false;
    // +0x94, .LDR f15: set at 00462cf0's three bands and by the interlude heal; read and then
    // cleared by the interlude 004ab480 (4ac747).
    bool woundedThisBattle = false;
    // +0x84: the id of the org this leader belongs to (.LDR f12 at load). 00408b70's org pass
    // overwrites it, for every leader an org names, with the id of the last org naming it
    // (deriveHomeOrgIds). +0x88 is derived from it by first match (firstOrgWithId).
    int homeOrgId = kNoneId;
    // A mint's built name, "<suffix> Leader #k" (00462f90 463094..46314d, pins-interlude §2.7).
    // A panel edit also stores the name here, including an intentionally blank name.
    std::string name;
    // +0x7c, a mint's portrait: 00462f90's rand()%20 (463084..463098), kept for the fold to carry
    // (pins-writeback §6). 0 for a file leader, whose portrait is its record's
    // (LeaderRecord::portraitGfxId), as with `name`.
    int portraitGfxId = 0;
    bool renamed = false;  // 0047bd90 wrote the leader table
    bool operator==(const LeaderState&) const = default;
};

// One entry per .ORG row, in file order (g_OrgTable, stride 0xe8). 00463600 writes
// commanderIdx (463630) and 004637e0 clears pool slots; every other field is a
// load-time fact buildBattleState copies once, so the leader chain needs no SPREAD
// table at resolve time. Leader indices are into BattleState::leaders; -1 is the
// original's 99999.
struct OrgState {
    int id = 0;                                           // +0x00, .ORG f0
    int side = 0;                                         // +0x84, .ORG f12
    int level = 0;                                        // +0xd4, .ORG f20: 0 corps .. 3 regiment
    std::array<int, 3> ancestorIds{kNoneId, kNoneId, kNoneId};  // +0x90/+0x98/+0xa0, .ORG f15-17
    int branchId = -1;                                    // UNITTYPE +0x44 of .ORG f3 (+0x58)
    bool hasUnit = false;                                 // 0 <= +0xd0 < g_NumUnits (408c05/408c1b)
    int u18LeaderIdx = -1;                                // +0xac, .ORG f18 resolved (408d68)
    // This org's branch row at its own level, indexed by side: BRANCH +0xec / +0x16c
    // [side*4 + level] as RANK indices (004a11e0). Tiers 3/4 read the casualty org's
    // band at the candidate's side (both require equal levels); tier 5 its own side.
    std::array<int, 2> bandMaxRankIdx{-1, -1};
    std::array<int, 2> bandMinRankIdx{-1, -1};
    int mintRankId = kNoneId;                             // BRANCH +0x14c[side*4 + level] (00462ff3)
    // BRANCH suffix for this org's level (+0x2c + level*0x28, raw[2 + level]): the mint 00462f90
    // names its leader "<suffix> Leader #k" (format 004f495c). A load-time fact like mintRankId:
    // not saved, rebuilt from the scenario on restore. Empty when the branch row does not resolve.
    std::string mintNameSuffix;
    int commanderIdx = -1;                                // +0x64/+0x68, mutable
    std::array<int, 4> poolIdx{-1, -1, -1, -1};           // +0xb0/+0xc0, mutable
    // +0x04, .ORG f1. Mutable in a campaign: the interlude's 640 rename writes it
    // (pins-interlude §2.7, §9), and the battle-end fold carries it to the army.
    std::string name;
    bool operator==(const OrgState&) const = default;
};

// Cumulative totals indexed by side. Live casualty/leader writers and
// report sources are documented in re/notes/combat.md and state.md.
struct LossTotals {
    std::array<int, 2> killed{}, wounded{}, surrendered{}, deserted{};
    // Retained in version-1 saves; the live report uses the split below.
    std::array<int, 2> leadersLost{};
    std::array<int, 2> supplyCaptured{}, weaponCostCaptured{};
    std::array<int, 2> leadersKilled{}, leadersWounded{};
    bool operator==(const LossTotals&) const = default;
};

// Mutable battle authority. Unit slots remain stable after destruction;
// positions must be changed through moveUnit, destruction through evictUnit.
// Bulk construction/deserialization must rebuild the occupancy index once.
// Occupants are living, arrived units with an on-board hex. Their vector
// order is the original's cell list order (0x636390, slot 0 first): a move
// appends, an Engineer's move swaps to the front (stepUnit), a re-place sorts
// by roster (placeUnitInRosterOrder). Readers of slot 0: the rear-attack
// check (00463840 at 48ac87), the Charge opponent and the hex's top unit;
// the defender slots start from this order before fixupDefenderSet's sort.
struct BattleState {
    std::vector<BattleUnit> units;
    std::vector<BattleUnit> pendingReinforcements;
    int currentSide = 0;
    int firstPlayer = 0;        // .SCF first_player; independent of human side
    // Static seats: which side(s) the computer plays. The current half's entry is g_AiAutoPlay
    // (005f4e58, re-derived each half: ai.md "Seat encoding"); term5's 004756e0 reads it (fire_terms.h).
    std::array<bool, 2> aiControlled{false, false};
    bool fogOfWar = false;    // 005f3dfb, inverse of Full Visibility
    bool lineOfSight = false; // 005f3dfa, spotting only. Line of Fire is independent.

    // g_CampaignSideFlag (004bf710, 4bf856..4bf864). Hotseat follows the current player.
    // With two computer seats only, preserve the picked side from the shell's humanside=.
    int spectatorSide = 0;
    int viewerSide() const {
        if (aiControlled[0] && aiControlled[1]) return spectatorSide;
        if (aiControlled[0] != aiControlled[1]) return aiControlled[0] ? 1 : 0;
        return currentSide;
    }
    // 004b79b0: the viewer sees their own troops regardless of +0xf4.
    bool unitVisible(const BattleUnit& u) const { return !fogOfWar || u.spotted || u.side == viewerSide(); }
    bool unitVisible(int idx) const {
        return idx >= 0 && size_t(idx) < units.size() && unitVisible(units[size_t(idx)]);
    }

    // The .SCF `level=` key ([0x4ec18c]); 0044acf0 reads it (commandingHqUnit). A load-time fact:
    // not saved, restoreBattle takes the scenario's.
    int scenarioLevel = 0;
    // Bound from pre-battle preferences on entry, including a restore. Beginner
    // ignores both distance bands, so we omit its otherwise unused refresh.
    bool blendCommanders = false;

    // Original roster order across the two storage groups is given by rosterIndex.
    // These views traverse the placed group then the pending group, including removed slots.
    auto rosterRecords() const {
        return std::views::join(std::array{std::span{units}, std::span{pendingReinforcements}});
    }
    auto rosterRecords() {
        return std::views::join(std::array{std::span{units}, std::span{pendingReinforcements}});
    }
    // Civilwar.ini's [main] VP constants (ScenarioSet::vpRules, 0045ab90). A load-time fact: not saved,
    // restoreBattle takes the current one.
    VpRules vpRules;
    int turn = 1;

    // The cell owner byte +0x3c, sparse: an absent hex is kUnownedHex (exact, since nothing stores 2
    // after load). Read it through ownerAt. The static supply flag +0x98[side] is the map's
    // (isSupplyHex), not this. Cumulative VP awards: state.md.
    // Seeded at load (buildBattleState): each empty hex at .MHX field 7, each occupied hex by its
    // occupant (00412b90 at 40556f; orders.md "Stage 29 — #77").
    std::unordered_map<int, int> vpOwner;
    // vpAccrued = [0x7d0fb0] g_BattleVpBySide (victory_pts=, the grade); vpHexValue = [0x4ec1a4], the .SCF
    // VP= field, equal to vpAccrued all battle (same writers; pins-vp.md §4.1). Both start at the .SCF
    // VP= pair (00405080 405512..405522, §4.2).
    std::array<int, 2> vpAccrued{}, vpHexValue{};
    std::array<int, 2> origVp{}; // [0x7d24f0] orig_VP, fixed at load (405739/40573e) for 0043af20
    // [0x7d0fb8] pts_from_VPs: the per-half held-hex accrual alone (45a911), zeroed at load (4054fc..405510).
    std::array<int, 2> vpFromHexes{};
    // The live per-hex VP state, sparse over the map: the cell's list8 pair (+0x40/+0x44, .MHX field 8)
    // and its melee-attack counter (+0xa4, .MHX field 20). Battle-time writers: 0045a7b0 (melee) and
    // 0045a960 (drift) only (pins-vp.md §7). An absent hex holds the map's value; read through the
    // accessors below. Saved; the original's save writes the grid back with fields 8 and 20.
    std::unordered_map<int, std::array<int, 2>> vpPairs;
    std::unordered_map<int, int> meleeVpCounts;
    std::array<int, 2> supplyPool{}; // .SCF supply; oracle BULL1 10000/40000
    // Per-side morale pool (g_SideMoralePool, `004ec19c`/`004ec1a0` -- Stage 10
    // Task 7 pin, re/notes/combat.md): seeded from the .SCF/.SAF `morale=`
    // key (buildBattleState, below) at scenario load, NEVER reset at any
    // turn/half boundary (accumulates for the whole battle session), and
    // written every attack by `comboMoraleAndVp`'s own pool outputs (Stage 10
    // Task 8, combat.h's own citation). Round-trips through mid-battle
    // save/load via the SAME `morale=` key (save_file.cpp's `moralepool=`).
    std::array<int, 2> moralePool{};
    LossTotals losses;
    std::vector<LeaderState> leaders;
    std::vector<OrgState> orgs;
    // Units trapped and removed (outcome 5) by resolveAttack's defender loop
    // (resolveMoraleOutcome) during the attack being resolved. The original deletes
    // them only at the wrapper tail (0046c670 at 48b7da/48b7e4, 48f618/48f622),
    // after every 00462a60 leader roll, so the leader
    // chain still counts them until then. Transient: empty outside resolveAttack and
    // never saved.
    std::vector<int> removalsPendingThisAttack;
    // The 0x67 answers (00462cf0, 462dda..462e56) human owners gave for the attack being resolved, in
    // the order its leader rolls ask them. Transient: resolveAttack holds AttackOptions'
    // leaderReplacementAnswers here for its duration (LeaderAnswerScope), empty otherwise; never saved.
    struct LeaderAnswers {
        std::vector<bool> answers;
        size_t used = 0;
        bool operator==(const LeaderAnswers&) const = default;
    };
    LeaderAnswers leaderAnswersThisAttack;
    // Hexes whose Abatis was stripped (0040c920 -> 004102b0, #61), ascending. The canonical record of a
    // change the battle's live map also carries (stripAbatisAt writes both); saved, and re-applied to the
    // loaded map by restoreBattle (applyTerrainChanges).
    std::vector<int> abatisStrippedHexes;
    std::vector<int> abatisBuiltHexes;
    std::vector<int> ruinedFortHexes;
    // Every river hex an Engineer bridged or unbridged (004bc390 cases 0 and 1, rules/river_works.h), in
    // order, repeats kept: each entry toggles that hex's pontoon. The retile is not undone by its
    // reverse, so the edits replay in order rather than as a net set.
    std::vector<int> pontoonEdits;

    static bool occupiesBoard(const BattleUnit& unit) {
        return unit.men > 0 && unit.arrivalTurn == 0 && unit.hexId >= 0 && unit.hexId < 10000;
    }

    const std::vector<int>& unitsAt(int hexId) const;
    // Owner byte +0x3c of `hexId`: 0, 1, or kUnownedHex.
    int ownerAt(int hexId) const {
        const auto it = vpOwner.find(hexId);
        return it == vpOwner.end() ? kUnownedHex : it->second;
    }
    // The live list8 pair of `hexId`: the battle's entry, else the map's field 8 ({0,0} off the map).
    std::array<int, 2> vpPairAt(const ScenarioMap& map, int hexId) const;
    std::array<int, 2> vpPairAt(const MapHex* hex, int hexId) const;
    // vpPairAt(map, hexId)[side]; 0 for a side outside 0..1.
    int vpValueAt(const ScenarioMap& map, int hexId, int side) const;
    void setVpPair(int hexId, std::array<int, 2> pair) { vpPairs[hexId] = pair; }
    // The live +0xa4 counter of `hexId`: the battle's entry, else the map's field 20 (0 off the map).
    int meleeVpCountAt(const ScenarioMap& map, int hexId) const;
    void setMeleeVpCount(int hexId, int n) { meleeVpCounts[hexId] = n; }
    std::optional<int> stateIndexForRoster(int rosterIndex) const;
    // The roster index of the record that follows `rosterIndex` in the original's roster: the next index
    // 0046c670 has not deleted (removedFromRoster). A pending reinforcement or an other-side unit is
    // still a record. A row off the board at start (hex 99999, no arrival turn) is dropped by
    // buildBattleState and would count as a record too; no shipped .UDT has one.
    int nextRosterRecordAfter(int rosterIndex) const;
    // A unit whose outcome is 5 is gone from the original's roster: every combat wrapper tests
    // +0xac == 5 after the attack and calls 0046c670 (48b7da/48b7e4 and the matching sites in each
    // wrapper). The port keeps the slot (kOutcomeRemoved). A unit destroyed by casualties alone (men 0,
    // outcome unchanged) stays, as in the original: 00462a60 only decrements men and no 0046c670 call
    // is gated on men. A unit trapped or early-deleted (00497760, DEVIATION #224) by the attack still
    // being resolved (removalsPendingThisAttack) is not deleted yet: the wrapper tail runs after every
    // leader roll of that attack.
    // The other 0046c670 callers (#55; re/export/stage28-evidence/pins-55.md):
    //   - 0046bca2, 0046c5ba, 004dc089: the org editor's dialogs (0x8d, 0x8f, 0x9e). Not ported; in
    //     play they are reachable only through the Alt+U accelerator (#106).
    //   - 004bc5f5: the engineer unit consumed by its case-0 work (#87).
    //   - 0044d075: the unit exits the board for VP (the 'E' command, #76): kOutcomeExited, below.
    //   - 00497832: 00497760's early delete at the flee target (executeRoutFlight, rout_flight.cpp; #45):
    //     immediate at half start, at the attack's tail inside an attack (DEVIATION #224).
    //   - 00497fd5: the half-start sweep 00497f60 deletes 00497760's no-path removal (497c6d lifts it).
    //     Both sweep deletes skip the next record (#84, orders.cpp sweepRoutedUnitsForRally).
    // An exited unit (#76, kOutcomeExited) is gone too; it is not a casualty, and its men are set to 0 so
    // that menRatio (0043b250, ai_planner.cpp), which sums men over every slot with no gate, drops it as
    // the original's delete does. Caution for #87 (the consumed engineer): the same shape applies.
    // kOutcomeRemoved means trapped elsewhere (men zeroed, counted in the report's Casualties,
    // surrender/destroy in melee). Do not give menRatio a removedFromRoster skip: the #64 trapped
    // defender is kOutcomeRemoved yet stays in the original's roster.
    bool removedFromRoster(const BattleUnit& u) const;
    // A unit trapped by the attack still being resolved: 004974c0 (498e0b) has set its +0x8c to -1,
    // and the wrapper tail has not deleted it yet. The port keeps hexId for reports and the
    // presenter, so a reader of the original's +0x8c takes it from here (#91).
    bool pendingRemovalThisAttack(const BattleUnit& u) const;
    int recordHexId(const BattleUnit& u) const { return pendingRemovalThisAttack(u) ? -1 : u.hexId; }
    int addUnit(BattleUnit unit);
    void moveUnit(int unitIdx, int toHexId);
    // 0045cdd0, the move executor's place (the ordinary move, the retreat and the rout flight all reach it
    // through 0045c1e0's step loop): moveUnit, whose append is 0045d430's (45d463..45d471), then for a
    // mover of UNITTYPE class 2 (Engineer) entering an occupied hex, the old slot 0 and the mover swap
    // (45d492..45d4b6), so the Engineer becomes the hex's first occupant. Under the two-unit cap that is a
    // front insert. Not the lift, the put-back, Undo or a re-place, which never reach 0045d430.
    void stepUnit(int unitIdx, int toHexId, const SpreadTable& unitTypes);
    // 00497550: moveUnit, then the destination cell's occupant list in roster (rosterIndex) order, as
    // 00412950 rebuilds it (task-time pin B9; the dispatch and the slot setup read that order).
    // The rebuild also stores each occupant's side in the cell's owner byte (412b1d, #63): an
    // on-board placement takes ownership, with no VP award.
    void placeUnitInRosterOrder(int unitIdx, int toHexId);
    // Original removal clears the hex (00498be0 -> 004974c0). The port keeps
    // its stable slot/last hex for reports but excludes it from occupancy.
    void evictUnit(int unitIdx);
    // 0046c670 outside an attack (the 'E' exit, the Engineer's bridge): the port keeps the slot as
    // kOutcomeExited with men 0, evicted from its hex, and keeps the men for the org write-back that
    // 004ae1d0 makes at the delete (menAtRemoval). The cells re-sort by roster (46c7d0 -> 00412b90).
    void deleteFromRoster(int unitIdx);

    // 00412b90 visits every cell after roster deletion, Undo and load.
    // Membership is already current, so only stacked hexes need work.
    void sortStacksByRoster();

    // Rebuilds membership in slot order; cannot recover the move order.
    // Save parsing applies explicit stack orders after this operation.
    void rebuildUnitIndex();
    bool hasValidUnitIndex() const;
    bool isValidHexOrder(int hexId, const std::vector<int>& order) const;
    bool applyHexOrder(int hexId, const std::vector<int>& order);
    std::vector<std::pair<int, std::vector<int>>> multiOccupantHexOrders() const;

    // Includes every field and the ordered occupancy index. Empty hex
    // buckets are never stored, so equal states have equal future behavior
    // given the same rules, commands and RNG streams.
    bool operator==(const BattleState&) const = default;

private:
    void sortStackByRoster(std::vector<int>& stack) const;
    std::unordered_map<int, std::vector<int>> unitsByHex_;
};

// 00408b70's org pass for leader +0x84 (pins-writeback §6): every leader row whose id an org's
// commander, f18 slot or a pool slot carries takes the id of the LAST such org in index order;
// a leader no org names keeps its value. buildBattleState runs it once after seeding .LDR f12;
// the port's writers that change which org names a leader re-run it (Stage 40 lane B).
void deriveHomeOrgIds(BattleState& state);

// Splits authored units into placed/pending/off-board, resolves runtime
// references, enforces the original load-time two-unit cap (00405ff0), and
// seeds the owner byte (seedOwnersFromMap, then stampOccupantOwners).
BattleState buildBattleState(const ScenarioSet& set);

// The owner byte as the .MHX leaves it: field 7 where it is 0 or 1 (stored raw at 413fa1 over the
// grid reset's 2, 49a19a). Adds entries; does not clear.
void seedOwnersFromMap(BattleState& state, const ScenarioMap& map);
// 00412950's occupant loop (00412b90 at 40556f after the .UDT): each arrived unit takes its hex for
// its side (stamp 412b1a / 412b1d), in unit order. Pending reinforcements are skipped (412abb). The port
// adds a men > 0 gate (occupiesBoard) and stamps only hexes inside the map; the original has no men
// test (412ab3, 412abb) and walks all 100x100 cells. Both are inert at load: no shipped unit is either.
void stampOccupantOwners(BattleState& state, const ScenarioMap& map);

// The `vpAccrued[side] += n; vpHexValue[side] += n;` pair-write every real
// VP source in the original applies together (`g_BattleVpBySide`/
// `g_VpHexValueBySide`, always written in the same step -- state.h's own
// vpAccrued/vpHexValue citation). Callers: combat.cpp's comboMoraleAndVp
// attacker/defender writes (Stage 10 Task 8) and the board exit (board_exit.cpp,
// 0044cfa0 44d024..44d045).
void awardVp(BattleState& state, int side, int n);

}  // namespace cwg2
