#include "shell/screens/battle_handoff.h"

#include <random>
#include <utility>

#include "shell/screens/battle_screen.h"
#include "shell/screens/briefing_screen.h"

namespace cwg2 {

std::unique_ptr<Screen> makePendingBattleScreen(AppContext& ctx, GamePhase p) {
    if (!ctx.pendingBattle) return nullptr;
    switch (p) {
        case GamePhase::Briefing: {
            // ScenarioSelectScreen's START stages the loaded model before
            // requesting this phase.
            BattleModel model = std::move(*ctx.pendingBattle);
            ctx.pendingBattle.reset();
            return std::make_unique<BriefingScreen>(std::move(model));
        }
        case GamePhase::Battle: {
            // Staged by whichever screen (or, for --scenario, main() itself)
            // requested this phase.
            BattleModel model = std::move(*ctx.pendingBattle);
            ctx.pendingBattle.reset();
            // Stage 9 Task 5: ctx.pendingRestore is this slot's own sibling
            // channel (screen.h's own citation) -- set by a completed Load
            // (LoadSaveShellScreen::doLoad()) or --load-save; nullopt for
            // every other route into Battle, which BattleScreen's own
            // restore==nullptr default already treats as an ordinary
            // fresh-seeded battle.
            const BattleScreenRestore* restore = ctx.pendingRestore ? &*ctx.pendingRestore : nullptr;
            auto screen = std::make_unique<BattleScreen>(std::move(model), std::random_device{}(),
                                                         std::random_device{}(), restore);
            ctx.pendingRestore.reset();
            return screen;
        }
        default:
            return nullptr;
    }
}

}  // namespace cwg2
