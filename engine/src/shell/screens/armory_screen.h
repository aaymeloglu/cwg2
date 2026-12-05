#pragma once

// Stage 42 lane C: the Armory window, ui_WeaponsWndProc 004cb650 (re/export/stage42-evidence/
// pins-armory-screen.md, "AS"; the logic it calls is rules/armory.h, the painting ArmoryPainter).

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "gamedata/roster.h"
#include "gamedata/soundfx.h"
#include "gamedata/spread.h"
#include "rules/armory.h"
#include "rules/campaign_army.h"
#include "shell/confirm_modal.h"
#include "shell/screen.h"
#include "shell/screens/armory_paint.h"
#include "shell/screens/armory_view.h"
#include "ui/wood_style.h"

namespace cwg2 {

struct BattleState;
struct CampaignRun;
struct InterludeReport;

// One of the three chain-of-command pickers: the original's kind-3 ui.c widget in its compact mode
// (+0x44 = 1), a 9x52 strip whose arrows are in the backdrop art (AS §2.1-2.2). Min is always 0
// (the Armory never writes +0x1c) and the page is 0, so the trough does nothing. Time is the
// caller's clock in ms.
class ArmoryStepper {
public:
    static constexpr int kW = 9, kH = 52;
    static constexpr double kRepeatMs = 200;  // 004485b0(w, 200): compact widgets; others use 31
    // 00448c80's parts.
    enum Part { kNone = 0, kUp = 1, kDown = 2, kPageUp = 3, kPageDown = 4, kThumb = 5 };

    ArmoryStepper() = default;
    ArmoryStepper(int x, int y) : x_(x), y_(y) {}

    // 00447d00: the inclusive rect x..x+9, y..y+52.
    bool contains(int px, int py) const;
    // 00448c80 (compact): the part under (px,py), 0 outside the rect.
    int partAt(int px, int py) const;
    // 00448dc0: the dragged thumb's value (the non-compact geometry, ported as is: AS §2.2).
    int dragPos(int py) const;

    void press(int px, int py);              // 0x201 (448c19): no value change
    void step(int px, int py, double nowMs);  // 0x200 / 0x505 to the captured widget (448b4b)
    // 0x202 (448c46). A release before any step since the press takes that first step here, at the
    // release point: the original's message pump ran its idle tick (0x505) between a real button-down
    // and button-up, so a tap always stepped once. A press and release batched into one port frame (a
    // trackpad tap) would otherwise step nothing; that is a port artifact, not a quirk.
    void release(int px, int py, double nowMs);
    bool captured() const { return captured_; }

    int pos() const { return pos_; }
    int max() const { return max_; }
    void setPos(int p) { pos_ = p; }  // +0x24, written by the cascade with no clamp
    void setMax(int m) { max_ = m; }  // +0x20
    int part() const { return part_; }

private:
    int x_ = 0, y_ = 0;
    int pos_ = 0, max_ = 0;
    int part_ = kNone;         // +0x3c
    int pressedPart_ = kNone;  // [0x5024d0]
    // +0x2c, zeroed at creation. timeGetTime() is far past it, so the first step after a press
    // passes the gate at once.
    double lastStepMs_ = -1e9;
    bool captured_ = false;  // SetCapture (00447d60 on 0x201, released on 0x202)
    bool steppedSincePress_ = false;
};

// The calls the screen makes into rules/armory.h. Production binds the real functions; tests swap
// them for fakes, as BattleScreen::CampaignCalls does.
struct ArmoryCalls {
    std::function<std::vector<int>(const std::vector<OrgRecord>&, int side)> corps;
    std::function<std::vector<int>(const std::vector<OrgRecord>&, int corpsIdx)> divisions;
    std::function<std::vector<int>(const std::vector<OrgRecord>&, const SpreadTable& unitTypes, int side,
                                   int divisionIdx, ArmoryFilter)>
        brigades;
    std::function<int(const OrgRecord&, const std::vector<CompactWeapon>&)> currentWeapon;
    std::function<std::vector<int>(const OrgRecord&, const std::vector<int>& stock,
                                   const std::vector<CompactWeapon>&)>
        cards;
    std::function<std::vector<int>(const std::vector<OrgRecord>&, const std::vector<CompactWeapon>&,
                                   const SpreadTable& unitTypes, int side, int yearIndex)>
        stock;
    std::function<int(const OrgRecord&, int newWeapon, const std::vector<CompactWeapon>&)> tradeIn;
    std::function<ArmoryPurchase(OrgRecord&, int newWeapon, std::vector<int>& stock, int& money,
                                 const std::vector<CompactWeapon>&, bool midBattle)>
        purchase;
    std::function<bool(const CampaignRun&, int orgIdx, bool midBattle)> canDismiss;
    std::function<bool(CampaignRun&, int orgIdx)> dismiss;

    static ArmoryCalls defaults();
};

// The mid-battle Armory's inputs (plan ruling 7; AS §6.3): a copy of the battle's org table whose
// f24 the opener rebuilt (rebuildFightFlags), the live battle for the leader rows, this battle's
// captured weapon cost so far, the current turn's year, and the human side.
struct ArmoryMidBattle {
    std::vector<OrgRecord> orgs;
    const BattleState* state = nullptr;
    int money = 0;
    int yearIndex = 0;
    int side = 0;
    const std::vector<LeaderRecord>* leaderRecords = nullptr;  // the battle's roster.leaders
    const RankTable* ranks = nullptr;                          // the battle's set.ranks
};

// The Armory (phase 0x3da). Between battles it is GamePhase::Armory over ctx.campaign: the carried
// army, the parked battle's leaders and money, and its year (AL §1.4, plan rulings 3-5). Mid-battle
// it is a view-only BattleScreen overlay (phase() == Battle): purchases give 681, the Dismiss gates
// are false, and there is no prompt 399 (AS §6.3).
class ArmoryScreen : public Screen {
public:
    ArmoryScreen();                                 // between battles
    explicit ArmoryScreen(ArmoryMidBattle inputs);  // mid-battle

    // Mid-battle only: the done route (the tent, or back to the battle; AS §6.1).
    void setOnDone(std::function<void(AppContext&)> cb) { onDone_ = std::move(cb); }
    void setCalls(ArmoryCalls calls) { calls_ = std::move(calls); }

    GamePhase phase() const override { return midBattle_ ? GamePhase::Battle : GamePhase::Armory; }
    void enter(AppContext&) override;
    void exit(AppContext&) override;
    void handleEvent(AppContext&, const UiEvent&) override;
    void update(AppContext&, double dtSeconds) override;
    void render(AppContext&, IndexedFramebuffer&) override;

    // The 27 live rows of the click table 0x4fe788 (AS §3.1), half-open, in row order.
    struct ClickRow {
        int id;
        Rect rect;
    };
    static const std::vector<ClickRow>& clickRows();
    static std::array<ArmoryStepper, 3> makeSteppers();

    // --- Test seams ---
    const ArmoryView& view() const { return view_; }
    const ArmoryStepper& stepper(int i) const { return steppers_[size_t(i)]; }
    bool tipsOpen() const { return tips_ != nullptr; }
    bool confirmOpen() const { return confirm399_ != nullptr; }
    const ConfirmModal* tips() const { return tips_.get(); }
    bool flashing() const { return flash_.has_value(); }
    bool done() const { return done_; }
    // The SOUNDFX rows played, in order (recorded whether or not ctx.sfx is attached).
    const std::vector<size_t>& sfxRows() const { return sfxRows_; }
    // The message bar's latched text (AS §4.1), "" when blank.
    const std::string& helpText() const { return helpText_; }
    // The message-bar area id under (x,y) after 004cf890's swaps (-1 blank), as the bar would show it.
    int helpIdAt(int x, int y) const;
    // 004cb520 plus the cursor areas: true where the sabre (MOUSE02 frame 5) shows.
    bool sabreAt(int x, int y) const;
    // The tips modal shows once per process (AS §5.1: [0x4fe53c]); tests reset it.
    static void resetTipsShownForTest();
    static constexpr const char* kTipsText =
        "Welcome to the Armory, General.\n\nThe lower left 3 portraits show the army's structure.\nReview your "
        "units in the brigade window (under the weapon),\neither by following the chain of command shown in the "
        "first two windows,\nor by using the buttons above the portraits to see all units of a particular "
        "type.\n\nTo re-equip your brigade unit, click on a weapon.\nThe guns your men already have are outlined "
        "in red;\nthe guns you have chosen, in white.\n\nThe lower right three pictures show pricing.\nThe left "
        "one displays your total supply points;\nthe middle one is the cost of your selection;\nthe right one is "
        "the cost to fully supply the unit in battle.\n(New weapons come fully supplied).\nPurchase cost "
        "includes the trade-in value of your current guns.\nA green number means you get a refund.\n\nTo fire a "
        "subordinate, click on a leader's portrait to see his ratings;\nclick Dismiss to replace him.\n\nWatch "
        "the text window for help;\nsee the manual for more details.\n\n(Show these tips again next time?)";
    static constexpr const char* kPurchaseCompleteText = "Is your weapon purchase complete?";  // 399
    static constexpr const char* kMidBattleRefusalText =                                       // 681
        "General, you can't give the boys new guns\nwhilst they are still shootin' the old ones !\nWait til the "
        "dust settles\nbefore you upgrade the army's weapons.";
    static constexpr const char* kFundsRefusalText =  // 220
        "Purchase it with what? You have squandered your money!";

private:
    // What one event or frame reads: between battles ctx.campaign's army and parked battle, mid-battle
    // the inputs. Re-resolved each time, because a dismissal can grow the leader table.
    struct Sources {
        std::vector<OrgRecord>* orgs = nullptr;
        const BattleState* state = nullptr;
        int* money = nullptr;
        const InterludeReport* deltas = nullptr;
        CampaignRun* run = nullptr;
        int side = 0;
        int yearIndex = 0;
        const std::vector<LeaderRecord>* leaderRecords = nullptr;
        const RankTable* ranks = nullptr;
    };
    Sources sources(AppContext& ctx);

    // The cascade (AS §2.3).
    void selectCorps(const Sources&, int i);     // 004ce590
    void selectDivision(const Sources&, int i);  // 004ce610
    void selectBrigade(const Sources&, int i);   // 004ce6a0
    void rebuildCards(const Sources&);           // 004cde90
    void cascadeCheck(const Sources&);           // the wndproc prologue, 004cf6d0/700/730

    void command(AppContext& ctx, int id);  // 0x508
    void toggleFilter(AppContext& ctx, ArmoryFilter f);
    void purchase(AppContext& ctx);  // 004cf560
    void dismiss(AppContext& ctx, int control);
    void finishDone(AppContext& ctx);

    // 004cb4c0 / 004cb4e0 / 004cb500 and the Dismiss gates 004ce9d0/a30/a90.
    bool cardExists(int idx) const { return view_.page + idx < int(view_.cards.size()); }
    bool canPagePrev() const { return view_.page != 0; }
    bool canPageNext() const { return view_.page + 12 < int(view_.cards.size()); }
    bool canDismissSlot(int slot) const;
    int slotOrg(int slot) const;

    // 004cf760: SFX 3, the pressed frame for 60 ms, the normal frame for 60 ms, then `effect`.
    void startFlash(AppContext& ctx, int control, std::function<void(AppContext&)> effect);
    void playSfx(AppContext& ctx, size_t row);
    void updateHover(int x, int y);

    bool midBattle_ = false;
    ArmoryMidBattle mid_;
    std::function<void(AppContext&)> onDone_;
    ArmoryCalls calls_ = ArmoryCalls::defaults();

    // The game tables, loaded at enter().
    SpreadTable unitTypes_;
    SpreadTable weaponTable_;
    RankTable ranks_;  // the army tables' ranks, between battles
    std::vector<CompactWeapon> weapons_;
    SoundFxTable soundFx_;
    std::vector<OrgRecord> noOrgs_;  // the lists' input when there is nothing to show
    // The campaign run of the event or frame in progress (Sources::run), for the const gates.
    CampaignRun* viewRun_ = nullptr;

    ArmoryView view_;
    std::array<ArmoryStepper, 3> steppers_ = makeSteppers();
    std::array<int, 3> lastSeen_{};  // [0x515460/64/68]
    double clockMs_ = 0;
    int mouseX_ = 0, mouseY_ = 0;

    struct Flash {
        int control = -1;
        double startMs = 0;
        std::function<void(AppContext&)> effect;
    };
    std::optional<Flash> flash_;
    std::vector<UiEvent> deferred_;  // input that arrived during the flash (the original blocks)

    std::unique_ptr<ConfirmModal> tips_;
    std::unique_ptr<ConfirmModal> confirm399_;
    WoodStyle modalStyle_;

    int helpArea_ = -1;  // the area index the bar last dispatched (0044fa80 latches on a change)
    std::string helpText_;
    bool done_ = false;  // [0x5054f0]: paint and input off once done fires
    std::vector<size_t> sfxRows_;

    ArmoryPainter painter_;
    bool painterLoaded_ = false;
};

// The GamePhase::Armory factory case (main.cpp and the menu-flow e2e share it).
std::unique_ptr<Screen> makeArmoryScreen(const AppContext& ctx);

}  // namespace cwg2
