#pragma once

#include <cstddef>
#include <optional>
#include <string>

#include "gamedata/gamedata_paths.h"
#include "gamedata/scenario.h"

namespace cwg2 {

// TURNTIME.TXT-derived facts (docs/formats/scf.md "ftime/ltime — resolved"),
// shared by every call site that needs them: TurnController::isNight (the
// battle's art and rules) needs the night flag; BattleScreen::enter() needs
// the turn count for its opening modal. Both are 0-based row indices into the
// 29-row SPREAD/TURNTIME.TXT daily schedule; the
// night flag is the indexed row's second column == 1 (docs/formats/
// tileinfo.md "Sheet variant selection... current turn-schedule entry...
// field == 1"; re/notes/unitgfx.md Q3 "DAT_007d0d20[idx].(+0) != 1) — that
// flag is *night*"). A small, gamedata-layer home (TURNTIME/SCF-shaped, no
// rendering dependency) so callers that only need these two facts don't pull
// in the whole battle-rendering stack (TileSet/MapRenderer/UnitSpriteSet/...)
// the way including battle_screen.h for them would.
bool turnScheduleIsNight(const GameDataPaths& paths, int scheduleIndex);
// TURNTIME.TXT column 2 (the dword at [idx*0x14 + 0x7d0d20]) at `scheduleIndex`: 0 day (7:00..18:30),
// 1 night, 2 dawn (6:00), 3 dusk (19:00). nullopt for an index off the table. The readers below and
// TurnController::isDayHalf all read this one field.
std::optional<int> turnSchedulePeriod(const GameDataPaths& paths, int scheduleIndex);

// Total turns in the battle: (ltime - ftime) + daySpan * g_NumTurns + 1
// (docs/formats/scf.md, loader constant 00470410), where g_NumTurns is
// TURNTIME.TXT's row count and daySpan is the calendar-day span between
// firstTurn and lastTurn. Verified against battlefield.md's captured
// "Turn 1 out of 48" for BULL1 (ftime=8, ltime=26, daySpan=1 day (July 21 ->
// July 22, 1861), g_NumTurns=29: (26-8) + 1*29 + 1 = 48) — see the corpus
// test in battle_screen_test.cpp.
int battleTurnCount(const GameDataPaths& paths, const ScenarioInfo& info);

// The TURNTIME.TXT row index active during battle turn `turn` (1-based,
// rules/turn.h's BattleState::turn convention). g_TurnScheduleIndex starts
// at info.firstTurn.hour (the ftime row — same value turn 1's own
// turnScheduleIsNight call already uses, per battle_screen_test.cpp's
// corpus test) and advances by ONE row, wrapping at the table's own row
// count, every time the battle turn counter increments (re/notes/
// orders.md §5a: "g_TurnScheduleIndex = (g_TurnScheduleIndex + 1) % 0x1d...
// one statement after the turn-counter bump" — 0x1d==29 is TURNTIME.TXT's
// shipped row count, not a constant this port hardcodes; this reads the
// table's own loaded row count instead). Reused by TurnController::isNight
// rather than duplicated there, per this file's own "REUSE for day/night —
// do not duplicate" contract.
int turnScheduleIndex(const GameDataPaths& paths, const ScenarioInfo& info, int turn);

// 004704a0(turn)'s date block: the .SCF's first date [0x4ec1ac] stepped turn - 1 times by 00470510.
// The fields are the original's raw values: month and day 0-based, the year an index from 1861, the
// slot a TURNTIME.TXT row. A month end resets the day to 1, not 0 (47053f), so a battle that crosses one
// shows a day later than the calendar from then on (7PINES, JONES1-5, STONES1-5 end a day after their
// .SCF's last date; pins-s52-text.md §2). Ported as is.
struct TurnDate {
    int month = 0;      // 0-based, the month-name row (0x4ed018)
    int day = 0;        // 0-based; printed + 1
    int yearIndex = 0;  // from 1861 (0x4ed138)
    int slot = 0;       // TURNTIME.TXT row
};
TurnDate turnDateAtTurn(const GameDataPaths& paths, const ScenarioInfo& info, int turn);

// Stage 42: turnDateAtTurn's year, the Armory's availability column (pins-armory-logic.md §3). Only the
// five STONES battles cross a year (Dec 31 1862, turn 26 is 1863).
int yearIndexAtTurn(const GameDataPaths& paths, const ScenarioInfo& info, int turn);

// turnDateAtTurn as 004306e0 prints it for the casualty report's Ending Time (430aaf..430b5d, with turn =
// the total): the TURNTIME row's time text and "%s %d, %d" of the month name, day + 1 and the year (table
// 0x4ed138). BULL1's last turn: {"19:00", "July 22, 1861"}.
struct TurnDateText {
    std::string time;
    std::string date;
};
TurnDateText turnDateText(const GameDataPaths& paths, const ScenarioInfo& info, int turn);

// The per-turn-advance ambience CUE row: TURNTIME.TXT's own column-2 raw
// value (0..3) at `scheduleIndex`, translated into a gamedata/soundfx.h
// SoundFxTable row index (Stage 7 Task 10 [RE]). state_AdvanceTurnCampaign
// (004bf710, the live END-TURN path) reads this same column and fires a
// cached-SFX one-shot (audio_StartSample, args recovered via raw disasm at
// 004bfd0e-004bfd23 -- the decompile drops them) keyed 1->Night.wav,
// 2->Dawn.wav, 3->Dusk.wav (kSoundFxNightRow/DawnRow/DuskRow) -- NOT the
// dead streamed-speech night1/night2.wav pair (av.md's own "Stage 7 Task 10
// micro-pins" section: those are unreachable via any live call path AND
// absent from the shipped corpus; this per-turn cue is the real, live,
// asset-backed mechanism). nullopt for column value 0 (the common case, no
// cue -- an ordinary daytime turn) or an out-of-range scheduleIndex.
std::optional<std::size_t> turnScheduleCueRow(const GameDataPaths& paths, int scheduleIndex);

// combat_DrlTurnScheduleDamageBoost (`00466610`, re/notes/combat.md's Stage 8
// W3 section): the SAME TURNTIME.TXT column-2 field `turnScheduleIsNight`/
// `turnScheduleCueRow` already read, translated into the deterministic N
// bonus the rest/dig-in stat buff AND the per-attack org/health decrement
// package both add when their own N>0: 0 (day) -> +0, 1 (night) -> +4,
// else/2-3 (dawn/dusk) -> +2. Three independent consumers of one table, not
// three separate structures -- combat.md's own "fully pinned and portable"
// resolution. 0 for an out-of-range scheduleIndex (degrades to "no bonus",
// same tolerance turnScheduleIsNight/turnScheduleCueRow already have).
int turnScheduleDamageBoost(const GameDataPaths& paths, int scheduleIndex);

}  // namespace cwg2
