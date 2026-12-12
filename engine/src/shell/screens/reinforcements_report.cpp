#include "shell/screens/reinforcements_report.h"

#include <algorithm>
#include <span>
#include <utility>

#include "assets/lbm.h"
#include "gamedata/turn_schedule.h"
#include "render/blit.h"
#include "shell/screen_manager.h"
#include "shell/screens/battle_hud.h"

namespace cwg2 {
namespace {

// 0043d060 hit areas, 00453f70 MOUSE01 sprite pairs, 0042a150 messages.
enum Button { Up, Down, Earlier, Later, Done };
constexpr struct {
    Rect rect;
    int spriteX;
    const char* hint;
} buttons[] = {
    {{36, 48, 23, 36}, 296, "Get previous page of information"},
    {{36, 356, 23, 36}, 342, "Get next page of information"},
    {{486, 150, 36, 23}, 389, "Select Earlier Time"},
    {{538, 150, 36, 23}, 461, "Select Later Time"},
    {{590, 439, 35, 18}, 0, "Exit this screen and continue"},
};
// 004479d2..00447a29 (#339). The counter starts at 1 and advances
// by two. The exact equality that enables paging can never fire.
constexpr int pageSize = 18;
constexpr int firstLine = 1;
constexpr int lineStep = 2;
constexpr bool reachesPageEnd = (pageSize - firstLine) % lineStep == 0;
constexpr FontAtlas::CarveSpec heading{0, 277, 220, 307, 16, 15, 15, "reinforcements heading (005f44d0)"};
constexpr FontAtlas::CarveSpec line{0, 212, 300, 221, 10, 9, 9, "reinforcements row (005f4144)"};

// Equal types are common. 004df390 partitions across the equal run,
// then 004df4f0 swaps the first maximum to the end of each short run.
void sortRows(std::span<ReinforcementsReport::Row> rows) {
    while (rows.size() > 8) {
        std::swap(rows.front(), rows[rows.size() / 2]);
        const int pivot = rows.front().typeId;
        size_t i = 1, j = rows.size() - 1;
        for (;;) {
            while (i < rows.size() && rows[i].typeId <= pivot) ++i;
            while (j && rows[j].typeId >= pivot) --j;
            if (i >= j) break;
            std::swap(rows[i++], rows[j--]);
        }
        std::swap(rows.front(), rows[j]);
        auto left = rows.first(j);
        auto right = rows.subspan(i);
        if (left.size() > right.size()) std::swap(left, right);
        sortRows(left);
        rows = right;
    }
    while (rows.size() > 1) {
        auto largest = std::ranges::max_element(rows, {}, &ReinforcementsReport::Row::typeId);
        std::swap(*largest, rows.back());
        rows = rows.first(rows.size() - 1);
    }
}

}  // namespace

ReinforcementsReport::ReinforcementsReport(const BattleModel& model, const SpreadTable& types, const BattleHud& hud,
                                           int& offset, std::function<void()> press, std::function<void()> done)
    : model_(model), types_(types),
      hud_(hud), offset_(offset), press_(std::move(press)), done_(std::move(done)) {}

void ReinforcementsReport::enter(AppContext& ctx) {
    const auto pics = ctx.paths.picsDir();
    try {
        paper_ = loadLbm(pics / "REINFRPT.LBM");
        ctx.palette.setRange(paper_.palette, 10, 236);
        ctx.style.resolve(ctx.palette.master());
        arrows_ = loadLbm(pics / "MOUSE01.LBM");
        header_ = FontAtlas::carve(loadLbm(pics / "FONT5.LBM"), heading);
        body_ = FontAtlas::carve(loadLbm(pics / "FONTS.LBM"), line);
    } catch (const std::exception& e) {
        if (ctx.screens) ctx.screens->showNotice(ctx, e.what());
    }
    const auto& info = model_.set.map.info;
    const int width = info.xsize * TileSet::kMinimapCellPx;
    const int height = info.ysize * TileSet::kMinimapCellPx;
    // A floating Win32 window can extend beyond the paper. On the
    // fixed canvas, keep the roster, time controls and Done accessible.
    const Rect fit = fitRectDownscale(width, height, {394, 192, 244, 247});
    overview_ = {std::min(530 - fit.w / 2, 638 - fit.w), 180, fit.w + 2, fit.h + 12};
    const auto& state = model_.state;
    for (const auto& u : state.pendingReinforcements)
        if (u.side == state.currentSide && u.arrivalTurn > state.turn)
            lastOffset_ = std::max(lastOffset_, u.arrivalTurn - state.turn);
    const auto now = turnDateText(ctx.paths, model_.set.info, state.turn);
    date_ = " " + now.date + "  " + now.time;
    selectTime(ctx);
    if (ctx.cursor) ctx.cursor->setShape(0);
    playMusic(ctx, musicFileForId(5));
}

void ReinforcementsReport::selectTime(AppContext& ctx) {
    const auto& state = model_.state;
    const int selected = state.turn + offset_;
    first_ = 0;
    rows_.clear();
    if (header_) {
        const auto when = turnDateText(ctx.paths, model_.set.info, selected);
        const auto text = "Select Reinforcement Arrival Time:\n" +
                          when.date.substr(0, when.date.find(',')) + ", " + when.time;
        arrival_ = wrapCentered(*header_, text, 180);
    }
    // 00447854..00447896 selects by the live placement gate. An arrival
    // already placed has left this list, even on the selected turn.
    const auto& roster = model_.set.roster.units;
    const int description = findColumn(types_, "Description");
    for (const auto& u : state.pendingReinforcements) {
        if (u.side != state.currentSide || !u.arrivalTurn || u.arrivalTurn != selected) continue;
        if (u.rosterIndex < 0 || size_t(u.rosterIndex) >= roster.size()) continue;
        const auto& record = roster[size_t(u.rosterIndex)];
        rows_.push_back({record.unitTypeId, cellStringAt(types_, u.unitTypeIdx, description, ""),
                         record.name, u.origMen, u.hexId});
    }
    sortRows(rows_);
    refreshOverview();
}

void ReinforcementsReport::turnPage(int button, AppContext& ctx) {
    if (button == Up) {
        first_ = std::max(0, first_ - pageSize);
    } else if (button == Down) {
        if (first_ + pageSize < int(rows_.size())) first_ += pageSize;
    } else {
        offset_ = button == Earlier ? std::max(0, offset_ - 1) : std::min(lastOffset_, offset_ + 1);
        selectTime(ctx);
    }
}

int ReinforcementsReport::hit(int x, int y) const {
    if (overview_.contains(x, y)) return -1;
    for (int i = reachesPageEnd && rows_.size() >= pageSize ? Up : Earlier; i <= Done; ++i)
        if (buttons[i].rect.contains(x, y)) return i;
    return -1;
}

void ReinforcementsReport::handleEvent(AppContext& ctx, const UiEvent& e) {
    if (closed_) return;
    if (flash_.active()) {
        flash_.defer(e);
        return;
    }
    if (e.type == UiEvent::MouseMove) {
        if (drag_) {
            overview_.x = std::clamp(e.x - drag_->x, 0, std::max(0, 640 - overview_.w));
            overview_.y = std::clamp(e.y - drag_->y, 0, std::max(0, 480 - overview_.h));
        }
        hover_ = hit(e.x, e.y);
        if (ctx.cursor) ctx.cursor->setShape(hover_ < 0 ? 0 : SpriteCursor::frameForCursorId(6));
    } else if (e.type == UiEvent::MouseUp && !e.rightButton) {
        drag_.reset();
    } else if (e.type == UiEvent::MouseDown && !e.rightButton) {
        if (overview_.contains(e.x, e.y) && e.y < overview_.y + 12) {
            drag_ = Rect{e.x - overview_.x, e.y - overview_.y};
            return;
        }
        const int button = hit(e.x, e.y);
        if (button < 0) return;
        press_();
        if (button != Done) {
            flash_.start(button, [this, button](AppContext& c) { turnPage(button, c); });
            return;
        }
        closed_ = true;
        done_();
    } else if (e.type == UiEvent::KeyDown && !e.isRepeat && e.keycode == UiKey::Escape) {
        closed_ = true;
        done_();
    }
}

void ReinforcementsReport::update(AppContext& ctx, double dt) {
    if (auto finished = flash_.advance(dt)) {
        finished->effect(ctx);
        for (const auto& e : finished->queued) handleEvent(ctx, e);
    }
}

void ReinforcementsReport::render(AppContext& ctx, IndexedFramebuffer& fb) {
    if (paper_.pixels.empty()) fb.clear(0);
    else blitImage(fb, paper_, 0, 0);
    if (header_) {
        header_->drawTextPreserve(fb, 67, 34, date_);
        header_->drawTextPreserve(fb, 68, 68, "Unit type");
        header_->drawTextPreserve(fb, 191, 68, "Unit name");
        header_->drawTextPreserve(fb, 351, 68, "men");
        int y = 85;
        for (const auto& l : arrival_) {
            header_->drawTextPreserve(fb, 440 + (180 - l.width) / 2, y, l.text, false);
            y += header_->lineAdvance();
        }
    }
    if (body_) {
        const int available = int(rows_.size()) - first_;
        const int count = reachesPageEnd ? std::min(pageSize, available) : available;
        for (int i = 0; i < count; ++i) {
            const auto& row = rows_[size_t(first_ + i)];
            const int y = 80 + (firstLine + i * lineStep) * (body_->lineAdvance() + 5);
            body_->drawTextPreserve(fb, 69, y, row.type);
            body_->drawTextPreserveClipped(fb, 192, y, row.name, 327);
            body_->drawTextPreserve(fb, 358, y, std::to_string(row.men));
        }
    }
    // 0042c8b0 paints the first sprite at rest. 00485090 shows that
    // same sprite for the first 60 ms and the second for the next 60.
    for (int i = reachesPageEnd && rows_.size() >= pageSize ? Up : Earlier; i < Done; ++i) {
        const Rect r = buttons[i].rect;
        const bool second = flash_.button() == i && !flash_.pressedShowing();
        blitImageRect(fb, arrows_, buttons[i].spriteX + (second ? r.w : 0), 352, r.w, r.h, r.x, r.y, true);
    }
    if (hover_ >= 0 && ctx.menuFont) ctx.menuFont->drawTextPreserve(fb, 217, 445, buttons[hover_].hint);
    drawOverview(ctx, fb);
}

// 00431da0 in 0x509 mode. The report uses staggered cells and scheduled
// arrivals instead of the battle HUD's placed dots and camera rectangle.
void ReinforcementsReport::drawOverview(AppContext& ctx, IndexedFramebuffer& fb) const {
    const auto& map = model_.set.map;
    const auto& info = map.info;
    const auto r = overview_;
    if (info.xsize <= 0 || info.ysize <= 0) return;
    ctx.style.drawSelectionBar(fb, {r.x, r.y, r.w, 12});
    if (ctx.menuFont) {
        auto title = info.description;
        while (!title.empty() && ctx.menuFont->textWidth(title) > r.w - 6) title.pop_back();
        ctx.menuFont->drawText(fb, r.x + 4, r.y + 2, title, ctx.style.selectedTextColor());
    }
    blitImageScaled(fb, overviewImage_, r.x + 1, r.y + 12, r.w - 2, r.h - 12);
}

void ReinforcementsReport::refreshOverview() {
    const auto& map = model_.set.map;
    const auto& info = map.info;
    if (info.xsize <= 0 || info.ysize <= 0 || info.xsize > 100 || info.ysize > 100 ||
        map.hexes.size() < size_t(info.xsize * info.ysize)) return;
    auto& image = overviewImage_;
    image.width = info.xsize * BattleHud::kMinimapHexPx;
    image.height = info.ysize * BattleHud::kMinimapHexPx;
    IndexedFramebuffer fb;
    hud_.drawOverviewContent(fb, model_, {0, 0, image.width, image.height}, model_.state.turn + offset_);
    hLine(fb, 0, image.height - 1, image.width, 0);
    image.pixels.resize(size_t(image.width * image.height));
    for (int y = 0; y < image.height; ++y)
        for (int x = 0; x < image.width; ++x)
            image.pixels[size_t(y * image.width + x)] = fb.pixel(x, y);
}

}  // namespace cwg2
