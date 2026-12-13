#pragma once

namespace cwg2 {

// Which of the four `do_the_combat` wrappers this attack dispatches through
// (av.md's own per-wrapper table). Task 9's own job, not this one: derive
// this from the port's existing weapon-range-class dispatch
// (rules::withinWeaponReach's own Range<=0 / ==1 / >1 bands, combat.h) plus
// 00463840's reason (`AttackResult::meleeReason`) -- melee range (`Range<=0`)
// with reason 0 is `kMelee` (0048aba0); melee range with reason 1 (rear) or 2
// (surprise) is `kRearAttack` (0048c510, "reached only via 0048aba0's internal
// redirect, never dispatched directly", av.md; 48ac97); `Range==1` is
// `kShortNoReturn` (0048dee0); `Range>1` is `kRangedMutual` (0048e740).
enum class CombatDispatch {
    kMelee,
    kRearAttack,
    kShortNoReturn,
    kRangedMutual,
};

// The two wrappers 0048aba0 / 0048c510 (Stage 16): the dispatches resolveMeleeAttack owns.
inline bool isMeleeDispatch(CombatDispatch d) {
    return d == CombatDispatch::kMelee || d == CombatDispatch::kRearAttack;
}

// A routed defender with a found hex queues Retreat before its flight outcome (#291).
enum class CombatOutcomeKind {
    kNone,
    kRout,
    kRetreat,
    kSurrenderDestroy,
};

// DAT_004f4924 (the armed Charge) as the melee ladder sees it (00491260 rungs 6 and 8, combat.md Q1).
enum class ChargeIntent {
    kNone,      // ordinary attack
    kArmed,     // armed, 00464a70 not yet run: rung 6 runs planCharge (codes 7/5), then rung 8
    kAccepted,  // 00464a70 already returned 0 for this order (resolveAttack replaying an accepted or
                // free Charge): rung 6 is not re-run, rung 8 still demands the extra supply point
};

// The eligibility inputs that are not unit or table state. The shell fills EVERY field
// through its one builder
// (eligibilityOptionsForRules); resolveAttack reads AttackOptions::eligibility; rules tests
// that mean "rules defaults" pass `AttackEligibilityOptions{}` explicitly.
struct AttackEligibilityOptions {
    // The Line of Fire preference (prefs.ini; rules default off; Prefs default on). Code 0xc.
    // The shell passes Prefs::lineOfFire (the headless --ai-side runner sets it on);
    // attack_grind passes false.
    bool lineOfFire = false;
    // Night: TURNTIME column 2 == 1 at the current schedule row (combat.md Q11).
    // Both ladders refuse code 0xd first. The shell, headless runner included, passes
    // TurnController::isNight; attack_grind passes false.
    bool night = false;
    // Prefs::difficulty (DAT_005f3df8: 0 Beginner, 1 Intermediate, 2 Advanced; other values
    // refuse): the melee ladder's 004651c0 rung (combat.md Q3). The shell passes
    // difficultyForRules() (the headless runner sets Beginner); attack_grind passes 0.
    int difficulty = 0;
    // The armed Charge (melee only; 00490430 never reads DAT_004f4924). The shell plans with
    // kArmed from the arm gesture or the AI's own decision; shading leaves kNone. resolveAttack
    // takes kAccepted (a charged attack) or kNone, and refuses kArmed (AttackOptions).
    ChargeIntent charge = ChargeIntent::kNone;
};

// The outcome of 00490430:90-108 for one indirect order.
struct IndirectShot {
    int aimedHexId = -1;
    bool hit = false;       // DAT_004f9ef4
    int finalHexId = -1;    // aimed hex, or the 00461ed0 scatter hex on a miss
    bool los = false;       // 00433350(attacker, aimed) used for the column choice
    int draws = 0;          // CRT-stream draws consumed (1 or 2)
    bool operator==(const IndirectShot&) const = default;
};

}  // namespace cwg2
