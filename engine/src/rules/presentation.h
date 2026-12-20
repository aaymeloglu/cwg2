#pragma once

#include <optional>
#include <string>
#include <vector>

#include "gamedata/videotable.h"
#include "rules/combat_types.h"
#include "rules/movement.h"

namespace cwg2 {

// Pure combat-presentation sequence builder (Stage 7 Task 8): the port's
// equivalent of the four live `do_the_combat` wrappers' own
// `video_QueueCombatClip` call sequences (av.md's "Per-wrapper call-site
// table") plus the shared retreat/destroy-resolution coda
// (`00497760`/`00498990`/`00498be0`). Pure rules/ code -- no SDL/screen/
// SmkPlayer dependency; a VideoTable + VariantRng resolve actual filenames,
// but nothing here ever touches a filesystem, BattleState, or AttackResult
// directly (no SDL or shell dependency: the clip builder reads only
// gamedata/videotable.h; the refusal table below reads rules/movement.h's
// AttackRefusal). Sound
// already fires in `finalizeAttack`, BEFORE this builder's own steps run
// (av.md's own combat-sound-timing pin, cited again on PresentationStep
// below) -- this builder never re-emits a sound step.

// One side's post-combat outcome fact, already terrain-bucketed by the
// caller.
struct CombatOutcome {
    CombatOutcomeKind kind = CombatOutcomeKind::kNone;
    // The unit's OWN hex terrain bucket -- used for Rout/Surrender/Destroy
    // (av.md: "unit, e70, ..." in every one of those three cases -- the
    // unit's own hex, not the opposing unit's).
    VideoTerrain ownHexTerrain = VideoTerrain::kGrass;
    // The Retreat clip's terrain bucket, only read when kind==kRetreat. Its hex differs by role (av.md's
    // retreat-coda rows): the defender's own hex where it broke (00498be0, [0x519e70]; #279), the attacker's
    // hex 00498990 placed it on (498b38).
    VideoTerrain retreatHexTerrain = VideoTerrain::kGrass;
};

// One broken slot that is not the primary attacker, with its own side and VIDEO.TXT unit type: a defender
// slot (00498be0, then 00497760) or the second attacker slot A1 (00498990(1)).
struct SlotPresentation {
    VideoSide side;
    int unitType;
    CombatOutcome outcome;
    bool retreatBeforeRout = false;  // defenders only: 498f61, independent of the flight exit (#291)
};

// Every fact buildCombatPresentation needs, already reduced to VIDEO.TXT's
// own domain (Side / UnitType-bucket / Terrain-bucket) by the caller. Task
// 9 populates this from AttackResult + BattleState: the two unitType fields
// via rules::unitClassOf -> gamedata::videoUnitTypeBucket; the two
// hex-terrain fields via gamedata::videoTerrainBucket(hex.u2) -- Task 9's
// own RE dig resolved videoTerrainBucket's MapHex-field source (MHX field 2,
// gamedata::MapHex::u2, already loaded; see videotable.h's citation on
// videoTerrainBucket), so the battle screen bridge has a real per-hex flags
// value to source these from.
struct CombatPresentationInput {
    CombatDispatch dispatch = CombatDispatch::kMelee;

    VideoSide attackerSide = VideoSide::kConfederate;
    VideoSide defenderSide = VideoSide::kUnion;
    // Already-mapped VIDEO.TXT UNITTYPE bucket values (gamedata::
    // videoUnitTypeBucket's own return value, unwrapped -- a unit class with
    // NO VIDEO.TXT bucket, videoUnitTypeBucket() returning nullopt, still
    // needs SOME int to feed VideoTable::selectClip with; any int outside
    // VideoUnitType's own domain simply never matches a row, the same "no
    // match, no clip, no invention" shape av.md's own step-3 gate already
    // has for a genuinely absent action/terrain combination). Kept as plain
    // int, matching VideoTable::selectClip's own signature.
    int attackerUnitType = 0;
    int defenderUnitType = 0;

    // e74/e70 in av.md's own notation -- the attacker's and defender's OWN
    // hex terrain bucket, respectively, at the START of this attack
    // resolution (before any Charge/retreat notionally moves a unit).
    VideoTerrain attackerHexTerrain = VideoTerrain::kGrass;
    VideoTerrain defenderHexTerrain = VideoTerrain::kGrass;

    // Per-side leader-hit fact (the wound roll hit, any band). Collapsed to ONE bool per side: av.md's
    // own per-wrapper table pins MULTIPLE "optional leaderkilled" checkpoints
    // for the SAME side within a single kMelee/kRearAttack resolution (e.g.
    // kMelee checks "attacker leaderkilled" once after Defender-fires and
    // AGAIN after handtohand) -- and this port's AttackResult-level data (a single
    // attackerLeaderHit/defenderLeaderHit bool, combat.h) can't
    // distinguish WHICH checkpoint would have fired. buildCombatPresentation
    // resolves this by queuing the leaderkilled clip at the LAST structural
    // checkpoint for that side in that wrapper's sequence (see its own
    // per-dispatch citations below) -- the point closest to the fully
    // resolved combat state, and the same relative attacker-before-defender
    // order the uncollapsed original's own last-occurrence positions carry.
    bool attackerLeaderKilled = false;
    bool defenderLeaderKilled = false;
    // kRangedMutual: each gun that fired in the counter-battery block (AttackResult::counterBatteryShots), in
    // order, with its own VIDEO.TXT unit type and whether its shots killed the attacker's leader.
    struct CounterFire {
        int unitType = 0;
        bool attackerLeaderKilled = false;
    };
    std::vector<CounterFire> counterFire;

    CombatOutcome attackerOutcome;                     // A0, with attackerSide / attackerUnitType
    std::vector<SlotPresentation> defenderOutcomes;    // resolution order, before the attacker slots
    // A1's 00498990(1) clip, after A0's (48f42f..48f4cf runs the slots in order): its Retreat clip (498b38)
    // or its flight's Rout clip (497cdc). Absent when A1 did not break (#11 ruling B).
    std::optional<SlotPresentation> secondAttackerOutcome;

    // g_VideoClipsEnabled (av.md's `&Video Clips` toggle). false -> empty
    // clip list, modal only (matching video_PlayQueuedClips's own toggle
    // gate: the ENTIRE queue is skipped, not filtered clip-by-clip).
    bool enabled = true;
    // false: 0048e740 with zero defenders (an indirect shot whose final hex is
    // empty, P-4) -- only the Attacker-fires clip and NO kModal step;
    // 00462190/0048f7a0 (Morale/VPs, after-combat report) need a defender.
    bool hasDefender = true;
};

// One step of the built presentation sequence. Sound is deliberately NOT
// re-emitted here -- av.md's own combat-sound-timing pin: "sound genuinely
// fires before any combat math or clip selection runs", and Task 6 already
// wired that into `finalizeAttack`, upstream of wherever Task 9 calls this
// builder. kClip carries a resolved VIDEO/*.smk filename; kModal is always
// the last step (the result modal Task 9 already opens).
enum class PresentationStepKind {
    kClip,
    kModal,
};
struct PresentationStep {
    PresentationStepKind kind = PresentationStepKind::kClip;
    std::string clipFilename;  // only meaningful when kind==kClip
};

// Builds the full clip sequence for one attack resolution per av.md's
// per-wrapper table, then appends a single trailing kModal step.
//
// `input.enabled==false` returns just the kModal step -- no clips queued at
// all (see CombatPresentationInput::enabled).
//
// Every clip lookup goes through `video.selectClip`; a miss (no row for
// that Side/UnitType/Action/Terrain combination) is silently skipped, NOT
// treated as an error and NOT aborting the rest of the sequence -- av.md's
// own "not every action has a clip for every combination" pin. This is also
// where this port DEFENDS against (does not replicate) the original's own
// latent bug: `video_PlayQueuedClips` (00404260) abandons the WHOLE
// remaining queue when one already-selected clip's filename fails to
// resolve on disk (av.md: "if resolution fails, the WHOLE remaining queue
// is abandoned" -- the mechanism behind the corpus's one missing asset,
// `Us_eg_2o.smk`, silently truncating a real combat's clip sequence).
// buildCombatPresentation itself has no filesystem access (it is pure), so
// it can't reproduce that FILE-existence failure mode either way; what it
// DOES guarantee, by construction, is that a single step's clip miss (a
// `selectClip` nullopt) never stops the builder from queuing every
// LATER step -- unlike the original, which had exactly one shared failure
// path for "no row matched" and "row matched but the file is missing", and
// aborted on either. The file-existence half of this divergence (the actual
// case `Us_eg_2o.smk` triggers) is Task 9's own shell-layer job, once real
// file resolution enters the picture.
std::vector<PresentationStep> buildCombatPresentation(const CombatPresentationInput& input,
                                                       const VideoTable& video, VariantRng& variantRng);

// How the shell presents a rejected attack -- the port's mirror of 00490330 (jump
// table 4903f4). The ONE table both shell funnels read: BattleScreenInput::
// presentRefusalCue (the sound) and BattleScreen::presentAttackResult
// (the modal). AI-issued refusals present nothing; the shell checks that
// before consulting the table.
enum class RefusalPresentation {
    kPortGate,         // no original code: No_sir + modal (reason, else the fallback); the strip is never written
    kMessage,          // a message arm (004b55a0): modal `text` only -- no sound, hint strip untouched
    kNoSir,            // the default arm: audio_PlaySfx(4,1) only
    kReasonThenNoSir,  // code 5: 00464a70 already raised its own modal (the rejection reason, if any), then No_sir
    kSilent,           // code 10: bare ret
};
struct AttackRefusalFeedback {
    RefusalPresentation kind = RefusalPresentation::kPortGate;
    const char* text = nullptr;  // kMessage only
};
AttackRefusalFeedback attackRefusalFeedback(AttackRefusal code);
// The modal BattleScreen::presentAttackResult opens for a rejection, or nullopt:
// kPortGate -> `reason`, else kPortGateFallbackText; kMessage -> the table text;
// kReasonThenNoSir -> `reason` when non-empty; kNoSir and kSilent -> none.
std::optional<std::string> attackRefusalModalText(AttackRefusal code, const std::string& reason);

// The port's own fallback for a port-only gate with an empty reason (port text, no original string).
inline constexpr const char* kPortGateFallbackText = "Sir, there is no chance of attacking that enemy at this range.";
// Port text (no original string): stale consent (Charge, indirect fire, flank WARNING) or a
// plan that changed before execution.
inline constexpr const char* kAttackChangedReason = "Sir, this attack has changed. Issue a new order.";
// Rally (RT_STRING 199, 201..204). A continuation starting with a space joins
// the preceding line. Other resource line breaks stay in the message.
inline constexpr const char* kRallyNotEnoughMpText =
    "Sir, you already tried that once.\nThe men just will not do it.";
inline constexpr const char* kRallyInsufficientMoraleFormat =
    "%d Army morale points are needed.  You have %d.\nUnable to rally";
inline constexpr const char* kRallyConfirmSuccessFormat =
    "You might talk them into reforming, General, but it will take %d Army morale points to do "
    "it.\nDo you wish to try?";
inline constexpr const char* kRallyConfirmFailureFormat =
    "%s still doesn't want to fight.\nYour glib tongue may impress them, however.\nSpend %d Army "
    "Morale Points to gain 5 morale points?";
inline constexpr const char* kRallySuccessFormat =
    "To the flag, boys!\nShow them what you are made of !\n\n%s has rallied and will reform.";

// Artillery Retreat Question (RT_STRING 47, audience 2).
inline constexpr const char* kArtilleryWithdrawalText =
    "Defender: Will you withdraw your artillery,\nwhile the bombardment is just startin'?";

// Artillery Duel Question (RT_STRING 50, audience 2).
inline constexpr const char* kCounterBatteryText = "Defender: Should we counterfire the enemy's battery?";

// 00462cf0's leader boxes (#48; slots from 0041a570: 0xd..0x12 hold ids 14..19, 0x181 id 384). The
// body depends on the band and on whether the struck unit's side is g_CurrentPlayer (+0xb4 ==
// [0x5f3164]): notice 0x78 (audience 1, title 382 "NOTICE") at health 0 (14 / acting 15, 462d83..462dc1)
// and 1..40 (17 / acting 16, 462d11..462d58); Yes/No 0x67 (audience 2 / acting 3, title 384 "Leader
// Replacement Question", not rendered: ConfirmModal has no title, the Charge precedent) at 41..60
// (18 / acting 19, 462de4..462e29).
inline constexpr const char* kLeaderKilledText =
    "The defending general received mortal wound,\nand has been replaced by his second-in-command.";
inline constexpr const char* kLeaderKilledActingText =
    "The attacking general fell to a lucky shot,\nand was replaced by his aide.";
inline constexpr const char* kLeaderWoundedActingText =
    "The attacking general was carried back to the field hospital.\nHis replacement was sent up, double quick.";
inline constexpr const char* kLeaderWoundedText =
    "The defending general was gravely wounded.\nHis second-in-command has taken over.";
inline constexpr const char* kLeaderReplacementQuestionText =
    "Sir, our leader is badly wounded,\nand is unfit to command his men.\n"
    "Should we send him to the hospital and replace him?";
inline constexpr const char* kLeaderReplacementQuestionActingText =
    "Sir, your wounds are too severe to move you or the unit.\nShould I send for your replacement?";
// The body for a leader struck at `health` (0..60) on a unit of `side`.
inline const char* leaderCasualtyText(int health, int side, int currentSide) {
    const bool acting = side == currentSide;
    if (health <= 0) return acting ? kLeaderKilledActingText : kLeaderKilledText;
    if (health <= 40) return acting ? kLeaderWoundedActingText : kLeaderWoundedText;
    return acting ? kLeaderReplacementQuestionActingText : kLeaderReplacementQuestionText;
}

// 00475450's move-time 0x67 (#457): body slot 0x2d (0x5e0b64) <- id 46 (41a78c), audience 3, buttons 4
// (Yes/No), title slot 0x17f (0x5e10ac) 382 "NOTICE", not rendered (ConfirmModal has no title).
// Keep the leading space on the third line.
inline constexpr const char* kWoundedLeaderMoveQuestionText =
    "Sir, you are too wounded to move anywhere\nbut the hospital. Can I call up your replacement,\n"
    " to git the boys movin' again?";

// Charge (RT_STRING 36, 37, 39, 44). Keep the trailing space on the first line of 39.
inline constexpr const char* kChargeInsufficientMoraleText =
    "You can not talk those boys into chargin' now.\nGive 'em some time to recover,\nor win some "
    "real victories and raise the Army's morale.";
inline constexpr const char* kChargeConfirmFormat =
    "They will do it for you, Sir,\nbut you need to put your silver tongue to work.\n(%d Army "
    "morale points needed to charge).";
inline constexpr const char* kChargeLosingHeartText =
    "Sir, these lads might have \ncharged for you earlier today,\nbut they are losing heart.\nTry "
    "again when the Army's morale is higher.";
inline constexpr const char* kChargeNotEnoughSupplyText =
    "Sir, cartridges are too low to last through a charge.\nIf we go in in line,\nwe can get off "
    "one more good volley.";

// RT_STRING texts (re/export-resources string_3.txt 40-42, string_12.txt 187), joined
// with "\n" as above. 41 keeps the port's existing
// single-line form (its continuation line starts with a space).
inline constexpr const char* kNoPathText =
    "Sir, there is no chance of attacking that enemy.\nTime is too short, they are too far away,\n"
    "and the countryside is unforgiving.";
inline constexpr const char* kNotWorthyText = "This unit is so beat up, they wouldn't attack a chicken coop.";
inline constexpr const char* kNoSupplyText = "What shall we do, stone them?\nWe have no cartridges!";
inline constexpr const char* kNightText =
    "Sir, I can scarce see my hand, let alone the enemy.\nNo army can fight by night.\n"
    "If you must move us, then so be it.\nI say let them as can, sleep.";

// String 668 (string_42.txt; cache slot 0x1f2, 0x5e1278, from 0041a570's 0041cb10(0x29c, 0x1f2)), with the
// table's line breaks and its double space: 0045bd70's no-path NOTICE for a deployed battery, 00483e50(0x66, 3,
// 0, title 382 "NOTICE", body) at 45be53. kWithdrawalPrompt below is its 0x74 sibling.
inline constexpr const char* kBatteryCannotMoveText =
    "General, this battery is not equipped\nwith weapons capable of  indirect fire attacks.\n"
    "Order them to attack a spotted enemy unit\nwithin range or have them change formation to move.";

// String 189, modal 0x74 (45c19e..45c1bf).
inline constexpr const char* kWithdrawalPrompt =
    "If these boys can move at all, it will be to the rear.\n"
    "Should they try to retreat wherever they can?";

// String 406 (cache slot 0x1b2, filled at 41c101), sprintf'd with the value at 45ca1a..45ca2d. Empty
// title, Yes/No (00483e50(0x76, 3, 4, "", buf), 45ca3f..45ca4f).
inline constexpr const char* kBoardExitPromptFormat = "Do you wish to exit the board for %d victory points?";

// string_1.txt id 10 -- the body of WARNING modal 0x65 (00416c10 416d7a..416d9f; title
// string 383 "WARNING", not rendered: ConfirmModal has no title field, the
// kChargeConfirmFormat precedent).
inline constexpr const char* kFlankWarningText =
    "Sir, if we do not capture the enemy position,\nthe brigade has no safe place to fall back,\n"
    "and will surely break and run.\nAre you sure you want the boys to\ncarry out this attack?";

// string_2.txt id 28: the NOTICE 00498be0 shows when a defender retreats.
inline constexpr const char* kDefenderRetreatedText = "Sir, the defender's men have given up their ground.";
// The NOTICE 00498be0 shows when a trapped defender is destroyed: string_2.txt id 31
// after an adjacent attack, string_3.txt id 33 otherwise (battle_screen.cpp). Id 33 has a line break
// after its first sentence (#150).
inline constexpr const char* kTrappedSurrenderedText = "The brigade had no choice but to surrender.";
inline constexpr const char* kTrappedDesertedText = "That unit's men could not take any more.\nThey have all deserted.";
// string_2.txt id 29 (cache slot 0x1c, 0x5e0b20): the NOTICE body (class 3) 00498990
// shows at 498b40..498b53 for each attacker slot that withdraws with slot outcome 1
// (an AttackResult::attackerBreaks entry of kind kRetreat: A0, then A1).
inline constexpr const char* kAttackersWithdrewText =
    "The defensive volley was too much,\nThe attackers withdrew, and the defenders\n"
    "were barely bloodied at all.";

// The order ladders' success-path notices (combat.md Stage 16 T1 Q2): 00483e50(0x66, 3, 0, title,
// body) in 00490430 and 00491260. The title ids index string_24/25.txt, the
// bodies string_2/4.txt (slots from 0041a570).
inline constexpr int kNoticeTitleId = 382;          // string_24.txt
inline constexpr int kSurpriseAttackTitleId = 385;  // string_25.txt
inline constexpr int kAttackFromBehindId = 20;      // string_2.txt, slot 0x13
inline constexpr int kCaughtBritchesDownId = 21;    // string_2.txt, slot 0x14
inline constexpr int kNoAmmunitionId = 26;         // string_2.txt, slot 0x19
inline constexpr int kCaughtLimberedUpId = 48;      // string_4.txt, slot 0x2f
inline constexpr int kNoShellsId = 49;             // string_4.txt, slot 0x30
inline constexpr const char* kNoticeTitleText = "NOTICE";
inline constexpr const char* kSurpriseAttackTitleText = "SURPRISE ATTACK !!!";
inline constexpr const char* kAttackFromBehindText =
    "The attack is coming from behind.\nDefender: brace yourself for heavy casualties.";
inline constexpr const char* kCaughtBritchesDownText = "We have caught 'em with their britches down boys, have at 'em!";
inline constexpr const char* kCaughtLimberedUpText = "We have caught them limbered up!\nButcher them, men!";
inline constexpr const char* kNoAmmunitionText =
    "The defenders have no ammunition,\nand are looking for a hole to hide in.";
inline constexpr const char* kNoShellsText = "The cannons being attacked cannot return fire.\nThe unit has no shells.";
const char* ladderNoticeTitle(int stringId);  // 382 / 385, else nullptr
const char* ladderNoticeBody(int stringId);   // 20 / 21 / 26 / 48 / 49, else nullptr

// 00497760's notices (Stage 44, pins-rout-body.md §5; RoutNotice's ids): 00483e50 with title 382 "NOTICE" or
// 383 "WARNING" (string_24.txt) and body 255 (string_16.txt, the early delete), 167 (string_11.txt, the
// no-path removal) or 257 (string_17.txt, fled to the supply train), with the tables' line breaks.
inline constexpr int kWarningTitleId = 383;     // string_24.txt
inline constexpr int kRoutEarlyDeleteId = 255;  // slot 0x0ff, 0x5e0eac
inline constexpr int kRoutNoPathId = 167;       // slot 0x0a7, 0x5e0d4c
inline constexpr int kRoutFledId = 257;         // slot 0x101, 0x5e0eb4
inline constexpr const char* kWarningTitleText = "WARNING";
inline constexpr const char* kRoutEarlyDeleteText =
    "A brigade done run back to their farms, General.\nWe'll not see them again for this battle.";
inline constexpr const char* kRoutFledText =
    "General, the brigade has fled to the supply train.\nIf we do not get control of them quick, they'll\n"
    "run all the way back to their farms.";
const char* routNoticeTitle(int stringId);  // 382 / 383, else nullptr
// 255 / 167 / 257, else nullptr. 167 is the routed move refusal's string (movement.h kRoutedMoveRefusal):
// string_11.txt breaks it before " we are running", and the port keeps it on one line, the space the table
// already carries standing for the break, so the refusal and the notice show the same text.
const char* routNoticeBody(int stringId);

}  // namespace cwg2
