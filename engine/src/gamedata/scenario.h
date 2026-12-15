#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace cwg2 {

// The .NSC manifest: names the sibling files composing one scenario.
// All eight entries are required (measured: present in all 213 scenarios).
struct ScenarioManifest {
    std::string scenario;  // .scf
    std::string maplabel;  // .mlb
    std::string terrmod;   // .tmd
    std::string maphex;    // .mhx
    std::string mapdesc;   // .mpf
    std::string leader;    // .ldr
    std::string unitdata;  // .udt
    std::string org;       // .org
};

inline constexpr int kScfYearBase = 1861;

// SCF files store dates 0-based: fyear/lyear as offsets from 1861, and
// fmonth/fday (l*) as 0-based month/day. Evidence: GETTY1 stores fday=0
// (impossible 1-based); Antietam (Sept 17 1862) stores 8/16/1; Bull Run
// (July 21 1861) stores 6/20/0 — all exact under 0-based. This struct holds
// NORMALIZED calendar values: month 1-12, day 1-31, real year. ftime/ltime
// base is undetermined (stored raw in `hour`) — see docs/formats/scf.md.
struct GameDate {
    int month = 0, day = 0, year = 0, hour = 0;
};

// The .SCF scenario metadata. Field names follow the file's own keys and the
// CD's editing docs (Read_Scn.wri): first_player side, historical flag,
// unit-size level, first/last turn datetimes, per-side VP/supply/morale.
struct ScenarioInfo {
    std::string fullName;          // full_filename
    std::string shortDescription;  // description= lines, concatenated verbatim (00471f80)
    std::string fullDescription;   // last text= value (.FTD filename)
    int firstPlayer = 0;
    int historical = 0;  // f_historical
    int level = 0;       // unit size: brigade/regiment selector
    GameDate firstTurn;  // fmonth/fday/fyear/ftime
    GameDate lastTurn;   // lmonth/lday/lyear/ltime
    std::vector<int> vp;      // per-side comma list
    std::vector<int> supply;  // per-side comma list
    std::vector<int> morale;  // per-side comma list
    // Always present in .SCF (measured across all 213 scenarios); the .SAF
    // save format may omit these four keys entirely (both shipped .SAF saves,
    // Tutorial 1/2, do) — defaulted to empty/0 rather than thrown on absence.
    std::string rebLeaderName;
    int rebLeaderGfxId = 0;
    std::string unionLeaderName;
    int unionLeaderGfxId = 0;

    std::array<int, 2> initialVp() const {
        return {vp.empty() ? 0 : vp[0], vp.size() < 2 ? 0 : vp[1]};
    }
};

// The .MPF map metadata.
struct MapInfo {
    int xsize = 0;
    int ysize = 0;
    std::string description;
};

ScenarioManifest parseScenarioManifest(const uint8_t* data, size_t size,
                                       const std::string& name);
ScenarioManifest loadScenarioManifest(const std::filesystem::path& path);

ScenarioInfo parseScenarioInfo(const uint8_t* data, size_t size, const std::string& name);
ScenarioInfo loadScenarioInfo(const std::filesystem::path& path);

MapInfo parseMapInfo(const uint8_t* data, size_t size, const std::string& name);
MapInfo loadMapInfo(const std::filesystem::path& path);

}  // namespace cwg2
