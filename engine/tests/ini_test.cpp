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
