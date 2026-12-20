// Stage 45 (lane SCALE): is a large or late-campaign battle practical to play in the GUI? Hidden
// measurement cases, not assertions; run one by tag with CWG2_DATA set:
//   cwg2_tests "[perf-reach]"   the headless campaign with per-phase timers, saves and memory
//   cwg2_tests "[perf-gui]"     one battle through the shell: frames, input, overlays, AI halves
// Parameters come from the environment (PERF_*), each read beside its use. Output is plain lines on
// stdout. The frame measured is the main loop's CPU part (main.cpp's bottom): ScreenManager::render,
// PaletteManager::applyTo, IndexedFramebuffer::toRGBA. SDL_UpdateTexture and the present are not.
#include <catch2/catch_test_macros.hpp>

#include <mach-o/dyld.h>
#include <mach/mach.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "assets/lbm.h"
#include "assets/smk_video.h"
#include "battle/hex_geometry.h"
#include "corpus_util.h"
#include "gamedata/game_set.h"
#include "gamedata/resolve_sibling.h"
#include "rules/campaign_growth.h"
#include "rules/campaign_run.h"
#include "shell/battle_restore.h"
#include "shell/campaign_flow.h"
#include "shell/headless_battle.h"
#include "shell/prefs.h"
#include "shell/save_file.h"
#include "shell/screen_manager.h"
#include "shell/screens/armory_screen.h"
#include "shell/screens/battle_handoff.h"
#include "shell/screens/battle_screen.h"
#include "shell/screens/battle_screen_test_api.h"
#include "shell/screens/briefing_screen.h"
#include "shell/screens/hospital_report_screen.h"
#include "shell/screens/load_save_screen.h"
#include "shell_test_util.h"
#include "ui/font_atlas.h"
#include "ui/menu_bar.h"

namespace fs = std::filesystem;
using namespace cwg2;
using Api = BattleScreenTestApi;

namespace {

using Clock = std::chrono::steady_clock;
double msSince(Clock::time_point t0) { return std::chrono::duration<double, std::milli>(Clock::now() - t0).count(); }

template <typename F>
double timeMs(F&& f) {
    const auto t0 = Clock::now();
    f();
    return msSince(t0);
}

std::string envStr(const char* name, const std::string& fallback) {
    const char* v = std::getenv(name);
    return v && *v ? v : fallback;
}
int envInt(const char* name, int fallback) { return std::atoi(envStr(name, std::to_string(fallback)).c_str()); }

struct Stats {
    std::vector<double> v;
    void add(double x) { v.push_back(x); }
    std::string str(const char* unit = "ms") const {
        if (v.empty()) return "n=0";
        std::vector<double> s = v;
        std::sort(s.begin(), s.end());
        double sum = 0;
        for (double x : s) sum += x;
        char buf[160];
        std::snprintf(buf, sizeof buf, "n=%zu mean=%.3f median=%.3f p99=%.3f max=%.3f %s", s.size(),
                      sum / double(s.size()), s[s.size() / 2], s[size_t(double(s.size() - 1) * 0.99)], s.back(), unit);
        return buf;
    }
};

double footprintMb() {
    task_vm_info_data_t info;
    mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
    if (task_info(mach_task_self(), TASK_VM_INFO, task_info_t(&info), &count) != KERN_SUCCESS) return -1;
    return double(info.phys_footprint) / (1024.0 * 1024.0);
}

fs::path corpusRoot() { return test::corpusDataRoot() / "CWG2DATA"; }

// The executable's directory, where the build puts aiprefs.txt and Civilwar.ini (main.cpp's resolveGamePaths).
// Without it the AI plays with unset prefs and the VP constants are defaults: a different game from the shell's.
fs::path execDir() {
    char buf[4096];
    uint32_t size = sizeof buf;
    if (_NSGetExecutablePath(buf, &size) != 0) return {};
    return fs::canonical(buf).parent_path();
}

// The shell as main.cpp builds it, minus SDL: fonts and prefs as the --screenshot runner sets them,
// the save dir and prefs file in a temp dir, and a clip seam that counts the clips and their length.
struct Shell {
    test::TempDir dir{"perf"};
    Prefs prefs;
    AppContext ctx;
    ScreenManager screens;
    IndexedFramebuffer fb;
    std::vector<uint32_t> rgba;
    int clips = 0;
    double clipSeconds = 0;
    std::map<std::string, double> clipLength;

    Shell()
        : screens([this](GamePhase p) -> std::unique_ptr<Screen> {
              switch (p) {
                  case GamePhase::HospitalReport: return makeHospitalReportScreen(ctx);
                  case GamePhase::Armory: return makeArmoryScreen(ctx);
                  case GamePhase::LoadSaveShell: return std::make_unique<LoadSaveShellScreen>();
                  case GamePhase::Briefing:
                  case GamePhase::Battle: return makePendingBattleScreen(ctx, p);
                  default: return nullptr;
              }
          }) {
        prefs.difficulty = Difficulty::Beginner;
        prefs.lineOfFire = true;
        ctx.prefs = &prefs;
        ctx.prefsPath = dir / "prefs.ini";
        ctx.userSaveDir = dir / "SAVEGAME";
        fs::create_directories(ctx.userSaveDir);
        ctx.paths = GameDataPaths{corpusRoot(), execDir()};
        ctx.screens = &screens;
        const auto sheet = loadLbm(ctx.paths.picsDir() / "FONTS.LBM");
        ctx.menuFont = std::make_unique<FontAtlas>(FontAtlas::carve(sheet, kMenuFontSpec));
        ctx.smallFont = std::make_unique<FontAtlas>(FontAtlas::carve(sheet, kSmallFontSpec));
        ctx.nameplateFont = std::make_unique<FontAtlas>(FontAtlas::carve(sheet, kNameplateFontSpec));
        ctx.terrainDataFont = std::make_unique<FontAtlas>(FontAtlas::carve(sheet, kTerrainDataFontSpec));
        ctx.playClip = [this](const std::string& name) {
            ++clips;
            auto it = clipLength.find(name);
            if (it == clipLength.end()) {
                double seconds = 0;
                try {
                    SmkVideo v(resolveSiblingCaseInsensitive(ctx.paths.videoDir(), name));
                    if (v.fps() > 0) seconds = double(v.frameCount()) / v.fps();
                } catch (const std::exception&) {
                }
                it = clipLength.emplace(name, seconds).first;
            }
            clipSeconds += it->second;
        };
    }

    double frameMs() {
        return timeMs([&] {
            screens.render(ctx, fb);
            ctx.palette.applyTo(fb);
            fb.toRGBA(rgba);
        });
    }
    Stats frames(int n) {
        Stats s;
        for (int i = 0; i < n; ++i) s.add(frameMs());
        return s;
    }
    // The last measured frame as a PPM (RGBA32: bytes R, G, B, A).
    void shot(const fs::path& path) {
        frameMs();
        std::ofstream out(path, std::ios::binary);
        out << "P6\n" << IndexedFramebuffer::kWidth << " " << IndexedFramebuffer::kHeight << "\n255\n";
        for (uint32_t px : rgba) out.write(reinterpret_cast<const char*>(&px), 3);
    }
};

std::string firstLine(const std::string& s) {
    std::string out = s.substr(0, s.find('\n'));
    if (out.size() > 70) out.resize(70);
    return out;
}

// What a modal is, for the counts: its title, else its first words.
std::string modalKey(const BattleScreen& s) {
    if (s.artilleryQuestionModalOpen()) return "artillery question";
    if (s.leaderQuestionModalOpen()) return "leader replacement";
    const std::string title = Api::turnModalTitle(s);
    if (!title.empty()) return "[" + title + "]";
    std::string text = Api::turnModalText(s);
    text.erase(0, text.find_first_not_of(" \t\r\n"));
    text = firstLine(text);
    // Fold unit names and numbers away so like notices count together.
    if (std::none_of(text.begin(), text.end(), [](unsigned char ch) { return std::isalnum(ch); }))
        return "(attack result table)";
    std::string key;
    int words = 0;
    for (char c : text) {
        if (c == ' ' && ++words >= 3) break;
        key += c;
    }
    return key;
}

bool anyModal(const BattleScreen& s) {
    return s.turnModalOpen() || s.resupplyModalOpen() || s.attackQuestionModalOpen();
}

struct HalfCounts {
    long ticks = 0, animTicks = 0, slowTicks = 0;
    double updateMsSum = 0, maxTickMs = 0, wallSeconds = 0;
    int enters = 0;
    std::map<std::string, int> modals;
    Stats renderSampled;
};

// One AI half as the main loop drives it: update(1/60) per frame, Enter on each modal as a human
// would. Wall time takes each tick as a frame of at least 1/60 s. Renders every 32nd frame.
HalfCounts pumpAiHalf60(Shell& sh, BattleScreen& b) {
    HalfCounts c;
    const int side = b.model().state.currentSide;
    while (b.model().state.currentSide == side && !b.overlayOpen() && c.ticks < 3'000'000) {
        const bool anim = b.moveAnimating();
        const bool modalBefore = anyModal(b);
        const double ms = timeMs([&] { sh.screens.update(sh.ctx, 1.0 / 60.0); });
        // A modal the frame's update left open is the human's to answer; the driver clears the AI
        // side's own handover without one.
        if (modalBefore && anyModal(b) && b.model().state.currentSide == side) {
            ++c.modals[modalKey(b)];
            ++c.enters;
            sh.screens.handleEvent(sh.ctx, UiEvent::key(UiKey::Enter));
            continue;
        }
        ++c.ticks;
        c.animTicks += anim;
        c.updateMsSum += ms;
        c.maxTickMs = std::max(c.maxTickMs, ms);
        c.slowTicks += ms > 1000.0 / 60.0;
        c.wallSeconds += std::max(ms / 1000.0, 1.0 / 60.0);
        if (c.ticks % 32 == 0) c.renderSampled.add(sh.frameMs());
    }
    return c;
}

// The half-start modals of the side now to move (the handover, arrivals, rally and rout notices).
int drainHalfStart(Shell& sh, BattleScreen& b, std::map<std::string, int>* kinds) {
    int n = 0;
    while (anyModal(b) && n < 500) {
        if (kinds) ++(*kinds)[modalKey(b)];
        sh.screens.handleEvent(sh.ctx, UiEvent::key(UiKey::Enter));
        ++n;
    }
    return n;
}

std::string kindsStr(const std::map<std::string, int>& kinds) {
    std::string s;
    for (const auto& [k, n] : kinds) s += (s.empty() ? "" : ", ") + k + " x" + std::to_string(n);
    return s.empty() ? "none" : s;
}

int liveUnits(const BattleState& st, int side) {
    int n = 0;
    for (const BattleUnit& u : st.units) n += u.side == side && BattleState::occupiesBoard(u);
    return n;
}

// Centres the camera on (col,row), as far as the map edge allows, and returns a pixel inside the hex cell.
ScreenXY bringToView(BattleScreen& b, int col, int row) {
    Camera& cam = *b.devCamera();
    cam.scrollTo(col, row);
    const ScreenXY xy = hexToScreen(cam, col, row);
    return {xy.x + HexGeometry::kCellW / 2, xy.y + HexGeometry::kCellH / 2};
}

bool clickHex(Shell& sh, BattleScreen& b, int hexId, bool right, double* ms) {
    const int col = HexGeometry::colOf(hexId), row = HexGeometry::rowOf(hexId);
    const ScreenXY xy = bringToView(b, col, row);
    const auto hit = pixelToHex(*b.camera(), xy.x, xy.y);
    if (!hit || hit->col != col || hit->row != row) return false;
    UiEvent down = UiEvent::mouseDown(xy.x, xy.y, right);
    const double t = timeMs([&] {
        sh.screens.handleEvent(sh.ctx, down);
        sh.screens.handleEvent(sh.ctx, UiEvent::mouseUp(xy.x, xy.y));
    });
    if (ms) *ms = t;
    return true;
}

void closeOverlay(Shell& sh, BattleScreen& b) {
    for (int i = 0; i < 6 && b.overlayOpen(); ++i) {
        sh.screens.handleEvent(sh.ctx, UiEvent::key(i < 3 ? UiKey::Escape : UiKey::Enter));
        sh.screens.update(sh.ctx, 0.2);
    }
    if (b.overlayOpen()) std::printf("  WARNING: the overlay did not close\n");
}

void measureOverlay(Shell& sh, BattleScreen& b, const char* name, int command) {
    const double open = timeMs([&] {
        Api::dispatchMenuCommandForTest(b, sh.ctx, command);
        // Load asks "abort the game in progress?" first; Enter is Yes.
        if (Api::confirmModalOpen(b)) sh.screens.handleEvent(sh.ctx, UiEvent::key(UiKey::Enter));
        sh.screens.update(sh.ctx, 0.0);
    });
    if (!b.overlayOpen()) {
        std::printf("overlay %-16s did not open (%.3f ms)\n", name, open);
        return;
    }
    // The Armory's tips box, once per run.
    if (auto* armory = dynamic_cast<ArmoryScreen*>(Api::overlayForTest(b)); armory && armory->tipsOpen())
        sh.screens.handleEvent(sh.ctx, UiEvent::key(UiKey::Enter));
    const Stats f = sh.frames(60);
    std::printf("overlay %-16s open=%.3f ms; frame %s\n", name, open, f.str().c_str());
    const std::string shotDir = envStr("PERF_SHOT_DIR", "");
    if (!shotDir.empty()) sh.shot(fs::path(shotDir) / (std::string("overlay_") + name + ".ppm"));
    closeOverlay(sh, b);
}

}  // namespace

// PERF_CAMPAIGN (62_EAST), PERF_SIDE (1), PERF_MAX (16), PERF_SAVE_FROM (14: the first battle, 1-based,
// to save and to time the interlude screens for), PERF_OUT (a dir for the saves; none = no saves kept).
TEST_CASE("perf: a headless campaign with per-phase timers", "[.perf][perf-reach]") {
    if (!fs::exists(corpusRoot() / "SCENARIO")) SKIP("no game data");
    Shell sh;
    AppContext& ctx = sh.ctx;
    const std::string stem = envStr("PERF_CAMPAIGN", "62_EAST");
    const int side = envInt("PERF_SIDE", 1), maxBattles = envInt("PERF_MAX", 16);
    const int saveFrom = envInt("PERF_SAVE_FROM", 14);
    const std::string outDir = envStr("PERF_OUT", "");
    // PERF_NO_CLIPS=1 / PERF_NO_PREFS=1: drop the clip seam / the prefs, as the --campaign CLI's context has neither.
    if (envInt("PERF_NO_CLIPS", 0)) ctx.playClip = nullptr;
    if (envInt("PERF_NO_PREFS", 0)) ctx.prefs = nullptr;
    if (envInt("PERF_NO_FONTS", 0)) {
        ctx.menuFont.reset();
        ctx.smallFont.reset();
        ctx.nameplateFont.reset();
        ctx.terrainDataFont.reset();
    }
    if (envInt("PERF_NO_SCREENS", 0)) ctx.screens = nullptr;

    CampaignFiles files = loadCampaignFiles(ctx.paths.campaignDir() / (stem + ".CMP"));
    CampaignRun run = startCampaign(std::move(files.info), std::move(files.table), side);
    const uint32_t seed = 1;
    std::printf("campaign %s side %d; footprint at start %.1f MB\n", stem.c_str(), side, footprintMb());
    for (int n = 0; n < maxBattles; ++n) {
        const std::string battleStem = run.currentStem;
        const fs::path manifest = findScenarioManifestByStem(ctx.paths, battleStem);
        REQUIRE_FALSE(manifest.empty());
        std::optional<BattleModel> model;
        const double loadMs = timeMs([&] {
            model.emplace(run.battleNum == 0 ? loadFirstCampaignBattle(ctx.paths, manifest, run)
                                             : loadNextCampaignBattle(ctx.paths, manifest, run));
        });
        model->playerSide = side;
        const std::string fullName = model->set.info.fullName;
        const size_t units = model->state.units.size(), pending = model->state.pendingReinforcements.size();

        if (n + 1 >= saveFrom) {
            // The battle as the shell holds it at its first turn, saved and restored.
            BattleModel copy = *model;
            copy.state.aiControlled[size_t(1 - side)] = true;
            ctx.campaign = run;
            BattleScreen screen(std::move(copy), seed + uint32_t(2 * n), seed + uint32_t(2 * n + 1));
            screen.enter(ctx);
            std::optional<SaveGame> sg;
            const double snapMs = timeMs([&] { sg = Api::snapshotForSaveForTest(screen, ctx); });
            REQUIRE(sg.has_value());
            sg->displayName = "perf";
            const fs::path path =
                (outDir.empty() ? sh.dir.path() : fs::path(outDir)) / (stem + "_b" + std::to_string(n + 1) + ".sav");
            const double writeMs = timeMs([&] { REQUIRE(writeSaveFile(path, *sg)); });
            std::optional<SaveGame> back;
            std::string err;
            const double parseMs = timeMs([&] { back = loadSaveFile(path, &err); });
            REQUIRE(back.has_value());
            const double restoreMs = timeMs([&] { (void)restoreSave(ctx.paths, manifest, *back); });
            std::printf("  save b%d %s: %ju bytes; snapshot %.1f ms, write %.1f ms, parse %.1f ms, restore %.1f ms\n",
                        n + 1, battleStem.c_str(), uintmax_t(fs::file_size(path)), snapMs, writeMs, parseMs,
                        restoreMs);
            ctx.campaign.reset();
        }

        HeadlessBattleResult result;
        const double playMs = timeMs([&] {
            result = playBattleToEnd(ctx, std::move(*model), seed + uint32_t(2 * n), seed + uint32_t(2 * n + 1));
        });
        REQUIRE(result.ended);
        recordBattle(run, fullName, result.column, result.losses.killed, result.losses.wounded, result.vp);
        const CampaignAdvance advance = advanceCampaign(run, result.column);
        if (advance.step == CampaignStep::kChoice) commitBattleChoice(run, advance.choices.front());
        double closeMs = 0, growMs = 0;
        const bool goesOn = advance.step == CampaignStep::kNextBattle || advance.step == CampaignStep::kChoice;
        if (goesOn) {
            run.endedBattle = std::move(result.endedBattle);
            closeMs = timeMs([&] { closeEndedBattle(run); });
            if (n + 1 >= saveFrom) {
                ctx.campaign = run;
                std::unique_ptr<Screen> hospital;
                const double enterMs = timeMs([&] {
                    hospital = makeHospitalReportScreen(ctx);
                    hospital->enter(ctx);
                });
                Stats f;
                for (int i = 0; i < 60; ++i)
                    f.add(timeMs([&] {
                        hospital->render(ctx, sh.fb);
                        ctx.palette.applyTo(sh.fb);
                        sh.fb.toRGBA(sh.rgba);
                    }));
                std::printf("  hospital report after b%d: enter %.1f ms; frame %s\n", n + 1, enterMs, f.str().c_str());
                ctx.campaign.reset();
            }
            growMs = timeMs([&] { growEndedBattle(run); });
            if (n + 1 >= saveFrom) {
                ctx.campaign = run;
                std::unique_ptr<Screen> armory;
                const double enterMs = timeMs([&] {
                    armory = makeArmoryScreen(ctx);
                    armory->enter(ctx);
                });
                Stats f;
                for (int i = 0; i < 60; ++i)
                    f.add(timeMs([&] {
                        armory->render(ctx, sh.fb);
                        ctx.palette.applyTo(sh.fb);
                        sh.fb.toRGBA(sh.rgba);
                    }));
                std::printf("  armory after b%d: enter %.1f ms; frame %s\n", n + 1, enterMs, f.str().c_str());
                ctx.campaign.reset();
            }
        }
        std::printf("b%d %s: %zu units + %zu pending; army %zu orgs %zu leaders; load %.1f ms, play %.1f s "
                    "(%d halves, turn %d, column %d, vp %d/%d), close %.1f ms, grow %.1f ms; footprint %.1f MB\n",
                    n + 1, battleStem.c_str(), units, pending, run.army.orgs.size(), run.army.leaders.size(), loadMs,
                    playMs / 1000.0, result.halves, result.turn, result.column, result.vp[0], result.vp[1], closeMs, growMs,
                    footprintMb());
        std::fflush(stdout);
        if (!goesOn) break;
    }
}

// PERF_SAVE (a .sav to load) or PERF_SCENARIO (a stem; PERF_PLAYER its human side, default 0).
// PERF_FF: halves to play first with both seats AI. PERF_HALVES: AI halves to pace at 60 fps (2).
// PERF_SHOT_DIR: a dir for PPM frames. PERF_ATTACKS / PERF_MOVES: how many orders to issue (20 / 30).
TEST_CASE("perf: one battle through the shell", "[.perf][perf-gui]") {
    if (!fs::exists(corpusRoot() / "SCENARIO")) SKIP("no game data");
    Shell sh;
    AppContext& ctx = sh.ctx;
    const std::string savePath = envStr("PERF_SAVE", ""), scenario = envStr("PERF_SCENARIO", "Stones3h");
    const std::string shotDir = envStr("PERF_SHOT_DIR", "");

    // ---- load -------------------------------------------------------------------------------
    if (!savePath.empty()) {
        std::optional<SaveGame> sg;
        std::string err;
        const double parseMs = timeMs([&] { sg = loadSaveFile(savePath, &err); });
        REQUIRE(sg.has_value());
        const fs::path manifest = findScenarioManifestByStem(ctx.paths, sg->scenarioStem);
        const double restoreMs = timeMs([&] {
            RestoredSave r = restoreSave(ctx.paths, manifest, *sg);
            ctx.campaign = std::move(r.campaign);
            ctx.pendingBattle = std::make_unique<BattleModel>(std::move(r.battle.model));
            ctx.pendingRestore = std::move(r.battle.screen);
        });
        const double enterMs = timeMs([&] {
            sh.screens.requestPhase(GamePhase::Battle);
            sh.screens.applyPending(ctx);
        });
        std::printf("load save %s (%ju bytes): parse %.1f ms, restore %.1f ms, battle enter %.1f ms\n",
                    sg->scenarioStem.c_str(), uintmax_t(fs::file_size(savePath)), parseMs, restoreMs, enterMs);
    } else {
        const int player = envInt("PERF_PLAYER", 0);
        const fs::path manifest = findScenarioManifestByStem(ctx.paths, scenario);
        REQUIRE_FALSE(manifest.empty());
        const double loadMs = timeMs([&] {
            auto model = std::make_unique<BattleModel>(loadScenarioSet(ctx.paths, manifest));
            model->playerSide = player;
            model->state.aiControlled[size_t(1 - player)] = true;
            ctx.pendingBattle = std::move(model);
        });
        const double briefingMs = timeMs([&] {
            sh.screens.requestPhase(GamePhase::Briefing);
            sh.screens.applyPending(ctx);
        });
        REQUIRE(dynamic_cast<BriefingScreen*>(sh.screens.current()) != nullptr);
        const Stats briefingFrames = sh.frames(30);
        const double enterMs = timeMs([&] {
            sh.screens.handleEvent(ctx, UiEvent::key(UiKey::Enter));
            sh.screens.applyPending(ctx);
        });
        std::printf("load scenario %s: scenario set %.1f ms, briefing enter %.1f ms, battle enter %.1f ms; "
                    "briefing frame %s\n",
                    scenario.c_str(), loadMs, briefingMs, enterMs, briefingFrames.str().c_str());
    }
    auto* battle = dynamic_cast<BattleScreen*>(sh.screens.current());
    REQUIRE(battle != nullptr);
    BattleScreen& b = *battle;
    const int player = b.model().playerSide, ai = 1 - player;
    const BattleState& st = b.model().state;
    std::printf("battle %s: map %dx%d, %zu units (%d + %d on the board), %zu pending, %zu leaders, %zu orgs; "
                "player side %d; turn %d, side to move %d\n",
                b.model().set.info.fullName.c_str(), b.model().set.map.info.xsize, b.model().set.map.info.ysize,
                st.units.size(), liveUnits(st, 0), liveUnits(st, 1), st.pendingReinforcements.size(),
                st.leaders.size(), b.model().set.roster.orgs.size(), player, st.turn, st.currentSide);

    // ---- fast-forward with both seats AI ------------------------------------------------------
    const int ff = envInt("PERF_FF", 0);
    {
        Api::setAiSide(b, player, true);
        int halves = 0;
        const double ffMs = timeMs([&] {
            for (; halves < ff && !b.overlayOpen(); ++halves) REQUIRE(pumpAiHalf(b, ctx));
        });
        Api::setAiSide(b, player, false);
        std::printf("fast-forward: %d halves in %.1f s; turn %d, side to move %d; on the board %d + %d\n", halves,
                    ffMs / 1000.0, st.turn, st.currentSide, liveUnits(st, 0), liveUnits(st, 1));
    }
    REQUIRE_FALSE(b.overlayOpen());

    // ---- AI halves at 60 fps, each followed by the player's half-start modals ------------------
    const int halvesToPace = envInt("PERF_HALVES", 2);
    for (int h = 0; h < halvesToPace && !b.overlayOpen(); ++h) {
        if (st.currentSide != ai) {
            // The player's half, played by the AI at full speed, the seat handed back at its end.
            Api::setAiSide(b, player, true);
            REQUIRE(pumpAiHalf(b, ctx));
            Api::setAiSide(b, player, false);
            if (b.overlayOpen()) break;
        }
        const int turn = st.turn, aiUnits = liveUnits(st, ai);
        sh.clips = 0;
        sh.clipSeconds = 0;
        const HalfCounts c = pumpAiHalf60(sh, b);
        std::map<std::string, int> startKinds;
        const int startEnters = b.overlayOpen() ? 0 : drainHalfStart(sh, b, &startKinds);
        std::printf("AI half turn %d (%d AI units): %ld ticks = %.1f s at 60 fps (wall %.1f s with slow ticks), "
                    "%ld animation ticks (%.0f%%), %ld slow ticks, max tick %.1f ms, mean update %.3f ms; "
                    "%d clips = %.1f s; %d modal Enters in the half {%s}; then %d at the player's half start {%s}; "
                    "sampled frame %s\n",
                    turn, aiUnits, c.ticks, double(c.ticks) / 60.0, c.wallSeconds, c.animTicks,
                    c.ticks ? 100.0 * double(c.animTicks) / double(c.ticks) : 0.0, c.slowTicks, c.maxTickMs,
                    c.ticks ? c.updateMsSum / double(c.ticks) : 0.0, sh.clips, sh.clipSeconds, c.enters,
                    kindsStr(c.modals).c_str(), startEnters, kindsStr(startKinds).c_str(),
                    c.renderSampled.str().c_str());
        std::fflush(stdout);
    }
    if (b.overlayOpen()) {
        std::printf("the battle ended during the paced halves; no input measurements\n");
        return;
    }
    REQUIRE(st.currentSide == player);
    drainHalfStart(sh, b, nullptr);

    // ---- frames -------------------------------------------------------------------------------
    std::printf("idle frame, opening camera: %s\n", sh.frames(200).str().c_str());
    {
        Stats u;
        for (int i = 0; i < 200; ++i) u.add(timeMs([&] { sh.screens.update(ctx, 1.0 / 60.0); }));
        std::printf("update(1/60), player's half: %s\n", u.str().c_str());
    }
    // The densest viewport: the scroll position whose visible hexes hold the most units.
    Camera& cam = *b.devCamera();
    int bestCol = 0, bestRow = 0, bestCount = -1;
    for (int sc = 0; sc <= cam.maxScrollCol(); ++sc)
        for (int sr = 0; sr <= cam.maxScrollRow(); ++sr) {
            cam.scrollTo(sc, sr);
            const VisibleHexRange r = cam.visibleHexRange();
            int count = 0;
            for (const BattleUnit& u : st.units) {
                if (!BattleState::occupiesBoard(u)) continue;
                const int col = HexGeometry::colOf(u.hexId), row = HexGeometry::rowOf(u.hexId);
                count += col >= r.colLo && col <= r.colHi && row >= r.rowLo && row <= r.rowHi;
            }
            if (count > bestCount) bestCount = count, bestCol = sc, bestRow = sr;
        }
    cam.scrollTo(bestCol, bestRow);
    std::printf("densest viewport: scroll (%d,%d), %d units visible\n", bestCol, bestRow, bestCount);
    std::printf("frame, densest viewport, selection as left: %s\n", sh.frames(200).str().c_str());

    // ---- select every unit of the player's side (right-click), and the move-range flood ---------
    Stats selectMs;
    double worstSelect = 0;
    int worstUnit = -1, bigRangeUnit = -1;
    size_t worstRange = 0, bigRange = 0;
    std::vector<int> mine;
    std::map<int, size_t> rangeOf;
    for (size_t i = 0; i < st.units.size(); ++i)
        if (st.units[i].side == player && BattleState::occupiesBoard(st.units[i])) mine.push_back(int(i));
    for (int idx : mine) {
        double ms = 0;
        // Twice at most: a stacked hex cycles its occupants.
        for (int tries = 0; tries < 3; ++tries) {
            if (!clickHex(sh, b, st.units[size_t(idx)].hexId, /*right=*/true, &ms)) break;
            if (b.model().selectedUnit == idx) break;
        }
        if (b.model().selectedUnit != idx) continue;
        selectMs.add(ms);
        const size_t range = b.devMoveRangePtr() ? b.devMoveRangePtr()->size() : 0;
        rangeOf[idx] = range;
        if (ms > worstSelect) worstSelect = ms, worstUnit = idx, worstRange = range;
        if (range > bigRange) bigRange = range, bigRangeUnit = idx;
    }
    std::printf("select (right-click, includes the move-range flood): %s; worst unit %d (range %zu hexes); "
                "largest range %zu hexes (unit %d)\n",
                selectMs.str().c_str(), worstUnit, worstRange, bigRange, bigRangeUnit);
    // The frame the brief asks for: a unit of the player's selected with its move range shown, the camera
    // centred on it, where the most units stand around it (within the viewport's half-spans).
    {
        int pick = -1, pickNear = -1;
        for (int idx : mine) {
            if (rangeOf[idx] < std::min<size_t>(20, bigRange)) continue;
            const int col = HexGeometry::colOf(st.units[size_t(idx)].hexId);
            const int row = HexGeometry::rowOf(st.units[size_t(idx)].hexId);
            int near = 0;
            for (const BattleUnit& u : st.units)
                near += BattleState::occupiesBoard(u) && std::abs(HexGeometry::colOf(u.hexId) - col) <= 6 &&
                        std::abs(HexGeometry::rowOf(u.hexId) - row) <= 3;
            if (near > pickNear) pickNear = near, pick = idx;
        }
        if (pick >= 0) {
            for (int tries = 0; tries < 3 && b.model().selectedUnit != pick; ++tries)
                clickHex(sh, b, st.units[size_t(pick)].hexId, /*right=*/true, nullptr);
            std::printf("frame, unit %d selected (%s), %d units around it, move range %zu hexes shown: %s\n", pick,
                        b.model().selectedUnit == pick ? "selected" : "NOT selected", pickNear,
                        b.devMoveRangePtr() ? b.devMoveRangePtr()->size() : 0, sh.frames(300).str().c_str());
            if (!shotDir.empty()) sh.shot(fs::path(shotDir) / "dense_selected.ppm");
        }
        // The mouse-move hint, across the map area.
        Stats hover;
        for (int i = 0; i < 300; ++i) {
            const UiEvent mv = UiEvent::mouseMove(20 + (i * 37) % 600, 40 + (i * 53) % 300);
            hover.add(timeMs([&] { sh.screens.handleEvent(ctx, mv); }));
        }
        std::printf("mouse move over the map (hint): %s\n", hover.str().c_str());
        sh.screens.handleEvent(ctx, UiEvent::mouseMove(320, 200));
    }

    // ---- save and load at this state, and the save/load screens with 50 saves -------------------
    {
        std::optional<SaveGame> sg;
        const double snapMs = timeMs([&] { sg = Api::snapshotForSaveForTest(b, ctx); });
        REQUIRE(sg.has_value());
        Stats writes;
        for (int i = 0; i < 50; ++i) {
            sg->displayName = "perf save " + std::to_string(i);
            const fs::path path = ctx.userSaveDir / ("perf save " + std::to_string(i) + ".sav");
            writes.add(timeMs([&] { REQUIRE(writeSaveFile(path, *sg)); }));
        }
        const fs::path one = ctx.userSaveDir / "perf save 0.sav";
        std::optional<SaveGame> back;
        std::string err;
        const double parseMs = timeMs([&] { back = loadSaveFile(one, &err); });
        REQUIRE(back.has_value());
        const fs::path manifest = findScenarioManifestByStem(ctx.paths, back->scenarioStem);
        const double restoreMs = timeMs([&] { (void)restoreSave(ctx.paths, manifest, *back); });
        std::printf("save at this state: %ju bytes; snapshot %.1f ms; write %s; parse %.1f ms; restore %.1f ms\n",
                    uintmax_t(fs::file_size(one)), snapMs, writes.str().c_str(), parseMs, restoreMs);
    }
    measureOverlay(sh, b, "command-tent", menu_cmd::kCommandTent);
    measureOverlay(sh, b, "casualty-report", menu_cmd::kCasualtyReport);
    measureOverlay(sh, b, "objectives", menu_cmd::kObjectivesReport);
    measureOverlay(sh, b, "armory", menu_cmd::kWeaponPurchase);
    measureOverlay(sh, b, "save-as (50)", menu_cmd::kSaveAs);
    measureOverlay(sh, b, "load (50)", menu_cmd::kLoadGame);

    // ---- moves --------------------------------------------------------------------------------
    {
        Stats moveMs, animTicks;
        int moved = 0;
        const int want = envInt("PERF_MOVES", 30);
        for (int idx : mine) {
            if (moved >= want) break;
            if (!BattleState::occupiesBoard(st.units[size_t(idx)])) continue;
            if (!b.devSelectHex(st.units[size_t(idx)].hexId) || b.model().selectedUnit != idx) continue;
            const auto* range = b.devMoveRangePtr();
            if (!range || range->size() < 2) continue;
            // The farthest empty hex in range, by hex distance in columns and rows.
            const int from = st.units[size_t(idx)].hexId;
            int target = -1, best = 0;
            for (const auto& [hex, cost] : *range) {
                if (!st.unitsAt(hex).empty()) continue;
                const int d = std::abs(HexGeometry::colOf(hex) - HexGeometry::colOf(from)) +
                              std::abs(HexGeometry::rowOf(hex) - HexGeometry::rowOf(from));
                if (d > best) best = d, target = hex;
            }
            if (target < 0) continue;
            double ms = 0;
            if (!clickHex(sh, b, target, /*right=*/false, &ms)) continue;
            if (st.units[size_t(idx)].hexId == from) continue;  // refused
            moveMs.add(ms);
            int ticks = 0;
            while (b.moveAnimating() && ticks < 100000) {
                sh.screens.update(ctx, 1.0 / 60.0);
                ++ticks;
            }
            animTicks.add(ticks);
            ++moved;
            drainHalfStart(sh, b, nullptr);
            for (int i = 0; i < 4 && Api::boardExitModalOpen(b); ++i)
                sh.screens.handleEvent(ctx, UiEvent::key(UiKey::Escape));
        }
        std::printf("move order (left-click to the walk's start): %s; animation frames per move: %s\n",
                    moveMs.str().c_str(), animTicks.str("frames").c_str());
    }

    // ---- attacks ------------------------------------------------------------------------------
    {
        Stats attackMs;
        int attacks = 0, enters = 0, other = 0;
        std::map<std::string, int> kinds;
        sh.clips = 0;
        sh.clipSeconds = 0;
        const int want = envInt("PERF_ATTACKS", 20);
        for (int idx : mine) {
            if (attacks >= want || b.overlayOpen()) break;
            if (!BattleState::occupiesBoard(st.units[size_t(idx)])) continue;
            if (!b.devSelectHex(st.units[size_t(idx)].hexId) || b.model().selectedUnit != idx) continue;
            const auto* range = b.devAttackRangePtr();
            if (!range) continue;
            int target = -1;
            for (int hex : *range) {
                const std::vector<int>& occ = st.unitsAt(hex);
                if (!occ.empty() && st.units[size_t(occ[0])].side == ai) {
                    target = hex;
                    break;
                }
            }
            if (target < 0) continue;
            double ms = 0;
            if (!clickHex(sh, b, target, /*right=*/false, &ms)) continue;
            // Answer whatever the order raised: Enter is Yes / OK on each.
            for (int i = 0; i < 40; ++i) {
                // A confirmed approach presents its results only at the end of the walk (#299).
                while (b.moveAnimating() && !anyModal(b)) sh.screens.update(ctx, 1.0 / 60.0);
                if (anyModal(b)) {
                    ++kinds[modalKey(b)];
                    ++enters;
                } else if (Api::stackChoiceModalOpen(b) || Api::chargeModalOpen(b) || Api::flankWarningModalOpen(b) ||
                           Api::indirectFireModalOpen(b) || Api::confirmModalOpen(b) || Api::rallyModalOpen(b) ||
                           Api::boardExitModalOpen(b)) {
                    ++other;
                } else {
                    break;
                }
                ms += timeMs([&] { sh.screens.handleEvent(ctx, UiEvent::key(UiKey::Enter)); });
            }
            attackMs.add(ms);
            ++attacks;
        }
        std::printf("attack order (click plus every modal's dismissal): %s; %d attacks raised %d result modals "
                    "{%s} and %d confirm prompts; %d clips = %.1f s\n",
                    attackMs.str().c_str(), attacks, enters, kindsStr(kinds).c_str(), other, sh.clips,
                    sh.clipSeconds);
    }
    std::printf("footprint at the end %.1f MB\n", footprintMb());
}
