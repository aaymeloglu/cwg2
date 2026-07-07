#include <catch2/catch_test_macros.hpp>

#include "ui/dialog_units.h"

using namespace cwg2;

TEST_CASE("dialog units convert via MulDiv semantics") {
    // Win32: px = MulDiv(du, base, 4) horizontally, MulDiv(du, base, 8) vertically.
    DialogUnits du{8, 16};
    REQUIRE(du.toPixelsX(4) == 8);
    REQUIRE(du.toPixelsY(8) == 16);
    REQUIRE(du.toPixelsX(7) == 14);
    REQUIRE(du.toPixelsY(14) == 28);
    Rect r = du.toPixels(10, 20, 40, 14);
    REQUIRE(r.x == 20);
    REQUIRE(r.y == 40);
    REQUIRE(r.w == 80);
    REQUIRE(r.h == 28);
}

TEST_CASE("MulDiv rounds to nearest like Win32") {
    DialogUnits du{6, 13};             // MS Sans Serif 8 reference bases
    REQUIRE(du.toPixelsX(3) == 5);     // (3*6+2)/4 = 5
    REQUIRE(du.toPixelsY(3) == 5);     // (3*13+4)/8 = 5.375 -> 5
}

TEST_CASE("dialog-unit conversion defaults to the MS Sans Serif 8 bases") {
    DialogUnits du;                    // baseX=6, baseY=13 by default
    REQUIRE(du.toPixelsX(4) == 6);     // 4*6/4
    REQUIRE(du.toPixelsY(8) == 13);    // 8*13/8
}

TEST_CASE("zero dialog units convert to zero pixels") {
    DialogUnits du{6, 13};
    REQUIRE(du.toPixelsX(0) == 0);
    REQUIRE(du.toPixelsY(0) == 0);
}
