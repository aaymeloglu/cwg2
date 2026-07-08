#include <catch2/catch_test_macros.hpp>

#include "assets/smk_video.h"

using namespace cwg2;

TEST_CASE("smkDisplayHeight doubles the scaled Y-modes, passes None through") {
    // INTRO2.SMK is stored 148 tall with DOUBLE → presents 296; INTRO1 is None.
    CHECK(smkDisplayHeight(148, YScaleMode::Double) == 296);
    CHECK(smkDisplayHeight(148, YScaleMode::Interlace) == 296);
    CHECK(smkDisplayHeight(300, YScaleMode::None) == 300);
    CHECK(smkDisplayHeight(240, YScaleMode::Double) == 480);
}
