#include "ui/menu_bar.h"
#include "ui/map_reports.h"

#include <algorithm>

#include "render/palette.h"  // nearestIndex
#include "ui/font_atlas.h"
#include "ui/style.h"

namespace cwg2 {

namespace {

// Strip/dropdown layout. Header titles sit in a `kHeight`-tall bar; each
// dropdown row is kItemH tall (kSepH for a separator), with a left gutter for
// the check tick and a right gutter after the accelerator.
constexpr int kHeaderPadX = 8;   // padding each side of a top-level title
constexpr int kItemH = 15;
constexpr int kSepH = 6;
constexpr int kItemGutterL = 22;  // check-tick + label indent
constexpr int kItemPadR = 10;
constexpr int kAccelGap = 24;     // min space between label and accelerator

int entryHeight(const MenuEntry& e) { return e.kind == MenuEntry::kSeparator ? kSepH : kItemH; }

}  // namespace

std::vector<MenuColumn> buildBattleMenu102() {
    // VERBATIM from re/notes/menu.md "Menu 102 (0x66) -- normal play". Labels,
    // accelerators, separators and command ids are code-exact; [CHECKED]-marked
    // items plus all reports (00456500 updates their ticks) pass checkable=true.
    using E = MenuEntry;
    std::vector<MenuColumn> m;

    m.push_back({"File",
                 {E::item("New", "Ctrl-N", 0x9c47), E::sep(),
                  E::item("Save Game", "Ctrl-S", 0x9c45), E::item("Save As", "Ctrl-A", 0x9ccf),
                  E::item("Load Saved Game", "Ctrl-L", 0x9c46), E::sep(),
                  E::item("Options", "Ctrl-O", menu_cmd::kOptions), E::sep(),
                  E::item("Exit", "Ctrl-X", 0x9c41)}});

    m.push_back({"Game Controls",
                 {E::item("End Turn", "Ctrl-T", 0x9c96), E::sep(),
                  E::item("Undo Move or Formation Change", "U", 0x9cc3),
                  E::item("Dig In", "D", menu_cmd::kDigIn),
                  E::item("Rest and Resupply Current Unit", "R", menu_cmd::kRestAndResupply),
                  E::item("Change Formation", "F", menu_cmd::kChangeFormation), E::sep(),
                  E::item("Select Next Unit", "+", 0x9c77),
                  E::item("Select Previous Unit", "-", 0x9c78),
                  E::item("Center on Current Unit", "C", 0x9c8c),
                  E::item("Skip Unit", "S", 0x9c9e), E::sep(),
                  E::item("Re-Assign Division Commanders", "A", menu_cmd::kReassignCommander), E::sep(),
                  E::item("Talk (Multiplayer Chat Mode)", "T", 0x9ca3)}});

    m.push_back({"Display",
                 {E::item("Grid", "G", menu_cmd::kGrid, true),
                  E::item("Overview Map", "O", menu_cmd::kOverview, /*checkable=*/true),
                  E::item("Zoom In/Out", "Z", menu_cmd::kZoom, true),
                  E::item("Times Defended Markers", "I", menu_cmd::kTimesDefended, /*checkable=*/true),
                  E::item("Movement/LOF Range Grayout", "Ctrl-M", menu_cmd::kRangeGrayout, /*checkable=*/true), E::sep(),
                  E::item("Show Victory Point Locations", "Ctrl-F2", menu_cmd::kHighlights[0], /*checkable=*/true),
                  E::item("Show Ready Units", "Ctrl-F3", menu_cmd::kHighlights[1], /*checkable=*/true),
                  E::item("Show Fleeing Units", "Ctrl-F4", menu_cmd::kHighlights[2], /*checkable=*/true),
                  E::item("Show Low Supplied Units", "Ctrl-F5", menu_cmd::kHighlights[3], /*checkable=*/true),
                  E::item("Show Corps/Division Commanders", "Ctrl-F6", menu_cmd::kHighlights[4], /*checkable=*/true),
                  E::item("Show Reinforcement Areas", "Ctrl-F7", menu_cmd::kHighlights[5], /*checkable=*/true)}});

    m.push_back({"Officer's Reports",
                 {E::item("Command Tent", "Ctrl-C", 0x9c74),
                  E::item("Casualty Report", "Ctrl-P", 0x9c95),
                  E::item("Reinforcements Report", "Ctrl-R", 0x9ca0),
                  E::item("Objectives Report", "Ctrl-B", 0x9ca1),
                  E::item("Weapon Purchase Screen", "Ctrl-W", 0x9cd8),
                  E::item("Hospital Report", "Ctrl-H", 0x9cd9)}});

    m.push_back({"Reports",
                 {E::item("Unit Firepower", "F2", reportCommand(MapReport::Firepower), true),
                  E::item("Natural Cover", "F3", reportCommand(MapReport::Natural), true),
                  E::item("Movement Max", "F4", reportCommand(MapReport::MaxMp), true), E::sep(),
                  E::item("Unit Morale Level", "F5", reportCommand(MapReport::Morale), true),
                  E::item("Prepared Cover", "F6", reportCommand(MapReport::Prepared), true),
                  E::item("Movement Remaining", "F7", reportCommand(MapReport::RemainingMp), true), E::sep(),
                  E::item("Terrain Morale Boost", "F8", reportCommand(MapReport::TerrainMorale), true),
                  E::item("Terrain Height", "F9", reportCommand(MapReport::Height), true),
                  E::item("Toggle Hexnumbers", "F10", reportCommand(MapReport::HexNumber), true), E::sep(),
                  E::item("Victory Points", "F11", reportCommand(MapReport::VictoryPoints), true), E::sep(),
                  E::item("Labels", "F12", reportCommand(MapReport::Labels), true)}});

    m.push_back({"Help",
                 {E::item("Contents", "F1", 0x9c8d),
                  E::item("Search...", "Shift-F1", 0x9c94), E::sep(),
                  E::item("About", "", 0x9c75)}});

    return m;
}

MenuBar::MenuBar() : columns_(buildBattleMenu102()) {}

void MenuBar::layout(const FontAtlas& font) {
    laidOut_ = true;
    height_ = kHeight;
    const int n = static_cast<int>(columns_.size());
    headerRects_.assign(size_t(n), Rect{});
    dropdownRects_.assign(size_t(n), Rect{});
    entryRects_.assign(size_t(n), {});

    int x = 0;
    for (int c = 0; c < n; ++c) {
        const MenuColumn& col = columns_[size_t(c)];
        const int w = font.textWidth(col.title) + 2 * kHeaderPadX;
        headerRects_[size_t(c)] = {x, 0, w, kHeight};

        // Dropdown width: widest "gutter + label + gap + accel + padR" row.
        int dropW = 0;
        for (const MenuEntry& e : col.entries) {
            if (e.kind == MenuEntry::kSeparator) continue;
            int row = kItemGutterL + font.textWidth(e.label) + kItemPadR;
            if (!e.accel.empty()) row += kAccelGap + font.textWidth(e.accel);
            dropW = std::max(dropW, row);
        }
        dropW = std::max(dropW, w);  // never narrower than its own header

        std::vector<Rect> rects;
        rects.reserve(col.entries.size());
        int y = kHeight;
        for (const MenuEntry& e : col.entries) {
            const int h = entryHeight(e);
            rects.push_back({x, y, dropW, h});
            y += h;
        }
        entryRects_[size_t(c)] = std::move(rects);
        dropdownRects_[size_t(c)] = {x, kHeight, dropW, y - kHeight};
        x += w;
    }
}

void MenuBar::resolve(const std::array<Color, 256>& pal) {
    face_ = nearestIndex(pal, {255, 255, 255});   // flat white strip/popup face
    ink_ = nearestIndex(pal, {0, 0, 0});          // black label ink + underline
    line_ = nearestIndex(pal, {128, 128, 128});   // border / separator / greyed ink
    hiBar_ = nearestIndex(pal, {0, 0, 128});      // navy hover selection bar
    hiInk_ = nearestIndex(pal, {255, 255, 255});  // white text over the hover bar
}

void MenuBar::setVisible(bool v) {
    barVisible_ = v;
    if (!v) closeMenu();
}

void MenuBar::closeMenu() {
    openColumn_ = -1;
    hoveredEntry_ = -1;
}

void MenuBar::setEnabled(int command, bool en) {
    auto it = std::find(enabled_.begin(), enabled_.end(), command);
    if (en && it == enabled_.end())
        enabled_.push_back(command);
    else if (!en && it != enabled_.end())
        enabled_.erase(it);
}

bool MenuBar::enabled(int command) const {
    return std::find(enabled_.begin(), enabled_.end(), command) != enabled_.end();
}

void MenuBar::setChecked(int command, bool ck) {
    auto it = std::find(checked_.begin(), checked_.end(), command);
    if (ck && it == checked_.end())
        checked_.push_back(command);
    else if (!ck && it != checked_.end())
        checked_.erase(it);
}

bool MenuBar::checked(int command) const {
    return std::find(checked_.begin(), checked_.end(), command) != checked_.end();
}

std::optional<int> MenuBar::consumeCommand() {
    std::optional<int> c = pending_;
    pending_.reset();
    return c;
}

Rect MenuBar::headerRect(int col) const {
    if (col < 0 || col >= static_cast<int>(headerRects_.size())) return {};
    return headerRects_[size_t(col)];
}

Rect MenuBar::dropdownRect(int col) const {
    if (col < 0 || col >= static_cast<int>(dropdownRects_.size())) return {};
    return dropdownRects_[size_t(col)];
}

Rect MenuBar::entryRect(int col, int entry) const {
    if (col < 0 || col >= static_cast<int>(entryRects_.size())) return {};
    const std::vector<Rect>& rects = entryRects_[size_t(col)];
    if (entry < 0 || entry >= static_cast<int>(rects.size())) return {};
    return rects[size_t(entry)];
}

int MenuBar::entryAt(int col, int px, int py) const {
    if (col < 0 || col >= static_cast<int>(entryRects_.size())) return -1;
    const std::vector<Rect>& rects = entryRects_[size_t(col)];
    for (int i = 0; i < static_cast<int>(rects.size()); ++i)
        if (rects[size_t(i)].contains(px, py)) return i;
    return -1;
}

bool MenuBar::handleEvent(const UiEvent& e) {
    if (!barVisible_ || !laidOut_) return false;

    // Which top-level header (if any) is under the point.
    auto headerUnder = [&](int px, int py) {
        for (int c = 0; c < static_cast<int>(headerRects_.size()); ++c)
            if (headerRects_[size_t(c)].contains(px, py)) return c;
        return -1;
    };

    if (e.type == UiEvent::MouseMove) {
        hoveredHeader_ = headerUnder(e.x, e.y);
        if (openColumn_ >= 0) {
            hoveredEntry_ = entryAt(openColumn_, e.x, e.y);
            // Slide the open menu to another header on hover (Win32 menu-track).
            if (hoveredHeader_ >= 0 && hoveredHeader_ != openColumn_) {
                openColumn_ = hoveredHeader_;
                hoveredEntry_ = -1;
            }
            return true;  // tracking a menu: swallow the move
        }
        return hoveredHeader_ >= 0;  // over the bar only
    }

    if (e.type == UiEvent::MouseDown) {
        if (e.rightButton) return openColumn_ >= 0;  // ignore RC, but keep capture while open
        const int header = headerUnder(e.x, e.y);
        if (header >= 0) {
            // Toggle this menu open/closed.
            if (openColumn_ == header)
                closeMenu();
            else
                openColumn_ = header;
            hoveredEntry_ = -1;
            return true;
        }
        if (openColumn_ >= 0) {
            const int idx = entryAt(openColumn_, e.x, e.y);
            if (idx >= 0) {
                const MenuEntry& entry = columns_[size_t(openColumn_)].entries[size_t(idx)];
                if (entry.kind == MenuEntry::kItem && enabled(entry.command)) {
                    pending_ = entry.command;
                    closeMenu();
                }
                // Greyed item or separator: consume, stay open (inert).
                return true;
            }
            // Click-away: close the menu, and consume this click so it doesn't
            // also fall through to the map underneath (Win32 first-click-closes).
            closeMenu();
            return true;
        }
        return false;  // nothing open, miss on the bar -> map sees it
    }

    if (e.type == UiEvent::KeyDown) {
        // Escape closes an open dropdown (otherwise the battle screen's own
        // Escape/previous-phase handling stands).
        if (openColumn_ >= 0 && e.keycode == UiKey::Escape) {
            closeMenu();
            return true;
        }
        return false;
    }

    return openColumn_ >= 0;  // capture stray events (wheel/up) while tracking
}

void MenuBar::render(IndexedFramebuffer& fb, const WidgetStyle&, const FontAtlas& font) const {
    // The bar draws through its OWN resolved indices (resolve()), not the passed
    // WidgetStyle -- the oracle strip is flat white, not the shell's gray panel.
    if (!barVisible_ || !laidOut_) return;

    auto put = [&](int x, int y, uint8_t ink) {
        if (x >= 0 && x < IndexedFramebuffer::kWidth && y >= 0 && y < IndexedFramebuffer::kHeight)
            fb.putPixel(x, y, ink);
    };
    auto fill = [&](Rect r, uint8_t ink) {
        for (int y = std::max(0, r.y); y < std::min(IndexedFramebuffer::kHeight, r.y + r.h); ++y)
            for (int x = std::max(0, r.x); x < std::min(IndexedFramebuffer::kWidth, r.x + r.w); ++x)
                fb.putPixel(x, y, ink);
    };
    auto frame = [&](Rect r, uint8_t ink) {  // 1px outline
        for (int x = r.x; x < r.x + r.w; ++x) { put(x, r.y, ink); put(x, r.y + r.h - 1, ink); }
        for (int y = r.y; y < r.y + r.h; ++y) { put(r.x, y, ink); put(r.x + r.w - 1, y, ink); }
    };

    // The strip: a flat white bar across the screen width with a thin bottom
    // rule (gameplay.md §10 / capture 30's Windows menu bar).
    fill({0, 0, IndexedFramebuffer::kWidth, height_}, face_);
    for (int x = 0; x < IndexedFramebuffer::kWidth; ++x) put(x, height_ - 1, line_);
    const int ty = (height_ - font.height()) / 2;
    for (int c = 0; c < static_cast<int>(columns_.size()); ++c) {
        const Rect h = headerRects_[size_t(c)];
        const bool open = c == openColumn_;
        if (open) fill(h, hiBar_);
        const uint8_t ink = open ? hiInk_ : ink_;
        const std::string& title = columns_[size_t(c)].title;
        font.drawText(fb, h.x + kHeaderPadX, h.y + ty, title, ink);
        // Underline the accelerator letter (gameplay.md §10: F/G/D/O/R/H).
        if (!title.empty()) {
            const int uy = h.y + ty + font.height();
            const int uw = font.glyphWidth(static_cast<unsigned char>(title[0]));
            for (int i = 0; i < uw; ++i) put(h.x + kHeaderPadX + i, uy, ink);
        }
    }

    // The open dropdown, if any (drawn over the strip and the map below it).
    if (openColumn_ < 0) return;
    const int c = openColumn_;
    const Rect drop = dropdownRects_[size_t(c)];
    fill(drop, face_);
    frame(drop, line_);
    const std::vector<Rect>& rects = entryRects_[size_t(c)];
    const std::vector<MenuEntry>& entries = columns_[size_t(c)].entries;
    for (int i = 0; i < static_cast<int>(entries.size()); ++i) {
        const MenuEntry& e = entries[size_t(i)];
        const Rect r = rects[size_t(i)];
        if (e.kind == MenuEntry::kSeparator) {
            for (int x = r.x + 3; x < r.x + r.w - 3; ++x) put(x, r.y + r.h / 2, line_);
            continue;
        }
        const bool wired = enabled(e.command);
        const bool hot = wired && i == hoveredEntry_;
        if (hot) fill(r, hiBar_);
        // Wired items: black ink (white when hovered); greyed items: gray.
        const uint8_t ink = hot ? hiInk_ : (wired ? ink_ : line_);
        const int iy = r.y + (r.h - font.height()) / 2;
        font.drawText(fb, r.x + kItemGutterL, iy, e.label, ink);
        if (!e.accel.empty()) {
            const int ax = r.x + r.w - kItemPadR - font.textWidth(e.accel);
            font.drawText(fb, ax, iy, e.accel, ink);
        }
        // Check tick for a checked, checkable item (a small drawn checkmark in
        // the left gutter -- no ASCII glyph for one). Two short strokes from a
        // shared vertex at (cx, cy): a 3px down-right stroke then a 5px up-right
        // stroke, forming the tick's "v".
        if (e.checkable && checked(e.command)) {
            const int cx = r.x + 6, cy = r.y + r.h / 2;
            for (int k = 0; k < 3; ++k) put(cx + k, cy + k, ink);      // down-right
            for (int k = 0; k < 5; ++k) put(cx + 2 + k, cy + 2 - k, ink);  // up-right
        }
    }
}

}  // namespace cwg2
