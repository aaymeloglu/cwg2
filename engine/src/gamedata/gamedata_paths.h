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
};

}  // namespace cwg2
