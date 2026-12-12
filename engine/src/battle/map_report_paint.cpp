#include "battle/map_report_paint.h"

#include <cstdio>
#include <string_view>

#include "rules/combat_basics.h"
#include "rules/fire_estimate.h"
#include "rules/movement.h"

namespace cwg2 {

namespace {

// 004d5760 and 004a0160. The left edge skips whole cells, the right edge uses
// the glyph advances. Map coordinates move with the battle menu.
void number(IndexedFramebuffer& fb, const FontAtlas& font, int x, int y, int top, int width, int value) {
    if (y < top + 3 || y + font.height() > top + 365) return;
    char digits[16];
    std::snprintf(digits, sizeof digits, "%*d", width, value);
    std::string_view text(digits);
    if (x < 3) {
        while (!text.empty() && x <= 3) {
            x += font.cellWidth();
            text.remove_prefix(1);
        }
    }
    font.drawTextPreserveClipped(fb, x, y, text, 636);
}

}  // namespace

void MapReportPaint::draw(IndexedFramebuffer& fb, const BattleModel& model, int hexId, ScreenXY pos, int top,
                          bool halfZoom) const {
    const BattleState& state = model.state;
    if (reports.active(MapReport::VictoryPoints)) {
        const auto vp = state.vpPairAt(tables.map, hexId);
        const int x = pos.x + (halfZoom ? 1 : 11);
        if (vp[0]) number(fb, font, x, pos.y + (halfZoom ? 9 : 27), top, 8, vp[0]);
        if (vp[1]) number(fb, font, x, pos.y + (halfZoom ? -1 : 8), top, 8, vp[1]);
        return;
    }

    const MapHex* hex = hexAt(tables.map, hexId);
    if (!hex) return;
    const auto& stack = state.unitsAt(hexId);
    const int first = stack.empty() ? -1 : stack.front();
    const BattleUnit* unit = first >= 0 && size_t(first) < state.units.size() && unitVisible(first)
                                 ? &state.units[size_t(first)] : nullptr;

    for (size_t row = 0; row < reports.rows().size(); ++row) {
        if (!reports.rows()[row]) continue;
        const MapReport field = *reports.rows()[row];
        int x = pos.x + (field == MapReport::HexNumber ? 22 : 25);
        int y = pos.y + 5 + 22 * int(row);
        int width = 5;
        if (halfZoom) {  // 004b84d0 / 004b8f20 have their own layout and widths
            constexpr int offsets[] = {-1, 13, 20};
            y = pos.y + offsets[row];
            width = 4;
            switch (field) {
                case MapReport::HexNumber: x = pos.x + 8; break;
                case MapReport::TerrainMorale: x = pos.x + 15; width = 3; break;
                case MapReport::RemainingMp:
                case MapReport::MaxMp: x = pos.x + 11; break;
                case MapReport::Morale:
                case MapReport::Firepower: x = pos.x + 9; break;
                default: x = pos.x + 12; break;
            }
        }
        // 004b8a20 reads the displayed hex, even when the unit comes from another hex.
        if (field == MapReport::Height || field == MapReport::HexNumber) {
            number(fb, font, x, y, top, width, field == MapReport::Height ? hex->elevGrid : hex->hexId);
        } else if (field == MapReport::Natural || field == MapReport::Prepared || field == MapReport::TerrainMorale) {
            if (!model.selectedUnit || size_t(*model.selectedUnit) >= state.units.size()) continue;
            // During the AI half the automatic selection can belong to a hidden enemy.
            if (!unit && !unitVisible(*model.selectedUnit)) continue;
            const BattleUnit& subject = unit ? *unit : state.units[size_t(*model.selectedUnit)];
            const auto member = field == MapReport::Natural ? &TerrFxRow::coverNatural
                              : field == MapReport::Prepared ? &TerrFxRow::coverPrepared : &TerrFxRow::morale;
            const auto effect = terrainEffectSum(subject, tables.unitTypes, tables.map, tables.tileInfo,
                                                 tables.terrFx, tables.transFx, hexId, member);
            if (effect.resolved) number(fb, font, x, y, top, width, effect.total);
        } else if (unit) {
            // 004b7f80 reads only slot zero. A hidden unit contributes no number.
            int value;
            switch (field) {
                case MapReport::Firepower:
                    value = roundHalfAway(unitFireEstimate(state, first, tables.unitTypes, tables.weapons,
                                                           difficulty) * 0.01);
                    break;
                case MapReport::Morale: value = unit->stat9; break;
                case MapReport::MaxMp: value = unitFullMp(*unit, tables.unitTypes); break;
                case MapReport::RemainingMp: value = unit->mp; break;
                default: continue;
            }
            number(fb, font, x, y, top, 4, value);
        }
    }
}

}  // namespace cwg2
