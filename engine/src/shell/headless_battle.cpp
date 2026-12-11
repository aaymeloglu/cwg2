#include "shell/headless_battle.h"

#include <algorithm>
#include <exception>
#include <utility>

#include "gamedata/game_set.h"
#include "rules/campaign_growth.h"
#include "shell/campaign_flow.h"
#include "shell/screen.h"
#include "shell/screens/battle_screen.h"

namespace cwg2 {

bool pumpAiHalf(BattleScreen& s, AppContext& ctx, int guardTicks) {
    const int side = s.model().state.currentSide;
    int i = 0;
    while (s.model().state.currentSide == side && !s.overlayOpen() && i++ < guardTicks) {
        // Enter on the ladder starts its OK flash (#280), which the next update finishes.
        const bool flashing = s.resupplyModalOpen() && s.resupplyModal()->okPressActive();
        if ((s.turnModalOpen() || s.resupplyModalOpen()) && !flashing)
            s.handleEvent(ctx, UiEvent::key(UiKey::Enter));
        else
            s.update(ctx, 1000.0);
    }
    return i < guardTicks;
}

HeadlessBattleResult playBattleToEnd(AppContext& ctx, BattleModel model, uint32_t rngSeed, uint32_t aiRngSeed,
                                     int maxHalves) {
    HeadlessBattleResult out;
    if (ctx.campaign) {
        // A campaign battle's end raises the 651 save prompt, which no pump answers.
        out.error = "the context holds a campaign; the driver keeps its own run";
        return out;
    }
    model.state.aiControlled = {true, true};
    BattleScreen s(std::move(model), rngSeed, aiRngSeed);
    s.enter(ctx);
    while (!s.overlayOpen() && out.halves < maxHalves) {
        if (!pumpAiHalf(s, ctx)) {
            out.error = "a half did not end (turn " + std::to_string(s.model().state.turn) + ")";
            return out;
        }
        ++out.halves;
    }
    const BattleState& state = s.model().state;
    out.turn = state.turn;
    out.vp = state.vpAccrued;
    out.losses = state.losses;
    if (!s.endGrade()) {
        out.error = s.overlayOpen() ? "an overlay other than the endgame report opened"
                                    : "no end after " + std::to_string(maxHalves) + " halves";
        return out;
    }
    out.ended = true;
    out.endedBattle = s.endedBattle();
    out.grade = *s.endGrade();
    out.column = outcomeColumn(out.grade.tier, s.endSide());
    return out;
}

HeadlessCampaignResult playCampaign(AppContext& ctx, const std::filesystem::path& cmpPath, int side,
                                    int maxBattles, uint32_t seed) {
    HeadlessCampaignResult out;
    try {
        CampaignFiles files = loadCampaignFiles(cmpPath);
        out.run = startCampaign(std::move(files.info), std::move(files.table), side);
    } catch (const std::exception& e) {
        out.error = e.what();
        return out;
    }
    CampaignRun& run = out.run;
    for (int n = 0; n < maxBattles; ++n) {
        HeadlessCampaignBattle b;
        b.battleNum = run.battleNum;
        b.stem = run.currentStem;
        std::string fullName;
        try {
            const std::filesystem::path manifest = findScenarioManifestByStem(ctx.paths, b.stem);
            if (manifest.empty()) throw std::runtime_error("no scenario named '" + b.stem + "'");
            BattleModel model(run.battleNum == 0 ? loadFirstCampaignBattle(ctx.paths, manifest, run)
                                                 : loadNextCampaignBattle(ctx.paths, manifest, run));
            model.playerSide = side;
            fullName = model.set.info.fullName;
            b.result = playBattleToEnd(ctx, std::move(model), seed + uint32_t(2 * n), seed + uint32_t(2 * n + 1));
        } catch (const std::exception& e) {
            out.error = b.stem + ": " + e.what();
            return out;
        }
        if (!b.result.ended) {
            out.error = b.stem + ": " + b.result.error;
            out.battles.push_back(std::move(b));
            return out;
        }
        recordBattle(run, fullName, b.result.column, b.result.losses.killed, b.result.losses.wounded, b.result.vp);
        b.advance = advanceCampaign(run, b.result.column);
        if (b.advance.step == CampaignStep::kChoice) {
            b.picked = b.advance.choices.front();
            commitBattleChoice(run, b.picked);
        }
        const CampaignStep step = b.advance.step;
        if (step == CampaignStep::kNextBattle || step == CampaignStep::kChoice) {
            // The result screen's park and the battle end (pins-interlude §1); the reload at the next
            // load draws from the parked Rng.
            run.endedBattle = std::move(b.result.endedBattle);
            b.result.endedBattle.reset();
            try {
                closeEndedBattle(run);
                // The hospital report's done (no screen here): growth, then the reload (pins-gaps §1.1).
                growEndedBattle(run);
                for (const LeaderDelta& d : run.report.leaderDeltas)
                    if (d.u6 || d.u7 || d.u8) {
                        ++b.growth.leaders;
                        b.growth.leaderSum += d.u6 + d.u7 + d.u8;
                    }
                for (const OrgDelta& d : run.report.orgDeltas)
                    if (d.f10 || d.f9) {
                        ++b.growth.orgs;
                        b.growth.f10Sum += d.f10;
                        b.growth.f9Sum += d.f9;
                    }
                for (const auto* list : {&run.endedBattle->state.units, &run.endedBattle->state.pendingReinforcements})
                    for (const BattleUnit& u : *list) b.growth.maxCounter = std::max(b.growth.maxCounter, u.combatCounter);
            } catch (const std::exception& e) {
                out.error = b.stem + ": the battle end failed: " + e.what();
                out.battles.push_back(std::move(b));
                return out;
            }
        }
        b.armyOrgs = run.army.orgs.size();
        b.armyLeaders = run.army.leaders.size();
        out.battles.push_back(std::move(b));
        if (step == CampaignStep::kCampaignEnd) break;
        if (step == CampaignStep::kNotFound) {
            out.error = "next battle not found after " + out.battles.back().stem;
            break;
        }
    }
    return out;
}

std::string describeCampaignBattle(const HeadlessCampaignBattle& b) {
    std::string s = "battle " + std::to_string(b.battleNum + 1) + " " + b.stem + ": ";
    if (!b.result.ended) return s + b.result.error;
    const std::string army =
        "; army " + std::to_string(b.armyOrgs) + " orgs, " + std::to_string(b.armyLeaders) + " leaders";
    const HeadlessCampaignBattle::Growth& g = b.growth;
    const std::string growth = "; interlude: max counter " + std::to_string(g.maxCounter) + ", " +
                               std::to_string(g.leaders) + " leaders (" + std::to_string(g.leaderSum) + "), " +
                               std::to_string(g.orgs) + " orgs (f10 " + std::to_string(g.f10Sum) + ", f9 " +
                               std::to_string(g.f9Sum) + ")";
    s += "turn " + std::to_string(b.result.turn) + ", column " + std::to_string(b.result.column) + " (" +
         b.result.grade.label + "), vp " + std::to_string(b.result.vp[0]) + "/" + std::to_string(b.result.vp[1]) +
         " -> ";
    switch (b.advance.step) {
        case CampaignStep::kNextBattle:
            return s + "next " + b.advance.nextStem + army + growth;
        case CampaignStep::kChoice: {
            s += "choice";
            for (const std::string& c : b.advance.choices) s += " " + c;
            return s + ", took " + b.picked + army + growth;
        }
        case CampaignStep::kCampaignEnd:
            return s + "campaign end";
        case CampaignStep::kNotFound:
            return s + "next battle not found";
    }
    return s;
}

}  // namespace cwg2
