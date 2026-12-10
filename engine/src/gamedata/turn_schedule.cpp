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

namespace {

// 004704a0 / 00470510 over a loaded TURNTIME (its row count is g_NumTurns [0x7d0cec]).
TurnDate stepTurnDate(const ScenarioInfo& info, int turn, int numTurns) {
    // 004704a0 (bytes 4704a0..470507) copies the first date [0x4ec1ac] and steps it turn - 1 times with
    // 00470510 (bytes 470510..470570): slot + 1; at g_NumTurns slot 0 and day + 1; when day reaches
    // monthDays[month] ([0x4ed108]) day := 1, not 0 (47053f), and month + 1; past 11 month 0 and year + 1.
    static constexpr int kMonthDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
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

}  // namespace

TurnDate turnDateAtTurn(const GameDataPaths& paths, const ScenarioInfo& info, int turn) {
    return stepTurnDate(info, turn, static_cast<int>(loadTurnTimeTable(paths).rows.size()));
}

int yearIndexAtTurn(const GameDataPaths& paths, const ScenarioInfo& info, int turn) {
    return turnDateAtTurn(paths, info, turn).yearIndex;
}

TurnDateText turnDateText(const GameDataPaths& paths, const ScenarioInfo& info, int turn) {
    // The month names at 0x4ed018 (0x14-byte rows) and the years at 0x4ed138, both read in 004306e0
    // (430b0a..430b2a). An index off either table reads neighbouring data in the original; no .SCF reaches
    // one, and the port leaves that part blank.
    static constexpr const char* kMonthNames[12] = {"January", "February", "March",     "April",
                                                    "May",     "June",     "July",      "August",
                                                    "September", "October", "November", "December"};
    static constexpr int kYears[6] = {1861, 1862, 1863, 1864, 1865, 40000};
    const Table t = loadTurnTimeTable(paths);
    const TurnDate d = stepTurnDate(info, turn, static_cast<int>(t.rows.size()));
    TurnDateText out;
    // The time is the TURNTIME row's text column (0x7d0d10 + 0x14 * slot).
    if (d.slot >= 0 && static_cast<size_t>(d.slot) < t.rows.size()) out.time = fieldStr(t, size_t(d.slot), 0);
    // "%s %d, %d" (0x4f10d0): month name, day + 1, year.
    const std::string month = d.month >= 0 && d.month < 12 ? kMonthNames[d.month] : "";
    const std::string year = d.yearIndex >= 0 && d.yearIndex < 6 ? std::to_string(kYears[d.yearIndex]) : "";
    out.date = month + " " + std::to_string(d.day + 1) + ", " + year;
    return out;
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
