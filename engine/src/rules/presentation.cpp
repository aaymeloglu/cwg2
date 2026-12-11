#include "rules/presentation.h"

#include "rules/orders.h"

namespace cwg2 {

namespace {

void tryAddClip(std::vector<PresentationStep>& steps, const VideoTable& video, VariantRng& variantRng,
                VideoSide side, int unitType, VideoAction action, VideoTerrain terrain) {
    const std::optional<std::string> clip = video.selectClip(side, unitType, action, terrain, variantRng);
    if (!clip) return;  // no row for this combination -- skip, don't abort the sequence (av.md)
    steps.push_back(PresentationStep{PresentationStepKind::kClip, *clip});
}

// Final clip(s) for one role. The defender's earlier found-hex clip is queued separately.
void appendOutcome(std::vector<PresentationStep>& steps, const VideoTable& video, VariantRng& variantRng,
                   VideoSide side, int unitType, const CombatOutcome& outcome) {
    switch (outcome.kind) {
        case CombatOutcomeKind::kNone:
            return;
        case CombatOutcomeKind::kRout:
            tryAddClip(steps, video, variantRng, side, unitType, VideoAction::kRout, outcome.ownHexTerrain);
            return;
        case CombatOutcomeKind::kRetreat:
            tryAddClip(steps, video, variantRng, side, unitType, VideoAction::kRetreat,
                      outcome.retreatHexTerrain);
            return;
        case CombatOutcomeKind::kSurrenderDestroy:
            tryAddClip(steps, video, variantRng, side, unitType, VideoAction::kSurrender,
                      outcome.ownHexTerrain);
            tryAddClip(steps, video, variantRng, side, unitType, VideoAction::kDestroyEnemyUnit,
                      outcome.ownHexTerrain);
            return;
    }
}

// `0048aba0` -- true melee (av.md's per-wrapper table). Every queue call in
// this wrapper uses the DEFENDER's hex (`e70`) for terrain, including the
// Attacker-fires call -- av.md's own "unreconciled asymmetry" pin: "Task 8
// should treat 0048aba0's melee case as using the defender's hex for both
// of its fire clips, matching its own code, rather than 'fixing' it." The
// two leaderkilled checkpoints per side collapse to one each (see
// CombatPresentationInput::attackerLeaderKilled's own citation) -- kept at
// their LAST structural position: attacker-leaderkilled after handtohand
// (not after Defender-fires), defender-leaderkilled after Charge (not after
// Attacker-fires).
void buildMelee(std::vector<PresentationStep>& steps, const CombatPresentationInput& in, const VideoTable& video,
                VariantRng& variantRng) {
    const VideoTerrain hex = in.defenderHexTerrain;  // e70 -- the melee's own single location
    tryAddClip(steps, video, variantRng, in.defenderSide, in.defenderUnitType, VideoAction::kDefenderFires, hex);
    tryAddClip(steps, video, variantRng, in.attackerSide, in.attackerUnitType, VideoAction::kAttackerFires, hex);
    tryAddClip(steps, video, variantRng, in.defenderSide, in.defenderUnitType, VideoAction::kHandToHand, hex);
    if (in.attackerLeaderKilled) {
        tryAddClip(steps, video, variantRng, in.attackerSide, in.attackerUnitType, VideoAction::kLeaderKilled, hex);
    }
    tryAddClip(steps, video, variantRng, in.attackerSide, in.attackerUnitType, VideoAction::kCharge, hex);  // unconditional
    if (in.defenderLeaderKilled) {
        tryAddClip(steps, video, variantRng, in.defenderSide, in.defenderUnitType, VideoAction::kLeaderKilled, hex);
    }
}

// `0048c510` -- rear or surprise attack, reached only via `0048aba0`'s own internal
// redirect (av.md). The attacker fires FIRST, from its own hex (`e74`) --
// an ambush; the defender never gets an opening shot. Charge moves the
// attacker onto the defender's hex (`e70`); everything from Charge onward
// (including the LAST leaderkilled checkpoint for each side, which is what
// this port keeps -- see CombatPresentationInput's own citation) uses `e70`.
void buildRearAttack(std::vector<PresentationStep>& steps, const CombatPresentationInput& in,
                     const VideoTable& video, VariantRng& variantRng) {
    tryAddClip(steps, video, variantRng, in.attackerSide, in.attackerUnitType, VideoAction::kAttackerFires,
              in.attackerHexTerrain);  // e74, before the charge
    tryAddClip(steps, video, variantRng, in.defenderSide, in.defenderUnitType, VideoAction::kDefenderFires,
              in.defenderHexTerrain);  // e70
    tryAddClip(steps, video, variantRng, in.attackerSide, in.attackerUnitType, VideoAction::kCharge,
              in.defenderHexTerrain);  // e70, unconditional -- Charge/handtohand order REVERSED vs kMelee
    if (in.defenderLeaderKilled) {
        tryAddClip(steps, video, variantRng, in.defenderSide, in.defenderUnitType, VideoAction::kLeaderKilled,
                  in.defenderHexTerrain);  // e70, last checkpoint (after Charge)
    }
    tryAddClip(steps, video, variantRng, in.defenderSide, in.defenderUnitType, VideoAction::kHandToHand,
              in.defenderHexTerrain);  // e70
    if (in.attackerLeaderKilled) {
        tryAddClip(steps, video, variantRng, in.attackerSide, in.attackerUnitType, VideoAction::kLeaderKilled,
                  in.defenderHexTerrain);  // e70, last checkpoint (after handtohand)
    }
}

// `0048dee0` -- short/no-return-fire. The simplest wrapper: one
// Attacker-fires call, one optional defender-leaderkilled checkpoint. No
// per-side collapsing needed (each side has exactly one checkpoint here).
void buildShortNoReturn(std::vector<PresentationStep>& steps, const CombatPresentationInput& in,
                        const VideoTable& video, VariantRng& variantRng) {
    tryAddClip(steps, video, variantRng, in.attackerSide, in.attackerUnitType, VideoAction::kAttackerFires,
              in.attackerHexTerrain);  // e74
    if (in.defenderLeaderKilled) {
        tryAddClip(steps, video, variantRng, in.defenderSide, in.defenderUnitType, VideoAction::kLeaderKilled,
                  in.defenderHexTerrain);  // e70
    }
}

// `0048e740` -- ranged/artillery, mutual return-fire. The counter-firing
// defender takes the SAME "Attacker-fires" action code as the original
// attacker (av.md/spread.md: "the returning defender takes the Attacker
// fires role for its own counter-shot") -- per-defender loop collapsed to
// the port's single-defender model (cited on CombatPresentationInput). No
// per-side leaderkilled collapsing needed here either (one checkpoint per
// side). NOTE: VIDEO.TXT's own descriptive comment ("Arty Duel = attacker
// fires, defender eats a shell, then defender fires..., then original
// attacker eats a shell") names "Eat arty shell" clips that av.md's own
// PINNED call-site table for this wrapper does NOT show queued anywhere --
// the actual disassembled call sequence only ever queues Attacker-fires/
// leaderkilled/counter-fire/leaderkilled. Per this task's brief ("av.md's
// table is authoritative"), the call-site table wins over the prose
// narrative gloss; no kEatArtyShell step is emitted.
void buildRangedMutual(std::vector<PresentationStep>& steps, const CombatPresentationInput& in,
                       const VideoTable& video, VariantRng& variantRng) {
    tryAddClip(steps, video, variantRng, in.attackerSide, in.attackerUnitType, VideoAction::kAttackerFires,
              in.attackerHexTerrain);  // e74
    if (in.defenderLeaderKilled) {
        tryAddClip(steps, video, variantRng, in.defenderSide, in.defenderUnitType, VideoAction::kLeaderKilled,
                  in.defenderHexTerrain);  // e70
    }
    tryAddClip(steps, video, variantRng, in.defenderSide, in.defenderUnitType, VideoAction::kAttackerFires,
              in.defenderHexTerrain);  // e70 -- role-flip: defender's own counter-shot
    if (in.attackerLeaderKilled) {
        tryAddClip(steps, video, variantRng, in.attackerSide, in.attackerUnitType, VideoAction::kLeaderKilled,
                  in.attackerHexTerrain);  // e74
    }
}

}  // namespace

std::vector<PresentationStep> buildCombatPresentation(const CombatPresentationInput& input,
                                                       const VideoTable& video, VariantRng& variantRng) {
    std::vector<PresentationStep> steps;
    if (!input.hasDefender) {  // 0048e740:95 only; 00462190/0048f7a0 need a defender (P-4)
        if (input.enabled)
            tryAddClip(steps, video, variantRng, input.attackerSide, input.attackerUnitType,
                       VideoAction::kAttackerFires, input.attackerHexTerrain);
        return steps;
    }
    if (!input.enabled) {
        steps.push_back(PresentationStep{PresentationStepKind::kModal, {}});
        return steps;
    }

    switch (input.dispatch) {
        case CombatDispatch::kMelee:
            buildMelee(steps, input, video, variantRng);
            break;
        case CombatDispatch::kRearAttack:
            buildRearAttack(steps, input, video, variantRng);
            break;
        case CombatDispatch::kShortNoReturn:
            buildShortNoReturn(steps, input, video, variantRng);
            break;
        case CombatDispatch::kRangedMutual:
            buildRangedMutual(steps, input, video, variantRng);
            break;
    }

    // Coda: defender's outcome resolves before the attacker's, matching the
    // port's own resolveAttack order (combat.h: "for EACH defender... a
    // RETURN-FIRE round" -- defender processing comes first structurally).
    if (input.defenderRetreatBeforeRout)
        tryAddClip(steps, video, variantRng, input.defenderSide, input.defenderUnitType,
                   VideoAction::kRetreat, input.defenderOutcome.ownHexTerrain);
    appendOutcome(steps, video, variantRng, input.defenderSide, input.defenderUnitType, input.defenderOutcome);
    appendOutcome(steps, video, variantRng, input.attackerSide, input.attackerUnitType, input.attackerOutcome);

    steps.push_back(PresentationStep{PresentationStepKind::kModal, {}});
    return steps;
}

AttackRefusalFeedback attackRefusalFeedback(AttackRefusal code) {
    using RP = RefusalPresentation;
    switch (code) {
        case AttackRefusal::kNone: return {RP::kPortGate, nullptr};
        case AttackRefusal::kNoPath: return {RP::kMessage, kNoPathText};                            // 1 -> 40
        case AttackRefusal::kNotWorthy: return {RP::kMessage, kNotWorthyText};                      // 2 -> 41
        case AttackRefusal::kNoSupply: return {RP::kMessage, kNoSupplyText};                        // 3 -> 42
        case AttackRefusal::kChargeRefused: return {RP::kReasonThenNoSir, nullptr};                 // 5 -> default
        case AttackRefusal::kChargeNoSupply: return {RP::kMessage, kChargeNotEnoughSupplyText};     // 6 -> 44
        case AttackRefusal::kChargeLosingHeart: return {RP::kMessage, kChargeLosingHeartText};      // 7 -> 39
        case AttackRefusal::kLimbered: return {RP::kSilent, nullptr};                               // 10 -> ret
        case AttackRefusal::kNight: return {RP::kMessage, kNightText};                              // 0xd -> 187
        case AttackRefusal::kOutOfReach:
        case AttackRefusal::kLineOfFire:
        case AttackRefusal::kNoSafeFallback: return {RP::kNoSir, nullptr};                          // default arm
    }
    return {RP::kNoSir, nullptr};  // 490334..490338: any other code takes the default arm
}

std::optional<std::string> attackRefusalModalText(AttackRefusal code, const std::string& reason) {
    const AttackRefusalFeedback fb = attackRefusalFeedback(code);
    switch (fb.kind) {
        case RefusalPresentation::kPortGate: return reason.empty() ? std::string(kPortGateFallbackText) : reason;
        case RefusalPresentation::kMessage: return std::string(fb.text);
        case RefusalPresentation::kReasonThenNoSir:
            return reason.empty() ? std::nullopt : std::optional<std::string>(reason);
        case RefusalPresentation::kNoSir:
        case RefusalPresentation::kSilent: return std::nullopt;
    }
    return std::nullopt;
}

const char* ladderNoticeTitle(int stringId) {
    switch (stringId) {
        case kNoticeTitleId: return kNoticeTitleText;
        case kSurpriseAttackTitleId: return kSurpriseAttackTitleText;
        default: return nullptr;
    }
}

const char* ladderNoticeBody(int stringId) {
    switch (stringId) {
        case kAttackFromBehindId: return kAttackFromBehindText;
        case kCaughtBritchesDownId: return kCaughtBritchesDownText;
        case kCaughtLimberedUpId: return kCaughtLimberedUpText;
        default: return nullptr;
    }
}

const char* routNoticeTitle(int stringId) {
    switch (stringId) {
        case kNoticeTitleId: return kNoticeTitleText;
        case kWarningTitleId: return kWarningTitleText;
        default: return nullptr;
    }
}

const char* routNoticeBody(int stringId) {
    switch (stringId) {
        case kRoutEarlyDeleteId: return kRoutEarlyDeleteText;
        case kRoutNoPathId: return kRoutedMoveRefusal;
        case kRoutFledId: return kRoutFledText;
        default: return nullptr;
    }
}

}  // namespace cwg2
