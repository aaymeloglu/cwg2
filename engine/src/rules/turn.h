#pragma once

#include <array>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "gamedata/gamedata_paths.h"
#include "gamedata/scenario.h"
#include "gamedata/spread.h"
#include "rules/battle_state.h"
#include "rules/rule_tables.h"

namespace cwg2 {

// 00449cb0. State indices for the current side. A deletion mid-order can
// keep the acting unit's place even after its MP has been spent (#240).
std::vector<int> unitSelectionOrder(const BattleState& state, const SpreadTable& unitTypes, int admit = -1);

// At opening and after the incoming side's reset, select the head and
// store its refreshed morale (4bff05..4bff87). Empty queues store nothing.
std::optional<int> autoSelectForHalf(BattleState& state, const RuleTables& tables);
// The shell already synchronized the queue for the camera and cycling.
std::optional<int> autoSelectForHalf(BattleState& state, const RuleTables& tables, std::optional<int> head);


// One reinforcement TurnController::endHalf placed this call. Enough for the
// caller (BattleScreen) to build the arrival modal by joining back through
// units[stateIndex].rosterIndex -> the roster, the same display-vs-state
// split every other HUD/modal consumer in this codebase uses -- rules/
// itself never touches display strings (orgNodeId names, unit-type
// descriptions), matching the layering rule (spec §Decisions 6).
struct ArrivalInfo {
    int stateIndex = -1;  // BattleState::units index of the newly placed unit
};

// Why a battle ended (Stage 6 Task 12), in the exact test PRIORITY
// state_CheckBattleEnd (004c0750) applies: own-side elimination is checked
// before the enemy's, and the turn limit only on the second half.
enum class BattleEndReason {
    kNotOver,          // battle continues
    kOwnEliminated,    // the side whose half just ended has no living units (a sweep end, #83:
                       // the new side, emptied by the rally sweep)
    kEnemyEliminated,  // that side's opponent has no living units
    kTurnLimit,        // the turn limit was reached (2nd half, turn == total)
};

struct BattleEndResult {
    bool over = false;
    BattleEndReason reason = BattleEndReason::kNotOver;
    // The side that WON by elimination (0/1), or -1 for a turn-limit end (no
    // decisive winner -- the outcome is VP-graded by computeBattleOutcome).
    // Undefined when `over` is false. Grading does not read it: the early-finish direction is
    // earlyFinishDirection's (00475680; Stage 43, #211).
    int winningSide = -1;
};

// One endHalf() call's worth of what changed, for BattleScreen to react to
// (which modal(s) to show). Pure data -- no rendering, no UI.
struct EndHalfResult {
    // true only on the 0x3a1->0x3a0 transition (orders.md §5a) -- side 0's
    // half is starting AND state.turn/the schedule index just advanced.
    bool turnAdvanced = false;
    // Placed by the ENDING side's own same-half retry pass, BEFORE the
    // flip (004c0070/ui.tsv:404). Round-3 spec review REFUTED this pass's
    // earlier "silent by design" reading (orders.md §5c's own REFUTED
    // note): state_ArriveReinforcements (004c0320) never reads a mode
    // argument at all, and both its outcome branches call the identical
    // FUN_00483e50(0x66,0,0,...) regardless of which wrapper invoked it --
    // if anything, evidence the original shows a modal for this pass too.
    // BattleScreen shows this list's arrival modal BEFORE the handover
    // modal (these units belong to the side about to lose control).
    std::vector<ArrivalInfo> endingSideArrivals;
    // Placed by the NEW side's start-half pass, AFTER the flip
    // (004c02d0/ui.tsv:406). Shown AFTER the handover modal.
    std::vector<ArrivalInfo> arrivals;
    // Set when beforeNewSideStart reports that the rally sweep deleted the new side's last unit
    // (#83): kOwnEliminated for the new side, the other side wins. 004c02d0 is then skipped.
    BattleEndResult battleEnd;
};

// Advances BattleState by one side-half, porting state_AdvanceTurnLocal's
// pinned ordering (re/notes/orders.md §5a-§5c, EXPANDED then partially
// REFUTED by Task 7 spec review's callgraph re-walk -- see orders.md §5c's
// own REFUTED note for the full story; this comment reflects the corrected
// picture only):
//   1. end-half work for the ENDING side: state_EndSideHalf itself (TOP of
//      the original function, BEFORE the phase/side flip) was never chased
//      past its on-board (vestigial) reinforcement pass -- nothing ported
//      from IT -- but state_AdvanceTurnCampaign's own 004c0070 wrapper
//      (ui.tsv:404) runs alongside it: a reinforcement-arrival pass
//      (state_ArriveReinforcements(g_CurrentPlayer,g_CurrentTurn, <a 3rd
//      argument the callee never reads>)) for the ending side, at the turn
//      value still in effect -- another chance for any due reinforcement
//      (+0x98 <= turn) no hex admitted so far, before control passes to the
//      other side. Real placements (state.units/unitsByHex_ mutate), surfaced in
//      EndHalfResult::endingSideArrivals (round-3: NOT suppressed -- the
//      original mode-flag reading that justified suppressing this is
//      refuted).
//   2. flip currentSide.
//   3. turn++ AND the day/night schedule-index advance, as ONE event, ONLY
//      on the 0x3a1->0x3a0 transition (i.e. only when side 0's/the first
//      player's half is about to begin) -- orders.md §5a's empirical +
//      disassembly pin, "matches the plan's empirical pin".
//   4. start-half work for the NEW current side: 004c02d0 (ui.tsv:406) --
//      "calls state_ArriveReinforcements... THEN
//      state_ResetUnitsForNewTurn" -- the ARRIVALS-THEN-RESETS ordering is
//      CONFIRMED by this row directly, not inferred (see turn.cpp's own
//      citation). Arrivals (surfaced in EndHalfResult::arrivals) are the
//      NEW side's only; the fired-clear/MP refresh covers every unit (#62).
//   Between 3 and 4, `beforeNewSideStart` (when set) runs on the flipped state: 004bf710 calls
//   00497f60, the routed rally/settle sweep, after the flip and turn++ and before 004c02d0
//   (gate 4bfecf, call 4bfede, then 004c02d0 at 4bfeee; both are passed [0x5f3164]; #80). The
//   sweep's call and 004c02d0's arrivals both sit behind DAT_004ed160 == 0. It is set by the
//   scenario and save load re-runs of the turn advance (00405080, 0040bfa0, 004057a0) and by unit
//   delete 0046c670 at 46c810, which re-enters 004bf710 when the deleted unit's side has no units
//   left and never clears the flag (so a sweep surrender that empties the new side skips 004c02d0).
//   The hook returns true for that case (#83): startNextHalf skips step 4 and reports the end in
//   EndHalfResult::battleEnd. Nothing between the flip and 00497f60 changes the board (UI, phase and date only).
// `tables` are the rule tables BattleState was built against (BattleUnit::unitTypeIdx indexes
// tables.unitTypes); arrival admission reads the map and terrain tables.
//
// The ending side's work runs before the flip in 004bf710: its 004c0070 arrivals, then the held-hex
// accrual 0045a8a0 (4bf7bf, rules/vp_accrual.h), both ahead of 4bf7c7's phase test. The port's battle
// end check (checkBattleEnd) sits between that work and the flip, so a caller that checks the end
// calls closeHalf, then checkBattleEnd, then startNextHalf; endHalf is the two halves composed.
// `dayHalf` is TURNTIME column 2 == 0 at the ending half's schedule row (isDayHalf), the drift's day test.
class TurnController {
public:
    static EndHalfResult endHalf(BattleState& state, const RuleTables& tables, bool dayHalf,
                                 const std::function<bool(BattleState&)>& beforeNewSideStart = {});

    // Step 1 for the ending side (state.currentSide): its arrivals, then 0045a8a0. Returns the arrivals
    // for startNextHalf to report in EndHalfResult::endingSideArrivals.
    static std::vector<ArrivalInfo> closeHalf(BattleState& state, const RuleTables& tables, bool dayHalf);
    // Steps 2..3 only. An empty half during scenario setup flips without arrivals or a reset.
    static EndHalfResult flipHalf(BattleState& state);
    // Steps 2..4: the flip, turn++, the sweep hook, and the new side's start.
    static EndHalfResult startNextHalf(BattleState& state, const RuleTables& tables,
                                       std::vector<ArrivalInfo> endingSideArrivals,
                                       const std::function<bool(BattleState&)>& beforeNewSideStart = {});

    // 0045a960's day test for the half now ending: TURNTIME column 2 (turnSchedulePeriod) == 0 at
    // `state.turn`'s schedule row ([0x5e0624], still the ending half's: the increment follows the
    // accrual). Dawn (2), dusk (3), night (1) and a row off the table are not day.
    static bool isDayHalf(const GameDataPaths& paths, const ScenarioInfo& info, const BattleState& state);

    // The TURNTIME.TXT day/night flag for `state`'s CURRENT turn. Reuses
    // gamedata/turn_schedule.h's turnScheduleIsNight/turnScheduleIndex
    // rather than duplicating either (orders.md §5a: "the flip is entirely
    // PASSIVE... every night-aware consumer already reads
    // g_TurnScheduleIndex-indexed data live" -- there is no dedicated
    // code path to port beyond this read). Deliberately NOT called by
    // endHalf() itself, which stays paths/info-free pure BattleState
    // mutation; BattleScreen calls this separately wherever it needs to
    // know day/night (the modal text; a future asset-reload task, out of
    // this one's scope).
    static bool isNight(const GameDataPaths& paths, const ScenarioInfo& info,
                        const BattleState& state);

    // Stage 9 Task 11: the SAME table `isNight` just above reads, but the
    // full 0/4/2 day/night/dawn-dusk boost (gamedata/turn_schedule.h's own
    // `turnScheduleDamageBoost` -- combat_DrlTurnScheduleDamageBoost,
    // 00466610, re/notes/combat.md's Stage 8 W3 section) rather than the
    // binary night flag the rest/dig-in stat callers had been reduced
    // to (`orders.h`'s own "twilight stays a TODO" citation, now paid off).
    // Reuses `turnScheduleIndex` exactly like `isNight` does -- one
    // schedule-index resolution, two independent readers of it -- rather
    // than re-deriving the turn->index rotation a second time.
    static int dayPhaseBonus(const GameDataPaths& paths, const ScenarioInfo& info,
                             const BattleState& state);

    // Ports state_CheckBattleEnd (004c0750) -- the end-check on the path the
    // player-facing END TURN command actually reaches (state.md's "End-check
    // lane": input_ApplyEndTurnCommand -> state_AdvanceTurnCampaign, gated by
    // this function). Evaluate it with `state` reflecting the JUST-COMPLETED
    // half -- state.currentSide == the side that just acted, BEFORE endHalf's
    // flip -- the same point the original runs it (g_CurrentPlayer is still
    // the ending side). `totalTurns` is ui_ComputeTotalTurns()'s port,
    // battleTurnCount(paths, info) (gamedata/turn_schedule.h) -- passed in
    // rather than recomputed here so rules/ stays paths-free.
    //
    // Tests, in the pinned PRIORITY order (state.md, confirmed by reading
    // 004c0750/004c08b0):
    //   1. own side (state.currentSide) has no living unit -> over, the enemy
    //      wins (state_CheckSideHasLivingUnits(g_CurrentPlayer, 1));
    //   2. the opposing side has no living unit -> over, the current side
    //      wins (state_CheckSideHasLivingUnits(g_CurrentPlayer, 0));
    //   3. turn limit: ONLY on the second half -- the second half is the
    //      !firstPlayer side's (state.currentSide != state.firstPlayer, the
    //      port's g_IsSecondHalfOfTurn==1 analogue), NOT a hardcoded side 1:
    //      when Union opens (firstPlayer==1) the second half is side 0's -- AND
    //      only when state.turn == totalTurns EXACTLY (the original's early-out
    //      is `ui_ComputeTotalTurns() != g_CurrentTurn -> return not-over`,
    //      i.e. it ends the instant the counter equals the total, on that
    //      second half) -> over, no decisive winner (VP-graded by
    //      computeBattleOutcome).
    // NO VP-threshold / sudden-death early-out exists anywhere in the chain
    // (state.md: "Explicitly confirmed absent, not merely unfound") -- a VP
    // lead, however large, never ends the battle by itself; turn_test.cpp
    // asserts that negatively.
    static BattleEndResult checkBattleEnd(const BattleState& state, int totalTurns);
};

// True iff `side` still has at least one living unit -- the port of
// state_CheckSideHasLivingUnits' (004c08b0) roster scan for a `status != 3`
// (not-eliminated) unit. Task 10's combat marks a destroyed unit by setting
// men to 0 and leaving it in state.units (combat.cpp never erases -- its own
// citation), so `men > 0` is the living test. PORT BOUND (#91): in live play
// nothing stores +0xac = 3 (only 0049710d, unreached), so 004c08b0 really asks
// "is any record of this side left in the roster"; a men-0 casualties-only unit
// stays in the original's roster and counts as living there.
bool sideHasLivingUnits(const BattleState& state, int side);

// checkBattleEnd's arms 1-2: some side has no living unit (sideHasLivingUnits), so the battle ends by
// elimination whichever side is current.
bool eitherSideEliminated(const BattleState& state);

// campaign_ComputeBattleOutcome's (00430da0) five outcome tiers, from the
// graded side's own perspective: tier 1 = that side's biggest win, tier 5 =
// its biggest loss, tier 3 = a draw.
enum class OutcomeCategory { kVictory, kDraw, kDefeat };

struct BattleGrade {
    // 1..5, from the GRADED SIDE's own perspective (tier 1 = that side's
    // biggest win, tier 5 = its biggest loss). BRIDGE TO gamedata/campaign.h's
    // BattleOutcome[5] (ordered [ConfMajor, ConfMinor, Draw, UnionMinor,
    // UnionMajor], a Confederate-relative scale): a side-0 (Confederate) grade
    // indexes that array as outcome[tier - 1] directly. A side-1 (Union) grade
    // is UNION-RELATIVE (the symmetric mirror computeBattleGrade produces) and
    // MUST NOT be indexed as outcome[tier - 1] -- its Confederate-relative slot
    // is outcome[5 - tier] (tier 1 Union win == index 4 UnionMajor, tier 5
    // Union loss == index 0 ConfMajor). Task 13's Command Tent / campaign
    // branching must key off `side` before indexing that Confederate-ordered
    // table, or use `category`/`label` (already perspective-correct) instead.
    int tier = 3;
    OutcomeCategory category = OutcomeCategory::kDraw;
    // The bare STRINGTABLE label, verbatim (string_15/string_16/string_43):
    // "Major Victory"/"Minor Victory"/"Draw"/"Minor Defeat"/"Major Defeat".
    std::string label;
    // The full sentence per the win/draw/lose template (verbatim ids
    // 233/234/235/686/687): a Draw -> "A Draw"; a win -> "A <label> for the
    // {Confederate|Union} player"; a loss -> "The {Confederacy|Union} has
    // suffered a <label>". side 0/tier 5 reproduces gameplay.md's live-pinned
    // "The Confederacy has suffered a Major Defeat".
    std::string headline;
};

// The early-finish (turn-efficiency) ±1 tier nudge campaign_ComputeBattleOutcome
// applies, from the graded side's perspective. The nudge fires only when the
// battle finished early (g_CurrentTurn < totalTurns - 1) and shifts the graded
// side's tier by exactly one step, clamped [1,5]. Its direction is
// earlyFinishDirection's; kNotEarly is a turn-limit end, or an early end with
// both rosters empty.
enum class EarlyFinish { kNotEarly, kFavorsSide, kFavorsEnemy };

// 00430da0's early-finish direction (#211; pins-early-finish.md §1, §3, §8), from `side`'s perspective.
// The original calls 00475680 ("does the roster hold any record of side s", bytes 475680..4756b5) with 0
// and then 1 (430e94 push 0, 430ea1 push 1): side 0 is favoured if it has a record, else side 1 if it
// has one, else neither (no nudge, no x1.25/x0.75). The port asks the same of its roster analogue,
// sideHasLivingUnits (living units plus pending reinforcements); raw state.units would count a removed
// or exited unit, which stays there at 0 men. On every one-sided end this is the survivor, as
// checkBattleEnd's winningSide is; they differ only when both rosters are empty, which in the port comes
// mostly from deviation 6 (#91). The result reads only the roster, so with both sides present it favours
// side 0: a turn-limit end must not ask (gradeBattle keeps kNotEarly for it).
EarlyFinish earlyFinishDirection(const BattleState& state, int side);

// Ports campaign_ComputeBattleOutcome's (00430da0) grading arithmetic for
// `side` (0=Confederate, 1=Union). Raw-PE-verified thresholds (turn.cpp):
//   ownVp   = max(vpBySide[side],   1)   // the original's floor-of-1 clamp
//   enemyVp = max(vpBySide[1-side], 1)
//   ratio   = ownVp / enemyVp            // NOT own/total -- see turn.cpp
//   tier    = 1 if ratio >  4.0          // _DAT_004ea0e0
//             2 if ratio >  2.0          // _DAT_004ea0e8
//             3 if ratio >= 0.5          // _DAT_004ea0f0  (draw band)
//             4 if ratio >= 0.25         // _DAT_004ea0f8
//             5 otherwise
//   then the EarlyFinish ±1 nudge (clamped [1,5]) when currentTurn <
//   totalTurns - 1.
// side==0 reproduces the original function BIT-FOR-BIT (it reads
// g_BattleVpBySide[0]/[1] directly); side==1 gives the mirror outcome the
// original's DISPLAY layer derives for the Union player -- the thresholds are
// symmetric (4.0 == 1/0.25, 2.0 == 1/0.5), so grading Union/Confederate is
// exactly grading Confederate/Union inverted. This ports ONLY
// campaign_ComputeBattleOutcome (Task 4's explicit ruling); the finer
// "Tactical Victory"/"Strategic Victory" labels belong to the separate,
// un-ported state_ShowBattleResultScreen backdrop-picker (state.md).
BattleGrade computeBattleOutcome(const std::array<int, 2>& vpBySide, int side, int currentTurn,
                                   int totalTurns, EarlyFinish earlyFinish);

// 00430da0's tail (pins-armory-logic §1.3, bytes 430ec8..430f6a), run after the grade on every battle,
// campaign or not. On the same early finish computeBattleOutcome nudges (state.turn < totalTurns - 1),
// the favoured side's weaponCostCaptured becomes roundHalfAway(x 1.25) and the other's roundHalfAway(x
// 0.75). Then each side's leftover supplyPool is added (430f59..430f6a). `side` and `earlyFinish` are
// computeBattleOutcome's: kFavorsSide favours `side`, kNotEarly scales nothing. gradeBattle derives it
// with earlyFinishDirection, the original's 00475680 test (#211).
void settleCapturedWeapons(BattleState& state, int side, int totalTurns, EarlyFinish earlyFinish);

}  // namespace cwg2
