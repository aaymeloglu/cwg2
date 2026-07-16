#include <catch2/catch_test_macros.hpp>
#include "assets/parse_util.h"
using namespace cwg2;

TEST_CASE("parseIntLenient has atoi semantics") {
    CHECK(parseIntLenient("+5") == 5);
    CHECK(parseIntLenient("-3") == -3);
    CHECK(parseIntLenient("12abc") == 12);
    CHECK(parseIntLenient("abc") == 0);
    CHECK(parseIntLenient("") == 0);
    CHECK(parseIntLenient("99999999999") == 0);  // out of int range, degrades like the rest
}

TEST_CASE("parseInt throws on non-numeric or trailing junk") {
    CHECK(parseInt("42", "ctx") == 42);
    CHECK_THROWS_AS(parseInt("12abc", "ctx"), std::runtime_error);
    CHECK_THROWS_AS(parseInt("", "ctx"), std::runtime_error);
}

TEST_CASE("rawIntAt degrades out-of-range/junk columns to the fallback, in-range columns parse leniently") {
    const std::vector<std::string> raw = {"10", "20abc", "abc"};
    CHECK(rawIntAt(raw, 0, -1) == 10);
    CHECK(rawIntAt(raw, 1, -1) == 20);   // parseIntLenient's atoi-style trailing-junk tolerance
    CHECK(rawIntAt(raw, 2, -1) == 0);    // no leading digits -> parseIntLenient's own 0, not fallback
    CHECK(rawIntAt(raw, 3, -1) == -1);   // out of range -> fallback
    CHECK(rawIntAt({}, 0, 7) == 7);      // empty row -> fallback
}
