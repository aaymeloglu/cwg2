#pragma once

#include <memory>

#include "shell/game_phase.h"
#include "shell/screen.h"

namespace cwg2 {

// The ctx.pendingBattle handoff shared by every ScreenManager factory that
// walks the real menu chain (main.cpp's production lambda and
// menu_flow_e2e_test.cpp's makeScreen(); ledger S7-13, folded Stage 14 T8b).
// ScreenManager's Factory is keyed on GamePhase alone, so screen.h's
// AppContext::pendingBattle (and, for Battle, its sibling pendingRestore) is
// the only channel to hand these screens their ctor arguments:
//   - GamePhase::Briefing: moves pendingBattle into a BriefingScreen.
//   - GamePhase::Battle:   moves pendingBattle into a BattleScreen with fresh
//     random_device seeds, threading pendingRestore (if any) as its restore
//     bundle; both slots are cleared.
// Returns nullptr when `p` is not one of those phases or nothing is staged;
// the caller owns its own fallback (production: a defensive BlankScreen).
std::unique_ptr<Screen> makePendingBattleScreen(AppContext& ctx, GamePhase p);

}  // namespace cwg2
