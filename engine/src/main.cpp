#include <SDL.h>

#include <execinfo.h>
#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "assets/lbm.h"
#include "assets/parse_util.h"
#include "battle/battle_model.h"
#include "gamedata/game_set.h"
#include "gamedata/data_root.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/resolve_sibling.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"
#include "platform/framebuffer.h"
#include "platform/sdl_raii.h"
#include "shell/attack_grind.h"
#include "shell/battle_restore.h"
#include "shell/combat_log.h"
#include "shell/headless_battle.h"
#include "shell/input_util.h"
#include "shell/music_player.h"
#include "shell/prefs.h"
#include "shell/sfx_player.h"
#include "shell/screen.h"
#include "shell/screen_manager.h"
#include "shell/smk_player.h"
#include "shell/screens/battle_handoff.h"
#include "shell/screens/battle_screen.h"
#include "shell/screens/campaign_end_screen.h"
#include "shell/screens/armory_screen.h"
#include "shell/screens/hospital_report_screen.h"
#include "shell/screens/campaign_select_screen.h"
#include "shell/screens/credits_screen.h"
#include "shell/screens/intro_screen.h"
#include "shell/screens/load_save_screen.h"
#include "shell/screens/main_menu_screen.h"
#include "shell/screens/options_screen.h"
#include "shell/screens/scenario_select_screen.h"
#include "ui/cursor.h"
#include "ui/font_atlas.h"

using cwg2::AppContext;
using cwg2::AttackResult;
using cwg2::BattleModel;
using cwg2::BattleScreen;
using cwg2::BattleScreenRestore;
using cwg2::Camera;
using cwg2::Color;
using cwg2::CombatLog;
using cwg2::FontAtlas;
using cwg2::GameDataPaths;
using cwg2::GamePhase;
using cwg2::GrindRequest;
using cwg2::GrindRunResult;
using cwg2::IndexedFramebuffer;
using cwg2::MusicPlayer;
using cwg2::OrderResult;
using cwg2::SaveGame;
using cwg2::ScenarioSet;
using cwg2::Screen;
using cwg2::ScreenManager;
using cwg2::SfxPlayer;
using cwg2::SpriteCursor;
using cwg2::UiEvent;
using cwg2::UiKey;

namespace fs = std::filesystem;

namespace {

// --- Crash logging ----------------------------------------------------------
//
// Until now the port logged only C++ exceptions to stderr (the two `catch
// (std::exception)` blocks in main()); an actual signal crash (SIGSEGV etc. --
// the null-deref/use-after-free class) terminated with ZERO output, so a
// player-hit crash left no record. This facility dumps a backtrace on a fatal
// signal to BOTH stderr and a crash-log file so both crash classes are
// diagnosable.
//
// The crash log is written to `cwg2-crash.log` in the current working
// directory (opened fresh in the handler -- see crashHandler -- so no empty
// file is created when the game never crashes).
constexpr const char* kCrashLogPath = "cwg2-crash.log";
constexpr int kCrashBacktraceDepth = 64;

// Async-signal-safe: writes the whole NUL-terminated string to `fd`, looping on
// short writes. strlen() and write() are both on the POSIX async-signal-safe
// list; nothing here allocates.
void crashWrite(int fd, const char* s) {
    if (fd < 0) return;
    size_t len = std::strlen(s);
    while (len > 0) {
        const ssize_t n = write(fd, s, len);
        if (n <= 0) break;
        s += n;
        len -= static_cast<size_t>(n);
    }
}

// Preformatted name lookup -- a plain switch over string literals, so the
// handler needs no formatting (async-signal-safe).
const char* crashSignalName(int sig) {
    switch (sig) {
        case SIGSEGV: return "SIGSEGV (segmentation fault)";
        case SIGABRT: return "SIGABRT (abort)";
        case SIGBUS:  return "SIGBUS (bus error)";
        case SIGILL:  return "SIGILL (illegal instruction)";
        case SIGFPE:  return "SIGFPE (floating-point exception)";
        default:      return "unknown signal";
    }
}

// The fatal-signal handler. Everything here is async-signal-safe: NO malloc /
// printf / std::string. backtrace_symbols_fd() (unlike backtrace_symbols())
// writes straight to the fd without allocating; open/write/close/strlen/signal/
// raise are all async-signal-safe. After dumping it restores the default
// disposition and re-raises, so the OS still core-dumps / terminates with the
// correct status.
extern "C" void crashHandler(int sig) {
    void* frames[kCrashBacktraceDepth];
    const int n = backtrace(frames, kCrashBacktraceDepth);

    const int logFd = open(kCrashLogPath, O_WRONLY | O_CREAT | O_APPEND, 0644);
    for (const int fd : {STDERR_FILENO, logFd}) {
        crashWrite(fd, "\n=== cwg2 CRASH: ");
        crashWrite(fd, crashSignalName(sig));
        crashWrite(fd, " ===\nbacktrace:\n");
    }
    backtrace_symbols_fd(frames, n, STDERR_FILENO);
    if (logFd >= 0) {
        backtrace_symbols_fd(frames, n, logFd);
        close(logFd);
    }

    signal(sig, SIG_DFL);
    raise(sig);
}

// Installed once, early in main(), before anything can crash. A crash handler
// only runs on a crash, so this is always-on at no steady-state cost.
void installCrashHandler() {
    for (const int sig : {SIGSEGV, SIGABRT, SIGBUS, SIGILL, SIGFPE})
        signal(sig, crashHandler);
}

// Mirror of the `fprintf(stderr, "fatal: ...")` exception path (main()'s two
// std::exception catch blocks), additionally appending to the crash log so a
// fatal C++ exception leaves the SAME record a signal crash does. Runs in
// normal (non-signal) context, so plain buffered file I/O is fine here.
void logFatalException(const char* what) {
    std::fprintf(stderr, "fatal: %s\n", what);
    if (std::FILE* f = std::fopen(kCrashLogPath, "a")) {
        std::fprintf(f, "\n=== cwg2 FATAL EXCEPTION ===\nfatal: %s\n", what);
        std::fclose(f);
    }
}

// Also name the missing directory when a build link or an override is broken.
constexpr const char* kNoDataMsg =
    "cwg2: no game data. Pass --data /path/to/CWG2DATA (the directory "
    "containing SCENARIO/, CAMPAIGN/, SPREAD/...)";

// Palette-cycle period: one step per second, matching the original's 1s frame
// WM_TIMER driving render_CyclePalette (rate to be reconfirmed in Task 22).
constexpr double kPaletteCycleSeconds = 1.0;

// Resolve data and settings independently relative to the executable, even when launched
// from outside the checkout. --exec-dir only moves the settings (#119).
GameDataPaths resolveGamePaths(int argc, char** argv) {
    fs::path exeDir;
    if (char* base = SDL_GetBasePath()) {
        exeDir = base;
        SDL_free(base);
    }
    const auto root = cwg2::resolveDataDir(argc, argv, std::getenv("CWG2_DATA"), exeDir);
    if (exeDir.empty()) exeDir = root;
    return GameDataPaths{root, cwg2::resolveExecDir(argc, argv, std::getenv("CWG2_EXEC_DIR"), exeDir),
                         exeDir};
}

// Validates the root and its required subdirs. Returns exit code 2 (and prints)
// on failure, 0 on success.
int validateDataDir(const fs::path& root) {
    std::string missing;
    if (root.empty() || !fs::is_directory(root)) {
        missing = root.empty() ? "data directory (no path given)"
                               : "data directory " + root.string();
    } else if (!fs::is_directory(root / "SCENARIO")) {
        missing = (root / "SCENARIO").string();
    } else if (!fs::is_directory(root / "SPREAD")) {
        missing = (root / "SPREAD").string();
    } else if (!fs::is_directory(root / "PICS")) {
        missing = (root / "PICS").string();
    }
    if (!missing.empty()) {
        std::fprintf(stderr, "%s\nmissing: %s\n", kNoDataMsg, missing.c_str());
        return 2;
    }
    return 0;
}

// --scenario <stem>. Empty (not given) means "boot the normal shell".
std::string resolveScenarioArg(int argc, char** argv) {
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], "--scenario") == 0 && i + 1 < argc) return argv[i + 1];
    return {};
}

// --load-save <path>: Stage 9 Task 5 dev flag, mirroring --scenario -- boots
// straight into a RESTORED battle (LoadSaveShellScreen::doLoad()'s own
// mechanism, headlessly) instead of a fresh scenario. Mutually exclusive
// with --scenario (both populate the same `pendingBattle` local below; main()
// rejects giving both rather than picking one silently). Empty if not given.
std::string resolveLoadSaveArg(int argc, char** argv) {
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], "--load-save") == 0 && i + 1 < argc) return argv[i + 1];
    return {};
}

// --campaign <stem> (#176): the .CMP stem in CAMPAIGN/ to play headlessly, both seats AI. Empty if
// not given. --max-battles k bounds it (default 64, past the longest corpus path).
std::string resolveCampaignArg(int argc, char** argv) {
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], "--campaign") == 0 && i + 1 < argc) return argv[i + 1];
    return {};
}

// nullopt for a value that is not an integer >= 1.
std::optional<int> resolveMaxBattlesArg(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--max-battles") != 0 || i + 1 >= argc) continue;
        try {
            const int k = cwg2::parseInt(argv[i + 1], "--max-battles");
            return k >= 1 ? std::optional<int>(k) : std::nullopt;
        } catch (const std::exception&) {
            return std::nullopt;
        }
    }
    return 64;
}

// --side 0|1, default 0 (Confederate — scf.md "first_player side assignment").
int resolveSideArg(int argc, char** argv) {
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], "--side") == 0 && i + 1 < argc) return std::atoi(argv[i + 1]);
    return 0;
}

// --ai-side 0|1 (Stage 7 Task 15): dev-only headless AI seat, composing with
// --scenario/--side/--screenshot -- sets BattleState::aiControlled[N]=true
// directly, the SAME field ScenarioSelectScreen's real vs-AI entry lane
// writes, so a --scenario run can exercise the exact same AiTurnDriver
// wiring (battle_screen.h's own aiDriver_ citation) without going through
// any menu at all. Independent of --side (the HUMAN's chosen side); a
// second --ai-side seat (CvC) is out of scope per the owner's own decision,
// so this flag only ever takes one value. nullopt if not given.
std::optional<int> resolveAiSideArg(int argc, char** argv) {
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], "--ai-side") == 0 && i + 1 < argc) return std::atoi(argv[i + 1]);
    return std::nullopt;
}

// --screenshot <path.ppm>: the standard self-verification tool for battle-
// rendering fidelity work (composes with --scenario/--side). Empty if not
// given.
std::string resolveScreenshotArg(int argc, char** argv) {
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], "--screenshot") == 0 && i + 1 < argc) return argv[i + 1];
    return {};
}

// --combat-log <path> (Stage 8 W1-C): a dev/diagnostic session log (attacks,
// moves, turn/half transitions, morale breaks -- shell/combat_log.h) the
// owner asked for after a playtest he couldn't capture evidence from.
// Composes with EVERY other dev flag here (--scenario/--screenshot/--ai-side/
// --ai-ticks/--attack/--move/...) and with a normal windowed launch alike --
// same class of flag as --screenshot, just not mutually exclusive with the
// non-headless path. Empty if not given (logging stays off, zero overhead).
std::string resolveCombatLogArg(int argc, char** argv) {
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], "--combat-log") == 0 && i + 1 < argc) return argv[i + 1];
    return {};
}

// --grind-unit <unitId>: main.cpp's own standing dev harness (Stage 8,
// shell/attack_grind.h) -- an autonomous attack-grind driver with a
// per-attack trajectory printout, the process-improvement the owner
// approved after four gameplay-visible bugs this stage were invisible to
// shard-review and obvious the moment anyone printed a real trajectory.
// `unitId` is the ROSTER id (the .UDT id column, the id the owner sees on
// the panel), NOT a state.units index. nullopt if not given (every other
// --grind-* flag below is then inert). Composes with --data/--scenario the
// SAME way --screenshot does (a dev flag needing a loaded battle); does NOT
// compose with --screenshot itself -- see main()'s own dispatch citation.
std::optional<int> resolveGrindUnitArg(int argc, char** argv) {
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], "--grind-unit") == 0 && i + 1 < argc) return std::atoi(argv[i + 1]);
    return std::nullopt;
}

// --grind-attacker <unitId>: the ROSTER id of the attacker; nullopt (the
// default) lets runAttackGrind pick the nearest living enemy unit itself
// (attack_grind.h's own nearestLivingEnemy citation).
std::optional<int> resolveGrindAttackerArg(int argc, char** argv) {
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], "--grind-attacker") == 0 && i + 1 < argc) return std::atoi(argv[i + 1]);
    return std::nullopt;
}

// --grind-attacks N: how many attacks to run, default 1 (matching --ai-
// ticks/--end-turn's own "0/1 if not given" precedent -- a bare
// --grind-unit with no count still does SOMETHING useful, one real attack).
int resolveGrindAttacksArg(int argc, char** argv) {
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], "--grind-attacks") == 0 && i + 1 < argc) return std::atoi(argv[i + 1]);
    return 1;
}

// --grind-seed N: default 1 (the SAME fixed-not-random default every other
// headless dev flag in this file uses, --screenshot's own rngSeed=1
// citation) -- deterministic unless the caller asks for a different stream.
uint32_t resolveGrindSeedArg(int argc, char** argv) {
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], "--grind-seed") == 0 && i + 1 < argc)
            return static_cast<uint32_t>(std::strtoul(argv[i + 1], nullptr, 10));
    return 1;
}

// --grind-charge-rolls N supplies planCharge's roll count for each forced Charge.
std::optional<int> resolveGrindChargeRollsArg(int argc, char** argv, bool charge) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--grind-charge-rolls") != 0) continue;
        if (!charge || i + 1 >= argc) return std::nullopt;
        try {
            const int rolls = cwg2::parseInt(argv[i + 1], "--grind-charge-rolls");
            if (rolls >= 0 && rolls <= 5) return rolls;
        } catch (const std::exception&) {
            return std::nullopt;
        }
        return std::nullopt;
    }
    return 0;
}

// --end-turn N: dev-only override for --screenshot mode (Stage 6 Task 7's
// own self-verification need, same class of flag as --scroll) -- drives
// TurnController::endHalf() N times via the SAME Cmd/Ctrl-T accelerator path
// a real keypress uses, before the dump, so a fidelity pass can diff a
// half-1 screenshot against a half-2/turn-2 one without a live window. 0 if
// not given.
int resolveEndTurnArg(int argc, char** argv) {
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], "--end-turn") == 0 && i + 1 < argc) return std::atoi(argv[i + 1]);
    return 0;
}

// --ai-ticks N (Stage 7 Task 15): dev-only override for --screenshot mode,
// same class of flag as --end-turn -- pumps up to N of BattleScreen::
// update()'s own AI-driving frames (composing with --ai-side/--end-turn),
// dismissing any modal that opens along the way with Enter exactly like a
// human watching a vs-AI battle would (ai_battle_e2e_test.cpp's own
// pumpAiHalf citation -- the SAME production wiring, not a parallel
// mechanism). Lets a fidelity pass capture an AI half mid-flight (units
// visibly moved, the "Opponent Issuing Orders"/"Enemy Troops Moving"
// message-bar text live, ...) rather than only ever the settled-after-
// the-whole-half state. 0 if not given.
int resolveAiTicksArg(int argc, char** argv) {
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], "--ai-ticks") == 0 && i + 1 < argc) return std::atoi(argv[i + 1]);
    return 0;
}

// --menubar [col] (Stage 6 Task 14): show the battle menu bar for a screenshot.
// Bare "--menubar" -> -1 (bar shown, no dropdown); "--menubar N" -> drop column
// N (0=File .. 5=Help). -2 = flag absent (bar stays hidden).
int resolveMenuBarArg(int argc, char** argv) {
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], "--menubar") == 0) {
            // A following token that parses as a column index opens that menu.
            if (i + 1 < argc && argv[i + 1][0] >= '0' && argv[i + 1][0] <= '9')
                return std::atoi(argv[i + 1]);
            return -1;
        }
    return -2;
}

// col,row dev-flag parser, shared by --scroll/--move/--select (Stage 6 Task
// 8.5 quality-review fold-in: the three were byte-identical copies save for
// the flag name). `name` is the literal flag (e.g. "--scroll"); nullopt if
// not given or malformed.
//
// --scroll (Round-3 Item 3, rail render-debug): moves the camera to an
// arbitrary hex before the dump, since the normal auto-select camera-
// centering only ever lands on the selected unit's own hex and most of the
// map is otherwise unreachable from this headless flag alone.
// --move (Stage 6 Task 8): drives the selected unit's move order through
// BattleScreen::devIssueMove (the SAME rules::executeMove path a real
// left-click uses) before the dump, so a fidelity pass can diff a before/
// after screenshot pair headlessly.
// --select (Stage 6 Task 8.5): selects that hex's first occupant directly
// via BattleScreen::devSelectHex, before --formation/--digin/--rest run, so
// a fidelity pass can target a SPECIFIC unit (e.g. a cavalry unit for the
// mount/dismount screenshot) instead of whatever auto-select's own org/
// class priority scan lands on.
std::optional<std::pair<int, int>> resolveColRowArg(int argc, char** argv, const char* name) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], name) != 0 || i + 1 >= argc) continue;
        const std::string arg = argv[i + 1];
        const size_t comma = arg.find(',');
        if (comma == std::string::npos) return std::nullopt;
        return std::make_pair(std::atoi(arg.substr(0, comma).c_str()),
                              std::atoi(arg.substr(comma + 1).c_str()));
    }
    return std::nullopt;
}

// --formation / --digin / --rest: dev-only boolean overrides for
// --screenshot mode (Stage 6 Task 8.5's own self-verification need) --
// drive the selected unit's formation toggle / dig-in / rest-modal-open
// through the SAME BattleScreen paths a real button click/hotkey uses,
// before the dump. --rest only OPENS the ladder modal (doesn't confirm a
// tier) -- gameplay.md's `36-resupply-modal.png` is itself the fidelity
// target, not the post-confirm state.
bool hasFlag(int argc, char** argv, const char* name) {
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], name) == 0) return true;
    return false;
}

// Dumps fb through the master palette as a binary PPM (P6) -- no SDL surface
// needed, so --screenshot mode never has to touch SDL at all (see its own
// call site: the whole point is running in environments with no real display,
// and even the dummy video driver is one dependency fewer to worry about).
// Caller must have already applied the live palette (ctx.palette.applyTo(fb))
// so fb.palette() reflects the current screen's colors.
void writePpm(const IndexedFramebuffer& fb, const std::string& path) {
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) throw std::runtime_error("cwg2: could not open " + path + " for writing");
    std::fprintf(f, "P6\n%d %d\n255\n", IndexedFramebuffer::kWidth, IndexedFramebuffer::kHeight);
    for (int y = 0; y < IndexedFramebuffer::kHeight; ++y) {
        for (int x = 0; x < IndexedFramebuffer::kWidth; ++x) {
            const Color c = fb.palette(fb.pixel(x, y));
            const uint8_t rgb[3] = {c.r, c.g, c.b};
            std::fwrite(rgb, 1, 3, f);
        }
    }
    std::fclose(f);
}

// Headless dev flag: boot straight into the battle screen with no SDL
// subsystem at all (BattleScreen and everything it touches is SDL-free —
// only the interactive main loop below needs a window/renderer/audio
// device), dismiss the turn-open modal the same way a real Enter keypress
// would, render a few frames so enter()'s camera/HUD state settles, and dump
// the framebuffer. Exits 0 on success so it's script-friendly (a CI
// self-check, or an agent's own fidelity-review loop) without ever opening a
// window.
int runScreenshotMode(const GameDataPaths& paths, BattleModel model, const std::string& outPath,
                      std::optional<std::pair<int, int>> scroll = std::nullopt, int endTurns = 0,
                      std::optional<std::pair<int, int>> move = std::nullopt,
                      std::optional<std::pair<int, int>> select = std::nullopt, bool formation = false,
                      bool digin = false, bool rest = false,
                      std::optional<std::pair<int, int>> attack = std::nullopt, uint32_t rngSeed = 1,
                      bool tent = false, bool casualty = false, bool endgame = false,
                      int menuBarCol = -2, bool briefing = false, int aiTicks = 0,
                      CombatLog* combatLog = nullptr) {
    // The headless runner plays with explicit rules preferences equal to the shell's
    // no-prefs-file defaults: Beginner (difficulty 0) and Line of Fire on. Every other
    // field keeps its Prefs default, which is also what each null-prefs fallback reads.
    cwg2::Prefs headlessPrefs;
    headlessPrefs.difficulty = cwg2::Difficulty::Beginner;
    headlessPrefs.lineOfFire = true;
    AppContext ctx;
    ctx.prefs = &headlessPrefs;
    // Stage 8 W1-C: threaded straight onto ctx, same borrowed-pointer
    // contract as ctx.sfx/ctx.music (main()'s own combatLogPtr citation on
    // why this may be nullptr).
    ctx.combatLog = combatLog;
    ctx.paths = paths;  // execDir from resolveGamePaths (#119)

    auto fontSheet = cwg2::loadLbm(ctx.paths.picsDir() / "FONTS.LBM");
    ctx.menuFont = std::make_unique<FontAtlas>(FontAtlas::carve(fontSheet, cwg2::kMenuFontSpec));
    ctx.smallFont = std::make_unique<FontAtlas>(FontAtlas::carve(fontSheet, cwg2::kSmallFontSpec));
    ctx.nameplateFont =
        std::make_unique<FontAtlas>(FontAtlas::carve(fontSheet, cwg2::kNameplateFontSpec));
    ctx.terrainDataFont =
        std::make_unique<FontAtlas>(FontAtlas::carve(fontSheet, cwg2::kTerrainDataFontSpec));
    // No cursor, no renderer, no music — none of BattleScreen's own
    // render/update path dereferences these unconditionally (they're all
    // guarded the same way the real main loop's absence-tolerant paths are).

    ctx.pendingBattle = std::make_unique<BattleModel>(std::move(model));

    ScreenManager screens([&ctx, rngSeed](GamePhase p) -> std::unique_ptr<Screen> {
        if (p == GamePhase::Battle && ctx.pendingBattle) {
            BattleModel m = std::move(*ctx.pendingBattle);
            ctx.pendingBattle.reset();
            // Stage 6 Task 10 Commit D: a FIXED seed (not the interactive
            // main loop's own true-random default) -- headless screenshot
            // runs must be reproducible, not flaky. Stage 7 Task 15: the SAME
            // fixed value seeds aiChanceRng_ too (BattleScreen's own
            // constructor citation) -- a --ai-side screenshot run needs the
            // AI's own stream reproducible for the identical reason.
            return std::make_unique<BattleScreen>(std::move(m), rngSeed, rngSeed);
        }
        return nullptr;
    });
    ctx.screens = &screens;
    screens.requestPhase(GamePhase::Battle);
    screens.applyPending(ctx);  // BattleScreen::enter() -- opens the turn modal

    // Dismiss the turn-open modal exactly like a real Enter keypress
    // (notice.h: "Escape/Enter/Space close the box") -- this is what selects
    // the player's first at-start unit and fills the HUD panel/minimap dots.
    screens.handleEvent(ctx, UiEvent::key(UiKey::Enter));

    // --end-turn dev override (Stage 6 Task 7): the SAME Cmd/Ctrl-T
    // accelerator path a real keypress drives, then drain any modal chain
    // (the turn-start modal, and a possible combined reinforcement-arrival
    // modal after it -- battle_screen.cpp's own citation) exactly like a
    // player pressing Enter repeatedly would, before moving to the next
    // requested half. FIX (Stage 7 Task 15 smoke-testing find): T itself
    // opens the BULK-RESUPPLY modal FIRST (endTurn(), Stage 6 Task 8.5), not
    // turnModal_ -- the guard below now also drains resupplyModalOpen(), and
    // drains whatever the PREVIOUS iteration's own end-of-half transition
    // left open BEFORE pressing T again (handleEvent's own turnModal_ guard
    // swallows every other event, T included, while a modal owns input --
    // ai_battle_e2e_test.cpp's own humanNoopHalf hit this same bug first).
    // Previously this loop's guard checked ONLY turnModalOpen(), so it broke
    // immediately without ever confirming the resupply modal -- every
    // --end-turn call past the first silently no-op'd.
    for (int i = 0; i < endTurns; ++i) {
        for (int guard = 0; guard < 4; ++guard) {
            auto* battle = dynamic_cast<BattleScreen*>(screens.current());
            if (!battle || !battle->turnModalOpen()) break;
            screens.handleEvent(ctx, UiEvent::key(UiKey::Enter));
            if (battle->modalOkFlashing()) screens.update(ctx, 1.0);
        }
        screens.handleEvent(ctx, UiEvent::ctrl('T'));
        for (int guard = 0; guard < 4; ++guard) {
            auto* battle = dynamic_cast<BattleScreen*>(screens.current());
            if (!battle || (!battle->turnModalOpen() && !battle->resupplyModalOpen())) break;
            screens.handleEvent(ctx, UiEvent::key(UiKey::Enter));
            auto* after = dynamic_cast<BattleScreen*>(screens.current());
            if (after && after->modalOkFlashing()) screens.update(ctx, 1.0);  // the ladder OK's flash (#280)
        }
    }

    // --ai-ticks N (Stage 7 Task 15): pumps up to N of BattleScreen::
    // update()'s own AI-driving frames, dismissing any modal that opens
    // along the way (attack-result, handover) with Enter exactly like a
    // human watching a vs-AI battle would -- resolveAiTicksArg's own
    // citation. A no-op if the current side isn't AI-controlled (update()'s
    // own aiControlled(currentSide) gate).
    for (int i = 0; i < aiTicks; ++i) {
        auto* battle = dynamic_cast<BattleScreen*>(screens.current());
        if (!battle) break;
        if ((battle->turnModalOpen() || battle->resupplyModalOpen() || battle->attackQuestionModalOpen()) &&
            !battle->modalOkFlashing()) {
            screens.handleEvent(ctx, UiEvent::key(UiKey::Enter));
        } else {
            screens.update(ctx, 1.0 / 30.0);
        }
    }

    // --select dev override (Stage 6 Task 8.5): targets a SPECIFIC unit
    // (e.g. a cavalry unit for the mount/dismount screenshot) before
    // --move/--formation/--digin/--rest below, all of which act on
    // whatever's currently selected.
    if (select) {
        if (auto* battle = dynamic_cast<BattleScreen*>(screens.current()))
            battle->devSelectHex(select->first * 100 + select->second);
    }

    // --move dev override (Stage 6 Task 8): drives one move order through
    // the SAME path a real left-click uses, before --scroll (below) so
    // --scroll can still win as the final camera override for debugging.
    if (move) {
        if (auto* battle = dynamic_cast<BattleScreen*>(screens.current())) {
            const OrderResult r = battle->devIssueMove(move->first, move->second);
            std::fprintf(stderr, "--move %d,%d: %s%s%s\n", move->first, move->second,
                        r.ok ? "ok" : "rejected", r.reason.empty() ? "" : " -- ", r.reason.c_str());
        }
    }

    // --attack dev override (Stage 6 Task 10 Commit D): drives one attack
    // order through the SAME path a real left-click on an enemy hex uses
    // (devIssueAttack -> presentAttackResult, so the result modal renders
    // in the settle-frame screenshot too, not just the state mutation).
    if (attack) {
        if (auto* battle = dynamic_cast<BattleScreen*>(screens.current())) {
            const AttackResult r = battle->devIssueAttack(ctx, attack->first, attack->second);
            // --attack captures the first question or report after the shot, even without video.
            for (int i = 0; i < 2 && battle->shellAnimating(); ++i) screens.update(ctx, .300);
            std::fprintf(stderr, "--attack %d,%d: %s%s%s\n", attack->first, attack->second,
                        r.ok ? "ok" : "rejected", r.reason.empty() ? "" : " -- ", r.reason.c_str());
        }
    }

    // --formation/--digin/--rest dev overrides (Stage 6 Task 8.5): same
    // class of flag, driving the SAME order paths a real button click/
    // hotkey uses.
    if (formation) {
        if (auto* battle = dynamic_cast<BattleScreen*>(screens.current())) {
            const OrderResult r = battle->devIssueFormationToggle();
            std::fprintf(stderr, "--formation: %s%s%s\n", r.ok ? "ok" : "rejected",
                        r.reason.empty() ? "" : " -- ", r.reason.c_str());
        }
    }
    if (digin) {
        if (auto* battle = dynamic_cast<BattleScreen*>(screens.current())) {
            const OrderResult r = battle->devIssueDigIn(ctx);
            std::fprintf(stderr, "--digin: %s%s%s\n", r.ok ? "ok" : "rejected",
                        r.reason.empty() ? "" : " -- ", r.reason.c_str());
        }
    }
    if (rest) {
        if (auto* battle = dynamic_cast<BattleScreen*>(screens.current())) battle->devOpenRestModal(ctx);
    }

    // Stage 6 Task 13 overlay screenshots (--tent/--casualty/--endgame): open
    // the mid-battle/endgame overlay so the settle-frame dump captures it over
    // the battle. Mutually exclusive in practice (each is its own run vs an
    // oracle capture); if more than one is passed the last one wins, matching
    // openCommandTent/openCasualtyReport/openEndgameReport's own single-overlay
    // ownership.
    if (tent) {
        if (auto* battle = dynamic_cast<BattleScreen*>(screens.current())) battle->devOpenCommandTent(ctx);
    }
    if (casualty) {
        if (auto* battle = dynamic_cast<BattleScreen*>(screens.current()))
            battle->devOpenCasualtyReport(ctx);
    }
    if (endgame) {
        if (auto* battle = dynamic_cast<BattleScreen*>(screens.current()))
            battle->devOpenEndgameReport(ctx);
    }
    // --briefing: open the objectives-report briefing overlay (same screen +
    // FULL_A.LBM text box as the pre-battle briefing) so its right margin can
    // be measured in the settle-frame dump.
    if (briefing) {
        if (auto* battle = dynamic_cast<BattleScreen*>(screens.current()))
            battle->devOpenObjectivesReport(ctx);
    }
    // --menubar [col]: -2 = flag absent; -1 = show the bar closed; >=0 = drop
    // that column (Stage 6 Task 14's bar-closed/open/menu-dropped screenshots).
    if (menuBarCol >= -1) {
        if (auto* battle = dynamic_cast<BattleScreen*>(screens.current()))
            battle->devShowMenuBar(menuBarCol);
    }

    // --scroll dev override (Round-3 Item 3): applied AFTER the auto-select's
    // own camera-centering above, so it sticks for the settle-frame renders
    // below rather than being immediately overwritten.
    if (scroll) {
        if (auto* battle = dynamic_cast<BattleScreen*>(screens.current())) {
            if (Camera* cam = battle->devCamera()) cam->scrollTo(scroll->first, scroll->second);
        }
    }

    IndexedFramebuffer fb;
    // A few settle frames (enter()'s own camera-centering already happened,
    // but this matches the real loop's steady-state render path exactly
    // rather than special-casing a single render() call).
    for (int i = 0; i < 3; ++i) {
        screens.update(ctx, 1.0 / 30.0);
        screens.applyPending(ctx);
        screens.render(ctx, fb);
    }
    ctx.palette.applyTo(fb);
    writePpm(fb, outPath);
    std::fprintf(stderr, "wrote %s\n", outPath.c_str());
    return 0;
}

// Placeholder screen for every phase until Tasks 16-21 land the real ones:
// clears the framebuffer and quits on Escape. Proves the shell loop end to end.
struct BlankScreen : Screen {
    GamePhase phase_;
    explicit BlankScreen(GamePhase p) : phase_(p) {}
    GamePhase phase() const override { return phase_; }
    void enter(AppContext&) override {}
    void handleEvent(AppContext& ctx, const UiEvent& e) override {
        if (e.type == UiEvent::KeyDown && e.keycode == UiKey::Escape)
            ctx.quitRequested = true;
    }
    void render(AppContext&, IndexedFramebuffer& fb) override { fb.clear(40); }
};

// SDL keysym -> UiKey for the keys the shell widgets consume; UiKey::None for
// everything else (those flow through SDL_TEXTINPUT as characters instead).
// `mod` is the live SDL modifier mask (e.key.keysym.mod): a letter becomes
// UiKey::Ctrl (the original's FCONTROL accelerators; keyEvent puts the letter
// in UiEvent::ch) only when Ctrl or Cmd (SDL's "GUI" key) is held. A bare
// letter stays UiKey::None so it still reaches edit boxes via SDL_TEXTINPUT
// like every other printable key, unaffected by this table.
UiKey mapKey(SDL_Keycode k, Uint16 mod) {
    // Accelerator 107's Display bindings require Ctrl/Cmd without Shift or Alt.
    const bool displayCtrl = (mod & (KMOD_CTRL | KMOD_GUI)) && !(mod & (KMOD_SHIFT | KMOD_ALT));
    if (k == SDLK_m || k == SDLK_o) return displayCtrl ? UiKey::Ctrl : UiKey::None;
    if (k >= SDLK_F2 && k <= SDLK_F7 && displayCtrl)
        return static_cast<UiKey>(int(UiKey::CtrlF2) + (k - SDLK_F2));
    if (k >= SDLK_F2 && k <= SDLK_F12 && !(mod & (KMOD_SHIFT | KMOD_CTRL | KMOD_GUI | KMOD_ALT)))
        return static_cast<UiKey>(int(UiKey::F2) + (k - SDLK_F2));
    if (k >= SDLK_a && k <= SDLK_z) return (mod & (KMOD_CTRL | KMOD_GUI)) ? UiKey::Ctrl : UiKey::None;
    switch (k) {
        case SDLK_TAB: return UiKey::Tab;
        case SDLK_RETURN:
        case SDLK_KP_ENTER: return UiKey::Enter;
        case SDLK_ESCAPE: return UiKey::Escape;
        case SDLK_SPACE: return UiKey::Space;
        case SDLK_LEFT: return UiKey::Left;
        case SDLK_RIGHT: return UiKey::Right;
        case SDLK_UP: return UiKey::Up;
        case SDLK_DOWN: return UiKey::Down;
        case SDLK_HOME: return UiKey::Home;
        case SDLK_END: return UiKey::End;
        case SDLK_PAGEUP: return UiKey::PageUp;
        case SDLK_PAGEDOWN: return UiKey::PageDown;
        case SDLK_BACKSPACE: return UiKey::Backspace;
        case SDLK_DELETE: return UiKey::Delete;
        default: return UiKey::None;
    }
}

void saveScreenshot(const std::vector<uint32_t>& rgba, int& counter) {
    // rgba is filled during render; before the first frame it is empty. Skip
    // rather than build a surface over a short buffer.
    const size_t need = static_cast<size_t>(IndexedFramebuffer::kWidth) *
                        IndexedFramebuffer::kHeight;
    if (rgba.size() < need) return;
    SDL_Surface* surf = SDL_CreateRGBSurfaceWithFormatFrom(
        const_cast<uint32_t*>(rgba.data()), IndexedFramebuffer::kWidth,
        IndexedFramebuffer::kHeight, 32, IndexedFramebuffer::kWidth * 4,
        SDL_PIXELFORMAT_RGBA32);
    if (!surf) return;
    char name[32];
    std::snprintf(name, sizeof(name), "cwg2-shot-%03d.bmp", counter++);
    const int rc = SDL_SaveBMP(surf, name);
    SDL_FreeSurface(surf);
    if (rc != 0)
        std::fprintf(stderr, "screenshot %s failed: %s\n", name, SDL_GetError());
    else
        std::fprintf(stderr, "wrote %s\n", name);
}

}  // namespace

int main(int argc, char** argv) {
    installCrashHandler();  // before anything can crash -- dumps a backtrace to
                            // stderr + cwg2-crash.log on a fatal signal
    const GameDataPaths gamePaths = resolveGamePaths(argc, argv);
    if (int code = validateDataDir(gamePaths.root); code != 0) return code;

    // --scenario <stem> [--side 0|1]: skip intro/credits/menu/briefing and
    // boot straight into the battlefield (Stage 5 Task 10 dev flag; Task
    // 10.5 added BriefingScreen between select and Battle, but this flag
    // deliberately still goes straight to Battle — its whole purpose is
    // bypassing everything before the map). Resolved and loaded BEFORE SDL
    // init so a bad stem exits(2) with no window ever opened, matching
    // validateDataDir's own failure path.
    const std::string scenarioArg = resolveScenarioArg(argc, argv);
    std::optional<BattleModel> pendingBattle;
    if (!scenarioArg.empty()) {
        const fs::path manifest = cwg2::findScenarioManifestByStem(gamePaths, scenarioArg);
        if (manifest.empty()) {
            std::fprintf(stderr, "cwg2: no scenario named '%s' in %s\n", scenarioArg.c_str(),
                        gamePaths.scenarioDir().string().c_str());
            return 2;
        }
        try {
            ScenarioSet set = cwg2::loadScenarioSet(gamePaths, manifest);
            const int side = resolveSideArg(argc, argv);
            BattleModel model(std::move(set));
            model.playerSide = side;
            // --ai-side (Stage 7 Task 15): headlessly composes with the
            // --scenario dev path -- see resolveAiSideArg's own citation.
            if (const std::optional<int> aiSide = resolveAiSideArg(argc, argv);
                aiSide && (*aiSide == 0 || *aiSide == 1)) {
                model.state.aiControlled[static_cast<size_t>(*aiSide)] = true;
            }
            pendingBattle = std::move(model);
        } catch (const std::exception& e) {
            std::fprintf(stderr, "cwg2: %s\n", e.what());
            return 2;
        }
    }

    // Shared UI/CLI validation runs before SDL initialization. Screenshot
    // and grind diagnostics still use their explicit seeds, not continuation.
    const std::string loadSaveArg = resolveLoadSaveArg(argc, argv);
    std::optional<BattleScreenRestore> pendingRestore;
    std::optional<cwg2::CampaignRun> pendingCampaign;  // Stage 39: a campaign battle's save resumes it
    if (!loadSaveArg.empty()) {
        if (!scenarioArg.empty()) {
            std::fprintf(stderr, "cwg2: --load-save and --scenario are mutually exclusive\n");
            return 2;
        }
        std::string err;
        const std::optional<SaveGame> sg = cwg2::loadSaveFile(loadSaveArg, &err);
        if (!sg) {
            std::fprintf(stderr, "cwg2: --load-save: %s\n", err.c_str());
            return 2;
        }
        const fs::path manifest = cwg2::findScenarioManifestByStem(gamePaths, sg->scenarioStem);
        if (manifest.empty()) {
            std::fprintf(stderr, "cwg2: --load-save: no scenario named '%s' in %s\n",
                        sg->scenarioStem.c_str(), gamePaths.scenarioDir().string().c_str());
            return 2;
        }
        try {
            cwg2::RestoredSave restored = cwg2::restoreSave(gamePaths, manifest, *sg);
            pendingCampaign = std::move(restored.campaign);
            pendingBattle = std::move(restored.battle.model);
            pendingRestore = std::move(restored.battle.screen);
        } catch (const std::exception& e) {
            std::fprintf(stderr, "cwg2: %s\n", e.what());
            return 2;
        }
    }

    const std::string screenshotPath = resolveScreenshotArg(argc, argv);

    // --combat-log (Stage 8 W1-C): opened here, once, regardless of which
    // path below actually runs (headless --screenshot dev mode or the real
    // windowed session) -- resolveCombatLogArg's own citation. The header
    // states whatever launch-time facts are already known at this point:
    // the scenario/sides if --scenario was given (a plain windowed launch
    // with no --scenario boots to the main menu with nothing chosen yet, so
    // the log just says so), and the fixed seed runScreenshotMode always
    // uses (main.cpp's own "/*rngSeed=*/1" literal below) when this IS a
    // --screenshot run -- the real windowed path's own BattleScreen seed is
    // a genuine std::random_device draw main() never captures, so it's
    // omitted rather than guessed (this function's own "do not invent" norm).
    CombatLog combatLog;
    const std::string combatLogPath = resolveCombatLogArg(argc, argv);
    if (!combatLogPath.empty()) {
        std::string header = "# combat-log opened";
        if (pendingBattle) {
            header += " scenario=\"" + pendingBattle->set.info.fullName + "\"" +
                      " side0=" + (pendingBattle->state.aiControlled[0] ? "ai" : "human") +
                      " side1=" + (pendingBattle->state.aiControlled[1] ? "ai" : "human");
            if (!screenshotPath.empty()) header += " seed=1";
            header += " " + cwg2::describeVpRules(pendingBattle->state.vpRules);
        } else {
            header += " (no scenario preloaded yet -- interactive main-menu flow)";
        }
        combatLog.open(combatLogPath, header);
    }
    CombatLog* combatLogPtr = combatLog.isOpen() ? &combatLog : nullptr;

    // --grind-unit (Stage 8, shell/attack_grind.h): the standing autonomous
    // attack-grind dev harness. Checked BEFORE --screenshot -- the two are
    // both "headless dev entry point given a loaded --scenario" but grind
    // never renders a frame, so if both are somehow given, grind wins and
    // returns without ever reaching the screenshot path (documented
    // ordering, not expected to matter in practice -- no real workflow
    // passes both). Loads its own gamedata tables straight from `root`
    // (the SAME loader calls BattleScreen::enter() uses) since
    // runAttackGrind itself does no file I/O (attack_grind.h's own
    // citation -- keeps it testable purely in-memory).
    if (const std::optional<int> grindUnitId = resolveGrindUnitArg(argc, argv)) {
        if (!pendingBattle) {
            std::fprintf(stderr, "cwg2: --grind-unit requires --scenario <stem>\n");
            return 2;
        }
        const bool charge = hasFlag(argc, argv, "--grind-charge");
        const auto rolls = resolveGrindChargeRollsArg(argc, argv, charge);
        if (!rolls) {
            std::fprintf(stderr, "cwg2: --grind-charge-rolls requires --grind-charge and an integer from 0 to 5\n");
            return 2;
        }
        try {
            const cwg2::SpreadTable unitTypes = cwg2::loadSpreadTable(gamePaths.spreadDir() / "UNITTYPE.TXT");
            const cwg2::SpreadTable weapons = cwg2::loadSpreadTable(gamePaths.spreadDir() / "WEAPON.TXT");
            const cwg2::TerrFxTable terrFx = cwg2::loadTerrFx(gamePaths.spreadDir() / "TERRFX.TXT");
            const cwg2::TransFxTable transFx = cwg2::loadTransFx(gamePaths.spreadDir() / "TRANSFX.TXT");
            const cwg2::TileInfoTable tileInfo = cwg2::loadTileInfo(gamePaths.spreadDir() / "TILEINFO.TXT");
            const GrindRequest request{.defenderRosterId = *grindUnitId,
                                       .attackerRosterId = resolveGrindAttackerArg(argc, argv),
                                       .attacks = resolveGrindAttacksArg(argc, argv),
                                       .seed = resolveGrindSeedArg(argc, argv),
                                       .charge = charge,
                                       .chargeRolls = *rolls};
            const GrindRunResult gr = runAttackGrind(std::move(*pendingBattle), unitTypes, weapons, terrFx,
                                                     transFx, tileInfo, request);
            if (!gr.ok) {
                std::fprintf(stderr, "%s\n", gr.error.c_str());
                return 2;
            }
            for (const std::string& line : gr.lines) std::fprintf(stdout, "%s\n", line.c_str());
            return 0;
        } catch (const std::exception& e) {
            logFatalException(e.what());
            return 1;
        }
    }

    // --play-to-end / --campaign (#176, shell/headless_battle.h): headless AI-vs-AI dev runs, no SDL.
    // --play-to-end plays the --scenario battle to its end; --campaign chains a
    // campaign's battles through campaign_run, one line per battle. Fixed seeds (--grind-seed, default 1).
    const std::string campaignArg = resolveCampaignArg(argc, argv);
    if (hasFlag(argc, argv, "--play-to-end") || !campaignArg.empty()) {
        AppContext ctx;
        ctx.paths = gamePaths;
        ctx.combatLog = combatLogPtr;
        const uint32_t seed = resolveGrindSeedArg(argc, argv);
        try {
            if (!campaignArg.empty()) {
                const std::optional<int> maxBattles = resolveMaxBattlesArg(argc, argv);
                if (!maxBattles) {
                    std::fprintf(stderr, "cwg2: --max-battles takes an integer of at least 1\n");
                    return 2;
                }
                const fs::path cmp = cwg2::resolveSiblingCaseInsensitive(gamePaths.campaignDir(), campaignArg + ".CMP");
                const cwg2::HeadlessCampaignResult r = cwg2::playCampaign(
                    ctx, cmp, resolveSideArg(argc, argv), *maxBattles, seed);
                for (const auto& b : r.battles) std::fprintf(stdout, "%s\n", cwg2::describeCampaignBattle(b).c_str());
                if (!r.error.empty()) {
                    std::fprintf(stderr, "cwg2: --campaign: %s\n", r.error.c_str());
                    return 1;
                }
                return 0;
            }
            if (scenarioArg.empty()) {  // a --load-save battle would need its restore bundle (RNG, AI plans)
                std::fprintf(stderr, "cwg2: --play-to-end requires --scenario <stem>\n");
                return 2;
            }
            const int side = pendingBattle->playerSide;
            const cwg2::HeadlessBattleResult r =
                cwg2::playBattleToEnd(ctx, std::move(*pendingBattle), seed, seed + 1);
            if (!r.ended) {
                std::fprintf(stderr, "cwg2: --play-to-end: %s\n", r.error.c_str());
                return 1;
            }
            std::fprintf(stdout, "side %d: turn %d, %d halves, %s (tier %d, column %d), vp %d/%d, killed %d/%d\n",
                         side, r.turn, r.halves, r.grade.label.c_str(), r.grade.tier, r.column, r.vp[0], r.vp[1],
                         r.losses.killed[0], r.losses.killed[1]);
            return 0;
        } catch (const std::exception& e) {
            logFatalException(e.what());
            return 1;
        }
    }

    if (!screenshotPath.empty()) {
        if (!pendingBattle) {
            std::fprintf(stderr, "cwg2: --screenshot requires --scenario <stem>\n");
            return 2;
        }
        try {
            return runScreenshotMode(gamePaths, std::move(*pendingBattle), screenshotPath,
                                     resolveColRowArg(argc, argv, "--scroll"), resolveEndTurnArg(argc, argv),
                                     resolveColRowArg(argc, argv, "--move"),
                                     resolveColRowArg(argc, argv, "--select"),
                                     hasFlag(argc, argv, "--formation"), hasFlag(argc, argv, "--digin"),
                                     hasFlag(argc, argv, "--rest"), resolveColRowArg(argc, argv, "--attack"),
                                     /*rngSeed=*/1, hasFlag(argc, argv, "--tent"),
                                     hasFlag(argc, argv, "--casualty"), hasFlag(argc, argv, "--endgame"),
                                     resolveMenuBarArg(argc, argv), hasFlag(argc, argv, "--briefing"),
                                     resolveAiTicksArg(argc, argv), combatLogPtr);
        } catch (const std::exception& e) {
            logFatalException(e.what());
            return 1;
        }
    }

    try {
        cwg2::sdl::Init videoInit(SDL_INIT_VIDEO);  // required
        // Audio is optional: a machine with no device must still run the shell
        // (music failure never kills it). MusicPlayer self-disables at play()
        // if the subsystem is down.
        std::optional<cwg2::sdl::Init> audioInit;
        try {
            audioInit.emplace(SDL_INIT_AUDIO);
        } catch (const std::exception& e) {
            std::fprintf(stderr, "audio unavailable: %s — music disabled\n",
                         e.what());
        }

        SDL_DisplayMode dm{};
        SDL_GetCurrentDisplayMode(0, &dm);
        int scale = cwg2::integerScaleFactor(dm.w, dm.h);
        // Leave headroom for the menu bar and dock (matches the demo tweak).
        if (scale > 1 && IndexedFramebuffer::kHeight * scale > dm.h * 9 / 10) --scale;

        std::string windowTitle = cwg2::Screen::kDefaultTitle;
        auto window = cwg2::sdl::createWindow(windowTitle.c_str(),
                                              IndexedFramebuffer::kWidth * scale,
                                              IndexedFramebuffer::kHeight * scale);
        auto renderer = cwg2::sdl::createRenderer(window.get());
        // A 640x480 LOGICAL size: SDL scales the framebuffer texture up to the
        // drawable AND remaps every mouse EVENT into 640x480 space itself, so
        // the event loop below uses e.*.x/y as framebuffer coordinates with no
        // division of its own. This replaces the earlier "divide window points
        // by `scale`" mapping, which silently broke when Homebrew swapped SDL2
        // for sdl2-compat (SDL2 API over SDL3, 2026-09): under a HIGHDPI window
        // that layer reports event coordinates in physical pixels, not window
        // points (measured: 2x on a Retina display), so every click landed
        // outside the 640x480 framebuffer and no button responded. Letting the
        // renderer own the mapping is correct under both SDL2 and the compat
        // layer. Two consequences elsewhere: SDL_GetMouseState is NOT remapped
        // (it stays in window points under real SDL2 and in whatever space the
        // layer chooses), so the wheel and cursor paths below use the last
        // remapped motion position instead; and playSmk's centeredNative sizes
        // its clip in logical units now (see ctx.playClip).
        SDL_RenderSetLogicalSize(renderer.get(), IndexedFramebuffer::kWidth,
                                 IndexedFramebuffer::kHeight);
        auto texture = cwg2::sdl::createStreamingTexture(
            renderer.get(), IndexedFramebuffer::kWidth, IndexedFramebuffer::kHeight);
        SDL_ShowCursor(SDL_DISABLE);
        bool systemCursorVisible = false;

        AppContext ctx;
        ctx.paths = gamePaths;  // execDir from resolveGamePaths (#119)
        ctx.renderer = renderer.get();  // IntroScreen plays movies straight to it
        // Stage 8 W1-C: threaded onto ctx the same way as the --screenshot
        // path above -- this IS the "owner plays for real" path the flag
        // exists for, not just the headless fidelity-check one.
        ctx.combatLog = combatLogPtr;
        if (pendingBattle) ctx.pendingBattle = std::make_unique<BattleModel>(std::move(*pendingBattle));
        // --load-save's own restore bundle (empty for --scenario/no-flag
        // launches, ctx.pendingRestore's own "nullopt = ordinary fresh-
        // battle path" default -- screen.h's citation).
        if (pendingRestore) ctx.pendingRestore = std::move(pendingRestore);
        ctx.campaign = std::move(pendingCampaign);

        // A neutral grayscale ramp so the shell has a visible palette before any
        // screen installs its own (BlankScreen has no real art). Real screens
        // overwrite this in enter().
        std::array<Color, 256> gray{};
        for (int i = 0; i < 256; ++i)
            gray[i] = {uint8_t(i), uint8_t(i), uint8_t(i)};
        ctx.palette.setMaster(gray);

        // Preload the two menu fonts (both carved from FONTS.LBM) and the sprite
        // cursor. These throw loudly if the shipped art is missing — a hard
        // failure is correct: the shell cannot draw text or a cursor without them.
        auto fontSheet = cwg2::loadLbm(ctx.paths.picsDir() / "FONTS.LBM");
        ctx.menuFont = std::make_unique<FontAtlas>(
            FontAtlas::carve(fontSheet, cwg2::kMenuFontSpec));
        ctx.smallFont = std::make_unique<FontAtlas>(
            FontAtlas::carve(fontSheet, cwg2::kSmallFontSpec));
        ctx.nameplateFont = std::make_unique<FontAtlas>(
            FontAtlas::carve(fontSheet, cwg2::kNameplateFontSpec));
        ctx.terrainDataFont = std::make_unique<FontAtlas>(
            FontAtlas::carve(fontSheet, cwg2::kTerrainDataFontSpec));
        ctx.cursor = SpriteCursor::load(ctx.paths.picsDir());

        MusicPlayer music(ctx.paths.musicDir());
        ctx.music = &music;

        SfxPlayer sfx(ctx.paths.soundDir());
        ctx.sfx = &sfx;

        // Stage 7 Task 9: the combat-clip playback seam (screen.h's own
        // AppContext::playClip citation) -- av.md's video_EnterVideoMode/
        // video_PlaySmkFile/video_ExitVideoMode contract, the smallest
        // faithful port of it:
        //   - pause music: MusicPlayer::pause() before the clip, resume()
        //     after (Stage 8 W2-C fix -- music_player.h's own pause()/
        //     resume() citation has the full contract). Replaces an earlier
        //     stop()-then-replay dance that RESTARTED the track at byte 0
        //     (play()) or the list at entry 0 (playList()) on every combat
        //     clip: with clips firing on most attacks and every battle music
        //     list a multi-tune playList() (Historical/Alternate/Random are
        //     all multi-tune, Stage 8 W1-D), that meant the first track in
        //     the list looped forever for the rest of the half -- the
        //     owner's own root-cause report ("you loop DIXIE forever
        //     because there are always battles happening"). pause()/
        //     resume() preserve the exact track, list position, AND byte
        //     cursor across the clip, matching the original's instant
        //     audio_PauseMusic/audio_ResumeMusic bracket (av.md's
        //     video-mode contract) instead of merely approximating it.
        //   - SFX quiet: BattleScreen::playCombatClips calls SfxPlayer::
        //     stopAll() before the first clip (00403aa0 403d37,
        //     audio_StopSfxAll), so no voice resumes after the clip.
        //   - palette snapshot/grayscale/bezel-composite: NOT replicated.
        //     The original paints its video window over a live 8bpp indexed
        //     framebuffer it must snapshot, grayscale, and restore
        //     (av.md). This port's playSmk draws the clip straight to the
        //     SDL renderer via its own true-color streaming texture,
        //     touching neither ctx.palette nor the IndexedFramebuffer at
        //     all -- there is nothing to snapshot, and the very next real
        //     frame (rendered normally once playSmk returns) naturally
        //     replaces the clip's last frame on screen. Documented
        //     simplification, not a fidelity gap this draw-over approach
        //     could close by trying harder.
        //   - centered at native size (smk_player.h's own nativeSize=true),
        //     at scale 1 (smk_player.h's own `scale` citation): the clip is
        //     native to the 640x480 LOGICAL content, and this renderer now
        //     carries exactly that logical size, so centeredNative sizes it
        //     in logical units and SDL does the up-scaling. (Before the
        //     logical size was restored, `scale` was passed here because the
        //     renderer's output space was the window itself.) Per-clip
        //     click-skip (the SAME pollSkip shape IntroScreen uses).
        //   - missing-file defense: resolveSiblingCaseInsensitive (gamedata/
        //     resolve_sibling.h, the SAME resolver videotable_test.cpp's own
        //     corpus test already uses for VIDEO.TXT's mixed-case filenames
        //     -- reused, not reinvented) throws on no match; caught here and
        //     treated as a skip, so a bad/absent clip just doesn't play
        //     rather than crashing or aborting the queue (av.md's corpus
        //     note: the ORIGINAL abandons the WHOLE remaining queue on a
        //     resolve failure -- this port's skip-and-continue is a
        //     deliberate, documented divergence, general robustness rather
        //     than bug-for-bug parity). A resolved-but-corrupt file is
        //     playSmk's own {.fileMissing=true} path, handled the same way.
        ctx.playClip = [&ctx](const std::string& clipFilename) {
            std::filesystem::path resolved;
            try {
                const std::string mp4Name =
                    std::filesystem::path(clipFilename).stem().string() + ".mp4";
                resolved = cwg2::resolveSiblingCaseInsensitive(ctx.paths.hdVideoDir(), mp4Name);
            } catch (const std::exception& e) {
                std::fprintf(stderr, "playClip: %s -- skipping\n", e.what());
                return;
            }

            if (ctx.music) ctx.music->pause();

            // Shared with IntroScreen's own movie skip-poll (input_util.h's
            // pollSkipEvents, Stage 7 Task 10 DRY fold -- this lambda used to
            // duplicate that one byte-for-byte).
            auto pollSkip = [&ctx]() -> bool { return cwg2::pollSkipEvents(ctx.quitRequested); };

            cwg2::playSmk(resolved, ctx.renderer, pollSkip, /*nativeSize=*/true, /*scale=*/1);

            if (ctx.music) ctx.music->resume();
        };

        // Human Rest and visible Dig In pause after selection. Engineer works also pause before it.
        // Keep pumping audio in the main loop's order and leave input queued.
        ctx.holdAudio = [&music, &sfx](double seconds) {
            const Uint64 end = SDL_GetTicks64() + Uint64(std::max(0.0, seconds) * 1000.0);
            while (SDL_GetTicks64() < end) {
                music.pump();
                sfx.pump();
                SDL_PumpEvents();
                SDL_Delay(5);
            }
        };

        // Load persisted options (missing/malformed -> captured defaults); the
        // Options screen edits a copy and writes back here on Confirm.
        cwg2::Prefs prefs = cwg2::Prefs::load(cwg2::Prefs::defaultPath());
        ctx.prefs = &prefs;
        sfx.setEnabled(prefs.soundFx);
        ctx.prefsPath = cwg2::Prefs::defaultPath();
        // Stage 9 Task 4: same idiom as prefsPath above -- resolved once here,
        // never called by a screen directly (screen.h's AppContext::
        // userSaveDir citation).
        ctx.userSaveDir = cwg2::userSaveDir();

        // Intro, Credits, MainMenu, and Battle are real now (Task 16/16b/17/
        // Stage 5 Task 10); every other phase is still a BlankScreen until
        // Tasks 18-21 land it.
        ScreenManager screens([&ctx](GamePhase p) -> std::unique_ptr<Screen> {
            switch (p) {
                case GamePhase::Intro:
                    return std::make_unique<cwg2::IntroScreen>();
                case GamePhase::Credits:
                    return std::make_unique<cwg2::CreditsScreen>();
                case GamePhase::MainMenu:
                    return std::make_unique<cwg2::MainMenuScreen>();
                case GamePhase::ScenarioSelect:
                    return std::make_unique<cwg2::ScenarioSelectScreen>();
                case GamePhase::CampaignSelect:
                    return std::make_unique<cwg2::CampaignSelectScreen>();
                case GamePhase::CampaignEnd:
                    return cwg2::makeCampaignEndScreen(ctx);
                case GamePhase::HospitalReport:
                    return cwg2::makeHospitalReportScreen(ctx);
                case GamePhase::Armory:
                    return cwg2::makeArmoryScreen(ctx);
                case GamePhase::Briefing:
                case GamePhase::Battle:
                    // The ctx.pendingBattle/pendingRestore handoff, shared
                    // with menu_flow_e2e_test.cpp's makeScreen()
                    // (battle_handoff.h; ledger S7-13).
                    if (auto screen = cwg2::makePendingBattleScreen(ctx, p)) return screen;
                    return std::make_unique<BlankScreen>(p);  // defensive: should not happen
                case GamePhase::Options:
                    return std::make_unique<cwg2::OptionsScreen>();
                case GamePhase::LoadSaveShell:
                    return std::make_unique<cwg2::LoadSaveShellScreen>();
                default:
                    return std::make_unique<BlankScreen>(p);
            }
        });
        ctx.screens = &screens;
        screens.setInputDrain(cwg2::discardQueuedInput);  // state_ChangePhase's drains (#294)
        screens.requestPhase(ctx.pendingBattle ? GamePhase::Battle : GamePhase::Intro);

        IndexedFramebuffer fb;
        std::vector<uint32_t> rgba;
        int shotCounter = 0;
        uint64_t prevTicks = SDL_GetPerformanceCounter();
        double cycleAccum = 0.0;

        // Last mouse position in 640x480 framebuffer space, taken from the
        // renderer-remapped events (see the logical-size note at renderer
        // creation for why SDL_GetMouseState is not used for this).
        int mouseX = 0, mouseY = 0;

        ctx.redraw = [&] {
            screens.render(ctx, fb);

            if (auto* screen = screens.current()) {
                const std::string title = screen->windowTitle(ctx);
                if (title != windowTitle) {
                    SDL_SetWindowTitle(window.get(), title.c_str());
                    windowTitle = title;
                }
            }

            // Use SDL's default arrow over the disabled battle frame (#458).
            const bool showArrow = !ctx.cursor || !ctx.cursor->visible();
            if (showArrow != systemCursorVisible) {
                SDL_ShowCursor(showArrow ? SDL_ENABLE : SDL_DISABLE);
                systemCursorVisible = showArrow;
            }
            // Cursor drawn LAST, at the last remapped mouse position.
            if (ctx.cursor) ctx.cursor->draw(fb, mouseX, mouseY);

            ctx.palette.applyTo(fb);
            fb.toRGBA(rgba);
            SDL_UpdateTexture(texture.get(), nullptr, rgba.data(),
                              IndexedFramebuffer::kWidth * 4);
            // Clear to black FIRST: on a high-DPI drawable the render target can
            // be a hair larger than the integer-scaled texture, leaving an
            // uncovered margin. Without a set draw color that margin shows whatever
            // the renderer last used; black makes it invisible against the game's
            // black borders. The SMK path does the same (Task 16).
            SDL_SetRenderDrawColor(renderer.get(), 0, 0, 0, 255);
            SDL_RenderClear(renderer.get());
            SDL_RenderCopy(renderer.get(), texture.get(), nullptr, nullptr);
            SDL_RenderPresent(renderer.get());
        };

        while (!ctx.quitRequested) {
            SDL_Event e;
            while (SDL_PollEvent(&e)) {
                switch (e.type) {
                    case SDL_QUIT:
                        ctx.quitRequested = true;
                        break;
                    case SDL_MOUSEMOTION:
                        mouseX = e.motion.x;
                        mouseY = e.motion.y;
                        screens.handleEvent(ctx, UiEvent::mouseMove(mouseX, mouseY));
                        break;
                    case SDL_MOUSEBUTTONDOWN:
                    case SDL_MOUSEBUTTONUP:
                        mouseX = e.button.x;
                        mouseY = e.button.y;
                        // Left and right only, each release carrying its button (#271).
                        if (const auto ev = cwg2::mouseButtonEvent(e.type == SDL_MOUSEBUTTONDOWN, e.button.button,
                                                                   mouseX, mouseY, e.button.clicks))
                            screens.handleEvent(ctx, *ev);
                        break;
                    case SDL_MOUSEWHEEL: {
                        // SDL wheel events carry no position of their own, so
                        // use the last remapped motion position (the button/
                        // motion paths' own coordinate space) — a list scrolls
                        // only when the wheel is over it. e.wheel.y is +up / -down,
                        // but macOS "natural scrolling" (the default) reports
                        // direction==FLIPPED with an already-inverted y, so undo it
                        // to keep the list tracking the gesture.
                        int wy = e.wheel.y;
                        if (e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED) wy = -wy;
                        screens.handleEvent(ctx, UiEvent::mouseWheel(mouseX, mouseY, wy));
                        break;
                    }
                    case SDL_TEXTINPUT:
                        // SDL_TEXTINPUT is UTF-8; the widgets are ASCII-only, so
                        // drop the continuation/lead bytes of any multi-byte
                        // codepoint rather than inject garbage into edit boxes.
                        for (const char* c = e.text.text; *c; ++c)
                            if ((*c & 0x80) == 0)
                                screens.handleEvent(ctx, UiEvent::text(*c));
                        break;
                    case SDL_KEYDOWN:
                        // F12 toggles map labels in battle. Shift+F12 always takes a screenshot.
                        if (e.key.keysym.sym == SDLK_F12 &&
                            ((e.key.keysym.mod & KMOD_SHIFT) || !screens.current() ||
                             screens.current()->phase() != GamePhase::Battle)) {
                            saveScreenshot(rgba, shotCounter);
                            break;
                        }
                        // Translate to a UiKey and forward, carrying the
                        // auto-repeat flag. Bare-modifier keydowns (a ⌘⇧4
                        // screenshot chord) map to UiKey::None and the guard
                        // below drops them, so they never advance a screen.
                        // Auto-repeat is FORWARDED so held Backspace/arrows
                        // repeat in edit boxes and lists (matching SDL_TEXTINPUT,
                        // which already repeats printable keys); the advance-only
                        // screens that must ignore a held key filter on
                        // e.isRepeat themselves (credits), and the intro's
                        // skip-poll filters via isAdvanceKey on its own SDL drain.
                        if (UiKey k = mapKey(e.key.keysym.sym, e.key.keysym.mod); k != UiKey::None) {
                            bool shift = (e.key.keysym.mod & KMOD_SHIFT) != 0;
                            const bool repeat = e.key.repeat != 0;
                            screens.handleEvent(
                                ctx, k == UiKey::Ctrl
                                         ? UiEvent::ctrl(char('A' + (e.key.keysym.sym - SDLK_a)), repeat)
                                         : UiEvent::key(k, shift, repeat));
                        }
                        break;
                    default:
                        break;
                }
            }

            const uint64_t now = SDL_GetPerformanceCounter();
            const double dt = static_cast<double>(now - prevTicks) /
                              static_cast<double>(SDL_GetPerformanceFrequency());
            prevTicks = now;

            screens.update(ctx, dt);

            // Palette cycle: step once per period while the active screen opts in
            // (the original's frame WM_TIMER drives render_CyclePalette at 1s).
            if (screens.current() && screens.current()->wantsPaletteCycle()) {
                cycleAccum += dt;
                while (cycleAccum >= kPaletteCycleSeconds) {
                    ctx.palette.cycleStep();
                    cycleAccum -= kPaletteCycleSeconds;
                }
            } else {
                cycleAccum = 0.0;
            }

            screens.applyPending(ctx);
            ctx.redraw();

            music.pump();
            sfx.pump();
        }
        return 0;
    } catch (const std::exception& e) {
        logFatalException(e.what());
        return 1;
    }
}
