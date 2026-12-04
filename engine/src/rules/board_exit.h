#pragma once

#include <optional>
#include <span>

#include "rules/battle_state.h"
#include "rules/movement.h"

namespace cwg2 {

// The board exit (#76; re/export/stage38-evidence/pins-vp.md §6). At the end of an ordinary move,
// 0045c1e0 offers the mover an exit through its own side's supply hex for that hex's VP value
// (modal 0x76, string 406, kBoardExitPromptFormat); Yes submits the non-undoable 'E' command,
// whose handler 0044cfa0 adds the value and deletes the unit.

// String 406 (cache slot 0x1b2, filled at 41c101), sprintf'd with the value at 45ca1a..45ca2d. Empty
// title, Yes/No (00483e50(0x76, 3, 4, "", buf), 45ca3f..45ca4f).
inline constexpr const char* kBoardExitPromptFormat = "Do you wish to exit the board for %d victory points?";

// The offer test of 0045c1e0 (45c960..45c9d1), for a move that has just completed along `path` (the
// hexes stepped into, path.back() the destination). Returns the live list8[side] of the destination
// when every gate holds, else nullopt:
//   - the step that lands on the destination is the last one (45c975); the port's executor never
//     stops early, so this is `unit.hexId == path.back()`;
//   - there is no ZOC stop before the test: the flag 45c7c0 / 45c960 read is always 0 (45c6ef / 45c88d
//     store 0045cdd0's return, 0, into it; 45d0ee), so 45cad1 / 45cade never run. Its one live effect,
//     refusing a ZOC-to-ZOC step with less than full MP (45c584..45c5a9), is the move preview's
//     (pins-vp.md §6.1, corrected);
//   - list8[side] != 0 at the destination (45c9b0), read live (melee and drift change it);
//   - the destination is the mover's own supply hex, field 18 [side] != 0 (45c9bd);
//   - the mover is active, +0xac == 0 (45c9ca).
// A negative value passes (`!= 0`) and is offered. Who is asked is the caller's: the human answers;
// the AI's audience-3 answer for 0x76 is 7, No (00477660, 477816), so it never exits (§6.2).
// Retreat and flee pass useFlee = 1 and never reach the modal; neither runs through this test.
std::optional<int> boardExitOffer(const BattleState& state, int unitIdx, std::span<const int> path,
                                  const RuleTables& tables);

struct BoardExitResult {
    int unitIdx = -1;             // the unit that left
    int side = 0;                 // its side
    int vp = 0;                   // the value added to both accumulators (may be negative)
    bool sideEliminated = false;  // the exit left the unit's side with no living unit
};

// The 'E' handler 0044cfa0 (44cfa0..44d0df), applied after the move and its tail (§6.7):
//   - list8[side] of the unit's hex, live, into [0x4ec1a4] and [0x7d0fb0] (44d024..44d045): awardVp.
//     Not [0x7d0fb8] (vpFromHexes), which is the accrual's alone;
//   - 00494750(unit, supply, 0, 1, 0) changes nothing (§6.4): no supply moves;
//   - 0046c670 deletes the record. The port keeps the slot: kOutcomeExited, men 0, evicted from its
//     hex, so occupiesBoard, every men > 0 test and removedFromRoster drop it. No loss tally is
//     written, so it is not a casualty (§6.6). The org carry-over of its men is not ported;
//   - 'E' is built non-undoable (44c260, byte 3 = 2) and input_SubmitCommand commits the pending
//     undo snapshot first (0044bbd0), so nothing before the exit can be undone: `undo` is cleared;
//   - 0046c670's tail ends the battle when the side has no unit left (46c810). DEVIATION (#83,
//     deviations.md row 3): the port tests the deleted unit's own side; the original reads the side of
//     the record after it (46c7e4..46c7fb), so it notices only when the exiting unit is the last
//     roster record. The caller then ends the battle at once.
BoardExitResult applyBoardExit(BattleState& state, int unitIdx, const ScenarioMap& map, UndoStack* undo);

}  // namespace cwg2
