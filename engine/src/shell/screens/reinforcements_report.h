#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "assets/indexed_image.h"
#include "gamedata/spread.h"
#include "shell/button_press_flash.h"
#include "shell/screen.h"
#include "ui/font_atlas.h"

namespace cwg2 {

class BattleHud;

// 0042c8b0, phase 0x3dd. BattleScreen owns the live roster, the last viewed
// turn offset (0058f084) and the two actions. No battle state changes here.
class ReinforcementsReport final : public Screen {
public:
    ReinforcementsReport(const BattleModel& model, const SpreadTable& types, const BattleHud& hud, int& offset,
                         std::function<void()> press, std::function<void()> done);
    GamePhase phase() const override { return GamePhase::Battle; }
    void enter(AppContext& ctx) override;
    void handleEvent(AppContext& ctx, const UiEvent& e) override;
    void update(AppContext& ctx, double dt) override;
    void render(AppContext& ctx, IndexedFramebuffer& fb) override;

    struct Row {
        int typeId;
        std::string type;
        std::string name;
        int men;
        int hexId;
    };
    const std::vector<Row>& rows() const { return rows_; }
    int firstRow() const { return first_; }

private:
    void selectTime(AppContext& ctx);
    void turnPage(int button, AppContext& ctx);
    void refreshOverview();
    void drawOverview(AppContext& ctx, IndexedFramebuffer& fb) const;
    int hit(int x, int y) const;

    const BattleModel& model_;
    const SpreadTable& types_;
    const BattleHud& hud_;
    int& offset_;
    std::function<void()> press_;
    std::function<void()> done_;
    int lastOffset_ = 0;
    int first_ = 0;
    int hover_ = -1;
    bool closed_ = false;
    std::string date_;
    std::vector<CenteredLine> arrival_;
    std::vector<Row> rows_;
    ButtonPressFlash flash_;
    IndexedImage paper_, arrows_, overviewImage_;
    std::optional<FontAtlas> header_, body_;
    Rect overview_{};
    std::optional<Rect> drag_;
};

}  // namespace cwg2
