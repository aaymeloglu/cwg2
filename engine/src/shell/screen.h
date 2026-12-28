#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "battle/battle_model.h"
#include "gamedata/game_set.h"
#include "gamedata/gamedata_paths.h"
#include "platform/framebuffer.h"
#include "render/palette.h"
#include "rules/campaign_run.h"
#include "shell/dialog_style.h"
#include "shell/game_phase.h"
#include "shell/screens/battle_screen_restore.h"  // BattleScreenRestore -- pendingRestore below (Stage 9 T5)
#include "ui/cursor.h"
#include "ui/font_atlas.h"
#include "ui/widget.h"
#include "ui/win95_style.h"

// Opaque so this header stays SDL-free (screens/tests include it without pulling
// <SDL.h>). Only screens that play video — IntroScreen via SmkPlayer — deref it.
struct SDL_Renderer;

namespace cwg2 {

class ScreenManager;
class MusicPlayer;
class SfxPlayer;
class CombatLog;  // Stage 8 W1-C
struct Prefs;  // Task 20

// Stage 9 Task 4: see AppContext::pendingLoadSaveMode below for the full
// citation on why this lives at namespace scope (free, like GamePhase)
// rather than nested in AppContext or in load_save_screen.h -- screen.h is
// included everywhere a Screen is, and load_save_screen.h already includes
// screen.h, so a nested-there enum would need a forward declaration anyway.
enum class LoadSaveShellMode { kLoad, kSave };

// Everything a screen may touch. Owned by main(); screens borrow (raw pointers/
// references, never owning). Default-constructible so tests can build an
// `AppContext ctx{}` with no SDL, no corpus, and no fonts.
struct AppContext {
    GameDataPaths paths;
    PaletteManager palette;
    Win95Style style;
    std::optional<ParchmentStyle> parchmentStyle;
    const Win95Style& dialogStyle();

    // SpriteCursor's default ctor is private (only load() yields a usable one),
    // so the cursor is optional: main() fills it via SpriteCursor::load after
    // SDL init; tests leave it empty. Draw guarded on has_value().
    std::optional<SpriteCursor> cursor;
    std::unique_ptr<FontAtlas> menuFont;
    std::unique_ptr<FontAtlas> smallFont;
    // The briefing nameplate title's own font (Wave 5 fix; font_atlas.h's
    // kNameplateFontSpec citation). Optional like the other two -- screens
    // that draw the nameplate (BriefingScreen) skip that draw if unset,
    // rather than falling back to menuFont, so a missing carve fails loud in
    // the oracle instead of silently drawing the wrong glyphs.
    std::unique_ptr<FontAtlas> nameplateFont;
    // The unit panel's expanded terrain lines (kTerrainDataFontSpec,
    // FUN_0049b420). Optional: BattleHud skips those lines if unset.
    std::unique_ptr<FontAtlas> terrainDataFont;
    ScreenManager* screens = nullptr;
    MusicPlayer* music = nullptr;
    SfxPlayer* sfx = nullptr;  // Stage 7 Task 4; no callers until Task 6 wires them
    // Stage 8 W1-C: the --combat-log dev/diagnostic writer (shell/combat_log.h).
    // nullptr unless main.cpp's --combat-log flag was given -- every call site
    // downstream (BattleScreen/BattleScreenInput) is unconditional and must
    // stay a no-op when unset, the same nullptr-safety convention `sfx`/`music`
    // above already establish. main() owns the CombatLog object (on its own
    // stack, outliving every screen it hands this pointer to); nothing here
    // ever deletes it.
    CombatLog* combatLog = nullptr;
    Prefs* prefs = nullptr;  // Task 20; nullptr until then
    // Where OptionsScreen::confirm writes prefs. main() sets it to
    // Prefs::defaultPath(); tests point it at a temp file so a Confirm never
    // touches the real ~/Library. Empty (default-constructed ctx) = save skipped.
    std::filesystem::path prefsPath;
    // Borrowed SDL renderer, filled by main() after SDL init. Only the intro
    // needs it (SmkPlayer draws movies straight to the window, bypassing the
    // framebuffer); tests leave it null and IntroScreen's decode-only path
    // handles that.
    SDL_Renderer* renderer = nullptr;
    bool quitRequested = false;

    // Stage 7 Task 9: the combat-clip playback seam (av.md's Video section --
    // video_EnterVideoMode/video_PlaySmkFile/video_ExitVideoMode's contract).
    // main() binds a playSmk-backed implementation after SDL init (pause
    // music, letterbox-native-size, click-skip, missing-file-skips-and-
    // continues); tests and any headless path leave it null. Every call site
    // MUST guard on this being set — battle_screen.cpp's own citation covers
    // the null-safe call pattern. Takes a clip's bare filename (e.g.
    // "Ci_ag_1n.smk", VideoTable::selectClip's own return shape) and resolves
    // its HD MP4 under ctx.paths.hdVideoDir() itself, so callers never touch a
    // filesystem path directly.
    std::function<void(const std::string& clipFilename)> playClip;
    // Present the current frame without ticking the simulation or handling input. Empty in headless play.
    std::function<void()> redraw;
    // Blocks for `seconds` of wall time while the music and SFX keep playing, drawing nothing. main() binds
    // it; tests and headless paths leave it null (guard every call). Human Rest (#311) and visible Dig In
    // orders on either seat (#326) pause here after selection.
    std::function<void(double seconds)> holdAudio;

    // Stage 5 Task 10: a fully-loaded battle set, staged here by whichever
    // screen loads it (ScenarioSelectScreen's START, main's --scenario)
    // BEFORE calling ctx.screens->requestPhase(GamePhase::Battle) — loading
    // happens up front so a bad scenario shows a notice and never reaches
    // this handoff. The GamePhase::Battle factory case (main.cpp) moves it
    // out to construct BattleScreen, whose ctor takes a ready BattleModel by
    // value (ScreenManager's Factory is keyed on GamePhase alone, with no
    // other channel to pass per-instance construction data to it). nullptr
    // outside that handoff window.
    std::unique_ptr<BattleModel> pendingBattle;

    // Stage 9 Task 5: the load path's own RNG/AiPlan/name bundle, staged
    // alongside `pendingBattle` the SAME "no other channel" way (this
    // field's own sibling citation just above) -- `LoadSaveShellScreen::
    // doLoad()` sets BOTH together, atomically, right before requestPhase
    // (Battle); the `GamePhase::Battle` factory case (main.cpp) threads
    // this into `BattleScreen`'s `restore` constructor parameter and clears
    // it, mirroring `pendingBattle`'s own move-then-reset. nullopt = the
    // ordinary fresh-battle path (every route except a just-completed
    // Load) -- `BattleScreen`'s own `restore == nullptr` default already
    // means exactly that, so a factory that forgets to read this field
    // degrades to a perfectly normal fresh-seeded battle, never a crash.
    std::optional<BattleScreenRestore> pendingRestore;

    // Stage 39: the campaign in progress (rules/campaign_run.h). Set by campaign select's START,
    // restored by a campaign save's load, cleared on the campaign end or a return to the main
    // menu. nullopt = a standalone battle; every campaign-only branch keys on this.
    std::optional<CampaignRun> campaign;

    // Stage 7 Task 15: which lane the upcoming GamePhase::ScenarioSelect
    // entry is (MainMenuScreen's own BATTLES vs MULTI PLAYER routing
    // citation) — the SAME "no other channel" problem pendingBattle's own
    // comment names, one level earlier: both buttons route to the identical
    // ScenarioSelectScreen/GamePhase pair (main_menu_screen.cpp), so this is
    // the only way to tell the freshly-built screen which one sent it.
    // MainMenuScreen sets it immediately before requestPhase(); nothing
    // clears it afterward (ScenarioSelectScreen::enter() reads it fresh on
    // every entry, so a stale value from a previous visit is always
    // overwritten before it could matter). Owner-decision binding (spec
    // §Decisions 2): true = BATTLES (single-player, vs-AI on the unchosen
    // flag), false = MULTI PLAYER (hotseat, both sides human) or any other
    // route that never touches this field. Defaults false so a headless
    // test/tool that never sets it gets the faithful hotseat behavior.
    bool vsAiEntry = false;

    // Stage 9 Task 4: the RESOLVED save-game directory a screen actually
    // reads/writes through (`LoadSaveShellScreen::listSaves`, `BattleScreen`'s
    // Save/Save As/Load lanes) -- never `shell/prefs.h`'s `userSaveDir()`
    // directly, so a test can redirect every save-file touch to a temp dir by
    // setting this ONE field, the same seam `prefsPath` above already
    // establishes for `Prefs::save`. main() sets it to `userSaveDir()`'s
    // result once at startup; a default-constructed ctx (tests that never
    // touch saves) leaves it empty, which every save-dir reader here degrades
    // the same way an absent directory already does (an empty list / a
    // failed write), never a crash.
    std::filesystem::path userSaveDir;

    // Stage 9 Task 4: which mode the upcoming GamePhase::LoadSaveShell entry
    // is -- same "no other channel" pattern as vsAiEntry above (the
    // Factory is keyed on GamePhase alone). MainMenuScreen's LOAD SAVED GAME
    // button explicitly RESETS both fields to Load/"" on every click
    // (main_menu_screen.cpp's own citation) -- unlike vsAiEntry's "harmless
    // if stale" reasoning, a stale Save mode left behind by an earlier
    // battle's Save As would otherwise leak into this route, since AppContext
    // is one long-lived object for the whole session and this field is read
    // by TWO different routes, not just one. `BattleScreen`'s Save As /
    // unnamed-quick-save / Load routes set both fields immediately before opening
    // `LoadSaveShellScreen` -- as a real phase transition for the main-menu
    // route, or directly constructed as this screen's OWN `overlay_` for the
    // battle-menu routes (battle_screen.cpp's own citation on why Save/Save
    // As/Load-from-battle can't be a phase transition: it would destroy the
    // live `BattleModel`/RNG streams a save needs to read). Either way,
    // `LoadSaveShellScreen::enter()` reads these fresh on every entry, so a
    // stale value from a previous visit can never leak (mirrors vsAiEntry's
    // own "always overwritten before it could matter" contract).
    LoadSaveShellMode pendingLoadSaveMode = LoadSaveShellMode::kLoad;
    std::string pendingSaveName;  // Save mode's name-field pre-fill; "" = none
};

// GH #24 (re/notes/fonts.md): kSmallFontSpec's carved 'c' is pixel-identical to
// its 'o' in the shipped FONTS.LBM asset itself -- a baked original-asset
// defect, not a carve bug (kMenuFontSpec's 'c' IS a distinct, correct shape).
// Any screen that would otherwise reach for ctx.smallFont to draw its OWN text
// should go through this instead, so the closed-'c' defect isn't reintroduced
// one call site at a time. OptionsScreen::chromeFont (options_screen.cpp, the
// original GH #24 fix site) forwards here; LoadSaveShellScreen's save-name
// field (GH #7 review-round follow-up, load_save_screen.cpp) is the second
// caller.
inline const FontAtlas* preferMenuFont(const AppContext& ctx) {
    return ctx.menuFont ? ctx.menuFont.get() : ctx.smallFont.get();
}

// One shell screen (title, main menu, scenario select, ...). Screens set the
// cursor shape by raw frame index (ctx.cursor->setShape); a screen that stores
// one of the original's cursor ids resolves it with
// SpriteCursor::frameForCursorId (g_CursorShapeDefs).
class Screen {
public:
    static constexpr const char* kDefaultTitle = "Civil War Generals II";  // 004c4860, string 376
    virtual std::string windowTitle(AppContext&) { return kDefaultTitle; }
    virtual ~Screen() = default;
    virtual GamePhase phase() const = 0;
    // enter() loads backgrounds, patches the palette, resolves style colors,
    // builds widgets. exit() runs before the next screen's enter()
    // (state_ChangePhase 0043cce0 ordering: ExitPhase then Activate).
    //
    // Cursor ownership: each screen sets its own sprite-cursor default in enter()
    // (ctx.cursor->setShape) and MUST NOT rely on the shape the previous screen
    // left behind — a screen ends on whatever shape its last hover armed. A
    // screen that changes the shape mid-session (e.g. hover) should reset it in
    // exit() as a courtesy to screens that don't set their own default yet.
    virtual void enter(AppContext&) = 0;
    virtual void exit(AppContext&) {}
    virtual void handleEvent(AppContext&, const UiEvent&) = 0;
    virtual void update(AppContext&, double dtSeconds) { (void)dtSeconds; }
    virtual void render(AppContext&, IndexedFramebuffer&) = 0;
    // The app loop steps PaletteManager::cycleStep() on a timer only while the
    // active screen returns true (render_CyclePalette is background-driven in
    // the original; shell screens opt in per shellflow.md row 11).
    virtual bool wantsPaletteCycle() const { return false; }
};

}  // namespace cwg2
