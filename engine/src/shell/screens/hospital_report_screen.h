#pragma once

// Stage 40 (campaign PR 2): the hospital report screen 0x3d8 (re/export/stage40-evidence/
// pins-interlude.md §4, pins-screens §2.5). Seam placeholder; lane D builds the screen.

#include <memory>
#include <string>

#include "shell/screen.h"

namespace cwg2 {

// GamePhase::HospitalReport (g_CurrentPhase 0x3d8, 00401000 / 004013b0). Shows the human side's
// report text (InterludeReport::text[side]); done (cmd 3) calls continueAfterHospitalReport.
// Placeholder: a blank frame, and any click is done.
class HospitalReportScreen : public Screen {
public:
    explicit HospitalReportScreen(std::string text);

    GamePhase phase() const override { return GamePhase::HospitalReport; }
    void enter(AppContext&) override {}
    void handleEvent(AppContext&, const UiEvent&) override;
    void render(AppContext&, IndexedFramebuffer&) override;

    const std::string& text() const { return text_; }

private:
    std::string text_;
    bool left_ = false;
};

// The GamePhase::HospitalReport factory case (main.cpp and the menu-flow e2e share it): the human
// side's text from ctx.campaign->report, or empty without a campaign.
std::unique_ptr<Screen> makeHospitalReportScreen(const AppContext& ctx);

}  // namespace cwg2
