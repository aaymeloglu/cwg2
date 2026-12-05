#pragma once

// Stage 42 lane D: the Armory's painting, 004cc100 and its painters (re/export/stage42-evidence/
// pins-armory-paint.md, "AP").

#include <array>
#include <optional>

#include "assets/indexed_image.h"
#include "shell/screens/armory_view.h"
#include "ui/font_atlas.h"

namespace cwg2 {

struct AppContext;
class IndexedFramebuffer;
struct LeaderState;

// What 004cc100's painters read through the org and weapon tables, by way of rules/armory.h: paint(view)
// derives it, and paint(view, derived) takes it as given, so a test can supply it by hand.
struct ArmoryDerived {
    int currentWeapon = -1;  // the brigade's +0x60 (armoryCurrentWeapon), -1 none
    // The selected card's 004ae690 trade-in and 004ae650 full-supply cost; set only while a brigade and a
    // card are selected (004cc300's gate).
    std::optional<int> tradeIn, fullSupply;
};
ArmoryDerived armoryDerive(const ArmoryView& view);

// 004ccf30's two lines (AP §3.2), for the cards and the current gun's box: Range <= 1 "WP" Power / "HH"
// HandtoHand; Range > 1 "R" Range / "AP" Power, deviation 23 (#216; the original reads HandtoHand there).
struct ArmoryStatLine {
    const char* label;
    int value;
};
std::array<ArmoryStatLine, 2> armoryStatBoxLines(int range, int power, int handToHand);

// The org fire power 004ae940 (bytes 4ae940..4ae9ef; 004ae9f0 and 004aeb70 inlined): a =
// (commander u6 + f8 + f9 + f10) * 0.01; s = organizationStrength(f6, f7, men) (004aeb70 on +0x88, the
// original men); p = the weapon's Power; Range < 2 gives p * 0.01, else s = round(s * (1/9)); then
// round(s * p * a * 0.01). `commanderU6` is 0 for a vacant command (the original reads leader row 99999).
int armoryOrgFirePower(const OrgRecord& org, int commanderU6, int power, int range);
// combat_DrlRecomputeOrgMorale 004aea40 (decomp; re/annotations combat.tsv): round((f10*2.0 + f9*1.5 +
// commander u6*1.5 + f7*2.5 + f6*2.5) * 0.1) + the weapon's Morale effect, clamped 1..99.
int armoryOrgMorale(const OrgRecord& org, int commanderU6, int moraleEffect);
// 004cd2b0's rating (bytes 4ce370..4ce3d2): clamp(trunc((4*u6 + 3*(u7+u8)) * 0.1 * (health * k)) * 10,
// 0, 1000) over the raw record, k = 1/99 (0.010101010101010102 at 4ea7b8). The health factor is the
// Armory's; the battle box's leaderRatingMarks has none. ratingMarksOf turns it into sabres.
int armorySabreValue(const LeaderState& leader);

class ArmoryPainter {
public:
    // The art (AP §1) and the fonts. False when an asset fails to load; paint() then draws nothing.
    // Installs WEAP_BIG's palette for 10..245, with 0 black (AP §1.1), as the original's WM_CREATE does.
    bool load(AppContext& ctx);
    // 004cc100, in its order (AP §2), over the WEAPPURC backdrop.
    void paint(const ArmoryView& view, IndexedFramebuffer& fb) const { paint(view, armoryDerive(view), fb); }
    void paint(const ArmoryView& view, const ArmoryDerived& derived, IndexedFramebuffer& fb) const;

private:
    void drawCard(IndexedFramebuffer& fb, const ArmoryView& v, const ArmoryDerived& d, int pos) const;
    void drawStatBox(IndexedFramebuffer& fb, const ArmoryView& v, int weapon, int x, int y, bool raise) const;
    void drawPips(IndexedFramebuffer& fb, int side, int x, int y, int n) const;
    void drawPrices(IndexedFramebuffer& fb, const ArmoryView& v, const ArmoryDerived& d) const;
    void drawLeaderSlots(IndexedFramebuffer& fb, const ArmoryView& v) const;
    void drawRatingsBox(IndexedFramebuffer& fb, const ArmoryView& v, int org, int x, int y) const;
    void drawCompactStrip(IndexedFramebuffer& fb, const ArmoryView& v, const ArmoryDerived& d) const;
    void drawExpandedBlock(IndexedFramebuffer& fb, const ArmoryView& v, const ArmoryDerived& d) const;
    void drawListThumbs(IndexedFramebuffer& fb, const ArmoryView& v) const;
    void sprite(IndexedFramebuffer& fb, int id, int x, int y) const;  // a WEAPPART sheet cut (AP §1.2)

    bool loaded_ = false;
    IndexedImage backdrop_;   // WEAPPURC.LBM
    IndexedImage weapPart_;   // WEAPPART.LBM: the sheet cuts, the figurines and type cards
    IndexedImage weapBig_;    // WEAP_BIG.LBM
    IndexedImage weapSml_;    // WEAP_SML.LBM
    IndexedImage scrnPart_;   // SCRNPART.LBM
    IndexedImage mouse01_;    // MOUSE01.LBM (done)
    std::array<IndexedImage, 2> portraits_;  // CLEADER.LBM / ULEADER.LBM
    std::optional<FontAtlas> menuFont_;      // 5f28d4, kMenuFontSpec
    std::optional<FontAtlas> smallFont_;     // 5e0660, kSmallFontSpec; also the digit strips
};

}  // namespace cwg2
