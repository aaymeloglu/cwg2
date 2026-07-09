#pragma once

#include <filesystem>
#include <string>

namespace cwg2 {

// Reads a .FTD (docs/formats/ftd.md) whole as raw text -- title line then
// paragraphs, no field structure (the original's own loader_ReadFtdTextScenario
// 00471b30 reads it as one NUL-terminated blob; ftd.md "Engine consumption").
// `fileName` is resolved case-insensitively within `dir` -- the exact-case
// path if it exists, else a scan of `dir` for a matching filename -- the same
// tolerance game_set.cpp's resolveSibling gives every other manifest sibling
// (shipped files are uppercase; the .SCF's own `text=` key that names this
// file is lowercase, e.g. "bull2h.ftd"). Throws std::runtime_error naming the
// file if neither an exact nor a case-insensitive match exists in `dir`.
std::string loadFtd(const std::filesystem::path& dir, const std::string& fileName);

}  // namespace cwg2
