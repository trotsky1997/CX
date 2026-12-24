#pragma once

#include <algorithm>
#include <charconv>
#include <cmath>
#include <string_view>

namespace cx::gpui::x11 {

// Convert an Xft.dpi resource or physical screen measurements to a scale
// relative to the conventional 96 DPI baseline. Each physical axis is used
// only when both its pixel and millimeter measurements are positive.
inline float dpi_scale(std::string_view configured_dpi,
                       int pixels_x,
                       int millimeters_x,
                       int pixels_y,
                       int millimeters_y) noexcept {
    constexpr double baseline_dpi = 96.0;
    constexpr double minimum_scale = 0.5;
    constexpr double maximum_scale = 4.0;

    const auto bounded_scale = [](double dpi) noexcept {
        const double scale = dpi / 96.0;
        return static_cast<float>(std::clamp(scale, 0.5, 4.0));
    };

    while (!configured_dpi.empty() &&
           (configured_dpi.front() == ' ' || configured_dpi.front() == '\t' ||
            configured_dpi.front() == '\n' || configured_dpi.front() == '\r' ||
            configured_dpi.front() == '\f' || configured_dpi.front() == '\v')) {
        configured_dpi.remove_prefix(1);
    }
    while (!configured_dpi.empty() &&
           (configured_dpi.back() == ' ' || configured_dpi.back() == '\t' ||
            configured_dpi.back() == '\n' || configured_dpi.back() == '\r' ||
            configured_dpi.back() == '\f' || configured_dpi.back() == '\v')) {
        configured_dpi.remove_suffix(1);
    }

    if (!configured_dpi.empty()) {
        double dpi{};
        const char* begin = configured_dpi.data();
        const char* end = begin + configured_dpi.size();
        const auto parsed = std::from_chars(begin, end, dpi, std::chars_format::general);
        if (parsed.ec == std::errc{} && parsed.ptr == end &&
            std::isfinite(dpi) && dpi > 0.0) {
            return bounded_scale(dpi);
        }
    }

    double sum_dpi = 0.0;
    int available_axes = 0;
    const auto add_axis = [&](int pixels, int millimeters) noexcept {
        if (pixels <= 0 || millimeters <= 0) return;
        const double dpi = static_cast<double>(pixels) * 25.4 /
                           static_cast<double>(millimeters);
        if (!std::isfinite(dpi) || dpi <= 0.0) return;
        sum_dpi += dpi;
        ++available_axes;
    };

    add_axis(pixels_x, millimeters_x);
    add_axis(pixels_y, millimeters_y);

    const double physical_dpi = available_axes == 0
        ? baseline_dpi
        : sum_dpi / static_cast<double>(available_axes);
    return bounded_scale(physical_dpi);
}

} // namespace cx::gpui::x11
