#pragma once

#include <cstring>
#include <filesystem>

namespace cwg2 {

// Data-directory layout under a CWG2DATA root, mirroring Civilwar.ini's path
// keys. Everything takes the root explicitly — no globals.
struct GameDataPaths {
    std::filesystem::path root;  // .../CWG2DATA

    // The directory beside Cwg2.exe itself (gamefiles/WIN95/ in this repo's
    // RE reference tree, Civilwar.ini's own "GamePath" -- gamefiles/WIN95/
    // Civilwar.ini) -- a DIFFERENT tree from `root` above (Civilwar.ini's
    // TablePath/ScenarioPath/... keys point at `root`'s subdirectories, a
    // separate "CD root" location entirely). aiprefs.txt is the first port
    // consumer (Stage 7 Task 13, gamedata/aiprefs.h): ai_ReadPrefs (0043c430)
    // opens it via a bare relative fopen, i.e. relative to wherever Cwg2.exe's
    // own process CWD is -- this field is the port's explicit stand-in for
    // that implicit CWD. Defaults empty (yields a bare "aiprefs.txt" relative
    // path, matching the original's own CWD-relative behavior when a caller
    // doesn't set this) -- never required by any pre-Task-13 loader. The
    // executable fills it with resolveExecDir below (#119).
    std::filesystem::path execDir;

    // The port executable's own directory, whatever --exec-dir says: the build links
    // engine/data/video_hd (Git LFS) here. The executable fills it from SDL_GetBasePath.
    std::filesystem::path binDir;

    std::filesystem::path scenarioDir() const { return root / "SCENARIO"; }
    std::filesystem::path campaignDir() const { return root / "CAMPAIGN"; }
    std::filesystem::path saveDir() const { return root / "SAVEGAME"; }
    std::filesystem::path spreadDir() const { return root / "SPREAD"; }
    std::filesystem::path picsDir() const { return root / "PICS"; }
    std::filesystem::path musicDir() const { return root / "MUSIC"; }
    std::filesystem::path soundDir() const { return root / "SOUND"; }
    std::filesystem::path videoDir() const { return root / "VIDEO"; }

    // The HD replacement for a VIDEO/<STEM>.SMK: <binDir>/video_hd/<STEM>.mp4. Every SMK has one,
    // with the same stem and frame count.
    std::filesystem::path hdVideoDir() const { return binDir / "video_hd"; }
    std::filesystem::path hdVideoFor(const std::filesystem::path& smk) const {
        return hdVideoDir() / smk.stem().concat(".mp4");
    }
};

// The exec dir for GameDataPaths::execDir (#119): `--exec-dir <dir>`, else `envValue` (the caller passes
// getenv("CWG2_EXEC_DIR"); null or empty means unset), else `fallback`. The executable passes its own
// directory, where the build copies engine/data/aiprefs.txt (the shipped file), as the original reads it
// beside Cwg2.exe.
inline std::filesystem::path resolveExecDir(int argc, char** argv, const char* envValue,
                                            const std::filesystem::path& fallback) {
    for (int i = 1; i + 1 < argc; ++i)
        if (std::strcmp(argv[i], "--exec-dir") == 0) return argv[i + 1];
    if (envValue && *envValue) return envValue;
    return fallback;
}

}  // namespace cwg2
