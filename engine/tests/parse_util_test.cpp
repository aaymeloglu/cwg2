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
