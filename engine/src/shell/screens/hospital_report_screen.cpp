#include "shell/screens/hospital_report_screen.h"

#include <array>
#include <exception>
#include <string_view>
#include <utility>

#include "assets/lbm.h"
#include "render/blit.h"
#include "shell/campaign_flow.h"
#include "shell/screen_manager.h"
#include "shell/sfx_player.h"

namespace cwg2 {

namespace {

// 0x4eb1f8 (arrows, cmds 1/2) and 0x4eb1d0 (done, cmd 3): id, x, y, w, h, -, first sprite, command
// (bytes). The click areas 0x365..0x367 sit at the same places (pins-screens §2.5).
constexpr Rect kUpArrow{22, 78, 27, 35};
constexpr Rect kDownArrow{22, 386, 27, 35};
constexpr Rect kDone{590, 439, 42, 19};

// 0x4eb0b8: the six cuts 00401300 makes from the 0x5f3dc4 sheet (MOUSE01.LBM), x, y, w, h (bytes, stride
// 5 dwords): up, up pressed, down, down pressed, done, done pressed. The arrows name sprites 0 and 2 and
// done names 4; 00448210 draws the next cut while the widget is pressed (UiWidgetList::sprite). A
// disabled widget is not drawn from the sheet: 00448210 → 00448380 copies its rect back from the
// hospital.lbm backbuffer [0x5f4164], so it shows the painting, pressed or not.
constexpr Rect kSprites[6] = {{302, 1, 27, 35},  {358, 1, 27, 35},  {329, 1, 27, 35},
                              {385, 1, 27, 35},  {302, 37, 35, 17}, {338, 37, 35, 17}};
constexpr int kUpSprite = 0, kDownSprite = 2, kDoneSprite = 4;
// The widgets' indices in the UiWidgetList, in 00401360's list order (enter()).
enum { kDoneWidget, kDownWidget, kUpWidget };

// 0x4eb248: the text rect (71,45)-(622,429) (bytes).
constexpr Rect kTextRect{71, 45, 622 - 71, 429 - 45};
constexpr int kLineAdvance = 14;  // [0x5f4128]'s height, 00401260's divisor and 004d5ee0's step

}  // namespace

std::unique_ptr<Screen> makeHospitalReportScreen(const AppContext& ctx) {
    std::string text;
    if (ctx.campaign && (ctx.campaign->side == 0 || ctx.campaign->side == 1))
        text = ctx.campaign->report.text[static_cast<size_t>(ctx.campaign->side)];
    return std::make_unique<HospitalReportScreen>(std::move(text));
}

Rect HospitalReportScreen::upArrowRect() { return kUpArrow; }
Rect HospitalReportScreen::downArrowRect() { return kDownArrow; }
Rect HospitalReportScreen::doneButtonRect() { return kDone; }
Rect HospitalReportScreen::textRect() { return kTextRect; }
int HospitalReportScreen::visibleLines() { return kTextRect.h / kLineAdvance; }

HospitalReportScreen::HospitalReportScreen(std::string text) : text_(std::move(text)) {}

void HospitalReportScreen::enter(AppContext& ctx) {
    artLoaded_ = false;
    scroll_ = 0;
    doneCount_ = 0;
    samples_.clear();
    lines_.clear();
    // 00401360: the arrows (004d8b90, kind 5), then done (004d8830, kind 0), each linked in front, so
    // the list runs done, down, up. None overlap.
    widgets_ = UiWidgetList{};
    widgets_.add(UiWidgetList::Kind::kButton, kDone, 3, kDoneSprite);       // kDoneWidget
    widgets_.add(UiWidgetList::Kind::kArrow, kDownArrow, 2, kDownSprite);  // kDownWidget
    widgets_.add(UiWidgetList::Kind::kArrow, kUpArrow, 1, kUpSprite);      // kUpWidget
    ctx.style.resolve(ctx.palette.master());
    try {
        art_ = loadLbm(ctx.paths.picsDir() / "HOSPITAL.LBM");
        artLoaded_ = true;
        // render_SetPaletteRange(art, 10, 0xec): indices 10..245 come from the art. The art, the font
        // ink (115) and the MOUSE01 cuts (55..159) use nothing outside that range but index 1, the
        // art's keyed rows below the baked wood band, which show black as CampaignEndScreen's index-0
        // band does. So installing the whole art palette with 0 and 1 black is the same picture.
        std::array<Color, 256> pal = art_.palette;
        pal[0] = Color{0, 0, 0};
        pal[1] = Color{0, 0, 0};
        ctx.palette.setMaster(pal);
        ctx.style.resolve(ctx.palette.master());
    } catch (const std::exception& e) {
        if (ctx.screens) ctx.screens->showNotice(ctx, e.what());
    }
    // The font, the widget sprites and the sample are not load-bearing: without them done still
    // leaves (by key, or by a click on its rect).
    try {
        font_ = FontAtlas::carve(loadLbm(ctx.paths.picsDir() / "FONTS.LBM"), kHospitalReportFontSpec);
        // 004d63b0 counts the lines 004d5ee0 paints: the 004d5cb0 break rules (space or '-', '\n',
        // glyph advance only, a tab measuring 0) that wrapCentered ports (pins-interlude §4).
        for (const CenteredLine& l : wrapCentered(*font_, text_, kTextRect.w)) lines_.push_back(l.text);
    } catch (const std::exception&) {
        font_.reset();
    }
    try {
        sprites_ = loadLbm(ctx.paths.picsDir() / "MOUSE01.LBM");
    } catch (const std::exception&) {
        sprites_.reset();
    }
    try {
        soundFx_ = loadSoundFx(ctx.paths.spreadDir() / "SOUNDFX.TXT");
    } catch (const std::exception&) {
        soundFx_ = SoundFxTable{};
    }
    // The music (id 12, Grace): phaseMusic's for GamePhase::HospitalReport; the battle's in-battle open
    // plays it itself (BattleScreen::openHospitalReport).
    if (ctx.cursor) ctx.cursor->setShape(0);
}

void HospitalReportScreen::done(AppContext& ctx) {
    if (doneCount_ > 0) return;  // the phase is already leaving
    ++doneCount_;
    // cmd 3: audio_StartSample(3,1) (row 3, Butpress.wav; re/notes/av.md) on either branch. With
    // [0x4fe538] clear, the interlude's continue: growth (004aab80), then the Armory (0x3da), through
    // continueAfterHospitalReport. Set (the battle menu's open), back to the battle (onDone_).
    if (const std::string* wav = soundFx_.rowFilename(kSoundFxButpressRow)) {
        samples_.push_back(*wav);
        if (ctx.sfx) ctx.sfx->play(*wav);
    }
    if (onDone_)
        onDone_(ctx);
    else
        continueAfterHospitalReport(ctx);
}

void HospitalReportScreen::handleEvent(AppContext& ctx, const UiEvent& e) {
    if (e.type == UiEvent::KeyDown) {
        // The port's keyboard done, as on the other report screens; a held key's repeat does not count.
        if (!e.isRepeat && (e.keycode == UiKey::Enter || e.keycode == UiKey::Escape || e.keycode == UiKey::Space))
            done(ctx);
        return;
    }
    // Only the widgets act, on the left button. 00401000 has no click handler of its own, so a click
    // elsewhere does nothing.
    command(ctx, widgets_.handleEvent(e));
}

void HospitalReportScreen::update(AppContext& ctx, double dtSeconds) { command(ctx, widgets_.update(dtSeconds)); }

void HospitalReportScreen::command(AppContext& ctx, int id) {
    // 00401000's 0x508. The arrows' commands gate on the scroll (004012d0 / 004012e0), so a disabled
    // arrow, which still takes the press, does nothing.
    switch (id) {
        case 1:
            if (canScrollUp()) --scroll_;
            break;
        case 2:
            if (canScrollDown()) ++scroll_;
            break;
        case 3:
            done(ctx);
            break;
        default:
            break;
    }
}

void HospitalReportScreen::render(AppContext&, IndexedFramebuffer& fb) {
    if (artLoaded_)
        blitImage(fb, art_, 0, 0);
    else
        fb.clear(0);

    // 004480f0: done, and the arrows while they can scroll (a disabled one shows the art beneath it,
    // 00448380; with 27 lines or fewer both are disabled, 00401260), each in its pressed cut while held.
    if (sprites_) {
        const auto put = [&](int w) {
            const Rect& c = kSprites[widgets_.sprite(w)];
            const Rect& at = widgets_.rect(w);
            blitImageRect(fb, *sprites_, c.x, c.y, c.w, c.h, at.x, at.y, true);
        };
        put(kDoneWidget);
        if (canScrollDown()) put(kDownWidget);
        if (canScrollUp()) put(kUpWidget);
    }
    if (!font_) return;

    // 004d5ee0(−1, text, [0x5f4128], fb, 0x4eb248, align 0, skip = scroll): preserve ink, glyph-width
    // advance, no kerning. Lines from the scroll line down while the line's bottom fits the rect. A tab
    // moves the line's anchor 180 px right and puts the pen on it, whatever the text before it covered
    // (4d60e8..4d60fe).
    int y = kTextRect.y;
    for (int i = scroll_; i < lineCount() && y + kLineAdvance <= kTextRect.y + kTextRect.h; ++i) {
        const std::string_view line = lines_[static_cast<size_t>(i)];
        int anchor = kTextRect.x;
        size_t from = 0;
        for (size_t k = 0; k <= line.size(); ++k) {
            if (k < line.size() && line[k] != '\t') continue;
            font_->drawTextPreserve(fb, anchor, y, line.substr(from, k - from), /*kern=*/false);
            anchor += kTabStep;
            from = k + 1;
        }
        y += kLineAdvance;
    }
}

}  // namespace cwg2
