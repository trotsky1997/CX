#pragma once

#include "asset_pack.hpp"
#include "theme.hpp"

#include <optional>
#include <string>
#include <string_view>

namespace cx::gpui {

// A successful load owns a complete Theme. On failure, error owns its text and
// theme is empty. Loading reads only the named text asset in the supplied pack.
struct AssetThemeResult {
    std::optional<Theme> theme;
    std::string error;

    [[nodiscard]] explicit operator bool() const noexcept { return theme.has_value(); }
};

// Loads a JSON object with optional `appearance` ("light" or "dark") and
// optional `colors`, `spacing`, and `typography` objects. Token fields use the
// corresponding ThemeColors/ThemeSpacing/ThemeTypography member names. Colors
// are #RRGGBB or #RRGGBBAA strings. Numeric overrides must be finite and within
// [0, 256] for spacing and [1, 256] for typography. Omitted tokens retain the
// selected appearance's built-in values. Unknown keys and malformed values fail.
[[nodiscard]] AssetThemeResult load_theme(const AssetPack& pack,
                                          std::string_view asset_name = "theme.json");

} // namespace cx::gpui
