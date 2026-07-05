#include "assets/ini.h"

#include <cctype>
#include <stdexcept>

#include "assets/file_bytes.h"

namespace cwg2 {
namespace {

std::string trim(const std::string& s) {
    size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

bool keyEquals(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i])))
            return false;
    return true;
}

}  // namespace

std::vector<std::string> IniDoc::values(const std::string& key) const {
    std::vector<std::string> out;
    for (const Entry& e : entries_)
        if (keyEquals(e.key, key)) out.push_back(e.value);
    return out;
}

std::string IniDoc::value(const std::string& key) const {
    for (const Entry& e : entries_)
        if (keyEquals(e.key, key)) return e.value;
    throw std::runtime_error(name_ + ": missing key '" + key + "'" +
                             (sectionName_.empty() ? "" : " in [" + sectionName_ + "]"));
}

std::string IniDoc::optValue(const std::string& key, const std::string& fallback) const {
    for (const Entry& e : entries_)
        if (keyEquals(e.key, key)) return e.value;
    return fallback;
}

std::string IniDoc::joined(const std::string& key) const {
    std::string out;
    for (const std::string& v : values(key)) {
        if (!out.empty()) out += ' ';
        out += v;
    }
    return out;
}

const IniDoc& IniDoc::section(const std::string& name) const {
    for (const IniDoc& c : children_)
        if (keyEquals(c.sectionName_, name)) return c;
    throw std::runtime_error(name_ + ": missing section [" + name + "]");
}

std::vector<const IniDoc*> IniDoc::sections(const std::string& name) const {
    std::vector<const IniDoc*> out;
    for (const IniDoc& c : children_)
        if (keyEquals(c.sectionName_, name)) out.push_back(&c);
    return out;
}

IniDoc parseIni(const uint8_t* data, size_t size, const std::string& name) {
    IniDoc root;
    root.name_ = name;
    IniDoc* current = &root;
    size_t lineNo = 0;
    size_t i = 0;
    while (i < size) {
        size_t start = i;
        while (i < size && data[i] != '\n' && data[i] != '\r') ++i;
        std::string line(reinterpret_cast<const char*>(data + start), i - start);
        if (i < size && data[i] == '\r' && i + 1 < size && data[i + 1] == '\n') ++i;
        if (i < size) ++i;
        ++lineNo;

        const std::string t = trim(line);
        if (t.empty() || t[0] == ';') continue;
        if (t.front() == '[' && t.back() == ']') {
            IniDoc child;
            child.name_ = name;
            child.sectionName_ = trim(t.substr(1, t.size() - 2));
            root.children_.push_back(std::move(child));
            // push_back may reallocate; `current` is dead until this reassignment.
            current = &root.children_.back();
            continue;
        }
        const size_t eq = t.find('=');
        if (eq == std::string::npos)
            throw std::runtime_error(name + " line " + std::to_string(lineNo) +
                                     ": expected key=value, got '" + t + "'");
        current->entries_.push_back({trim(t.substr(0, eq)), trim(t.substr(eq + 1))});
    }
    return root;
}

IniDoc loadIni(const std::filesystem::path& path) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parseIni(bytes.data(), bytes.size(), path.string());
}

}  // namespace cwg2
