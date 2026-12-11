#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace cwg2 {

// Key=value reader for the game's metadata formats (SCF/MPF/NSC/SAV/CMP,
// Data.dat). Keys are matched case-insensitively and whitespace-trimmed;
// values are trimmed but keep their case (Entry::raw keeps the untrimmed text). Repeated keys keep file order
// (wrapped description lines, repeated id lists). '[section]' headers start a
// new section; keys before any header live in the unnamed section. ';' lines
// and blank lines are skipped. Throws std::runtime_error with file + line.
class IniDoc {
public:
    struct Entry {
        std::string key;    // as written
        std::string value;  // trimmed
        std::string raw;    // everything after the first '=', untrimmed (line terminator removed)
    };

    // All values for `key` (case-insensitive), in file order, this section only.
    std::vector<std::string> values(const std::string& key) const;
    // Exactly-one convenience: first value; throws if absent.
    std::string value(const std::string& key) const;
    std::string optValue(const std::string& key, const std::string& fallback) const;
    // All values for `key` concatenated with single spaces (wrapped text).
    std::string joined(const std::string& key) const;
    // Last occurrence, preserving whitespace. Missing keys return an empty string.
    std::string lastRaw(const std::string& key) const;
    // All raw values for `key` concatenated verbatim: no separator, no trimming. The original's
    // description= readers strcat each line's text after the '=' (00471f80 4720b2, 004a6980 4a6b6a),
    // and the shipped lines are fixed-width chunks that split words and carry their own spaces.
    std::string concatenated(const std::string& key) const;

    // First section with this name; throws if absent. sections() returns all
    // (Data.dat has 20 [Battle] sections).
    const IniDoc& section(const std::string& name) const;
    std::vector<const IniDoc*> sections(const std::string& name) const;

    std::string name;         // error label (file path)
    std::string sectionName;  // "" for the unnamed (pre-header) section
    std::vector<Entry> entries;
    std::vector<IniDoc> children;
};

IniDoc parseIni(const uint8_t* data, size_t size, const std::string& name);
IniDoc loadIni(const std::filesystem::path& path);

}  // namespace cwg2
