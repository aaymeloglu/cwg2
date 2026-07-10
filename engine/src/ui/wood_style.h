#pragma once

#include <array>
#include <cstdint>

#include "platform/framebuffer.h"
#include "ui/style.h"

namespace cwg2 {

// The battle turn-open modal's real look (Stage 5 Task 13 fidelity fix,
// live-session finding #3: "Turn modal renders as plain gray instead of the
// original's styled dialog"). style.h's own comment flagged this extension
// point in Stage 4 ("a themed skin can swap in later without touching
// widgets") -- this is that later moment, for exactly one caller so far
// (NoticeBox::setStyle, wired by BattleScreen for the turn modal only; every
// other NoticeBox call site keeps Win95Style's plain gray).
//
// Every color below is a real master-palette index, resolved the same way
// Win95Style::resolve does (nearestIndex against the live palette, not a
// hardcoded literal) -- but the RGB TARGETS are oracle-sampled, not assumed:
// a scratch pixel-forensics pass (this task) cropped and sampled
// re/oracle/12-battle-open-turn-modal.png directly, then matched each
// sampled color against the master palette (MAINSCRN.LBM's CMAP -- confirmed
// byte-identical to every other game LBM's own copy, so one palette serves
// both the oracle-derived targets and the resolve() call here). The oracle
// shows a dark-wood interior framed by a lighter wood-trim border (NOT
// PANEL.LBM's parchment-document look, and not Win95's silver bevel) and a
// raised gold-bevel OK button with dark-brown ink -- structurally close
// enough to Win95Style's own raised/sunken bevel geometry to reuse it
// wholesale, just recolored.
//
// drawRadio/drawCheckbox/drawScrollTrack/drawScrollThumb/drawSelectionBar
// are implemented for interface completeness (WidgetStyle is pure virtual)
// but have NO oracle evidence behind their color choices -- the turn modal
// never exercises them (its only widget is the OK button). They reuse this
// same resolved palette for visual consistency rather than inventing new
// literals; flag for a dedicated oracle pass if a future wood-styled screen
// actually draws one of these.
class WoodStyle : public WidgetStyle {
public:
    void resolve(const std::array<Color, 256>& palette);

    void drawPanel(IndexedFramebuffer&, Rect) const override;
    void drawButtonFace(IndexedFramebuffer&, Rect, bool pressed, bool focused,
                        bool enabled) const override;
    void drawSunkenField(IndexedFramebuffer&, Rect) const override;
    void drawRadio(IndexedFramebuffer&, Rect, bool selected) const override;
    void drawCheckbox(IndexedFramebuffer&, Rect, bool checked) const override;
    void drawScrollTrack(IndexedFramebuffer&, Rect) const override;
    void drawScrollThumb(IndexedFramebuffer&, Rect) const override;
    void drawSelectionBar(IndexedFramebuffer&, Rect) const override;
    uint8_t textColor(bool enabled) const override;
    uint8_t selectedTextColor() const override;

    // The modal's MESSAGE BODY ink -- oracle-sampled solid gold, distinct
    // from textColor()'s dark-brown BUTTON-label ink (the real dialog uses
    // two different inks for its two text roles; WidgetStyle only exposes
    // one textColor(), which every widget's label reads -- see
    // NoticeBox::setStyle's own citation for why this needs a second,
    // non-virtual accessor instead of overloading textColor() itself).
    uint8_t bodyTextInk() const { return bodyText_; }

private:
    void drawRaised(IndexedFramebuffer&, Rect, bool inset) const;
    void drawSunken(IndexedFramebuffer&, Rect) const;
    void pset(IndexedFramebuffer&, int x, int y, uint8_t color) const;

    // Oracle RGB targets (12-battle-open-turn-modal.png, scratch pixel
    // sampling this task) -> resolved master-palette indices, per member:
    //   frame_     (123, 51, 15)  outer wood-trim border, drawPanel
    //   fill_       (87, 15, 0)   dark-wood interior, drawPanel -- deliberately
    //                             the SAME target battle_hud.cpp's kWoodFillIndex
    //                             resolves to (both are "the game's one wood
    //                             tone"), so this and the HUD bar land on the
    //                             identical index by construction, not by luck.
    //   highlight_ (255, 231,103) OK button top-left bevel highlight
    //   face_      (187, 143, 79) OK button gold-tan fill
    //   shadow_     (95, 43,  7)  OK button inset keyline / shadow bevel
    //   dark_       (11,  7,  0)  OK button outer dark bevel edge
    //   text_       (39, 23,  0)  OK button label ink (dark brown)
    //   bodyText_  (239,207, 87)  modal message-body ink (solid gold) --
    //                             matches battle_hud.cpp's own re-pinned
    //                             kInkGold target exactly (same font-body
    //                             gold convention, independently confirmed).
    uint8_t frame_ = 0, fill_ = 0, highlight_ = 0, face_ = 0, shadow_ = 0,
            dark_ = 0, text_ = 0, bodyText_ = 0;
};

}  // namespace cwg2
