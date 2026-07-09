#include "shell/screens/battle_screen.h"

#include <algorithm>
#include <stdexcept>

#include "assets/lbm.h"
#include "gamedata/roster.h"
#include "gamedata/tileinfo.h"
#include "gamedata/turn_schedule.h"
#include "platform/framebuffer.h"
#include "shell/music_player.h"
#include "shell/screen_manager.h"

namespace cwg2 {

namespace {

// UNPINNED: SpriteCursor (ui/cursor.h) exposes 46 raw mouse02.lbm frames with
// no semantic shape table yet (that indirection is a Task 15+ concern per the
// header's own note) — no capture or RE work has identified which raw frame
// is the "sword over the map" cursor battlefield.md describes. Frames 1/0 are
// placeholders, not arbitrary: every other screen's own hand/sword split
// (main_menu_screen.h's kCursorHand=0/kCursorSword=1) already uses these same
// two indices, so reusing them here is consistent with the rest of the port
// rather than a fresh guess; Task 13's fidelity pass should correct both if
// the real battle-screen cursor sheet turns out to differ.
constexpr int kPlaceholderSwordCursorFrame = 1;
constexpr int kPlaceholderHandCursorFrame = 0;

// Edge-scroll trigger geometry, ported from input_EdgeScrollTick (004d2eb0):
// an edge hit is the EXACT outermost pixel (x==0, x==kWidth-1, y==0, or
// y==kHeight-1) -- NOT a several-pixel margin -- split into a mid-edge band
// vs. a kCornerBand-px corner band (the shard's literal 0x14=20) on each side
// to choose a cardinal vs. a diagonal direction.
constexpr int kCornerBand = 20;
// UNPINNED cadence: input_EdgeScrollTick's own throttle is
// util_DelayMs(DAT_005f3df2) inside input_ScrollMapView (00484350) -- a
// blocking delay after each successful scroll step, apparently driven by
// Prefs' Scrolling Speed slider (Options screen) -- which this port doesn't
// wire up yet. This fixed period is a placeholder; Task 13's fidelity pass
// should replace it with the real Prefs-driven value.
constexpr double kEdgeScrollPeriod = 0.15;

std::string sideName(int side) {
    // docs/formats/scf.md "first_player side assignment": 0 = Confederate,
    // 1 = Union, code-confirmed via state_FormatBattleReport's printed
    // header order.
    return side == 0 ? "Confederate" : "Union";
}

}  // namespace

BattleScreen::BattleScreen(BattleModel model) : model_(std::move(model)) {}

std::optional<int> BattleScreen::findFirstPlayerUnit() const {
    const std::vector<UnitRecord>& units = model_.set.roster.units;
    static constexpr int kOffBoard = 99999;
    for (size_t i = 0; i < units.size(); ++i) {
        const UnitRecord& u = units[i];
        if (u.side == model_.playerSide && u.hexId != kOffBoard && u.arrivalTurn == 0)
            return static_cast<int>(i);
    }
    return std::nullopt;
}

void BattleScreen::centerCameraOnFirstPlayerUnit() {
    if (!camera_) return;
    const std::optional<int> idx = findFirstPlayerUnit();
    if (!idx) return;
    const UnitRecord& u = model_.set.roster.units[*idx];
    // "Center" via the Camera API, not hand-rolled pixel math: Camera's own
    // kCenterX/kCenterY screen-centring constants are still placeholders
    // (zero -- camera.cpp, hex_geometry.h; battlefield.md "Open items" defers
    // pinning them to Task 13's oracle captures), so this is the closest the
    // port can get today -- scrollTo the unit's own hex, clamped like any
    // other scroll.
    camera_->scrollTo(HexGeometry::colOf(u.hexId), HexGeometry::rowOf(u.hexId));
}

void BattleScreen::selectFirstPlayerUnit() {
    model_.selectedUnit = findFirstPlayerUnit();
    // battlefield.md "Bottom bar": each side panel persists independently of
    // the CURRENT selection -- Task 12's right-click select is the other
    // future caller of noteSelection.
    if (model_.selectedUnit)
        hud_.noteSelection(model_.set.roster.units[size_t(*model_.selectedUnit)].side,
                           *model_.selectedUnit);
}

void BattleScreen::handleMapRightClick(int x, int y) {
    if (!camera_) return;
    const std::optional<HexRef> hex = pixelToHex(*camera_, x, y);
    // A negative col/row is one of pixelToHex's virtual edge-softening cells
    // (hex_geometry.h) -- "no real hex", never selectable.
    if (!hex || hex->col < 0 || hex->row < 0) return;

    const std::vector<int>& occupants = model_.set.placement.unitsAt(hex->col, hex->row);
    if (occupants.empty()) return;  // battlefield.md: empty hex does NOT clear selection

    // Repeat right-click on a stack cycles to the occupant AFTER the current
    // selection (wrapping); any other click (nothing selected yet, or the
    // current selection isn't one of this hex's occupants) selects the
    // hex's first occupant.
    size_t nextIdx = 0;
    if (model_.selectedUnit) {
        const auto it = std::find(occupants.begin(), occupants.end(), *model_.selectedUnit);
        if (it != occupants.end())
            nextIdx = (static_cast<size_t>(it - occupants.begin()) + 1) % occupants.size();
    }
    model_.selectedUnit = occupants[nextIdx];
    hud_.noteSelection(model_.set.roster.units[size_t(*model_.selectedUnit)].side, *model_.selectedUnit);
}

std::string BattleScreen::mapHint(int x, int y) const {
    if (!camera_) return "";
    const std::optional<HexRef> hex = pixelToHex(*camera_, x, y);
    if (!hex || hex->col < 0 || hex->row < 0) return "";

    const std::vector<int>& occupants = model_.set.placement.unitsAt(hex->col, hex->row);
    if (occupants.empty()) {
        // battlefield.md only captured "LC - Move..." with a FRIENDLY unit
        // currently selected; open ground with nothing (or an enemy)
        // selected has no captured string, so it stays blank.
        if (model_.selectedUnit) {
            const UnitRecord& sel = model_.set.roster.units[size_t(*model_.selectedUnit)];
            if (sel.side == model_.playerSide) return "LC - Move selected unit to this location";
        }
        return "";
    }

    // A hex's occupants are always the same side (opposing units can't share
    // a hex in this game) -- the first occupant's side speaks for the stack.
    if (model_.set.roster.units[size_t(occupants[0])].side != model_.playerSide)
        return "LC Attack unit, RC Select unit";
    if (occupants.size() > 1) return "LC for Data, RC Select stacked unit";
    return "";  // own single, unstacked unit: no verbatim hint was captured
}

void BattleScreen::updateCursor(AppContext& ctx, int x, int y) const {
    if (!ctx.cursor) return;
    const bool overChrome = BattleHud::bottomBarRect().contains(x, y) || hud_.minimapRect().contains(x, y);
    ctx.cursor->setShape(overChrome ? kPlaceholderHandCursorFrame : kPlaceholderSwordCursorFrame);
}

void BattleScreen::enter(AppContext& ctx) {
    turnModal_.reset();
    turnModalMessage_.clear();
    camera_.reset();
    renderer_.reset();
    assetsLoaded_ = false;
    mouseX_ = mouseY_ = -1;
    edgeScrollAccum_ = 0.0;

    // Screens invariant: resolve against whatever palette the caller left
    // installed BEFORE the risky loads below, so a failure's showNotice()
    // still has a drawable style (ScenarioSelectScreen::enter() precedent).
    ctx.style.resolve(ctx.palette.master());

    try {
        // Master palette source: MAINSCRN.LBM / NMAINSCR.LBM
        // (render_LoadMainScreen 004a1320, re/notes/render.md). battlefield.md
        // never resolved MAINSCRN vs. MAINSCR2 (the capture checklist asked
        // for the comparison but the write-up records no answer) -- this is a
        // judgment call, not a pinned fact; MAINSCRN is the file render.md's
        // own loader actually names, so it is the default here. Task 13
        // fidelity pass should re-confirm against the oracle screenshots.
        const char* bgName = model_.night ? "NMAINSCR.LBM" : "MAINSCRN.LBM";
        const IndexedImage bg = loadLbm(ctx.paths.picsDir() / bgName);
        ctx.palette.setMaster(bg.palette);
        ctx.style.resolve(ctx.palette.master());

        // Local, not a member: TileSet::load() copies this into its own
        // table_ (tile_set.h) rather than borrowing it, so it only needs to
        // survive the load() call itself.
        const TileInfoTable tileInfo = loadTileInfo(ctx.paths.spreadDir() / "TILEINFO.TXT");
        tiles_ = TileSet::load(ctx.paths, tileInfo, model_.night);
        mods_ = ModifierCells::load(ctx.paths, model_.night);
        sprites_ = UnitSpriteSet::load(ctx.paths);
        mapBits_ = MapBitsSet::load(ctx.paths, model_.night);
        unitTypes_ = loadSpreadTable(ctx.paths.spreadDir() / "UNITTYPE.TXT");
        renderer_.emplace(tiles_, mods_, sprites_, mapBits_, chrome_, unitTypes_);

        camera_.emplace(model_.set.map.info.xsize, model_.set.map.info.ysize);
        centerCameraOnFirstPlayerUnit();

        // Task 11: BattleHud's own SCRNPART.LBM load is best-effort (a flat-
        // fill fallback, never a blocked screen -- see battle_hud.h).
        hud_.load(ctx.paths);
        hud_.resetMinimap(model_.set.map.info.xsize, model_.set.map.info.ysize);

        // Music: SPREAD/MUSIC.TXT's cue sheet (screen_manager.cpp's
        // phaseMusic reads the same file the same way -- a compile-time-read,
        // hardcoded table with a citation, not a runtime parse). The battle
        // screen has no single "screen" row of its own; it has per-side/
        // per-night SCROLL TUNE rows the original cycles randomly (14 =
        // night, overrides both sides; 15 = Union; 16 = Rebel) -- this port
        // plays each row's FIRST listed tune deterministically (Night.wav /
        // Batlhymm.wav / Dixie.wav), matching the same "pick one, ear-check
        // later" simplification screen_manager.cpp already applies to the
        // menu/select tracks. GamePhase::Battle has no case in phaseMusic
        // (screen_manager.cpp) precisely because this choice needs
        // side/night, not just the phase. Placed here (only reached once
        // every risky load above has succeeded) rather than at the top of
        // enter(): starting the track before the try block would leave
        // battle music playing over a screen that failed to load and shows
        // only a notice -- "never half-enters" applies to audio too.
        if (ctx.music) {
            const char* track = model_.night          ? "NIGHT.WAV"
                                : model_.playerSide == 1 ? "BATLHYMN.WAV"
                                                         : "DIXIE.WAV";
            if (ctx.music->playing() != track) ctx.music->play(track);
        }

        assetsLoaded_ = true;
    } catch (const std::exception& e) {
        // "Screen never half-enters": leave camera_/renderer_ unset so
        // render() (guarded on both) draws a plain background rather than
        // touching a half-built renderer; show the notice here rather than
        // relying on a catch further up the call chain -- ScreenManager::
        // applyPending() does not wrap enter() in a try/catch today (it
        // swaps screens synchronously with no error path of its own), so
        // this screen catches its own risky loads, matching
        // ScenarioSelectScreen::enter()'s existing precedent for optional
        // art.
        renderer_.reset();
        camera_.reset();
        if (ctx.screens) ctx.screens->showNotice(ctx, e.what());
    }

    // The turn-open modal needs only ScenarioInfo + TURNTIME.TXT, independent
    // of whether the heavier rendering assets above loaded -- but skip it if
    // they didn't (nothing to look at behind it, and TURNTIME.TXT living next
    // to a broken SPREAD/PICS tree is itself suspect).
    if (assetsLoaded_) {
        turnModalMessage_ = sideName(model_.playerSide) +
                            " Commander: Prepare to issue orders.\nTurn 1 out of " +
                            std::to_string(battleTurnCount(ctx.paths, model_.set.info));
        turnModal_ = std::make_unique<NoticeBox>(turnModalMessage_);
    }

    // Cursor split (battlefield.md "Scrolling & cursor"): sword over the map,
    // hand over the bottom bar. BattleHud::bottomBarRect() now has the real
    // hit-test rect (Task 11), but wiring the hover-based split itself is
    // still not done here -- this just sets the screen's default shape (see
    // kPlaceholderSwordCursorFrame above for why the literal frame index is a
    // placeholder). Left for a follow-up polish pass.
    if (ctx.cursor) ctx.cursor->setShape(kPlaceholderSwordCursorFrame);
}

void BattleScreen::handleEvent(AppContext& ctx, const UiEvent& e) {
    if (turnModal_) {
        turnModal_->handleEvent(ctx, e);
        if (turnModal_->dismissed()) {
            turnModal_.reset();
            selectFirstPlayerUnit();
        }
        return;  // the modal swallows every event while open (notice.h)
    }

    // Task 11: minimap drag/click-recenter and button hover all need a live
    // camera (viewport-rect math, click-to-recenter) -- forwarded before the
    // MouseMove early-return below so hud_ sees every mouse event this
    // screen does. Its bool return says whether (x,y) fell on HUD chrome
    // (bottom bar or the live minimap rect) -- Task 12's own map right-click/
    // hover-hint logic below must not fire there (see battle_hud.h).
    bool hudConsumed = false;
    if (camera_ && (e.type == UiEvent::MouseMove || e.type == UiEvent::MouseDown ||
                    e.type == UiEvent::MouseUp)) {
        hudConsumed = hud_.handleEvent(e, *camera_);
    }

    if (e.type == UiEvent::MouseMove) {
        mouseX_ = e.x;
        mouseY_ = e.y;
        // hud_'s own button-hover hint (messageText()) already takes
        // priority over whatever this sets -- "HUD chrome wins" is enforced
        // there, not by skipping the call here; but a stale map hint must
        // not linger once the pointer leaves the map, hence "" on chrome.
        if (camera_) hud_.setMapHint(hudConsumed ? "" : mapHint(e.x, e.y));
        updateCursor(ctx, e.x, e.y);
        return;
    }

    // battlefield.md "Selection model": RIGHT-click selects (friendly or
    // enemy); left-click is the Stage 6 order gesture and stays inert here.
    if (e.type == UiEvent::MouseDown) {
        if (camera_ && e.rightButton && !hudConsumed) handleMapRightClick(e.x, e.y);
        return;
    }

    if (e.type != UiEvent::KeyDown) return;

    if (e.keycode == UiKey::Escape) {
        // previousPhase pattern (OptionsScreen::handleEvent): return to
        // whichever select screen opened this one.
        if (ctx.screens) ctx.screens->requestPhase(ctx.screens->previousPhase());
        return;
    }

    if (!camera_) return;

    // Key -> (deltaCol, deltaRow), code-confirmed by chasing TWO shards
    // together rather than reading either alone (input_ScrollKeyToDir
    // 00484660's own 1..8 output does NOT match input_EdgeScrollTick's
    // 004d2eb0 screen-corner 1..8 numbering -- they are two DIFFERENT
    // direction spaces bridged by main_PostDeferredScrollKey 00434a80, which
    // translates an edge-hit dir into a synthetic arrow/Home/End/PageUp/
    // PageDown keydown and re-enters ScrollKeyToDir's path):
    //   input_ScrollMapView (00484350) switch on ScrollKeyToDir's dir is the
    //   actual (deltaCol,deltaRow) ground truth: 1=row-1, 2=row+1, 3=col+1,
    //   4=col-1, 5=row-1&col+1, 6=row+1&col+1, 7=row-1&col-1, 8=row+1&col-1.
    //   ScrollKeyToDir's scan-code table then gives: Up=1, Down=2, Right=3,
    //   Left=4, PageUp=5, PageDown=6, Home=7, End=8 -- so arrows are pure
    //   cardinals and Home/End/PageUp/PageDown are the four diagonals,
    //   matching their physical corners in the keypad arrow cluster
    //   (Home=top-left/NW, PageUp=top-right/NE, End=bottom-left/SW,
    //   PageDown=bottom-right/SE). This resolved an apparent contradiction:
    //   read in isolation, EdgeScrollTick's own screen-corner geometry
    //   assigns dir codes in a completely different order, which would have
    //   produced a nonsensical Left-arrow-scrolls-southeast mapping if
    //   applied directly.
    switch (e.keycode) {
        case UiKey::Up:       camera_->scrollBy(0, -1); break;
        case UiKey::Down:     camera_->scrollBy(0, 1); break;
        case UiKey::Right:    camera_->scrollBy(1, 0); break;
        case UiKey::Left:     camera_->scrollBy(-1, 0); break;
        case UiKey::PageUp:   camera_->scrollBy(1, -1); break;
        case UiKey::PageDown: camera_->scrollBy(1, 1); break;
        case UiKey::Home:     camera_->scrollBy(-1, -1); break;
        case UiKey::End:      camera_->scrollBy(-1, 1); break;
        default: break;
    }
}

void BattleScreen::update(AppContext&, double dtSeconds) {
    if (turnModal_ || !camera_) return;

    // input_EdgeScrollTick (004d2eb0): the SAME direction space as
    // input_ScrollMapView (see handleEvent's citation above), derived here
    // straight from the shard's screen-position geometry rather than
    // re-deriving it from the key table -- an edge hit is the exact
    // outermost pixel; a mid-edge band picks the cardinal, a kCornerBand-px
    // corner band picks the diagonal.
    constexpr int kW = IndexedFramebuffer::kWidth;
    constexpr int kH = IndexedFramebuffer::kHeight;
    const bool atLeft = mouseX_ == 0, atRight = mouseX_ == kW - 1;
    const bool atTop = mouseY_ == 0, atBottom = mouseY_ == kH - 1;
    const bool midX = mouseX_ > kCornerBand && mouseX_ < kW - kCornerBand;
    const bool midY = mouseY_ > kCornerBand && mouseY_ < kH - kCornerBand;

    int dCol = 0, dRow = 0;
    if (atTop && midX) {
        dRow = -1;
    } else if (atBottom && midX) {
        dRow = 1;
    } else if (atLeft && midY) {
        dCol = -1;
    } else if (atRight && midY) {
        dCol = 1;
    } else if ((atTop && mouseX_ >= kW - kCornerBand) || (atRight && mouseY_ < kCornerBand)) {
        dCol = 1; dRow = -1;                                        // top-right corner (NE)
    } else if ((atBottom && mouseX_ >= kW - kCornerBand) || (atRight && mouseY_ >= kH - kCornerBand)) {
        dCol = 1; dRow = 1;                                         // bottom-right corner (SE)
    } else if ((atTop && mouseX_ < kCornerBand) || (atLeft && mouseY_ < kCornerBand)) {
        dCol = -1; dRow = -1;                                       // top-left corner (NW)
    } else if ((atBottom && mouseX_ < kCornerBand) || (atLeft && mouseY_ >= kH - kCornerBand)) {
        dCol = -1; dRow = 1;                                        // bottom-left corner (SW)
    }

    if (dCol == 0 && dRow == 0) {
        edgeScrollAccum_ = 0.0;
        return;
    }
    edgeScrollAccum_ += dtSeconds;
    while (edgeScrollAccum_ >= kEdgeScrollPeriod) {
        camera_->scrollBy(dCol, dRow);
        edgeScrollAccum_ -= kEdgeScrollPeriod;
    }
}

void BattleScreen::render(AppContext& ctx, IndexedFramebuffer& fb) {
    fb.clear(0);

    if (camera_ && renderer_) {
        renderer_->renderTerrain(fb, *camera_, model_, ctx.smallFont.get());
        renderer_->renderUnits(fb, *camera_, model_);
    }

    // Task 11: the real HUD -- needs a live camera for the minimap's
    // viewport-rect math, so it draws only once camera_ is set (matching
    // renderer_'s own guard above; "never half-enters").
    if (camera_) hud_.render(ctx, fb, model_, *camera_);

    if (turnModal_) turnModal_->render(ctx, fb);
}

}  // namespace cwg2
