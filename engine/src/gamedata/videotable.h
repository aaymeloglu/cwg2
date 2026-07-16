#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <random>
#include <string>
#include <vector>

namespace cwg2 {

// Typed view of SPREAD/VIDEO.TXT (docs/formats/spread.md "VIDEO.TXT
// semantics", re/notes/av.md's Video section, esp. "VIDEO.TXT semantics"
// and "video_QueueCombatClip"): the combat-clip selection table
// `video_LoadClipTable` (Cwg2.exe 00403890) parses and `video_QueueCombatClip`
// (00403650) selects from. Pure gamedata -- no SDL/screen/SmkPlayer
// dependency; selectClip below only ever returns a filename, never plays
// anything. Sibling to gamedata/soundfx.h -- same dedicated-parser shape
// (fopen/fgets/atoi/strtok, NOT SpreadTable's generic header-name path),
// modeled directly on it.

// SIDE column domain (VIDEO.TXT's own legend, spread.md) -- same 0/1
// polarity as BattleUnit::side (rules/battle_state.h).
enum class VideoSide {
    kConfederate = 0,
    kUnion = 1,
};

// UNITTYPE column domain (VIDEO.TXT's own legend, spread.md) -- NOT
// UNITTYPE.TXT's own "class" column domain (rules::unitClassOf's domain);
// videoUnitTypeBucket() below maps one onto the other (av.md's 8-way
// switch, video_QueueCombatClip step 1).
enum class VideoUnitType {
    kInfEng = 0,
    kHq = 1,
    kSpecialist = 2,
    kCavScout = 3,
    kArtyHvyArty = 4,
    kHorseArty = 5,
    kMortar = 6,
    kBoats = 7,
};
// VIDEO.TXT's own row wildcard for the UNITTYPE column (spread.md's legend:
// "or wildcard 9"). No such wildcard exists for TERRAIN (av.md: "no
// wildcard -- always exact").
inline constexpr int kVideoUnitTypeWildcard = 9;

// TERRAIN column domain (VIDEO.TXT's own legend, spread.md).
enum class VideoTerrain {
    kGrass = 0,
    kWoods = 1,
    kFort = 2,
};

// ACTION column domain, straight off VIDEO.TXT's own legend (spread.md's
// table, av.md's Video section) -- the port doesn't re-derive it.
enum class VideoAction {
    kAttackerFires = 0,
    kDefenderFires = 1,
    kRetreat = 2,
    kRout = 3,
    kEatArtyShell = 4,
    kCharge = 5,
    kLeaderKilled = 6,
    kDestroyEnemyUnit = 7,
    kSurrender = 8,
    kHandToHand = 9,
};

// video_QueueCombatClip's variant-pick RNG (av.md step 4): `rng_RandCrt()`,
// the CRT `rand()` stream (seed 004ffe3c) -- NOT the gameplay-deterministic
// RNG (rules::Rng, seed 004f9348, rng.md) any replay/lockstep stream needs
// to match bit-for-bit. Combat-clip variant selection is a pure cosmetic
// side channel (av.md's own determinism note: "safe to reimplement with any
// local RNG, but NOT safe to source from the port's gameplay RNG"). This
// port gives it its OWN seam, deliberately NOT rules::Rng and deliberately
// NOT sharing rules::Rng's base class, so wiring a clip's variant pick can
// never accidentally drain a replay-relevant roll.
class VariantRng {
public:
    virtual ~VariantRng() = default;
    virtual int next(int count) = 0;  // returns a value in [0, count)
};

// std::mt19937-backed VariantRng for real play (Task 9's battle_screen
// wiring) -- rules::StdRng's own shape (rules/rng.h), duplicated rather
// than shared: sharing a base with rules::Rng would invite exactly the
// stream-mixing this seam exists to prevent (see VariantRng's own citation
// above).
class StdVariantRng final : public VariantRng {
public:
    explicit StdVariantRng(uint32_t seed) : eng_(seed) {}
    int next(int count) override;

private:
    std::mt19937 eng_;
};

// Deterministic test hook -- always returns a fixed index, clamped into
// [0,count), mirroring rules::FixedRng's own shape.
class FixedVariantRng final : public VariantRng {
public:
    explicit FixedVariantRng(int v) : v_(v) {}
    int next(int count) override { return count > 0 ? v_ % count : 0; }

private:
    int v_;
};

struct VideoClipRow {
    VideoSide side = VideoSide::kConfederate;
    int unitType = 0;  // VideoUnitType's own value, or kVideoUnitTypeWildcard (9)
    VideoAction action = VideoAction::kAttackerFires;
    VideoTerrain terrain = VideoTerrain::kGrass;
    // 1-8 filenames, copied verbatim from their own tokens (no id->name
    // arithmetic, av.md, same convention as SOUNDFX.TXT). #Clips ==
    // clips.size() always (spread.md: corpus-verified, 0 of 306 rows
    // disagree).
    std::vector<std::string> clips;
};

class VideoTable {
public:
    std::vector<VideoClipRow> rows;

    // video_QueueCombatClip's (00403650) own selection rule (av.md step 3):
    // first-match linear scan -- SIDE exact, UNITTYPE exact-or-wildcard(9),
    // ACTION exact, TERRAIN exact (no wildcard on TERRAIN). nullopt on no
    // match (av.md: "not every action has a clip for every combination") --
    // never invents a filename. `variantRng` picks ONE of the matched row's
    // filenames (`rng_RandCrt() % row.#Clips`, av.md step 4) -- see
    // VariantRng's own citation for why this is a seam separate from
    // rules::Rng.
    std::optional<std::string> selectClip(VideoSide side, int unitTypeBucket, VideoAction action,
                                          VideoTerrain terrain, VariantRng& variantRng) const;
};

// av.md step 1 (video_QueueCombatClip's own 8-way switch): maps
// UNITTYPE.TXT's own "class" column (rules::unitClassOf's domain --
// combat.h's own legend: 1=Infantry 2=Engineer 3=Specialist 4=HQ 5=Cavalry
// 6=Scout 7=Artillery 9/10=Heavy Artillery/Mortar -- plus classes 8/11/12,
// which this port's currently-ported combat formulas never read but
// VIDEO.TXT's own UNITTYPE domain covers: horse-arty/boats) onto VIDEO.TXT's
// own UNITTYPE domain: class 1/2->kInfEng, 3->kSpecialist, 4->kHq,
// 5/6->kCavScout, 7/9->kArtyHvyArty, 8->kHorseArty, 10->kMortar,
// 11/12->kBoats; any other class value never matches any row (nullopt --
// av.md's own sentinel "99999" reading, ported as "no bucket" rather than a
// magic int). Lives here (gamedata, not rules) because it's a VIDEO.TXT-
// domain conversion, not a combat rule -- rules/presentation.cpp calls this
// the same way it calls selectClip, per this project's "rules links
// gamedata only" convention.
std::optional<VideoUnitType> videoUnitTypeBucket(int unitClass);

// av.md step 2 (video_QueueCombatClip's own three bit-tests against the
// hex's own terrain-flag word, the original's `g_MapHexGrid[hexId]+0xc`):
// bit 0x8000 set -> kWoods; else bit 0x10 OR bit 0x20000 set -> kFort; else
// -> kGrass.
//
// **RESOLVED (Stage 7 Task 9)**: `g_MapHexGrid[hexId]+0xc` is MHX field 2
// (docs/formats/mhx.md's own `u2`), stored VERBATIM by
// `loader_ReadMhxHexGrid` (00413d10) case 2 -- direct record offset +0xc, a
// DIFFERENT offset space than the +0x30-relative sub-struct fields 6-9 use
// (field 7's own VP-ownership store lands at +0x30+0xc=+0x3c, three
// field-widths away -- easily confused, code-confirmed distinct). This
// port's MapHex (gamedata/map.h) already loads this verbatim as `u2` -- no
// new loader work needed, callers pass `hex.u2` directly as
// `hexTerrainFlags`. Corpus-verified (213 scenario files, 615,462 hexes):
// 27.1% Woods / 0.2% Fort / 72.6% Grass -- fort genuinely rare (74/213
// files carry any), woods common, matching VIDEO.TXT's own even 102/102/102
// TERRAIN-row split (av.md). Kept PURE (a raw flags int in, a bucket out,
// rather than taking a MapHex directly) so it stays unit-testable against
// av.md's exact bit tests without a full ScenarioMap fixture.
VideoTerrain videoTerrainBucket(int hexTerrainFlags);

VideoTable parseVideoTable(const uint8_t* data, size_t size, const std::string& name);
VideoTable loadVideoTable(const std::filesystem::path& path);

}  // namespace cwg2
