#include "shell/screens/main_menu_screen.h"

#include <exception>
#include <functional>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "assets/lbm.h"
#include "render/blit.h"
#include "shell/screen_manager.h"
#include "ui/button.h"
#include "ui/font_atlas.h"

namespace cwg2 {

namespace {

// Plate geometry, in 640×480 content pixels. Provenance: TITLEBUT.LBM carries a
// developer note baked into the art — "place at 121,342 / 258,342 / 395,342 …
// 121,387 / 258,387 / 395,387 on titlesel.lbm" — and its sample plates measure
// 128×29. Cross-checked against the oracle capture re/oracle/03-main-menu.png
// (plates measured at x≈121/258/395, y≈342/387, w≈128, matching the note). The
// two rows of three sit 137px apart horizontally (128 plate + 9px gap) and 45px
// apart vertically.
constexpr int kPlateW = 128;
constexpr int kPlateH = 29;
constexpr int kColX[3] = {121, 258, 395};
constexpr int kRowY[2] = {342, 387};

// One label per id (reading order); the button widget centres it in the plate.
const char* kLabels[6] = {
    "LOAD SAVED GAME", "CAMPAIGNS", "BATTLES",
    "MULTI PLAYER",    "EDITOR",    "QUIT",
};
// Pin the label array to the id enum: adding a MenuButtonId without a label (or
// vice versa) is a compile error, not a silent out-of-bounds at buildButtons().
static_assert(std::size(kLabels) == kBtnQuit, "one label per MenuButtonId");

}  // namespace

Rect MainMenuScreen::buttonRect(int id) {
    if (id < kBtnLoadSavedGame || id > kBtnQuit) return {};
    const int i = id - 1;
    return Rect{kColX[i % 3], kRowY[i / 3], kPlateW, kPlateH};
}

void MainMenuScreen::enter(AppContext& ctx) {
    ctx_ = &ctx;
    artLoaded_ = false;
    // Stage 39: every route back to the main menu ends the campaign in progress (the campaign end's
    // click, a "Next Battle not found", BACK, File > New). The original sets g_GameType = -1 on
    // the same transitions (004015f0, 0042d020's standalone arm); the port keys every
    // campaign-only branch on ctx.campaign, so it is cleared here.
    ctx.campaign.reset();
    // Resolve the style against the live master BEFORE the art try (screens
    // invariant, mirrored from credits_screen): an unresolved Win95Style draws
    // all-index-0, so the failure path's showNotice() needs a drawable style.
    // The success path re-resolves against TITLE.LBM's own palette below.
    ctx.style.resolve(ctx.palette.master());
    try {
        art_ = loadLbm(ctx.paths.picsDir() / "TITLE.LBM");
        artLoaded_ = true;
        ctx.palette.setMaster(art_.palette);
        ctx.style.resolve(ctx.palette.master());
    } catch (const std::exception& e) {
        // Never crash on a bad asset: surface the parser's message over a black
        // fallback (render() clears to 0 when the art failed to load).
        ctx.screens->showNotice(ctx, e.what());
    }
    buildButtons();
    // The menu's resting cursor is the hand; hover swaps to the sword.
    if (ctx.cursor) ctx.cursor->setShape(kCursorHand);
}

void MainMenuScreen::exit(AppContext& ctx) {
    // A routing click fires with the sword armed (pointer over the button); reset
    // to the default hand so neither menu frame leaks into the next screen. See the header note.
    if (ctx.cursor) ctx.cursor->setShape(kCursorDefault);
}

void MainMenuScreen::buildButtons() {
    // enter() runs once per instance (ScreenManager builds a fresh screen per
    // transition), so buttons_ starts empty — no reset needed.
    // `vsAi`: Stage 7 Task 15 -- when set, the click also stamps
    // ctx_->vsAiEntry (screen.h's own citation: the only channel available
    // to tell a freshly-built ScenarioSelectScreen which button sent it,
    // since both BATTLES and MULTI PLAYER route to the identical
    // GamePhase::ScenarioSelect). nullopt for every OTHER button (Campaigns,
    // Load, Quit) -- they never touch the field, so a stale value from a
    // previous ScenarioSelect visit is simply left alone (harmless: nothing
    // downstream reads it outside that one screen's own enter()).
    auto add = [&](int id, GamePhase route, bool quit, bool enabled,
                   std::optional<bool> vsAi = std::nullopt) {
        std::function<void()> onClick;
        if (quit)
            onClick = [this] { ctx_->quitRequested = true; };
        else
            onClick = [this, route, vsAi] {
                if (vsAi) ctx_->vsAiEntry = *vsAi;
                // Stage 9 Task 4: LOAD SAVED GAME must always land in Load
                // mode, regardless of whatever pendingLoadSaveMode a
                // PREVIOUS battle's Save As left behind -- AppContext is one
                // long-lived object for the whole session (unlike
                // vsAiEntry's own "harmless if stale" reasoning just above,
                // pendingLoadSaveMode is read by the SAME screen from TWO
                // different routes -- this one and BattleScreen's overlay
                // opens -- so this route must reset it explicitly rather
                // than relying on it having been freshly set already).
                if (route == GamePhase::LoadSaveShell) {
                    ctx_->pendingLoadSaveMode = LoadSaveShellMode::kLoad;
                    ctx_->pendingSaveName.clear();
                }
                ctx_->screens->requestPhase(route);
            };
        Button* b = buttons_.add(std::make_unique<Button>(
            buttonRect(id), kLabels[id - 1], std::move(onClick)));
        b->id = id;
        b->enabled = enabled;
        hitButtons_.push_back(b);
    };
    add(kBtnLoadSavedGame, GamePhase::LoadSaveShell, false, true);
    add(kBtnCampaigns, GamePhase::CampaignSelect, false, true);
    // BATTLES: the single-player lane (owner decision, spec §Decisions 2 --
    // this task's own binding ruling) -- vs-AI on the flag the player does
    // NOT pick, matching the original's seat-assignment site (ai.md "Seat
    // encoding": state_ProcessMenuCommand's 0x9cac/0x9cad handlers, the
    // human-plays-side-0/1 commands that also set g_GameType). Stamps
    // vsAiEntry=true.
    add(kBtnBattles, GamePhase::ScenarioSelect, false, true, /*vsAi=*/true);
    // MULTI PLAYER: Stage 6 Task 7 (gameplay.md §14 -- Andy's own live-
    // session ruling): the original's Multiplayer button opens a "Select a
    // Session" dialog (Hotseat/Email/SIGS/IPX-Modem-Serial) before the
    // normal battle-select flow; "hotseat ONLY -- none of the other session
    // types will ever be implemented" (Andy). This port skips the picker
    // entirely and routes straight to the SAME battle-select flow the
    // BATTLES button uses -- hotseat needs no different UI (both halves are
    // human regardless; nothing downstream visibly differs, per gameplay.md
    // §14's own observation of the original). Stage 7 Task 15 (owner
    // decision, spec §Decisions 2): this lane stays both-human hotseat
    // exactly as before AI existed -- stamps vsAiEntry=false, the one
    // visible difference from the BATTLES button's otherwise-identical
    // route.
    add(kBtnMultiPlayer, GamePhase::ScenarioSelect, false, true, /*vsAi=*/false);
    // EDITOR stays out of scope for this port (the plan's out-of-scope
    // list) -- shown but disabled, so it draws grey and never fires.
    add(kBtnEditor, GamePhase::MainMenu, false, false);
    add(kBtnQuit, GamePhase::Quit, true, true);
}

void MainMenuScreen::handleEvent(AppContext& ctx, const UiEvent& e) {
    // Escape is the menu's exit affordance — same QUIT path as the button
    // (matches the original's frame-level close; noted for fidelity confirmation
    // since the oracle showed no confirm dialog).
    if (e.type == UiEvent::KeyDown && e.keycode == UiKey::Escape) {
        ctx.quitRequested = true;
        return;
    }
    buttons_.handleEvent(e);
    if (e.type == UiEvent::MouseMove) updateCursor(ctx, e.x, e.y);
}

void MainMenuScreen::updateCursor(AppContext& ctx, int x, int y) {
    if (!ctx.cursor) return;
    bool overEnabled = false;
    for (Widget* w : hitButtons_)
        if (w->enabled && w->visible && w->bounds.contains(x, y))
            overEnabled = true;  // mirrors WidgetGroup::hitTest (enabled+visible)
    ctx.cursor->setShape(overEnabled ? kCursorSword : kCursorHand);
}

void MainMenuScreen::render(AppContext& ctx, IndexedFramebuffer& fb) {
    if (artLoaded_)
        blitImage(fb, art_, 0, 0);
    else
        fb.clear(0);
    // The plates + labels need a font; the real app always has one, headless
    // tests may not. The Button widget draws its own Win95 plate face and
    // centred label (light-grey plate, dark small-caps menu font — the h8
    // kMenuFontSpec, the game's dominant UI font per re/notes/fonts.md; exact
    // drop-shadowed letterforms are Task 22's fidelity pass).
    if (ctx.menuFont) buttons_.render(fb, ctx.style, *ctx.menuFont);
}

}  // namespace cwg2
