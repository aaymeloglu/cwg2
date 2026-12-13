#include "shell/notice.h"

#include <algorithm>
#include <memory>
#include <vector>

#include "ui/button.h"
#include "ui/font_atlas.h"

namespace cwg2 {

namespace {
constexpr int kPad = 16;  // panel interior margin, shared by layout() and render()
// Vertical advance between message lines — one definition for both passes.
int linePitch(const FontAtlas& font) { return font.height() + 2; }
}  // namespace

NoticeBox::NoticeBox(std::string message) : message_(std::move(message)) {}

void NoticeBox::handleEvent(AppContext& ctx, const UiEvent& e) {
    if (combatOk_) {
        combatOk_->handleEvent(e);
        return;
    }
    // Dismiss keys work with or without layout — event logic never touches the
    // font. Escape/Enter/Space close the box.
    if (e.type == UiEvent::KeyDown) {
        // Dismiss is a discrete action: a held Enter/Space/Escape must not
        // dismiss-then-reopen (the key that opened the box could otherwise
        // auto-repeat straight through it). Ignore the auto-repeat.
        if (!e.isRepeat && (e.keycode == UiKey::Escape ||
                            e.keycode == UiKey::Enter || e.keycode == UiKey::Space)) {
            dismissed_ = true;
        }
        return;  // swallow all keys
    }
    // Mouse events reach the OK button only after the first render built it.
    if (laidOut_) widgets_.handleEvent(e);
    (void)ctx;
}

void NoticeBox::layout(AppContext& ctx) {
    if (table_) {
        layoutTable(ctx);
        return;
    }
    laidOut_ = true;
    const FontAtlas& font = *ctx.menuFont;

    // Word-wrap the message into a fixed-width panel interior (the shared
    // wrapText helper, font_atlas.h).
    constexpr int kPanelW = 360;
    const int textW = kPanelW - 2 * kPad;
    lines_ = wrapText(font, message_, textW);

    // Size and center the panel: message lines + a gap + the OK button.
    const int lineH = linePitch(font);
    constexpr int kBtnW = 72, kBtnH = 22, kGap = 12;
    const int titleH = title_.empty() ? 0 : lineH;
    const int bodyH = titleH + static_cast<int>(lines_.size()) * lineH;
    const int panelH = kPad + bodyH + kGap + kBtnH + kPad;
    panel_ = {(IndexedFramebuffer::kWidth - kPanelW) / 2,
              (IndexedFramebuffer::kHeight - panelH) / 2, kPanelW, panelH};

    Rect ok{panel_.x + (kPanelW - kBtnW) / 2, panel_.y + panel_.h - kPad - kBtnH,
            kBtnW, kBtnH};
    auto* button = widgets_.add(std::make_unique<Button>(
        ok, "OK", [this]() { dismissed_ = true; }));
    widgets_.setFocus(button);
}

// Table mode (Pass-4 item 3): size the panel to the columns and compute each
// column's RIGHT edge, so render() can right-align every numeric cell (the
// report_screen drawRightAligned idiom) regardless of the proportional font.
void NoticeBox::layoutTable(AppContext& ctx) {
    laidOut_ = true;
    const FontAtlas& font = *ctx.menuFont;
    const ModalTable& t = *table_;

    // Label column width = widest row label (main rows AND footnote rows --
    // "Leaders Killed" is wider than every main-row label). Each numeric
    // column's width = the widest of its header and every row's cell,
    // footnote rows included since they share the same columns. One lambda
    // widens both, since footnote rows are sized identically to main rows.
    const size_t nCols = t.headers.size();
    int labelW = 0;
    std::vector<int> colW(nCols, 0);
    for (size_t c = 0; c < nCols; ++c) colW[c] = font.textWidth(t.headers[c]);
    auto widenFor = [&](const std::vector<ModalTable::Row>& rowsList) {
        for (const auto& r : rowsList) {
            labelW = std::max(labelW, font.textWidth(r.label));
            for (size_t c = 0; c < r.cells.size() && c < nCols; ++c)
                colW[c] = std::max(colW[c], font.textWidth(r.cells[c]));
        }
    };
    widenFor(t.rows);
    widenFor(t.footnotes);

    // Lay the columns left-to-right after the label column, each separated by a
    // fixed gap. colRight_[c] is the x every cell in column c is right-aligned to.
    constexpr int kColGap = 18;  // gap between the label/numeric columns
    labelX_ = kPad;              // relative to panel_.x; offset to absolute below
    colRight_.assign(nCols, 0);
    int x = labelX_ + labelW;
    for (size_t c = 0; c < nCols; ++c) {
        x += kColGap + colW[c];
        colRight_[c] = x;
    }

    // Interior content width = the table's right edge (footnote rows already
    // widened colW/x above, since they share the same columns); panel width
    // has a floor so the OK button fits.
    constexpr int kBtnW = 72, kBtnH = 22, kGap = 12;
    const int panelW = std::max(x + kPad, kBtnW + 4 * kPad);

    // Body height: header row + data rows + (a blank line + footnotes) when any.
    const int lineH = linePitch(font);
    int bodyLines = 1 + static_cast<int>(t.rows.size());
    if (!t.footnotes.empty()) bodyLines += 1 + static_cast<int>(t.footnotes.size());  // blank separator + lines
    const int bodyH = bodyLines * lineH;
    const int panelH = kPad + bodyH + kGap + kBtnH + kPad;
    panel_ = {(IndexedFramebuffer::kWidth - panelW) / 2,
              (IndexedFramebuffer::kHeight - panelH) / 2, panelW, panelH};

    // Shift the column x's (computed panel-relative) to absolute framebuffer x.
    labelX_ += panel_.x;
    for (int& cr : colRight_) cr += panel_.x;

    Rect ok{panel_.x + (panelW - kBtnW) / 2, panel_.y + panel_.h - kPad - kBtnH, kBtnW, kBtnH};
    if (combatOk_) {
        combatOk_->layout(ok);
        return;
    }
    auto* button = widgets_.add(std::make_unique<Button>(ok, "OK", [this]() { dismissed_ = true; }));
    widgets_.setFocus(button);
}

const WidgetStyle& NoticeBox::activeStyle(AppContext& ctx) const {
    return styleOverride_ ? *styleOverride_ : static_cast<const WidgetStyle&>(ctx.style);
}

void NoticeBox::render(AppContext& ctx, IndexedFramebuffer& fb) {
    if (!ctx.menuFont) return;  // cannot draw without a font (never true in-app)
    if (!laidOut_) layout(ctx);

    const WidgetStyle& style = activeStyle(ctx);
    style.drawPanel(fb, panel_);
    const FontAtlas& font = *ctx.menuFont;
    const int lineH = linePitch(font);
    // setStyle's own citation: the message body's ink is independent of
    // style.textColor() (that one belongs to the OK button's label).
    const uint8_t ink = styleOverride_ ? bodyInk_ : style.textColor(true);
    if (table_) {
        renderTable(fb, font, ink);
        if (combatOk_) combatOk_->render(fb, style, font);
        else widgets_.render(fb, style, font);
        return;
    }
    int ty = panel_.y + kPad;
    if (!title_.empty()) {
        font.drawText(fb, panel_.x + (panel_.w - font.textWidth(title_)) / 2, ty, title_, ink);
        ty += lineH;
    }
    for (const auto& l : lines_) {
        font.drawText(fb, panel_.x + kPad, ty, l, ink);
        ty += lineH;
    }
    widgets_.render(fb, style, font);
}

void NoticeBox::renderTable(IndexedFramebuffer& fb, const FontAtlas& font, uint8_t ink) {
    const ModalTable& t = *table_;
    const int lineH = linePitch(font);
    auto rightAt = [&](int right, int y, const std::string& s) {
        font.drawText(fb, right - font.textWidth(s), y, s, ink);  // report_screen drawRightAligned idiom
    };

    // Label at the left, each cell right-aligned under its header -- shared by
    // the main rows and the footnote rows below, which are laid out identically.
    auto renderRow = [&](const ModalTable::Row& r, int y) {
        font.drawText(fb, labelX_, y, r.label, ink);
        for (size_t c = 0; c < r.cells.size() && c < colRight_.size(); ++c)
            rightAt(colRight_[c], y, r.cells[c]);
    };

    int ty = panel_.y + kPad;
    // Header row: each header right-aligned over its column (no label cell).
    for (size_t c = 0; c < t.headers.size(); ++c) rightAt(colRight_[c], ty, t.headers[c]);
    ty += lineH;
    // Data rows.
    for (const auto& r : t.rows) {
        renderRow(r, ty);
        ty += lineH;
    }
    // Footnote rows (e.g. "Leaders Killed") below a blank separator line
    // (gameplay.md §2) -- the only thing that sets them apart from data rows.
    if (!t.footnotes.empty()) {
        ty += lineH;  // the blank separator
        for (const auto& r : t.footnotes) {
            renderRow(r, ty);
            ty += lineH;
        }
    }
}

}  // namespace cwg2
