#include "shell/screens/hospital_report_screen.h"

#include <utility>

#include "shell/campaign_flow.h"

// Stage 40 seam placeholder; lane D replaces the bodies (pins-interlude §4).

namespace cwg2 {

HospitalReportScreen::HospitalReportScreen(std::string text) : text_(std::move(text)) {}

void HospitalReportScreen::handleEvent(AppContext& ctx, const UiEvent& e) {
    if (e.type != UiEvent::MouseUp || left_) return;
    left_ = true;
    continueAfterHospitalReport(ctx);
}

void HospitalReportScreen::render(AppContext&, IndexedFramebuffer& fb) { fb.clear(0); }

std::unique_ptr<Screen> makeHospitalReportScreen(const AppContext& ctx) {
    std::string text;
    if (ctx.campaign && (ctx.campaign->side == 0 || ctx.campaign->side == 1))
        text = ctx.campaign->report.text[static_cast<size_t>(ctx.campaign->side)];
    return std::make_unique<HospitalReportScreen>(std::move(text));
}

}  // namespace cwg2
