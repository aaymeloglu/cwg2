#pragma once

#include <functional>

#include "battle/battle_model.h"
#include "battle/hex_geometry.h"
#include "rules/rule_tables.h"
#include "ui/font_atlas.h"
#include "ui/map_reports.h"

namespace cwg2 {

// A frame's report inputs. The map renderer owns the visible-cell walk.
struct MapReportPaint {
    const MapReports& reports;
    RuleTables tables;
    const FontAtlas& font;
    int difficulty;
    std::function<bool(int)> unitVisible;

    void draw(IndexedFramebuffer& fb, const BattleModel& model, int hexId, ScreenXY pos, int top,
              bool halfZoom = false) const;
};

}  // namespace cwg2
