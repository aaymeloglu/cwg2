#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace cwg2 {

// Typed view of SPREAD/SOUNDFX.TXT (docs/formats/spread.md "SOUNDFX.TXT
// semantics -- record layout and id->filename rule", re/notes/av.md
// "SOUNDFX.TXT semantics and the sound-id space"): the unit-action/combat
// voice table `audio_LoadSoundTable` (Cwg2.exe 004aee00) parses. Pure
// gamedata -- no SfxPlayer/audio dependency; selectVoice/rowFilename below
// only ever return a filename, never play anything.
//
// Action code enum, straight off the file's own 17-row human-readable
// legend (spread.md's own table) -- Task 6 doesn't re-derive it. Code 8
// (the misc/system bucket keyed by the literal UnitTypeID 888 -- Dawn/Dusk/
// Night/ButtonClick/No-Sir/Rally, av.md) is deliberately NOT a named enum
// value: those rows are never reached via selectVoice's own UnitTypeID/
// Formation/Action scan (no real unit ever has TypeID 888, av.md), they're
// read by direct row index instead -- see rowFilename/kSoundFxButpressRow/
// kSoundFxNoSirRow.
enum class SoundFxAction {
    kMovement = 0,
    kFormationChange = 1,
    kRout = 2,
    kAttack = 3,
    kCharge = 4,
    kDigin = 5,
    kRest = 6,
    kArtyShellImpact = 7,
};

// WILDCARD sentinels straight from the file's own legend row ("WILDCARD =
// 9999\tWILDCARD=9"). Corpus note (Task 6): the shipped SOUNDFX.TXT never
// actually uses the 9999 UnitTypeID wildcard on a real data row (grep-
// verified -- "9999" only appears in the legend line itself, which fails
// the data-row gate below), but the Formation wildcard (9) IS exercised by
// 24 real rows (every FormationChange/Rout row -- a formation change or a
// unit fleeing plays the SAME voice regardless of the unit's CURRENT
// formation). Both are kept as real match rules, not dead code: they're
// audio_PlayUnitSfx's own scan algorithm (av.md), not a property of this
// one shipped data file.
inline constexpr int kSoundFxWildcardUnitType = 9999;
inline constexpr int kSoundFxWildcardFormation = 9;

struct SoundFxRow {
    // UNITTYPE.TXT id space (1001-1012, 2001-2004, matching roster.h's
    // UnitRecord::unitTypeId / udt.md field 4 domain exactly -- corpus-
    // verified Task 6), the misc-bucket literal 888, or the wildcard 9999.
    int unitTypeId = 0;
    int formation = 0;    // 0/1 (BattleUnit::formation's own domain), or wildcard 9
    int action = 0;       // SoundFxAction's own value, or 8 (the misc bucket, above)
    std::string filename; // verbatim 4th token -- no id->filename arithmetic (av.md)
};

class SoundFxTable {
public:
    std::vector<SoundFxRow> rows;

    // audio_PlayUnitSfx's (004aeff0) own linear FIRST-match scan (av.md):
    // row.unitTypeId == unitTypeId OR == kSoundFxWildcardUnitType, AND
    // row.formation == formation OR == kSoundFxWildcardFormation, AND
    // row.action == action EXACTLY (no wildcard on action -- the file's own
    // legend never defines one). nullopt if no row matches -- never invents
    // a filename.
    std::optional<std::string> selectVoice(int unitTypeId, int formation, SoundFxAction action) const;

    // Direct positional row index (av.md: the misc/system-sound bucket --
    // Butpress.wav/No_sir.wav among others -- is played by direct row
    // index, NOT the UnitTypeID/Formation/Action scan, since no real unit
    // ever carries the literal TypeID 888 those rows are keyed on). 0-based,
    // matching g_SoundDescTable's own file-order indexing. nullptr if index
    // is out of range.
    const std::string* rowFilename(size_t index) const;
};

// audio_LoadSoundTable (004aee00) is its own fopen/fgets/_strtok reader, NOT
// SpreadTable/loader_ReadSpreadTables's generic header+data path (spread.md,
// av.md) -- but its physical-line splitting (CRLF-terminated, blank lines
// skipped) and per-row tab tokenizing are exactly what assets::parseTable
// already does for every OTHER SPREAD/*.TXT file (spread.md's own "double
// trailing tab quirk" note already documents SOUNDFX.TXT sharing that same
// one-trailing-tab-absorbed convention), so this reuses parseTable directly
// rather than a second from-scratch line reader -- only SpreadTable's own
// header-name interpretation layer is skipped, not parseTable's row-
// splitting layer underneath it.
//
// Row-count filter: av.md documents TWO separately-thresholded mechanisms
// that happen to agree for the shipped file. `g_SoundDescRowCount` (sizes
// the allocation, BEFORE the parse loop) uses `0 < atoi(line) < 1000000`;
// the parse loop that actually POPULATES `g_SoundDescTable` re-reads the
// file with a TIGHTER `0 < atoi(line) < 10000` filter. This parser
// reproduces the tighter, populating filter (the one that decides what
// callers can actually select), applied to each row's own first token
// (equivalent to atoi(line) itself, since atoi() stops at the first
// non-digit -- here, the tab parseTable already split on). Corpus-verified
// 111/138 (both mechanisms agree for the shipped file, spread.md/av.md).
SoundFxTable parseSoundFx(const uint8_t* data, size_t size, const std::string& name);
SoundFxTable loadSoundFx(const std::filesystem::path& path);

// The two UI sounds resolved by direct row index (av.md's own citation:
// `audio_PlaySfx(3,1)`=Butpress.wav button-click feedback, `audio_PlaySfx
// (4,1)`=No_sir.wav order-rejection voice, both confirmed live callers) --
// named constants so wiring code doesn't sprinkle magic row numbers 3/4.
inline constexpr size_t kSoundFxButpressRow = 3;
inline constexpr size_t kSoundFxNoSirRow = 4;

// The misc bucket's first three rows (UnitTypeID 888, av.md), also resolved
// by direct row index -- the per-turn-advance ambience cue state_
// AdvanceTurnCampaign (004bf710) fires via audio_StartSample, keyed off
// TURNTIME.TXT's own column-2 raw value (gamedata/turn_schedule.h's
// turnScheduleCueRow: 1->Night, 2->Dawn, 3->Dusk -- raw-disasm-recovered
// args, av.md's [RE] citation). Row order is corpus-verified against the
// shipped SOUNDFX.TXT (its own first three data rows, in file order, are
// literally "Dawn.wav"/"Dusk.wav"/"Night.wav" with inline comments "Dawn
// (Both players, start of Dawn turn)" etc.) -- the SAME row-index contract
// kSoundFxButpressRow/kSoundFxNoSirRow already use, not a new mechanism.
inline constexpr size_t kSoundFxDawnRow = 0;
inline constexpr size_t kSoundFxDuskRow = 1;
inline constexpr size_t kSoundFxNightRow = 2;

}  // namespace cwg2
