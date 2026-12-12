#pragma once

#include <array>
#include <cstddef>
#include <optional>

namespace cwg2 {

// Accelerator 107, in F2..F12 order. Only the numeric reports share rows.
enum class MapReport {
    Firepower, Natural, MaxMp,
    Morale, Prepared, RemainingMp,
    TerrainMorale, Height, HexNumber,
    VictoryPoints, Labels,
};

inline constexpr std::array kMapReportCommands = {
    0x9cdc, 0x9cdd, 0x9cde, 0x9cdf, 0x9ce0, 0x9ceb, 0x9cea, 0x9ce3, 0x9ce4, 0x9ce5, 0x9ce6,
};

constexpr int reportCommand(MapReport report) { return kMapReportCommands[size_t(report)]; }

// 00456280. Victory Points takes over all three rows and suppresses labels.
// Switching it off leaves the map clear until another report is chosen.
class MapReports {
public:
    bool active(MapReport report) const {
        if (report == MapReport::Labels) return labels_;
        if (report == MapReport::VictoryPoints) return vp_;
        return rows_[size_t(report) / 3] == report;
    }

    void toggle(MapReport report) {
        if (report == MapReport::VictoryPoints) {
            vp_ = !vp_;
            rows_ = {};
            labels_ = false;
            return;
        }
        vp_ = false;
        if (report == MapReport::Labels) {
            labels_ = !labels_;
            return;
        }
        auto& row = rows_[size_t(report) / 3];
        if (row == report) row.reset();
        else row = report;
    }

    const auto& rows() const { return rows_; }
    bool hasNumbers() const { return vp_ || rows_[0] || rows_[1] || rows_[2]; }

private:
    std::array<std::optional<MapReport>, 3> rows_{};
    bool vp_ = false;
    bool labels_ = true;
};

}  // namespace cwg2
