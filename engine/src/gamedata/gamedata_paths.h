#pragma once

#include <filesystem>

namespace cwg2 {

// Data-directory layout under a CWG2DATA root, mirroring Civilwar.ini's path
// keys. Everything takes the root explicitly — no globals.
struct GameDataPaths {
    std::filesystem::path root;  // .../CWG2DATA

    std::filesystem::path scenarioDir() const { return root / "SCENARIO"; }
    std::filesystem::path campaignDir() const { return root / "CAMPAIGN"; }
    std::filesystem::path saveDir() const { return root / "SAVEGAME"; }
    std::filesystem::path spreadDir() const { return root / "SPREAD"; }
    std::filesystem::path picsDir() const { return root / "PICS"; }
    std::filesystem::path musicDir() const { return root / "MUSIC"; }
    std::filesystem::path soundDir() const { return root / "SOUND"; }
    std::filesystem::path videoDir() const { return root / "VIDEO"; }
};

}  // namespace cwg2
