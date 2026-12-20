#pragma once

// The terrain bits of a hex's word (.MHX field 2, MapHex::u2) and of each TILEINFO/TRANSFX row's mask
// ("TerrFx ID"), as the overlay code tests them (re/notes/engineering.md "Overlay retile").

#include <cstdint>

namespace cwg2::terrain {

inline constexpr uint32_t kCity = 0x2, kSwamp = 0x8, kFort = 0x10, kStream = 0x20, kRiver = 0x40, kCoast = 0x80,
                          kRoad = 0x100, kMajorRoad = 0x200, kRail = 0x400, kUnbuiltRail = 0x800, kWall = 0x1000,
                          kPontoon = 0x2000, kSunkenRoad = 0x4000, kTrees = 0x8000, kRuin = 0x20000,
                          kSwampTrees = 0x40000,
                          kAbatis = 0x80000;  // TILEINFO "Abatis" (ids 1096..1102)

}  // namespace cwg2::terrain
