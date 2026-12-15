// Prefs persistence (shell/prefs.h): captured defaults, round-trip, and the
// two "never fatal" paths — missing file and malformed file both yield defaults
// without throwing.
#include <catch2/catch_test_macros.hpp>

#include <fstream>

#include "shell/prefs.h"
#include "shell_test_util.h"

using namespace cwg2;
using cwg2::test::TempDir;

namespace {

// The captured screenshot (06-options.png) defaults, asserted in one place so a
// drift shows up as a single failing case.
void checkCapturedDefaults(const Prefs& p) {
    CHECK(p.difficulty == Difficulty::Beginner);
    CHECK(p.fullVisibility);
    CHECK_FALSE(p.lineOfSight);
    CHECK(p.lineOfFire);
    CHECK(p.timeLimit == TimeLimit::None);
    CHECK(p.music == MusicMode::Historical);
    CHECK(p.combatReport == CombatReport::Always);
    CHECK(p.soundFx);
    CHECK(p.videoClips);
    CHECK_FALSE(p.turnSeparators);
    // 49f44d sets [0x5f3e05] = 1, then 004855a0 reads the shipped flags.cfg over it: byte 0x15 = 0
    // (stage45-pins-unit-cycling.md A1).
    CHECK_FALSE(p.autoSelectNextUnit);
    CHECK(p.autoResolutionSwitching);
    CHECK(p.scrollSpeed == 0);
    CHECK(p.moveSpeed == 0);
    CHECK_FALSE(p.parchmentDialogs);
    CHECK_FALSE(p.hideWPInstructions);  // Stage 42: the Armory's tips show until answered No
}

}  // namespace

TEST_CASE("a default-constructed Prefs matches the captured screenshot") {
    checkCapturedDefaults(Prefs{});
}

TEST_CASE("loading a missing file yields the captured defaults, no throw") {
    TempDir tmp{"prefs_missing"};
    Prefs p;
    REQUIRE_NOTHROW(p = Prefs::load(tmp / "does_not_exist.ini"));
    checkCapturedDefaults(p);
}

TEST_CASE("save then load round-trips every field") {
    TempDir tmp{"prefs_roundtrip"};
    const auto path = tmp / "prefs.ini";

    Prefs w;
    w.difficulty = Difficulty::Advanced;
    w.fullVisibility = false;
    w.lineOfSight = true;
    w.lineOfFire = false;
    w.timeLimit = TimeLimit::Min20;
    w.music = MusicMode::Random;
    w.combatReport = CombatReport::OnlyDefend;
    w.soundFx = false;
    w.videoClips = false;
    w.turnSeparators = true;
    w.autoSelectNextUnit = true;
    w.autoResolutionSwitching = false;
    w.scrollSpeed = 75;
    w.moveSpeed = 150;
    w.hideWPInstructions = true;
    w.parchmentDialogs = true;
    REQUIRE(w.save(path));

    const Prefs r = Prefs::load(path);
    CHECK(r.difficulty == Difficulty::Advanced);
    CHECK_FALSE(r.fullVisibility);
    CHECK(r.lineOfSight);
    CHECK_FALSE(r.lineOfFire);
    CHECK(r.timeLimit == TimeLimit::Min20);
    CHECK(r.music == MusicMode::Random);
    CHECK(r.combatReport == CombatReport::OnlyDefend);
    CHECK_FALSE(r.soundFx);
    CHECK_FALSE(r.videoClips);
    CHECK(r.turnSeparators);
    CHECK(r.autoSelectNextUnit);
    CHECK_FALSE(r.autoResolutionSwitching);
    CHECK(r.scrollSpeed == 75);
    CHECK(r.moveSpeed == 150);
    CHECK(r.hideWPInstructions);
    CHECK(r.parchmentDialogs);
}

TEST_CASE("save creates missing parent directories") {
    TempDir tmp{"prefs_mkdir"};
    const auto path = tmp / "nested" / "deeper" / "prefs.ini";
    REQUIRE(Prefs{}.save(path));
    CHECK(std::filesystem::exists(path));
}

TEST_CASE("a malformed file yields defaults without throwing") {
    TempDir tmp{"prefs_malformed"};
    const auto path = tmp / "prefs.ini";
    {
        std::ofstream out(path);
        out << "this is not = valid ini\n@@@ garbage line with no key\n";
    }
    Prefs p;
    REQUIRE_NOTHROW(p = Prefs::load(path));
    checkCapturedDefaults(p);
}

TEST_CASE("out-of-range and non-numeric values fall back per key") {
    TempDir tmp{"prefs_partial"};
    const auto path = tmp / "prefs.ini";
    {
        std::ofstream out(path);
        // A valid file whose values are individually bad: enum out of range,
        // non-numeric bool, speed past the clamp. Each reverts to its default;
        // the one good key (music=2) survives.
        out << "difficulty=9\n"
            << "music=2\n"
            << "soundFx=maybe\n"
            << "scrollSpeed=99999\n"
            << "moveSpeed=-5\n";
    }
    const Prefs p = Prefs::load(path);
    CHECK(p.difficulty == Difficulty::Beginner);   // 9 out of [0,2] -> default
    CHECK(p.music == MusicMode::Alternate);        // 2 is valid, kept
    CHECK(p.soundFx);                              // "maybe" -> default true
    CHECK(p.scrollSpeed == Prefs::kMaxSpeed);      // clamped to 150
    CHECK(p.moveSpeed == 0);                       // clamped up to 0
}

TEST_CASE("Stage 45: Auto-Select Next Unit defaults off, and a file's own value survives", "[stage45][auto]") {
    TempDir tmp{"prefs_autoselect"};
    const auto loadText = [&](const char* name, const char* text) {
        const auto path = tmp / name;
        {
            std::ofstream out(path);
            out << text;
        }
        return Prefs::load(path);
    };
    CHECK_FALSE(loadText("absent.ini", "soundFx=1\n").autoSelectNextUnit);  // the key missing: off, as shipped
    CHECK_FALSE(loadText("off.ini", "autoSelectNextUnit=0\n").autoSelectNextUnit);
    CHECK(loadText("on.ini", "autoSelectNextUnit=1\n").autoSelectNextUnit);
}
