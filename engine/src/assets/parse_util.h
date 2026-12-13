#pragma once

#include <optional>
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

// 00475560 keeps digits and '-' in the indexed field. Missing parts read as zero.
int numericSubfield(std::string_view field, char delimiter, size_t index);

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

// The legend-skip data-row gate shared by SOUNDFX.TXT and VIDEO.TXT
// (spread.md): a physical line is DATA iff its own first token's
// parseIntLenient() value lands in (0, maxExclusive) — this is what lets
// both parsers skip their legend rows (e.g. "Infantry = 1001"), ";"-comment
// rows, and blank lines (all non-numeric or out of range) while picking up
// the real data underneath. Returns the parsed key iff the row qualifies;
// nullopt otherwise (an empty row degrades like parseIntLenient's own ""->0
// case, which never qualifies since 0 is excluded). Hoisted from
// soundfx.cpp and videotable.cpp, which both carried a byte-identical copy
// of the predicate (the `rawIntAt` hoist above is the precedent).
std::optional<int> legendGatedRowKey(const std::vector<std::string>& row, int maxExclusive = 10000);

}  // namespace cwg2
