#include "shell/screens/campaign_select_screen.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <exception>
#include <iterator>
#include <string>

#include "assets/lbm.h"
#include "gamedata/game_set.h"
#include "gamedata/resolve_sibling.h"
#include "gamedata/scenario.h"
#include "render/blit.h"
#include "shell/campaign_flow.h"
#include "shell/screen_manager.h"
#include "shell/screens/select_common.h"
#include "ui/font_atlas.h"

namespace cwg2 {

namespace {

// --- Screen geometry, in 640x480 content pixels ---------------------------
// Shared with battle select: same BACKDRP5 + STARTJ art, so the well, flags,
// instruction panel, bottom plates, and status strip sit at the same places.
// (Their rects are duplicated per screen deliberately — the shared unit only
// owns the well-interior math, not these positions.)

constexpr int kScreenW = 640;

// The single "CAMPAIGNS" list well (battle select's left well, same geometry).
constexpr Rect kWell{10, 101, 229, 152};

// The campaign-overview painting. The .MRT is a 640x480 image whose framed art
// occupies its top-left corner (index-0 elsewhere). 004d7ba0 blits its
// (0,0,388,155) cut colour-keyed at (0xf1,0x62) (bytes, table 0x4ff470;
// pins-screens §2.9 / D2); capture 05's frame gives about (243,101).
constexpr int kPaintingOriginX = 241;
constexpr int kPaintingOriginY = 98;
constexpr int kPaintingCutW = 388;
constexpr int kPaintingCutH = 155;
// The on-screen gold-frame rect (outer), for tests/reference only: the .MRT's own
// frame sits at about (66,3) inside it. Nothing is drawn from this rect.
constexpr Rect kPaintingFrame{kPaintingOriginX + 71, kPaintingOriginY + 3, 261, 151};

// Flag pickers: the shared slots (select_common.h, pins-screens §2.1 / D1).
constexpr Rect kFlagConf = parchment::kFlagSlotConfederate;
constexpr Rect kFlagUnion = parchment::kFlagSlotUnion;

// Gold instruction panel (static welcome text).
constexpr Rect kInstrPanel{104, 267, 432, 79};

// Embossed bottom plates (atlas rect == screen rect; the label draws on top).
constexpr Rect kBtnOptionsRect{10, 371, 86, 27};
constexpr Rect kBtnBackRect{10, 403, 86, 27};
constexpr Rect kBtnStartRect{544, 403, 86, 27};

// Status strip along the very bottom (also covers BACKDRP5's green key band).
constexpr Rect kStatusBar{0, 460, kScreenW, 20};

// Palette indices, shared byte-for-byte between BACKDRP5 and STARTJ (verified),
// so drawing chrome/text through the parchment master is exact.
constexpr uint8_t kInkDark = 34;      // near-black: headings, list rows, labels
constexpr uint8_t kInkLight = 224;    // cream: selected row + status text
constexpr uint8_t kSelFill = 96;      // dark brown bar behind the selected row
constexpr uint8_t kStatusFill = 128;  // dark red status strip
// The scrollbar thumb is a raised gold bevel resolved from the live palette
// (parchment::resolveThumbColors), not a fixed index.

// 004d72d0's START refusal (pins-screens §2.1 / D6): modal 0x66, untitled, with
// id 683 on campaign select whichever of the flag or the campaign is missing (the
// phase picks the string, 4d7308..4d7341). Verbatim RT_STRING 683.
constexpr const char* kStartRefusal =
    "General, you must select a Flag and a Campaign before Starting.\n"
    "Make sure the Options are to your liking.\n"
    "Some choices can only be made prior to play.";

// The battle-choice screen's strings (pins-screens §2.4), verbatim RT_STRING ids.
constexpr const char* kChoiceHeading = "PLEASE CHOOSE YOUR NEXT BATTLE";  // 702, uppercase as drawn
constexpr Rect kChoiceHeadingRect{239, 30, 162, 68};                       // (239,30)-(401,98)
constexpr const char* kChoiceListHeader = "BATTLES";                       // 703
// 704: the description panel with nothing highlighted.
const char* kChoiceInstructions[] = {
    "You must choose which battle to fight next.",
    "Select your choice from the list.",
};
// 0045a550 with nothing highlighted: modal 0x66 with id 669 (the 0x5e127c slot).
constexpr const char* kChoiceRefusal =
    "Sir, you must choose a Flag and a Scenario before starting.\n"
    "Make sure the Options are to your liking,\n"
    "as some can only be set before the battle.";

// The static instruction paragraph (shellflow.md row 6 / capture 05 wording).
// UI chrome text, not game data — safe to author here (English/ASCII shell).
const char* kInstructions[] = {
    "Welcome, General.",
    "",
    "To get started:",
    "Select a campaign from the Campaign list.",
    "Choose which army you will command by clicking on a flag.",
    "Press the Options button to set game options prior to play.",
    "When your selections are complete, press Start to begin.",
};

// The static paragraph in the gold panel, vertically centred.
template <size_t N>
void drawInstructions(IndexedFramebuffer& fb, const FontAtlas& f, const char* (&lines)[N]) {
    const parchment::InstructionLayout lay =
        parchment::instructionLayout(kInstrPanel.h, f.height(), static_cast<int>(N));
    int iy = kInstrPanel.y + lay.topInset;
    for (const char* line : lines) {
        f.drawText(fb, kInstrPanel.x + 12, iy, line, kInkDark);
        iy += lay.pitch;
    }
}

}  // namespace

Rect CampaignSelectScreen::wellRect() { return kWell; }
Rect CampaignSelectScreen::flagRectConfederate() { return kFlagConf; }
Rect CampaignSelectScreen::flagRectUnion() { return kFlagUnion; }
Rect CampaignSelectScreen::paintingFrame() { return kPaintingFrame; }

Rect CampaignSelectScreen::buttonRect(int id) {
    switch (id) {
        case kBtnOptions: return kBtnOptionsRect;
        case kBtnBack: return kBtnBackRect;
        case kBtnStart: return kBtnStartRect;
        default: return {};
    }
}

void CampaignSelectScreen::enter(AppContext& ctx) {
    artLoaded_ = false;
    choice_ = ctx.campaign && !ctx.campaign->pendingChoices.empty();
    rowNames_.clear();
    descriptions_.clear();
    mrtPaths_.clear();
    cmpPaths_.clear();
    choiceStems_.clear();
    defaultMrt_.clear();
    painting_ = IndexedImage{};
    list_ = ListBox(kWell);
    lastSel_ = -1;
    side_ = ArmySide::None;
    std::fill(std::begin(chromeIndex_), std::end(chromeIndex_), false);

    // Resolve style against the live master BEFORE the art try (screens
    // invariant): the failure path's showNotice() needs a drawable style.
    ctx.style.resolve(ctx.palette.master());
    try {
        backdrop_ = loadLbm(ctx.paths.picsDir() / "BACKDRP5.LBM");
        atlas_ = loadLbm(ctx.paths.picsDir() / "STARTJ.LBM");
        artLoaded_ = true;
        ctx.palette.setMaster(backdrop_.palette);  // STARTJ shares 10..236
        ctx.style.resolve(ctx.palette.master());
        // Indices the chrome/text/overlays own — protected from the painting's
        // palette band so those keep BACKDRP5's colours regardless of which
        // .MRT is shown (see showPainting).
        for (uint8_t px : backdrop_.pixels) chromeIndex_[px] = true;
        for (uint8_t px : atlas_.pixels) chromeIndex_[px] = true;
        for (uint8_t i : {kInkDark, kInkLight, kSelFill, kStatusFill})
            chromeIndex_[i] = true;
    } catch (const std::exception& e) {
        ctx.screens->showNotice(ctx, e.what());
    }

    if (choice_) {
        // The choice screen shows the running campaign's side, fixed (00459dc0 copies
        // g_CampaignSideFlag), and cannot change it.
        side_ = ctx.campaign->side == 0 ? ArmySide::Confederate : ArmySide::Union;
        buildChoiceList(ctx);
    } else {
        buildCampaignList(ctx);
    }

    // Build the skinned list well. The gold frame + gutter are baked into STARTJ,
    // so the ListBox draws no chrome of its own; rows use the readable menu font
    // (FIX: list-font), the dark selection bar with cream ink, and a raised gold
    // thumb (FIX: scrollbar). kSelFill is the protected dark bar index — using a
    // raw-resolved black instead would let showPainting's .MRT overlay recolour
    // it (it is not in chromeIndex_); the oracle shows no selected row to match,
    // so the existing protected dark fill stands. Thumb golds resolve here.
    const parchment::ThumbColors tc =
        parchment::resolveThumbColors(ctx.palette.master());
    listSkin_.emplace(ctx.menuFont.get(), kInkDark, kInkLight, kSelFill,
                      tc.face, tc.lite, tc.dark);
    list_.setSkin(&*listSkin_);
    list_.setItems(rowNames_);

    // At rest (no selection) the screen shows DEFAULT.MRT, the no-selection
    // overview art (capture 05). Its absence is non-fatal — the frame just stays
    // empty until a campaign is picked — so this is guarded separately from the
    // hard BACKDRP5/STARTJ load above. The choice screen shows the running
    // campaign's own .MRT throughout (0045a3d0).
    if (artLoaded_) {
        defaultMrt_ = choice_ ? resolveSiblingCaseInsensitive(ctx.paths.campaignDir(),
                                                              ctx.campaign->info.portrait)
                              : ctx.paths.campaignDir() / "DEFAULT.MRT";
        showPainting(ctx, defaultMrt_);
    }

    updateStatus();
    // Hand cursor everywhere on the select screens, buttons included (row 9).
    if (ctx.cursor) ctx.cursor->setShape(0);
}

void CampaignSelectScreen::buildCampaignList(AppContext& ctx) {
    // Populate the single list from the campaign corpus. listCampaigns() sorts
    // by fullName (the UI order); a corrupt campaign becomes a `problems` entry
    // rather than aborting the listing.
    try {
        Listing<CampaignListEntry> listing = listCampaigns(ctx.paths);
        for (const CampaignListEntry& e : listing.entries) {
            rowNames_.push_back(e.info.fullName);
            descriptions_.push_back(e.info.description);  // shown on selection
            // The overview .MRT is the campaign's "portrait" sibling (same dir).
            mrtPaths_.push_back(e.cmpPath.parent_path() / e.info.portrait);
            cmpPaths_.push_back(e.cmpPath);
        }
        if (!listing.problems.empty()) {
            std::string msg = "Some campaigns could not be read:\n";
            const int kMaxShown = 8;
            int shown = 0;
            for (const std::string& p : listing.problems) {
                if (shown++ == kMaxShown) {
                    msg += "...and " +
                           std::to_string(static_cast<int>(listing.problems.size()) -
                                          kMaxShown) +
                           " more.";
                    break;
                }
                msg += p + "\n";
            }
            ctx.screens->showNotice(ctx, msg);
        }
    } catch (const std::exception& e) {
        // A missing CAMPAIGN directory throws; surface it, leave the list empty.
        // Only raise if the art path didn't already put up a notice.
        if (!ctx.screens->noticeOpen()) ctx.screens->showNotice(ctx, e.what());
    }
}

void CampaignSelectScreen::buildChoiceList(AppContext& ctx) {
    struct Row {
        std::string name, description, stem;
    };
    std::vector<Row> rows;
    std::string problems;
    for (const std::string& token : ctx.campaign->pendingChoices) {
        try {
            const ScenarioInfo info = loadScenarioInfo(
                resolveSiblingCaseInsensitive(ctx.paths.scenarioDir(), token + ".SCF"));
            rows.push_back({info.fullName, info.shortDescription, token});
        } catch (const std::exception& e) {
            problems += token + ": " + e.what() + "\n";
        }
    }
    // 00459f20 sorts the rows with 0045a210: _strcmpi over the .SCF full_filename.
    std::stable_sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) {
        return std::lexicographical_compare(
            a.name.begin(), a.name.end(), b.name.begin(), b.name.end(), [](char x, char y) {
                return std::tolower(static_cast<unsigned char>(x)) <
                       std::tolower(static_cast<unsigned char>(y));
            });
    });
    for (Row& r : rows) {
        rowNames_.push_back(std::move(r.name));
        descriptions_.push_back(std::move(r.description));
        choiceStems_.push_back(std::move(r.stem));
    }
    if (rows.empty()) {
        // No readable battle to pick: START would refuse forever and the choice screen has no BACK.
        // The port ends the campaign instead (the shipped data never reaches this).
        ctx.campaign.reset();
        ctx.screens->showNotice(ctx, "No campaign battle could be read:\n" + problems);
        ctx.screens->requestPhase(GamePhase::MainMenu);
        return;
    }
    if (!problems.empty())
        ctx.screens->showNotice(ctx, "Some battles could not be read:\n" + problems);
}

void CampaignSelectScreen::showPainting(AppContext& ctx,
                                        const std::filesystem::path& mrtPath) {
    IndexedImage next;
    try {
        next = loadLbm(mrtPath);
    } catch (const std::exception& e) {
        // Keep the previous painting; the overview art is not load-bearing.
        ctx.screens->showNotice(ctx, e.what());
        return;
    }
    painting_ = std::move(next);
    if (!artLoaded_) return;
    // Rebase to the parchment palette, then overlay the painting's colour band:
    // every index the chrome/text/overlays don't own takes the .MRT's colour, so
    // the vivid painting shows true while the parchment, gold, text, and the
    // port's own fills (selection bar, status strip) keep BACKDRP5's colours. A
    // few painting pixels authored on the protected fill indices (96/128, <1% of
    // the art) take the parchment colour there — a documented Task 22 nit.
    std::array<Color, 256> pal = backdrop_.palette;
    for (int i = 0; i < 256; ++i)
        if (!chromeIndex_[i]) pal[i] = painting_.palette[i];
    ctx.palette.setMaster(pal);
    ctx.style.resolve(ctx.palette.master());
}

void CampaignSelectScreen::updateStatus() {
    if (list_.selected() < 0) {
        status_ = choice_ ? "Select a Battle" : "Select A Campaign";  // 705 / the port's own
    } else if (side_ == ArmySide::None) {
        status_ = "Choose Which Army You Will Command";
    } else {
        status_ = "Press Start To Begin";
    }
}

void CampaignSelectScreen::syncSelection(AppContext& ctx) {
    const int sel = list_.selected();
    // The choice screen keeps the run's own .MRT up whatever is highlighted.
    if (sel != lastSel_ && !choice_) {
        if (sel >= 0)
            showPainting(ctx, mrtPaths_[sel]);      // the selection's overview art
        else if (!defaultMrt_.empty())
            showPainting(ctx, defaultMrt_);         // back to the no-selection default
    }
    lastSel_ = sel;
    updateStatus();
}

void CampaignSelectScreen::start(AppContext& ctx) {
    const int sel = list_.selected();
    if (choice_) {
        // 0045a550: nothing highlighted raises 669; otherwise the pick's stem becomes
        // g_NextBattleName and the campaign goes on (PR 1: straight to its briefing).
        if (sel < 0) {
            ctx.screens->showNotice(ctx, kChoiceRefusal);
            return;
        }
        commitCampaignChoice(ctx, choiceStems_[static_cast<size_t>(sel)]);
        return;
    }
    if (sel < 0 || side_ == ArmySide::None) {
        ctx.screens->showNotice(ctx, kStartRefusal);
        return;
    }
    // scf.md "first_player side assignment": 0 = Confederate, 1 = Union.
    const int side = side_ == ArmySide::Confederate ? 0 : 1;
    std::string error;
    if (!beginCampaign(ctx, cmpPaths_[static_cast<size_t>(sel)], side, &error))
        ctx.screens->showNotice(ctx, error);
}

void CampaignSelectScreen::onClick(AppContext& ctx, int x, int y) {
    if (kBtnStartRect.contains(x, y)) {
        start(ctx);
        return;
    }
    // The choice screen has START only: no OPTIONS or BACK plate, and no command
    // behind the flags (pins-screens §2.4).
    if (choice_) {
        if (kWell.contains(x, y)) list_.handleEvent(UiEvent::mouseDown(x, y));
        return;
    }

    // Buttons first (they sit over the parchment, no overlap with the well).
    if (kBtnOptionsRect.contains(x, y)) {
        ctx.screens->requestPhase(GamePhase::Options);
        return;
    }
    if (kBtnBackRect.contains(x, y)) {
        ctx.screens->requestPhase(GamePhase::MainMenu);
        return;
    }
    // Army pickers.
    if (kFlagConf.contains(x, y)) {
        side_ = ArmySide::Confederate;
        updateStatus();
        return;
    }
    if (kFlagUnion.contains(x, y)) {
        side_ = ArmySide::Union;
        updateStatus();
        return;
    }

    // The list well: hand the click to the skinned ListBox. It rejects the gold
    // frame + the dead zone below the last row, selects the row (firing our
    // selection sync below), and does a proportional jump for a gutter click.
    if (kWell.contains(x, y)) list_.handleEvent(UiEvent::mouseDown(x, y));
}

void CampaignSelectScreen::handleEvent(AppContext& ctx, const UiEvent& e) {
    if (e.type == UiEvent::KeyDown) {
        if (e.keycode == UiKey::Escape) {
            // = BACK; the choice screen has none, so a battle must be chosen.
            if (!choice_) ctx.screens->requestPhase(GamePhase::MainMenu);
            return;
        }
        // The vertical/Home/End keys drive the list; the ListBox owns the
        // "from no selection the first move lands on row 0" and the both-ends
        // clamp semantics this screen used to hand-roll. Then sync the painting.
        list_.handleEvent(e);
        syncSelection(ctx);
        return;
    }
    if (e.type == UiEvent::MouseWheel) {
        if (kWell.contains(e.x, e.y)) list_.handleEvent(e);  // scroll only, no select
        return;
    }
    // Buttons/rows/flags act on press (MouseDown), not release — the same
    // deliberate divergence from the toolkit Button (which fires on MouseUp) and
    // from the original's depress-then-act plates as battle select. List-row
    // selection wants press semantics, and the screen draws no pressed-plate
    // state yet. TODO(fidelity, Task 22): pressed frame + fire on release.
    // 004d6cb0 (0x3e3) and the choice screen's ui_ChoiceWndProc 00459b30 act only through ui.c widgets
    // (00447d60), left button only: a right press does nothing (#290).
    if (e.type == UiEvent::MouseDown && !e.rightButton) {
        onClick(ctx, e.x, e.y);
        syncSelection(ctx);
    }
}

void CampaignSelectScreen::render(AppContext& ctx, IndexedFramebuffer& fb) {
    if (artLoaded_) {
        blitImage(fb, backdrop_, 0, 0);
        // Composite the STARTJ subset this phase shows (index 0 = transparent):
        // the one well, the instruction panel, the flags, the bottom plates.
        blitImageRect(fb, atlas_, kWell.x, kWell.y, kWell.w, kWell.h, kWell.x,
                      kWell.y, true);
        blitImageRect(fb, atlas_, kInstrPanel.x, kInstrPanel.y, kInstrPanel.w,
                      kInstrPanel.h, kInstrPanel.x, kInstrPanel.y, true);
        // Flags: the chosen side full, the other faded; nothing chosen shows both
        // faded (capture 05; the 0x4f3b98 sprite table, pins-screens §2.1). The
        // choice screen shows the running campaign's side.
        parchment::drawFlags(fb, atlas_, side_);
        blitImageRect(fb, atlas_, kBtnStartRect.x, kBtnStartRect.y, kBtnStartRect.w,
                      kBtnStartRect.h, kBtnStartRect.x, kBtnStartRect.y, true);
        if (!choice_)
            for (const Rect& b : {kBtnOptionsRect, kBtnBackRect})
                blitImageRect(fb, atlas_, b.x, b.y, b.w, b.h, b.x, b.y, true);
        // The campaign-overview painting: 004d7ba0's (0,0,388,155) cut of the .MRT,
        // index 0 the colour key, 1:1 at the fixed origin.
        if (painting_.width > 0)
            blitImageRect(fb, painting_, 0, 0, kPaintingCutW, kPaintingCutH,
                          kPaintingOriginX, kPaintingOriginY, true);
    } else {
        fb.clear(0);
    }

    // Status strip (also covers BACKDRP5's green key band at the bottom).
    fillRect(fb, kStatusBar.x, kStatusBar.y, kStatusBar.w, kStatusBar.h,
             kStatusFill);

    // Text is guarded on the fonts (present in the app, absent in some headless
    // tests). Headings, labels, status, and the instruction paragraph use the
    // menu/body font (the game's dominant UI font — cleaner than the list font
    // on these text panels, Task 22); only the list rows use the denser small
    // font.
    if (ctx.menuFont) {
        const FontAtlas& f = *ctx.menuFont;
        if (choice_) {
            // 702 in its (239,30)-(401,98) rect, wrapped and centred, the same
            // 16px pitch as the select heading's three lines.
            const std::vector<std::string> lines =
                wrapText(f, kChoiceHeading, kChoiceHeadingRect.w);
            int hy = kChoiceHeadingRect.y +
                     (kChoiceHeadingRect.h - static_cast<int>(lines.size()) * 16) / 2;
            for (const std::string& line : lines) {
                parchment::drawCentered(fb, f, kScreenW / 2, hy, line, kInkDark);
                hy += 16;
            }
        } else {
            parchment::drawCentered(fb, f, kScreenW / 2, 24, "WHICH ARMY", kInkDark);
            parchment::drawCentered(fb, f, kScreenW / 2, 40, "WILL YOU", kInkDark);
            parchment::drawCentered(fb, f, kScreenW / 2, 56, "COMMAND?", kInkDark);
            parchment::drawCentered(fb, f, kBtnOptionsRect.x + kBtnOptionsRect.w / 2,
                                    kBtnOptionsRect.y + 10, "OPTIONS", kInkDark);
            parchment::drawCentered(fb, f, kBtnBackRect.x + kBtnBackRect.w / 2,
                                    kBtnBackRect.y + 10, "BACK", kInkDark);
        }
        parchment::drawCentered(fb, f, kWell.x + kWell.w / 2, kWell.y - 14,
                                choice_ ? kChoiceListHeader : "CAMPAIGNS", kInkDark);
        parchment::drawCentered(fb, f, kBtnStartRect.x + kBtnStartRect.w / 2,
                                kBtnStartRect.y + 10, "START", kInkDark);
        parchment::drawCentered(fb, f, kScreenW / 2, kStatusBar.y + 6, status_,
                                kInkLight);
        // Gold panel: the selected campaign's description once one is chosen
        // (FIX: description-update — the original pairs an EdtDescription with the
        // campaign list; ui.md ui_ScenSelectDlg), else the static welcome text.
        const int sel = list_.selected();
        if (sel >= 0 && sel < static_cast<int>(descriptions_.size()) &&
            !descriptions_[sel].empty()) {
            parchment::drawParagraph(fb, f, kInstrPanel, descriptions_[sel], kInkDark);
        } else if (choice_) {
            drawInstructions(fb, f, kChoiceInstructions);
        } else {
            drawInstructions(fb, f, kInstructions);
        }
    }

    // The single list: the skinned ListBox draws its rows (menu font), the
    // black selection bar with cream ink, and the raised gold thumb over the
    // baked gutter. Guarded on the menu font (the skin's row font); the style
    // arg is unused in skinned mode.
    if (ctx.menuFont) list_.render(fb, ctx.style, *ctx.menuFont);
}

}  // namespace cwg2
