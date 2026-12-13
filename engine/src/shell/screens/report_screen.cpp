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

// The full-screen report backdrops (GAMEOVER.LBM, the win/defeat/draw scenes)
// carry an index-0 (colorkey) band along the bottom where the original
// composites its own wood window frame + `done` chrome (gameplay.md captures
// 45/59). Task 15 draws that real chrome: a wood panel spanning the bottom,
// tall enough to seat the code-exact `done` button (kDoneRect) inside it, with
// a lighter wood-trim top edge -- matching capture 45's bottom band (a wood
// strip carrying the gold `done` button) and the wood-frame look sampled for
// WoodStyle from capture 12/59. The band top clears the last body line; its
// height is a composition match (capture 45's window chrome mapping isn't
// pixel-exact -- the screenshot is letterboxed, so the button-in-band layout is
// matched rather than a scaled pixel height).
constexpr int kChromeBandTop = 433;  // a few px above kDoneRect.y so the button seats in the wood

// The shared 0x3d* "next/done" click area, code-exact: id 0x367 rect
// (0x24e,0x1b7)-(0x271,0x1c9) (menu.md's Command Tent section / battlefield.md
// Task 10.5). Reused as this report's bottom-right `done` button.
constexpr Rect kDoneRect{590, 439, 35, 18};

}  // namespace

Rect ReportScreen::doneButtonRect() { return kDoneRect; }

namespace {

// The Confederate-relative outcome (1..5, below 3 a Confederate win) the human's grade stands for. Only
// its side of 3 is read here (art, cursor), so the category suffices: 1, 3 or 5.
int confRelativeOutcome(const std::optional<BattleGrade>& grade, int side) {
    if (!grade || grade->category == OutcomeCategory::kDraw) return 3;
    const bool confWon = (grade->category == OutcomeCategory::kVictory) == (side == 0);
    return confWon ? 1 : 5;
}

// The result screen's art stem, which 0042d020 WM_CREATE picks with the cursor (resultCursorId) from the
// outcome and g_CampaignSideFlag [0x4ed15c] (42d104..42d245, pins-screens.md §2.2): outcome 3 draw.lbm;
// <3 rebwin.lbm (side 0) / unondef.lbm (side 1); >3 rebdef.lbm / unonwin.lbm.
const char* resultArtStem(const std::optional<BattleGrade>& grade, int side) {
    const int outcome = confRelativeOutcome(grade, side);
    if (outcome == 3) return "DRAW";
    if (side == 0) return outcome < 3 ? "REBWIN" : "REBDEF";
    return outcome < 3 ? "UNONDEF" : "UNONWIN";
}

}  // namespace

std::string ReportScreen::backdropArtName(ReportMode mode, const std::optional<BattleGrade>& grade, int side,
                                          bool secondStage) {
    // Mid-battle casualty report: 0x3dc's wndproc 0042cdd0 decodes gameover.lbm on WM_CREATE (capture 45
    // matches it; pins-screens.md D4, #182). HOSPITAL.LBM is the 0x3d8 Field Hospital Recovery Report's.
    if (mode == ReportMode::kMidBattle) return "GAMEOVER.LBM";

    // The outcome art (resultArtStem). The first click re-decodes the name with "2" before the extension
    // (REBDEF2.LBM, the faded copy capture 60 shows); the "3" family is the campaign end's
    // (pins-screens.md §2.8).
    return std::string(resultArtStem(grade, side)) + (secondStage ? "2.LBM" : ".LBM");
}

int ReportScreen::cursorFrame(ReportMode mode, const std::optional<BattleGrade>& grade, int side) {
    // The casualty report keeps the select screens' hand (frame 0).
    if (mode == ReportMode::kMidBattle) return 0;
    // 0042d020 WM_CREATE sets UI mode [0x5f4e48] = 7, under which input_CursorIdForUiMode (0044e6c0,
    // 44e714) reads the cursor id [0x583b40] for the whole screen; both stay until the second click
    // clears them (42d3ca..). Every id here maps to the same sabre drawing (frames 22/24/30/32/38),
    // drawn in palette indices 192..196, so its colours are the outcome art's.
    return SpriteCursor::frameForCursorId(resultCursorId(confRelativeOutcome(grade, side), side));
}

int ReportScreen::resultCursorId(int outcome, int side) {
    // [0x583b40]: 0042d020 WM_CREATE (42d129 0x27; side 0: 42d18d 0x19 / 42d20f 0x17; side 1: 42d1bc
    // 0x1f / 42d23b 0x21) and the campaign end's 004019b0 (401a7a 0x27; side 0: 401a9e 0x19 / 401ab4
    // 0x17; side 1: 401ae5 0x1f / 401ac8 0x21) map the outcome and g_CampaignSideFlag the same way.
    if (outcome == 3) return 0x27;
    if (side == 0) return outcome < 3 ? 0x19 : 0x17;
    return outcome < 3 ? 0x1f : 0x21;
}

const char* ReportScreen::musicTrack(ReportMode mode, const std::optional<BattleGrade>& grade, int side) {
    // The casualty report: state_ChangePhase (0043cce0) plays id 6, Taps.wav, on entering 0x3dc
    // (pins-screens.md §3, #182). Leaving it re-enters the tent or the battle, which play their own.
    if (mode == ReportMode::kMidBattle) return musicFileForId(6);
    // 0042d020 WM_CREATE: a draw plays 11; otherwise by side and outcome, 8 Dixie (Rebel Victory) / 10
    // (Rebel Defeat) for a Confederate player, 7 Batlhymn (Union Victory) / 9 (Union Defeat) for a Union
    // one. MUSIC.TXT maps 9, 10 and 11 all to Johnysad.wav.
    const bool draw = !grade || grade->category == OutcomeCategory::kDraw;
    const bool win = grade && grade->category == OutcomeCategory::kVictory;
    const int id = draw ? 11 : side == 0 ? (win ? 8 : 10) : (win ? 7 : 9);
    return musicFileForId(id);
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
    rows_.push_back({"Leaders Wounded", l.leadersWounded[0], l.leadersWounded[1]});  // id 405 (cache slot 406)
    // Men Deserted (226) reads [0x7d0f90] and Men Surrendered (227) [0x7d0f98] (004306e0, 430950..4309a0).
    // Their live writers (state.md report table; pins-s51-reports.md §1): 00498be0's trapped branch adds the
    // unit's men to Surrendered when the attack came from an adjacent hex (498d4b) and to Deserted otherwise
    // (498dbd); 00497760's no-path removal adds to Deserted (497c03; its Surrendered add 497be8 is dead).
    // The port keeps them in LossTotals::deserted and LossTotals::surrendered.
    rows_.push_back({"Men Deserted", l.deserted[0], l.deserted[1]});
    rows_.push_back({"Men Surrendered", l.surrendered[0], l.surrendered[1]});
    // Supply Captured (0x7d0fa0) and Weapon Cost Captured (0x7d0fa8; pins-armory-logic §1.1). Both are
    // written in battle by 00494750: the supply arm (4947a8, Stage 43 #210; pins-supply.md §3.1) and the
    // weapon arm (captureWeaponCost). In the endgame report the weapon row is the settled pair
    // (settleCapturedWeapons, 00430da0's tail); Supply Captured is never settled.
    rows_.push_back({"Supply Captured", l.supplyCaptured[0], l.supplyCaptured[1]});         // id 228
    rows_.push_back({"Weapon Cost Captured", l.weaponCostCaptured[0], l.weaponCostCaptured[1]});  // id 229

    // The VP row -- the ONE structural difference between the two modes (004306e0 43086c..430875,
    // pins-vp.md §4.3):
    //   mid-battle (phase 0x3dc): "Value of Controlled Victory Hexes" (id 650) <- 00430c70, the live scan
    //   endgame:                  "Victory Points from Victory Hexes"  (id 666) <- [0x7d0fb8] pts_from_VPs
    if (inputs_.mode == ReportMode::kMidBattle)
        rows_.push_back({"Value of Controlled Victory Hexes", inputs_.controlledVpHexValue[0],
                         inputs_.controlledVpHexValue[1]});
    else
        rows_.push_back({"Victory Points from Victory Hexes", inputs_.vpFromHexes[0], inputs_.vpFromHexes[1]});

    // "Victory Points" (id 230): [0x7d0fb0] in both modes (430a42..430a6a), the .SCF seed plus every
    // battle-time writer (held-hex accrual, board exit, combat VP), so it exceeds the hex rows.
    rows_.push_back({"Victory Points", inputs_.vpAccrued[0], inputs_.vpAccrued[1]});

    // Turn (231) and Ending Time (232) are the casualty report's alone (004306e0 430a6d..430a77 skips both
    // unless the phase is 0x3dc; gameplay.md §4's capture shows them, §11's endgame capture does not).
    if (inputs_.mode == ReportMode::kMidBattle) {
        turnLine_ = "Turn " + std::to_string(inputs_.turn) + " of " + std::to_string(inputs_.totalTurns);
        endingTimeLine_ = "Ending Time : " + inputs_.endingTime + " on " + inputs_.endingDate;
    }

    // The endgame headline is the grade's own perspective-correct sentence
    // (turn.h's BattleGrade::headline). Mid-battle has none.
    if (inputs_.mode == ReportMode::kEndgame && inputs_.grade) headline_ = inputs_.grade->headline;
}

void ReportScreen::loadBackdrop(AppContext& ctx, const std::string& name) {
    artLoaded_ = false;
    try {
        backdrop_ = loadLbm(ctx.paths.picsDir() / name);
        artLoaded_ = true;
        ctx.palette.setMaster(backdrop_.palette);
        ctx.style.resolve(ctx.palette.master());
        wood_.resolve(ctx.palette.master());  // bottom-band chrome and `done` ink
    } catch (const std::exception& e) {
        if (ctx.screens) ctx.screens->showNotice(ctx, e.what());
    }
}

void ReportScreen::enter(AppContext& ctx) {
    dismissClicks_ = 0;
    dismissed_ = false;

    ctx.style.resolve(ctx.palette.master());
    loadBackdrop(ctx, backdropArtName(inputs_.mode, inputs_.grade, inputs_.side));

    heading_.reset();
    body_.reset();
    try {
        const bool mid = inputs_.mode == ReportMode::kMidBattle;
        const auto sheet = loadLbm(ctx.paths.picsDir() / (mid ? "FONTS.LBM" : "FONT5.LBM"));
        heading_ = FontAtlas::carve(sheet, mid ? kHospitalReportFontSpec : kCampaignSummaryFontSpec);
        body_ = FontAtlas::carve(sheet, mid ? kReportRowFontSpec : kResultRowFontSpec);
    } catch (const std::exception& e) {
        if (ctx.screens) ctx.screens->showNotice(ctx, e.what());
    }

    // The result screen starts its own music (0042d020 WM_CREATE; 0043cce0 skips 0x3d7); the casualty
    // report's is 0043cce0's id 6.
    if (const char* track = musicTrack(inputs_.mode, inputs_.grade, inputs_.side)) playMusic(ctx, track);

    if (ctx.cursor) ctx.cursor->setShape(cursorFrame(inputs_.mode, inputs_.grade, inputs_.side));
}

void ReportScreen::advanceDismiss(AppContext& ctx) {
    if (dismissed_) return;
    ++dismissClicks_;
    if (dismissClicks_ < dismissClicksRequired()) {
        // 0042d020's first click: the faded "2" art, then WM_PAINT draws the report (004306e0).
        loadBackdrop(ctx, backdropArtName(inputs_.mode, inputs_.grade, inputs_.side, /*secondStage=*/true));
        return;
    }
    dismissed_ = true;
    if (onDismiss_) onDismiss_(ctx);
}

void ReportScreen::handleEvent(AppContext& ctx, const UiEvent& e) {
    // ENTER works as OK everywhere (gameplay.md §11). The report is a
    // full-screen painted scene: a click anywhere counts toward the two-stage
    // (endgame) / single (mid-battle) dismissal, matching §11's "dismissed by
    // two clicks" (not a click strictly inside the `done` button rect).
    // A held key's auto-repeat does not count: one carried over from the 651 prompt or a modal would
    // otherwise run through both stages and on into the campaign before the grade is seen.
    if (e.type == UiEvent::KeyDown && !e.isRepeat &&
        (e.keycode == UiKey::Enter || e.keycode == UiKey::Escape || e.keycode == UiKey::Space)) {
        advanceDismiss(ctx);
        return;
    }
    if (e.type != UiEvent::MouseDown) return;
    // Both procedures act on WM_LBUTTONDOWN (0x201) only, so a right click does nothing: the result
    // screen 0042d020 and the mid-battle casualty report 0042cdd0 (#290).
    if (e.rightButton) return;
    advanceDismiss(ctx);
}

void ReportScreen::render(AppContext& ctx, IndexedFramebuffer& fb) {
    if (artLoaded_) blitImage(fb, backdrop_, 0, 0);
    else fb.clear(0);
    // The endgame's stage 1 paints only the art, with no wood band or `done` button, and any click
    // advances (0042d020, pins-screens.md §2.2; coordinator ruling).
    if (!showsReport()) return;

    if (artLoaded_) {
        // Real bottom-band chrome (see kChromeBandTop's citation): a wood panel
        // across the width, hiding the backdrop's raw index-0 colorkey band and
        // seating the `done` button, matching capture 45's wood window frame.
        wood_.drawPanel(fb, Rect{0, kChromeBandTop, IndexedFramebuffer::kWidth,
                                 IndexedFramebuffer::kHeight - kChromeBandTop});
    }

    if (artLoaded_ && ctx.menuFont) {
        wood_.drawButtonFace(fb, kDoneRect, false, false, true);
        parchment::drawCentered(fb, *ctx.menuFont, kDoneRect.x + kDoneRect.w / 2, kDoneRect.y + 2,
                                "done", wood_.textColor(true));
    }

    // 004306e0 selects the two faces by phase. 00430d00 draws both numbers from their left edges.
    if (!heading_ || !body_) return;
    heading_->drawTextPreserve(fb, 175, 70, headline_);
    heading_->drawTextPreserve(fb, 367, 100, "Conf.");
    heading_->drawTextPreserve(fb, 421, 100, "Union");
    int y = 130;
    for (const ReportRow& row : rows_) {
        body_->drawTextPreserve(fb, 175, y, row.label);
        body_->drawTextPreserve(fb, 385, y, std::to_string(row.conf));
        body_->drawTextPreserve(fb, 435, y, std::to_string(row.uni));
        y += 20;
    }
    heading_->drawTextPreserve(fb, 175, 350, turnLine_);
    heading_->drawTextPreserve(fb, 175, 380, endingTimeLine_);
}

}  // namespace cwg2
