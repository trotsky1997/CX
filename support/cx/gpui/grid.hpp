#pragma once

#include "geometry.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace cx::gpui {

enum class GridTrackKind { fixed, automatic, fraction };

struct GridTrack {
    GridTrackKind kind{GridTrackKind::automatic};
    float value{1.0F}; // fixed size in logical pixels, or fraction weight

    [[nodiscard]] static GridTrack fixed(float size) noexcept {
        return {GridTrackKind::fixed, size};
    }
    [[nodiscard]] static GridTrack automatic() noexcept {
        return {GridTrackKind::automatic, 1.0F};
    }
    [[nodiscard]] static GridTrack fraction(float weight = 1.0F) noexcept {
        return {GridTrackKind::fraction, weight};
    }
};

struct GridItem {
    std::size_t row{};
    std::size_t column{};
    std::size_t row_span{1};
    std::size_t column_span{1};
    Size intrinsic{};
};

struct GridPlacement {
    std::size_t item_index{};
    Rect bounds{};
};

struct Grid {
    std::vector<GridTrack> columns;
    std::vector<GridTrack> rows;
    float column_gap{};
    float row_gap{};
};

namespace detail {

inline float grid_nonnegative(float value) noexcept {
    return std::isfinite(value) ? std::max(0.0F, value) : 0.0F;
}

inline float grid_add(float a, float b) noexcept {
    const double sum = static_cast<double>(a) + static_cast<double>(b);
    return static_cast<float>(std::min(sum, static_cast<double>(0x1.fffffep+127F)));
}

inline bool grid_axis_contains(std::size_t count, std::size_t start, std::size_t raw_span) noexcept {
    return start < count && std::max<std::size_t>(1, raw_span) <= count - start;
}

inline bool grid_contains(const Grid& grid, const GridItem& item) noexcept {
    return grid_axis_contains(grid.columns.size(), item.column, item.column_span) &&
           grid_axis_contains(grid.rows.size(), item.row, item.row_span);
}

inline std::vector<float> resolve_grid_axis(
    const Grid& grid, const std::vector<GridItem>& items,
    bool horizontal, float extent, float gap) {
    const auto& tracks = horizontal ? grid.columns : grid.rows;
    std::vector<float> sizes(tracks.size(), 0.0F);
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        if (tracks[i].kind == GridTrackKind::fixed)
            sizes[i] = grid_nonnegative(tracks[i].value);
    }

    for (const auto& item : items) {
        if (!grid_contains(grid, item)) continue;
        const std::size_t start = horizontal ? item.column : item.row;
        const std::size_t raw_span = horizontal ? item.column_span : item.row_span;
        const std::size_t span = std::max<std::size_t>(1, raw_span);
        const float wanted = grid_nonnegative(horizontal ? item.intrinsic.width : item.intrinsic.height);
        float current = grid_nonnegative(static_cast<float>(span - 1) * gap);
        std::size_t adjustable = 0;
        for (std::size_t i = start; i < start + span; ++i) {
            current = grid_add(current, sizes[i]);
            if (tracks[i].kind != GridTrackKind::fixed) ++adjustable;
        }
        if (adjustable && wanted > current) {
            const float share = (wanted - current) / static_cast<float>(adjustable);
            for (std::size_t i = start; i < start + span; ++i)
                if (tracks[i].kind != GridTrackKind::fixed) sizes[i] = grid_add(sizes[i], share);
        }
    }

    float used = grid_nonnegative(static_cast<float>(tracks.empty() ? 0 : tracks.size() - 1) * gap);
    float weight = 0.0F;
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        used = grid_add(used, sizes[i]);
        if (tracks[i].kind == GridTrackKind::fraction)
            weight = grid_add(weight, grid_nonnegative(tracks[i].value));
    }
    const float remaining = std::max(0.0F, extent - used);
    if (weight > 0.0F) {
        for (std::size_t i = 0; i < tracks.size(); ++i) {
            if (tracks[i].kind == GridTrackKind::fraction) {
                const float share = remaining * (grid_nonnegative(tracks[i].value) / weight);
                sizes[i] = grid_add(sizes[i], share);
            }
        }
    }
    return sizes;
}

} // namespace detail

// Places valid items in declaration order. Items outside the defined track grid
// are skipped. Spans include the gaps between their covered tracks.
[[nodiscard]] inline std::vector<GridPlacement> layout_grid(
    const Grid& grid, Rect bounds, const std::vector<GridItem>& items) {
    bounds = detail::normalized(bounds);
    const float column_gap = detail::grid_nonnegative(grid.column_gap);
    const float row_gap = detail::grid_nonnegative(grid.row_gap);
    const auto columns = detail::resolve_grid_axis(
        grid, items, true, bounds.width, column_gap);
    const auto rows = detail::resolve_grid_axis(
        grid, items, false, bounds.height, row_gap);
    std::vector<float> x(columns.size() + 1, bounds.x);
    std::vector<float> y(rows.size() + 1, bounds.y);
    for (std::size_t i = 0; i < columns.size(); ++i)
        x[i + 1] = detail::grid_add(detail::grid_add(x[i], columns[i]), column_gap);
    for (std::size_t i = 0; i < rows.size(); ++i)
        y[i + 1] = detail::grid_add(detail::grid_add(y[i], rows[i]), row_gap);

    std::vector<GridPlacement> result;
    result.reserve(items.size());
    for (std::size_t index = 0; index < items.size(); ++index) {
        const auto& item = items[index];
        const std::size_t cs = std::max<std::size_t>(1, item.column_span);
        const std::size_t rs = std::max<std::size_t>(1, item.row_span);
        if (!detail::grid_contains(grid, item)) continue;
        const float right = std::max(x[item.column], x[item.column + cs] - column_gap);
        const float bottom = std::max(y[item.row], y[item.row + rs] - row_gap);
        result.push_back({index, {x[item.column], y[item.row],
                                  right - x[item.column], bottom - y[item.row]}});
    }
    return result;
}

} // namespace cx::gpui
