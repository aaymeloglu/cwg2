#pragma once

#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "rules/ai_planner.h"
#include "rules/battle_state.h"

namespace cwg2 {

// Save format version (Stage 9 spec Decision 2: native-first, `.SAF`-aligned
// INI format). Bumped only for a change that breaks the "unknown keys
// tolerated, missing keys default" forward-compat contract `parseSaveText`
// implements -- a merely-additive key does NOT need a bump.
inline constexpr int kSaveFormatVersion = 1;

// One saved battle: a full `BattleState` snapshot plus the app/shell-level
// bits (`BattleModel`/`BattleScreen`/`AiTurnDriver`) needed to resume play
// exactly where it was left off. Everything here is plain data -- this
// struct itself does no I/O and depends on nothing SDL/render/ui (shell/'s
// own layering rule: this file may use rules/+gamedata/ only).
struct SaveGame {
    int version = kSaveFormatVersion;
    std::string scenarioStem;  // manifest reference, e.g. "BULL1" (the .NSC stem)
    std::string displayName;   // the save's own DOS-8.3 name, e.g. "MYSAVE"
    BattleState state;
    int playerSide = 0;  // BattleModel::playerSide -- the human's own side
    bool night = false;
    std::optional<int> selectedUnit;
    std::array<bool, 2> aiControlled{false, false};
    // Opaque mt19937 stream dumps (Task 3 gives `StdRng` the
    // serializeState()/deserializeState() pair this file just carries
    // through as text; save_file itself never touches rules/rng.h). Empty
    // means "not yet captured" -- a `SaveGame` built directly by this task's
    // own tests without a live `Rng`, not a malformed save.
    std::string rngState, aiRngState;
    // `AiTurnDriver::previousPlans()[side]` (spec Decision 6: the AI's
    // sticky groups and persisted global strategy survive a reload instead
    // of silently rebuilding from scratch). nullopt for a side that hasn't
    // planned yet this battle (or isn't AI-controlled).
    std::array<std::optional<AiPlan>, 2> aiPlans;
    // Stage 9 T3 fix round (coordinator-ruled 76781e4, T3 spec-review
    // catch): per-hex occupant ORDER, one (hexId, unit indices in LIVED
    // order) pair for every hex `state` currently holds 2+ occupants on --
    // a hex with 0-1 occupants has no entry. `state.unitsByHex_`'s own
    // MEMBERSHIP is definitionally reconstructible from `units[i].hexId`
    // (`BattleState::rebuildUnitIndex`), but WHICH occupant arrived first
    // is arrival history, not a function of hexId, and it is combat-
    // consequential: `combat.cpp`'s `fixupDefenderSet` reads
    // `unitsAt(hex)[0]` as the return-fire shooter absent an
    // artillery-sort tiebreak, and `checkRearAttack` reads `occupants[0]`
    // directly -- a rebuild-only load would silently renormalize a
    // movement-formed stack to ascending-index order. Populated via
    // `BattleState::multiOccupantHexOrders()` (already sorted by hexId);
    // applied via `BattleState::applyHexOrder`/`BattleModel`'s restore
    // constructor.
    std::vector<std::pair<int, std::vector<int>>> hexOrders;
};

// Pure text <-> SaveGame, no file I/O, never throws. `writeSaveText` is a
// total function of its argument (same `SaveGame` -> byte-identical text,
// the round-trip fixpoint invariant `save_file_test.cpp` pins).
// `parseSaveText` reports malformation via `nullopt` + `*err` (non-null
// `err` gets a human-readable message) rather than throwing -- a corrupt or
// truncated save must degrade to a shell notice, never a crash (spec's
// "Failure posture").
//
// Forward-compat contract: unknown keys are TOLERATED (ignored); most
// individual keys default when absent OR unparseable (documented per
// section below, following `assets/parse_util.h`'s `parseIntLenient` atoi
// semantics: no leading digits -> 0, not the field's own struct default,
// for a key that's PRESENT but garbage; a key that's simply ABSENT gets the
// field's true struct default). The only hard failures (`nullopt`) are:
// (1) the text isn't valid `key=value`/`[section]` INI at all; (2) the
// `[save]` section or its `version`/`scenario`/`name` keys are missing;
// (3) `[save]`'s `version` key is present but not a clean whole number
// (`assets/parse_util.h`'s strict `parseInt`, unlike every OTHER numeric
// key in this file, which uses the lenient reader above -- `version` is the
// one field this file trusts enough to gate future format-compat decisions
// on, so garbage there is treated as corruption, not a stray edit); (4) a
// `[unit N]`/`[reinforcement N]`/`[leader N]`/`[ai<side> order N]`/
// `[ai<side> group N]` section a declared count promises is physically
// absent (a truncation signal -- individual FIELDS inside a section that
// DOES exist default leniently, but a whole missing section means the file
// was cut off mid-write, not merely hand-edited). The reverse -- MORE
// numbered sections physically present than a count key promises (e.g. a
// stray `[unit 5]` when `units=3`) -- is tolerated silently: only sections
// `0..count-1` are ever read, extra content past the declared count is
// unknown-content the same forward-compat rule above already covers; (5)
// (Stage 9 T3 fix round) a `[stacks]` entry whose stored occupant order
// isn't an exact permutation of that hex's own rebuilt `[unit N]`/
// `[reinforcement N]` membership -- unlike an individual unit FIELD's
// lenient default, a stack order that names a unit not actually on that
// hex (or omits one that is) can't be silently degraded to SOME default
// without risking a wrong return-fire shooter, so it's treated the same
// as a truncated section: corruption, not a stray edit.
std::string writeSaveText(const SaveGame& save);
std::optional<SaveGame> parseSaveText(const std::string& text, std::string* err);

// File I/O, `Prefs::save`'s idiom (`shell/prefs.cpp`): create parent
// directories, plain `ofstream`, bool/optional return, never throw.
bool writeSaveFile(const std::filesystem::path& path, const SaveGame& save);
std::optional<SaveGame> loadSaveFile(const std::filesystem::path& path, std::string* err);

// True iff `text` looks like one of the ORIGINAL game's own `.SAV`
// manifests (`docs/formats/sav.md`: 9 flat `key=value` pairs, no section
// headers at all -- e.g. `savegame=tutor1.saf`) rather than this port's own
// save -- spec Decision 2's detection rule: "theirs has `savegame=`; ours
// has a version marker." Used by the load-path sniff (Task 4/5) to refuse
// an original save with a clear notice instead of misparsing it (this
// port's `[unit N]`-style sections would not resemble the original's flat
// layout, but a byte-for-byte content check is more robust than relying on
// that shape difference alone).
bool looksLikeOriginalSav(const std::string& text);

}  // namespace cwg2
