#pragma once

#include <filesystem>
#include <string>

namespace cwg2 {

// Persisted shell options, including the Options dialog settings
// (template 0xbe, re/notes/shellflow.md row 7). The
// original stores these in per-option globals (ui.md "Options" section:
// DAT_005f3df8 difficulty, DAT_005f3de0 time limit, DAT_005f3e02 music, the
// speed pair DAT_005f3df2/df3, ...); our shell persists them to an INI so a
// choice survives a restart. Defaults below MUST match the captured screenshot
// (06-options.png): a fresh install shows exactly these.
//
// Persistence is never fatal: a missing file yields defaults, a malformed file
// yields defaults (no throw), and a failed save returns false without throwing.

enum class Difficulty { Beginner = 0, Intermediate = 1, Advanced = 2 };
// Minutes, in the template's radio order (ids 0x4e1..0x4e6): none/5/10/15/20/30.
enum class TimeLimit { None = 0, Min5, Min10, Min15, Min20, Min30 };
// Radio order (ids 0x4ee..0x4f2): No Music / Historical / Alternate / Random.
enum class MusicMode { None = 0, Historical, Alternate, Random };
// "Show After Combat Report?" order: Always / Never / Only Attack / Only Defend.
enum class CombatReport { Always = 0, Never, OnlyAttack, OnlyDefend };

struct Prefs {
    // --- "Must be set prior to play" column -------------------------------
    Difficulty difficulty = Difficulty::Beginner;
    bool fullVisibility = true;
    bool lineOfSight = false;
    bool lineOfFire = true;
    TimeLimit timeLimit = TimeLimit::None;

    // --- "Can be changed during play" column ------------------------------
    MusicMode music = MusicMode::Historical;
    CombatReport combatReport = CombatReport::Always;
    bool soundFx = true;
    bool videoClips = true;
    bool turnSeparators = false;
    // Off as shipped: startup 0041a250 runs 0049f370 ([0x5f3e05] = 1 at 49f44d) and then 004855a0, which
    // reads flags.cfg's 0x1f bytes over 0x5f3df0; the shipped WIN95/flags.cfg has byte 0x15 = 0, the
    // unticked box of re/oracle/06-options.png. Stage 45 reads its selection half: an order that leaves
    // the unit nothing more to do issues Skip Unit (BattleScreen).
    bool autoSelectNextUnit = false;
    bool autoResolutionSwitching = true;

    // Arrow-slider speeds, 0 = Fastest (left end) .. kMaxSpeed = Slowest. The
    // original clamps its two speed scrollbars to 0..150 (ui.md); the capture
    // shows both at the Fastest end.
    static constexpr int kMaxSpeed = 150;
    int scrollSpeed = 0;
    int moveSpeed = 0;

    // Stage 42: civilwar.ini [main] hideWPInstructions (pins-armory-screen.md §5.1). The Armory's tips
    // modal (string 721) shows while this is false; answering No sets it (00486b50's write).
    bool hideWPInstructions = false;

    // Port-only preference in prefs.ini. The default keeps the Win95 dialog chrome.
    bool parchmentDialogs = false;

    // ~/Library/Application Support/CWG2/prefs.ini (macOS-idiomatic). Falls back
    // to "prefs.ini" in the cwd if $HOME is unset.
    static std::filesystem::path defaultPath();

    // Reads path into a fresh Prefs. Missing or malformed file -> all defaults,
    // never throws. Unknown/garbage values for a single key fall back to that
    // key's default (a partial or hand-edited file degrades gracefully).
    static Prefs load(const std::filesystem::path& path);

    // Writes every field as key=value, creating parent directories. Returns
    // false on any I/O failure; never throws.
    bool save(const std::filesystem::path& path) const;
};

// The rules layer's difficulty, DAT_005f3df8's int value (0/1/2 = Beginner/Intermediate/
// Advanced), 0 when no prefs are attached: the one shell read for every rules caller.
inline int rulesDifficulty(const Prefs* prefs) { return prefs ? static_cast<int>(prefs->difficulty) : 0; }

// Stage 9 Task 4: where a real save game lives --
// `~/Library/Application Support/CWG2/SAVEGAME/` (beside `Prefs::defaultPath`'s
// own `prefs.ini`, same $HOME-unset fallback idiom: `SAVEGAME/` in the cwd for
// a stripped test env). Deliberately NOT the corpus `iso/CWG2DATA/SAVEGAME/`
// tree (`GameDataPaths::saveDir()`) -- spec Decision 8: user data stays out of
// the game-files tree, and the corpus's own `TUTOR1`/`TUTOR2` samples must
// never show up in a real player's save list. A free function, not a member,
// since (unlike Prefs) there's no struct to hang it off -- callers needing a
// test-injectable override follow `AppContext::prefsPath`'s own idiom
// (`screen.h`): `AppContext::userSaveDir` holds the RESOLVED path a screen
// actually reads/writes through, set once by main() to this function's
// result; a test sets it directly to a temp dir and never calls this function
// at all, so nothing here ever needs its own override parameter.
std::filesystem::path userSaveDir();

}  // namespace cwg2
