#include "assets/parse_util.h"

#include <cctype>
#include <charconv>
#include <stdexcept>

namespace cwg2 {

int parseInt(std::string_view s, const std::string& context) {
    int value = 0;
    const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), value);
    if (ec != std::errc() || ptr != s.data() + s.size())
        throw std::runtime_error(context + ": not an integer: '" + std::string(s) + "'");
    return value;
}

int numericSubfield(std::string_view field, char delimiter, size_t index) {
    for (size_t i = 0; i < index; ++i) {
        const size_t end = field.find(delimiter);
        if (end == std::string_view::npos) return 0;
        field.remove_prefix(end + 1);
    }
    std::string kept;
    for (char c : field.substr(0, field.find(delimiter)))
        if ((c >= '0' && c <= '9') || c == '-') kept += c;
    return parseIntLenient(kept);
}

int parseIntLenient(std::string_view s) {
    // atoi() accepts a leading '+' but from_chars does not, so strip it before
    // parsing; a leading '-' is already accepted by from_chars.
    if (!s.empty() && s.front() == '+') s.remove_prefix(1);
    int value = 0;
    // from_chars leaves `value` unmodified both when no valid pattern is found
    // at all (e.g. non-numeric text) and when a pattern is found but its
    // value is out of int range — the zero-init above is the atoi()-style
    // fallback (0) returned in both cases.
    std::from_chars(s.data(), s.data() + s.size(), value);
    return value;
}

bool equalsIgnoreCase(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i])))
            return false;
    return true;
}

int rawIntAt(const std::vector<std::string>& raw, size_t index, int fallback) {
    if (index >= raw.size()) return fallback;
    return parseIntLenient(raw[index]);
}

std::optional<int> legendGatedRowKey(const std::vector<std::string>& row, int maxExclusive) {
    const int key = parseIntLenient(row.empty() ? std::string() : row[0]);
    if (!(key > 0 && key < maxExclusive)) return std::nullopt;
    return key;
}

}  // namespace cwg2
