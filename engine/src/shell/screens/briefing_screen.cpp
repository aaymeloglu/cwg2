#include "shell/screens/briefing_screen.h"

#include <algorithm>
#include <exception>
#include <filesystem>
#include <sstream>

#include "assets/lbm.h"
#include "assets/pcx.h"
#include "gamedata/ftd.h"
#include "gamedata/resolve_sibling.h"
#include "platform/framebuffer.h"
#include "render/blit.h"
#include "shell/screen_manager.h"
#include "shell/screens/select_common.h"
#include "ui/font_atlas.h"
#include "ui/leader_portrait.h"

namespace cwg2 {

namespace {

// --- Screen geometry, in 640x480 content pixels ---------------------------
// FULL_A.LBM is the briefing backdrop (game_phase.h's Briefing comment has
// the RE trail for how it was found: FUN_004493b0 loads
// s_full_a_lbm_004f2738 "full_a.lbm" whenever ScenarioSelect's overlay
// window is created). Panel/nameplate-outline/portrait-slot rects below are
// measured directly off the decoded asset (connected-component scan by hand,
// the same method scenario_select_screen.cpp used for STARTJ.LBM); the two
// portrait draw ORIGINS, both leader-name rects, AND the nameplate TEXT-
// centering box (kNameplateTextRect, Wave 4 fix, its own citation below) are
// copied/derived from the original's own literal constants (code-exact, not
// measured) -- the asset scan gives the plaque's painted outline, not the
// RECT the original actually centers the title inside. The scroll and start
// button rects are measured off re/oracle/11-briefing-screen.png (FULL_A.LBM
// itself has no arrow/button art baked in -- those sprites come from an
// unpinned atlas, Task 13 flag).

// Left wood panel: the scrollable .FTD text. Outer frame measured off
// FULL_A.LBM {19,11,388,414}; the painted near-black inner border rule sits at
// left x=61/63, right x=402/406 in the natively-rendered 640x480 frame
// (column-luminance minima, re-measured this pass off the port's OWN briefing
// render, not just the raw .LBM -- the earlier "right x=404" was ~2px off).
//
// kTextRect is now CODE-EXACT, not eyeballed: the original's briefing text
// rectangle is the static RECT at DAT_004f2708 (read straight from Cwg2.exe's
// .data): {left=67, top=35, right=383, bottom=400}. FUN_00449550 passes
// &DAT_004f2708 to the word-wrap FUN_004d63b0, and FUN_00449340 derives the
// visible-line count from its height ((bottom-top)/lineHeight) -- so right=383
// is the literal wrap boundary and bottom-top=365 the visible field height.
//
// Width (w = 383-67 = 316): the KEY fix. The original text is LEFT-ALIGNED
// inside this rect with a DELIBERATE wide right margin -- its wrap boundary
// (x=383) stops ~19px short of the inner rule (402), NOT mirrored to the ~4px
// left pad. The old w=332 wrapped to x=399 (hard against the rule), which read
// as "text runs too close to / past the right rule" (owner playtest, 3x). The
// margins are intentionally UNbalanced; matching the code rect reproduces it.
//
// Top (y=37, not the rect's 35): the rect top is the layout origin, but the
// original's blitter adds ~2px glyph top-bearing, so the first line renders at
// screen y=37 in the oracle (title-top 74/2) -- the port's drawText has no
// such bearing, so y=37 is what matches the rendered oracle (owner: top is
// good, keep it). h=365 is the code-exact field height (visibleLineCount is
// h-relative), putting the visible bottom at 402 -- inside the y=418 interior.
constexpr Rect kTextRect{67, 37, 316, 365};

// Right wood panel: gold nameplate, two commander portraits + names, the
// .OVW thumbnail, start button. Panel outer frame {429,11,192,414}; the
// plaque's own painted outline (asset scan) is {442,27,155,20} -- kept here
// only as panel-geometry context, not used to draw (the title centers
// inside its own smaller code-exact box, below).
//
// kNameplateTextRect is CODE-EXACT (Wave 4 fix, owner bug: title rendered
// ~6px too far left). FUN_00449750 (nameplate draw, prints
// ScenarioInfo::fullName -- battlefield.md's own citation) calls
// FUN_004d5c80(...,&DAT_004f2718,1); FUN_004d5c80 is a thin wrapper forcing
// FUN_004d5cb0's own trailing mode param to 0, so the literal `1` here is
// FUN_004d5cb0's SIXTH arg (param_6), its center-align mode. DAT_004f2718 is
// the RECT centered into -- read straight from the raw PE bytes
// (WIN95/Cwg2.exe, file offset 0xf0b18): `c5 01 00 00 21 00 00 00 55 02 00
// 00 2d 00 00 00` = {left=453, top=33, right=597, bottom=45}. Cross-checked
// against the already-trusted kOvwRect pin (below): DAT_004f2728/2c sit
// +0x10 later in the same struct/offset scheme, and file offset 0xf0b28
// reads `c2 01 00 00 e3 00 00 00 ...` = 450/227, reproducing that pin
// byte-for-byte -- same read method, independently corroborated. The rect
// deliberately excludes the plaque art's left bezel: its right edge (597)
// coincides with the asset outline's right edge (442+155=597), its left
// edge sits 11px inside the outline (453 vs 442).
constexpr Rect kNameplateTextRect{453, 33, 144, 12};

// Portrait draw origins -- CODE-EXACT, FUN_004498b0's own literal args to
// render_DrawTileCell: (0x1f7,0x3f)=(503,63) for the struct's +0x8e4 slot
// (rebLeaderGfxId, drawn from CLEADER.LBM) and (0x1f7,0x90)=(503,144) for
// +0x8e8 (unionLeaderGfxId, ULEADER.LBM) -- Confederate on top, Union on the
// bottom, matching 11-briefing-screen.png (Beauregard over McDowell).
constexpr int kPortraitX = 503;
constexpr int kConfedPortraitY = 63;
constexpr int kUnionPortraitY = 144;

// Portrait-sheet grid geometry (kLeaderPortraitCellW/H/Cols) now lives in
// ui/leader_portrait.h, shared with battle_hud.cpp's Round-3 per-unit
// portrait -- verified visually against BULL2H.SCF's r_leader_gfx_id=21
// (Beauregard) / u_leader_gfx_id=39 (McDowell).

// Leader-name rects -- CODE-EXACT, FUN_00449950's own literal local_20/
// local_10 groups: {0x1c2,0x7e,600,0x8c} = (450,126)-(600,140) for the top
// (Confederate) name, {0x1c2,0xce,600,0xdc} = (450,206)-(600,220) for the
// bottom (Union) name.
constexpr Rect kNameTopRect{450, 126, 150, 14};
constexpr Rect kNameBottomRect{450, 206, 150, 14};

// .OVW map thumbnail. CODE-EXACT (Stage 7 Wave 3 fix, owner bug #1: the
// preview overflowed the wood panel on big maps, e.g. Atlanta "Hardee's
// Attack") -- resolves battlefield.md's own "position visually estimated,
// not code-pinned" residual (Stage 5 Task 10.5) and the Task 13 "two position
// globals weren't resolved from the decompile" flag. Read directly off
// FUN_004497e0's own call `FUN_004329c0(ovwHandle, DAT_004f2728, DAT_004f272c,
// &DAT_005024e0, 0)`: DAT_004f2728/DAT_004f272c are plain data globals, read
// straight from the PE file (re/export/decomp/004329c0_FUN_004329c0.c's own
// param_2/param_3) = 450/227 (raw PE bytes, `.data` RVA 0x4f728/0x4f72c,
// image base 0x400000) -- no raw disasm needed, unlike the FORMULA.C float
// constants, since these are plain ints the decompiler already renders
// correctly.
//
// FUN_004329c0's OWN body (read in full this pass) reveals the real
// algorithm, and it is NOT a scale: it centers the source image within a
// FIXED 150x150 (0x96) box anchored at (param_2,param_3) -- `local_18 = 0x4b
// - width/2` (0x4b=75, half of 150) with a symmetric height term -- and when
// the source exceeds 150 in either axis, it CENTER-CROPS (clips the source
// offset by the overflow, clamps the copied span to 150) rather than scaling
// it down. There is no scaling instruction anywhere in the function -- a
// straight per-row pixel copy loop, `g_OverviewImageBuf` -> `g_FrameBuffer`.
// This CONTRADICTS the earlier "the original likely scales the thumbnail
// down" guess (battlefield.md, Stage 5) -- corrected here. The resulting box
// {450,227,150,150} lands almost exactly where the old oracle-measured rect
// guessed ({452,244,148,160} -- within a few px on x, size within 2px),
// corroborating this read independently.
//
// The PORT deliberately does NOT replicate center-crop: per the identical
// fix already landed for ScenarioSelectScreen's own .OVW preview (S2 comment
// there, playtest bug 4 -- the ORIGINAL stretch-fills that box, distorting
// aspect, and the port deviates to aspect-preserving downscale, no upscale,
// centered, as the owner's stated aesthetic preference: "small maps stay
// small, no distortion" / never let the preview overflow its frame). A
// center-crop would satisfy "never overflow" too, but throws away the edges
// of the map instead of shrinking the whole picture -- the SAME owner-
// approved policy (fitRectDownscale + blitImageScaled, not a re-derived
// scaling scheme) is reused here for visual consistency between the two
// screens and because it keeps the whole overview visible, matching the
// select screen's own resolved fidelity/aesthetic tradeoff rather than
// re-opening it. Documented deviation, not a fidelity claim.
constexpr Rect kOvwRect{450, 227, 150, 150};

// Scroll (down-arrow) and start buttons. FULL_A.LBM has no button/arrow art
// of its own (Task 13 flag -- the port draws a plain procedural triangle for
// the arrow rather than an unpinned sprite, and synthesizes the start plate).
// kStartRect re-measured on re/oracle/11-briefing-screen.png (exact 2x of the
// frame: screen_x=(oracle_x+2)/2, screen_y=oracle_y/2 -- verified against both
// panel widths and the top rule): the gold "start" plate spans screen
// x=560..599, y=392..408. The old {561,420,46,18} put it 28px too low (on the
// bottom rule) and 6px too wide (owner playtest, bug 3).
constexpr Rect kScrollRect{35, 402, 28, 29};
constexpr Rect kStartRect{560, 392, 40, 17};

constexpr uint8_t kInkGold = 224;   // cream/gold body text (parchment::kInkLight kin)
constexpr uint8_t kArrowInk = 200;  // procedural scroll-arrow fill

// Word-wraps the raw .FTD blob (ftd.md) into display lines. The engine's own
// multi-'\r'-then-'\r\n' runs carry no layout meaning (ftd.md "Engine
// consumption") -- verified directly against BULL2H.FTD vs.
// 11-briefing-screen.png: stripping every '\r' and treating only '\n' as a
// hard break reproduces the oracle exactly (title -\n\n- body = one blank
// line; a same-paragraph wrap point has a single '\n' = no blank line).
// Each '\n'-delimited segment is then greedily word-wrapped to `maxW`
// (greedy word wrapping, emitting every line
// rather than truncating); an empty segment (back-to-back '\n's) emits one
// blank output line, and leading paragraph-indent spaces are dropped by the
// same whitespace-collapsing tokenizer that reproduces the oracle's flush-
// left paragraphs.
std::vector<std::string> wrapFtd(const FontAtlas& font, const std::string& raw, int maxW) {
    std::string text;
    text.reserve(raw.size());
    for (char c : raw)
        if (c != '\r') text.push_back(c);

    std::vector<std::string> out;
    size_t pos = 0;
    while (pos <= text.size()) {
        const size_t nl = text.find('\n', pos);
        const std::string segment =
            text.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);

        std::istringstream iss(segment);
        std::string word, cur;
        bool any = false;
        while (iss >> word) {
            any = true;
            std::string cand = cur.empty() ? word : cur + " " + word;
            if (cur.empty() || font.textWidth(cand) <= maxW) {
                cur = std::move(cand);
            } else {
                out.push_back(cur);
                cur = word;
            }
        }
        if (!cur.empty()) out.push_back(cur);
        if (!any) out.push_back("");  // paragraph break -> one blank line

        if (nl == std::string::npos) break;
        pos = nl + 1;
    }
    return out;
}

// The briefing's names and text. A campaign's first battle shows the .CMP's, not the scenario's:
// 004493b0 (4493cc..4493f3) re-reads the campaign's .CMP (campaign=, CInfo+0x9c) over the
// scenario info through the .SCF reader 00471c30 when the campaign flag [0x5811ac] is set,
// g_CampaignBattleNum [0x5811b4] is 0, and neither the tent replay [0x4fe46c] nor the battle-menu
// Objectives reuse [0x4fec98] is up. 00471c30 clears (471c7e..471cb0) and rewrites description=
// +0x46, text= +0x816, r_/u_leader_name +0x894/+0x8bc and r_/u_leader_gfx_id +0x8e4/+0x8e8; the
// .CMP has no filename=/full_filename=, so those keep the scenario's. Under the same gate 00449550
// (4495a4..4495b4) reads the .CMP's text= (CInfo+0xb0) through 00471a30, which opens it in the
// campaign directory (dir id 3), and 00449750 (449759..449797) draws the title from the campaign
// fullname (CInfo+0xc4) instead of full_filename (info+0x14). The description= (+0x46) is drawn
// only when no .FTD text loaded (004496e0; enter() has the gate), so it is the .CMP's on the first
// battle and the .SCF's otherwise.
// Display only: the model's ScenarioInfo is untouched.
BriefingScreen::Shown briefingShown(const AppContext& ctx, const ScenarioInfo& info,
                                    bool objectivesReuse) {
    if (ctx.campaign && ctx.campaign->battleNum == 0 && !objectivesReuse) {
        const CampaignInfo& c = ctx.campaign->info;
        return {c.fullName,        c.rebLeaderName,    c.rebLeaderGfxId,
                c.unionLeaderName, c.unionLeaderGfxId, ctx.paths.campaignDir(),
                c.text,            /*campaignText=*/true, c.description};
    }
    return {info.fullName,        info.rebLeaderName,    info.rebLeaderGfxId,
            info.unionLeaderName, info.unionLeaderGfxId, ctx.paths.scenarioDir(),
            info.fullDescription, /*campaignText=*/false, info.shortDescription};
}

}  // namespace

Rect BriefingScreen::scrollButtonRect() { return kScrollRect; }
Rect BriefingScreen::startButtonRect() { return kStartRect; }
Rect BriefingScreen::ovwRect() { return kOvwRect; }
Rect BriefingScreen::nameplateTextRect() { return kNameplateTextRect; }
Rect BriefingScreen::textRect() { return kTextRect; }

BriefingScreen::BriefingScreen(BattleModel model) : model_(std::move(model)) {}

void BriefingScreen::enter(AppContext& ctx) {
    started_ = false;
    shown_ = briefingShown(ctx, model_.set.info, static_cast<bool>(objectivesOnClose_));
    artLoaded_ = false;
    confedPortraitLoaded_ = false;
    unionPortraitLoaded_ = false;
    ovwLoaded_ = false;
    ftdLoaded_ = false;
    lines_.clear();
    scrollLine_ = 0;

    // Screens invariant: resolve against whatever palette the caller left
    // installed BEFORE the risky loads below (ScenarioSelectScreen precedent).
    ctx.style.resolve(ctx.palette.master());

    try {
        backdrop_ = loadLbm(ctx.paths.picsDir() / "FULL_A.LBM");
        artLoaded_ = true;
        ctx.palette.setMaster(backdrop_.palette);
        ctx.style.resolve(ctx.palette.master());
    } catch (const std::exception& e) {
        if (ctx.screens) ctx.screens->showNotice(ctx, e.what());
    }

    // Resolve the start-button wood skin against whatever palette ended up
    // installed (backdrop's on success, the caller's on the art-failure path).
    startStyle_.resolve(ctx.palette.master());

    // Portraits and the .OVW are best-effort: a missing one just means that
    // element is skipped at render time, never a blocked screen
    // (BattleScreen::hudBackground_ precedent). A missing .FTD has the
    // original's notice and description fallback (below).
    try {
        confedPortraits_ = loadLbm(ctx.paths.picsDir() / "CLEADER.LBM");
        confedPortraitLoaded_ = true;
    } catch (const std::exception&) {
        confedPortraitLoaded_ = false;
    }
    try {
        unionPortraits_ = loadLbm(ctx.paths.picsDir() / "ULEADER.LBM");
        unionPortraitLoaded_ = true;
    } catch (const std::exception&) {
        unionPortraitLoaded_ = false;
    }
    // The .OVW shares the scenario's stem (BULL2H.SCF <-> BULL2H.OVW,
    // ovw.md), unlike the .FTD (named explicitly by the .SCF's own `text=`
    // key) -- resolve it case-insensitively off the manifest's own .scf stem
    // (resolveSiblingCaseInsensitive, the same helper loadFtd uses).
    try {
        std::filesystem::path ovwName = std::filesystem::path(model_.set.manifest.scenario).stem();
        ovwName += ".OVW";
        ovw_ = loadPcx(resolveSiblingCaseInsensitive(ctx.paths.scenarioDir(), ovwName.string()));
        ovwLoaded_ = true;
    } catch (const std::exception&) {
        ovwLoaded_ = false;
    }

    // The .FTD (00449550). The scenario path reads it only when text= is non-empty (4495dd..4495e9); a
    // campaign's first battle always reads the .CMP's (4495a4..4495af, 00471a30), so an empty .CMP
    // text= fails the open. A failed read shows 00483a60's "File not found" box with the name
    // (0x4eb8fc); the port shows it as a notice, as campaign_flow does for 00483a60's "Next Battle not
    // found", in place of the original's Abort/Retry/Ignore. The text panel then draws the description=
    // instead (004496e0: +0x82c == 0 -> +0x46), and does not scroll (maxScrollLine). A present but empty
    // .FTD loads: a blank panel, no fallback.
    std::string text;
    ftdLoaded_ = false;
    bool notFound = shown_.campaignText && shown_.ftdName.empty();
    if (!shown_.ftdName.empty()) {
        try {
            text = loadFtd(shown_.ftdDir, shown_.ftdName);
            ftdLoaded_ = true;
        } catch (const std::exception&) {
            notFound = true;
        }
    }
    if (notFound && ctx.screens) ctx.screens->showNotice(ctx, "File not found: " + shown_.ftdName);
    if (!ftdLoaded_) text = shown_.description;
    if (ctx.menuFont) lines_ = wrapFtd(*ctx.menuFont, text, kTextRect.w);

    if (ctx.cursor) ctx.cursor->setShape(0);  // hand cursor, select-screen convention
}

int BriefingScreen::visibleLineCount(const AppContext& ctx) const {
    if (!ctx.menuFont) return 0;
    const int pitch = ctx.menuFont->height() + 2;
    return std::max(1, kTextRect.h / pitch);
}

int BriefingScreen::maxScrollLine(const AppContext& ctx) const {
    // The description fallback does not scroll: with no .FTD blob 00449550 leaves the line count
    // [0x5026f8] at 0, so 00449340 disables both arrows.
    if (!ftdLoaded_) return 0;
    return std::max(0, static_cast<int>(lines_.size()) - visibleLineCount(ctx));
}

void BriefingScreen::clampScroll(const AppContext& ctx) {
    scrollLine_ = std::clamp(scrollLine_, 0, maxScrollLine(ctx));
}

void BriefingScreen::start(AppContext& ctx) {
    // Command Tent objectives-report reuse (Task 13): mid-battle this is a
    // read-only view -- no pendingBattle handoff (that would rebuild the
    // battle from this screen's model COPY), just return to the tent.
    if (objectivesOnClose_) {
        objectivesOnClose_(ctx);
        return;
    }
    if (started_) return;
    started_ = true;
    model_.intelligenceNoticePending = true;  // 004493b0, normal briefing
    ctx.pendingBattle = std::make_unique<BattleModel>(std::move(model_));
    if (ctx.screens) ctx.screens->requestPhase(GamePhase::Battle);
}

void BriefingScreen::handleEvent(AppContext& ctx, const UiEvent& e) {
    if (e.type == UiEvent::KeyDown) {
        if (e.keycode == UiKey::Escape) {
            // Objectives-report reuse (Task 13): Escape returns to the tent.
            if (objectivesOnClose_) {
                objectivesOnClose_(ctx);
                return;
            }
            // In a campaign Escape does nothing. Port-designed: the original's Escape/BACK on a campaign
            // 0x3e2 is not pinned (pins-screens.md §2.7 covers START only), and from battle 2 on the
            // briefing is reached from the Battle phase (result screen -> continueCampaign), so going
            // back would rebuild a Battle with no pendingBattle and soft-lock the player.
            if (ctx.campaign) return;
            if (ctx.screens) ctx.screens->requestPhase(ctx.screens->previousPhase());  // = BACK
            return;
        }
        if (e.keycode == UiKey::Enter) {
            start(ctx);
            return;
        }
        if (e.keycode == UiKey::PageUp) {
            scrollLine_ -= visibleLineCount(ctx);
            clampScroll(ctx);
            return;
        }
        if (e.keycode == UiKey::PageDown) {
            scrollLine_ += visibleLineCount(ctx);
            clampScroll(ctx);
            return;
        }
        return;
    }

    if (e.type == UiEvent::MouseWheel) {
        // listbox.h's kWheelRows convention: positive wheel (up/away) moves
        // toward the top of the text.
        constexpr int kWheelLines = 3;
        scrollLine_ -= e.wheel * kWheelLines;
        clampScroll(ctx);
        return;
    }

    // 00449030's scroll arrow and START are ui.c widgets (00447d60, then 0x508 commands 2 and 3), which
    // take the left button only: a right press does nothing (#290).
    if (e.type != UiEvent::MouseDown || e.rightButton) return;

    if (kScrollRect.contains(e.x, e.y)) {
        // One line per click -- FUN_00449030's own WM_COMMAND wParam==2
        // handler increments DAT_00502600 by exactly 1 (code-exact).
        ++scrollLine_;
        clampScroll(ctx);
        return;
    }
    if (kStartRect.contains(e.x, e.y)) {
        start(ctx);
        return;
    }
}

void BriefingScreen::render(AppContext& ctx, IndexedFramebuffer& fb) {
    if (artLoaded_) {
        blitImage(fb, backdrop_, 0, 0);
    } else {
        fb.clear(0);
    }

    if (confedPortraitLoaded_)
        blitLeaderPortrait(fb, confedPortraits_, shown_.rebLeaderGfxId, kPortraitX,
                          kConfedPortraitY);
    if (unionPortraitLoaded_)
        blitLeaderPortrait(fb, unionPortraits_, shown_.unionLeaderGfxId, kPortraitX,
                          kUnionPortraitY);

    if (ovwLoaded_) {
        // Scale-to-fit, aspect-preserving, no upscale, centered -- the SAME
        // helper pair and owner-approved policy scenario_select_screen.cpp
        // already uses for its own .OVW preview (kOvwRect's own citation
        // above explains why this is a deliberate deviation from the
        // original's real center-crop algorithm, not a fidelity claim).
        const Rect dst = fitRectDownscale(ovw_.width, ovw_.height, kOvwRect);
        blitImageScaled(fb, ovw_, dst.x, dst.y, dst.w, dst.h);
    }

    // Procedural down-arrow (Task 13 flag: the original's own sprite is
    // unpinned -- see kScrollRect's citation above): a shaft, then a
    // narrowing triangle for the arrowhead.
    {
        const int cx = kScrollRect.x + kScrollRect.w / 2;
        const int shaftTop = kScrollRect.y + 4;
        const int shaftBottom = kScrollRect.y + kScrollRect.h - 6;
        vLine(fb, cx - 1, shaftTop, shaftBottom - shaftTop, kArrowInk);
        hLine(fb, cx, shaftTop, 1, kArrowInk);
        hLine(fb, cx - 5, shaftBottom, 11, kArrowInk);
        hLine(fb, cx - 3, shaftBottom + 1, 7, kArrowInk);
        hLine(fb, cx - 1, shaftBottom + 2, 3, kArrowInk);
    }

    if (!ctx.menuFont) return;
    const FontAtlas& f = *ctx.menuFont;

    // .FTD text, scrolled.
    const int pitch = f.height() + 2;
    int ty = kTextRect.y;
    const int visible = visibleLineCount(ctx);
    for (int i = 0; i < visible && scrollLine_ + i < static_cast<int>(lines_.size()); ++i) {
        f.drawText(fb, kTextRect.x, ty, lines_[static_cast<size_t>(scrollLine_ + i)], kInkGold);
        ty += pitch;
    }

    // Nameplate (right panel): wrapped and centered exactly per
    // FUN_004d5cb0's scan loop (wrapCentered's own citation, font_atlas.h),
    // drawn with the nameplate's OWN font (kNameplateFontSpec, DAT_005e0618)
    // rather than the shell's menu font -- Wave 5 fix, owner bug: the
    // nameplate previously drew unwrapped in the wrong font, silently
    // losing every line past the first ("Atlanta, Hardee's Attack" rendered
    // as just "Atlanta, Hardee's", oracle-confirmed). kNameplateTextRect
    // (its own Wave 4 citation above) stays the wrap-width/centering box.
    //
    // OWNER RULING (binding, documented deviation): the original bails and
    // drops every line past the first (its own text rect is only 12px tall,
    // room for one 9px line -- FUN_004d5cb0's `param_5[3] < ... + local_8`
    // bail, param_7==0 mode). The port instead DRAWS a second line -- the
    // plaque ART is 20px tall, room for two 9px lines -- and, matching the
    // spirit of that same bail, never draws a 3rd+ line for a pathological
    // title.
    //
    // GH #7 fix: draw PRESERVE-INK, not color-override. FUN_00449750's own
    // call is `FUN_004d5c80(0xffffffff, ..., DAT_005e0618, g_FrameBuffer,
    // &DAT_004f2718, 1)` -- FUN_004d5c80 is a 3-line wrapper straight into
    // FUN_004d5cb0, whose OWN line 96 (`if (param_1 == -1)`) is the color
    // dispatch param_1 hits (NOT FUN_00484e80 -- an unrelated GetWindowRect/
    // MapWindowPoints routine never in this call chain; a prior draft of
    // this comment mis-cited it). param_1 is the literal 0xffffffff
    // sentinel, i.e. the ORIGINAL draws this title preserve-ink (fonts.md's
    // FUN_004d5760 path), keeping row 0xac's
    // own BAKED color, not an override. The port used to force a hardcoded
    // override ink (kInkDark=34) here -- readable on nothing else, and the
    // reported "dark/heavy, hard to read on the gold plaque" bug, since it
    // discarded the whole point of row 0xac being its own recolor twin of
    // row 0x7d (fonts.md's recolor-twin note) instead of reusing kSmallFontSpec's
    // color. drawTextPreserve reproduces the original's own call exactly.
    if (ctx.nameplateFont) {
        const FontAtlas& nf = *ctx.nameplateFont;
        const std::vector<CenteredLine> npLines =
            wrapCentered(nf, shown_.title, kNameplateTextRect.w);
        constexpr int kMaxNameplateLines = 2;  // owner deviation, see above
        const int shown = std::min<int>(kMaxNameplateLines, static_cast<int>(npLines.size()));
        int ny = kNameplateTextRect.y;
        for (int i = 0; i < shown; ++i) {
            const CenteredLine& ln = npLines[static_cast<size_t>(i)];
            const int nx = (kNameplateTextRect.w - ln.width) / 2 + kNameplateTextRect.x;
            nf.drawTextPreserve(fb, nx, ny, ln.text);
            ny += nf.height();  // cellHeight == lineAdvance == 9 for this spec
        }
    }

    // Leader names, below their portrait slots.
    parchment::drawCentered(fb, f, kNameTopRect.x + kNameTopRect.w / 2, kNameTopRect.y,
                            shown_.rebLeaderName, kInkGold);
    parchment::drawCentered(fb, f, kNameBottomRect.x + kNameBottomRect.w / 2, kNameBottomRect.y,
                            shown_.unionLeaderName, kInkGold);

    // Start button: a gold-embossed plate (FULL_A.LBM bakes none -- Task 13
    // flag; the original's is an unpinned UI sprite). The oracle
    // (re/oracle/11-briefing-screen.png) shows a raised bevel wrapped in a
    // bright-gold frame around a darker recessed interior -- unlike a plain
    // wood button. We reuse WoodStyle's raised bevel for the body, then wrap it
    // in WoodStyle's own bright warm-gold (its highlight_, exposed as
    // selectedTextColor() -- no new palette literal), which is the salient
    // feature that reads as "gold plate" vs the old bare bevel.
    startStyle_.drawButtonFace(fb, kStartRect, /*pressed=*/false, /*focused=*/false,
                               /*enabled=*/true);
    const uint8_t goldTrim = startStyle_.selectedTextColor();
    const Rect& b = kStartRect;
    hLine(fb, b.x, b.y, b.w, goldTrim);
    hLine(fb, b.x, b.y + b.h - 1, b.w, goldTrim);
    vLine(fb, b.x, b.y, b.h, goldTrim);
    vLine(fb, b.x + b.w - 1, b.y, b.h, goldTrim);
    parchment::drawCentered(fb, f, kStartRect.x + kStartRect.w / 2,
                            kStartRect.y + (kStartRect.h - f.height()) / 2, "start",
                            startStyle_.textColor(true));
}

}  // namespace cwg2
