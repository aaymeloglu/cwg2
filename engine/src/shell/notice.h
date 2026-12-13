#pragma once

#include "shell/battle_ok.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "shell/screen.h"
#include "ui/widget.h"

namespace cwg2 {

class FontAtlas;

// A right-aligned numeric table body for a modal (Pass-4 item 3 / oracle 33: the
// combat-result dialog is a real aligned TABLE -- row labels left, numeric
// columns right-aligned under their headers). Rendered by NoticeBox with per-cell
// computed-x right alignment (the report_screen drawRightAligned idiom), NOT via
// space padding: the shell font is PROPORTIONAL (FontAtlas advances by per-glyph
// width), so a padded monospace-style string cannot align columns. The old
// wrapText-space-collapse deferral (combat.md item 13) was only half the cause --
// even rendered verbatim, a proportional font misaligns space-padded cells, and
// the label column's own varying width shifts where each numeric column starts.
struct ModalTable {
    struct Row {
        std::string label;               // drawn left-aligned in the label column
        std::vector<std::string> cells;  // one per header, drawn right-aligned under it
    };
    std::vector<std::string> headers;    // column headers, right-aligned over the cells
    std::vector<Row> rows;
    // Extra numeric row(s) below a blank separator (the oracle's conditional
    // "Leaders Killed" row, gameplay.md §2: "carries an EXTRA ROW below a
    // blank line" -- absent when no leader event [oracle 33], a right-aligned
    // Attacker/Defender cell pair like the other four rows when one landed
    // [oracle 55, "(0/1)"]). Same Row shape and same right-aligned columns as
    // `rows`; the blank line above is the only thing that sets it apart.
    std::vector<Row> footnotes;
};

// The in-engine modal message box (the shell's error/boundary dialog — spec
// Error handling). A centered panel with a word-wrapped message and one OK
// button. While it lives it is modal: ScreenManager routes every event here and
// nothing reaches the screen beneath. OK (click), Enter, Space, and Escape all
// dismiss it.
//
// Layout is deferred to the FIRST render (it needs a FontAtlas to wrap text and
// place the button), so a NoticeBox can be constructed and driven through its
// dismiss keys with no fonts installed — which is exactly what the ScreenManager
// tests do. Event handling never depends on layout.
class NoticeBox {
public:
    explicit NoticeBox(std::string message);

    // Always "consumes": a notice swallows every event while open. Mouse events
    // reach the OK button only once laid out; Enter/Space/Escape dismiss even
    // before the first render.
    void handleEvent(AppContext&, const UiEvent&);
    void render(AppContext&, IndexedFramebuffer&);
    bool dismissed() const { return dismissed_; }

    // Opts THIS instance into a non-default look (Stage 5 Task 13 fidelity
    // fix: the battle turn-open modal is a wood-styled dialog in the
    // original, not Win95's plain gray -- see wood_style.h's own citation).
    // Per-instance, not global: every other NoticeBox call site (the shell's
    // generic error/boundary dialogs) leaves this unset and keeps drawing
    // through ctx.style as before. `bodyInk` is separate from `style`'s own
    // textColor() because the real dialog uses two DIFFERENT inks for its
    // two text roles (message body vs. button label) and WidgetStyle only
    // exposes one textColor(), which the button widget itself reads -- see
    // WoodStyle::bodyTextInk()'s own citation. `style` is borrowed, not
    // owned: the caller (BattleScreen) must keep it alive at least as long as
    // this NoticeBox, the same lifetime contract AppContext::style itself
    // already has with every other screen.
    void setStyle(const WidgetStyle* style, uint8_t bodyInk) {
        styleOverride_ = style;
        bodyInk_ = bodyInk;
    }

    // 0048fb20. Only the combat report opts into this timed OK button.
    void enableCombatOk(const IndexedImage* sheet, std::function<void()> sound) {
        combatOk_.emplace();
        combatOk_->setSheet(sheet);
        combatOk_->setSound(std::move(sound));
    }
    Rect combatOkRect() const { return combatOk_ ? combatOk_->rect() : Rect{}; }
    bool okPressActive() const { return combatOk_ && combatOk_->active(); }
    std::optional<std::vector<UiEvent>> advanceOkPress(double seconds) {
        if (!combatOk_) return std::nullopt;
        auto held = combatOk_->advance(seconds);
        if (held) dismissed_ = true;
        return held;
    }
    // Aligned columns take the place of the message. Set before layout.
    void setTable(ModalTable table) { table_ = std::move(table); }

    // An optional title line drawn centred above the message (the original's 00483e50 title
    // argument, e.g. 382 "NOTICE", 385 "SURPRISE ATTACK !!!"). Empty keeps the untitled layout
    // unchanged. Message mode only; set before the first render.
    void setTitle(std::string title) { title_ = std::move(title); }
    const std::string& title() const { return title_; }
    const std::string& message() const { return message_; }

private:
    void layout(AppContext&);  // lazy, on first render
    void layoutTable(AppContext&);
    void renderTable(IndexedFramebuffer&, const FontAtlas&, uint8_t ink);
    const WidgetStyle& activeStyle(AppContext& ctx) const;

    std::string message_;
    std::string title_;
    std::vector<std::string> lines_;
    std::optional<ModalTable> table_;
    // Per-column right edges (x), filled by layoutTable when table_ is set --
    // one entry per header, shared by layout (panel sizing) and render.
    std::vector<int> colRight_;
    int labelX_ = 0;  // left edge of the label column (table mode)
    std::optional<BattleOk> combatOk_;
    WidgetGroup widgets_;
    Rect panel_{};
    bool laidOut_ = false;
    bool dismissed_ = false;
    const WidgetStyle* styleOverride_ = nullptr;
    uint8_t bodyInk_ = 0;
};

}  // namespace cwg2
