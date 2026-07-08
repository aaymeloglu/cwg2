#include <SDL.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "assets/lbm.h"
#include "gamedata/gamedata_paths.h"
#include "platform/framebuffer.h"
#include "platform/sdl_raii.h"
#include "shell/music_player.h"
#include "shell/prefs.h"
#include "shell/screen.h"
#include "shell/screen_manager.h"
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
using cwg2::Color;
using cwg2::FontAtlas;
using cwg2::GameDataPaths;
using cwg2::GamePhase;
using cwg2::IndexedFramebuffer;
using cwg2::MusicPlayer;
using cwg2::Screen;
using cwg2::ScreenManager;
using cwg2::SpriteCursor;
using cwg2::UiEvent;
using cwg2::UiKey;

namespace fs = std::filesystem;

namespace {

// The data-path error text is fixed by the plan; both the no-arg and the
// missing-subdir cases print it, plus a line naming what was missing.
constexpr const char* kNoDataMsg =
    "cwg2: no game data. Pass --data /path/to/CWG2DATA (the directory "
    "containing SCENARIO/, CAMPAIGN/, PICS/...)";

// Palette-cycle period: one step per second, matching the original's 1s frame
// WM_TIMER driving render_CyclePalette (rate to be reconfirmed in Task 22).
constexpr double kPaletteCycleSeconds = 1.0;

// --data <dir>, else CWG2_DATA env. Empty if neither given.
std::string resolveDataArg(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--data") == 0 && i + 1 < argc) return argv[i + 1];
    }
    if (const char* env = std::getenv("CWG2_DATA")) return env;
    return {};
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
    } else if (!fs::is_directory(root / "PICS")) {
        missing = (root / "PICS").string();
    }
    if (!missing.empty()) {
        std::fprintf(stderr, "%s\nmissing: %s\n", kNoDataMsg, missing.c_str());
        return 2;
    }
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
UiKey mapKey(SDL_Keycode k) {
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
    const fs::path root = resolveDataArg(argc, argv);
    if (int code = validateDataDir(root); code != 0) return code;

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

        auto window = cwg2::sdl::createWindow("Civil War General 2",
                                              IndexedFramebuffer::kWidth * scale,
                                              IndexedFramebuffer::kHeight * scale);
        auto renderer = cwg2::sdl::createRenderer(window.get());
        // Own the 640x480 -> drawable scaling ourselves. On a macOS Retina
        // (HIGHDPI) window the renderer's drawable is 2x the window in PIXELS;
        // without a logical size, RenderClear/RenderCopy(NULL) operate in a
        // coordinate space that leaves a thin uncovered strip at the bottom of
        // the drawable, which showed the Metal backend's raw clear colour (a
        // bright green in practice). Setting the logical size makes SDL clear and
        // fill the FULL drawable, killing the strip. The window is created at
        // kWidth*scale x kHeight*scale — a 4:3 box, the same aspect as 640x480 —
        // so the logical size maps with NO letterbox bars. That is also why the
        // mouse mapping below stays a plain /scale: SDL mouse events arrive in
        // window POINTS over [0, kWidth*scale], and dividing by the integer scale
        // yields framebuffer coords over [0, kWidth] exactly, with no letterbox
        // offset to subtract (the drawable's pixel size never enters the mouse
        // math, and the window is not resizable so the box can't drift off 4:3).
        SDL_RenderSetLogicalSize(renderer.get(), IndexedFramebuffer::kWidth,
                                 IndexedFramebuffer::kHeight);
        auto texture = cwg2::sdl::createStreamingTexture(
            renderer.get(), IndexedFramebuffer::kWidth, IndexedFramebuffer::kHeight);
        SDL_ShowCursor(SDL_DISABLE);  // the game draws its own sprite cursor

        AppContext ctx;
        ctx.paths = GameDataPaths{root};
        ctx.renderer = renderer.get();  // IntroScreen plays movies straight to it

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
        ctx.cursor = SpriteCursor::load(ctx.paths.picsDir());

        MusicPlayer music(ctx.paths.musicDir());
        ctx.music = &music;

        // Load persisted options (missing/malformed -> captured defaults); the
        // Options screen edits a copy and writes back here on Confirm.
        cwg2::Prefs prefs = cwg2::Prefs::load(cwg2::Prefs::defaultPath());
        ctx.prefs = &prefs;
        ctx.prefsPath = cwg2::Prefs::defaultPath();

        // Intro, Credits, and MainMenu are real now (Task 16/16b/17); every
        // other phase is still a BlankScreen until Tasks 18-21 land it.
        ScreenManager screens([](GamePhase p) -> std::unique_ptr<Screen> {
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
                case GamePhase::Options:
                    return std::make_unique<cwg2::OptionsScreen>();
                case GamePhase::LoadSaveShell:
                    return std::make_unique<cwg2::LoadSaveShellScreen>();
                default:
                    return std::make_unique<BlankScreen>(p);
            }
        });
        ctx.screens = &screens;
        screens.requestPhase(GamePhase::Intro);

        IndexedFramebuffer fb;
        std::vector<uint32_t> rgba;
        int shotCounter = 0;
        uint64_t prevTicks = SDL_GetPerformanceCounter();
        double cycleAccum = 0.0;

        while (!ctx.quitRequested) {
            SDL_Event e;
            while (SDL_PollEvent(&e)) {
                switch (e.type) {
                    case SDL_QUIT:
                        ctx.quitRequested = true;
                        break;
                    case SDL_MOUSEMOTION:
                        screens.handleEvent(ctx, UiEvent::mouseMove(
                                                     e.motion.x / scale,
                                                     e.motion.y / scale));
                        break;
                    case SDL_MOUSEBUTTONDOWN: {
                        UiEvent ev = UiEvent::mouseDown(e.button.x / scale,
                                                        e.button.y / scale);
                        ev.isDouble = e.button.clicks >= 2;
                        screens.handleEvent(ctx, ev);
                        break;
                    }
                    case SDL_MOUSEBUTTONUP:
                        screens.handleEvent(ctx, UiEvent::mouseUp(
                                                     e.button.x / scale,
                                                     e.button.y / scale));
                        break;
                    case SDL_MOUSEWHEEL: {
                        // SDL wheel events carry no position of their own, so
                        // read the live cursor (scale-divided to framebuffer
                        // coords, as the button/motion paths do) — a list scrolls
                        // only when the wheel is over it. e.wheel.y is +up / -down,
                        // but macOS "natural scrolling" (the default) reports
                        // direction==FLIPPED with an already-inverted y, so undo it
                        // to keep the list tracking the gesture.
                        int wy = e.wheel.y;
                        if (e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED) wy = -wy;
                        int mx = 0, my = 0;
                        SDL_GetMouseState(&mx, &my);
                        screens.handleEvent(ctx, UiEvent::mouseWheel(
                                                     mx / scale, my / scale, wy));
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
                        if (e.key.keysym.sym == SDLK_F12) {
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
                        if (UiKey k = mapKey(e.key.keysym.sym); k != UiKey::None) {
                            bool shift = (e.key.keysym.mod & KMOD_SHIFT) != 0;
                            screens.handleEvent(
                                ctx, UiEvent::key(k, shift, e.key.repeat != 0));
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
            screens.render(ctx, fb);

            // Cursor drawn LAST, at the (unscaled) SDL mouse position.
            if (ctx.cursor) {
                int mx = 0, my = 0;
                SDL_GetMouseState(&mx, &my);
                ctx.cursor->draw(fb, mx / scale, my / scale);
            }

            ctx.palette.applyTo(fb);
            fb.toRGBA(rgba);
            SDL_UpdateTexture(texture.get(), nullptr, rgba.data(),
                              IndexedFramebuffer::kWidth * 4);
            // Clear to black FIRST. With the logical size set above, RenderClear
            // fills the entire drawable (it ignores the viewport), so this and the
            // logical size together guarantee no uncovered strip survives to show
            // the renderer's raw clear colour (a bright green in practice). The
            // explicit black is kept as the belt-and-suspenders it always was —
            // it also matches the game's black margins. The SMK path does the same
            // (Task 16).
            SDL_SetRenderDrawColor(renderer.get(), 0, 0, 0, 255);
            SDL_RenderClear(renderer.get());
            SDL_RenderCopy(renderer.get(), texture.get(), nullptr, nullptr);
            SDL_RenderPresent(renderer.get());

            music.pump();
        }
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "fatal: %s\n", e.what());
        return 1;
    }
}
