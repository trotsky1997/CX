// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cxfmt.hpp"

namespace cx::fmt::detail {
// The recognized suffix set is ASCII. Leave all other counted bytes
// untouched; never depend on the active process locale.
constexpr unsigned char fold_extension_ascii(unsigned char byte) noexcept {
    return byte >= 'A' && byte <= 'Z' ?
        static_cast<unsigned char>(byte + ('a' - 'A')) : byte;
}
constexpr bool extension_equal(std::string_view extension,
                               std::string_view lower) noexcept {
    if (extension.size() != lower.size()) return false;
    for (std::size_t i = 0; i < extension.size(); ++i)
        if (fold_extension_ascii(static_cast<unsigned char>(extension[i])) !=
            static_cast<unsigned char>(lower[i])) return false;
    return true;
}
inline std::optional<Language> language_for_extension(std::string_view extension) {
    // The existing uppercase .C special case precedes ASCII folding.
    if (extension == ".C") return Language::cpp;
    if (extension_equal(extension, ".c")) return Language::c;
    if (extension_equal(extension, ".cpp2") || extension_equal(extension, ".h2")) return Language::cpp2;
    if (extension_equal(extension, ".toml")) return Language::toml;
    if (extension_equal(extension, ".capnp")) return Language::capnp;
    if (extension_equal(extension, ".json")) return Language::json;
    if (extension_equal(extension, ".md") || extension_equal(extension, ".markdown")) return Language::markdown;
    constexpr std::string_view cpp_extensions[] = {
        ".cc", ".cpp", ".cxx", ".c++", ".h", ".hh", ".hpp", ".hxx", ".h++", ".cppm", ".ixx", ".mpp"};
    for (auto value : cpp_extensions)
        if (extension_equal(extension, value)) return Language::cpp;
    return std::nullopt;
}
} // namespace cx::fmt::detail
