#include "shell/screens/campaign_end_screen.h"

#include <cctype>
#include <cstdio>
#include <exception>
#include <string_view>

#include "assets/lbm.h"
#include "render/blit.h"
#include "shell/screen_manager.h"
#include "shell/screens/report_screen.h"

namespace cwg2 {

namespace {

// 0x4eb3e0: the two scroll arrows (id, x, y, w, h, -, first sprite, command), bytes.
constexpr Rect kUpArrow{22, 78, 27, 35};
constexpr Rect kDownArrow{22, 386, 27, 35};
// 0x4eb278: the arrow sprites cut from the 0x5f3dc4 sheet (MOUSE01.LBM, re/notes/av.md), 25x33 each:
// up, up pressed, down, down pressed. The widgets name sprites 0 and 2; 00448210 draws the next cut
// while the arrow is pressed (UiWidgetList::sprite). A disabled widget is not drawn from the sheet:
// 00448210 -> 00448380 copies its rect back from the backbuffer [0x5f4164] the art was decoded into
// (00401c10, 004d8b90), so it shows the painting, pressed or not (#198).
constexpr Rect kSprites[4] = {{17, 314, 25, 33}, {17, 351, 25, 33}, {46, 314, 25, 33}, {46, 351, 25, 33}};
constexpr int kUpSprite = 0, kDownSprite = 2;
// The arrows' indices in the UiWidgetList, in 00401c10's list order (each linked in front).
enum { kDownWidget, kUpWidget };

// 0x4eb430: the summary's paint rect (83,100)-(527,454).
constexpr Rect kTextRect{83, 100, 527 - 83, 454 - 100};
// 004d6130's tab stops, cumulative from the line start: +0x81, +0x7d, +0x39. The summary never
// has more than three tabs on a line; a fourth repeats the last step (004d6130 keeps local_4 = 0x39 once iVar5 >= 4).
constexpr int kTabSteps[3] = {0x81, 0x7d, 0x39};
// 00401910 pages with [0x5f4128]'s line height (14), the painter with [0x5f2904]'s (also 14).
constexpr int kLineAdvance = 14;

// The headline: "%s %s" (0x4eb440) at x 0xc6 (side 0) or 0xdf (side 1), y 0x5b.
constexpr int kHeadlineX[2] = {0xc6, 0xdf};
constexpr int kHeadlineY = 0x5b;

std::string upper(std::string s) {  // 00474fe0
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

}  // namespace

CampaignEndInputs campaignEndInputs(const CampaignRun& run) {
    CampaignEndInputs in;
    in.side = run.side;
    in.grade = campaignGrade(run);
    in.history = run.history;
    in.killed = run.killed;
    in.wounded = run.wounded;
    in.vp = run.vp;
    return in;
}

std::unique_ptr<Screen> makeCampaignEndScreen(const AppContext& ctx) {
    return std::make_unique<CampaignEndScreen>(ctx.campaign ? campaignEndInputs(*ctx.campaign)
                                                            : CampaignEndInputs{});
}

Rect CampaignEndScreen::upArrowRect() { return kUpArrow; }
Rect CampaignEndScreen::downArrowRect() { return kDownArrow; }
Rect CampaignEndScreen::textRect() { return kTextRect; }
int CampaignEndScreen::visibleLines() { return kTextRect.h / kLineAdvance; }

const char* CampaignEndScreen::artName(int grade, int side) {
    // 004019b0 (strings 0x4eb448..80, bytes): the per-battle art pick (pins-screens §2.2) with the
    // "3" suffix, whose art bakes "THE CAMPAIGN HAS ENDED IN A".
    if (grade == 3) return "DRAW3.LBM";
    if (grade < 3) return side == 0 ? "REBWIN3.LBM" : "UNONDEF3.LBM";
    return side == 1 ? "UNONWIN3.LBM" : "REBDEF3.LBM";
}

const char* CampaignEndScreen::musicTrack(int grade, int side) {
    // 004019b0: music id 11 for a draw; side 0 → 8 below 3, else 10; side 1 → 9 below 4, else 7.
    int id = 11;
    if (grade != 3) id = side == 0 ? (grade < 3 ? 8 : 10) : (grade < 4 ? 9 : 7);
    return musicFileForId(id);
}

std::string CampaignEndScreen::outcomeLabel(int grade, int side) {
    // 00430fc0 (string slots 0x5e0e60/68/70, 0x5e129c/a0 → ids 236, 238, 240, 677, 678).
    switch (grade) {
        case 1: return side != 0 ? "Major Defeat" : "Major Victory";
        case 2: return side != 0 ? "Minor Defeat" : "Minor Victory";
        case 3: return "Draw";
        case 4: return side != 1 ? "Minor Defeat" : "Minor Victory";
        case 5: return side == 1 ? "Major Victory" : "Major Defeat";
        default: return "";
    }
}

std::string CampaignEndScreen::headline(int grade, int side) {
    if (grade == 3) return "";
    // Side names: 720 "Confederate", 719 "Union" (slots 0x5e1348 / 0x5e1344).
    return upper(std::string(side == 0 ? "Confederate" : "Union") + " " + outcomeLabel(grade, side));
}

std::string CampaignEndScreen::summaryText(const CampaignEndInputs& in) {
    // 00401c40 (format strings 0x4eb48c..550, bytes). The battle lines are uppercased; the
    // losses and VP blocks are not.
    std::string t = "\n\n";
    t += upper("Battles Fought\t\tVictory Level\n\n");
    for (const CampaignBattleRecord& b : in.history)
        t += upper(b.fullName + "\t\t" + outcomeLabel(b.column, in.side) + "\n");
    t += "\n\n";
    t += "CONFEDERATE LOSSES\t\tUNION LOSSES\n\n";
    t += "Killed\tWounded\tKilled\tWounded\n\n";
    char buf[96];
    std::snprintf(buf, sizeof buf, "%d\t%d\t%d\t%d\n\n\n", in.killed[0], in.wounded[0], in.killed[1],
                  in.wounded[1]);
    t += buf;
    t += "Confederate Victory Points\t\tUnion Victory Points\n\n";
    std::snprintf(buf, sizeof buf, "%d\t\t%d\n", in.vp[0], in.vp[1]);
    t += buf;
    return t;
}

CampaignEndScreen::CampaignEndScreen(CampaignEndInputs inputs)
    : inputs_(std::move(inputs)), text_(summaryText(inputs_)) {}

void CampaignEndScreen::enter(AppContext& ctx) {
    artLoaded_ = false;
    left_ = false;
    scroll_ = 0;
    lines_.clear();
    widgets_ = UiWidgetList{};
    widgets_.add(UiWidgetList::Kind::kArrow, kDownArrow, 2, kDownSprite);  // kDownWidget
    widgets_.add(UiWidgetList::Kind::kArrow, kUpArrow, 1, kUpSprite);      // kUpWidget
    ctx.style.resolve(ctx.palette.master());
    try {
        art_ = loadLbm(ctx.paths.picsDir() / artName(inputs_.grade, inputs_.side));
        artLoaded_ = true;
        // render_SetPaletteRange(art, 10, 0xec): indices 10..245 come from the art. The art, the
        // FONT5 ink (244/245) and the arrow ink (192..196) use nothing outside that range but index
        // 0, the art's bottom band, which stays the system black.
        std::array<Color, 256> pal = art_.palette;
        pal[0] = Color{0, 0, 0};
        ctx.palette.setMaster(pal);
        ctx.style.resolve(ctx.palette.master());
    } catch (const std::exception& e) {
        if (ctx.screens) ctx.screens->showNotice(ctx, e.what());
    }
    // The summary font and the arrows are not load-bearing: without them the screen still leaves
    // on a click.
    try {
        font_ = FontAtlas::carve(loadLbm(ctx.paths.picsDir() / "FONT5.LBM"), kCampaignSummaryFontSpec);
        // 004d63b0 counts the lines 004d6130 will paint: the same break rules as 004d5cb0's scan,
        // which wrapCentered ports (the width snapshot is unused here: the summary is left-aligned).
        for (const CenteredLine& l : wrapCentered(*font_, text_, kTextRect.w)) lines_.push_back(l.text);
    } catch (const std::exception&) {
        font_.reset();
    }
    try {
        arrows_ = loadLbm(ctx.paths.picsDir() / "MOUSE01.LBM");
    } catch (const std::exception&) {
        arrows_.reset();
    }
    if (const char* track = musicTrack(inputs_.grade, inputs_.side)) playMusic(ctx, track);
    // 004019b0 sets the cursor id [0x583b40] as the result screen does (ReportScreen::resultCursorId) and
    // 004015f0 then UI mode 7 (4016b1), under which 0044e6c0 shows it for the whole screen.
    if (ctx.cursor) {
        const int cursorId = ReportScreen::resultCursorId(inputs_.grade, inputs_.side);
        ctx.cursor->setShape(SpriteCursor::frameForCursorId(cursorId));
    }
}

void CampaignEndScreen::exit(AppContext& ctx) {
    // The campaign is over whichever way the screen is left.
    ctx.campaign.reset();
}

void CampaignEndScreen::leave(AppContext& ctx) {
    if (left_) return;
    left_ = true;
    // 004015f0: g_GameType = -1 and the 0x3d6 main menu (exit() ends the campaign).
    if (ctx.screens) ctx.screens->requestPhase(GamePhase::MainMenu);
}

void CampaignEndScreen::handleEvent(AppContext& ctx, const UiEvent& e) {
    if (e.type == UiEvent::KeyDown) {
        // Command 3 (done) leaves as a click does.
        if (e.keycode == UiKey::Enter || e.keycode == UiKey::Escape || e.keycode == UiKey::Space)
            leave(ctx);
        return;
    }
    // 00447d60 gives the arrows the left press first; it returns 0, so the window's own 0x201 below
    // still runs on a click an arrow took.
    command(widgets_.handleEvent(e));
    // 004015f0 leaves on WM_LBUTTONDOWN (0x201) only; a right press goes to DefWindowProc (#270).
    if (e.type != UiEvent::MouseDown || e.rightButton) return;
    // 004015a0 keeps a click off the exit when it lands "on" an arrow, but its bottom bound compares
    // y+h with the mouse x, and its other bounds are strict. So any click with 22 < x < 49 below
    // y = 78 stays (pins-screens §2.8 quirk, ported as is), and a click on an enabled arrow's edge
    // (x = 22 or 49, or the up arrow's top row y = 78) both scrolls and leaves.
    for (const Rect& r : {kUpArrow, kDownArrow})
        if (e.x > r.x && e.y > r.y && e.x < r.x + r.w && e.x < r.y + r.h) return;
    leave(ctx);
}

void CampaignEndScreen::update(AppContext&, double dtSeconds) { command(widgets_.update(dtSeconds)); }

void CampaignEndScreen::command(int id) {
    // 004015f0's 0x508: the arrows' commands gate on the scroll (00401980 / 00401990), so a disabled
    // arrow, which still takes the press, does nothing.
    if (id == 1 && canScrollUp()) --scroll_;
    if (id == 2 && canScrollDown()) ++scroll_;
}

void CampaignEndScreen::render(AppContext&, IndexedFramebuffer& fb) {
    if (artLoaded_)
        blitImage(fb, art_, 0, 0);
    else
        fb.clear(0);

    // 004480f0: the arrows while they can scroll; a disabled one shows the art beneath it (00448380).
    if (arrows_) {
        const auto put = [&](int w) {
            const Rect& c = kSprites[widgets_.sprite(w)];
            const Rect& at = widgets_.rect(w);
            blitImageRect(fb, *arrows_, c.x, c.y, c.w, c.h, at.x, at.y, true);
        };
        if (canScrollDown()) put(kDownWidget);
        if (canScrollUp()) put(kUpWidget);
    }
    if (!font_) return;

    // The headline (004d5760, preserve ink).
    const std::string head = headline(inputs_.grade, inputs_.side);
    if (!head.empty()) font_->drawTextPreserve(fb, kHeadlineX[inputs_.side == 0 ? 0 : 1], kHeadlineY, head);

    // 004d6130 with ink -1: preserve ink, glyph-width advance, no kerning; lines from the scroll
    // position down while the line's bottom fits the rect.
    int y = kTextRect.y;
    for (int i = scroll_; i < lineCount() && y + font_->height() <= kTextRect.y + kTextRect.h; ++i) {
        const std::string_view line = lines_[static_cast<size_t>(i)];
        int lineStart = kTextRect.x;
        int pen = lineStart;
        int tabs = 0;
        size_t from = 0;
        for (size_t k = 0; k <= line.size(); ++k) {
            if (k < line.size() && line[k] != '\t') continue;
            font_->drawTextPreserve(fb, pen, y, line.substr(from, k - from), /*kern=*/false);
            if (k == line.size()) break;
            lineStart += kTabSteps[tabs < 3 ? tabs : 2];
            ++tabs;
            pen = lineStart;
            from = k + 1;
        }
        y += kLineAdvance;
    }
}

}  // namespace cwg2
