#pragma once

#include <string>
#include <string_view>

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

}  // namespace cwg2
