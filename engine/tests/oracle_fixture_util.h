#pragma once

// The oracle fixtures (engine/tests/fixtures/oracle*.pgm): a rect of an owner's capture of the original,
// each capture colour mapped one to one to a palette index, as binary PGM ("P5", "w h", "255", '#'
// comments). Each fixture's generator script and header say how its mapping was made.

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "platform/framebuffer.h"

namespace cwg2::test {

// Returns the w x h indices row-major, empty if the file is missing or short.
inline std::vector<uint8_t> loadOracleFixture(const char* name, int w, int h) {
    std::ifstream f(std::filesystem::path(CWG2_REPO_ROOT) / "engine" / "tests" / "fixtures" / name,
                    std::ios::binary);
    std::string line;
    int fields = 0;  // "P5", "w h", "255", skipping '#' comments
    while (fields < 3 && std::getline(f, line))
        if (!line.empty() && line[0] != '#') ++fields;
    std::vector<uint8_t> px(size_t(w) * size_t(h));
    f.read(reinterpret_cast<char*>(px.data()), std::streamsize(px.size()));
    return f ? px : std::vector<uint8_t>{};
}

// Pixels of fb's rect at (x0, y0) that differ from the w x h fixture.
inline int differingFromFixture(const IndexedFramebuffer& fb, int x0, int y0, int w, int h,
                                const std::vector<uint8_t>& fixture) {
    int differing = 0;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (fb.pixel(x0 + x, y0 + y) != fixture[size_t(y) * size_t(w) + size_t(x)]) ++differing;
    return differing;
}

}  // namespace cwg2::test
