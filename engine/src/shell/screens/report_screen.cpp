#include "shell/screens/report_screen.h"

#include <exception>
#include <string>

#include "assets/lbm.h"
#include "platform/framebuffer.h"
#include "render/blit.h"
#include "render/palette.h"
#include "shell/screen_manager.h"
#include "shell/screens/select_common.h"
#include "ui/font_atlas.h"

namespace cwg2 {

namespace {

// --- Screen geometry, in 640x480 content pixels --------------------------
// state.md's report structural finding: the ten rows are NOT a per-row rect
// grid (that "layout rects/fonts per row" ask closed NEGATIVELY -- the
// original lays the report out as one word-wrapped text panel, not
// individually-placed label/value widgets). So this is a plain formatted
// text block: label at the left column, the two per-side values right-aligned
// under fixed "Conf."/"Union" column headers, matching gameplay.md §4/§11's
// two-column captures.
constexpr int kBlockTop = 96;   // first row baseline; leaves room for the headline above
constexpr int kRowPitch = 22;
constexpr int kLabelX = 150;
constexpr int kConfColRight = 470;   // right edge of the Conf. value column
constexpr int kUnionColRight = 590;  // right edge of the Union value column

constexpr uint8_t kInk = 224;       // cream/gold body text (parchment::kInkLight kin)
constexpr uint8_t kHeadlineInk = 224;

// The full-screen report backdrops (HOSPITAL.LBM, the win/defeat/draw scenes)
// carry a ~16px index-0 (colorkey) band along the bottom where the original
// composites its own wood window frame + `done` chrome (visible in gameplay.md
// captures 45/59). This port doesn't draw that frame yet (Task 15 chrome), so
// the raw index-0 band would otherwise show as the palette's bright-green
// colorkey. Mask it with a neutral dark bar as a placeholder frame.
constexpr int kChromeBandH = 24;

// The shared 0x3d* "next/done" click area, code-exact: id 0x367 rect
// (0x24e,0x1b7)-(0x271,0x1c9) (menu.md's Command Tent section / battlefield.md
// Task 10.5). Reused as this report's bottom-right `done` button.
constexpr Rect kDoneRect{590, 439, 35, 18};

void drawRightAligned(IndexedFramebuffer& fb, const FontAtlas& font, int right, int y,
                      const std::string& s, uint8_t ink) {
    const int w = font.textWidth(s);
    font.drawText(fb, right - w, y, s, ink);
}

}  // namespace

Rect ReportScreen::doneButtonRect() { return kDoneRect; }

const char* ReportScreen::backdropArtName(ReportMode mode, const std::optional<BattleGrade>& grade,
                                          int side) {
    // Mid-battle casualty report: hospital.lbm -- state.md:485, "the literal
    // art behind gameplay.md's sepia photo-montage backdrop", sole real caller
    // state_LoadHospitalScreen (00401300).
    if (mode == ReportMode::kMidBattle) return "HOSPITAL.LBM";

    // Endgame: the win/defeat/draw scene state_ShowBattleResultScreen
    // (004019b0) decodes per the grading tier (state.md:338, "selects the
    // win/defeat backdrop"). The corpus ships a 4-variant family per outcome
    // (REBDEF/REBDEF1/REBDEF2/REBDEF3, etc.). VERIFIED by decoding them: the
    // "3" suffix is the CAMPAIGN-summary art -- it BAKES its own headline
    // ("THE CAMPAIGN HAS ENDED IN A DRAW") into the pixels, so state.md's
    // unonwin3/unondef3 pin belongs to the campaign screen (state.md:498-502).
    // The NO-SUFFIX variant is the clean per-battle painted scene (no baked
    // text), matching gameplay.md §11 capture 59 (a painted defeat scene with
    // the grading sentence drawn as SEPARATE text). Which suffix the original's
    // per-battle report actually loads is a state.md BOUNDED DEAD END; the
    // no-suffix clean scene is this port's evidence-based choice (decoded-vs-
    // capture-59), flagged for a Task 15 live-oracle reconcile.
    if (!grade || grade->category == OutcomeCategory::kDraw) return "DRAW.LBM";
    const bool win = grade->category == OutcomeCategory::kVictory;
    if (side == 0) return win ? "REBWIN.LBM" : "REBDEF.LBM";
    return win ? "UNONWIN.LBM" : "UNONDEF.LBM";
}

ReportScreen::ReportScreen(ReportInputs inputs) : inputs_(std::move(inputs)) { buildRows(); }

void ReportScreen::buildRows() {
    const LossTotals& l = inputs_.losses;
    rows_.clear();
    rows_.reserve(10);

    // Rows in gameplay.md §4/§11's verbatim capture order. Each label is the
    // verbatim STRINGTABLE text (id cited); each value pair is [Conf, Union]
    // straight off the accumulator state.md's data-source table maps it to.
    rows_.push_back({"Men Killed", l.killed[0], l.killed[1]});               // id 223, CONFIRMED
    rows_.push_back({"Men Wounded", l.wounded[0], l.wounded[1]});           // id 224, CONFIRMED
    // Leaders Killed / Leaders Wounded: prefer the LIVE per-side pair
    // (leadersKilled/leadersWounded, combat_DrlRollLeaderCasualty) over the
    // DEAD CR pipeline's single combined leadersLost tally -- battle_state.h's
    // own directive ("Task 13's report screen should prefer these two").
    rows_.push_back({"Leaders Killed", l.leadersKilled[0], l.leadersKilled[1]});   // id 225
    rows_.push_back({"Leaders Wounded", l.leadersWounded[0], l.leadersWounded[1]});  // id 649
    rows_.push_back({"Men Deserted", l.deserted[0], l.deserted[1]});         // id 226, CONFIRMED
    // "Men Surrendered" (id 227): a CONFIRMED source, not a proxy -- combat
    // set 3 (LossTotals::eliminated, _DAT_005f4184/4188, state.md:525) is the
    // per-side surrender tally. The original bookkeeps surrender AS a form of
    // elimination in this same counter (battle_state.h / combat.md: "not a
    // fourth counter"), so the member is named for the mechanism (`eliminated`)
    // while THIS report row is its pinned "Men Surrendered" consumer.
    rows_.push_back({"Men Surrendered", l.eliminated[0], l.eliminated[1]});
    // Supply Captured / Weapon Cost Captured: HONEST ZERO-PLACEHOLDERS --
    // state.md's Task 4 pass "NOT LOCATED" for either accumulator's writer
    // (battle_state.h's supplyCaptured/weaponCostCaptured are unwritten by any
    // Stage 6 task). Rendered faithfully as 0, flagged in state.md's T15
    // backlog -- NOT fabricated.
    rows_.push_back({"Supply Captured", l.supplyCaptured[0], l.supplyCaptured[1]});         // id 228
    rows_.push_back({"Weapon Cost Captured", l.weaponCostCaptured[0], l.weaponCostCaptured[1]});  // id 229

    // The VP row -- the ONE structural difference between the two modes:
    //   mid-battle: "Value of Controlled Victory Hexes" (id 650) <- vpHexValue
    //   endgame:    "Victory Points from Victory Hexes"  (id 666) <- vpAccrued
    // Two DISTINCT BattleState members, two DISTINCT labels (state.md:
    // "two distinct quantities in the same row slot").
    if (inputs_.mode == ReportMode::kMidBattle)
        rows_.push_back({"Value of Controlled Victory Hexes", inputs_.vpHexValue[0], inputs_.vpHexValue[1]});
    else
        rows_.push_back({"Victory Points from Victory Hexes", inputs_.vpAccrued[0], inputs_.vpAccrued[1]});

    // "Victory Points" (id 230): the grand total. KNOWN DIVERGENCE / T15
    // backlog -- gameplay.md's captures show this strictly larger than the
    // hex-only VP (endgame 106 vs 42, mid 129 vs 25), i.e. it also folds in
    // casualty-derived VP whose accumulator this port never located. With only
    // the hex-capture writer pinned (vpAccrued), the port renders this from
    // vpAccrued, so it currently equals the endgame hex row -- flagged, not
    // invented.
    rows_.push_back({"Victory Points", inputs_.vpAccrued[0], inputs_.vpAccrued[1]});

    turnLine_ = "Turn " + std::to_string(inputs_.turn) + " of " + std::to_string(inputs_.totalTurns);

    // The endgame headline is the grade's own perspective-correct sentence
    // (turn.h's BattleGrade::headline). Mid-battle has none.
    if (inputs_.mode == ReportMode::kEndgame && inputs_.grade) headline_ = inputs_.grade->headline;

    // NOTE (T15 backlog, honest deferral): gameplay.md's captures also show an
    // "Ending Time : 19:00 on July 22, 1861" line (string id 232). state.md
    // marks its data source NOT TRACED (a g_TurnScheduleIndex-indexed
    // TURNTIME.TXT row, unconfirmed). This port does NOT fabricate a timestamp
    // -- the line is omitted until a future RE pass pins the source.
}

void ReportScreen::enter(AppContext& ctx) {
    dismissClicks_ = 0;
    dismissed_ = false;
    artLoaded_ = false;

    ctx.style.resolve(ctx.palette.master());
    try {
        backdrop_ = loadLbm(ctx.paths.picsDir() /
                            backdropArtName(inputs_.mode, inputs_.grade, inputs_.side));
        artLoaded_ = true;
        ctx.palette.setMaster(backdrop_.palette);
        ctx.style.resolve(ctx.palette.master());
    } catch (const std::exception& e) {
        if (ctx.screens) ctx.screens->showNotice(ctx, e.what());
    }

    // STOP-FLAG (music cue, honest deferral): gameplay.md observes funeral
    // music on the casualty report and sad music on the endgame report. The
    // looping-music seam EXISTS (ctx.music->play), but the specific track is
    // UNPINNED: state.md pins only numeric music ids 8/9/10/0xb (tier-keyed,
    // via g_MusicDescTable which audio_LoadMusicTable fills at runtime -- no
    // id->filename map in the notes), and the port has no one-shot event-WAV
    // player for av.md's pinned casrpt/eog event WAVs. Rather than invent a
    // filename, the cue is deliberately NOT wired here (T15 backlog).

    if (ctx.cursor) ctx.cursor->setShape(0);  // hand cursor, select-screen convention
}

void ReportScreen::advanceDismiss(AppContext& ctx) {
    if (dismissed_) return;
    ++dismissClicks_;
    if (dismissClicks_ < dismissClicksRequired()) return;
    dismissed_ = true;
    if (onDismiss_) onDismiss_(ctx);
}

void ReportScreen::handleEvent(AppContext& ctx, const UiEvent& e) {
    // ENTER works as OK everywhere (gameplay.md §11). The report is a
    // full-screen painted scene: a click anywhere counts toward the two-stage
    // (endgame) / single (mid-battle) dismissal, matching §11's "dismissed by
    // two clicks" (not a click strictly inside the `done` button rect).
    if (e.type == UiEvent::KeyDown &&
        (e.keycode == UiKey::Enter || e.keycode == UiKey::Escape || e.keycode == UiKey::Space)) {
        advanceDismiss(ctx);
        return;
    }
    if (e.type == UiEvent::MouseDown) advanceDismiss(ctx);
}

void ReportScreen::render(AppContext& ctx, IndexedFramebuffer& fb) {
    if (artLoaded_) {
        blitImage(fb, backdrop_, 0, 0);
        // Placeholder wood-frame chrome band (see kChromeBandH's citation):
        // hide the backdrop's raw index-0 colorkey band under a neutral dark
        // bar until Task 15 draws the real frame.
        const uint8_t dark = nearestIndex(ctx.palette.master(), Color{24, 16, 8});
        fillRect(fb, 0, IndexedFramebuffer::kHeight - kChromeBandH, IndexedFramebuffer::kWidth,
                 kChromeBandH, dark);
    } else {
        fb.clear(0);
    }

    if (!ctx.menuFont) return;
    const FontAtlas& f = *ctx.menuFont;

    // Endgame headline, centered near the top (gameplay.md §11) with a 1px
    // drop shadow so the pinned grading sentence stays legible over the painted
    // backdrop (the no-suffix scene carries no baked headline of its own).
    if (!headline_.empty()) {
        const uint8_t shadow = nearestIndex(ctx.palette.master(), Color{0, 0, 0});
        parchment::drawCentered(fb, f, 321, 41, headline_, shadow);
        parchment::drawCentered(fb, f, 320, 40, headline_, kHeadlineInk);
    }

    // Column headers "Conf." / "Union" (gameplay.md §4/§11 verbatim).
    const int headerY = kBlockTop - kRowPitch;
    drawRightAligned(fb, f, kConfColRight, headerY, "Conf.", kInk);
    drawRightAligned(fb, f, kUnionColRight, headerY, "Union", kInk);

    int y = kBlockTop;
    for (const ReportRow& r : rows_) {
        f.drawText(fb, kLabelX, y, r.label, kInk);
        drawRightAligned(fb, f, kConfColRight, y, std::to_string(r.conf), kInk);
        drawRightAligned(fb, f, kUnionColRight, y, std::to_string(r.uni), kInk);
        y += kRowPitch;
    }

    // Turn X of Y footer.
    f.drawText(fb, kLabelX, y + kRowPitch / 2, turnLine_, kInk);

    // The `done` button.
    parchment::drawCentered(fb, f, kDoneRect.x + kDoneRect.w / 2, kDoneRect.y + 2, "done", kInk);
}

}  // namespace cwg2
