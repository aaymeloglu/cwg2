#include "gamedata/videotable.h"

#include "assets/file_bytes.h"
#include "assets/parse_util.h"
#include "assets/table.h"

namespace cwg2 {

int StdVariantRng::next(int count) {
    if (count <= 0) return 0;
    return std::uniform_int_distribution<int>(0, count - 1)(eng_);
}

std::optional<std::string> VideoTable::selectClip(VideoSide side, int unitTypeBucket, VideoAction action,
                                                   VideoTerrain terrain, VariantRng& variantRng) const {
    for (const VideoClipRow& row : rows) {
        if (row.side != side) continue;
        if (row.unitType != unitTypeBucket && row.unitType != kVideoUnitTypeWildcard) continue;
        if (row.action != action) continue;
        if (row.terrain != terrain) continue;  // no wildcard on TERRAIN (av.md)
        if (row.clips.empty()) continue;       // "#Clips > 0" gate (av.md step 3)
        const int pick = variantRng.next(static_cast<int>(row.clips.size()));
        return row.clips[static_cast<size_t>(pick)];  // first match wins (av.md's own linear scan)
    }
    return std::nullopt;
}

std::optional<VideoUnitType> videoUnitTypeBucket(int unitClass) {
    switch (unitClass) {
        case 1:
        case 2:
            return VideoUnitType::kInfEng;
        case 3:
            return VideoUnitType::kSpecialist;
        case 4:
            return VideoUnitType::kHq;
        case 5:
        case 6:
            return VideoUnitType::kCavScout;
        case 7:
        case 9:
            return VideoUnitType::kArtyHvyArty;
        case 8:
            return VideoUnitType::kHorseArty;
        case 10:
            return VideoUnitType::kMortar;
        case 11:
        case 12:
            return VideoUnitType::kBoats;
        default:
            return std::nullopt;  // av.md's sentinel "99999" -- never matches any row
    }
}

VideoTerrain videoTerrainBucket(int hexTerrainFlags) {
    if (hexTerrainFlags & 0x8000) return VideoTerrain::kWoods;
    if (hexTerrainFlags & (0x10 | 0x20000)) return VideoTerrain::kFort;
    return VideoTerrain::kGrass;
}

VideoTable parseVideoTable(const uint8_t* data, size_t size, const std::string& name) {
    const Table t = parseTable(data, size, name, '\t');

    VideoTable out;
    for (const std::vector<std::string>& row : t.rows) {
        // The populating filter (av.md/spread.md's own citation, hoisted to
        // parse_util.h's legendGatedRowKey -- the same predicate shape
        // soundfx.cpp uses): a physical line is data iff its own first
        // token's atoi() value lands in (0,10000) -- this is what lets the
        // parser skip VIDEO.TXT's 22-row legend (non-numeric rows, or the
        // double-trailing-tab first row) and blank lines while picking up
        // the real data underneath.
        const std::optional<int> numClips = legendGatedRowKey(row);
        if (!numClips) continue;

        // 5 fixed metadata columns + numClips filename columns (spread.md:
        // "#Clips exactly equals the row's own populated filename-slot
        // count in every case, 0 mismatches" -- a short row is skipped
        // rather than read out of bounds, matching soundfx.cpp's own "never
        // invent a missing field" floor for a hand-edited/modded file).
        if (row.size() < static_cast<size_t>(5 + *numClips)) continue;

        VideoClipRow out_row;
        out_row.side = static_cast<VideoSide>(parseIntLenient(row[1]));
        out_row.unitType = parseIntLenient(row[2]);
        out_row.action = static_cast<VideoAction>(parseIntLenient(row[3]));
        out_row.terrain = static_cast<VideoTerrain>(parseIntLenient(row[4]));
        out_row.clips.reserve(static_cast<size_t>(*numClips));
        for (int i = 0; i < *numClips; ++i) {
            out_row.clips.push_back(row[static_cast<size_t>(5 + i)]);
        }
        out.rows.push_back(std::move(out_row));
    }
    return out;
}

VideoTable loadVideoTable(const std::filesystem::path& path) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parseVideoTable(bytes.data(), bytes.size(), path.string());
}

}  // namespace cwg2
