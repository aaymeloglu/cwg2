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

TEST_CASE("a row containing only a delimiter is dropped as blank") {
    auto b = bytes("\t\r\n1\t2\r\n");
    Table t = parseTable(b.data(), b.size(), "t.txt", '\t');
    REQUIRE(t.rows.size() == 1);
    CHECK(t.rows[0][0] == "1");
}

TEST_CASE("fieldIntList converts comma sub-lists with context") {
    Table t;
    t.name = "t.mhx";
    t.rows = {{"99999,42,"}};
    CHECK(fieldIntList(t, 0, 0) == std::vector<int>{99999, 42});
    t.rows = {{"1,x,"}};
    try {
        fieldIntList(t, 0, 0);
        FAIL("expected throw");
    } catch (const std::exception& e) {
        CHECK(std::string(e.what()).find("bad list entry") != std::string::npos);
    }
}

TEST_CASE("requireCols rejects wrong field counts loudly") {
    Table t;
    t.name = "t.udt";
    t.rows = {{"1", "2"}};
    requireCols(t, 0, 2);  // no throw
    try {
        requireCols(t, 0, 35);
        FAIL("expected throw");
    } catch (const std::exception& e) {
        std::string msg = e.what();
        CHECK(msg.find("expected 35") != std::string::npos);
        CHECK(msg.find("got 2") != std::string::npos);
    }
}
