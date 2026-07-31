#include "gamedata/turn_schedule.h"

#include <chrono>

#include "assets/table.h"
#include "gamedata/soundfx.h"

namespace cwg2 {

namespace {

Table loadTurnTimeTable(const GameDataPaths& paths) {
    // TURNTIME.TXT is headerless like TERRMOD.TXT (spread.h) -- every row is
    // data -- so this reads it with the raw table loader, not SpreadTable's
    // name-based column access.
    return loadTable(paths.spreadDir() / "TURNTIME.TXT", '\t');
}

}  // namespace

bool turnScheduleIsNight(const GameDataPaths& paths, int scheduleIndex) {
    const Table t = loadTurnTimeTable(paths);
    if (scheduleIndex < 0 || static_cast<size_t>(scheduleIndex) >= t.rows.size()) return false;
    return fieldInt(t, static_cast<size_t>(scheduleIndex), 1) == 1;
}

int battleTurnCount(const GameDataPaths& paths, const ScenarioInfo& info) {
    const Table t = loadTurnTimeTable(paths);
    const int numTurns = static_cast<int>(t.rows.size());

    using namespace std::chrono;
    const sys_days first = year{info.firstTurn.year} /
                           month{static_cast<unsigned>(info.firstTurn.month)} /
                           day{static_cast<unsigned>(info.firstTurn.day)};
    const sys_days last = year{info.lastTurn.year} /
                          month{static_cast<unsigned>(info.lastTurn.month)} /
                          day{static_cast<unsigned>(info.lastTurn.day)};
    const int daySpan = static_cast<int>((last - first).count());

    return (info.lastTurn.hour - info.firstTurn.hour) + daySpan * numTurns + 1;
}

int turnScheduleIndex(const GameDataPaths& paths, const ScenarioInfo& info, int turn) {
    const Table t = loadTurnTimeTable(paths);
    const int numTurns = static_cast<int>(t.rows.size());
    if (numTurns <= 0) return info.firstTurn.hour;  // degrade rather than divide by zero
    // turn 1 == the starting ftime row itself, no advance yet (steps == 0);
    // orders.md §5a's rotation fires once per turn-counter bump, so `turn`'s
    // own 1-based count IS the number of times it has rotated since turn 1.
    const int steps = turn - 1;
    return ((info.firstTurn.hour + steps) % numTurns + numTurns) % numTurns;
}

std::optional<std::size_t> turnScheduleCueRow(const GameDataPaths& paths, int scheduleIndex) {
    const Table t = loadTurnTimeTable(paths);
    if (scheduleIndex < 0 || static_cast<size_t>(scheduleIndex) >= t.rows.size()) return std::nullopt;
    switch (fieldInt(t, static_cast<size_t>(scheduleIndex), 1)) {
        case 1: return kSoundFxNightRow;
        case 2: return kSoundFxDawnRow;
        case 3: return kSoundFxDuskRow;
        default: return std::nullopt;  // column 0 (or any other value): no cue
    }
}

int turnScheduleDamageBoost(const GameDataPaths& paths, int scheduleIndex) {
    const Table t = loadTurnTimeTable(paths);
    if (scheduleIndex < 0 || static_cast<size_t>(scheduleIndex) >= t.rows.size()) return 0;
    switch (fieldInt(t, static_cast<size_t>(scheduleIndex), 1)) {
        case 1: return 4;   // night
        case 2:
        case 3: return 2;   // dawn / dusk
        default: return 0;  // day (column value 0)
    }
}

}  // namespace cwg2
