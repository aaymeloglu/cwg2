#pragma once

// Stage 40 (campaign PR 2) lane D: the Field Hospital Recovery Report, 0x3d8 (re/export/stage40-evidence/
// pins-interlude.md §4; re/export/stage39-evidence/pins-screens.md §2.5).

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "assets/indexed_image.h"
#include "gamedata/soundfx.h"
#include "shell/screen.h"
#include "shell/ui_widget_list.h"
#include "ui/font_atlas.h"
#include "ui/widget.h"

namespace cwg2 {

// GamePhase::HospitalReport (g_CurrentPhase 0x3d8, WndProc 00401000). WM_CREATE (00401300) loads
// hospital.lbm, cuts the six MOUSE01 widget sprites (0x4eb0b8) and builds the two arrows and done.
// WM_PAINT draws the art, the enabled widgets (004480f0) and the human side's report text (00401560 →
// 004d5ee0) from the scroll line down. The arrows (kind 5) step the text one line (cmds 1/2) on the
// press and repeat while held; done (kind 0, cmd 3) acts on the button-up inside it, playing sample 3
// and calling continueAfterHospitalReport (UiWidgetList), or the in-battle open's callback (setOnDone).
// The window has no click handler of its own: a click off the widgets does nothing.
class HospitalReportScreen : public Screen {
public:
    explicit HospitalReportScreen(std::string text);

    GamePhase phase() const override { return GamePhase::HospitalReport; }
    void enter(AppContext&) override;
    void handleEvent(AppContext&, const UiEvent&) override;
    void update(AppContext&, double dtSeconds) override;
    void render(AppContext&, IndexedFramebuffer&) override;

    const std::string& text() const { return text_; }
    // The battle menu's open (0x9cd9, [0x4fe538] = 1): done (00401000 cmd 3) clears the flag and leaves
    // through 004ddd40 back to the battle, with no growth and no Armory. The callback replaces
    // continueAfterHospitalReport.
    void setOnDone(std::function<void(AppContext&)> cb) { onDone_ = std::move(cb); }

    // The widgets (0x4eb1f8 arrows, 0x4eb1d0 done) and the text's paint rect 0x4eb248, (71,45)-(622,429).
    static Rect upArrowRect();
    static Rect downArrowRect();
    static Rect doneButtonRect();
    static Rect textRect();
    // 00401260's page: (429 − 45) / 14 = 27 lines.
    static int visibleLines();
    // 004d5ee0's tab rule: each tab moves the line's anchor 180 px right of the previous anchor.
    static constexpr int kTabStep = 180;

    // --- Test seams ---
    int scrollLine() const { return scroll_; }
    int lineCount() const { return scrollLineCount_; }
    const std::vector<std::string>& lines() const { return lines_; }
    bool canScrollUp() const { return scroll_ != 0; }                              // 004012d0
    bool canScrollDown() const { return scroll_ + visibleLines() < lineCount(); }  // 004012e0
    int doneCount() const { return doneCount_; }
    // The wavs done resolved for sample 3, in order (resolved whether or not ctx.sfx is attached).
    const std::vector<std::string>& samples() const { return samples_; }

private:
    void command(AppContext&, int id);  // the WndProc's 0x508
    void done(AppContext&);

    std::string text_;
    int scrollLineCount_ = 0;  // 004d63b0
    std::vector<std::string> lines_;  // painted lines may break earlier (#200)
    int scroll_ = 0;                  // [0x5014f0], lines skipped from the top
    int doneCount_ = 0;
    std::vector<std::string> samples_;
    UiWidgetList widgets_;

    bool artLoaded_ = false;
    IndexedImage art_;
    std::optional<IndexedImage> sprites_;  // MOUSE01.LBM (the 0x5f3dc4 sheet)
    std::optional<FontAtlas> font_;        // [0x5f4128]
    SoundFxTable soundFx_;                 // SOUNDFX.TXT, for sample 3 (Butpress)
    std::function<void(AppContext&)> onDone_;
};

// The GamePhase::HospitalReport factory case (main.cpp and the menu-flow e2e share it): the human
// side's text from ctx.campaign->report, or empty without a campaign.
std::unique_ptr<Screen> makeHospitalReportScreen(const AppContext& ctx);

}  // namespace cwg2
