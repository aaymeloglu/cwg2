#include "gamedata/soundfx.h"

#include "assets/file_bytes.h"
#include "assets/parse_util.h"
#include "assets/table.h"

namespace cwg2 {

std::optional<std::string> SoundFxTable::selectVoice(int unitTypeId, int formation,
                                                      SoundFxAction action) const {
    const int actionCode = static_cast<int>(action);
    for (const SoundFxRow& row : rows) {
        if (row.unitTypeId != unitTypeId && row.unitTypeId != kSoundFxWildcardUnitType) continue;
        if (row.formation != formation && row.formation != kSoundFxWildcardFormation) continue;
        if (row.action != actionCode) continue;
        return row.filename;  // first match wins (audio_PlayUnitSfx's own linear scan, av.md)
    }
    return std::nullopt;
}

const std::string* SoundFxTable::rowFilename(size_t index) const {
    if (index >= rows.size()) return nullptr;
    return &rows[index].filename;
}

SoundFxTable parseSoundFx(const uint8_t* data, size_t size, const std::string& name) {
    const Table t = parseTable(data, size, name, '\t');

    SoundFxTable out;
    for (const std::vector<std::string>& row : t.rows) {
        // The populating filter (this class's own citation, hoisted to
        // parse_util.h's legendGatedRowKey -- the same predicate shape
        // videotable.cpp uses): a physical line is data iff its own first
        // token's atoi() value lands in (0,10000) -- this is what lets the
        // parser skip the file's 17-row legend ("Infantry = 1001",
        // non-numeric) and ";"-comment rows (also non-numeric) while picking
        // up the real data underneath.
        const std::optional<int> unitTypeId = legendGatedRowKey(row);
        if (!unitTypeId) continue;

        // Every corpus-verified data row carries 5 tab-separated tokens
        // (UnitTypeID/Formation/Action/Filename + a trailing description,
        // av.md: "Any 5th+ token... is tokenized but never stored") -- this
        // defensive floor never actually trips against the shipped file,
        // but a hand-edited/modded SOUNDFX.TXT is not corpus-guaranteed, so
        // a short row is skipped rather than read out of bounds (this
        // project's standing "never invent a missing field" contract).
        if (row.size() < 4) continue;

        SoundFxRow out_row;
        out_row.unitTypeId = *unitTypeId;
        out_row.formation = parseIntLenient(row[1]);
        out_row.action = parseIntLenient(row[2]);
        out_row.filename = row[3];
        out.rows.push_back(std::move(out_row));
    }
    return out;
}

SoundFxTable loadSoundFx(const std::filesystem::path& path) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parseSoundFx(bytes.data(), bytes.size(), path.string());
}

}  // namespace cwg2
