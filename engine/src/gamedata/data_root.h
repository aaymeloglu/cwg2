#pragma once

#include <cstring>
#include <filesystem>

namespace cwg2 {

// CWG2_DATA may name the disc root or CWG2DATA itself. Preserve arbitrary standalone
// game directories for the executable. Corpus scans also need the disc's other files.
inline std::filesystem::path gameDataRoot(const std::filesystem::path& path) {
    std::error_code ec;
    if (!path.empty() && std::filesystem::is_directory(path / "CWG2DATA", ec))
        return path / "CWG2DATA";
    return path;
}

// Explicit roots replace the entire bundled tree. Never fall back on a bad override.
inline std::filesystem::path resolveDataDir(int argc, char** argv, const char* envValue,
                                           const std::filesystem::path& binDir) {
    for (int i = 1; i + 1 < argc; ++i)
        if (std::strcmp(argv[i], "--data") == 0) return argv[i + 1];
    if (envValue && *envValue) return gameDataRoot(envValue);
    return binDir / "CWG2DATA";
}

inline std::filesystem::path discRoot(std::filesystem::path path) {
    path = path.lexically_normal();
    if (!path.has_filename()) path = path.parent_path();
    if (path.filename() != "CWG2DATA") return path;
    const auto parent = path.has_parent_path() ? path.parent_path() : ".";
    // Corpus scans recurse from here. Never widen to an unrelated parent.
    std::error_code ec;
    if (!std::filesystem::is_directory(path, ec) ||
        !std::filesystem::is_directory(parent / "HISTORY", ec)) return path;
    return parent;
}

}  // namespace cwg2
