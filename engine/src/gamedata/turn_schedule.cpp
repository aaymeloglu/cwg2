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

std::optional<int> turnSchedulePeriod(const GameDataPaths& paths, int scheduleIndex) {
    const Table t = loadTurnTimeTable(paths);
    if (scheduleIndex < 0 || static_cast<size_t>(scheduleIndex) >= t.rows.size()) return std::nullopt;
    return fieldInt(t, static_cast<size_t>(scheduleIndex), 1);
}

bool turnScheduleIsNight(const GameDataPaths& paths, int scheduleIndex) {
    return turnSchedulePeriod(paths, scheduleIndex) == 1;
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

TurnDate turnDateAtTurn(const GameDataPaths& paths, const ScenarioInfo& info, int turn) {
    // 004704a0 (bytes 4704a0..470507) copies the first date [0x4ec1ac] and steps it turn - 1 times with
    // 00470510 (bytes 470510..470570): slot + 1; at g_NumTurns ([0x7d0cec], TURNTIME's rows) slot 0 and
    // day + 1; when day reaches monthDays[month] ([0x4ed108]) day := 1, not 0 (47053f), and month + 1;
    // past 11 month 0 and year + 1.
    static constexpr int kMonthDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const int numTurns = static_cast<int>(loadTurnTimeTable(paths).rows.size());
    TurnDate d{.month = info.firstTurn.month - 1,
               .day = info.firstTurn.day - 1,
               .yearIndex = info.firstTurn.year - 1861,  // gamedata/scenario.cpp toYear's base
               .slot = info.firstTurn.hour};
    for (int n = turn - 1; n > 0; --n) {
        if (++d.slot < numTurns) continue;
        d.slot = 0;
        // A month off the table reads past monthDays in the original; no .SCF holds one (port bound).
        if (++d.day < (d.month >= 0 && d.month < 12 ? kMonthDays[d.month] : 31)) continue;
        d.day = 1;
        if (++d.month > 11) {
            d.month = 0;
            ++d.yearIndex;
        }
    }
    return d;
}

int yearIndexAtTurn(const GameDataPaths& paths, const ScenarioInfo& info, int turn) {
    return turnDateAtTurn(paths, info, turn).yearIndex;
}

std::string endingTimeLine(const GameDataPaths& paths, const ScenarioInfo& info, int totalTurns) {
    static constexpr const char* kMonthNames[12] = {"January", "February", "March",     "April",
                                                    "May",     "June",     "July",      "August",
                                                    "September", "October", "November", "December"};
    const TurnDate d = turnDateAtTurn(paths, info, totalTurns);
    const Table t = loadTurnTimeTable(paths);
    // An index off either table reads neighbouring data in the original; no .SCF reaches one (port bound).
    const std::string time =
        d.slot >= 0 && static_cast<size_t>(d.slot) < t.rows.size() ? fieldStr(t, size_t(d.slot), 0) : "";
    const std::string month = d.month >= 0 && d.month < 12 ? kMonthNames[d.month] : "";
    return "Ending Time : " + time + " on " + month + " " + std::to_string(d.day + 1) + ", " +
           std::to_string(1861 + d.yearIndex);
}

std::optional<std::size_t> turnScheduleCueRow(const GameDataPaths& paths, int scheduleIndex) {
    switch (turnSchedulePeriod(paths, scheduleIndex).value_or(0)) {
        case 1: return kSoundFxNightRow;
        case 2: return kSoundFxDawnRow;
        case 3: return kSoundFxDuskRow;
        default: return std::nullopt;  // column 0 (or any other value): no cue
    }
}

int turnScheduleDamageBoost(const GameDataPaths& paths, int scheduleIndex) {
    switch (turnSchedulePeriod(paths, scheduleIndex).value_or(0)) {
        case 1: return 4;   // night
        case 2:
        case 3: return 2;   // dawn / dusk
        default: return 0;  // day (column value 0)
    }
}

}  // namespace cwg2
