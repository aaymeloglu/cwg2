#pragma once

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

struct GameDate {
    int month = 0, day = 0, year = 0, hour = 0;
    // year is the absolute calendar year (1861-1864). The SCF file itself
    // stores fyear/lyear as a 0-based offset from 1861 (measured: every one
    // of the 213 shipped scenarios has fyear/lyear in {0,1,2,3}; spot-checked
    // against 2Fred1.scf, historically May 1863, which stores fyear=2) — the
    // parser adds 1861 back in so this field holds a real year.
};

// The .SCF scenario metadata. Field names follow the file's own keys and the
// CD's editing docs (Read_Scn.wri): first_player side, historical flag,
// unit-size level, first/last turn datetimes, per-side VP/supply/morale.
struct ScenarioInfo {
    std::string fullName;          // full_filename
    std::string shortDescription;  // description= lines, joined
    std::string fullDescription;   // text= lines, joined
    int firstPlayer = 0;
    int historical = 0;  // f_historical
    int level = 0;       // unit size: brigade/regiment selector
    GameDate firstTurn;  // fmonth/fday/fyear/ftime
    GameDate lastTurn;   // lmonth/lday/lyear/ltime
    std::vector<int> vp;      // per-side comma list
    std::vector<int> supply;  // per-side comma list
    std::vector<int> morale;  // per-side comma list
    std::string rebLeaderName;
    int rebLeaderGfxId = 0;
    std::string unionLeaderName;
    int unionLeaderGfxId = 0;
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
