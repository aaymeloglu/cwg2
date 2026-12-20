#pragma once

#include <filesystem>
#include <fstream>
#include <string>

#include "battle/battle_model.h"
#include "rules/combat.h"
#include "rules/stat_roller.h"

namespace cwg2 {

// Resolves a BattleState::units index to the "id(name)" label every CombatLog
// line prints -- the SAME roster join BattleScreen::buildArrivalMessage
// already performs inline (state.units[i].rosterIndex -> set.roster.units[.]
// .name) for the arrival modal, pulled out here so the attack (BattleScreen)
// and move (BattleScreenInput) log call sites share one implementation
// instead of two copies. "?" when the index or its rosterIndex back-reference
// is out of range -- a diagnostic log must never crash the game over a
// lookup miss.
std::string combatLogUnitLabel(const BattleModel& model, int stateIdx);

// Current post-attack stat9 (refreshUnitMorale's output), or 0 for an
// invalid unit index. Used to compare the morale trajectory with the oracle.
int combatLogStat9For(const BattleModel& model, int stateIdx);

// One side's turn-end summary, scanned straight from BattleState::units
// (buildBattleState's already-placed-only subset -- pendingReinforcements
// are deliberately excluded, matching every other on-board-only scan in this
// codebase, e.g. battle_hud.cpp's minimap dot loop) rather than any cached
// total. `units`/`men` count only LIVE occupants (men > 0, the same gate
// combat_invariants.h's own A1a/A5 citation and resolveAttack's per-defender
// loop already use for "still on the board").
struct CombatLogSideSummary {
    int units = 0;
    int men = 0;
    int supply = 0;
    int vp = 0;
};
CombatLogSideSummary combatLogSideSummaryFor(const BattleModel& model, int side);

// Shared formatting helpers (Stage 8, hoisted out of combat_log.cpp's own
// anonymous namespace so main.cpp's --grind-unit trajectory printer
// (shell/attack_grind.cpp) can print the SAME "none"/"rout"/... text
// CombatLog's own ATK/BRK lines already use, rather than a second copy of
// either one-line mapping).
//
// Two signed-int formatters, split on audience (Wave 3 fix, owner bug: the
// modal was rendering "+22"/"+24" where the owner's oracle screenshot of the
// ORIGINAL shows positives UNSIGNED and only negatives signed):
//  * signedField -- the MODAL-facing form (battle_screen.cpp's
//    buildAttackResultModal): bare positives, signed negatives, matching the
//    oracle exactly ("22", "-5").
//  * signedFieldDiagnostic -- the LOG/GRIND-facing form (combat_log.cpp's own
//    ATK line, attack_grind.cpp's own GRIND line): explicit "+" on positives
//    kept on purpose -- these are machine-readable diagnostics, not the
//    user-facing modal, and the sign makes a delta's direction scannable at a
//    glance in a raw text log.
std::string signedField(int v);
std::string signedFieldDiagnostic(int v);
const char* outcomeKindStr(CombatOutcomeKind k);

// The Stage 16 melee diagnostics shared by CombatLog's MELEE| line and the grind's
// GRIND-MELEE| line: "reason=R|reasonOriginal=R0|preFire=d0:P0,d1:P1|ao=A|exch=E|captured=C|
// attHex=H0->H1|defSupply=S|n=N|charge=K" (P is "-" for -1). Plan part A, T2 "Exact line formats".
std::string meleeLogFields(const AttackResult& result);
// One stat-decrement call, shared by CombatLog's DEC| line and the grind's GRIND-DEC| line:
// "unit=U|src=terrain|hotlead|found|form|kind=K|stat=7|8|n=N|p=P|before->after".
std::string decrementLogFields(const DecrementRecord& record);

// A tiny, append-only diagnostic writer (Stage 8 W1-C): a dev/support tool
// the owner asked for after a playtest he couldn't capture evidence from
// ("I don't know if you can see/take logs, but you should probably have
// that capability"). One plain-text line per event -- resolved attacks,
// executed moves, turn/half transitions, morale breaks -- pipe-delimited,
// flushed after every write (the owner reads these after a crash/oddity, so
// a buffered write that never reaches disk would defeat the entire point).
//
// Default-constructed = disabled (isOpen()==false, every log* call a cheap
// no-op) -- main.cpp's --combat-log flag is the only caller of open(); every
// BattleScreen/BattleScreenInput/AiTurnDriver call site downstream is
// unconditional and must stay a no-op when the flag was never given, the
// SAME nullptr/not-open-is-safe convention ctx.music/ctx.sfx already
// establish throughout this codebase.
class CombatLog {
public:
    // Opens `path` for a fresh write (truncating -- one run per file, same
    // single-purpose-path convention as --screenshot) and writes
    // `headerLine` first (already newline-terminated by the caller, since
    // main.cpp composes it from launch-time facts CombatLog itself has no
    // way to know: scenario name, sides, seed). On failure (unopenable path,
    // e.g. a directory, or a nonexistent parent) -- warns ONCE to stderr and
    // leaves the log disabled, mirroring MusicPlayer's own "a missing/bad
    // asset never crashes the game" resilience posture (music_player.cpp's
    // own citation): a diagnostic tool must never be the reason a real
    // session can't start. Returns whether it actually opened -- a test
    // seam; no caller here treats false as fatal.
    bool open(const std::filesystem::path& path, const std::string& headerLine);
    bool isOpen() const { return out_.is_open(); }

    // One ATK line for the resolved attack, then (melee dispatches only) one
    // MELEE line, then one DEC line per AttackResult::decrementLog record, then
    // 0-3 BRK lines (one per side whose AttackResult::{attacker,defender}
    // OutcomeKind != kNone -- the shared rout/retreat/destroy outcome domain,
    // presentation.h's own CombatOutcomeKind -- with the second attacker slot A1's
    // own line, from its AttackResult::attackerBreaks entry, between them).
    // `secondAttackerLabel` names A1 (AttackResult::secondAttackerIdx); it is unused
    // without one. No-op (not even a partial write) when !isOpen().
    // `attackerStat9`/`defenderStat9` (Stage 8 W2-C): the POST-attack stat9
    // of each side (combatLogStat9For above, read by the caller AFTER
    // resolveAttack) -- the owner's playtest showed `morale=att:0/def:0` on
    // most lines (morale is a per-attack DELTA, often zero) with no way to
    // see the underlying stat9 trajectory across a battle; this surfaces
    // the absolute value alongside it.
    void logAttack(int turn, int half, const std::string& attackerLabel, const std::string& defenderLabel,
                   const std::string& secondAttackerLabel, const AttackResult& result, int attackerStat9,
                   int defenderStat9);
    // One MOV line for a SUCCESSFUL move order (BattleScreenInput::
    // issueMoveOrder only calls this on `result.ok` -- an executed order, not
    // every attempt). `outcomeCodeBefore`/`outcomeCodeAfter` surface
    // BattleUnit::outcomeCode's own "cleared on the routed unit's next
    // completed move" write (movement.cpp's own citation) -- both are the
    // SAME field read at two points by the caller, not derived here.
    void logMove(int turn, int half, int unitIdx, const std::string& unitLabel, int fromHex, int toHex,
                 int mpAfter, int outcomeCodeBefore, int outcomeCodeAfter);
    // One TURN line per endHalf() transition. `turn`/`half` stamp the half
    // that just ENDED (the caller's own pre-flip currentSide/turn, captured
    // before calling TurnController::endHalf) -- side0Summary/side1Summary
    // are read AFTER the flip since unit/men/supply/VP totals don't depend
    // on currentSide, only on each unit's own `side` field.
    void logTurnTransition(int turn, int half, bool turnAdvanced, const CombatLogSideSummary& side0Summary,
                           const CombatLogSideSummary& side1Summary);
    // One RALLY line for a COMMITTED manual Rally (Stage 10 Task 12,
    // rules/orders.h's commitManualRally -- both 'Y' and 'B' outcomes log,
    // matching logMove's own "only executed orders reach here" posture: a
    // REFUSED plan never reaches BattleScreen's commit call at all, so
    // there's nothing to log for it). `rollsUsed`/`cost` are
    // ManualRallyPlan's own fields (payload[1]/the shared strength*rollsUsed/
    // 10 formula, orders.h's own citation) -- the SAME numbers the confirm
    // modal and the success notice already showed the player, not
    // separately recomputed here.
    void logRally(int turn, int half, int unitIdx, const std::string& unitLabel, bool succeeded, int rollsUsed,
                 int cost);
    // One CHARGE line for a COMMITTED Charge attack option (Stage 11 Task 4,
    // rules/combat.h's AttackOptions/AttackResult::charged citation --
    // mirrors logRally's own "only executed orders reach here" posture: a
    // REFUSED/rejected attack, or a charge silently ignored on a ranged
    // dispatch, never reaches this call). `rolls`/`cost` are
    // `AttackOptions::chargeRolls`/`AttackResult::chargeCost` -- the same
    // roll count and pool-debit magnitude the confirm modal already showed
    // the player; `pool` is `moralePool[attackerLabel's own side]` AFTER the
    // debit, so a reader can see the side's remaining balance without
    // cross-referencing a separate TURN line. The shell calls this in Task 5
    // (this method + its line shape are added now so the log format is
    // locked in before the shell wiring lands).
    void logCharge(int turn, int half, int attackerIdx, const std::string& attackerLabel, int rolls, int cost,
                   int pool);

private:
    void writeLine(const std::string& line);

    std::ofstream out_;
};

}  // namespace cwg2
