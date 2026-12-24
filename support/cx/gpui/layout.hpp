#pragma once

#include "geometry.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <span>
#include <vector>

namespace cx::gpui {

enum class Axis { horizontal, vertical };
enum class Alignment { start, center, end, stretch };

struct Constraints {
    Size min{};
    Size max{1.0e30f, 1.0e30f};

    [[nodiscard]] Size clamp(Size value) const noexcept {
        const auto clamp_dimension = [](float v, float lower, float upper) {
            lower = std::max(0.0f, std::isfinite(lower) ? lower : 0.0f);
            upper = std::max(lower, std::isfinite(upper) ? upper : 1.0e30f);
            v = std::isfinite(v) ? v : lower;
            return std::clamp(v, lower, upper);
        };
        return {clamp_dimension(value.width, min.width, max.width),
                clamp_dimension(value.height, min.height, max.height)};
    }
};

struct LayoutItem {
    Size preferred{};
    Size minimum{};
    Size maximum{1.0e30f, 1.0e30f};
    float grow{};
    float shrink{1.0f};
    Alignment cross{Alignment::stretch};
};

struct LayoutOptions {
    Axis axis{Axis::vertical};
    Alignment main{Alignment::start};
    Insets padding{};
    float gap{};
};

namespace detail {

inline float finite_nonnegative(float value) noexcept {
    return std::isfinite(value) ? std::max(0.0f, value) : 0.0f;
}

inline float dimension(Size size, Axis axis) noexcept {
    return axis == Axis::horizontal ? size.width : size.height;
}

inline float cross_dimension(Size size, Axis axis) noexcept {
    return axis == Axis::horizontal ? size.height : size.width;
}

inline float coordinate(Point point, Axis axis) noexcept {
    return axis == Axis::horizontal ? point.x : point.y;
}

inline float cross_coordinate(Point point, Axis axis) noexcept {
    return axis == Axis::horizontal ? point.y : point.x;
}

inline Size make_size(Axis axis, float main, float cross) noexcept {
    return axis == Axis::horizontal ? Size{main, cross} : Size{cross, main};
}

inline Point make_point(Axis axis, float main, float cross) noexcept {
    return axis == Axis::horizontal ? Point{main, cross} : Point{cross, main};
}

} // namespace detail

[[nodiscard]] inline std::vector<Rect> layout(
    Rect bounds,
    std::span<const LayoutItem> items,
    const LayoutOptions& options = {}) {
    std::vector<Rect> result;
    result.reserve(items.size());
    if (items.empty()) {
        return result;
    }

    const Rect content = inset(bounds, options.padding);
    if (empty(content)) {
        result.assign(items.size(), Rect{content.x, content.y, 0, 0});
        return result;
    }

    const Axis axis = options.axis;
    const Size content_size{content.width, content.height};
    const float available_main = detail::finite_nonnegative(detail::dimension(content_size, axis));
    const float available_cross = detail::finite_nonnegative(detail::cross_dimension(content_size, axis));
    const float gap = detail::finite_nonnegative(options.gap);
    const float total_gap = gap * static_cast<float>(items.size() - 1);
    const float usable_main = std::max(0.0f, available_main - total_gap);

    std::vector<float> sizes(items.size());
    std::vector<float> mins(items.size());
    std::vector<float> maxes(items.size());
    float total = 0.0f;
    for (std::size_t i = 0; i < items.size(); ++i) {
        const auto& item = items[i];
        float minimum = detail::finite_nonnegative(detail::dimension(item.minimum, axis));
        float maximum = detail::dimension(item.maximum, axis);
        maximum = std::isfinite(maximum) ? std::max(minimum, maximum) : 1.0e30f;
        mins[i] = minimum;
        maxes[i] = maximum;
        sizes[i] = std::clamp(detail::finite_nonnegative(detail::dimension(item.preferred, axis)), minimum, maximum);
        total += sizes[i];
    }

    if (total < usable_main) {
        float remaining = usable_main - total;
        for (std::size_t pass = 0; pass < items.size() && remaining > 1.0e-5f; ++pass) {
            float weight = 0.0f;
            for (std::size_t i = 0; i < items.size(); ++i) {
                if (sizes[i] < maxes[i]) weight += detail::finite_nonnegative(items[i].grow);
            }
            if (weight <= 0.0f) break;
            const float before = remaining;
            for (std::size_t i = 0; i < items.size(); ++i) {
                const float w = detail::finite_nonnegative(items[i].grow);
                if (w <= 0.0f || sizes[i] >= maxes[i]) continue;
                const float share = before * (w / weight);
                const float added = std::min(share, maxes[i] - sizes[i]);
                sizes[i] += added;
                remaining -= added;
            }
            if (remaining >= before - 1.0e-5f) break;
        }
    } else if (total > usable_main) {
        float overflow = total - usable_main;
        for (std::size_t pass = 0; pass < items.size() && overflow > 1.0e-5f; ++pass) {
            float weight = 0.0f;
            for (std::size_t i = 0; i < items.size(); ++i) {
                if (sizes[i] > mins[i]) weight += detail::finite_nonnegative(items[i].shrink) * sizes[i];
            }
            if (weight <= 0.0f) break;
            const float before = overflow;
            for (std::size_t i = 0; i < items.size(); ++i) {
                const float shrink = detail::finite_nonnegative(items[i].shrink);
                if (shrink <= 0.0f || sizes[i] <= mins[i]) continue;
                const float share = before * (shrink * sizes[i] / weight);
                const float removed = std::min(share, sizes[i] - mins[i]);
                sizes[i] -= removed;
                overflow -= removed;
            }
            if (overflow >= before - 1.0e-5f) break;
        }
    }

    float used = total_gap;
    for (float size : sizes) used += size;
    const Point content_origin{content.x, content.y};
    float cursor = detail::coordinate(content_origin, axis);
    if (options.main == Alignment::center) cursor += std::max(0.0f, (available_main - used) * 0.5f);
    else if (options.main == Alignment::end) cursor += std::max(0.0f, available_main - used);

    const float cross_origin = detail::cross_coordinate(content_origin, axis);
    for (std::size_t i = 0; i < items.size(); ++i) {
        const auto& item = items[i];
        const float item_cross_min = detail::finite_nonnegative(detail::cross_dimension(item.minimum, axis));
        float item_cross_max = detail::cross_dimension(item.maximum, axis);
        item_cross_max = std::isfinite(item_cross_max) ? std::max(item_cross_min, item_cross_max) : 1.0e30f;
        const float preferred_cross = detail::finite_nonnegative(detail::cross_dimension(item.preferred, axis));
        float cross_size = item.cross == Alignment::stretch
            ? std::clamp(available_cross, item_cross_min, item_cross_max)
            : std::clamp(preferred_cross, item_cross_min, item_cross_max);
        cross_size = std::clamp(cross_size, 0.0f, available_cross);

        float cross_pos = cross_origin;
        if (item.cross == Alignment::center) cross_pos += (available_cross - cross_size) * 0.5f;
        else if (item.cross == Alignment::end) cross_pos += available_cross - cross_size;

        const Point origin = detail::make_point(axis, cursor, cross_pos);
        const Size size = detail::make_size(axis, sizes[i], cross_size);
        result.push_back(Rect{origin.x, origin.y, size.width, size.height});
        cursor += sizes[i] + gap;
    }
    return result;
}

} // namespace cx::gpui
