#include "gamedata/turn_schedule.h"

#include <chrono>

#include "assets/table.h"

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

}  // namespace cwg2
