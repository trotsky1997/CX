#pragma once

#include "geometry.hpp"
#include "state.hpp"

#include <cstdint>
#include <optional>
#include <utility>

namespace cx::gpui {

enum class Appearance : std::uint8_t { light, dark };

// Semantic colors are intentionally independent of platform or system themes.
struct ThemeColors {
    Color window;
    Color surface;
    Color text;
    Color muted;
    Color accent;
    Color focus;
    Color disabled;
    Color error;
};

struct ThemeSpacing {
    float xs;
    float sm;
    float md;
    float lg;
    float xl;
};

struct ThemeTypography {
    float caption;
    float body;
    float heading;
    float title;
};

struct Theme {
    Appearance appearance;
    ThemeColors colors;
    ThemeSpacing spacing;
    ThemeTypography typography;

    [[nodiscard]] static constexpr Theme light() noexcept {
        return {Appearance::light,
                {{250, 250, 252, 255}, {255, 255, 255, 255}, {28, 31, 38, 255},
                 {105, 111, 122, 255}, {45, 103, 218, 255}, {28, 119, 232, 255},
                 {173, 178, 187, 255}, {190, 48, 55, 255}},
                {4.0F, 8.0F, 12.0F, 20.0F, 32.0F},
                {12.0F, 14.0F, 20.0F, 28.0F}};
    }

    [[nodiscard]] static constexpr Theme dark() noexcept {
        return {Appearance::dark,
                {{24, 26, 31, 255}, {34, 37, 44, 255}, {237, 239, 243, 255},
                 {160, 166, 177, 255}, {111, 159, 255, 255}, {130, 178, 255, 255},
                 {100, 105, 115, 255}, {255, 112, 117, 255}},
                {4.0F, 8.0F, 12.0F, 20.0F, 32.0F},
                {12.0F, 14.0F, 20.0F, 28.0F}};
    }
};

// Each optional field overrides only its corresponding built-in token.
struct ThemeOverrides {
    std::optional<ThemeColors> colors;
    std::optional<ThemeSpacing> spacing;
    std::optional<ThemeTypography> typography;
};

[[nodiscard]] inline Theme resolve_theme(Appearance appearance,
                                         const ThemeOverrides& overrides = {}) noexcept {
    Theme result = appearance == Appearance::dark ? Theme::dark() : Theme::light();
    if (overrides.colors) result.colors = *overrides.colors;
    if (overrides.spacing) result.spacing = *overrides.spacing;
    if (overrides.typography) result.typography = *overrides.typography;
    return result;
}

// The State object owns notification identity. Subscribers remain attached when
// themes are replaced, and receive the committed value on every set operation.
class ThemeState {
public:
    explicit ThemeState(Theme initial) : state_(std::move(initial)) {}
    ThemeState(const ThemeState&) = delete;
    ThemeState& operator=(const ThemeState&) = delete;
    ThemeState(ThemeState&&) = delete;
    ThemeState& operator=(ThemeState&&) = delete;

    [[nodiscard]] const Theme& get() const noexcept { return state_.get(); }
    void set(Theme theme) { state_.set(std::move(theme)); }

    Subscription subscribe(std::function<void(const Theme&)> callback) {
        return state_.subscribe(std::move(callback));
    }

private:
    State<Theme> state_;
};

} // namespace cx::gpui
