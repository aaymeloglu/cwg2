#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <filesystem>
#include <string>

#include "corpus_util.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/resolve_sibling.h"
#include "gamedata/soundfx.h"

namespace fs = std::filesystem;
using namespace cwg2;
using cwg2::test::corpusDataRoot;

namespace {

// A hand-built mini SOUNDFX.TXT: the 17-row legend (some rows with the
// file's own genuine double-trailing-tab, spread.md's "double trailing tab
// quirk"), a ";"-comment row, then real data rows -- one misc-bucket row
// (UnitTypeID 888, action 8), one plain unit row, one wildcard-formation
// row, and one row placed BEFORE it that would win a first-match scan if
// the parser's own row order weren't preserved (the mutation-verification
// case below).
const std::string kMini =
    "Infantry = 1001\t\t\r\n"
    "WILDCARD = 9999\tWILDCARD=9\tmiscellaneous\t\t\r\n"
    ";\t;\t;\t;\tIX)  Miscellaneous:\r\n"
    "888\t0\t8\tButpress.wav\tButton Click\r\n"
    "888\t0\t8\tNo_sir.wav\tNo-Sir\r\n"
    "1001\t0\t0\tInf_Mv_N.wav\t\"Infantry, movement mode\"\r\n"
    "1001\t1\t0\tInf_Mv_C.wav\t\"Infantry, combat mode\"\r\n"
    "1001\t9\t2\tInf_Rt.wav\tInfantry fleeing\r\n";

}  // namespace

TEST_CASE("parseSoundFx skips the legend/comment rows via the atoi(line) gate") {
    const SoundFxTable t =
        parseSoundFx(reinterpret_cast<const uint8_t*>(kMini.data()), kMini.size(), "SOUNDFX.TXT");
    // 8 physical data-shaped lines above; "Infantry = 1001" (atoi==0, no
    // leading digit), the WILDCARD legend row (atoi==0, "WILDCARD" isn't
    // numeric), and the ";"-comment row (atoi==0) are all skipped -- 5 real
    // data rows remain.
    REQUIRE(t.rows.size() == 5);
    CHECK(t.rows[0].unitTypeId == 888);
    CHECK(t.rows[0].action == 8);
    CHECK(t.rows[0].filename == "Butpress.wav");
    CHECK(t.rows[1].filename == "No_sir.wav");
}

TEST_CASE("parseSoundFx reads UnitTypeID/Formation/Action/Filename in file order") {
    const SoundFxTable t =
        parseSoundFx(reinterpret_cast<const uint8_t*>(kMini.data()), kMini.size(), "SOUNDFX.TXT");
    REQUIRE(t.rows.size() == 5);
    const SoundFxRow& movement = t.rows[2];
    CHECK(movement.unitTypeId == 1001);
    CHECK(movement.formation == 0);
    CHECK(movement.action == 0);
    CHECK(movement.filename == "Inf_Mv_N.wav");
}

TEST_CASE("SoundFxTable::rowFilename resolves the two UI sounds by direct row index") {
    const SoundFxTable t =
        parseSoundFx(reinterpret_cast<const uint8_t*>(kMini.data()), kMini.size(), "SOUNDFX.TXT");
    REQUIRE(t.rows.size() == 5);
    REQUIRE(t.rowFilename(0) != nullptr);
    CHECK(*t.rowFilename(0) == "Butpress.wav");
    REQUIRE(t.rowFilename(1) != nullptr);
    CHECK(*t.rowFilename(1) == "No_sir.wav");
    CHECK(t.rowFilename(999) == nullptr);  // out of range -- never invents a filename
}

TEST_CASE("SoundFxTable::selectVoice matches exact UnitTypeID/Formation/Action, first match wins") {
    const SoundFxTable t =
        parseSoundFx(reinterpret_cast<const uint8_t*>(kMini.data()), kMini.size(), "SOUNDFX.TXT");
    const auto v = t.selectVoice(1001, 0, SoundFxAction::kMovement);
    REQUIRE(v.has_value());
    CHECK(*v == "Inf_Mv_N.wav");
    const auto v1 = t.selectVoice(1001, 1, SoundFxAction::kMovement);
    REQUIRE(v1.has_value());
    CHECK(*v1 == "Inf_Mv_C.wav");
}

TEST_CASE("SoundFxTable::selectVoice matches the Formation wildcard (9)") {
    const SoundFxTable t =
        parseSoundFx(reinterpret_cast<const uint8_t*>(kMini.data()), kMini.size(), "SOUNDFX.TXT");
    // The Rout row is keyed Formation=9 (wildcard) -- both live formations
    // (0 and 1) must hit it, since a fleeing unit's voice doesn't depend on
    // its current stance.
    const auto v0 = t.selectVoice(1001, 0, SoundFxAction::kRout);
    REQUIRE(v0.has_value());
    CHECK(*v0 == "Inf_Rt.wav");
    const auto v1 = t.selectVoice(1001, 1, SoundFxAction::kRout);
    REQUIRE(v1.has_value());
    CHECK(*v1 == "Inf_Rt.wav");
}

TEST_CASE("SoundFxTable::selectVoice matches the UnitTypeID wildcard (9999)") {
    const std::string mini =
        "9999\t0\t3\tGeneric_At.wav\tany unit type\r\n"
        "1001\t0\t3\tInf_At.wav\tInfantry\r\n";
    const SoundFxTable t =
        parseSoundFx(reinterpret_cast<const uint8_t*>(mini.data()), mini.size(), "SOUNDFX.TXT");
    REQUIRE(t.rows.size() == 2);
    // The wildcard row is FIRST in file order, so it wins even though a
    // more specific 1001 row exists later -- audio_PlayUnitSfx's own
    // strict first-match scan (av.md), not a "most specific wins" rule.
    const auto v = t.selectVoice(1001, 0, SoundFxAction::kAttack);
    REQUIRE(v.has_value());
    CHECK(*v == "Generic_At.wav");
    // A unit type with NO 1001-specific row still matches via the wildcard.
    const auto v2 = t.selectVoice(1002, 0, SoundFxAction::kAttack);
    REQUIRE(v2.has_value());
    CHECK(*v2 == "Generic_At.wav");
}

TEST_CASE("SoundFxTable::selectVoice misses cleanly -- no action match, no unit-type match") {
    const SoundFxTable t =
        parseSoundFx(reinterpret_cast<const uint8_t*>(kMini.data()), kMini.size(), "SOUNDFX.TXT");
    CHECK(t.selectVoice(1001, 0, SoundFxAction::kArtyShellImpact) == std::nullopt);  // no such row
    CHECK(t.selectVoice(1006, 0, SoundFxAction::kMovement) == std::nullopt);          // no such unit type
}

TEST_CASE("MUTATION: reversing row order changes selectVoice's first-match result") {
    // Two rows that would BOTH match (1001, formation 0, Attack) -- forward
    // order picks the first; reversed order must pick the OTHER one, proving
    // selectVoice actually respects file order rather than e.g. picking the
    // most-specific or last row.
    const std::string forward =
        "1001\t0\t3\tFirst.wav\tone\r\n"
        "1001\t0\t3\tSecond.wav\ttwo\r\n";
    const std::string reversed =
        "1001\t0\t3\tSecond.wav\ttwo\r\n"
        "1001\t0\t3\tFirst.wav\tone\r\n";
    const SoundFxTable f =
        parseSoundFx(reinterpret_cast<const uint8_t*>(forward.data()), forward.size(), "SOUNDFX.TXT");
    const SoundFxTable r =
        parseSoundFx(reinterpret_cast<const uint8_t*>(reversed.data()), reversed.size(), "SOUNDFX.TXT");
    const auto fv = f.selectVoice(1001, 0, SoundFxAction::kAttack);
    const auto rv = r.selectVoice(1001, 0, SoundFxAction::kAttack);
    REQUIRE(fv.has_value());
    REQUIRE(rv.has_value());
    CHECK(*fv == "First.wav");
    CHECK(*rv == "Second.wav");
    CHECK(*fv != *rv);  // the pinned case: reversing the scan order changes the winner
}

TEST_CASE("MUTATION: a formation-exact row beats a later wildcard-formation row of the same "
          "unit/action, and vice versa by file order") {
    const std::string exactFirst =
        "1001\t0\t2\tExact.wav\texact\r\n"
        "1001\t9\t2\tWild.wav\twildcard\r\n";
    const std::string wildFirst =
        "1001\t9\t2\tWild.wav\twildcard\r\n"
        "1001\t0\t2\tExact.wav\texact\r\n";
    const SoundFxTable a = parseSoundFx(reinterpret_cast<const uint8_t*>(exactFirst.data()),
                                        exactFirst.size(), "SOUNDFX.TXT");
    const SoundFxTable b = parseSoundFx(reinterpret_cast<const uint8_t*>(wildFirst.data()),
                                        wildFirst.size(), "SOUNDFX.TXT");
    CHECK(*a.selectVoice(1001, 0, SoundFxAction::kRout) == "Exact.wav");
    CHECK(*b.selectVoice(1001, 0, SoundFxAction::kRout) == "Wild.wav");
}

TEST_CASE("corpus: SOUNDFX.TXT parses to exactly 111 rows", "[corpus]") {
    const fs::path root = corpusDataRoot();
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const fs::path file = paths.spreadDir() / "SOUNDFX.TXT";
    if (!fs::exists(file)) SKIP("no SOUNDFX.TXT at " + file.string());

    const SoundFxTable t = loadSoundFx(file);
    // spread.md/av.md: 138 physical lines, 111 qualify as data (both
    // row-count mechanisms agree for the shipped file).
    CHECK(t.rows.size() == 111);
}

TEST_CASE("corpus: rows 3/4 are Butpress.wav/No_sir.wav [RE av.md]", "[corpus]") {
    const fs::path root = corpusDataRoot();
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const fs::path file = paths.spreadDir() / "SOUNDFX.TXT";
    if (!fs::exists(file)) SKIP("no SOUNDFX.TXT at " + file.string());

    const SoundFxTable t = loadSoundFx(file);
    REQUIRE(t.rowFilename(kSoundFxButpressRow) != nullptr);
    CHECK(*t.rowFilename(kSoundFxButpressRow) == "Butpress.wav");
    REQUIRE(t.rowFilename(kSoundFxNoSirRow) != nullptr);
    CHECK(*t.rowFilename(kSoundFxNoSirRow) == "No_sir.wav");
}

TEST_CASE("corpus: every SOUNDFX.TXT filename resolves case-insensitively in SOUND/", "[corpus]") {
    const fs::path root = corpusDataRoot();
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const fs::path file = paths.spreadDir() / "SOUNDFX.TXT";
    if (!fs::exists(file)) SKIP("no SOUNDFX.TXT at " + file.string());
    if (!fs::exists(paths.soundDir())) SKIP("no SOUND dir at " + paths.soundDir().string());

    const SoundFxTable t = loadSoundFx(file);
    std::vector<std::string> unresolved;
    for (const SoundFxRow& row : t.rows) {
        try {
            resolveSiblingCaseInsensitive(paths.soundDir(), row.filename);
        } catch (const std::exception&) {
            unresolved.push_back(row.filename);
        }
    }
    // PINNED EXCEPTION (corpus-verified, Task 6): both Cavalry Charge rows
    // ("1004\t0\t4\tCav_Cg.wav \t..." / "1004\t1\t4\tCav_Cg.wav \t...") carry
    // a genuine trailing space inside the filename TOKEN itself in the
    // shipped bytes (byte-verified against SOUNDFX.TXT -- not a parser
    // artifact: every other filename in the file is clean). The parser
    // reads it verbatim (av.md: "copied verbatim from the row's own 4th
    // token" -- no evidence the original's own loader_ResolveDataFile
    // trims it either, so this port doesn't invent a trim), which means
    // this ONE token never resolves against the real CAV_CG.WAV on disk.
    // Harmless in practice: Charge (Action 4) is the one SOUNDFX action this
    // task's wiring deliberately does NOT hook up (battle_screen_input.cpp's
    // own citation -- PC_UNIT1, the unit-info-box click this voice answers,
    // has no click gesture anywhere in this port), so no live call site ever
    // asks selectVoice for it.
    CHECK(unresolved == std::vector<std::string>{"Cav_Cg.wav ", "Cav_Cg.wav "});
}

TEST_CASE("corpus: selectVoice resolves a real infantry Movement row [RE spread.md/av.md]",
         "[corpus]") {
    const fs::path root = corpusDataRoot();
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const fs::path file = paths.spreadDir() / "SOUNDFX.TXT";
    if (!fs::exists(file)) SKIP("no SOUNDFX.TXT at " + file.string());

    const SoundFxTable t = loadSoundFx(file);
    // Infantry (1001), movement-mode formation (0), Movement (0) -> the
    // shipped file's own row 8 (0-indexed among the 111 data rows).
    const auto v = t.selectVoice(1001, 0, SoundFxAction::kMovement);
    REQUIRE(v.has_value());
    CHECK(*v == "Inf_Mv_N.wav");
}

TEST_CASE("corpus: selectVoice resolves a real Rout row via the Formation wildcard "
         "[RE spread.md/av.md]",
         "[corpus]") {
    const fs::path root = corpusDataRoot();
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const fs::path file = paths.spreadDir() / "SOUNDFX.TXT";
    if (!fs::exists(file)) SKIP("no SOUNDFX.TXT at " + file.string());

    const SoundFxTable t = loadSoundFx(file);
    // Infantry (1001) Rout (2) is keyed Formation=9 (wildcard) in the
    // shipped file -- both live formations must resolve to the same voice.
    const auto v0 = t.selectVoice(1001, 0, SoundFxAction::kRout);
    REQUIRE(v0.has_value());
    CHECK(*v0 == "Inf_Rt.wav");
    const auto v1 = t.selectVoice(1001, 1, SoundFxAction::kRout);
    REQUIRE(v1.has_value());
    CHECK(*v1 == "Inf_Rt.wav");
}

TEST_CASE("corpus: selectVoice returns nullopt for a non-artillery unit's ArtyShellImpact "
         "[RE av.md's data-gated pairing]",
         "[corpus]") {
    const fs::path root = corpusDataRoot();
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const fs::path file = paths.spreadDir() / "SOUNDFX.TXT";
    if (!fs::exists(file)) SKIP("no SOUNDFX.TXT at " + file.string());

    const SoundFxTable t = loadSoundFx(file);
    // Infantry (1001) has no ArtyShellImpact row at all -- the table itself
    // gates the Attack/ArtyShellImpact pairing (battle_screen_input.cpp's
    // own citation on why this replaces a separate class/weapon-range
    // heuristic).
    CHECK(t.selectVoice(1001, 0, SoundFxAction::kArtyShellImpact) == std::nullopt);
    CHECK(t.selectVoice(1001, 1, SoundFxAction::kArtyShellImpact) == std::nullopt);
    // Artillery (1006) DOES have one.
    CHECK(t.selectVoice(1006, 1, SoundFxAction::kArtyShellImpact).has_value());
}
