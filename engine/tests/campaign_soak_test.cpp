// Stage 45: a campaign soak through the real shell (ScreenManager and the real screens), with saves,
// reloads into fresh contexts, Armory purchases, the choice screen and the campaign end. A finder, not
// a gate: hidden ([.soak]), one campaign per invocation, parameterised by environment variables:
//
//   SOAK_CAMPAIGN  the .CMP stem (BULLRUN)              SOAK_SIDE    0 Confederate, 1 Union
//   SOAK_MODE      ai | passive | active                        SOAK_SEED    battle n is seeded seed+2n, seed+2n+1
//   SOAK_SAVES     comma list of first,mid,midai (default first,mid); none for no mid-battle saves
//   SOAK_CHOICE    first | last (the choice screen)     SOAK_BUDGET_S  wall budget (default 420)
//   SOAK_OUT       output directory: soak.log, and one save directory per context (kept as repro)
//   SOAK_RESUME    a .sav to load instead of starting the campaign (a checkpoint from a budget stop)
//   SOAK_RENDER    0 to skip the once-per-half render
//   SOAK_TOUR      0 to skip the mid-battle overlay tour (tent, reports, view-only Armory)
//   SOAK_AUTOSELECT 1 to turn on the Auto-Select Next Unit option in every context (default off, as shipped)
//   SOAK_INPLACE   0 to load every save into a fresh context (default: the mid-battle save of
//                  battle 2+ loads into a used context by its in-battle File > Load Game)
//
// `ai` seats the AI on both sides (as playBattleToEnd does). `passive` keeps the human seat human: it
// dismisses what appears and ends its turn (Cmd-T, the HUD button and the menu item in rotation).
// `active` is passive plus orders: each human unit attacks what it can or closes on the enemy, through
// the order paths a click takes, answering every prompt; its mid-battle save is made part-way through
// the human's own orders.
//
// midai verifies that File > Save As is refused. In ai mode first/mid also check refusal, then
// write test checkpoints at the half boundary before planning to retain the reload comparison.
// At a human save point the live context saves through the File menu. A fresh context (fonts, prefs, its
// own ScreenManager, as a new process would have) loads the file through the main menu's load screen,
// and the two then play in lockstep, compared after every half. The loaded one carries on. At a battle
// end the 651 prompt is answered Yes; the saving context walks the interlude, a fresh context loads
// the save and walks it again with the same purchase, and the two are compared.
//
// Differences from production: the factory's Battle arm seeds a fresh battle from SOAK_SEED instead
// of std::random_device (a restored battle goes through makePendingBattleScreen unchanged), and there
// is no audio, cursor or renderer.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <typeinfo>
#include <vector>

#include "assets/lbm.h"
#include "corpus_util.h"
#include "gamedata/campaign.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/turn_schedule.h"
#include "rules/armory.h"
#include "rules/movement.h"
#include "rules/campaign_run.h"
#include "shell/campaign_flow.h"
#include "shell/prefs.h"
#include "shell/save_file.h"
#include "shell/screen_manager.h"
#include "shell/screens/armory_screen.h"
#include "shell/screens/battle_handoff.h"
#include "shell/screens/battle_hud.h"
#include "shell/screens/battle_screen.h"
#include "shell/screens/battle_screen_test_api.h"
#include "shell/screens/briefing_screen.h"
#include "shell/screens/campaign_end_screen.h"
#include "shell/screens/campaign_select_screen.h"
#include "shell/screens/command_tent_screen.h"
#include "shell/screens/hospital_report_screen.h"
#include "shell/screens/list_skins.h"
#include "shell/screens/load_save_screen.h"
#include "shell/screens/main_menu_screen.h"
#include "shell/screens/report_screen.h"
#include "shell/screens/scenario_select_screen.h"
#include "ui/font_atlas.h"
#include "ui/menu_bar.h"

namespace fs = std::filesystem;
using namespace cwg2;

namespace {

using Clock = std::chrono::steady_clock;
double since(Clock::time_point t) { return std::chrono::duration<double>(Clock::now() - t).count(); }

std::string envOr(const char* name, const std::string& fallback) {
    const char* v = std::getenv(name);
    return v && *v ? v : fallback;
}

struct Soak {
    std::string campaign, mode, choice;
    int side = 0;
    uint32_t seed = 1;
    std::set<std::string> saves;
    double budget = 420;
    bool render = true;
    fs::path out, resume;
    FILE* log = nullptr;
    int defects = 0, procs = 0;
    Clock::time_point t0 = Clock::now();
    // The last Armory purchase, checked in the next battle and after its first reload.
    struct Purchase {
        int orgIdx = -1, orgId = 0, before = 0, after = 0;
    };
    std::vector<Purchase> purchases;
    bool tour = true, inPlace = true;

    bool enterFirst() const { return mode == "ai"; }
    bool overBudget() const { return since(t0) > budget; }
    void say(const std::string& s) {
        std::printf("%s\n", s.c_str());
        std::fflush(stdout);
        if (log) {
            std::fprintf(log, "%s\n", s.c_str());
            std::fflush(log);
        }
    }
};
Soak* g = nullptr;

#define SAY(x)                                                                                              \
    do {                                                                                                    \
        std::ostringstream o_;                                                                              \
        o_ << x;                                                                                            \
        g->say(o_.str());                                                                                   \
    } while (0)
#define DEFECT(x)                                                                                           \
    do {                                                                                                    \
        ++g->defects;                                                                                       \
        SAY("DEFECT: " << x);                                                                               \
    } while (0)

std::string firstLine(const std::string& s, size_t n = 70) {
    std::string t = s.substr(0, s.find('\n'));
    if (t.size() > n) t = t.substr(0, n) + "...";
    return t;
}
std::string oneLine(std::string s, size_t n = 300) {
    std::replace(s.begin(), s.end(), '\n', '|');
    if (s.size() > n) s = s.substr(0, n) + "...";
    return s;
}

class SoakManager : public ScreenManager {
public:
    using ScreenManager::ScreenManager;
    std::vector<std::string> notices;
    void showNotice(AppContext& ctx, const std::string& message) override {
        notices.push_back(message);
        ScreenManager::showNotice(ctx, message);
    }
};

// One context as a new process would build it (main.cpp's font and prefs setup), with its own save
// directory under SOAK_OUT.
struct Proc {
    std::string label;
    Prefs prefs;
    AppContext ctx{};
    std::unique_ptr<SoakManager> screens;

    Proc() {
        label = "p" + std::to_string(g->procs++);
        const fs::path dir = g->out / label;
        fs::create_directories(dir);
        prefs.autoSelectNextUnit = envOr("SOAK_AUTOSELECT", std::string("0")) == "1";
        ctx.prefs = &prefs;
        ctx.prefsPath = dir / "prefs.ini";
        ctx.userSaveDir = dir;
        ctx.paths = GameDataPaths{cwg2::test::corpusDataRoot() / "CWG2DATA",
                                  envOr("SOAK_EXEC_DIR", std::string(CWG2_REPO_ROOT) + "/engine/data")};
        const auto sheet = loadLbm(ctx.paths.picsDir() / "FONTS.LBM");
        ctx.menuFont = std::make_unique<FontAtlas>(FontAtlas::carve(sheet, kMenuFontSpec));
        ctx.smallFont = std::make_unique<FontAtlas>(FontAtlas::carve(sheet, kSmallFontSpec));
        ctx.nameplateFont = std::make_unique<FontAtlas>(FontAtlas::carve(sheet, kNameplateFontSpec));
        ctx.terrainDataFont = std::make_unique<FontAtlas>(FontAtlas::carve(sheet, kTerrainDataFontSpec));
        screens = std::make_unique<SoakManager>([this](GamePhase p) { return make(p); });
        ctx.screens = screens.get();
    }

    std::unique_ptr<Screen> make(GamePhase p) {
        switch (p) {
            case GamePhase::MainMenu:
                return std::make_unique<MainMenuScreen>();
            case GamePhase::ScenarioSelect:
                return std::make_unique<ScenarioSelectScreen>();
            case GamePhase::CampaignSelect:
                return std::make_unique<CampaignSelectScreen>();
            case GamePhase::CampaignEnd:
                return makeCampaignEndScreen(ctx);
            case GamePhase::HospitalReport:
                return makeHospitalReportScreen(ctx);
            case GamePhase::Armory:
                return makeArmoryScreen(ctx);
            case GamePhase::LoadSaveShell:
                return std::make_unique<LoadSaveShellScreen>();
            case GamePhase::Battle:
                if (ctx.pendingBattle && !ctx.pendingRestore) {  // a fresh battle: the soak's seeds
                    const uint32_t n = ctx.campaign ? uint32_t(ctx.campaign->battleNum) : 0;
                    BattleModel model = std::move(*ctx.pendingBattle);
                    ctx.pendingBattle.reset();
                    return std::make_unique<BattleScreen>(std::move(model), g->seed + 2 * n, g->seed + 2 * n + 1);
                }
                return makePendingBattleScreen(ctx, p);
            case GamePhase::Briefing:
                return makePendingBattleScreen(ctx, p);
            default:
                SAY("NOTE: the factory was asked for phase " << int(p) << ", which the soak does not build");
                return nullptr;
        }
    }

    void ev(const UiEvent& e) { screens->handleEvent(ctx, e); }
    void key(UiKey k) { ev(UiEvent::key(k)); }
    void down(const Rect& r) { ev(UiEvent::mouseDown(r.x + r.w / 2, r.y + r.h / 2)); }
    void click(const Rect& r) {
        ev(UiEvent::mouseDown(r.x + r.w / 2, r.y + r.h / 2));
        ev(UiEvent::mouseUp(r.x + r.w / 2, r.y + r.h / 2));
    }
    // A HUD strip button: the click, then the 120 ms its action waits for (#255, 00485090).
    void hudButton(int index, int side) {
        click(BattleHud::buttonRect(index, side));
        screens->update(ctx, 0.13);
    }
    void apply() { screens->applyPending(ctx); }
    BattleScreen* battle() { return dynamic_cast<BattleScreen*>(screens->current()); }
    int phase() { return screens->current() ? int(screens->current()->phase()) : -1; }
    std::string lastNotice() const { return screens->notices.empty() ? "" : screens->notices.back(); }
    void renderOnce() {
        IndexedFramebuffer fb;
        screens->render(ctx, fb);
    }
};

CampaignArmy withoutRaw(CampaignArmy army) {
    for (OrgRecord& o : army.orgs) o.raw.clear();
    for (LeaderRecord& l : army.leaders) l.raw.clear();
    return army;
}

// What blocks input right now, for a stuck report.
std::string describeBlock(Proc& p) {
    std::ostringstream o;
    o << "phase " << p.phase();
    if (p.screens->noticeOpen()) o << "; shell notice \"" << oneLine(p.lastNotice()) << "\"";
    BattleScreen* b = p.battle();
    if (!b) return o.str();
    const BattleState& s = b->model().state;
    using T = BattleScreenTestApi;
    o << "; turn " << s.turn << " side " << s.currentSide << (b->aiControlled(s.currentSide) ? " (AI)" : " (human)");
    if (b->turnModalOpen())
        o << "; turn modal [" << T::turnModalTitle(*b) << "] \"" << oneLine(T::turnModalText(*b)) << "\"";
    if (b->resupplyModalOpen()) o << "; resupply modal";
    const std::pair<const char*, const ConfirmModal*> confirms[] = {
        {"withdrawal", T::withdrawalModal(*b)}, {"artillery withdrawal", T::artilleryWithdrawalModal(*b)},
        {"abort confirm", T::confirmModal(*b)},       {"stack choice", T::stackChoiceModal(*b)},
        {"rally", T::rallyModal(*b)},                 {"charge", T::chargeModal(*b)},
        {"indirect fire", T::indirectFireModal(*b)},  {"board exit", T::boardExitModal(*b)},
        {"flank warning", T::flankWarningModal(*b)},  {"651 save prompt", T::campaignSaveModal(*b)}};
    for (const auto& [name, m] : confirms)
        if (m) o << "; " << name << " \"" << oneLine(m->message()) << "\"";
    if (Screen* ov = T::overlayForTest(*b)) o << "; overlay " << typeid(*ov).name();
    if (b->moveAnimating()) o << "; move animating";
    return o.str();
}

// The first differing lines of the two states' save text; when the text agrees, the members that differ.
std::string diffStates(const BattleState& a, const BattleState& b) {
    SaveGame x, y;
    x.state = a;
    y.state = b;
    std::istringstream sa(writeSaveText(x)), sb(writeSaveText(y));
    std::ostringstream o;
    std::string la, lb, section;
    int shown = 0, total = 0;
    for (;;) {
        const bool ga = bool(std::getline(sa, la)), gb = bool(std::getline(sb, lb));
        if (!ga && !gb) break;
        if (!ga) la = "<end>";
        if (!gb) lb = "<end>";
        if (!la.empty() && la[0] == '[') section = la;
        if (la != lb) {
            ++total;
            if (shown < 14) {
                ++shown;
                o << "\n    " << section << " " << oneLine(la, 160) << "  <>  " << oneLine(lb, 160);
            }
        }
    }
    if (total > shown) o << "\n    ... " << total << " differing lines in all";
    if (total == 0) {
        o << "\n    the save text of the two states is identical; members that differ:";
        if (a.units != b.units) {
            o << " units";
            for (size_t i = 0; i < std::min(a.units.size(), b.units.size()); ++i)
                if (!(a.units[i] == b.units[i])) {
                    o << "(first at index " << i << ")";
                    break;
                }
        }
        if (a.pendingReinforcements != b.pendingReinforcements) o << " pendingReinforcements";
        if (a.leaders != b.leaders) o << " leaders";
        if (a.orgs != b.orgs) o << " orgs";
        if (a.vpOwner != b.vpOwner) o << " vpOwner";
        if (a.vpPairs != b.vpPairs) o << " vpPairs";
        if (a.meleeVpCounts != b.meleeVpCounts) o << " meleeVpCounts";
        if (!(a.losses == b.losses)) o << " losses";
        if (!(a.vpRules == b.vpRules)) o << " vpRules";
        if (a.removalsPendingThisAttack != b.removalsPendingThisAttack) o << " removalsPendingThisAttack";
        if (a.abatisStrippedHexes != b.abatisStrippedHexes) o << " abatisStrippedHexes";
        if (a.aiControlled != b.aiControlled) o << " aiControlled";
        if (a.supplyPool != b.supplyPool || a.moralePool != b.moralePool) o << " pools";
        if (a.multiOccupantHexOrders() != b.multiOccupantHexOrders()) o << " hex stack order";
        o << " (else: a scalar or the hex index)";
    }
    return o.str();
}

// The two contexts' battles and campaign runs agree. Reports and returns false on the first difference.
bool compareBattle(Proc& a, Proc& b, const std::string& where) {
    BattleScreen* ba = a.battle();
    BattleScreen* bb = b.battle();
    if (!ba || !bb) {
        DEFECT(where << ": not both in a battle (" << a.label << " phase " << a.phase() << ", " << b.label
                     << " phase " << b.phase() << ")");
        return false;
    }
    bool ok = true;
    const BattleState& sa = ba->model().state;
    const BattleState& sb = bb->model().state;
    if (!(sa == sb)) {
        DEFECT(where << ": the battle states differ (" << a.label << " <> " << b.label << "), turn " << sa.turn
                     << "/" << sb.turn << " side " << sa.currentSide << "/" << sb.currentSide
                     << diffStates(sa, sb));
        ok = false;
    }
    if (ba->model().playerSide != bb->model().playerSide) {
        DEFECT(where << ": playerSide " << ba->model().playerSide << " <> " << bb->model().playerSide);
        ok = false;
    }
    if (ba->model().night != bb->model().night) {
        DEFECT(where << ": night " << ba->model().night << " <> " << bb->model().night);
        ok = false;
    }
    if (a.ctx.campaign.has_value() != b.ctx.campaign.has_value()) {
        DEFECT(where << ": one context has no campaign");
        return false;
    }
    if (a.ctx.campaign) {
        CampaignSave ca = campaignSaveOf(*a.ctx.campaign), cb = campaignSaveOf(*b.ctx.campaign);
        ca.army = withoutRaw(ca.army);
        cb.army = withoutRaw(cb.army);
        ca.atBattleEnd = cb.atBattleEnd = false;
        if (!(ca == cb)) {
            DEFECT(where << ": the campaign runs differ: battleNum " << ca.battleNum << "/" << cb.battleNum
                         << ", stem " << ca.currentStem << "/" << cb.currentStem << ", history "
                         << ca.history.size() << "/" << cb.history.size() << ", army orgs "
                         << ca.army.orgs.size() << "/" << cb.army.orgs.size() << " (equal "
                         << (ca.army.orgs == cb.army.orgs) << "), leaders " << ca.army.leaders.size() << "/"
                         << cb.army.leaders.size() << " (equal " << (ca.army.leaders == cb.army.leaders)
                         << "), killed/wounded/vp equal "
                         << (ca.killed == cb.killed && ca.wounded == cb.wounded && ca.vp == cb.vp));
            ok = false;
        }
    }
    const Roster& ra = ba->model().set.roster;
    const Roster& rb = bb->model().set.roster;
    if (ra.units.size() != rb.units.size() || ra.orgs.size() != rb.orgs.size() ||
        ra.leaders.size() != rb.leaders.size()) {
        DEFECT(where << ": roster sizes differ: units " << ra.units.size() << "/" << rb.units.size() << " orgs "
                     << ra.orgs.size() << "/" << rb.orgs.size() << " leaders " << ra.leaders.size() << "/"
                     << rb.leaders.size());
        ok = false;
    }
    return ok;
}

// --- the battle pump ------------------------------------------------------------------------------

struct BattleStats {
    int halves = 0;
    double aiMax = 0, humanMax = 0, wall = 0;
    std::string aiMaxWhere;
    int slowHalves = 0;
    std::map<std::string, int> modals;
    int maxModalsHalf = 0;
    std::string maxModalsWhere;
    int maxRun = 0, run = 0;
    std::string maxRunText, last;
    void note(const std::string& text) {
        const std::string k = firstLine(text);
        ++modals[k];
        run = (k == last) ? run + 1 : 1;
        last = k;
        if (run > maxRun) {
            maxRun = run;
            maxRunText = k;
        }
    }
};

// Dismisses what stands at a half's start (shell notices, the handover and the notices queued behind
// it). In passive mode an AI half's own handover is left for the driver.
bool settleHalfStart(Proc& p, BattleStats* st) {
    for (int guard = 0; guard < 2000; ++guard) {
        p.apply();
        if (p.screens->noticeOpen()) {
            if (st) st->note("[shell notice] " + p.lastNotice());
            p.key(UiKey::Enter);
            continue;
        }
        BattleScreen* b = p.battle();
        if (!b || BattleScreenTestApi::campaignSaveModal(*b) || b->overlayOpen()) return true;
        if (b->aiControlled(b->model().state.currentSide) && !g->enterFirst()) return true;
        // The opening rally sweep can queue a rout walk before the next notice. During
        // that walk even a menu click is ignored, which looks like a refused save.
        if (!b->turnModalOpen()) {
            if (!b->moveAnimating()) return true;
            p.screens->update(p.ctx, 1000.0);
            continue;
        }
        if (st) st->note(BattleScreenTestApi::turnModalText(*b));
        p.key(UiKey::Enter);
        if (b->modalOkFlashing()) p.screens->update(p.ctx, 1.0);
    }
    return false;
}

// The human's End Turn, by one of the three ways a player has. True when it took (the bulk resupply
// modal opened, or the half moved on).
bool pressEndTurn(Proc& p, int path) {
    BattleScreen* b = p.battle();
    const int side = b->model().state.currentSide, turn = b->model().state.turn;
    const char* names[] = {"Cmd-T", "the HUD End Turn button", "the menu's End Turn"};
    if (path == 0) {
        p.ev(UiEvent::ctrl('T'));
    } else if (path == 1) {
        p.hudButton(BattleHud::kEndTurnButtonIndex, side);
    } else {
        if (!b->menuBar().barVisible()) p.hudButton(BattleHud::kMenuButtonIndex, side);
        const auto& cols = b->menuBar().columns();
        bool found = false;
        for (int c = 0; c < int(cols.size()) && !found; ++c)
            for (int e = 0; e < int(cols[size_t(c)].entries.size()) && !found; ++e)
                if (cols[size_t(c)].entries[size_t(e)].command == menu_cmd::kEndTurn) {
                    p.down(b->menuBar().headerRect(c));
                    p.down(b->menuBar().entryRect(c, e));
                    found = true;
                }
        if (!found) SAY("NOTE: no End Turn entry in the menu bar");
    }
    p.apply();
    b = p.battle();
    if (!b) return true;
    const BattleState& s = b->model().state;
    const bool took = b->resupplyModalOpen() || s.currentSide != side || s.turn != turn || b->turnModalOpen() ||
                      BattleScreenTestApi::campaignSaveModal(*b) || b->overlayOpen();
    if (!took) SAY("NOTE: " << names[path] << " did nothing at turn " << turn << " side " << side << ": " << describeBlock(p));
    return took;
}

enum class Half { kEnded, kBattleEnd, kStuck, kPaused };

// `active` mode: the human seat gives orders through the order paths a click takes (devIssueAttack and
// devIssueMove present every modal a click would) and answers what they raise. Each unit attacks the
// lowest-numbered hex it can attack, else moves to the reachable hex nearest an enemy. The choices
// read only the battle state, so the saved-from and loaded battles make the same ones.
struct HumanTally {
    int attacks = 0, attacksRefused = 0, moves = 0, confirms = 0, orderModals = 0;
};
HumanTally gHuman;

// Answers what an order raised until nothing is open. False when it never clears.
bool drainOrderModals(Proc& p, BattleStats* st) {
    using T = BattleScreenTestApi;
    for (int guard = 0; guard < 400; ++guard) {
        p.apply();
        BattleScreen* b = p.battle();
        if (!b) return true;
        if (p.screens->noticeOpen()) {
            if (st) st->note("[shell notice] " + p.lastNotice());
            p.key(UiKey::Enter);
        } else if (T::campaignSaveModal(*b) || b->overlayOpen()) {
            return true;  // the battle ended
        } else if (b->turnModalOpen()) {
            if (st) st->note(T::turnModalText(*b));
            ++gHuman.orderModals;
            p.key(UiKey::Enter);
            if (b->modalOkFlashing()) p.screens->update(p.ctx, 1.0);
        } else if (T::boardExitModalOpen(*b)) {
            ++gHuman.confirms;
            p.key(UiKey::Escape);  // No: keep the unit on the board
        } else if (T::stackChoiceModalOpen(*b) || T::chargeModalOpen(*b) || b->artilleryWithdrawalModalOpen() || T::indirectFireModalOpen(*b) ||
                   T::flankWarningModalOpen(*b) || T::rallyModalOpen(*b) || T::withdrawalModal(*b) ||
                   T::confirmModalOpen(*b)) {
            ++gHuman.confirms;
            p.key(UiKey::Enter);  // Yes / the right-hand answer
        } else if (b->resupplyModalOpen()) {
            if (b->resupplyOkFlashing()) p.screens->update(p.ctx, 1.0);  // the OK's flash (#280)
            else p.key(UiKey::Enter);
        } else if (b->moveAnimating() || b->shellAnimating()) {
            // The shot and impact finish before the next prompt or order (#308, #177).
            p.screens->update(p.ctx, 1000.0);
        } else {
            return true;
        }
    }
    return false;
}

enum class Orders { kDone, kPaused, kStuck, kBattleEnd };

// One pass over the human side's units. With `pauseAfter` >= 0, stops after that many orders took.
Orders humanOrders(Proc& p, BattleStats* st, int pauseAfter) {
    BattleScreen* b = p.battle();
    const int side = b->model().state.currentSide;
    int took = 0;
    for (size_t i = 0; i < b->model().state.units.size(); ++i) {
        const BattleState& s = b->model().state;
        const BattleUnit& u = s.units[i];
        if (u.side != side || !BattleState::occupiesBoard(u)) continue;
        if (!b->aiSelectUnit(int(i))) continue;
        bool ordered = false;
        if (const auto* range = b->devAttackRangePtr(); range && !range->empty()) {
            const int target = *std::min_element(range->begin(), range->end());
            const AttackResult r = b->devIssueAttack(p.ctx, target / 100, target % 100);
            ++(r.ok ? gHuman.attacks : gHuman.attacksRefused);
            ordered = true;
        } else if (const auto* reach = b->devMoveRangePtr(); reach && !reach->empty()) {
            int nearestEnemy = -1, best = -1, bestDist = 1 << 30;
            for (const BattleUnit& e : s.units)
                if (e.side != side && BattleState::occupiesBoard(e) &&
                    (nearestEnemy < 0 || hexDistance(u.hexId, e.hexId) < hexDistance(u.hexId, nearestEnemy)))
                    nearestEnemy = e.hexId;
            if (nearestEnemy >= 0) {
                const int here = hexDistance(u.hexId, nearestEnemy);
                for (const auto& [hex, cost] : *reach) {
                    const int d = hexDistance(hex, nearestEnemy);
                    if (d < here && (d < bestDist || (d == bestDist && hex < best))) {
                        bestDist = d;
                        best = hex;
                    }
                }
            }
            if (best >= 0) {
                if (b->devIssueMove(best / 100, best % 100).ok) ++gHuman.moves;
                ordered = true;
            }
        }
        if (!ordered) continue;
        if (!drainOrderModals(p, st)) return Orders::kStuck;
        b = p.battle();
        if (!b) return Orders::kStuck;
        if (BattleScreenTestApi::campaignSaveModal(*b) || b->overlayOpen()) return Orders::kBattleEnd;
        if (b->model().state.currentSide != side) return Orders::kDone;
        if (pauseAfter >= 0 && ++took >= pauseAfter) return Orders::kPaused;
    }
    return Orders::kDone;
}

// Plays the current half to its end (the next half's start settled), to the battle end (the 651
// prompt), or, with `pauseAfterUpdates` >= 0, to a pause mid AI half with nothing open.
Half playHalf(Proc& p, BattleStats* st, int pauseAfterUpdates = -1, int pauseAfterOrders = -1) {
    BattleScreen* b = p.battle();
    if (!b) return Half::kStuck;
    const int side0 = b->model().state.currentSide, turn0 = b->model().state.turn;
    const bool ai = b->aiControlled(side0);
    const Clock::time_point t = Clock::now();
    int modalsThisHalf = 0, updates = 0, endTurnTries = 0, confirms = 0;
    bool triedUpdate = false, humanDone = g->mode != "active";
    Half result = Half::kStuck;
    std::string stuck = "the guard ran out";
    for (int iter = 0; iter < 400000; ++iter) {
        p.apply();
        b = p.battle();
        if (!b) {
            stuck = "the shell left the battle screen";
            break;
        }
        if (p.screens->noticeOpen()) {
            if (st) st->note("[shell notice] " + p.lastNotice());
            ++modalsThisHalf;
            p.key(UiKey::Enter);
            continue;
        }
        if (BattleScreenTestApi::campaignSaveModal(*b)) {
            result = Half::kBattleEnd;
            break;
        }
        if (b->overlayOpen()) {
            stuck = "an overlay opened";
            break;
        }
        const BattleState& s = b->model().state;
        if (s.currentSide != side0 || s.turn != turn0) {
            if (!settleHalfStart(p, st)) {
                stuck = "the next half's opening modals never ran out";
                break;
            }
            result = Half::kEnded;
            break;
        }
        if (b->turnModalOpen()) {
            if (ai && !g->enterFirst() && !triedUpdate) {  // a frame for the driver to clear its own modal
                triedUpdate = true;
                p.screens->update(p.ctx, 1000.0);
                ++updates;
                continue;
            }
            triedUpdate = false;
            if (st) st->note(BattleScreenTestApi::turnModalText(*b));
            if (++modalsThisHalf > 20000) {
                stuck = "more than 20000 modals in one half";
                break;
            }
            p.key(UiKey::Enter);
            if (b->modalOkFlashing()) p.screens->update(p.ctx, 1.0);
            continue;
        }
        triedUpdate = false;
        if (b->resupplyModalOpen()) {
            if (b->resupplyOkFlashing()) p.screens->update(p.ctx, 1.0);  // the OK's flash (#280)
            else p.key(UiKey::Enter);
            continue;
        }
        using T = BattleScreenTestApi;
        if (T::confirmModalOpen(*b) || T::stackChoiceModalOpen(*b) || T::rallyModalOpen(*b) || T::chargeModalOpen(*b) ||
            b->artilleryWithdrawalModalOpen() || T::indirectFireModalOpen(*b) || T::boardExitModalOpen(*b) || T::flankWarningModalOpen(*b) || T::withdrawalModal(*b)) {
            if (confirms == 0) SAY("NOTE: a confirm modal opened with no order given: " << describeBlock(p));
            if (++confirms > 200) {
                stuck = "a confirm modal keeps reopening";
                break;
            }
            p.key(UiKey::Enter);
            continue;
        }
        if (ai) {
            if (pauseAfterUpdates >= 0 && updates >= pauseAfterUpdates && !b->moveAnimating() && !b->shellAnimating()) {
                result = Half::kPaused;
                break;
            }
            p.screens->update(p.ctx, 1000.0);
            ++updates;
            continue;
        }
        if (!humanDone) {
            const Orders o = humanOrders(p, st, pauseAfterOrders);
            if (o == Orders::kPaused) {
                result = Half::kPaused;
                break;
            }
            if (o == Orders::kStuck) {
                stuck = "a modal raised by a human order never cleared";
                break;
            }
            humanDone = true;
            continue;
        }
        if (endTurnTries >= 9) {
            stuck = "End Turn never took";
            break;
        }
        pressEndTurn(p, (turn0 + side0 + endTurnTries) % 3);
        ++endTurnTries;
    }
    const double dt = since(t);
    if (st) {
        st->wall += dt;
        if (ai && dt > st->aiMax) {
            st->aiMax = dt;
            st->aiMaxWhere = "turn " + std::to_string(turn0) + " side " + std::to_string(side0);
        }
        if (!ai) st->humanMax = std::max(st->humanMax, dt);
        if (ai && dt > 20) {
            ++st->slowHalves;
            SAY("SLOW: an AI half took " << dt << " s (turn " << turn0 << " side " << side0 << ", " << updates
                                         << " ticks, " << modalsThisHalf << " modals)");
        }
        if (modalsThisHalf > st->maxModalsHalf) {
            st->maxModalsHalf = modalsThisHalf;
            st->maxModalsWhere = "turn " + std::to_string(turn0) + " side " + std::to_string(side0);
        }
    }
    if (result == Half::kStuck)
        DEFECT("stuck in turn " << turn0 << " side " << side0 << (ai ? " (AI)" : " (human)") << ": " << stuck << "; "
                                << describeBlock(p));
    return result;
}

// --- saves and loads through the UI -----------------------------------------------------------------

// The panel opens on the battle's current save name; a player clears it to give a new one.
void typeName(Proc& p, const std::string& name) {
    for (int i = 0; i < 12; ++i) p.key(UiKey::Backspace);
    for (char c : name) p.ev(UiEvent::text(c));
}

// The save panel is open: types the name, clicks Save, reports the file.
std::optional<fs::path> writeFromPanel(Proc& p, const std::string& name) {
    typeName(p, name);
    if (BattleScreen* b = p.battle())
        if (auto* panel = dynamic_cast<LoadSaveShellScreen*>(BattleScreenTestApi::overlayForTest(*b)); panel && panel->nameText() != name)
            SAY("NOTE: the save panel's name field reads '" << panel->nameText() << "' after typing '" << name << "'");
    const Clock::time_point t = Clock::now();
    p.click(LoadSaveShellScreen::buttonRect(kLoadButton));
    const double dt = since(t);
    if (p.screens->noticeOpen()) {
        DEFECT("the save '" << name << "' raised a notice: " << oneLine(p.lastNotice()));
        p.key(UiKey::Enter);
    }
    const fs::path file = p.ctx.userSaveDir / (name + ".sav");
    if (!fs::exists(file)) {
        DEFECT("the save '" << name << "' wrote no file at " << file.string() << "; " << describeBlock(p));
        return std::nullopt;
    }
    SAY("  save " << file.string() << ": " << fs::file_size(file) / 1024 << " KiB, write " << int(dt * 1000) << " ms");
    return file;
}

// #249, #246: the HUD buttons are refused on computer halves except side 0 in autoplay.
bool expectPanelRefusal(const BattleState& s) {
    return s.aiControlled[s.currentSide] && !(s.currentSide == 0 && s.aiControlled[1]);
}

// Clicks the battle menu's entry for `command` (showing the bar first). False when the bar or the
// entry is not there.
bool menuCommand(Proc& p, int command) {
    BattleScreen* b = p.battle();
    if (!b) return false;
    if (!b->menuBar().barVisible()) {
        // Exercise the entries as if the player had left the bar open before the computer took over.
        if (expectPanelRefusal(b->model().state)) b->devShowMenuBar();
        else p.hudButton(BattleHud::kMenuButtonIndex, b->model().state.currentSide);
    }
    if (!b->menuBar().barVisible()) return false;
    const auto& cols = b->menuBar().columns();
    for (int c = 0; c < int(cols.size()); ++c)
        for (int e = 0; e < int(cols[size_t(c)].entries.size()); ++e)
            if (cols[size_t(c)].entries[size_t(e)].command == command) {
                p.down(b->menuBar().headerRect(c));
                p.down(b->menuBar().entryRect(c, e));
                return true;
            }
    return false;
}

// #243: the menu may already be visible. Avoid advancing a frame to open it on the AI's half.
bool checkAiSaveRefused(Proc& p) {
    BattleScreen* b = p.battle();
    if (!b->menuBar().barVisible()) b->devShowMenuBar();
    if (!menuCommand(p, menu_cmd::kSaveAs) || b->overlayOpen() || p.screens->noticeOpen()) {
        DEFECT("expected a silent refusal of Save As on a computer half: " << describeBlock(p));
        return false;
    }
    SAY("  Save As refused on the computer half");
    return true;
}

// Both seats computer-controlled: a test-only checkpoint before the first order of a half.
std::optional<fs::path> autoplayCheckpoint(Proc& p, const std::string& name) {
    auto save = BattleScreenTestApi::snapshotForSaveForTest(*p.battle(), p.ctx);
    const fs::path path = p.ctx.userSaveDir / (name + ".sav");
    if (save) {
        save->displayName = name;
        if (writeSaveFile(path, *save)) return path;
    }
    DEFECT("could not write autoplay checkpoint " << name);
    return std::nullopt;
}

// File > Save Game over the battle's current save name (no panel): the quick save.
std::optional<fs::path> quickSave(Proc& p) {
    BattleScreen* b = p.battle();
    const std::string name = BattleScreenTestApi::currentSaveNameForTest(*b);
    const fs::path file = p.ctx.userSaveDir / (name + ".sav");
    const auto before = fs::exists(file) ? fs::last_write_time(file) : fs::file_time_type{};
    const Clock::time_point t = Clock::now();
    if (!menuCommand(p, menu_cmd::kSaveGame) || b->overlayOpen() || p.screens->noticeOpen()) {
        DEFECT("File > Save Game (quick save over '" << name << "') did not save silently: " << describeBlock(p));
        if (p.screens->noticeOpen()) p.key(UiKey::Enter);
        if (b->overlayOpen()) p.key(UiKey::Escape);
        return std::nullopt;
    }
    if (!fs::exists(file) || fs::last_write_time(file) == before) {
        DEFECT("File > Save Game did not rewrite " << file.string());
        return std::nullopt;
    }
    SAY("  quick save over " << file.string() << ": " << fs::file_size(file) / 1024 << " KiB, " << int(since(t) * 1000) << " ms");
    return file;
}

// File > Save As from the battle, as a player would.
std::optional<fs::path> saveViaMenu(Proc& p, const std::string& name) {
    BattleScreen* b = p.battle();
    if (!menuCommand(p, menu_cmd::kSaveAs)) {
        DEFECT("the menu bar did not open for Save As: " << describeBlock(p));
        return std::nullopt;
    }
    if (!dynamic_cast<LoadSaveShellScreen*>(BattleScreenTestApi::overlayForTest(*b))) {
        DEFECT("Save As did not open the save panel: " << describeBlock(p));
        if (p.screens->noticeOpen()) p.key(UiKey::Enter);
        return std::nullopt;
    }
    std::optional<fs::path> file = writeFromPanel(p, name);
    if (b->overlayOpen()) {
        DEFECT("the save panel stayed open after the save: " << describeBlock(p));
        p.key(UiKey::Escape);
    }
    return file;
}

bool selectAndLoad(Proc& p, LoadSaveShellScreen& load, const fs::path& file);

// The main menu's LOAD SAVED GAME in `p`, of `file` copied into its (otherwise empty) save directory.
bool loadThroughMenu(Proc& p, const fs::path& file) {
    const fs::path local = p.ctx.userSaveDir / file.filename();
    if (local != file) fs::copy_file(file, local, fs::copy_options::overwrite_existing);
    p.screens->requestPhase(GamePhase::MainMenu);
    p.apply();
    p.click(MainMenuScreen::buttonRect(kBtnLoadSavedGame));
    p.apply();
    auto* load = dynamic_cast<LoadSaveShellScreen*>(p.screens->current());
    if (!load) {
        DEFECT("the main menu's LOAD did not open the load screen (phase " << p.phase() << ")");
        return false;
    }
    return selectAndLoad(p, *load, file);
}

// File > Load Game from inside a battle in progress (the abort confirm, then the load panel).
bool loadInBattle(Proc& p, const fs::path& file) {
    const fs::path local = p.ctx.userSaveDir / file.filename();
    if (local != file) fs::copy_file(file, local, fs::copy_options::overwrite_existing);
    BattleScreen* b = p.battle();
    if (!menuCommand(p, menu_cmd::kLoadGame) || !BattleScreenTestApi::confirmModalOpen(*b)) {
        DEFECT("File > Load Game did not raise the abort confirm: " << describeBlock(p));
        return false;
    }
    p.key(UiKey::Enter);  // Yes
    auto* load = dynamic_cast<LoadSaveShellScreen*>(BattleScreenTestApi::overlayForTest(*b));
    if (!load) {
        DEFECT("the abort confirm's Yes did not open the load panel: " << describeBlock(p));
        return false;
    }
    return selectAndLoad(p, *load, file);
}

bool selectAndLoad(Proc& p, LoadSaveShellScreen& loadRef, const fs::path& file) {
    LoadSaveShellScreen* load = &loadRef;
    const std::string stem = file.stem().string();
    const auto& names = load->saves();
    const auto it = std::find(names.begin(), names.end(), stem);
    if (it == names.end()) {
        DEFECT("the load screen does not list " << stem << " (" << names.size() << " saves)");
        return false;
    }
    const Rect well = LoadSaveShellScreen::wellRect();
    for (long i = 0; i <= it - names.begin(); ++i) p.key(UiKey::Down);
    if (load->nameText() != stem) {  // the keyboard did not select it: click the first row
        p.ev(UiEvent::mouseDown(well.x + WoodListSkin::kContentLeft + 4, well.y + WoodListSkin::kContentTop + 4));
    }
    if (load->nameText() != stem) {
        DEFECT("could not select " << stem << " on the load screen (name field '" << load->nameText() << "')");
        return false;
    }
    const Clock::time_point t = Clock::now();
    p.click(LoadSaveShellScreen::buttonRect(kLoadButton));
    if (p.screens->noticeOpen()) {
        DEFECT("loading " << file.string() << " was refused: " << oneLine(p.lastNotice()));
        p.key(UiKey::Enter);
        return false;
    }
    p.apply();
    SAY("  load " << file.filename().string() << " into " << p.label << ": " << int(since(t) * 1000) << " ms");
    if (!p.battle()) {
        DEFECT("loading " << file.string() << " did not reach the battle screen (phase " << p.phase() << ")");
        return false;
    }
    return true;
}

// The last Armory purchases, as the battle in `p` holds them.
void checkPurchases(Proc& p, const std::string& where) {
    if (g->purchases.empty() || !p.ctx.campaign) return;
    BattleScreen* b = p.battle();
    const Roster* roster = b ? &b->model().set.roster : nullptr;
    if (auto* br = dynamic_cast<BriefingScreen*>(p.screens->current())) roster = &br->model().set.roster;
    for (const Soak::Purchase& pu : g->purchases) {
        const auto& orgs = p.ctx.campaign->army.orgs;
        const bool inArmy = pu.orgIdx < int(orgs.size()) && orgs[size_t(pu.orgIdx)].id == pu.orgId &&
                            orgs[size_t(pu.orgIdx)].weaponId == pu.after;
        bool inRoster = true, anyUnit = false, unitsOk = true;
        if (roster) {
            inRoster = pu.orgIdx < int(roster->orgs.size()) && roster->orgs[size_t(pu.orgIdx)].id == pu.orgId &&
                       roster->orgs[size_t(pu.orgIdx)].weaponId == pu.after;
            for (const UnitRecord& u : roster->units)
                if (u.orgNodeId == pu.orgId) {
                    anyUnit = true;
                    if (u.weaponId != pu.after) unitsOk = false;
                }
        }
        if (inArmy && inRoster && unitsOk)
            SAY("  purchase kept (" << where << "): org " << pu.orgId << " weapon " << pu.before << " -> " << pu.after
                                    << (anyUnit ? ", on its unit" : ", org has no unit in this battle"));
        else
            DEFECT("the Armory purchase is gone (" << where << "): org idx " << pu.orgIdx << " id " << pu.orgId
                                                   << " bought weapon " << pu.after << " (was " << pu.before
                                                   << "); army has it " << inArmy << ", battle roster org has it "
                                                   << inRoster << ", its units have it " << unitsOk);
    }
}

// Opens and closes what a player can open mid-battle (the Command Tent, its casualty report, its
// objectives report and its view-only Armory, where a purchase is refused), and checks that each
// closes and that the battle is untouched.
void overlayTour(Proc& p) {
    BattleScreen* b = p.battle();
    const BattleState before = b->model().state;
    using T = BattleScreenTestApi;
    const auto is = [&](const char* what, bool ok) {
        if (!ok) DEFECT("overlay tour: expected " << what << "; " << describeBlock(p));
        return ok;
    };
    const auto tent = [&] { return dynamic_cast<CommandTentScreen*>(T::overlayForTest(*b)) != nullptr; };
    if (!is("a Command Tent menu item", menuCommand(p, menu_cmd::kCommandTent))) return;
    // #246: the menu requires the picked side's half. In autoplay only side 0 passes
    // the additional panel gate, even when the player picked side 1.
    const int side = before.currentSide;
    if (side != before.viewerSide() || expectPanelRefusal(before)) {
        is("silent refusal of the Command Tent", !b->overlayOpen() && !p.screens->noticeOpen());
        is("an unchanged battle after refusal", b->model().state == before);
        return;
    }
    if (!is("the Command Tent after its menu item", tent())) return;
    p.renderOnce();
    p.click(before.currentSide ? Rect{459, 237, 1, 1} : Rect{364, 166, 1, 1});  // Casualty mask
    if (is("the casualty report from the tent", dynamic_cast<ReportScreen*>(T::overlayForTest(*b)) != nullptr)) {
        p.renderOnce();
        p.key(UiKey::Enter);
        is("the tent after the casualty report", tent());
    }
    if (tent()) {
        p.click(before.currentSide ? Rect{282, 212, 1, 1} : Rect{235, 201, 1, 1});  // Objectives mask
        if (is("the objectives report from the tent", dynamic_cast<BriefingScreen*>(T::overlayForTest(*b)) != nullptr)) {
            p.renderOnce();
            p.key(UiKey::Enter);
            if (!tent()) p.key(UiKey::Escape);
            is("the tent after the objectives report", tent());
        }
    }
    if (tent()) {
        p.click(before.currentSide ? Rect{9, 242, 1, 1} : Rect{546, 192, 1, 1});  // Armory mask
        auto* armory = dynamic_cast<ArmoryScreen*>(T::overlayForTest(*b));
        if (is("the view-only Armory from the tent", armory != nullptr)) {
            if (armory->tipsOpen()) p.key(UiKey::Enter);
            p.ev(UiEvent::mouseMove(320, 200));
            p.renderOnce();
            const Rect card{24, 18, 180, 67}, buy{509, 367, 62, 58};  // card 0 and the purchase control
            p.ev(UiEvent::mouseDown(card.x + 2, card.y + 2));
            p.ev(UiEvent::mouseUp(card.x + 2, card.y + 2));
            p.ev(UiEvent::mouseDown(buy.x + 2, buy.y + 2));
            p.ev(UiEvent::mouseUp(buy.x + 2, buy.y + 2));
            if (p.screens->noticeOpen()) p.key(UiKey::Enter);  // 681: no purchases mid-battle
            p.key(UiKey::Enter);                               // done: the flash, then back
            p.screens->update(p.ctx, 0.2);
            is("the tent after the Armory's done", tent());
        }
    }
    for (int i = 0; i < 6 && b->overlayOpen(); ++i) {
        if (p.screens->noticeOpen()) p.key(UiKey::Enter);
        p.key(UiKey::Escape);
    }
    is("the battle after the tour", !b->overlayOpen() && !p.screens->noticeOpen());
    if (!(b->model().state == before))
        DEFECT("overlay tour: opening the tent, the reports and the Armory changed the battle" << diffStates(before, b->model().state));
}

// Saves from `live`, loads into a fresh context, compares, and makes the loaded context the live one
// (the saver becomes the lockstep shadow). False when the save or the load failed.
//
// With `variant` (the mid-battle point): the save is the quick save when the battle has a save name,
// and the load goes into the veteran, a context left mid-way through an earlier battle, by its own
// File > Load Game. That is the player who reloads without quitting.
std::unique_ptr<Proc> gVeteran;

bool fork(std::unique_ptr<Proc>& live, std::unique_ptr<Proc>& shadow, const std::string& name, bool variant = false) {
    const bool autoplay = live->battle()->aiControlled(live->battle()->model().state.currentSide);
    if (autoplay && !checkAiSaveRefused(*live)) return false;
    if (variant && g->tour) overlayTour(*live);
    const BattleState before = live->battle()->model().state;
    const bool quick = variant && !BattleScreenTestApi::currentSaveNameForTest(*live->battle()).empty();
    const auto file = autoplay ? autoplayCheckpoint(*live, name)
                               : quick ? quickSave(*live) : saveViaMenu(*live, name);
    if (!file) return false;
    if (!(live->battle()->model().state == before))
        DEFECT("saving '" << name << "' changed the live battle" << diffStates(before, live->battle()->model().state));
    std::unique_ptr<Proc> fresh;
    try {
        BattleScreen* vb = gVeteran ? gVeteran->battle() : nullptr;
        if (variant && g->inPlace && vb && !vb->overlayOpen() && !vb->turnModalOpen() && !gVeteran->screens->noticeOpen() &&
            !BattleScreenTestApi::campaignSaveModal(*vb)) {
            SAY("  loading into " << gVeteran->label << ", a used context in battle "
                                  << (gVeteran->ctx.campaign ? gVeteran->ctx.campaign->battleNum + 1 : 0) << " ("
                                  << vb->model().set.manifestPath.stem().string() << ") turn " << vb->model().state.turn
                                  << ", by its File > Load Game");
            fresh = std::move(gVeteran);
            if (!loadInBattle(*fresh, *file)) return false;
        } else {
            fresh = std::make_unique<Proc>();
            if (!loadThroughMenu(*fresh, *file)) return false;
        }
    } catch (const std::exception& e) {
        DEFECT("loading " << file->string() << " threw: " << e.what());
        return false;
    }
    if (shadow && shadow->battle()) gVeteran = std::move(shadow);  // the outgoing saver, mid-battle
    // The unsaved shadow needs the same load-time ordering as the fresh game
    // before the lockstep comparison. Saving itself must leave it alone (above).
    BattleScreenTestApi::modelForTest(*live->battle()).state.sortStacksByRoster();
    compareBattle(*live, *fresh, "right after loading " + name);
    checkPurchases(*fresh, "after loading " + name);
    shadow = std::move(live);
    live = std::move(fresh);
    // SOAK_SELFTEST=1: perturb the loaded battle once, to show the lockstep compare catches it.
    if (static bool done = false; !done && envOr("SOAK_SELFTEST", "") == "1") {
        done = true;
        BattleScreenTestApi::modelForTest(*live->battle()).state.supplyPool[0] += 1;
        SAY("SELFTEST: side 0's supply pool raised by 1 in the loaded battle; a DEFECT should follow");
    }
    return true;
}

enum class BattleEnd { kAtPrompt, kBudget, kStuck };

BattleEnd playBattle(std::unique_ptr<Proc>& live, BattleStats& st) {
    std::unique_ptr<Proc> shadow;
    BattleScreen* b = live->battle();
    const int total = battleTurnCount(live->ctx.paths, b->model().set.info);
    const int n = live->ctx.campaign ? live->ctx.campaign->battleNum : 0;
    bool firstDone = !g->saves.count("first"), midDone = !g->saves.count("mid"), midAiDone = !g->saves.count("midai");
    const auto lockstep = [&](Half r, Half r2, const std::string& where) {
        if (!shadow) return;
        if (r != r2) {
            DEFECT(where << ": the saved-from and loaded battles ended the half differently (" << int(r2) << " <> "
                         << int(r) << ")");
            shadow.reset();
        } else if (r != Half::kStuck && !compareBattle(*shadow, *live, where)) {
            shadow.reset();  // one report per fork
        }
    };
    for (;;) {
        settleHalfStart(*live, &st);
        if (shadow) settleHalfStart(*shadow, nullptr);
        b = live->battle();
        if (!b) {
            DEFECT("the battle screen is gone: " << describeBlock(*live));
            return BattleEnd::kStuck;
        }
        if (BattleScreenTestApi::campaignSaveModal(*b)) return BattleEnd::kAtPrompt;
        const BattleState& s = b->model().state;
        const int turn = s.turn, side = s.currentSide;
        const bool clean = !b->turnModalOpen() && !b->resupplyModalOpen() && !b->overlayOpen() &&
                           !live->screens->noticeOpen() && (g->enterFirst() || !b->aiControlled(side));
        std::string why;
        if (clean) {
            if (!firstDone && st.halves >= 1) {
                why = "FIRST";
                firstDone = true;
            } else if (!midDone && g->mode != "active" && turn >= std::max(2, (total + 1) / 2)) {
                why = "MID";
                midDone = true;
            } else if (g->overBudget()) {
                why = "CKPT";
            }
        }
        if (!why.empty()) {
            // The name field holds 8 characters: B<battle><F|M|C><turn>.
            const std::string name = "B" + std::to_string(n + 1) + why.substr(0, 1) + std::to_string(turn);
            SAY(" save point " << name << " (turn " << turn << "/" << total << ", side " << side << ")");
            const bool forked = fork(live, shadow, name, /*variant=*/why == "MID");
            if (why == "CKPT" && forked) {
                SAY("RESUME " << (live->ctx.userSaveDir / (name + ".sav")).string());
                return BattleEnd::kBudget;
            }
            b = live->battle();
        }
        const std::string where = "battle " + std::to_string(n + 1) + " turn " + std::to_string(turn) + " side " +
                                  std::to_string(side) + " end of half";
        const bool aiHalf = b->aiControlled(side);
        const int pause = (!midAiDone && st.halves >= 2 && aiHalf) ? 3 : -1;
        // active mode: the mid-battle save is made part-way through the human's own orders.
        const int pauseOrders =
            (!midDone && g->mode == "active" && !aiHalf && turn >= std::max(2, (total + 1) / 2)) ? 4 : -1;
        Half r = playHalf(*live, &st, pause, pauseOrders);
        Half r2 = shadow ? playHalf(*shadow, nullptr, pause, pauseOrders) : r;
        if (r == Half::kPaused) {
            (aiHalf ? midAiDone : midDone) = true;
            lockstep(r, r2, where + " (paused mid half)");
            const std::string name = "B" + std::to_string(n + 1) + (aiHalf ? "A" : "H") + std::to_string(turn);
            SAY(" save point " << name << " (mid " << (aiHalf ? "AI" : "human") << " half, turn " << turn << "/" << total
                               << ", side " << side << ")");
            if (aiHalf) checkAiSaveRefused(*live);
            else fork(live, shadow, name, /*variant=*/true);
            r = playHalf(*live, &st);
            r2 = shadow ? playHalf(*shadow, nullptr) : r;
        }
        lockstep(r, r2, where);
        ++st.halves;
        if (r == Half::kStuck) return BattleEnd::kStuck;
        if (BattleScreen* now = live->battle(); now && !now->model().state.hasValidUnitIndex())
            DEFECT(where << ": the hex index is invalid");
        if (g->render) live->renderOnce();
        if (r == Half::kBattleEnd) return BattleEnd::kAtPrompt;
    }
}

void reportBattle(Proc& p, const BattleStats& st, const std::string& stem, double wall) {
    BattleScreen* b = p.battle();
    std::ostringstream o;
    o << " battle end " << stem << ": " << st.halves << " halves, wall " << wall << " s (live pump " << st.wall
      << " s), slowest AI half " << st.aiMax << " s (" << st.aiMaxWhere << "), AI halves over 20 s: " << st.slowHalves;
    if (b) {
        const BattleState& s = b->model().state;
        o << "; turn " << s.turn << ", vp " << s.vpAccrued[0] << "/" << s.vpAccrued[1] << ", killed "
          << s.losses.killed[0] << "/" << s.losses.killed[1];
        if (b->endGrade()) o << ", grade " << b->endGrade()->label << " (tier " << b->endGrade()->tier << ")";
    }
    SAY(o.str());
    int totalModals = 0;
    std::vector<std::pair<int, std::string>> top;
    for (const auto& [k, v] : st.modals) {
        totalModals += v;
        top.push_back({v, k});
    }
    std::sort(top.rbegin(), top.rend());
    std::ostringstream m;
    m << "  modals dismissed: " << totalModals << "; most in one half " << st.maxModalsHalf << " (" << st.maxModalsWhere
      << "); longest run of one text " << st.maxRun << " (\"" << st.maxRunText << "\"); top:";
    for (size_t i = 0; i < std::min<size_t>(5, top.size()); ++i) m << " " << top[i].first << "x \"" << top[i].second << "\"";
    SAY(m.str());
    if (g->mode == "active")
        SAY("  human orders so far: " << gHuman.attacks << " attacks, " << gHuman.attacksRefused << " refused, "
                                      << gHuman.moves << " moves, " << gHuman.confirms << " confirm prompts answered, "
                                      << gHuman.orderModals << " result/notice modals");
}

// --- the interlude ----------------------------------------------------------------------------------

const Rect kHospitalDone{590, 439, 42, 19};

Rect armoryRow(int id) {
    for (const ArmoryScreen::ClickRow& r : ArmoryScreen::clickRows())
        if (r.id == id) return r.rect;
    return {};
}
void armoryClick(Proc& p, int id) {
    const Rect r = armoryRow(id);
    p.ev(UiEvent::mouseDown(r.x + 2, r.y + 2));
    p.ev(UiEvent::mouseUp(r.x + 2, r.y + 2));
}

struct InterludeOut {
    std::string kind = "fail";  // next | end | fail
    bool sawArmory = false, sawChoice = false;
    CampaignArmy armyAtArmory, armyAtBriefing;
    std::vector<LeaderDelta> leaderDeltas;
    std::vector<OrgDelta> orgDeltas;
    int moneyAtArmory = 0, moneyAfter = 0;
    std::vector<Soak::Purchase> purchases;
    std::string picked, stem;
    int battleNum = -1;
    BattleState briefingState;
    std::vector<CampaignBattleRecord> history;
    std::array<int, 2> killed{}, wounded{}, vp{};
    double tResult = 0, tHospital = 0, tArmoryDone = 0, wall = 0;
};

// Buys the first affordable card that is not the brigade's current weapon, stepping down the brigade
// list when a brigade has none.
void buyInArmory(Proc& p, ArmoryScreen& a, InterludeOut& out) {
    CampaignRun& run = *p.ctx.campaign;
    const auto money = [&] { return run.endedBattle ? run.endedBattle->state.losses.weaponCostCaptured[size_t(run.side)] : 0; };
    out.moneyAtArmory = money();
    for (int attempt = 0; attempt < 12 && out.purchases.empty(); ++attempt) {
        p.renderOnce();  // the view's tables follow a paint
        const ArmoryView& v = a.view();
        if (v.brigadeOrg >= 0 && v.weapons && v.brigadeOrg < int(run.army.orgs.size())) {
            const int org = v.brigadeOrg;
            const OrgRecord& brigade = run.army.orgs[size_t(org)];
            const int current = armoryCurrentWeapon(brigade, *v.weapons);
            // A card that costs money first (an upgrade); on later attempts a refund will do.
            for (int i = 0; i < 12 && v.page + i < int(v.cards.size()); ++i) {
                const int w = v.cards[size_t(v.page + i)];
                if (w == current) continue;
                const int trade = armoryTradeIn(brigade, w, *v.weapons);
                if (money() + trade < 0 || (trade >= 0 && attempt < 6)) continue;
                Soak::Purchase pu{org, brigade.id, brigade.weaponId, 0};
                const int moneyBefore = money();
                armoryClick(p, 0x12 + i);
                armoryClick(p, 10);
                if (p.screens->noticeOpen()) {
                    SAY("  NOTE: the Armory refused a purchase the soak judged affordable: " << oneLine(p.lastNotice()));
                    p.key(UiKey::Enter);
                    continue;
                }
                p.screens->update(p.ctx, 0.13);  // the flash, then the purchase
                pu.after = run.army.orgs[size_t(org)].weaponId;
                if (pu.after == pu.before) {
                    DEFECT("an Armory purchase changed nothing: org " << pu.orgId << " card " << i << " weapon " << w
                                                                      << ", trade-in " << trade << ", money " << moneyBefore);
                } else {
                    SAY("  Armory: bought weapon id " << pu.after << " (was " << pu.before << ") for org " << pu.orgId
                                                      << " (idx " << org << ", " << brigade.f9 << " f9); trade-in " << trade
                                                      << ", money " << moneyBefore << " -> " << money());
                    out.purchases.push_back(pu);
                }
                break;
            }
        }
        if (out.purchases.empty()) {  // the next brigade: hold the brigade stepper's down arrow for one step
            p.ev(UiEvent::mouseDown(205 + 4, 371 + 48));
            p.screens->update(p.ctx, 0.25);
            p.ev(UiEvent::mouseUp(205 + 4, 371 + 48));
            p.ev(UiEvent::mouseMove(320, 200));
        }
    }
    if (out.purchases.empty()) SAY("  Armory: nothing affordable found (money " << money() << ")");
    out.moneyAfter = money();
}

// From the result screen: its two clicks, then whatever follows, to the next briefing or the campaign
// end screen.
void interlude(Proc& p, InterludeOut& out, bool buy) {
    const Clock::time_point t0 = Clock::now();
    BattleScreen* b = p.battle();
    if (!b || !dynamic_cast<ReportScreen*>(BattleScreenTestApi::overlayForTest(*b))) {
        DEFECT("the interlude did not start at the result screen: " << describeBlock(p));
        return;
    }
    Clock::time_point t = Clock::now();
    p.ev(UiEvent::mouseDown(320, 240));
    p.ev(UiEvent::mouseDown(320, 240));
    p.apply();
    out.tResult = since(t);
    for (int guard = 0; guard < 12; ++guard) {
        if (p.screens->noticeOpen()) {
            DEFECT("a notice during the interlude (phase " << p.phase() << "): " << oneLine(p.lastNotice()));
            p.key(UiKey::Enter);
            p.apply();
            continue;
        }
        Screen* cur = p.screens->current();
        if (dynamic_cast<HospitalReportScreen*>(cur)) {
            p.renderOnce();
            t = Clock::now();
            p.click(kHospitalDone);
            p.apply();
            out.tHospital = since(t);
        } else if (auto* sel = dynamic_cast<CampaignSelectScreen*>(cur); sel && sel->choiceMode()) {
            out.sawChoice = true;
            p.renderOnce();
            const std::vector<std::string> stems = sel->choiceStems();
            const size_t pick = g->choice == "last" ? stems.size() - 1 : 0;
            for (size_t i = 0; i <= pick; ++i) p.key(UiKey::Down);
            std::string list;
            for (const std::string& s : stems) list += " " + s;
            if (sel->selectedRow() != int(pick))
                DEFECT("the choice screen did not select row " << pick << " (selected " << sel->selectedRow() << ")");
            out.picked = stems.empty() ? "" : stems[pick];
            SAY("  choice:" << list << " -> " << out.picked);
            t = Clock::now();
            p.click(CampaignSelectScreen::buttonRect(kBtnStart));
            p.apply();
            out.tResult += since(t);
        } else if (auto* armory = dynamic_cast<ArmoryScreen*>(cur)) {
            out.sawArmory = true;
            if (armory->tipsOpen()) p.key(UiKey::Enter);
            p.ev(UiEvent::mouseMove(320, 200));
            out.armyAtArmory = withoutRaw(p.ctx.campaign->army);
            out.leaderDeltas = p.ctx.campaign->report.leaderDeltas;
            out.orgDeltas = p.ctx.campaign->report.orgDeltas;
            if (buy) buyInArmory(p, *armory, out);
            p.renderOnce();
            p.key(UiKey::Enter);  // done -> 399
            if (!armory->confirmOpen()) {
                DEFECT("the Armory's done did not raise prompt 399");
                return;
            }
            t = Clock::now();
            p.key(UiKey::Enter);            // Yes -> the flash
            p.screens->update(p.ctx, 0.2);  // the flash ends: the reload
            p.apply();
            out.tArmoryDone = since(t);
        } else if (auto* briefing = dynamic_cast<BriefingScreen*>(cur)) {
            p.renderOnce();
            out.kind = "next";
            out.armyAtBriefing = withoutRaw(p.ctx.campaign->army);
            out.stem = p.ctx.campaign->currentStem;
            out.battleNum = p.ctx.campaign->battleNum;
            out.briefingState = briefing->model().state;
            break;
        } else if (dynamic_cast<CampaignEndScreen*>(cur)) {
            out.kind = "end";
            break;
        } else {
            DEFECT("the interlude landed on phase " << p.phase() << "; last notice: " << oneLine(p.lastNotice()));
            break;
        }
    }
    if (p.ctx.campaign) {
        out.history = p.ctx.campaign->history;
        out.killed = p.ctx.campaign->killed;
        out.wounded = p.ctx.campaign->wounded;
        out.vp = p.ctx.campaign->vp;
    }
    out.wall = since(t0);
    SAY("  interlude (" << p.label << "): " << out.kind << (out.kind == "next" ? " " + out.stem : "") << "; result clicks "
                        << int(out.tResult * 1000) << " ms, hospital done " << int(out.tHospital * 1000)
                        << " ms, Armory done " << int(out.tArmoryDone * 1000) << " ms, total " << out.wall << " s");
    if (out.tResult > 3 || out.tHospital > 3 || out.tArmoryDone > 3)
        SAY("SLOW: an interlude step took over 3 s with no feedback (see the line above)");
}

void compareInterludes(const InterludeOut& a, const InterludeOut& b, const std::string& where) {
    if (a.kind != b.kind || a.stem != b.stem || a.battleNum != b.battleNum || a.picked != b.picked) {
        DEFECT(where << ": the straight and resumed interludes went different ways: " << a.kind << " " << a.stem << " #"
                     << a.battleNum << " <> " << b.kind << " " << b.stem << " #" << b.battleNum);
        return;
    }
    if (a.sawArmory != b.sawArmory) DEFECT(where << ": only one chain saw the Armory");
    if (a.history != b.history || a.killed != b.killed || a.wounded != b.wounded || a.vp != b.vp)
        DEFECT(where << ": the campaign record differs between the straight and the resumed chain: history "
                     << a.history.size() << "/" << b.history.size() << " (equal " << (a.history == b.history)
                     << "), killed " << a.killed[0] << "," << a.killed[1] << "/" << b.killed[0] << "," << b.killed[1]
                     << ", vp " << a.vp[0] << "," << a.vp[1] << "/" << b.vp[0] << "," << b.vp[1]);
    if (!(a.armyAtArmory == b.armyAtArmory))
        DEFECT(where << ": the army at the Armory's entry differs between the straight and the resumed chain: orgs "
                     << a.armyAtArmory.orgs.size() << "/" << b.armyAtArmory.orgs.size() << " (equal "
                     << (a.armyAtArmory.orgs == b.armyAtArmory.orgs) << "), leaders " << a.armyAtArmory.leaders.size()
                     << "/" << b.armyAtArmory.leaders.size() << " (equal "
                     << (a.armyAtArmory.leaders == b.armyAtArmory.leaders) << ")");
    if (a.leaderDeltas != b.leaderDeltas || a.orgDeltas != b.orgDeltas)
        DEFECT(where << ": the growth report differs between the straight and the resumed chain");
    if (a.moneyAtArmory != b.moneyAtArmory || a.moneyAfter != b.moneyAfter)
        DEFECT(where << ": Armory money differs: " << a.moneyAtArmory << "->" << a.moneyAfter << " <> "
                     << b.moneyAtArmory << "->" << b.moneyAfter);
    if (a.kind != "next") return;
    if (!(a.armyAtBriefing == b.armyAtBriefing))
        DEFECT(where << ": the army at the next briefing differs: orgs equal "
                     << (a.armyAtBriefing.orgs == b.armyAtBriefing.orgs) << ", leaders equal "
                     << (a.armyAtBriefing.leaders == b.armyAtBriefing.leaders));
    if (!(a.briefingState == b.briefingState))
        DEFECT(where << ": the next battle's opening state differs" << diffStates(a.briefingState, b.briefingState));
}

// --- campaign start, battle start, campaign end -------------------------------------------------------

bool startCampaign(Proc& p, const std::string& stem, int side) {
    const fs::path cmp = p.ctx.paths.campaignDir() / (stem + ".CMP");
    const CampaignFiles files = loadCampaignFiles(cmp);
    p.screens->requestPhase(GamePhase::MainMenu);
    p.apply();
    p.click(MainMenuScreen::buttonRect(kBtnCampaigns));
    p.apply();
    auto* sel = dynamic_cast<CampaignSelectScreen*>(p.screens->current());
    bool viaUi = false;
    if (sel) {
        const auto& names = sel->rowNames();
        const auto it = std::find(names.begin(), names.end(), files.info.fullName);
        if (it != names.end()) {
            for (long i = 0; i <= it - names.begin(); ++i) p.key(UiKey::Down);
            p.click(side == 0 ? CampaignSelectScreen::flagRectConfederate() : CampaignSelectScreen::flagRectUnion());
            p.click(CampaignSelectScreen::buttonRect(kBtnStart));
            if (p.screens->noticeOpen()) {
                DEFECT("campaign START raised a notice: " << oneLine(p.lastNotice()));
                p.key(UiKey::Enter);
            }
            p.apply();
            viaUi = p.ctx.campaign && p.ctx.campaign->currentStem == firstBattleStem(files.table) &&
                    p.ctx.campaign->side == side;
        }
    }
    if (!viaUi) {
        SAY("NOTE: the select screen did not start " << stem << " ('" << files.info.fullName << "'); using beginCampaign");
        p.ctx.campaign.reset();
        std::string err;
        if (!beginCampaign(p.ctx, cmp, side, &err)) {
            DEFECT("beginCampaign failed: " << err);
            return false;
        }
        p.apply();
    }
    return dynamic_cast<BriefingScreen*>(p.screens->current()) != nullptr;
}

bool startBattle(Proc& p) {
    auto* briefing = dynamic_cast<BriefingScreen*>(p.screens->current());
    if (!briefing) return false;
    const Clock::time_point t = Clock::now();
    p.key(UiKey::Enter);
    if (g->mode == "ai" && p.ctx.pendingBattle) p.ctx.pendingBattle->state.aiControlled = {true, true};
    p.apply();
    BattleScreen* b = p.battle();
    if (!b) {
        DEFECT("the briefing's START did not reach the battle (phase " << p.phase() << "): " << oneLine(p.lastNotice()));
        return false;
    }
    const BattleModel& m = b->model();
    SAY("battle " << (p.ctx.campaign ? p.ctx.campaign->battleNum + 1 : 0) << " "
                  << m.set.manifestPath.stem().string() << " '" << m.set.info.fullName << "': "
                  << battleTurnCount(p.ctx.paths, m.set.info) << " turns, " << m.state.units.size() << " units on board, "
                  << m.state.pendingReinforcements.size() << " pending, " << m.set.roster.orgs.size() << " orgs, "
                  << m.set.roster.leaders.size() << " leaders; enter " << int(since(t) * 1000) << " ms, seats AI "
                  << m.state.aiControlled[0] << "/" << m.state.aiControlled[1] << " (" << p.label << ")");
    return true;
}

// The campaign end screen is up in `p`: dismiss it, then start a campaign again in the same context
// and compare it with the same start in a fresh one.
void campaignEndAndLeakCheck(Proc& p) {
    const CampaignRun& run = *p.ctx.campaign;
    SAY("campaign end: " << run.history.size() << " battles, grade " << campaignGrade(run) << ", killed " << run.killed[0]
                         << "/" << run.killed[1] << ", vp " << run.vp[0] << "/" << run.vp[1]);
    p.renderOnce();
    p.key(UiKey::Enter);
    p.apply();
    if (p.phase() != int(GamePhase::MainMenu)) DEFECT("the campaign end screen led to phase " << p.phase() << ", not the main menu");
    if (p.ctx.campaign) DEFECT("ctx.campaign survives the campaign end");
    if (p.ctx.pendingBattle || p.ctx.pendingRestore)
        DEFECT("a pending slot survives the campaign end: battle " << bool(p.ctx.pendingBattle) << " restore "
                                                                   << bool(p.ctx.pendingRestore));
    if (!p.ctx.pendingSaveName.empty())
        SAY("NOTE: ctx.pendingSaveName is still '" << p.ctx.pendingSaveName << "' after the campaign end");
    Proc fresh;
    g->purchases.clear();
    const bool a = startCampaign(p, g->campaign, g->side), b = startCampaign(fresh, g->campaign, g->side);
    if (!a || !b) {
        DEFECT("a new campaign after the campaign end did not start (used context " << a << ", fresh " << b << ")");
        return;
    }
    CampaignSave ca = campaignSaveOf(*p.ctx.campaign), cb = campaignSaveOf(*fresh.ctx.campaign);
    const bool runEqual = ca == cb && p.ctx.campaign->pendingChoices == fresh.ctx.campaign->pendingChoices &&
                          p.ctx.campaign->resumeAtResult == fresh.ctx.campaign->resumeAtResult &&
                          p.ctx.campaign->endedBattle.has_value() == fresh.ctx.campaign->endedBattle.has_value();
    if (!runEqual) DEFECT("a new campaign in the used context differs from one in a fresh context (CampaignRun)");
    auto* ba = dynamic_cast<BriefingScreen*>(p.screens->current());
    auto* bb = dynamic_cast<BriefingScreen*>(fresh.screens->current());
    if (!(ba->model().state == bb->model().state))
        DEFECT("a new campaign's first battle differs in the used context" << diffStates(ba->model().state, bb->model().state));
    if (!startBattle(p) || !startBattle(fresh)) return;
    Half ra = Half::kEnded, rb = Half::kEnded;
    settleHalfStart(p, nullptr);
    settleHalfStart(fresh, nullptr);
    for (int i = 0; i < 4 && ra == Half::kEnded; ++i) {
        ra = playHalf(p, nullptr);
        rb = playHalf(fresh, nullptr);
        if (ra != rb || !compareBattle(p, fresh, "the new campaign after the campaign end, half " + std::to_string(i + 1))) break;
    }
    SAY("leak check: a new campaign after the end " << (runEqual ? "matches" : "DIFFERS from") << " a fresh context's; 4 halves played in lockstep");
}

}  // namespace

TEST_CASE("soak: a campaign through the real shell, with saves, reloads and purchases", "[.soak]") {
    Soak soak;
    g = &soak;
    soak.campaign = envOr("SOAK_CAMPAIGN", "BULLRUN");
    soak.side = std::atoi(envOr("SOAK_SIDE", "0").c_str());
    soak.mode = envOr("SOAK_MODE", "ai");
    soak.seed = uint32_t(std::strtoul(envOr("SOAK_SEED", "1").c_str(), nullptr, 10));
    soak.choice = envOr("SOAK_CHOICE", "first");
    soak.budget = std::atof(envOr("SOAK_BUDGET_S", "420").c_str());
    soak.render = envOr("SOAK_RENDER", "1") != "0";
    soak.tour = envOr("SOAK_TOUR", "1") != "0";
    soak.inPlace = envOr("SOAK_INPLACE", "1") != "0";
    {
        std::istringstream in(envOr("SOAK_SAVES", "first,mid"));
        for (std::string tok; std::getline(in, tok, ',');) soak.saves.insert(tok);
    }
    soak.out = envOr("SOAK_OUT", (fs::temp_directory_path() / "cwg2_soak").string());
    soak.resume = envOr("SOAK_RESUME", "");
    fs::create_directories(soak.out);
    // Each invocation gets its own context directories.
    for (int i = 0;; ++i)
        if (!fs::exists(soak.out / ("run" + std::to_string(i)))) {
            soak.out /= "run" + std::to_string(i);
            break;
        }
    fs::create_directories(soak.out);
    soak.log = std::fopen((soak.out.parent_path() / "soak.log").string().c_str(), "a");
    SAY("== soak " << soak.campaign << " side " << soak.side << " mode " << soak.mode << " seed " << soak.seed
                   << " saves " << envOr("SOAK_SAVES", "first,mid") << " choice " << soak.choice << " out "
                   << soak.out.string() << (soak.resume.empty() ? "" : " resume " + soak.resume.string()));

    std::string outcome = "incomplete";
    try {
        auto live = std::make_unique<Proc>();
        bool ok = soak.resume.empty() ? startCampaign(*live, soak.campaign, soak.side)
                                      : loadThroughMenu(*live, soak.resume);
        if (!ok) DEFECT("could not start: " << describeBlock(*live));
        while (ok) {
            if (dynamic_cast<BriefingScreen*>(live->screens->current())) {
                checkPurchases(*live, "at the next briefing");
                if (!startBattle(*live)) break;
                checkPurchases(*live, "in the next battle");
            }
            BattleScreen* b = live->battle();
            if (!b) {
                DEFECT("expected a battle: " << describeBlock(*live));
                break;
            }
            const int n = live->ctx.campaign ? live->ctx.campaign->battleNum : 0;
            const std::string stem = b->model().set.manifestPath.stem().string();
            const bool atResult = dynamic_cast<ReportScreen*>(BattleScreenTestApi::overlayForTest(*b)) != nullptr;
            std::optional<fs::path> endFile;
            if (!atResult) {
                BattleStats st;
                const Clock::time_point t = Clock::now();
                BattleEnd end = playBattle(live, st);
                if (end == BattleEnd::kStuck && live->battle()) {
                    SAY("WORKAROUND: forcing the battle's end (devOpenEndgameReport) to carry on");
                    live->screens->notices.clear();
                    if (live->screens->noticeOpen()) live->key(UiKey::Enter);
                    live->battle()->devOpenEndgameReport(live->ctx);
                    if (BattleScreenTestApi::campaignSaveModal(*live->battle())) end = BattleEnd::kAtPrompt;
                }
                reportBattle(*live, st, stem, since(t));
                if (end == BattleEnd::kBudget) {
                    outcome = "budget";
                    break;
                }
                if (end != BattleEnd::kAtPrompt) break;
                // The 651 prompt: Yes, the save panel, the file, then the result screen.
                b = live->battle();
                live->key(UiKey::Enter);
                if (!dynamic_cast<LoadSaveShellScreen*>(BattleScreenTestApi::overlayForTest(*b))) {
                    DEFECT("651's Yes did not open the save panel: " << describeBlock(*live));
                    break;
                }
                endFile = writeFromPanel(*live, "B" + std::to_string(n + 1) + "END");
                if (!dynamic_cast<ReportScreen*>(BattleScreenTestApi::overlayForTest(*b))) {
                    DEFECT("the result screen did not follow the 651 save: " << describeBlock(*live));
                    break;
                }
                live->renderOnce();
            }
            InterludeOut straight;
            const std::vector<Soak::Purchase> noPurchases;
            interlude(*live, straight, /*buy=*/true);
            InterludeOut* final = &straight;
            InterludeOut resumed;
            if (endFile) {
                // A fresh context resumes from the 651 save and walks the same interlude.
                auto q = std::make_unique<Proc>();
                if (loadThroughMenu(*q, *endFile)) {
                    BattleScreen* rb = q->battle();
                    if (BattleScreenTestApi::campaignSaveModal(*rb)) DEFECT("a resumed 651 save asks 651 again");
                    if (!dynamic_cast<ReportScreen*>(BattleScreenTestApi::overlayForTest(*rb)))
                        DEFECT("a resumed 651 save does not open the result screen: " << describeBlock(*q));
                    else {
                        interlude(*q, resumed, /*buy=*/true);
                        compareInterludes(straight, resumed, "after battle " + std::to_string(n + 1) + " (" + stem + ")");
                        if (resumed.kind != "fail") {
                            live = std::move(q);
                            final = &resumed;
                        }
                    }
                }
            }
            soak.purchases = final->purchases;
            if (final->kind == "end") {
                campaignEndAndLeakCheck(*live);
                outcome = "campaign end";
                break;
            }
            if (final->kind != "next") break;
            if (soak.overBudget()) {
                if (endFile) SAY("RESUME " << endFile->string());
                else SAY("RESUME " << soak.resume.string());
                outcome = "budget";
                break;
            }
        }
    } catch (const std::exception& e) {
        DEFECT("exception: " << e.what());
        outcome = "exception";
    }
    SAY("== done " << soak.campaign << " side " << soak.side << " mode " << soak.mode << ": " << outcome << ", "
                   << soak.defects << " defects, wall " << since(soak.t0) << " s");
    if (soak.log) std::fclose(soak.log);
    gVeteran.reset();
    g = nullptr;
    CHECK(soak.defects == 0);
}
