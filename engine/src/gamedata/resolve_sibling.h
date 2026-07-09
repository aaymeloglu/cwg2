#pragma once

#include <filesystem>
#include <string>

namespace cwg2 {

// Resolves `name` case-insensitively within `dir`: the exact-case path if it
// exists, else a case-insensitive scan of `dir` for a matching filename.
// Shipped corpus files are uppercase throughout, but user mods, some
// campaign-series siblings, and lowercase filenames named by a `text=` key
// (scf.md) have all been seen in mixed case. Throws std::runtime_error naming
// both the exact-case attempt and the directory scanned if neither finds the
// file.
//
// Originally game_set.cpp's private `resolveSibling` (ScenarioSet's manifest
// siblings); generalized here once a third and fourth caller needed the same
// tolerance (gamedata/ftd.h's .FTD lookup, the .OVW preview in
// scenario_select_screen.cpp and briefing_screen.cpp).
std::filesystem::path resolveSiblingCaseInsensitive(const std::filesystem::path& dir,
                                                    const std::string& name);

}  // namespace cwg2
