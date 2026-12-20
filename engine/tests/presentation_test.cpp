// Tests for rules/presentation.h (Stage 7 Task 8): the pure combat-
// presentation sequence builder, encoding av.md's "Per-wrapper call-site
// table" (the four `do_the_combat` wrappers' own `video_QueueCombatClip`
// sequences) plus the shared retreat/destroy-resolution coda.
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <set>
#include <string>
#include <vector>

#include "corpus_util.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/spread.h"
#include "gamedata/videotable.h"
#include "rules/presentation.h"

using namespace cwg2;

namespace {

// One clip per (side, action, terrain) combination the tests below need,
// named so a wrong side/action/terrain reads as an obviously wrong string
// in a failing assertion. unitType is always 0 (kInfEng) and exact (no
// wildcard row) -- bucket-matching itself is videotable_test.cpp's job, not
// this file's.
std::string clipName(VideoSide side, VideoAction action, VideoTerrain terrain) {
    return "c" + std::to_string(static_cast<int>(side)) + "_a" + std::to_string(static_cast<int>(action)) +
          "_t" + std::to_string(static_cast<int>(terrain)) + ".smk";
}

void addRow(VideoTable& t, VideoSide side, VideoAction action, VideoTerrain terrain) {
    VideoClipRow row;
    row.side = side;
    row.unitType = 0;
    row.action = action;
    row.terrain = terrain;
    row.clips = {clipName(side, action, terrain)};
    t.rows.push_back(std::move(row));
}

// Confederate is always the attacker, Union always the defender in these
// fixtures (arbitrary but fixed, so a wrong side reads unambiguously).
constexpr VideoSide kAtk = VideoSide::kConfederate;
constexpr VideoSide kDef = VideoSide::kUnion;

VideoTable makeFullVideoTable() {
    VideoTable t;
    addRow(t, kAtk, VideoAction::kAttackerFires, VideoTerrain::kGrass);
    addRow(t, kAtk, VideoAction::kAttackerFires, VideoTerrain::kWoods);
    addRow(t, kDef, VideoAction::kAttackerFires, VideoTerrain::kGrass);  // ranged-mutual counter-fire role-flip
    addRow(t, kDef, VideoAction::kDefenderFires, VideoTerrain::kGrass);
    addRow(t, kDef, VideoAction::kHandToHand, VideoTerrain::kGrass);
    addRow(t, kAtk, VideoAction::kCharge, VideoTerrain::kGrass);
    addRow(t, kAtk, VideoAction::kLeaderKilled, VideoTerrain::kGrass);
    addRow(t, kAtk, VideoAction::kLeaderKilled, VideoTerrain::kWoods);
    addRow(t, kDef, VideoAction::kLeaderKilled, VideoTerrain::kGrass);
    addRow(t, kDef, VideoAction::kRout, VideoTerrain::kGrass);
    addRow(t, kDef, VideoAction::kRetreat, VideoTerrain::kWoods);
    addRow(t, kAtk, VideoAction::kSurrender, VideoTerrain::kGrass);
    addRow(t, kAtk, VideoAction::kDestroyEnemyUnit, VideoTerrain::kGrass);
    return t;
}

CombatPresentationInput baseInput() {
    CombatPresentationInput in;
    in.attackerSide = kAtk;
    in.defenderSide = kDef;
    in.attackerUnitType = 0;
    in.defenderUnitType = 0;
    in.attackerHexTerrain = VideoTerrain::kWoods;  // e74 -- deliberately DIFFERENT from e70
    in.defenderHexTerrain = VideoTerrain::kGrass;  // e70
    return in;
}

std::vector<std::string> clipsOnly(const std::vector<PresentationStep>& steps) {
    std::vector<std::string> out;
    for (const PresentationStep& s : steps) {
        if (s.kind == PresentationStepKind::kClip) out.push_back(s.clipFilename);
    }
    return out;
}

}  // namespace

TEST_CASE("buildCombatPresentation kMelee: exact sequence order [RE av.md sequence table]") {
    const VideoTable video = makeFullVideoTable();
    CombatPresentationInput in = baseInput();
    in.dispatch = CombatDispatch::kMelee;
    in.attackerLeaderKilled = true;
    in.defenderLeaderKilled = true;
    FixedVariantRng rng(0);

    const std::vector<PresentationStep> steps = buildCombatPresentation(in, video, rng);
    const std::vector<std::string> clips = clipsOnly(steps);

    // Defender-fires -> Attacker-fires (DEFENDER'S hex, the 0048aba0 quirk,
    // NOT e74=Woods) -> handtohand -> attacker-leaderkilled (collapsed to
    // its LAST checkpoint) -> Charge (unconditional) -> defender-leaderkilled
    // (collapsed to its LAST checkpoint).
    const std::vector<std::string> want = {
        clipName(kDef, VideoAction::kDefenderFires, VideoTerrain::kGrass),
        clipName(kAtk, VideoAction::kAttackerFires, VideoTerrain::kGrass),  // e70 quirk, not Woods
        clipName(kDef, VideoAction::kHandToHand, VideoTerrain::kGrass),
        clipName(kAtk, VideoAction::kLeaderKilled, VideoTerrain::kGrass),
        clipName(kAtk, VideoAction::kCharge, VideoTerrain::kGrass),
        clipName(kDef, VideoAction::kLeaderKilled, VideoTerrain::kGrass),
    };
    CHECK(clips == want);
    REQUIRE(!steps.empty());
    CHECK(steps.back().kind == PresentationStepKind::kModal);
}

TEST_CASE("MUTATION: kMelee's Defender-fires must precede Attacker-fires (swapping breaks this)") {
    // The pinned order is defender-fires THEN attacker-fires (gameplay.md
    // §2 / av.md: "sound -> defender animation -> attacker animation ->
    // result modal"). This assertion is index-exact, so a builder that
    // accidentally swapped the two calls would fail it immediately.
    const VideoTable video = makeFullVideoTable();
    CombatPresentationInput in = baseInput();
    in.dispatch = CombatDispatch::kMelee;
    FixedVariantRng rng(0);

    const std::vector<std::string> clips = clipsOnly(buildCombatPresentation(in, video, rng));
    REQUIRE(clips.size() >= 2);
    CHECK(clips[0] == clipName(kDef, VideoAction::kDefenderFires, VideoTerrain::kGrass));
    CHECK(clips[1] == clipName(kAtk, VideoAction::kAttackerFires, VideoTerrain::kGrass));
}

TEST_CASE("buildCombatPresentation kRearAttack: attacker-fires-first + e74->e70 hex switch "
         "[RE av.md sequence table]") {
    const VideoTable video = makeFullVideoTable();
    CombatPresentationInput in = baseInput();
    in.dispatch = CombatDispatch::kRearAttack;
    in.attackerLeaderKilled = true;
    in.defenderLeaderKilled = true;
    FixedVariantRng rng(0);

    const std::vector<std::string> clips = clipsOnly(buildCombatPresentation(in, video, rng));
    // Attacker-fires FIRST at e74=Woods (the ambush) -> Defender-fires at
    // e70=Grass -> Charge, unconditional, at e70 (Charge/handtohand order
    // REVERSED vs kMelee) -> defender-leaderkilled (last checkpoint, e70) ->
    // handtohand at e70 -> attacker-leaderkilled (last checkpoint, e70 --
    // NOT e74/Woods, proving the collapse lands post-Charge).
    const std::vector<std::string> want = {
        clipName(kAtk, VideoAction::kAttackerFires, VideoTerrain::kWoods),  // e74
        clipName(kDef, VideoAction::kDefenderFires, VideoTerrain::kGrass),  // e70
        clipName(kAtk, VideoAction::kCharge, VideoTerrain::kGrass),         // e70
        clipName(kDef, VideoAction::kLeaderKilled, VideoTerrain::kGrass),   // e70
        clipName(kDef, VideoAction::kHandToHand, VideoTerrain::kGrass),     // e70
        clipName(kAtk, VideoAction::kLeaderKilled, VideoTerrain::kGrass),   // e70, not Woods
    };
    CHECK(clips == want);
}

TEST_CASE("buildCombatPresentation kShortNoReturn: attacker-fires + optional defender-leaderkilled") {
    const VideoTable video = makeFullVideoTable();
    CombatPresentationInput in = baseInput();
    in.dispatch = CombatDispatch::kShortNoReturn;
    in.defenderLeaderKilled = true;
    FixedVariantRng rng(0);

    const std::vector<std::string> clips = clipsOnly(buildCombatPresentation(in, video, rng));
    const std::vector<std::string> want = {
        clipName(kAtk, VideoAction::kAttackerFires, VideoTerrain::kWoods),  // e74
        clipName(kDef, VideoAction::kLeaderKilled, VideoTerrain::kGrass),   // e70
    };
    CHECK(clips == want);
}

TEST_CASE("buildCombatPresentation kShortNoReturn: no leaderkilled clip when the fact is false") {
    const VideoTable video = makeFullVideoTable();
    CombatPresentationInput in = baseInput();
    in.dispatch = CombatDispatch::kShortNoReturn;
    FixedVariantRng rng(0);

    const std::vector<std::string> clips = clipsOnly(buildCombatPresentation(in, video, rng));
    CHECK(clips == std::vector<std::string>{clipName(kAtk, VideoAction::kAttackerFires, VideoTerrain::kWoods)});
}

TEST_CASE("buildCombatPresentation kRangedMutual: counter-fire role-flip + hex asymmetry "
         "[RE av.md sequence table]") {
    const VideoTable video = makeFullVideoTable();
    CombatPresentationInput in = baseInput();
    in.dispatch = CombatDispatch::kRangedMutual;
    in.defenderLeaderKilled = true;
    in.counterFire = {{.unitType = 0, .attackerLeaderKilled = true}};
    FixedVariantRng rng(0);

    const std::vector<std::string> clips = clipsOnly(buildCombatPresentation(in, video, rng));
    // Attacker-fires at e74 -> defender-leaderkilled at e70 -> the DEFENDER's
    // own counter-shot, coded as Attacker-fires (role-flip, av.md), at its
    // OWN hex e70 -> attacker-leaderkilled at e74 (NOT e70 -- this wrapper
    // never collapses to a shared e70, unlike kRearAttack).
    const std::vector<std::string> want = {
        clipName(kAtk, VideoAction::kAttackerFires, VideoTerrain::kWoods),  // e74
        clipName(kDef, VideoAction::kLeaderKilled, VideoTerrain::kGrass),   // e70
        clipName(kDef, VideoAction::kAttackerFires, VideoTerrain::kGrass),  // e70, role-flip
        clipName(kAtk, VideoAction::kLeaderKilled, VideoTerrain::kWoods),   // e74
    };
    CHECK(clips == want);
}

TEST_CASE("buildCombatPresentation kRangedMutual: no counter-battery block, no counter-fire clip and no "
          "attacker leaderkilled (48ee06 and 48f0d9 sit inside 48eda6..48f131, #11)", "[duel11]") {
    const VideoTable video = makeFullVideoTable();
    CombatPresentationInput in = baseInput();
    in.dispatch = CombatDispatch::kRangedMutual;
    in.attackerLeaderKilled = true;
    in.defenderLeaderKilled = true;
    FixedVariantRng rng(0);
    const std::vector<std::string> clips = clipsOnly(buildCombatPresentation(in, video, rng));
    const std::vector<std::string> want = {
        clipName(kAtk, VideoAction::kAttackerFires, VideoTerrain::kWoods),  // e74
        clipName(kDef, VideoAction::kLeaderKilled, VideoTerrain::kGrass),   // e70
    };
    CHECK(clips == want);
}

TEST_CASE("buildCombatPresentation kRangedMutual: each gun that fired plays its own counter-fire clip from its own "
          "unit type, and its own attacker leaderkilled (48ee06, 48f0c3..48f0d9 per slot, #459)", "[duel11]") {
    // The primary defender (slot 0) is infantry (type 0); the guns are type 2 (Stack-2 puts a gun in slot 1,
    // 495f9d..495fc0). A clip keyed on the infantry would read the type-0 row.
    VideoTable video = makeFullVideoTable();
    VideoClipRow gunRow;
    gunRow.side = kDef;
    gunRow.unitType = 2;
    gunRow.action = VideoAction::kAttackerFires;
    gunRow.terrain = VideoTerrain::kGrass;
    gunRow.clips = {"gun.smk"};
    video.rows.push_back(gunRow);
    CombatPresentationInput in = baseInput();
    in.dispatch = CombatDispatch::kRangedMutual;
    in.defenderUnitType = 0;
    in.attackerLeaderKilled = true;  // the collapsed flag is not what the per-gun clip reads
    const std::string atkLeader = clipName(kAtk, VideoAction::kLeaderKilled, VideoTerrain::kWoods);
    const std::string atkFires = clipName(kAtk, VideoAction::kAttackerFires, VideoTerrain::kWoods);
    SECTION("a gun stacked with infantry") {
        in.counterFire = {{.unitType = 2, .attackerLeaderKilled = false}};
        FixedVariantRng rng(0);
        CHECK(clipsOnly(buildCombatPresentation(in, video, rng)) == std::vector<std::string>{atkFires, "gun.smk"});
    }
    SECTION("two guns, the second kills the leader") {
        in.counterFire = {{.unitType = 2, .attackerLeaderKilled = false}, {.unitType = 2, .attackerLeaderKilled = true}};
        FixedVariantRng rng(0);
        CHECK(clipsOnly(buildCombatPresentation(in, video, rng)) ==
              std::vector<std::string>{atkFires, "gun.smk", "gun.smk", atkLeader});
    }
    SECTION("two guns, the first kills the leader") {
        in.counterFire = {{.unitType = 2, .attackerLeaderKilled = true}, {.unitType = 2, .attackerLeaderKilled = false}};
        FixedVariantRng rng(0);
        CHECK(clipsOnly(buildCombatPresentation(in, video, rng)) ==
              std::vector<std::string>{atkFires, "gun.smk", atkLeader, "gun.smk"});
    }
}

TEST_CASE("buildCombatPresentation: toggle off -> empty clip list, modal only [RE av.md]") {
    const VideoTable video = makeFullVideoTable();
    CombatPresentationInput in = baseInput();
    in.dispatch = CombatDispatch::kMelee;
    in.attackerLeaderKilled = true;
    in.defenderLeaderKilled = true;
    in.enabled = false;
    FixedVariantRng rng(0);

    const std::vector<PresentationStep> steps = buildCombatPresentation(in, video, rng);
    REQUIRE(steps.size() == 1);
    CHECK(steps[0].kind == PresentationStepKind::kModal);
}

TEST_CASE("DIVERGENCE: a mid-sequence clip miss is skipped, not abandoning the rest of the queue "
         "[defends against video_PlayQueuedClips's original abandon-whole-queue bug, av.md]") {
    // Same table as the full fixture, MINUS the melee quirk row (Confederate
    // Attacker-fires at Grass/e70) -- the second step of the kMelee
    // sequence. The original's video_PlayQueuedClips would abandon
    // everything from that point on; this port's builder must still queue
    // handtohand, Charge, and both leaderkilled clips afterwards.
    VideoTable video = makeFullVideoTable();
    std::erase_if(video.rows, [](const VideoClipRow& r) {
        return r.side == kAtk && r.action == VideoAction::kAttackerFires && r.terrain == VideoTerrain::kGrass;
    });

    CombatPresentationInput in = baseInput();
    in.dispatch = CombatDispatch::kMelee;
    in.attackerLeaderKilled = true;
    in.defenderLeaderKilled = true;
    FixedVariantRng rng(0);

    const std::vector<std::string> clips = clipsOnly(buildCombatPresentation(in, video, rng));
    // The missing Attacker-fires clip is simply absent -- everything else
    // that WOULD have followed it is still present, in order.
    const std::vector<std::string> want = {
        clipName(kDef, VideoAction::kDefenderFires, VideoTerrain::kGrass),
        clipName(kDef, VideoAction::kHandToHand, VideoTerrain::kGrass),
        clipName(kAtk, VideoAction::kLeaderKilled, VideoTerrain::kGrass),
        clipName(kAtk, VideoAction::kCharge, VideoTerrain::kGrass),
        clipName(kDef, VideoAction::kLeaderKilled, VideoTerrain::kGrass),
    };
    CHECK(clips == want);
}

TEST_CASE("buildCombatPresentation: outcome coda -- retreat uses destination terrain, "
         "surrender pairs with destroyenemyunit, defender resolves before attacker [RE av.md coda]") {
    const VideoTable video = makeFullVideoTable();
    CombatPresentationInput in = baseInput();
    in.dispatch = CombatDispatch::kShortNoReturn;  // simplest wrapper, isolates the coda
    in.defenderOutcomes = {{kDef, 0, {CombatOutcomeKind::kRetreat, VideoTerrain::kWoods, VideoTerrain::kWoods}}};
    in.attackerOutcome.kind = CombatOutcomeKind::kSurrenderDestroy;
    in.attackerOutcome.ownHexTerrain = VideoTerrain::kGrass;
    FixedVariantRng rng(0);

    const std::vector<std::string> clips = clipsOnly(buildCombatPresentation(in, video, rng));
    const std::vector<std::string> want = {
        clipName(kAtk, VideoAction::kAttackerFires, VideoTerrain::kWoods),  // e74, the wrapper's own sequence
        clipName(kDef, VideoAction::kRetreat, VideoTerrain::kWoods),        // defender coda, destination terrain
        clipName(kAtk, VideoAction::kSurrender, VideoTerrain::kGrass),      // attacker coda
        clipName(kAtk, VideoAction::kDestroyEnemyUnit, VideoTerrain::kGrass),
    };
    CHECK(clips == want);
}

TEST_CASE("buildCombatPresentation queues Retreat before a routed defender flees (#291)") {
    VideoTable video = makeFullVideoTable();
    addRow(video, kDef, VideoAction::kRout, VideoTerrain::kWoods);
    auto in = baseInput();
    in.dispatch = CombatDispatch::kShortNoReturn;
    in.defenderOutcomes = {{kDef, 0, {CombatOutcomeKind::kRout, VideoTerrain::kWoods}, true}};
    FixedVariantRng rng(0);
    auto clips = [&] { return clipsOnly(buildCombatPresentation(in, video, rng)); };
    std::vector<std::string> want{
        clipName(kAtk, VideoAction::kAttackerFires, VideoTerrain::kWoods),
        clipName(kDef, VideoAction::kRetreat, VideoTerrain::kWoods),
        clipName(kDef, VideoAction::kRout, VideoTerrain::kWoods)};
    CHECK(clips() == want);
    in.defenderOutcomes.front().outcome.kind = CombatOutcomeKind::kNone;  // early deletion
    want.pop_back();
    CHECK(clips() == want);
    in.enabled = false;
    CHECK(clips().empty());
}

TEST_CASE("Each defender keeps its own clip pair before the attacker", "[stack328]") {
    VideoTable video = makeFullVideoTable();
    addRow(video, kDef, VideoAction::kRetreat, VideoTerrain::kGrass);
    for (auto action : {VideoAction::kSurrender, VideoAction::kDestroyEnemyUnit}) {
        addRow(video, kDef, action, VideoTerrain::kGrass);
        video.rows.back().unitType = 4;
    }
    auto in = baseInput();
    in.dispatch = CombatDispatch::kShortNoReturn;
    in.defenderOutcomes = {{kDef, 4, {CombatOutcomeKind::kSurrenderDestroy}},
                           {kDef, 0, {CombatOutcomeKind::kRout}, true}};
    in.attackerOutcome.kind = CombatOutcomeKind::kSurrenderDestroy;
    FixedVariantRng rng(0);
    const std::vector<std::string> want{
        clipName(kAtk, VideoAction::kAttackerFires, VideoTerrain::kWoods),
        clipName(kDef, VideoAction::kSurrender, VideoTerrain::kGrass),
        clipName(kDef, VideoAction::kDestroyEnemyUnit, VideoTerrain::kGrass),
        clipName(kDef, VideoAction::kRetreat, VideoTerrain::kGrass),
        clipName(kDef, VideoAction::kRout, VideoTerrain::kGrass),
        clipName(kAtk, VideoAction::kSurrender, VideoTerrain::kGrass),
        clipName(kAtk, VideoAction::kDestroyEnemyUnit, VideoTerrain::kGrass)};
    CHECK(clipsOnly(buildCombatPresentation(in, video, rng)) == want);
}

TEST_CASE("#11: A1's 00498990(1) clip follows A0's, with A1's own type; the counter-fire leaderkilled clip keeps "
          "A0's type whoever's leader fell [RE 48f42f..48f4cf, 498b38, 497cdc, 48f0d9]",
          "[a1shell]") {
    // A0 is a battery (type 2), A1 its infantry stack mate (type 0). Type-2 rows are named for A0.
    VideoTable video = makeFullVideoTable();
    const auto addTyped = [&](int unitType, VideoAction action, VideoTerrain terrain, std::string clip) {
        VideoClipRow row;
        row.side = kAtk;
        row.unitType = unitType;
        row.action = action;
        row.terrain = terrain;
        row.clips = {std::move(clip)};
        video.rows.push_back(std::move(row));
    };
    addTyped(2, VideoAction::kAttackerFires, VideoTerrain::kWoods, "a0fires.smk");
    addTyped(2, VideoAction::kLeaderKilled, VideoTerrain::kWoods, "a0leader.smk");
    addTyped(2, VideoAction::kRetreat, VideoTerrain::kGrass, "a0retreat.smk");
    addTyped(2, VideoAction::kRout, VideoTerrain::kGrass, "a0rout.smk");
    addTyped(0, VideoAction::kRetreat, VideoTerrain::kWoods, "a1retreat.smk");
    addTyped(0, VideoAction::kRout, VideoTerrain::kGrass, "a1rout.smk");
    CombatPresentationInput in = baseInput();
    in.dispatch = CombatDispatch::kRangedMutual;
    in.attackerUnitType = 2;
    in.counterFire = {{.unitType = 0, .attackerLeaderKilled = true}};  // A1's leader, say: 48f0d9 pushes A0
    const std::string gun = clipName(kDef, VideoAction::kAttackerFires, VideoTerrain::kGrass);
    const auto clips = [&] {
        FixedVariantRng rng(0);
        return clipsOnly(buildCombatPresentation(in, video, rng));
    };
    SECTION("battery withdraws, mate routs") {
        in.attackerOutcome = {CombatOutcomeKind::kRetreat, VideoTerrain::kGrass, VideoTerrain::kGrass};
        in.secondAttackerOutcome = SlotPresentation{kAtk, 0, {CombatOutcomeKind::kRout, VideoTerrain::kGrass}};
        CHECK(clips() == std::vector<std::string>{"a0fires.smk", gun, "a0leader.smk", "a0retreat.smk", "a1rout.smk"});
    }
    SECTION("battery routs, mate withdraws to its own placement hex") {
        in.attackerOutcome = {CombatOutcomeKind::kRout, VideoTerrain::kGrass};
        in.secondAttackerOutcome =
            SlotPresentation{kAtk, 0, {CombatOutcomeKind::kRetreat, VideoTerrain::kGrass, VideoTerrain::kWoods}};
        CHECK(clips() == std::vector<std::string>{"a0fires.smk", gun, "a0leader.smk", "a0rout.smk", "a1retreat.smk"});
    }
    SECTION("battery holds, mate withdraws") {
        in.secondAttackerOutcome =
            SlotPresentation{kAtk, 0, {CombatOutcomeKind::kRetreat, VideoTerrain::kGrass, VideoTerrain::kWoods}};
        CHECK(clips() == std::vector<std::string>{"a0fires.smk", gun, "a0leader.smk", "a1retreat.smk"});
    }
    SECTION("no A1 break") {
        CHECK(clips() == std::vector<std::string>{"a0fires.smk", gun, "a0leader.smk"});
    }
}

TEST_CASE("buildCombatPresentation: kNone outcome queues nothing for that role") {
    const VideoTable video = makeFullVideoTable();
    CombatPresentationInput in = baseInput();
    in.dispatch = CombatDispatch::kShortNoReturn;
    // Both outcomes default-constructed to kNone.
    FixedVariantRng rng(0);

    const std::vector<std::string> clips = clipsOnly(buildCombatPresentation(in, video, rng));
    CHECK(clips == std::vector<std::string>{clipName(kAtk, VideoAction::kAttackerFires, VideoTerrain::kWoods)});
}

TEST_CASE("buildCombatPresentation with zero defenders: Attacker-fires only, no modal [RE 0048e740:95]") {
    const VideoTable video = makeFullVideoTable();
    CombatPresentationInput in = baseInput();
    in.dispatch = CombatDispatch::kRangedMutual;
    in.hasDefender = false;
    FixedVariantRng rng(0);
    const std::vector<PresentationStep> steps = buildCombatPresentation(in, video, rng);
    REQUIRE(steps.size() == 1);
    CHECK(steps[0].kind == PresentationStepKind::kClip);
    CHECK(steps[0].clipFilename == clipName(kAtk, VideoAction::kAttackerFires, VideoTerrain::kWoods));  // e74
    in.enabled = false;
    CHECK(buildCombatPresentation(in, video, rng).empty());  // no trailing kModal (00462190/0048f7a0 gated)
}

TEST_CASE("Stage 46: the trapped-unit notices are strings 31 and 33 verbatim, 33's line break included (#150)") {
    CHECK(std::string(kTrappedSurrenderedText) == "The brigade had no choice but to surrender.");
    CHECK(std::string(kTrappedDesertedText) == "That unit's men could not take any more.\nThey have all deserted.");
}

TEST_CASE("corpus: with the shipped VIDEO.TXT and WEAPON.TXT every live wrapper queues at least one clip "
          "[RE 00404260 enters video mode before its count test]",
          "[corpus][stage55]") {
    // 00404260 calls video_EnterVideoMode (sounds stopped, music paused) before it tests g_QueuedClipCount, and
    // an empty queue never reaches video_ExitVideoMode. This checks that branch cannot be reached in play: every
    // dispatch's unconditional lookups (no leader killed, no retreat) hit a row for every side, unit class and
    // terrain, except an HQ (class 4) attacking by the Range 1 or Range > 1 wrappers or the no-defender shot,
    // and no HQ weapon has a Range above 0, so an HQ attacks only by 0048aba0 / 0048c510.
    namespace fs = std::filesystem;
    const fs::path root = cwg2::test::corpusDataRoot();
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const VideoTable video = loadVideoTable(paths.spreadDir() / "VIDEO.TXT");
    const SpreadTable unitTypes = loadSpreadTable(paths.spreadDir() / "UNITTYPE.TXT");
    const SpreadTable weapons = loadSpreadTable(paths.spreadDir() / "WEAPON.TXT");

    std::set<int> classes, hqTypes;
    const int idCol = findColumn(unitTypes, "ID"), classCol = findColumn(unitTypes, "class");
    for (int r = 0; r < int(unitTypes.rows.size()); ++r) {
        const int cls = cellIntAt(unitTypes, r, classCol, -1);
        if (cls < 0) continue;
        classes.insert(cls);
        if (cls == 4) hqTypes.insert(cellIntAt(unitTypes, r, idCol, -1));
    }
    REQUIRE(hqTypes.size() == 4);
    const int wTypeCol = findColumn(weapons, "UnitType"), rangeCol = findColumn(weapons, "Range");
    int hqWeapons = 0;
    for (int r = 0; r < int(weapons.rows.size()); ++r) {
        if (!hqTypes.count(cellIntAt(weapons, r, wTypeCol, -1))) continue;
        ++hqWeapons;
        CHECK(cellIntAt(weapons, r, rangeCol, -1) == 0);
    }
    CHECK(hqWeapons > 0);

    StdVariantRng rng(0);
    const VideoTerrain terrains[] = {VideoTerrain::kGrass, VideoTerrain::kWoods, VideoTerrain::kFort};
    const CombatDispatch dispatches[] = {CombatDispatch::kMelee, CombatDispatch::kRearAttack,
                                         CombatDispatch::kShortNoReturn, CombatDispatch::kRangedMutual};
    int empty = 0;
    for (const int atkSide : {0, 1})
        for (const int atkClass : classes)
            for (const int defClass : classes)
                for (const VideoTerrain at : terrains)
                    for (const VideoTerrain dt : terrains)
                        for (int d = 0; d < 5; ++d) {
                            const bool hqRanged = atkClass == 4 && d >= 2;  // d 4: the no-defender shot
                            CombatPresentationInput in;
                            in.dispatch = dispatches[d < 4 ? d : 3];
                            in.hasDefender = d < 4;
                            in.attackerSide = VideoSide(atkSide);
                            in.defenderSide = VideoSide(1 - atkSide);
                            in.attackerUnitType = int(*videoUnitTypeBucket(atkClass));
                            in.defenderUnitType = int(*videoUnitTypeBucket(defClass));
                            in.attackerHexTerrain = at;
                            in.defenderHexTerrain = dt;
                            if (buildCombatPresentation(in, video, rng).empty() && !hqRanged) ++empty;
                        }
    CHECK(empty == 0);
}
