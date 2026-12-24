// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/gpui/asset_theme.hpp>
#include <cx/gpui/scene.hpp>
#include <algorithm>
#include <string>
#include <string_view>

namespace cx::gpui::examples {
inline constexpr std::string_view native_resource_title = "Native GPUI Resources";
inline constexpr std::string_view native_resource_status = "AssetTheme tokens loaded from local resources";

[[nodiscard]] inline Scene native_resource_scene(const Theme& theme, Size size) {
    Scene scene(24);
    const float inset=theme.spacing.lg;
    (void)scene.rect({{0,0,size.width,size.height},theme.colors.window});
    (void)scene.rect({{inset,inset,theme.spacing.sm,std::max(0.0F,size.height-2*inset)},
        theme.colors.accent,theme.spacing.xs});
    (void)scene.text({{2*inset,2*inset},std::string(native_resource_title),theme.colors.text,theme.typography.title});
    (void)scene.text({{2*inset,2*inset+theme.typography.title+theme.spacing.lg},
        std::string(native_resource_status),theme.colors.accent,theme.typography.body});
    return scene;
}
} // namespace cx::gpui::examples
