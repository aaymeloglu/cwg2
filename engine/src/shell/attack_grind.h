#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "battle/battle_model.h"
#include "gamedata/spread.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"

namespace cwg2 {

// main.cpp's --grind-unit dev harness (process-improvement tool, Stage 8):
// four gameplay-visible bugs this stage were invisible to shard-review and
// obvious the moment anyone printed a real per-attack trajectory -- this is
// that five-second check, standing. `ok==false` means `request.defenderRosterId`/
// `request.attackerRosterId` (the .UDT id column, the ids the owner sees) didn't
// resolve to a real ON-BOARD unit; `error` then holds a message (a few real
// ids, so the next attempt has something to copy) and `lines` is empty.
// `lines` is the FULL text to print, one line per std::string, in order: a
// "# grind-unit ..." header naming the seed/defender/attacker/attack count,
// one "GRIND|..." line per attack actually resolved (after it, for a melee
// dispatch, one "GRIND-MELEE|..." line (meleeLogFields), then one
// "GRIND-DEC|..." line per stat-decrement call (decrementLogFields)), and a
// final "GRIND-SUMMARY|..." line. Returned as data (not written to stdout
// directly) so a test can assert on it without capturing process output --
// main.cpp's --grind-unit handler is the only real caller that prints these.
struct GrindRunResult {
    bool ok = true;
    std::string error;
    std::vector<std::string> lines;
};

// Resolves `request.defenderRosterId` and either `request.attackerRosterId` or
// the nearest LIVING enemy unit (opposite side, minimum rules::hexDistance),
// then up to `request.attacks` times: teleports the attacker adjacent to the defender directly
// via BattleState::moveUnit (a documented dev bypass of movement legality --
// this instrument measures combat RESOLUTION, not pathing), refreshes its
// mp/supply/fired directly (a second documented bypass -- the dev-irrelevant
// out-of-supply/already-fired/no-attack-mp-left gates must never be what
// rejects the attack this loop exists to exercise) and forces
// `state.currentSide` to the attacker's own side (a third documented bypass
// -- the ladder's port-only gates require the attacker's side to be the CURRENT side, and
// this is one repeated attacker, not an alternating-halves battle), then
// resolves ONE real attack via rules::resolveAttack directly -- the SAME
// rules-layer entry point BattleScreen::devIssueAttack ultimately calls,
// reused here with `choice=StackTargetChoice::kNone` (combat.h's own
// citation: kNone collapses to the identical "stays 1" default a real
// modal's own unclicked rest state produces) so a genuinely 2-occupant
// defender hex never needs a live modal to answer -- presentation/modals
// are skipped entirely, only the rules-layer resolution runs.
//
// Stops early (one line short of `attacks`) the instant EITHER side's
// outcome (AttackResult::attackerOutcomeKind/defenderOutcomeKind) resolves
// to non-kNone, or either unit is already dead before an attack would run --
// the summary line names which side broke. For a kRout/kRetreat outcome (a
// REAL routCheck-then-retreatCheck morale check ran, combat.cpp's own
// citation), it also names, where distinguishable from the result, whether
// routCheck's own ratio gate or retreatCheck's own attackNumber/well-
// supported-ratio threshold decided it (a post-hoc inference off the SAME
// calcAttackNumberThresholds reading the trajectory column already prints --
// calcAttackNumber has no hexId/order dependency, so recomputing it
// immediately after resolveAttack returns reproduces the EXACT value
// retreatCheck's own internal call used, whether or not the unit's own
// outcome just moved it). Fix round (spec review): a kSurrenderDestroy
// outcome does NOT get this attribution -- resolveAttack's own men<=0
// short-circuit (both sides) sets that outcome DIRECTLY off a dead unit
// without running any morale check, so blaming a morale-check
// mechanism on it would be a fabricated claim (attack_grind.cpp's own
// citation caught this reasoning a post-hoc attackNumber on an already-dead
// unit); it prints an honest "destroyed by casualties -- no morale check
// ran" label instead.
//
// Deterministic: `request.seed` feeds a fresh StdRng, echoed in the header line.
// `unitTypes`/`weapons`/`terrFx`/`transFx`/`tileInfo` are the SAME loaded
// gamedata tables BattleScreen::enter() would load from `model`'s own data
// root -- passed in already-loaded (not a path) so this function does no
// file I/O of its own and a test can build them purely in-memory (this
// file's own tests reuse the SAME parseSpreadTable/parseTerrFx/... in-memory
// builders combat_test.cpp/battle_screen_test.cpp already use) -- main.cpp's
// own --grind-unit handler is the one real caller that loads them from disk.
// The run parameters (Stage 16 T2 fold of the former trailing defenderRosterId /
// attackerRosterId / attacks / seed, adding `charge`).
struct GrindRequest {
    int defenderRosterId = 0;
    std::optional<int> attackerRosterId;  // nullopt: the nearest living enemy
    int attacks = 1;
    uint32_t seed = 1;
    // --grind-charge: every attack is a Charge (AttackOptions::charge, chargeRolls 0, so the
    // unit-zero price is 0); the supply bypass covers the melee ladder's rung 8.
    bool charge = false;
};
GrindRunResult runAttackGrind(BattleModel model, const SpreadTable& unitTypes, const SpreadTable& weapons,
                              const TerrFxTable& terrFx, const TransFxTable& transFx, const TileInfoTable& tileInfo,
                              const GrindRequest& request);

// state.units index whose roster .UDT id == `rosterId`; nullopt if no on-board unit resolves to it
// (off-board/pending-reinforcement roster entries are invisible here, same as every other on-board-only
// scan in this codebase -- combat_log.cpp's own combatLogSideSummaryFor citation). The grind's own
// lookup; the oracle replay test (melee_oracle_test.cpp) reuses it.
std::optional<int> findByRosterId(const BattleModel& model, int rosterId);

}  // namespace cwg2
