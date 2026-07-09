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

int parseIntLenient(std::string_view s) {
    int value = 0;
    // from_chars leaves `value` unmodified when no valid pattern is found, so
    // the zero-init above is the atoi()-style fallback for non-numeric input.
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

}  // namespace cwg2
