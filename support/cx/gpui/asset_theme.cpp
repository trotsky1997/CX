#include "asset_theme.hpp"

#include <cx/json.hpp>

#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>

namespace cx::gpui {
namespace {

[[nodiscard]] int hex_digit(char c) noexcept {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

[[nodiscard]] bool parse_color(const cx::json::impl::value& value, Color& out) {
    if (!value.is<std::string>()) return false;
    const auto& s = value.string();
    if ((s.size() != 7 && s.size() != 9) || s.front() != '#') return false;
    std::uint8_t channels[4]{0, 0, 0, 255};
    for (std::size_t i = 0; i < (s.size() - 1) / 2; ++i) {
        const int hi = hex_digit(s[1 + i * 2]);
        const int lo = hex_digit(s[2 + i * 2]);
        if (hi < 0 || lo < 0) return false;
        channels[i] = static_cast<std::uint8_t>(hi * 16 + lo);
    }
    out = {channels[0], channels[1], channels[2], channels[3]};
    return true;
}

[[nodiscard]] bool numeric(const cx::json::impl::value& value, float low,
                           float high, float& out) {
    double n = 0.0;
    if (value.is<double>()) n = value.as<double>();
    else if (value.is<std::int64_t>()) n = static_cast<double>(value.as<std::int64_t>());
    else if (value.is<std::uint64_t>()) n = static_cast<double>(value.as<std::uint64_t>());
    else return false;
    if (!std::isfinite(n) || n < low || n > high) return false;
    out = static_cast<float>(n);
    return true;
}

template<class T, class Parse>
[[nodiscard]] bool fields(const cx::json::impl::value& object, T& target,
                          const char* const* names, std::size_t count, Parse parse) {
    if (!object.is<cx::json::impl::object>()) return false;
    const auto& map = object.as<cx::json::impl::object>();
    for (const auto& [name, value] : map) {
        std::size_t i = 0;
        while (i < count && name != names[i]) ++i;
        if (i == count || !parse(i, value, target)) return false;
    }
    return true;
}

[[nodiscard]] bool parse_colors(const cx::json::impl::value& v, ThemeColors& c) {
    static constexpr const char* names[] = {"window", "surface", "text", "muted", "accent", "focus", "disabled", "error"};
    Color* values[] = {&c.window, &c.surface, &c.text, &c.muted, &c.accent, &c.focus, &c.disabled, &c.error};
    return fields(v, c, names, 8, [&](std::size_t i, const auto& x, auto&) { return parse_color(x, *values[i]); });
}

[[nodiscard]] bool parse_spacing(const cx::json::impl::value& v, ThemeSpacing& s) {
    static constexpr const char* names[] = {"xs", "sm", "md", "lg", "xl"};
    float* values[] = {&s.xs, &s.sm, &s.md, &s.lg, &s.xl};
    return fields(v, s, names, 5, [&](std::size_t i, const auto& x, auto&) { return numeric(x, 0.0F, 256.0F, *values[i]); });
}

[[nodiscard]] bool parse_typography(const cx::json::impl::value& v, ThemeTypography& t) {
    static constexpr const char* names[] = {"caption", "body", "heading", "title"};
    float* values[] = {&t.caption, &t.body, &t.heading, &t.title};
    return fields(v, t, names, 4, [&](std::size_t i, const auto& x, auto&) { return numeric(x, 1.0F, 256.0F, *values[i]); });
}

} // namespace

AssetThemeResult load_theme(const AssetPack& pack, std::string_view asset_name) {
    const auto text = pack.text(asset_name);
    if (!text) return {std::nullopt, "theme asset is missing, not text, or contains NUL"};

    auto parsed = cx::json::parse(*text);
    if (!parsed) return {std::nullopt, "invalid theme JSON"};
    try {
        const auto& root = *parsed;
        if (!root.is<cx::json::impl::object>())
            return {std::nullopt, "theme JSON must be an object"};

        Appearance appearance = Appearance::light;
        Theme result = Theme::light();
        ThemeColors colors = result.colors;
        ThemeSpacing spacing = result.spacing;
        ThemeTypography typography = result.typography;
        const auto& object = root.as<cx::json::impl::object>();
        for (const auto& [key, value] : object) {
            if (key == "appearance") {
                if (!value.is<std::string>()) return {std::nullopt, "appearance must be a string"};
                if (value.string() == "light") appearance = Appearance::light;
                else if (value.string() == "dark") appearance = Appearance::dark;
                else return {std::nullopt, "appearance must be light or dark"};
            } else if (key != "colors" && key != "spacing" && key != "typography") {
                return {std::nullopt, "unknown theme field: " + key};
            }
        }
        result = appearance == Appearance::dark ? Theme::dark() : Theme::light();
        colors = result.colors;
        spacing = result.spacing;
        typography = result.typography;
        for (const auto& [key, value] : object) {
            bool valid = true;
            if (key == "colors") valid = parse_colors(value, colors);
            else if (key == "spacing") valid = parse_spacing(value, spacing);
            else if (key == "typography") valid = parse_typography(value, typography);
            if (!valid) return {std::nullopt, "invalid theme field: " + key};
        }
        result.colors = colors;
        result.spacing = spacing;
        result.typography = typography;
        return {result, {}};
    } catch (const std::exception&) {
        return {std::nullopt, "invalid theme value"};
    }
}

} // namespace cx::gpui
