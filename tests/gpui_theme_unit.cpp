#include "../support/cx/gpui/theme.hpp"

#include <cassert>

int main() {
    using namespace cx::gpui;

    const Theme light = resolve_theme(Appearance::light);
    const Theme dark = resolve_theme(Appearance::dark);
    assert(light.appearance == Appearance::light);
    assert(dark.appearance == Appearance::dark);
    assert(light.colors.window.r != dark.colors.window.r);
    assert(light.spacing.md == 12.0F);
    assert(light.typography.body == 14.0F);

    ThemeOverrides overrides;
    overrides.colors = ThemeColors{{1, 2, 3, 255}, {4, 5, 6, 255}, {7, 8, 9, 255},
                                   {10, 11, 12, 255}, {13, 14, 15, 255},
                                   {16, 17, 18, 255}, {19, 20, 21, 255},
                                   {22, 23, 24, 255}};
    overrides.spacing = ThemeSpacing{1.0F, 2.0F, 3.0F, 4.0F, 5.0F};
    const Theme custom = resolve_theme(Appearance::dark, overrides);
    assert(custom.colors.window.r == 1);
    assert(custom.colors.error.b == 24);
    assert(custom.spacing.xl == 5.0F);
    assert(custom.typography.body == dark.typography.body);

    ThemeState theme_state(light);
    int notifications = 0;
    Color observed{};
    auto subscription = theme_state.subscribe([&](const Theme& theme) {
        ++notifications;
        observed = theme.colors.accent;
    });
    theme_state.set(custom);
    assert(notifications == 1);
    assert(observed.r == 13);
    assert(theme_state.get().appearance == Appearance::dark);
    subscription.reset();
    theme_state.set(light);
    assert(notifications == 1);

    return 0;
}
