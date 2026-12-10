#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <string>
#include <vector>

#include "assets/ini.h"

using namespace cwg2;
using Catch::Matchers::ContainsSubstring;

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

TEST_CASE("concatenated() appends the raw values verbatim (00471f80 strcat, #278)", "[stage52]") {
    auto b = bytes("description=35,000 poo\r\ndescription=rly-trained  \r\nother=x\r\ndescription= men\n");
    IniDoc doc = parseIni(b.data(), b.size(), "t.scf");
    CHECK(doc.concatenated("description") == "35,000 poorly-trained   men");
    CHECK(doc.values("description")[1] == "rly-trained");  // value stays trimmed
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
    REQUIRE_THROWS_WITH(doc.value("nope"),
                        ContainsSubstring("t.mpf") && ContainsSubstring("nope"));
}

TEST_CASE("lines without '=' outside sections are rejected loudly") {
    auto b = bytes("key=1\r\nnot a kv line\r\n");
    REQUIRE_THROWS_WITH(parseIni(b.data(), b.size(), "bad.mpf"),
                        ContainsSubstring("bad.mpf") && ContainsSubstring("line 2"));
}
