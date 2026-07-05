# Stage 2: File Formats — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Typed, documented, corpus-tested loaders for every remaining game data format (scenario/campaign/save/rule-table text formats + PCX overview maps), delivered as a new `cwg2_gamedata` library plus `docs/formats/` documentation and referential-integrity tests over all ~2,400 files.

**Architecture:** Two reader primitives (delimited table, INI) and a PCX decoder join the pure `cwg2_assets` layer; a new pure `cwg2_gamedata` library builds typed records on top. Records keep all raw fields alongside typed accessors for evidence-pinned columns, so semantic naming can grow without churn. Corpus tests assert exact counts and cross-file integrity.

**Tech Stack:** C++20, Catch2 v3 (existing infra). No new dependencies.

**Context for the engineer:** Repo `/Users/aaymeloglu/git/cwg2`, branch (created at execution start), build `build/` (Ninja), 33 tests passing. Spec: `docs/superpowers/specs/2026-07-05-stage2-file-formats-design.md`. Existing code: `engine/src/assets/` (wav, lbm, smk_video — study `lbm.cpp` for the error/`fail()` idiom), `engine/src/platform/`, tests in `engine/tests/`, corpus pattern in `engine/tests/corpus_test.cpp` (dataRoot via `CWG2_DATA` env → default `<repo>/iso`; SKIP when absent; exact counts). Game data (gitignored) under `iso/CWG2DATA/`: `SCENARIO/` (213 scenarios × 11 files), `CAMPAIGN/`, `SAVEGAME/`, `SPREAD/`; plus `gamefiles/WIN95/Data.dat`.

**Measured facts the plan encodes (do not re-derive, but verify when told to):**
- All formats are text except `.OVW` (PCX 3.0: encoding 1, 8-bit, 1 plane, palette in 769-byte trailer) and `.MRT` (IFF PBM — Stage 1's `loadLbm` already parses it).
- Tab-separated column counts INCLUDING a trailing empty field from the line's trailing tab: `UDT` 36 (canonical 35; some files have a leading blank line), `LDR` 20 (canonical 19), `ORG` 26 (canonical 25), `MHX` exactly 22 (canonical 21), `TMD` 6 (canonical 5), `MLB` 3 (canonical 2). `ORG`, `MHX` embed comma-separated sub-lists inside single tab fields.
- `MHX` row count = `xsize × ysize` from the matching `.MPF`.
- Key inventories: `NSC` = exactly {scenario, maplabel, terrmod, maphex, mapdesc, leader, unitdata, org}. `MPF` = {xsize, ysize, description}. `SCF` has 21 keys incl. repeated `description`/`text` lines and one stray `filename` key in one file. `SAV` = NSC's keys + {savegame, campsum}. `SPREAD/*.TXT` and `.BTL` have header rows; the 13 SPREAD tables are BRANCH(30 cols), CAMPAIGN(11), MUSIC(3), RANK(2), SOUNDFX(3), TERRFX(29), TERRMOD(6), TILEINFO(16), TRANSFX(7), TURNTIME(2), UNITTYPE(15), VIDEO(12), WEAPON(38).
- `CAMPAIGN/*.TXT` (17) and `SAVEGAME/*.CPS` (2) are empty placeholder files.
- Evidence for column names: `gamefiles/WIN95/Read_Scn.wri`, `Read_Map.wri`, `Read_Arm.wri` (extract text with `strings`), header rows, value analysis, cross-file joins.

---

### Task 1: Shared file reading + Stage 1 carryover cleanups

**Files:**
- Create: `engine/src/assets/file_bytes.h`
- Create: `engine/src/assets/file_bytes.cpp`
- Modify: `engine/src/assets/wav.cpp`
- Modify: `engine/src/assets/lbm.cpp`
- Modify: `engine/CMakeLists.txt`

- [ ] **Step 1: Write the helper**

`engine/src/assets/file_bytes.h`:

```cpp
#pragma once

#include <cstdint>
#include <filesystem>
#include <vector>

namespace cwg2 {

// Reads a whole file in one sized read (not byte-at-a-time iterators — this
// is the asset-load path). Throws std::runtime_error naming the full path on
// open or read failure.
std::vector<uint8_t> readFileBytes(const std::filesystem::path& path);

}  // namespace cwg2
```

`engine/src/assets/file_bytes.cpp`:

```cpp
#include "assets/file_bytes.h"

#include <fstream>
#include <stdexcept>

namespace cwg2 {

std::vector<uint8_t> readFileBytes(const std::filesystem::path& path) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) throw std::runtime_error(path.string() + ": cannot open");
    const std::streamsize size = f.tellg();
    f.seekg(0);
    std::vector<uint8_t> bytes(static_cast<size_t>(size));
    if (size > 0 && !f.read(reinterpret_cast<char*>(bytes.data()), size))
        throw std::runtime_error(path.string() + ": read error");
    return bytes;
}

}  // namespace cwg2
```

- [ ] **Step 2: Use it in loadWav/loadLbm and adopt full-path error labels**

In `engine/src/assets/wav.cpp`: add `#include "assets/file_bytes.h"`, remove the `<fstream>`/`<iterator>` includes if now unused, and replace the body of `loadWav` with:

```cpp
WavSound loadWav(const std::filesystem::path& path) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parseWav(bytes.data(), bytes.size(), path.string());
}
```

Same change in `engine/src/assets/lbm.cpp` for `loadLbm` (call `parseLbm(bytes.data(), bytes.size(), path.string())`). Note the label changes from `path.filename().string()` to `path.string()` — this is the agreed error-label convention (full path).

Also in `lbm.cpp`, add the duplicate-CMAP guard for parity with BMHD/BODY: in the CMAP branch, first line:

```cpp
            if (haveCmap) fail(name, off, "duplicate CMAP chunk");
```

and add `bool haveCmap = false;` next to the other flags, set `haveCmap = true;` at the end of the CMAP branch.

Finally, unify the RGBA packing (carryover: it exists in both `IndexedFramebuffer::toRGBA` and cwg2tool's `expandRgba`). In `engine/src/platform/framebuffer.h`, add below `struct Color`:

```cpp
// Packs one palette color as an SDL_PIXELFORMAT_RGBA32 word (R in the low
// byte, opaque alpha) — the single definition of the encoding used by
// IndexedFramebuffer::toRGBA and every image viewer.
inline uint32_t packRgba(Color c) {
    return 0xFF000000u | (static_cast<uint32_t>(c.b) << 16) |
           (static_cast<uint32_t>(c.g) << 8) | c.r;
}
```

In `framebuffer.cpp`, change `toRGBA`'s loop body to `out[i] = packRgba(palette_[pixels_[i]]);`. In `tools/cwg2tool.cpp`, change `expandRgba`'s loop body to `out[i] = packRgba(palette[pixels[i]]);` (keep the function — it handles arbitrary sizes; only the word-encoding is now shared).

CMake: add `src/assets/file_bytes.cpp` to the `cwg2_assets` sources.

- [ ] **Step 3: Build + full suite**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: `100% tests passed` (33 tests). The existing error-message tests assert the *name passed to parse\**, which tests pass directly, so the label change doesn't break them; corpus tests print full paths already.

- [ ] **Step 4: Commit**

```bash
git add engine
git commit -m "refactor: sized whole-file reads, full-path error labels, duplicate-CMAP guard"
```

---

### Task 2: Delimited-table reader (TDD)

**Files:**
- Create: `engine/src/assets/table.h`
- Create: `engine/src/assets/table.cpp`
- Create: `engine/tests/table_test.cpp`
- Modify: `engine/CMakeLists.txt`

- [ ] **Step 1: Write the failing tests**

`engine/tests/table_test.cpp`:

```cpp
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <vector>

#include "assets/table.h"

using namespace cwg2;

namespace {
std::vector<uint8_t> bytes(const std::string& s) { return {s.begin(), s.end()}; }
}  // namespace

TEST_CASE("splits tab-separated rows, strips CR, drops the trailing empty field") {
    // Real corpus rows end with "<tab>\r\n": trailing tab yields one empty
    // trailing field, which the reader strips.
    auto b = bytes("a\tb\tc\t\r\n1\t2\t3\t\r\n");
    Table t = parseTable(b.data(), b.size(), "t.udt", '\t');
    REQUIRE(t.rows.size() == 2);
    CHECK(t.rows[0] == std::vector<std::string>{"a", "b", "c"});
    CHECK(t.rows[1] == std::vector<std::string>{"1", "2", "3"});
}

TEST_CASE("keeps interior empty fields") {
    auto b = bytes("a\t\tc\r\n");
    Table t = parseTable(b.data(), b.size(), "t.txt", '\t');
    REQUIRE(t.rows.size() == 1);
    CHECK(t.rows[0] == std::vector<std::string>{"a", "", "c"});
}

TEST_CASE("skips blank lines (some corpus files start with one)") {
    auto b = bytes("\r\n1\t2\r\n\r\n3\t4\r\n");
    Table t = parseTable(b.data(), b.size(), "t.udt", '\t');
    REQUIRE(t.rows.size() == 2);
    CHECK(t.rows[0][0] == "1");
    CHECK(t.rows[1][0] == "3");
}

TEST_CASE("handles CR-only and missing final newline") {
    auto b = bytes("a\tb\rc\td");
    Table t = parseTable(b.data(), b.size(), "t.ftd", '\t');
    REQUIRE(t.rows.size() == 2);
    CHECK(t.rows[0] == std::vector<std::string>{"a", "b"});
    CHECK(t.rows[1] == std::vector<std::string>{"c", "d"});
}

TEST_CASE("comma delimiter works") {
    auto b = bytes("x,y\n1,2\n");
    Table t = parseTable(b.data(), b.size(), "t.csv", ',');
    CHECK(t.rows[0] == std::vector<std::string>{"x", "y"});
}

TEST_CASE("splitList splits comma sub-lists dropping the trailing empty entry") {
    // MHX/ORG embed "99999,99999,99999,99999," inside one tab field.
    CHECK(splitList("99999,99999,") == std::vector<std::string>{"99999", "99999"});
    CHECK(splitList("7") == std::vector<std::string>{"7"});
    CHECK(splitList("") == std::vector<std::string>{});
}

TEST_CASE("fieldInt converts with context in the error") {
    Table t;
    t.name = "t.udt";
    t.rows = {{"12", "oops"}};
    CHECK(fieldInt(t, 0, 0) == 12);
    try {
        fieldInt(t, 0, 1);
        FAIL("expected throw");
    } catch (const std::exception& e) {
        std::string msg = e.what();
        CHECK(msg.find("t.udt") != std::string::npos);
        CHECK(msg.find("row 0") != std::string::npos);
        CHECK(msg.find("col 1") != std::string::npos);
        CHECK(msg.find("oops") != std::string::npos);
    }
}

TEST_CASE("fieldInt rejects out-of-range indices with context") {
    Table t;
    t.name = "t.udt";
    t.rows = {{"1"}};
    try {
        fieldInt(t, 0, 5);
        FAIL("expected throw");
    } catch (const std::exception& e) {
        CHECK(std::string(e.what()).find("col 5") != std::string::npos);
    }
}
```

- [ ] **Step 2: Header + stub, wire CMake, verify red**

`engine/src/assets/table.h`:

```cpp
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace cwg2 {

// A delimited text table: rows of string fields. The game's tabular formats
// (UDT/LDR/ORG/MHX/TMD/MLB/BTL/SPREAD) are tab-separated with CRLF or CR line
// endings, a trailing delimiter on each row (stripped here as one trailing
// empty field), occasional blank lines (skipped), and comma sub-lists inside
// single fields (split separately via splitList). Quote characters are
// ordinary text.
struct Table {
    std::string name;                                // label for error messages
    std::vector<std::vector<std::string>> rows;
};

Table parseTable(const uint8_t* data, size_t size, const std::string& name, char delimiter);
Table loadTable(const std::filesystem::path& path, char delimiter);

// Splits a comma sub-list field; a trailing comma's empty entry is dropped.
std::vector<std::string> splitList(const std::string& field);

// Typed access with loud context: "<name> row R col C: ..." on bad index or
// non-numeric content.
int fieldInt(const Table& t, size_t row, size_t col);
const std::string& fieldStr(const Table& t, size_t row, size_t col);

}  // namespace cwg2
```

`engine/src/assets/table.cpp` — just `#include "assets/table.h"`.

CMake: add `src/assets/table.cpp` to `cwg2_assets` sources; add `tests/table_test.cpp` to `cwg2_tests` sources.

Run: `cmake --build build 2>&1 | tail -8`
Expected: link errors — undefined `cwg2::parseTable`, `splitList`, `fieldInt`, `fieldStr`.

- [ ] **Step 3: Implement**

`engine/src/assets/table.cpp`:

```cpp
#include "assets/table.h"

#include <charconv>
#include <stdexcept>

#include "assets/file_bytes.h"

namespace cwg2 {
namespace {

[[noreturn]] void failAt(const std::string& name, size_t row, size_t col,
                         const std::string& what) {
    throw std::runtime_error(name + " row " + std::to_string(row) + " col " +
                             std::to_string(col) + ": " + what);
}

}  // namespace

Table parseTable(const uint8_t* data, size_t size, const std::string& name, char delimiter) {
    Table t;
    t.name = name;
    std::vector<std::string> row;
    std::string field;
    auto endField = [&] {
        row.push_back(std::move(field));
        field.clear();
    };
    auto endRow = [&] {
        endField();
        // A trailing delimiter produces one empty trailing field: strip it.
        if (row.size() > 1 && row.back().empty()) row.pop_back();
        const bool blank = row.size() == 1 && row[0].empty();
        if (!blank) t.rows.push_back(std::move(row));
        row.clear();
    };
    for (size_t i = 0; i < size; ++i) {
        const char c = static_cast<char>(data[i]);
        if (c == delimiter) {
            endField();
        } else if (c == '\r') {
            endRow();
            if (i + 1 < size && data[i + 1] == '\n') ++i;
        } else if (c == '\n') {
            endRow();
        } else {
            field.push_back(c);
        }
    }
    if (!field.empty() || !row.empty()) endRow();  // no final newline
    return t;
}

Table loadTable(const std::filesystem::path& path, char delimiter) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parseTable(bytes.data(), bytes.size(), path.string(), delimiter);
}

std::vector<std::string> splitList(const std::string& field) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : field) {
        if (c == ',') {
            out.push_back(std::move(cur));
            cur.clear();
        } else {
            cur.push_back(c);
        }
    }
    if (!cur.empty()) out.push_back(std::move(cur));
    return out;
}

const std::string& fieldStr(const Table& t, size_t row, size_t col) {
    if (row >= t.rows.size())
        failAt(t.name, row, col, "row out of range (" + std::to_string(t.rows.size()) + " rows)");
    if (col >= t.rows[row].size())
        failAt(t.name, row, col,
               "col out of range (" + std::to_string(t.rows[row].size()) + " cols)");
    return t.rows[row][col];
}

int fieldInt(const Table& t, size_t row, size_t col) {
    const std::string& s = fieldStr(t, row, col);
    int value = 0;
    const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), value);
    if (ec != std::errc() || ptr != s.data() + s.size())
        failAt(t.name, row, col, "not an integer: '" + s + "'");
    return value;
}

}  // namespace cwg2
```

- [ ] **Step 4: Verify green**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: `100% tests passed` (41 tests).

- [ ] **Step 5: Commit**

```bash
git add engine
git commit -m "feat: delimited-table reader for the game's tabular text formats"
```

---

### Task 3: INI / key=value reader (TDD)

**Files:**
- Create: `engine/src/assets/ini.h`
- Create: `engine/src/assets/ini.cpp`
- Create: `engine/tests/ini_test.cpp`
- Modify: `engine/CMakeLists.txt`

- [ ] **Step 1: Write the failing tests**

`engine/tests/ini_test.cpp`:

```cpp
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <vector>

#include "assets/ini.h"

using namespace cwg2;

namespace {
std::vector<uint8_t> bytes(const std::string& s) { return {s.begin(), s.end()}; }
}  // namespace

TEST_CASE("parses key=value with whitespace trim and CRLF") {
    auto b = bytes("xsize=30\r\nysize = 40\r\n");
    IniDoc doc = parseIni(b.data(), b.size(), "t.mpf");
    CHECK(doc.value("xsize") == "30");
    CHECK(doc.value("ysize") == "40");
}

TEST_CASE("keys are case-insensitive; values keep their case") {
    // Data.dat mixes 'idOfBattle' and 'IdOfBattle'.
    auto b = bytes("idOfBattle=cb_a\r\nIdOfBattle=cb_B\r\n");
    IniDoc doc = parseIni(b.data(), b.size(), "t.dat");
    auto all = doc.values("IDOFBATTLE");
    REQUIRE(all.size() == 2);
    CHECK(all[0] == "cb_a");
    CHECK(all[1] == "cb_B");
}

TEST_CASE("repeated keys preserve order (wrapped description lines)") {
    auto b = bytes("description=part one \r\ndescription=part two\r\n");
    IniDoc doc = parseIni(b.data(), b.size(), "t.scf");
    auto d = doc.values("description");
    REQUIRE(d.size() == 2);
    CHECK(d[0] == "part one");  // note: value is trimmed
    CHECK(doc.joined("description") == "part one part two");
}

TEST_CASE("sections partition keys; sectionless keys live in the empty section") {
    auto b = bytes("top=1\r\n[Campaign]\r\nname=A\r\n[Battle]\r\nname=B\r\n");
    IniDoc doc = parseIni(b.data(), b.size(), "t.dat");
    CHECK(doc.value("top") == "1");
    CHECK(doc.section("Campaign").value("name") == "A");
    CHECK(doc.section("Battle").value("name") == "B");
    CHECK(doc.sections("Battle").size() == 1);
}

TEST_CASE("comment and blank lines are skipped") {
    auto b = bytes(";\r\n; comment\r\n\r\nkey=v\r\n");
    IniDoc doc = parseIni(b.data(), b.size(), "t.dat");
    CHECK(doc.value("key") == "v");
}

TEST_CASE("missing key: value() throws with file+key, optValue() returns fallback") {
    auto b = bytes("a=1\r\n");
    IniDoc doc = parseIni(b.data(), b.size(), "t.mpf");
    CHECK(doc.optValue("nope", "42") == "42");
    try {
        doc.value("nope");
        FAIL("expected throw");
    } catch (const std::exception& e) {
        std::string msg = e.what();
        CHECK(msg.find("t.mpf") != std::string::npos);
        CHECK(msg.find("nope") != std::string::npos);
    }
}

TEST_CASE("lines without '=' outside sections are rejected loudly") {
    auto b = bytes("key=1\r\nnot a kv line\r\n");
    try {
        parseIni(b.data(), b.size(), "bad.mpf");
        FAIL("expected throw");
    } catch (const std::exception& e) {
        std::string msg = e.what();
        CHECK(msg.find("bad.mpf") != std::string::npos);
        CHECK(msg.find("line 2") != std::string::npos);
    }
}
```

- [ ] **Step 2: Header + stub, wire CMake, verify red**

`engine/src/assets/ini.h`:

```cpp
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace cwg2 {

// Key=value reader for the game's metadata formats (SCF/MPF/NSC/SAV/CMP,
// Data.dat). Keys are matched case-insensitively and whitespace-trimmed;
// values are trimmed but keep their case. Repeated keys keep file order
// (wrapped description lines, repeated id lists). '[section]' headers start a
// new section; keys before any header live in the unnamed section. ';' lines
// and blank lines are skipped. Throws std::runtime_error with file + line.
class IniDoc {
public:
    struct Entry {
        std::string key;    // as written
        std::string value;  // trimmed
    };

    // All values for `key` (case-insensitive), in file order, this section only.
    std::vector<std::string> values(const std::string& key) const;
    // Exactly-one convenience: first value; throws if absent.
    std::string value(const std::string& key) const;
    std::string optValue(const std::string& key, const std::string& fallback) const;
    // All values for `key` concatenated with single spaces (wrapped text).
    std::string joined(const std::string& key) const;

    // First section with this name; throws if absent. sections() returns all
    // (Data.dat has 20 [Battle] sections).
    const IniDoc& section(const std::string& name) const;
    std::vector<const IniDoc*> sections(const std::string& name) const;

    std::string name_;                 // error label (file path)
    std::string sectionName_;
    std::vector<Entry> entries_;
    std::vector<IniDoc> children_;
};

IniDoc parseIni(const uint8_t* data, size_t size, const std::string& name);
IniDoc loadIni(const std::filesystem::path& path);

}  // namespace cwg2
```

`engine/src/assets/ini.cpp` — just `#include "assets/ini.h"`.

CMake: add `src/assets/ini.cpp` to `cwg2_assets`; `tests/ini_test.cpp` to `cwg2_tests`.

Run: `cmake --build build 2>&1 | tail -8`
Expected: link errors — undefined `cwg2::parseIni` etc.

- [ ] **Step 3: Implement**

`engine/src/assets/ini.cpp`:

```cpp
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
```

- [ ] **Step 4: Verify green**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: `100% tests passed` (48 tests).

- [ ] **Step 5: Commit**

```bash
git add engine
git commit -m "feat: INI/key=value reader with sections, repeated keys, case-insensitive lookup"
```

---

### Task 4: PCX decoder + shared IndexedImage (TDD)

**Files:**
- Create: `engine/src/assets/indexed_image.h`
- Create: `engine/src/assets/pcx.h`
- Create: `engine/src/assets/pcx.cpp`
- Create: `engine/tests/pcx_test.cpp`
- Modify: `engine/src/assets/lbm.h`
- Modify: `engine/CMakeLists.txt`

- [ ] **Step 1: Extract the shared image struct**

`engine/src/assets/indexed_image.h`:

```cpp
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "platform/framebuffer.h"  // Color

namespace cwg2 {

// 8-bit indexed image with palette — produced by both the LBM and PCX
// decoders, consumed by viewers and (later) the renderer.
struct IndexedImage {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> pixels;       // width*height palette indices, row-major
    std::array<Color, 256> palette{};  // unset entries are black
};

}  // namespace cwg2
```

In `engine/src/assets/lbm.h`: remove the `LbmImage` struct definition and the
`<array>`/`<vector>` includes it needed, add `#include "assets/indexed_image.h"`,
and add:

```cpp
using LbmImage = IndexedImage;
```

(The struct's fields are identical, so `lbm.cpp` and all callers compile unchanged.)

- [ ] **Step 2: Write the failing PCX tests**

`engine/tests/pcx_test.cpp`:

```cpp
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <string>
#include <vector>

#include "assets/pcx.h"

using namespace cwg2;

namespace {

void pushLe16(std::vector<uint8_t>& v, uint16_t x) {
    v.push_back(uint8_t(x & 0xFF));
    v.push_back(uint8_t(x >> 8));
}

// Builds a minimal 8-bit single-plane PCX: 128-byte header, RLE body,
// 0x0C marker + 768-byte palette trailer.
std::vector<uint8_t> makePcx(uint16_t w, uint16_t h, uint16_t bytesPerLine,
                             const std::vector<uint8_t>& rleBody) {
    std::vector<uint8_t> v(128, 0);
    v[0] = 0x0A;  // manufacturer
    v[1] = 5;     // version
    v[2] = 1;     // encoding: RLE
    v[3] = 8;     // bits per pixel
    // xmin=0, ymin=0 already zero; xmax/ymax:
    v[8] = uint8_t((w - 1) & 0xFF);
    v[9] = uint8_t((w - 1) >> 8);
    v[10] = uint8_t((h - 1) & 0xFF);
    v[11] = uint8_t((h - 1) >> 8);
    v[65] = 1;  // planes
    v[66] = uint8_t(bytesPerLine & 0xFF);
    v[67] = uint8_t(bytesPerLine >> 8);
    v.insert(v.end(), rleBody.begin(), rleBody.end());
    v.push_back(0x0C);
    for (int i = 0; i < 256; ++i) {
        v.push_back(uint8_t(i));        // r
        v.push_back(uint8_t(255 - i));  // g
        v.push_back(uint8_t(i / 2));    // b
    }
    return v;
}

}  // namespace

TEST_CASE("decodes RLE PCX with palette") {
    // 4x2, bytesPerLine 4. Row 1: run of 4 x value 7 (0xC4 0x07).
    // Row 2: literal 1,2 then run of 2 x 9 (0xC2 0x09). Literals < 0xC0 are raw.
    std::vector<uint8_t> body = {0xC4, 0x07, 0x01, 0x02, 0xC2, 0x09};
    auto v = makePcx(4, 2, 4, body);
    IndexedImage img = parsePcx(v.data(), v.size(), "t.pcx");
    CHECK(img.width == 4);
    CHECK(img.height == 2);
    REQUIRE(img.pixels.size() == 8);
    CHECK(img.pixels[0] == 7);
    CHECK(img.pixels[3] == 7);
    CHECK(img.pixels[4] == 1);
    CHECK(img.pixels[5] == 2);
    CHECK(img.pixels[6] == 9);
    CHECK(img.pixels[7] == 9);
    CHECK(img.palette[10].r == 10);
    CHECK(img.palette[10].g == 245);
    CHECK(img.palette[10].b == 5);
}

TEST_CASE("strips padding when bytesPerLine exceeds width") {
    // width 3, bytesPerLine 4: one pad byte per row, dropped.
    std::vector<uint8_t> body = {0x01, 0x02, 0x03, 0x63,  // row 0 + pad 0x63
                                 0x04, 0x05, 0x06, 0x63};
    auto v = makePcx(3, 2, 4, body);
    IndexedImage img = parsePcx(v.data(), v.size(), "t.pcx");
    REQUIRE(img.pixels.size() == 6);
    CHECK(img.pixels == std::vector<uint8_t>{1, 2, 3, 4, 5, 6});
}

TEST_CASE("rejects wrong magic / unsupported format loudly") {
    std::vector<uint8_t> junk(200, 0);
    try {
        parsePcx(junk.data(), junk.size(), "bad.pcx");
        FAIL("expected throw");
    } catch (const std::exception& e) {
        CHECK(std::string(e.what()).find("bad.pcx") != std::string::npos);
    }
    auto v = makePcx(2, 1, 2, {0x01, 0x02});
    v[3] = 4;  // bits per pixel: unsupported
    try {
        parsePcx(v.data(), v.size(), "bpp.pcx");
        FAIL("expected throw");
    } catch (const std::exception& e) {
        CHECK(std::string(e.what()).find("bits") != std::string::npos);
    }
}

TEST_CASE("rejects missing palette trailer") {
    auto v = makePcx(2, 1, 2, {0x01, 0x02});
    v.resize(v.size() - 769);  // chop marker + palette
    try {
        parsePcx(v.data(), v.size(), "nopal.pcx");
        FAIL("expected throw");
    } catch (const std::exception& e) {
        CHECK(std::string(e.what()).find("palette") != std::string::npos);
    }
}

TEST_CASE("rejects RLE overrun of the pixel area") {
    // Run of 4 but bytesPerLine*height is 2.
    auto v = makePcx(2, 1, 2, {0xC4, 0x07});
    try {
        parsePcx(v.data(), v.size(), "over.pcx");
        FAIL("expected throw");
    } catch (const std::exception& e) {
        CHECK(std::string(e.what()).find("over.pcx") != std::string::npos);
    }
}
```

- [ ] **Step 3: Header + stub, wire CMake, verify red**

`engine/src/assets/pcx.h`:

```cpp
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

#include "assets/indexed_image.h"

namespace cwg2 {

// PCX decoder covering exactly the variant the game ships for .OVW overview
// maps: version 5 header, RLE encoding, 8 bits/pixel, 1 plane, 256-color
// palette in the 769-byte trailer (0x0C marker + 768 bytes). Anything else is
// rejected loudly. Throws std::runtime_error naming file and offset.
IndexedImage parsePcx(const uint8_t* data, size_t size, const std::string& name);
IndexedImage loadPcx(const std::filesystem::path& path);

}  // namespace cwg2
```

`engine/src/assets/pcx.cpp` — just `#include "assets/pcx.h"`.

CMake: add `src/assets/pcx.cpp` to `cwg2_assets`; `tests/pcx_test.cpp` to `cwg2_tests`.

Run: `cmake --build build 2>&1 | tail -8`
Expected: link errors — undefined `cwg2::parsePcx`.

- [ ] **Step 4: Implement**

`engine/src/assets/pcx.cpp`:

```cpp
#include "assets/pcx.h"

#include <stdexcept>
#include <string>
#include <vector>

#include "assets/file_bytes.h"

namespace cwg2 {
namespace {

[[noreturn]] void fail(const std::string& name, size_t off, const std::string& what) {
    throw std::runtime_error(name + " @" + std::to_string(off) + ": " + what);
}

uint16_t u16le(const uint8_t* d, size_t off) {
    return static_cast<uint16_t>(d[off] | (d[off + 1] << 8));
}

}  // namespace

IndexedImage parsePcx(const uint8_t* d, size_t size, const std::string& name) {
    if (size < 128 + 769) fail(name, 0, "too small for a paletted PCX");
    if (d[0] != 0x0A) fail(name, 0, "not a PCX (manufacturer byte)");
    if (d[2] != 1) fail(name, 2, "unsupported encoding " + std::to_string(d[2]));
    if (d[3] != 8) fail(name, 3, "unsupported bits/pixel " + std::to_string(d[3]));
    if (d[65] != 1) fail(name, 65, "unsupported plane count " + std::to_string(d[65]));

    const int xmin = u16le(d, 4), ymin = u16le(d, 6);
    const int xmax = u16le(d, 8), ymax = u16le(d, 10);
    const int width = xmax - xmin + 1;
    const int height = ymax - ymin + 1;
    if (width <= 0 || height <= 0)
        fail(name, 4, "degenerate dimensions " + std::to_string(width) + "x" +
                          std::to_string(height));
    const size_t bytesPerLine = u16le(d, 66);
    if (bytesPerLine < size_t(width)) fail(name, 66, "bytesPerLine smaller than width");

    // Palette trailer: 0x0C marker + 768 bytes at end of file.
    const size_t palOff = size - 769;
    if (d[palOff] != 0x0C) fail(name, palOff, "missing 256-color palette trailer");

    IndexedImage out;
    out.width = width;
    out.height = height;
    for (int i = 0; i < 256; ++i)
        out.palette[i] = Color{d[palOff + 1 + i * 3], d[palOff + 2 + i * 3],
                               d[palOff + 3 + i * 3]};

    // RLE-decode the full scanline area, then strip per-row padding.
    const size_t expected = bytesPerLine * size_t(height);
    std::vector<uint8_t> rows;
    rows.reserve(expected);
    size_t i = 128;
    while (rows.size() < expected) {
        if (i >= palOff) fail(name, i, "RLE data ended before image complete");
        const uint8_t b = d[i++];
        if ((b & 0xC0) == 0xC0) {
            const size_t count = b & 0x3F;
            if (i >= palOff) fail(name, i, "RLE run missing value byte");
            if (rows.size() + count > expected)
                fail(name, i, "RLE run overruns image area");
            rows.insert(rows.end(), count, d[i++]);
        } else {
            rows.push_back(b);
        }
    }
    if (bytesPerLine == size_t(width)) {
        out.pixels = std::move(rows);
    } else {
        out.pixels.reserve(size_t(width) * height);
        for (int y = 0; y < height; ++y)
            out.pixels.insert(out.pixels.end(), rows.begin() + y * bytesPerLine,
                              rows.begin() + y * bytesPerLine + width);
    }
    return out;
}

IndexedImage loadPcx(const std::filesystem::path& path) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parsePcx(bytes.data(), bytes.size(), path.string());
}

}  // namespace cwg2
```

- [ ] **Step 5: Verify green, then corpus-check OVW immediately**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: `100% tests passed` (53 tests).

Append to `engine/tests/corpus_test.cpp` (add `#include "assets/pcx.h"`):

```cpp
TEST_CASE("corpus: every shipped OVW decodes as PCX", "[corpus]") {
    const fs::path root = dataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const auto files = collect(root, ".ovw");
    CHECK(files.size() == 215);
    for (const auto& f : files) {
        INFO(f.string());
        const IndexedImage img = loadPcx(f);
        CHECK(img.width > 0);
        CHECK(img.height > 0);
        CHECK(img.pixels.size() == size_t(img.width) * img.height);
    }
}
```

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: `100% tests passed` (54 tests) — all 215 OVWs decode. If one fails, investigate the header at the named offset before changing anything (`xxd <file> | head`).

- [ ] **Step 6: Commit**

```bash
git add engine
git commit -m "feat: PCX decoder for OVW overview maps; shared IndexedImage type"
```

---

### Task 5: cwg2_gamedata scaffolding — paths, manifests, scenario metadata, map metadata

**Files:**
- Create: `engine/src/gamedata/gamedata_paths.h`
- Create: `engine/src/gamedata/scenario.h`
- Create: `engine/src/gamedata/scenario.cpp`
- Create: `engine/tests/gamedata_test.cpp`
- Create: `engine/tests/corpus_gamedata_test.cpp`
- Modify: `engine/CMakeLists.txt`

- [ ] **Step 1: Write the failing tests**

`engine/tests/gamedata_test.cpp`:

```cpp
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <vector>

#include "gamedata/scenario.h"

using namespace cwg2;

namespace {
std::vector<uint8_t> bytes(const std::string& s) { return {s.begin(), s.end()}; }
}  // namespace

TEST_CASE("parses an NSC manifest") {
    auto b = bytes(
        "scenario=2Fred1.scf\r\nmaplabel=2Fred1.mlb\r\nterrmod=2Fred1.tmd\r\n"
        "maphex=2Fred1.mhx\r\nmapdesc=2Fred1.mpf\r\nleader=2Fred1.ldr\r\n"
        "unitdata=2Fred1.udt\r\norg=2Fred1.org\r\n");
    ScenarioManifest m = parseScenarioManifest(b.data(), b.size(), "t.nsc");
    CHECK(m.scenario == "2Fred1.scf");
    CHECK(m.maphex == "2Fred1.mhx");
    CHECK(m.org == "2Fred1.org");
}

TEST_CASE("manifest with a missing entry throws naming the key") {
    auto b = bytes("scenario=x.scf\r\n");
    try {
        parseScenarioManifest(b.data(), b.size(), "t.nsc");
        FAIL("expected throw");
    } catch (const std::exception& e) {
        CHECK(std::string(e.what()).find("maplabel") != std::string::npos);
    }
}

TEST_CASE("parses SCF metadata: names, wrapped description, dates, sides") {
    auto b = bytes(
        "full_filename=Test Battle\r\ndescription=one \r\ndescription=two\r\n"
        "text=long one \r\ntext=long two\r\n"
        "first_player=0\r\nf_historical=1\r\nlevel=1\r\n"
        "fmonth=5\r\nfday=3\r\nfyear=1863\r\nftime=10\r\n"
        "lmonth=5\r\nlday=3\r\nlyear=1863\r\nltime=18\r\n"
        "VP=0,100,\r\nsupply=5000,4000,\r\nmorale=80,90,\r\n"
        "r_leader_name=Lee\r\nr_leader_gfx_id=38\r\n"
        "u_leader_name=Hooker\r\nu_leader_gfx_id=12\r\n");
    ScenarioInfo s = parseScenarioInfo(b.data(), b.size(), "t.scf");
    CHECK(s.fullName == "Test Battle");
    CHECK(s.shortDescription == "one two");
    CHECK(s.fullDescription == "long one long two");
    CHECK(s.firstPlayer == 0);
    CHECK(s.historical == 1);
    CHECK(s.firstTurn.month == 5);
    CHECK(s.lastTurn.hour == 18);
    CHECK(s.vp == std::vector<int>{0, 100});
    CHECK(s.rebLeaderName == "Lee");
    CHECK(s.unionLeaderGfxId == 12);
}

TEST_CASE("parses MPF map metadata; xsize/ysize/description") {
    auto b = bytes("xsize=30\r\nysize=40\r\ndescription=SECOND FREDERICKSBURG\r\n");
    MapInfo m = parseMapInfo(b.data(), b.size(), "t.mpf");
    CHECK(m.xsize == 30);
    CHECK(m.ysize == 40);
    CHECK(m.description == "SECOND FREDERICKSBURG");
}
```

- [ ] **Step 2: Headers + stubs, wire CMake, verify red**

`engine/src/gamedata/gamedata_paths.h`:

```cpp
#pragma once

#include <filesystem>

namespace cwg2 {

// Data-directory layout under a CWG2DATA root, mirroring Civilwar.ini's path
// keys. Everything takes the root explicitly — no globals.
struct GameDataPaths {
    std::filesystem::path root;  // .../CWG2DATA

    std::filesystem::path scenarioDir() const { return root / "SCENARIO"; }
    std::filesystem::path campaignDir() const { return root / "CAMPAIGN"; }
    std::filesystem::path saveDir() const { return root / "SAVEGAME"; }
    std::filesystem::path spreadDir() const { return root / "SPREAD"; }
};

}  // namespace cwg2
```

`engine/src/gamedata/scenario.h`:

```cpp
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace cwg2 {

// The .NSC manifest: names the sibling files composing one scenario.
// All eight entries are required (measured: present in all 213 scenarios).
struct ScenarioManifest {
    std::string scenario;  // .scf
    std::string maplabel;  // .mlb
    std::string terrmod;   // .tmd
    std::string maphex;    // .mhx
    std::string mapdesc;   // .mpf
    std::string leader;    // .ldr
    std::string unitdata;  // .udt
    std::string org;       // .org
};

struct GameDate {
    int month = 0, day = 0, year = 0, hour = 0;
};

// The .SCF scenario metadata. Field names follow the file's own keys and the
// CD's editing docs (Read_Scn.wri): first_player side, historical flag,
// unit-size level, first/last turn datetimes, per-side VP/supply/morale.
struct ScenarioInfo {
    std::string fullName;          // full_filename
    std::string shortDescription;  // description= lines, joined
    std::string fullDescription;   // text= lines, joined
    int firstPlayer = 0;
    int historical = 0;  // f_historical
    int level = 0;       // unit size: brigade/regiment selector
    GameDate firstTurn;  // fmonth/fday/fyear/ftime
    GameDate lastTurn;   // lmonth/lday/lyear/ltime
    std::vector<int> vp;      // per-side comma list
    std::vector<int> supply;  // per-side comma list
    std::vector<int> morale;  // per-side comma list
    std::string rebLeaderName;
    int rebLeaderGfxId = 0;
    std::string unionLeaderName;
    int unionLeaderGfxId = 0;
};

// The .MPF map metadata.
struct MapInfo {
    int xsize = 0;
    int ysize = 0;
    std::string description;
};

ScenarioManifest parseScenarioManifest(const uint8_t* data, size_t size,
                                       const std::string& name);
ScenarioManifest loadScenarioManifest(const std::filesystem::path& path);

ScenarioInfo parseScenarioInfo(const uint8_t* data, size_t size, const std::string& name);
ScenarioInfo loadScenarioInfo(const std::filesystem::path& path);

MapInfo parseMapInfo(const uint8_t* data, size_t size, const std::string& name);
MapInfo loadMapInfo(const std::filesystem::path& path);

}  // namespace cwg2
```

`engine/src/gamedata/scenario.cpp` — just `#include "gamedata/scenario.h"`.

CMake — new library after the `cwg2_assets` block:

```cmake
add_library(cwg2_gamedata src/gamedata/scenario.cpp)
target_include_directories(cwg2_gamedata PUBLIC src)
target_compile_options(cwg2_gamedata PRIVATE -Wall -Wextra)
target_link_libraries(cwg2_gamedata PUBLIC cwg2_assets)
```

Tests: add `tests/gamedata_test.cpp` and `tests/corpus_gamedata_test.cpp` (create the latter with just the includes below for now) to `cwg2_tests` sources; add `cwg2_gamedata` to its link libraries.

`engine/tests/corpus_gamedata_test.cpp` (initial content):

```cpp
// Corpus + referential-integrity tests for the typed game-data layer.
// Same CWG2_DATA/SKIP convention as corpus_test.cpp.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "gamedata/gamedata_paths.h"
#include "gamedata/scenario.h"

namespace fs = std::filesystem;
using namespace cwg2;

namespace {

fs::path dataRoot() {
    if (const char* env = std::getenv("CWG2_DATA")) return fs::path(env);
    return fs::path(CWG2_REPO_ROOT) / "iso";
}

std::vector<fs::path> collect(const fs::path& root, const std::string& wantExt) {
    std::vector<fs::path> out;
    for (const auto& e : fs::recursive_directory_iterator(root)) {
        if (!e.is_regular_file()) continue;
        std::string ext = e.path().extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(),
                       [](unsigned char c) { return char(std::tolower(c)); });
        if (ext == wantExt) out.push_back(e.path());
    }
    std::sort(out.begin(), out.end());
    return out;
}

}  // namespace

TEST_CASE("corpus: every NSC manifest parses and its targets exist", "[corpus]") {
    const fs::path root = dataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const auto files = collect(root, ".nsc");
    CHECK(files.size() == 213);
    for (const auto& f : files) {
        INFO(f.string());
        const ScenarioManifest m = loadScenarioManifest(f);
        const fs::path dir = f.parent_path();
        for (const std::string& target :
             {m.scenario, m.maplabel, m.terrmod, m.maphex, m.mapdesc, m.leader,
              m.unitdata, m.org}) {
            INFO("target: " + target);
            CHECK(fs::exists(dir / target));
        }
    }
}

TEST_CASE("corpus: every SCF parses", "[corpus]") {
    const fs::path root = dataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const auto files = collect(root, ".scf");
    CHECK(files.size() == 213);
    for (const auto& f : files) {
        INFO(f.string());
        const ScenarioInfo s = loadScenarioInfo(f);
        CHECK(!s.fullName.empty());
        CHECK((s.firstPlayer == 0 || s.firstPlayer == 1));
        CHECK(s.firstTurn.year >= 1861);
        CHECK(s.firstTurn.year <= 1866);
    }
}

TEST_CASE("corpus: every MPF parses with sane dimensions", "[corpus]") {
    const fs::path root = dataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const auto files = collect(root, ".mpf");
    CHECK(files.size() == 213);
    for (const auto& f : files) {
        INFO(f.string());
        const MapInfo m = loadMapInfo(f);
        // Editor limits per Read_Map.wri: 25x20 min, 100x100 max (+1 slack
        // observed in shipped data — assert the loose bound and record reality).
        CHECK(m.xsize >= 20);
        CHECK(m.xsize <= 101);
        CHECK(m.ysize >= 19);
        CHECK(m.ysize <= 101);
    }
}
```

Run: `cmake --build build 2>&1 | tail -8`
Expected: link errors — undefined `cwg2::parseScenarioManifest` etc.

- [ ] **Step 3: Implement**

`engine/src/gamedata/scenario.cpp`:

```cpp
#include "gamedata/scenario.h"

#include <charconv>
#include <stdexcept>

#include "assets/file_bytes.h"
#include "assets/ini.h"
#include "assets/table.h"  // splitList

namespace cwg2 {
namespace {

int toInt(const std::string& s, const std::string& context) {
    int value = 0;
    const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), value);
    if (ec != std::errc() || ptr != s.data() + s.size())
        throw std::runtime_error(context + ": not an integer: '" + s + "'");
    return value;
}

std::vector<int> toIntList(const std::string& s, const std::string& context) {
    std::vector<int> out;
    for (const std::string& part : splitList(s)) out.push_back(toInt(part, context));
    return out;
}

}  // namespace

ScenarioManifest parseScenarioManifest(const uint8_t* data, size_t size,
                                       const std::string& name) {
    const IniDoc doc = parseIni(data, size, name);
    ScenarioManifest m;
    m.scenario = doc.value("scenario");
    m.maplabel = doc.value("maplabel");
    m.terrmod = doc.value("terrmod");
    m.maphex = doc.value("maphex");
    m.mapdesc = doc.value("mapdesc");
    m.leader = doc.value("leader");
    m.unitdata = doc.value("unitdata");
    m.org = doc.value("org");
    return m;
}

ScenarioManifest loadScenarioManifest(const std::filesystem::path& path) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parseScenarioManifest(bytes.data(), bytes.size(), path.string());
}

ScenarioInfo parseScenarioInfo(const uint8_t* data, size_t size, const std::string& name) {
    const IniDoc doc = parseIni(data, size, name);
    ScenarioInfo s;
    s.fullName = doc.value("full_filename");
    s.shortDescription = doc.joined("description");
    s.fullDescription = doc.joined("text");
    s.firstPlayer = toInt(doc.value("first_player"), name + " first_player");
    s.historical = toInt(doc.value("f_historical"), name + " f_historical");
    s.level = toInt(doc.value("level"), name + " level");
    s.firstTurn = {toInt(doc.value("fmonth"), name), toInt(doc.value("fday"), name),
                   toInt(doc.value("fyear"), name), toInt(doc.value("ftime"), name)};
    s.lastTurn = {toInt(doc.value("lmonth"), name), toInt(doc.value("lday"), name),
                  toInt(doc.value("lyear"), name), toInt(doc.value("ltime"), name)};
    s.vp = toIntList(doc.value("VP"), name + " VP");
    s.supply = toIntList(doc.value("supply"), name + " supply");
    s.morale = toIntList(doc.value("morale"), name + " morale");
    s.rebLeaderName = doc.value("r_leader_name");
    s.rebLeaderGfxId = toInt(doc.value("r_leader_gfx_id"), name + " r_leader_gfx_id");
    s.unionLeaderName = doc.value("u_leader_name");
    s.unionLeaderGfxId = toInt(doc.value("u_leader_gfx_id"), name + " u_leader_gfx_id");
    return s;
}

ScenarioInfo loadScenarioInfo(const std::filesystem::path& path) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parseScenarioInfo(bytes.data(), bytes.size(), path.string());
}

MapInfo parseMapInfo(const uint8_t* data, size_t size, const std::string& name) {
    const IniDoc doc = parseIni(data, size, name);
    MapInfo m;
    m.xsize = toInt(doc.value("xsize"), name + " xsize");
    m.ysize = toInt(doc.value("ysize"), name + " ysize");
    m.description = doc.joined("description");
    return m;
}

MapInfo loadMapInfo(const std::filesystem::path& path) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parseMapInfo(bytes.data(), bytes.size(), path.string());
}

}  // namespace cwg2
```

- [ ] **Step 4: Verify green against fixtures AND corpus**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: `100% tests passed` (61 tests: 54 prior + 4 fixture + 3 corpus). This is first contact between the typed layer and 213 real scenarios: if a corpus test fails, read the error (it names file+key), inspect that file, and adjust ONLY with evidence (e.g., if a key is genuinely absent in some files, make that field optional via `optValue` and record the count in your report).

- [ ] **Step 5: Commit**

```bash
git add engine
git commit -m "feat: cwg2_gamedata — scenario manifests, SCF metadata, MPF map info, corpus-verified"
```

---

### Task 6: Map data — MHX grid, TMD modifiers, MLB labels

**Files:**
- Create: `engine/src/gamedata/map.h`
- Create: `engine/src/gamedata/map.cpp`
- Modify: `engine/tests/gamedata_test.cpp`
- Modify: `engine/tests/corpus_gamedata_test.cpp`
- Modify: `engine/CMakeLists.txt`

- [ ] **Step 1: Write the failing tests** (append to `engine/tests/gamedata_test.cpp`; add `#include "gamedata/map.h"`)

```cpp
TEST_CASE("parses MHX hex rows: 21 canonical fields, comma sub-lists split") {
    // One real-shaped row (2FRED1.MHX row 0), fields 4/9/11/19 are sub-lists.
    std::string row =
        "0\t46\t1\t99999,99999,99999,99999,\t1001110\t1\t6\t2\t0,0,\t99999\t0,0,"
        "\t0\t0\t0\t0\t0\t99999\t0\t0,0,\t0\t0\t\r\n";
    std::vector<uint8_t> b(row.begin(), row.end());
    std::vector<MapHex> hexes = parseMapHexes(b.data(), b.size(), "t.mhx");
    REQUIRE(hexes.size() == 1);
    const MapHex& h = hexes[0];
    CHECK(h.hexId == 0);
    CHECK(h.tileId == 46);
    CHECK(h.u2 == 1);
    CHECK(h.list3 == std::vector<int>{99999, 99999, 99999, 99999});
    CHECK(h.u4 == 1001110);
    CHECK(h.raw.size() == 21);
}

TEST_CASE("MHX row with wrong field count throws naming the row") {
    std::string row = "0\t46\t1\r\n";
    std::vector<uint8_t> b(row.begin(), row.end());
    try {
        parseMapHexes(b.data(), b.size(), "short.mhx");
        FAIL("expected throw");
    } catch (const std::exception& e) {
        std::string msg = e.what();
        CHECK(msg.find("short.mhx") != std::string::npos);
        CHECK(msg.find("21") != std::string::npos);
    }
}

TEST_CASE("parses TMD terrain-modifier rows (5 canonical fields)") {
    std::string row = "0\t1\t1\t1\t2\t\r\n";
    std::vector<uint8_t> b(row.begin(), row.end());
    std::vector<TerrainMod> mods = parseTerrainMods(b.data(), b.size(), "t.tmd");
    REQUIRE(mods.size() == 1);
    CHECK(mods[0].raw == std::vector<int>{0, 1, 1, 1, 2});
}

TEST_CASE("parses MLB labels") {
    std::string rows = "1000\tStone House\t\r\n1001\tToll House\t\r\n";
    std::vector<uint8_t> b(rows.begin(), rows.end());
    std::vector<MapLabel> labels = parseMapLabels(b.data(), b.size(), "t.mlb");
    REQUIRE(labels.size() == 2);
    CHECK(labels[0].id == 1000);
    CHECK(labels[0].text == "Stone House");
}
```

- [ ] **Step 2: Header + stub, verify red**

`engine/src/gamedata/map.h`:

```cpp
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace cwg2 {

// One .MHX row = one hex. 21 canonical tab fields (measured uniform across
// all 215 files); fields at indices 3, 8, 10, 18 are comma sub-lists.
// Pinned semantics: field 0 is the hex id (Read_Map.wri numbering:
// column*100 + row); field 1 correlates with terrain tile ids (verified in
// this stage's analysis against TILEINFO/HEX* sheets). Unpinned fields keep
// positional names (u<index>) until Stage 3 — full raw row retained.
struct MapHex {
    int hexId = 0;             // field 0
    int tileId = 0;            // field 1
    int u2 = 0;                // field 2
    std::vector<int> list3;    // field 3 (e.g. 99999,99999,99999,99999,)
    int u4 = 0;                // field 4 (7-digit bitfield-like values)
    int u5 = 0, u6 = 0, u7 = 0;             // fields 5-7
    std::vector<int> list8;                 // field 8
    int u9 = 0;                             // field 9
    std::vector<int> list10;                // field 10
    int u11 = 0, u12 = 0, u13 = 0, u14 = 0, u15 = 0, u16 = 0, u17 = 0;  // 11-17
    std::vector<int> list18;                // field 18
    int u19 = 0, u20 = 0;                   // fields 19-20
    std::vector<std::string> raw;           // all 21 fields, verbatim
};

// One .TMD row (5 canonical fields; semantics pending — raw ints kept).
struct TerrainMod {
    std::vector<int> raw;
};

// One .MLB row: label id + text.
struct MapLabel {
    int id = 0;
    std::string text;
};

std::vector<MapHex> parseMapHexes(const uint8_t* data, size_t size, const std::string& name);
std::vector<MapHex> loadMapHexes(const std::filesystem::path& path);

std::vector<TerrainMod> parseTerrainMods(const uint8_t* data, size_t size,
                                         const std::string& name);
std::vector<TerrainMod> loadTerrainMods(const std::filesystem::path& path);

std::vector<MapLabel> parseMapLabels(const uint8_t* data, size_t size,
                                     const std::string& name);
std::vector<MapLabel> loadMapLabels(const std::filesystem::path& path);

}  // namespace cwg2
```

`engine/src/gamedata/map.cpp` — just `#include "gamedata/map.h"`. CMake: add `src/gamedata/map.cpp` to `cwg2_gamedata`.

Run: `cmake --build build 2>&1 | tail -6` — expect undefined-symbol link errors.

- [ ] **Step 3: Implement**

`engine/src/gamedata/map.cpp`:

```cpp
#include "gamedata/map.h"

#include <charconv>
#include <stdexcept>

#include "assets/file_bytes.h"
#include "assets/table.h"

namespace cwg2 {
namespace {

int toInt(const Table& t, size_t row, size_t col) { return fieldInt(t, row, col); }

std::vector<int> toIntList(const Table& t, size_t row, size_t col) {
    std::vector<int> out;
    for (const std::string& part : splitList(fieldStr(t, row, col))) {
        int value = 0;
        const auto [ptr, ec] = std::from_chars(part.data(), part.data() + part.size(), value);
        if (ec != std::errc() || ptr != part.data() + part.size())
            throw std::runtime_error(t.name + " row " + std::to_string(row) + " col " +
                                     std::to_string(col) + ": bad list entry '" + part + "'");
        out.push_back(value);
    }
    return out;
}

void requireCols(const Table& t, size_t row, size_t want) {
    if (t.rows[row].size() != want)
        throw std::runtime_error(t.name + " row " + std::to_string(row) + ": expected " +
                                 std::to_string(want) + " fields, got " +
                                 std::to_string(t.rows[row].size()));
}

}  // namespace

std::vector<MapHex> parseMapHexes(const uint8_t* data, size_t size, const std::string& name) {
    const Table t = parseTable(data, size, name, '\t');
    std::vector<MapHex> out;
    out.reserve(t.rows.size());
    for (size_t r = 0; r < t.rows.size(); ++r) {
        requireCols(t, r, 21);
        MapHex h;
        h.hexId = toInt(t, r, 0);
        h.tileId = toInt(t, r, 1);
        h.u2 = toInt(t, r, 2);
        h.list3 = toIntList(t, r, 3);
        h.u4 = toInt(t, r, 4);
        h.u5 = toInt(t, r, 5);
        h.u6 = toInt(t, r, 6);
        h.u7 = toInt(t, r, 7);
        h.list8 = toIntList(t, r, 8);
        h.u9 = toInt(t, r, 9);
        h.list10 = toIntList(t, r, 10);
        h.u11 = toInt(t, r, 11);
        h.u12 = toInt(t, r, 12);
        h.u13 = toInt(t, r, 13);
        h.u14 = toInt(t, r, 14);
        h.u15 = toInt(t, r, 15);
        h.u16 = toInt(t, r, 16);
        h.u17 = toInt(t, r, 17);
        h.list18 = toIntList(t, r, 18);
        h.u19 = toInt(t, r, 19);
        h.u20 = toInt(t, r, 20);
        h.raw = t.rows[r];
        out.push_back(std::move(h));
    }
    return out;
}

std::vector<MapHex> loadMapHexes(const std::filesystem::path& path) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parseMapHexes(bytes.data(), bytes.size(), path.string());
}

std::vector<TerrainMod> parseTerrainMods(const uint8_t* data, size_t size,
                                         const std::string& name) {
    const Table t = parseTable(data, size, name, '\t');
    std::vector<TerrainMod> out;
    out.reserve(t.rows.size());
    for (size_t r = 0; r < t.rows.size(); ++r) {
        requireCols(t, r, 5);
        TerrainMod m;
        for (size_t c = 0; c < 5; ++c) m.raw.push_back(toInt(t, r, c));
        out.push_back(std::move(m));
    }
    return out;
}

std::vector<TerrainMod> loadTerrainMods(const std::filesystem::path& path) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parseTerrainMods(bytes.data(), bytes.size(), path.string());
}

std::vector<MapLabel> parseMapLabels(const uint8_t* data, size_t size,
                                     const std::string& name) {
    const Table t = parseTable(data, size, name, '\t');
    std::vector<MapLabel> out;
    out.reserve(t.rows.size());
    for (size_t r = 0; r < t.rows.size(); ++r) {
        requireCols(t, r, 2);
        out.push_back(MapLabel{toInt(t, r, 0), fieldStr(t, r, 1)});
    }
    return out;
}

std::vector<MapLabel> loadMapLabels(const std::filesystem::path& path) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parseMapLabels(bytes.data(), bytes.size(), path.string());
}

}  // namespace cwg2
```

- [ ] **Step 4: Corpus + integrity tests** (append to `engine/tests/corpus_gamedata_test.cpp`; add `#include "gamedata/map.h"`)

```cpp
TEST_CASE("corpus: every MHX parses and matches its MPF dimensions", "[corpus]") {
    const fs::path root = dataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const auto files = collect(root, ".mhx");
    CHECK(files.size() == 215);  // 213 scenarios + 2 saves
    for (const auto& f : files) {
        INFO(f.string());
        const auto hexes = loadMapHexes(f);
        CHECK(!hexes.empty());
        // Scenario MHX pairs with an MPF of the same stem; save MHX pairs via
        // its SAF, so only check when the sibling MPF exists.
        fs::path mpf = f;
        mpf.replace_extension(".MPF");
        if (fs::exists(mpf)) {
            const MapInfo info = loadMapInfo(mpf);
            CHECK(hexes.size() == size_t(info.xsize) * info.ysize);
        }
    }
}

TEST_CASE("corpus: every TMD and MLB parses", "[corpus]") {
    const fs::path root = dataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const auto tmds = collect(root, ".tmd");
    CHECK(tmds.size() == 213);
    for (const auto& f : tmds) {
        INFO(f.string());
        (void)loadTerrainMods(f);
    }
    const auto mlbs = collect(root, ".mlb");
    CHECK(mlbs.size() == 213);
    for (const auto& f : mlbs) {
        INFO(f.string());
        (void)loadMapLabels(f);
    }
}
```

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: `100% tests passed` (67 tests). The MHX↔MPF dimension cross-check firing on all 213 scenario maps is the key semantic validation here. Investigate any failure with the named file before touching assertions.

- [ ] **Step 5: Commit**

```bash
git add engine
git commit -m "feat: map data loaders — MHX hex grid, TMD modifiers, MLB labels, MPF cross-check"
```

---

### Task 7: Units, leaders, org chart

**Files:**
- Create: `engine/src/gamedata/roster.h`
- Create: `engine/src/gamedata/roster.cpp`
- Modify: `engine/tests/gamedata_test.cpp`
- Modify: `engine/tests/corpus_gamedata_test.cpp`
- Modify: `engine/CMakeLists.txt`

- [ ] **Step 1: Write the failing tests** (append to `engine/tests/gamedata_test.cpp`; add `#include "gamedata/roster.h"`)

```cpp
TEST_CASE("parses UDT unit rows: 35 canonical fields") {
    std::string row =
        "1000\t10077\t13th GA Reg\t2nd/Early's/Gordon's Bde\t1001\t106\t10636\t86\t99"
        "\t90\t63\t65\t923\t0\t8\t13\t000000\t0\t1\t0\t623\t623\t10076\t328504\t0\t1"
        "\t0\t0\t0\t0\t0\t0\t0\t0\t99999\t\r\n";
    std::vector<uint8_t> b(row.begin(), row.end());
    std::vector<UnitRecord> units = parseUnits(b.data(), b.size(), "t.udt");
    REQUIRE(units.size() == 1);
    const UnitRecord& u = units[0];
    CHECK(u.id == 1000);
    CHECK(u.leaderId == 10077);
    CHECK(u.name == "13th GA Reg");
    CHECK(u.commandStructure == "2nd/Early's/Gordon's Bde");
    CHECK(u.parentOrgId == 1001);
    CHECK(u.men == 623);
    CHECK(u.origMen == 623);
    CHECK(u.raw.size() == 35);
}

TEST_CASE("UDT skips a leading blank line (present in some corpus files)") {
    std::string rows =
        "\r\n1000\t1\tA\tB\t1\t1\t1\t1\t1\t1\t1\t1\t1\t0\t1\t1\t0\t0\t1\t0\t10\t10\t1"
        "\t1\t0\t1\t0\t0\t0\t0\t0\t0\t0\t0\t9\t\r\n";
    std::vector<uint8_t> b(rows.begin(), rows.end());
    CHECK(parseUnits(b.data(), b.size(), "t.udt").size() == 1);
}

TEST_CASE("parses LDR leader rows: 19 canonical fields") {
    std::string row =
        "1121\tB.D. Bearpaw\tBearpaw's Division\t0\t1001\t1013\t75\t75\t75\t99\t99"
        "\t0\t10006\t0\t0\t0\t0\t0\t2\t\r\n";
    std::vector<uint8_t> b(row.begin(), row.end());
    std::vector<LeaderRecord> leaders = parseLeaders(b.data(), b.size(), "t.ldr");
    REQUIRE(leaders.size() == 1);
    const LeaderRecord& l = leaders[0];
    CHECK(l.id == 1121);
    CHECK(l.name == "B.D. Bearpaw");
    CHECK(l.unitName == "Bearpaw's Division");
    CHECK(l.raw.size() == 19);
}

TEST_CASE("parses ORG rows: 25 canonical fields with one sub-list") {
    std::string row =
        "1000\tPotomac Army\tbull1st Corps\t2001\t151\t1000\t80\t79\t90\t81\t64\t6"
        "\t0\t43\t43\t1000\t99999\t99999\t1000\t99999,99999,99999,99999,\t0\t0\t0\t0"
        "\t0\t\r\n";
    std::vector<uint8_t> b(row.begin(), row.end());
    std::vector<OrgRecord> orgs = parseOrgs(b.data(), b.size(), "t.org");
    REQUIRE(orgs.size() == 1);
    CHECK(orgs[0].id == 1000);
    CHECK(orgs[0].name == "Potomac Army");
    CHECK(orgs[0].raw.size() == 25);
}
```

- [ ] **Step 2: Header + stub, verify red**

`engine/src/gamedata/roster.h`:

```cpp
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace cwg2 {

// One .UDT row = one unit. 35 canonical tab fields. Pinned columns are named
// per evidence (see docs/formats/udt.md); the rest await Stage 3. The full raw
// row is retained so semantics can be added without reparsing.
struct UnitRecord {
    int id = 0;                    // field 0: unique unit id
    int leaderId = 0;              // field 1: joins .LDR field 0
    std::string name;              // field 2
    std::string commandStructure;  // field 3: "corps/division/brigade" path
    int parentOrgId = 0;           // field 4: joins .ORG field 0
    int men = 0;                   // field 20 ("Men" per Read_Arm.wri)
    int origMen = 0;               // field 21 ("Orig Men")
    std::vector<std::string> raw;  // all 35 fields, verbatim
};

// One .LDR row = one leader. 19 canonical fields.
struct LeaderRecord {
    int id = 0;            // field 0
    std::string name;      // field 1
    std::string unitName;  // field 2
    std::vector<std::string> raw;  // all 19 fields
};

// One .ORG row = one command-structure node. 25 canonical fields; field 19 is
// a comma sub-list.
struct OrgRecord {
    int id = 0;        // field 0
    std::string name;  // field 1
    std::vector<std::string> raw;  // all 25 fields
};

std::vector<UnitRecord> parseUnits(const uint8_t* data, size_t size, const std::string& name);
std::vector<UnitRecord> loadUnits(const std::filesystem::path& path);
std::vector<LeaderRecord> parseLeaders(const uint8_t* data, size_t size,
                                       const std::string& name);
std::vector<LeaderRecord> loadLeaders(const std::filesystem::path& path);
std::vector<OrgRecord> parseOrgs(const uint8_t* data, size_t size, const std::string& name);
std::vector<OrgRecord> loadOrgs(const std::filesystem::path& path);

}  // namespace cwg2
```

`engine/src/gamedata/roster.cpp` — just the include. CMake: add `src/gamedata/roster.cpp` to `cwg2_gamedata`.

Run: `cmake --build build 2>&1 | tail -6` — expect link errors.

- [ ] **Step 3: Implement**

`engine/src/gamedata/roster.cpp`:

```cpp
#include "gamedata/roster.h"

#include <stdexcept>

#include "assets/file_bytes.h"
#include "assets/table.h"

namespace cwg2 {
namespace {

void requireCols(const Table& t, size_t row, size_t want) {
    if (t.rows[row].size() != want)
        throw std::runtime_error(t.name + " row " + std::to_string(row) + ": expected " +
                                 std::to_string(want) + " fields, got " +
                                 std::to_string(t.rows[row].size()));
}

}  // namespace

std::vector<UnitRecord> parseUnits(const uint8_t* data, size_t size, const std::string& name) {
    const Table t = parseTable(data, size, name, '\t');
    std::vector<UnitRecord> out;
    out.reserve(t.rows.size());
    for (size_t r = 0; r < t.rows.size(); ++r) {
        requireCols(t, r, 35);
        UnitRecord u;
        u.id = fieldInt(t, r, 0);
        u.leaderId = fieldInt(t, r, 1);
        u.name = fieldStr(t, r, 2);
        u.commandStructure = fieldStr(t, r, 3);
        u.parentOrgId = fieldInt(t, r, 4);
        u.men = fieldInt(t, r, 20);
        u.origMen = fieldInt(t, r, 21);
        u.raw = t.rows[r];
        out.push_back(std::move(u));
    }
    return out;
}

std::vector<UnitRecord> loadUnits(const std::filesystem::path& path) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parseUnits(bytes.data(), bytes.size(), path.string());
}

std::vector<LeaderRecord> parseLeaders(const uint8_t* data, size_t size,
                                       const std::string& name) {
    const Table t = parseTable(data, size, name, '\t');
    std::vector<LeaderRecord> out;
    out.reserve(t.rows.size());
    for (size_t r = 0; r < t.rows.size(); ++r) {
        requireCols(t, r, 19);
        LeaderRecord l;
        l.id = fieldInt(t, r, 0);
        l.name = fieldStr(t, r, 1);
        l.unitName = fieldStr(t, r, 2);
        l.raw = t.rows[r];
        out.push_back(std::move(l));
    }
    return out;
}

std::vector<LeaderRecord> loadLeaders(const std::filesystem::path& path) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parseLeaders(bytes.data(), bytes.size(), path.string());
}

std::vector<OrgRecord> parseOrgs(const uint8_t* data, size_t size, const std::string& name) {
    const Table t = parseTable(data, size, name, '\t');
    std::vector<OrgRecord> out;
    out.reserve(t.rows.size());
    for (size_t r = 0; r < t.rows.size(); ++r) {
        requireCols(t, r, 25);
        OrgRecord o;
        o.id = fieldInt(t, r, 0);
        o.name = fieldStr(t, r, 1);
        o.raw = t.rows[r];
        out.push_back(std::move(o));
    }
    return out;
}

std::vector<OrgRecord> loadOrgs(const std::filesystem::path& path) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parseOrgs(bytes.data(), bytes.size(), path.string());
}

}  // namespace cwg2
```

- [ ] **Step 4: Corpus + referential integrity** (append to `engine/tests/corpus_gamedata_test.cpp`; add `#include "gamedata/roster.h"` and `#include <set>`)

```cpp
TEST_CASE("corpus: UDT/LDR/ORG parse; unit references resolve", "[corpus]") {
    const fs::path root = dataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const auto udts = collect(root, ".udt");
    const auto ldrs = collect(root, ".ldr");
    const auto orgs = collect(root, ".org");
    CHECK(udts.size() == 215);
    CHECK(ldrs.size() == 215);
    CHECK(orgs.size() == 215);
    // Per-scenario referential integrity: unit.parentOrgId exists in the
    // sibling ORG; unit.leaderId exists in the sibling LDR (99999 = none).
    for (const auto& u : udts) {
        INFO(u.string());
        const auto units = loadUnits(u);
        CHECK(!units.empty());
        fs::path ldr = u, org = u;
        ldr.replace_extension(".LDR");
        org.replace_extension(".ORG");
        if (!fs::exists(ldr) || !fs::exists(org)) continue;  // save-dir naming differs
        std::set<int> leaderIds, orgIds;
        for (const auto& l : loadLeaders(ldr)) leaderIds.insert(l.id);
        for (const auto& o : loadOrgs(org)) orgIds.insert(o.id);
        for (const auto& unit : units) {
            INFO("unit " + std::to_string(unit.id) + " '" + unit.name + "'");
            if (unit.leaderId != 99999) CHECK(leaderIds.count(unit.leaderId) == 1);
            if (unit.parentOrgId != 99999) CHECK(orgIds.count(unit.parentOrgId) == 1);
        }
    }
}
```

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: `100% tests passed` (72 tests). **This referential check is a hypothesis test** — if `leaderId`/`parentOrgId` joins fail corpus-wide, the column identification is wrong: investigate (compare against `.LDR`/`.ORG` contents for that scenario), fix the column mapping, and record the finding. If they fail for a handful of units only, report the count and files; loosen ONLY with the evidence documented in your report.

- [ ] **Step 5: Commit**

```bash
git add engine
git commit -m "feat: roster loaders — UDT units, LDR leaders, ORG chart, referential checks"
```

---

### Task 8: Campaigns, saves, SPREAD rule tables, Data.dat

**Files:**
- Create: `engine/src/gamedata/campaign.h`
- Create: `engine/src/gamedata/campaign.cpp`
- Create: `engine/src/gamedata/spread.h`
- Create: `engine/src/gamedata/spread.cpp`
- Modify: `engine/tests/gamedata_test.cpp`
- Modify: `engine/tests/corpus_gamedata_test.cpp`
- Modify: `engine/CMakeLists.txt`

- [ ] **Step 1: Write the failing tests** (append to `engine/tests/gamedata_test.cpp`; add includes `"gamedata/campaign.h"`, `"gamedata/spread.h"`)

```cpp
TEST_CASE("parses CMP campaign metadata") {
    std::string s =
        "campaign=62_East.cmp\r\nr_leader_name=Robert E Lee\r\nu_leader_name=George "
        "McClellan\r\nr_leader_gfx_id=38\r\nu_leader_gfx_id=37\t\r\nfullname=1862 "
        "Eastern Campaign\r\ndatabase=62_EAST.MRT\r\nportrait=5\r\n"
        "description=d1 \r\ndescription=d2\r\ntext=t\r\nEnd_battle_text=e\r\n";
    std::vector<uint8_t> b(s.begin(), s.end());
    CampaignInfo c = parseCampaignInfo(b.data(), b.size(), "t.cmp");
    CHECK(c.fullName == "1862 Eastern Campaign");
    CHECK(c.database == "62_EAST.MRT");
    CHECK(c.rebLeaderName == "Robert E Lee");
    CHECK(c.description == "d1 d2");
}

TEST_CASE("parses BTL branching table with validated header") {
    std::string s =
        "Current Battle\tConfed Major\tCM text\tConfed Minor\tCm text\tDraw\tDraw "
        "text\tUnion Minor\tUm text\tUnion Major\tUM text\r\n"
        "#Battle1\t\t\t\t\t\t\t\t\t\t\r\n"
        "KernH\tMcDl1\t99999\tMcDl2\t99999\tMcDl3\t99999\tMcDl4H\t99999\tMcDl5\t99999\r\n";
    std::vector<uint8_t> b(s.begin(), s.end());
    BattleTable t = parseBattleTable(b.data(), b.size(), "t.btl");
    REQUIRE(t.rows.size() == 1);  // comment rows (#...) skipped
    CHECK(t.rows[0].current == "KernH");
    CHECK(t.rows[0].outcome[0].next == "McDl1");   // Confed Major
    CHECK(t.rows[0].outcome[2].next == "McDl3");   // Draw
    CHECK(t.rows[0].outcome[4].next == "McDl5");   // Union Major
}

TEST_CASE("BTL with wrong header is rejected") {
    std::string s = "Wrong\theader\r\n";
    std::vector<uint8_t> b(s.begin(), s.end());
    try {
        parseBattleTable(b.data(), b.size(), "bad.btl");
        FAIL("expected throw");
    } catch (const std::exception& e) {
        CHECK(std::string(e.what()).find("header") != std::string::npos);
    }
}

TEST_CASE("parses a SPREAD table: header-keyed column access") {
    std::string s =
        "Branch ID\tName\tsuffix 1\r\n1001\tInfantry\tCorps\r\n1002\tCavalry\tCorps\r\n";
    std::vector<uint8_t> b(s.begin(), s.end());
    SpreadTable t = parseSpreadTable(b.data(), b.size(), "BRANCH.TXT");
    CHECK(t.header == std::vector<std::string>{"Branch ID", "Name", "suffix 1"});
    REQUIRE(t.rows.size() == 2);
    CHECK(t.cell(0, "Name") == "Infantry");
    CHECK(t.cellInt(1, "Branch ID") == 1002);
    try {
        t.cell(0, "Nope");
        FAIL("expected throw");
    } catch (const std::exception& e) {
        CHECK(std::string(e.what()).find("Nope") != std::string::npos);
    }
}
```

- [ ] **Step 2: Headers + stubs, verify red**

`engine/src/gamedata/campaign.h`:

```cpp
#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace cwg2 {

// .CMP campaign metadata (keys measured across all 17 campaigns).
struct CampaignInfo {
    std::string fileName;     // campaign
    std::string fullName;     // fullname
    std::string database;     // database (.MRT reference)
    int portrait = 0;
    std::string rebLeaderName;
    int rebLeaderGfxId = 0;
    std::string unionLeaderName;
    int unionLeaderGfxId = 0;
    std::string description;    // joined
    std::string text;           // joined
    std::string endBattleText;  // End_battle_text, joined
};

// .BTL: campaign battle-outcome branching. Header row is fixed (validated);
// each data row maps a battle to the next battle per outcome, with an
// associated value column (observed always 99999 in shipped data; meaning
// recorded as unknown in docs/formats/btl.md).
struct BattleOutcome {
    std::string next;
    std::string value;
};

struct BattleRow {
    std::string current;
    std::array<BattleOutcome, 5> outcome;  // ConfMajor, ConfMinor, Draw, UnionMinor, UnionMajor
};

struct BattleTable {
    std::vector<BattleRow> rows;
};

CampaignInfo parseCampaignInfo(const uint8_t* data, size_t size, const std::string& name);
CampaignInfo loadCampaignInfo(const std::filesystem::path& path);
BattleTable parseBattleTable(const uint8_t* data, size_t size, const std::string& name);
BattleTable loadBattleTable(const std::filesystem::path& path);

}  // namespace cwg2
```

`engine/src/gamedata/spread.h`:

```cpp
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace cwg2 {

// A SPREAD/*.TXT rule table (or any header-rowed tab table): first row is the
// header; cells are addressed by header name, case-insensitively.
struct SpreadTable {
    std::string name;
    std::vector<std::string> header;
    std::vector<std::vector<std::string>> rows;

    size_t columnIndex(const std::string& headerName) const;  // throws if absent
    const std::string& cell(size_t row, const std::string& headerName) const;
    int cellInt(size_t row, const std::string& headerName) const;
};

SpreadTable parseSpreadTable(const uint8_t* data, size_t size, const std::string& name);
SpreadTable loadSpreadTable(const std::filesystem::path& path);

}  // namespace cwg2
```

Stub `.cpp`s with just the includes. CMake: add both `.cpp`s to `cwg2_gamedata`.

Run: `cmake --build build 2>&1 | tail -6` — expect link errors.

- [ ] **Step 3: Implement**

`engine/src/gamedata/campaign.cpp`:

```cpp
#include "gamedata/campaign.h"

#include <charconv>
#include <stdexcept>

#include "assets/file_bytes.h"
#include "assets/ini.h"
#include "assets/table.h"

namespace cwg2 {
namespace {

int toInt(const std::string& s, const std::string& context) {
    int value = 0;
    const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), value);
    if (ec != std::errc() || ptr != s.data() + s.size())
        throw std::runtime_error(context + ": not an integer: '" + s + "'");
    return value;
}

const std::vector<std::string> kBtlHeader = {
    "Current Battle", "Confed Major", "CM text", "Confed Minor", "Cm text", "Draw",
    "Draw text",      "Union Minor",  "Um text", "Union Major",  "UM text"};

}  // namespace

CampaignInfo parseCampaignInfo(const uint8_t* data, size_t size, const std::string& name) {
    const IniDoc doc = parseIni(data, size, name);
    CampaignInfo c;
    c.fileName = doc.value("campaign");
    c.fullName = doc.value("fullname");
    c.database = doc.value("database");
    c.portrait = toInt(doc.value("portrait"), name + " portrait");
    c.rebLeaderName = doc.value("r_leader_name");
    c.rebLeaderGfxId = toInt(doc.value("r_leader_gfx_id"), name + " r_leader_gfx_id");
    c.unionLeaderName = doc.value("u_leader_name");
    c.unionLeaderGfxId = toInt(doc.value("u_leader_gfx_id"), name + " u_leader_gfx_id");
    c.description = doc.joined("description");
    c.text = doc.joined("text");
    c.endBattleText = doc.joined("End_battle_text");
    return c;
}

CampaignInfo loadCampaignInfo(const std::filesystem::path& path) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parseCampaignInfo(bytes.data(), bytes.size(), path.string());
}

BattleTable parseBattleTable(const uint8_t* data, size_t size, const std::string& name) {
    const Table t = parseTable(data, size, name, '\t');
    if (t.rows.empty() || t.rows[0] != kBtlHeader)
        throw std::runtime_error(name + ": unexpected BTL header row");
    BattleTable out;
    for (size_t r = 1; r < t.rows.size(); ++r) {
        if (!t.rows[r].empty() && !t.rows[r][0].empty() && t.rows[r][0][0] == '#')
            continue;  // "#BattleN" comment rows
        if (t.rows[r].size() != 11)
            throw std::runtime_error(name + " row " + std::to_string(r) +
                                     ": expected 11 fields, got " +
                                     std::to_string(t.rows[r].size()));
        BattleRow row;
        row.current = t.rows[r][0];
        for (int o = 0; o < 5; ++o)
            row.outcome[o] = BattleOutcome{t.rows[r][1 + o * 2], t.rows[r][2 + o * 2]};
        out.rows.push_back(std::move(row));
    }
    return out;
}

BattleTable loadBattleTable(const std::filesystem::path& path) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parseBattleTable(bytes.data(), bytes.size(), path.string());
}

}  // namespace cwg2
```

`engine/src/gamedata/spread.cpp`:

```cpp
#include "gamedata/spread.h"

#include <cctype>
#include <charconv>
#include <stdexcept>

#include "assets/file_bytes.h"
#include "assets/table.h"

namespace cwg2 {
namespace {

bool headerEquals(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i])))
            return false;
    return true;
}

}  // namespace

size_t SpreadTable::columnIndex(const std::string& headerName) const {
    for (size_t i = 0; i < header.size(); ++i)
        if (headerEquals(header[i], headerName)) return i;
    throw std::runtime_error(name + ": no column '" + headerName + "'");
}

const std::string& SpreadTable::cell(size_t row, const std::string& headerName) const {
    const size_t col = columnIndex(headerName);
    if (row >= rows.size())
        throw std::runtime_error(name + ": row " + std::to_string(row) + " out of range");
    if (col >= rows[row].size())
        throw std::runtime_error(name + " row " + std::to_string(row) + ": missing column '" +
                                 headerName + "'");
    return rows[row][col];
}

int SpreadTable::cellInt(size_t row, const std::string& headerName) const {
    const std::string& s = cell(row, headerName);
    int value = 0;
    const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), value);
    if (ec != std::errc() || ptr != s.data() + s.size())
        throw std::runtime_error(name + " row " + std::to_string(row) + " col '" + headerName +
                                 "': not an integer: '" + s + "'");
    return value;
}

SpreadTable parseSpreadTable(const uint8_t* data, size_t size, const std::string& name) {
    const Table t = parseTable(data, size, name, '\t');
    if (t.rows.empty()) throw std::runtime_error(name + ": empty table");
    SpreadTable out;
    out.name = name;
    out.header = t.rows[0];
    out.rows.assign(t.rows.begin() + 1, t.rows.end());
    return out;
}

SpreadTable loadSpreadTable(const std::filesystem::path& path) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parseSpreadTable(bytes.data(), bytes.size(), path.string());
}

}  // namespace cwg2
```

- [ ] **Step 4: Corpus tests** (append to `engine/tests/corpus_gamedata_test.cpp`; add includes `"gamedata/campaign.h"`, `"gamedata/spread.h"`, `"assets/lbm.h"`, `"assets/ini.h"`)

```cpp
TEST_CASE("corpus: campaigns — CMP, BTL, MRT-as-PBM, empty TXT", "[corpus]") {
    const fs::path root = dataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const auto cmps = collect(root, ".cmp");
    CHECK(cmps.size() == 17);
    for (const auto& f : cmps) {
        INFO(f.string());
        const CampaignInfo c = loadCampaignInfo(f);
        CHECK(!c.fullName.empty());
        // database references a real file in the campaign dir (case-insensitive
        // filesystem makes exists() sufficient).
        CHECK(fs::exists(f.parent_path() / c.database));
    }
    const auto btls = collect(root, ".btl");
    CHECK(btls.size() == 17);
    // BTL targets are mixed-case ("KernH") while scenario stems are uppercase
    // on disk — compare case-insensitively via lowercase normalization.
    auto lower = [](std::string s) {
        std::transform(s.begin(), s.end(), s.begin(),
                       [](unsigned char c) { return char(std::tolower(c)); });
        return s;
    };
    std::set<std::string> scenarioStems;
    for (const auto& s : collect(root, ".nsc"))
        scenarioStems.insert(lower(s.stem().string()));
    for (const auto& f : btls) {
        INFO(f.string());
        const BattleTable t = loadBattleTable(f);
        CHECK(!t.rows.empty());
        for (const auto& row : t.rows)
            for (const auto& o : row.outcome) {
                if (o.next.empty() || o.next == "99999") continue;
                INFO(row.current + " -> " + o.next);
                // Outcome targets should name scenarios (referential check;
                // "H" suffix variants are distinct scenario files).
                CHECK(scenarioStems.count(lower(o.next)) == 1);
            }
    }
    const auto mrts = collect(root, ".mrt");
    CHECK(mrts.size() == 21);
    for (const auto& f : mrts) {
        INFO(f.string());
        const LbmImage img = loadLbm(f);  // MRT files are IFF PBM images
        CHECK(img.width > 0);
    }
}

TEST_CASE("corpus: all 13 SPREAD tables parse with their measured shapes", "[corpus]") {
    const fs::path root = dataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const fs::path dir = root / "CWG2DATA" / "SPREAD";
    if (!fs::exists(dir)) SKIP("no SPREAD dir at " + dir.string());
    const std::vector<std::pair<std::string, size_t>> expected = {
        {"BRANCH.TXT", 30},  {"CAMPAIGN.TXT", 11}, {"MUSIC.TXT", 3},   {"RANK.TXT", 2},
        {"SOUNDFX.TXT", 3},  {"TERRFX.TXT", 29},   {"TERRMOD.TXT", 6}, {"TILEINFO.TXT", 16},
        {"TRANSFX.TXT", 7},  {"TURNTIME.TXT", 2},  {"UNITTYPE.TXT", 15}, {"VIDEO.TXT", 12},
        {"WEAPON.TXT", 38}};
    for (const auto& [file, cols] : expected) {
        INFO(file);
        const SpreadTable t = loadSpreadTable(dir / file);
        CHECK(t.header.size() == cols);
        CHECK(!t.rows.empty());
    }
}

TEST_CASE("corpus: saves and Data.dat parse", "[corpus]") {
    const fs::path root = dataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    // SAV manifests: NSC keys + savegame/campsum.
    for (const auto& f : collect(root, ".sav")) {
        INFO(f.string());
        const IniDoc doc = loadIni(f);
        for (const char* key : {"savegame", "maphex", "leader", "unitdata", "org",
                                "maplabel", "terrmod", "mapdesc"})
            CHECK(!doc.value(key).empty());
    }
    // SAF: SCF-superset with campaign state — parse as ScenarioInfo plus
    // spot-check a campaign-state key via raw INI.
    for (const auto& f : collect(root, ".saf")) {
        INFO(f.string());
        const ScenarioInfo s = loadScenarioInfo(f);
        CHECK(!s.fullName.empty());
        const IniDoc doc = loadIni(f);
        CHECK(!doc.value("currentturn").empty());
    }
    // Data.dat: 2 [Campaign] + 20 [Battle] sections (measured).
    const fs::path dataDat = fs::path(CWG2_REPO_ROOT) / "gamefiles" / "WIN95" / "Data.dat";
    if (fs::exists(dataDat)) {
        const IniDoc doc = loadIni(dataDat);
        CHECK(doc.sections("Campaign").size() == 2);
        CHECK(doc.sections("Battle").size() == 20);
    }
    // Empty placeholders parse as empty.
    for (const auto& f : collect(root, ".cps")) CHECK(fs::file_size(f) == 0);
}
```

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: `100% tests passed` (79 tests). The BTL→scenario referential check is a hypothesis (already case-normalized): if outcome names still don't match scenario stems, investigate naming conventions (compare a BTL target with `ls iso/CWG2DATA/SCENARIO | grep -i <name>`), adjust ONLY with evidence, and record the finding.

- [ ] **Step 5: Commit**

```bash
git add engine
git commit -m "feat: campaign/save/SPREAD/Data.dat loaders with referential checks"
```

---

### Task 9: Column-semantics analysis + docs/formats/

This is the reverse-engineering deliverable: evidence-cited documentation for every format. No production code changes — analysis runs as scratch scripts; findings land in docs.

**Files:**
- Create: `docs/formats/INDEX.md`
- Create: `docs/formats/nsc.md`, `docs/formats/scf.md`, `docs/formats/mpf.md`, `docs/formats/mhx.md`, `docs/formats/tmd.md`, `docs/formats/mlb.md`, `docs/formats/udt.md`, `docs/formats/ldr.md`, `docs/formats/org.md`, `docs/formats/ftd.md`, `docs/formats/ovw.md`, `docs/formats/cmp.md`, `docs/formats/btl.md`, `docs/formats/mrt.md`, `docs/formats/sav.md`, `docs/formats/spread.md`, `docs/formats/data-dat.md`

- [ ] **Step 1: Extract the evidence base**

Extract the editing docs to scratch text for citation:

```bash
mkdir -p /private/tmp/claude-501/-Users-aaymeloglu-git-cwg2/064aa24f-0ff8-4334-9b56-066d971c28cb/scratchpad/wri
for f in Read_Scn Read_Map Read_Arm; do
  strings - gamefiles/WIN95/$f.wri > /private/tmp/claude-501/-Users-aaymeloglu-git-cwg2/064aa24f-0ff8-4334-9b56-066d971c28cb/scratchpad/wri/$f.txt
done
```

Read all three. They define: hex numbering (top-left hex is 0; columns step by 100 — i.e. hexId = column×100 + row), map size limits, supply sources, victory points, unit hierarchy and stats vocabulary (org/health/quality/exp, orig-men/men, turn-available), leader stats (influence/organization/loyalty/body ~99), branches, weapons/supply levels, leader pools (up to 3), id-permanence rules.

- [ ] **Step 2: Run per-column statistics for the unpinned tabular columns**

For each of UDT (35 cols), LDR (19), ORG (25), MHX (21), TMD (5): compute per-column min/max/distinct-count over the whole corpus. Example for UDT column 7:

```bash
cat iso/CWG2DATA/SCENARIO/*.UDT | awk -F'\t' 'NF>=35 {print $8}' | sort -n | uniq -c | head -20
```

(awk is 1-indexed: `$8` is column index 7.) Iterate efficiently — a small script over all columns at once is fine, e.g.:

```bash
for col in $(seq 1 35); do
  echo "col $((col-1)): $(cat iso/CWG2DATA/SCENARIO/*.UDT | awk -F'\t' -v c=$col 'NF>=35 {print $c}' | sort -u | wc -l) distinct, range $(cat iso/CWG2DATA/SCENARIO/*.UDT | awk -F'\t' -v c=$col 'NF>=35 {print $c}' | sort -n | sed -n '1p;$p' | tr '\n' ' ')"
done
```

Use the vocabulary from Step 1 to assign names where the data supports it. Concrete hypotheses to test (verify each against the stats; keep what survives, discard what doesn't, record either way):
- UDT cols 7–11 cluster in 50–99: candidates for org/health/quality/exp (+ one more) per Read_Arm.wri.
- UDT col 12 (~500–1000) vs WEAPON.TXT supply values: candidate "supply".
- UDT col 5 joins WEAPON.TXT ids: candidate weaponId (test the join corpus-wide).
- UDT cols 14/15 small-integer sets: candidates branch/unitType — test joins against BRANCH.TXT and UNITTYPE.TXT ids.
- UDT col 22: second/pool leader id (joins LDR ids or 99999).
- LDR cols 6–10: influence/organization/loyalty/body per Read_Arm.wri ("body of 99 for healthy leaders"; two 99-heavy columns exist — record which).
- LDR col 4: branch id (joins BRANCH.TXT); col 5: portrait/gfx id; col 12: unit id it commands (joins UDT/ORG).
- MHX field 0 = hexId: verify hexId == column×100 + row for the declared map dims corpus-wide (this pins the grid orientation).
- MHX field 1 = tileId: verify the value set ⊆ TILEINFO.TXT's id column.
- MHX comma-list fields: test whether entries join MLB label ids, TMD row indices, or unit ids — record what actually joins.

- [ ] **Step 3: Write the docs**

Each `docs/formats/<fmt>.md` follows this template (complete example for a simple format; do the same rigor for all):

```markdown
# .MLB — Map Labels

**Corpus:** 213 files in `SCENARIO/`. Tab-separated, CRLF, trailing tab per row.
**Loader:** `cwg2::loadMapLabels` (`engine/src/gamedata/map.cpp`).

| Col | Name | Type | Meaning | Evidence |
|---|---|---|---|---|
| 0 | id | int | Label id; referenced from MHX field <N> | join measured: <finding> |
| 1 | text | string | Label text shown on the map | content is human-readable place names |

**Open questions:** none / <list>.
```

For columns that resist identification, the Name is `u<N>`, Meaning is "unknown",
and Evidence records the observed range/distinct count — that IS the deliverable
for those columns. `INDEX.md` lists every format with a one-line status
(parsed ✓ / semantics: full, partial(N of M cols), structural).

Update the loaders' pinned-field set ONLY if Step 2 produced high-confidence
identifications (e.g., the weaponId join holds corpus-wide): add the typed
field + a targeted corpus CHECK proving the join, in the same commit as the doc
that cites it. Do not rename speculative columns in code.

- [ ] **Step 4: Verify + commit**

Run: `cmake --build build && ctest --test-dir build --output-on-failure` (all green — including any new join CHECKs added with evidence).

```bash
git add docs/formats engine
git commit -m "docs: format documentation for all Stage 2 formats with evidence-cited column semantics"
```

---

### Task 10: cwg2tool extensions + README + wrap

**Files:**
- Modify: `tools/cwg2tool.cpp`
- Modify: `README.md`

- [ ] **Step 1: Extend the tool**

In `tools/cwg2tool.cpp`:

1. Add includes:

```cpp
#include "assets/pcx.h"
#include "gamedata/campaign.h"
#include "gamedata/map.h"
#include "gamedata/roster.h"
#include "gamedata/scenario.h"
```

2. In `runView`, generalize image loading by extension so `.OVW`/`.PCX` display too. Replace the direct `loadLbm` calls with a helper (place next to `expandRgba`):

```cpp
IndexedImage loadAnyImage(const fs::path& p) {
    const std::string ext = lowerExt(p);
    if (ext == ".ovw" || ext == ".pcx") return loadPcx(p);
    return loadLbm(p);  // .lbm, .mrt (IFF PBM)
}
```

and change the sibling-gathering filter to accept any of `.lbm`, `.mrt`, `.ovw`, `.pcx`:

```cpp
        const std::string e = lowerExt(entry.path());
        if (e == ".lbm" || e == ".mrt" || e == ".ovw" || e == ".pcx")
            files.push_back(entry.path());
```

(rename the loop variable from `e` if it shadows; keep `img = loadAnyImage(files[index]);` at both load sites.)

3. In `runInfo`, add branches before the final `else`:

```cpp
    } else if (ext == ".ovw" || ext == ".pcx") {
        const IndexedImage img = loadPcx(file);
        std::printf("%s: PCX %dx%d, 8-bit indexed\n", file.filename().string().c_str(),
                    img.width, img.height);
    } else if (ext == ".mrt") {
        const IndexedImage img = loadLbm(file);
        std::printf("%s: IFF PBM %dx%d (campaign art)\n", file.filename().string().c_str(),
                    img.width, img.height);
    } else if (ext == ".nsc") {
        const ScenarioManifest m = loadScenarioManifest(file);
        const fs::path dir = file.parent_path();
        const ScenarioInfo s = loadScenarioInfo(dir / m.scenario);
        const MapInfo mi = loadMapInfo(dir / m.mapdesc);
        const auto units = loadUnits(dir / m.unitdata);
        const auto leaders = loadLeaders(dir / m.leader);
        std::printf("%s: \"%s\" — map %dx%d, %zu units, %zu leaders, first player %s\n",
                    file.filename().string().c_str(), s.fullName.c_str(), mi.xsize, mi.ysize,
                    units.size(), leaders.size(), s.firstPlayer == 0 ? "confederate" : "union");
    } else if (ext == ".cmp") {
        const CampaignInfo c = loadCampaignInfo(file);
        std::printf("%s: \"%s\" — %s vs %s, database %s\n", file.filename().string().c_str(),
                    c.fullName.c_str(), c.rebLeaderName.c_str(), c.unionLeaderName.c_str(),
                    c.database.c_str());
```

Note on `firstPlayer` labeling: verify against evidence before trusting the 0=confederate guess — check a known-history scenario (e.g. a Fredericksburg SCF where the Union attacked: `first_player` should be the historical attacker per Read_Scn.wri). If it contradicts, swap the labels and note it in `docs/formats/scf.md`.

4. Update the usage text's `info` line to: `"  info  <file>      print parsed format facts (.LBM/.WAV/.SMK/.OVW/.MRT/.NSC/.CMP)\n"`.

- [ ] **Step 2: Verify the tool live**

```bash
cmake --build build
./build/cwg2tool info iso/CWG2DATA/SCENARIO/2FRED1.NSC
./build/cwg2tool info iso/CWG2DATA/SCENARIO/2FRED1.OVW
./build/cwg2tool info iso/CWG2DATA/CAMPAIGN/62_EAST.CMP
./build/cwg2tool info iso/CWG2DATA/CAMPAIGN/62_EAST.MRT
```

Expected: one factual line each, exit 0 — e.g. the NSC line reports the scenario name, 30x40 map, and plausible unit/leader counts (hundreds). Then view an OVW by screenshot:

```bash
./build/cwg2tool view iso/CWG2DATA/SCENARIO/2FRED1.OVW &
APP_PID=$!; sleep 3
screencapture -x /private/tmp/claude-501/-Users-aaymeloglu-git-cwg2/064aa24f-0ff8-4334-9b56-066d971c28cb/scratchpad/task10-ovw.png
kill $APP_PID
```

Read the screenshot: a small map-like image (90×120-ish, scaled up) — terrain colors, not garbage.

- [ ] **Step 3: README + final suite**

In `README.md`, extend the Asset toolkit section's `info` example line and add to Documents:

```markdown
- Stage 2 spec: `docs/superpowers/specs/2026-07-05-stage2-file-formats-design.md`
- Stage 2 plan: `docs/superpowers/plans/2026-07-05-stage2-file-formats.md`
- Format docs: `docs/formats/INDEX.md`
```

Run the full suite one final time: `cmake --build build && ctest --test-dir build --output-on-failure` — all green.

- [ ] **Step 4: Commit**

```bash
git add tools README.md
git commit -m "feat: cwg2tool understands scenarios, campaigns, and PCX overview maps"
```
