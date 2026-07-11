#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace cwg2 {

// Whole-string base-10 integer; throws std::runtime_error with `context` on
// any junk (including trailing characters) — replaces the per-file from_chars
// copies (table/scenario/campaign/spread). The message is
// `context + ": not an integer: '" + s + "'"`, so callers pass their existing
// file/row/col label as `context` and keep their current wording.
int parseInt(std::string_view s, const std::string& context);

// Best-effort base-10 integer with C atoi() semantics: leading digits (after
// an optional sign) are parsed and any trailing junk ignored; a field with
// no leading digits at all degrades to 0 rather than throwing. For formats
// whose original engine consumed fields with atoi() and so tolerates (or
// relies on) non-numeric junk decaying to 0 (e.g. TILEINFO.TXT's embedded
// stray-header row, tileinfo.md).
int parseIntLenient(std::string_view s);

// ASCII case-insensitive equality — replaces ini keyEquals / spread
// headerEquals / game_set extension folding.
bool equalsIgnoreCase(std::string_view a, std::string_view b);

// Best-effort read of one column from a raw tabular row (e.g.
// UnitRecord::raw): `raw` is corpus-sized in real data (35 columns for
// .UDT), but a synthetic test fixture is free to supply fewer — an
// out-of-range `index` degrades to `fallback` rather than throwing, on top
// of parseIntLenient's own junk tolerance. Hoisted from battle/
// map_renderer.cpp and rules/battle_state.cpp, which both carried a
// byte-identical copy for reading raw .UDT columns that aren't (yet)
// promoted to typed struct fields.
int rawIntAt(const std::vector<std::string>& raw, size_t index, int fallback);

}  // namespace cwg2
