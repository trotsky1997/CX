#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "unicode.hpp"

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace cx {

// This deliberately small grapheme implementation supports the following
// Unicode behaviors: combining marks in the ranges below, variation selectors,
// emoji modifiers, pairs of regional indicators, emoji ZWJ sequences, and CRLF.
// It is not a complete implementation of Unicode Standard Annex #29. In
// particular, prepend, spacing marks, Hangul syllable rules, and Indic conjunct
// rules are outside this supported subset.
//
// Width is a terminal-cell estimate for GPUI-style layout: supported emoji
// sequences, regional-indicator flags, and the listed East Asian wide ranges
// have width two; combining-only clusters have width zero; other clusters have
// width one. CRLF has width zero. These rules are explicit and do not depend on
// locale or platform APIs.

enum class GraphemeErrorCode : std::uint8_t {
    out_of_range,
    invalid_boundary,
};

struct GraphemeError {
    GraphemeErrorCode kind;
    std::size_t byte_offset;
    constexpr bool operator==(const GraphemeError &) const noexcept = default;
};

struct GraphemeCluster {
    std::size_t byte_start;
    std::size_t byte_end;
    std::uint8_t width;
    constexpr bool operator==(const GraphemeCluster &) const noexcept = default;
};

namespace grapheme_detail {

[[nodiscard]] constexpr bool in(char32_t cp, char32_t first, char32_t last) noexcept {
    return cp >= first && cp <= last;
}

[[nodiscard]] constexpr bool combining(char32_t cp) noexcept {
    return in(cp, 0x0300, 0x036F) || in(cp, 0x0483, 0x0489) ||
           in(cp, 0x0591, 0x05BD) || cp == 0x05BF || in(cp, 0x05C1, 0x05C2) ||
           in(cp, 0x05C4, 0x05C5) || cp == 0x05C7 || in(cp, 0x0610, 0x061A) ||
           in(cp, 0x064B, 0x065F) || cp == 0x0670 || in(cp, 0x06D6, 0x06ED) ||
           in(cp, 0x0711, 0x0711) || in(cp, 0x0730, 0x074A) ||
           in(cp, 0x07A6, 0x07B0) || in(cp, 0x07EB, 0x07F3) ||
           in(cp, 0x0816, 0x082D) || in(cp, 0x0859, 0x085B) ||
           in(cp, 0x08D3, 0x0902) || in(cp, 0x093A, 0x093C) ||
           in(cp, 0x0941, 0x0948) || cp == 0x094D || in(cp, 0x0951, 0x0957) ||
           in(cp, 0x0962, 0x0963) || in(cp, 0x1AB0, 0x1AFF) ||
           in(cp, 0x1DC0, 0x1DFF) || in(cp, 0x20D0, 0x20FF) ||
           in(cp, 0xFE20, 0xFE2F) || in(cp, 0xE0100, 0xE01EF);
}

[[nodiscard]] constexpr bool variation_selector(char32_t cp) noexcept {
    return in(cp, 0xFE00, 0xFE0F) || in(cp, 0xE0100, 0xE01EF);
}
[[nodiscard]] constexpr bool modifier(char32_t cp) noexcept { return in(cp, 0x1F3FB, 0x1F3FF); }
[[nodiscard]] constexpr bool regional_indicator(char32_t cp) noexcept { return in(cp, 0x1F1E6, 0x1F1FF); }
[[nodiscard]] constexpr bool extender(char32_t cp) noexcept {
    return combining(cp) || variation_selector(cp) || modifier(cp);
}

[[nodiscard]] constexpr bool wide(char32_t cp) noexcept {
    return in(cp, 0x1100, 0x115F) || cp == 0x2329 || cp == 0x232A ||
           in(cp, 0x2E80, 0xA4CF) || in(cp, 0xAC00, 0xD7A3) ||
           in(cp, 0xF900, 0xFAFF) || in(cp, 0xFE10, 0xFE19) ||
           in(cp, 0xFE30, 0xFE6F) || in(cp, 0xFF00, 0xFF60) ||
           in(cp, 0xFFE0, 0xFFE6) || in(cp, 0x1F000, 0x1FAFF) ||
           in(cp, 0x20000, 0x3FFFD);
}

[[nodiscard]] constexpr UnicodeScalar scalar(std::string_view bytes, std::size_t at) noexcept {
    return unicode_detail::decode(bytes, at);
}

// Finds one cluster beginning at a known scalar boundary. Input bytes are
// bounded by TextView and already validated UTF-8.
[[nodiscard]] constexpr GraphemeCluster cluster_from(std::string_view bytes, std::size_t start) noexcept {
    const auto first = scalar(bytes, start);
    std::size_t end = start + first.byte_size;
    bool emoji_sequence = regional_indicator(first.value) || wide(first.value);
    bool has_base = !extender(first.value) && first.value != U'\r' && first.value != U'\n';
    bool joined = false;

    if (first.value == U'\r' && end < bytes.size()) {
        const auto next = scalar(bytes, end);
        if (next.value == U'\n')
            return {start, end + next.byte_size, 0};
    }

    if (first.value == U'\r' || first.value == U'\n') return {start, end, 0};

    if (regional_indicator(first.value) && end < bytes.size()) {
        const auto next = scalar(bytes, end);
        if (regional_indicator(next.value))
            end += next.byte_size;
    }

    while (end < bytes.size()) {
        const auto next = scalar(bytes, end);
        if (extender(next.value)) {
            if (next.value == 0xFE0F && has_base) emoji_sequence = true;
            end += next.byte_size;
            continue;
        }
        if (next.value == 0x200D && end + next.byte_size < bytes.size()) {
            const auto after_joiner = scalar(bytes, end + next.byte_size);
            if (after_joiner.value == U'\r' || after_joiner.value == U'\n') break;
            // A ZWJ binds the following scalar to the current cluster. Extend
            // through any marks on that scalar in the next iterations.
            end += next.byte_size + after_joiner.byte_size;
            joined = true;
            emoji_sequence = emoji_sequence || wide(after_joiner.value);
            has_base = true;
            continue;
        }
        break;
    }

    const auto width = static_cast<std::uint8_t>(!has_base ? 0 : (emoji_sequence || joined ? 2 : 1));
    return {start, end, width};
}

[[nodiscard]] constexpr bool is_boundary(std::string_view bytes, std::size_t offset) noexcept {
    if (offset == 0 || offset == bytes.size()) return true;
    if (offset > bytes.size()) return false;
    return static_cast<unsigned char>(bytes[offset]) < 0x80u ||
           static_cast<unsigned char>(bytes[offset]) >= 0xC0u;
}

} // namespace grapheme_detail

// Return the next cluster's byte end. offset must be a grapheme boundary;
// the end-of-text boundary returns itself.
[[nodiscard]] constexpr Result<std::size_t, GraphemeError>
grapheme_next_boundary(TextView text, std::size_t offset) noexcept {
    const auto bytes = text.utf8();
    if (offset > bytes.size())
        return std::unexpected(GraphemeError{GraphemeErrorCode::out_of_range, bytes.size()});
    if (!grapheme_detail::is_boundary(bytes, offset))
        return std::unexpected(GraphemeError{GraphemeErrorCode::invalid_boundary, offset});
    std::size_t at = 0;
    while (at < offset) at = grapheme_detail::cluster_from(bytes, at).byte_end;
    if (at != offset)
        return std::unexpected(GraphemeError{GraphemeErrorCode::invalid_boundary, offset});
    if (offset == bytes.size()) return offset;
    return grapheme_detail::cluster_from(bytes, offset).byte_end;
}

// Return the preceding cluster's byte start. offset must be a grapheme
// boundary; the beginning-of-text boundary returns itself.
[[nodiscard]] constexpr Result<std::size_t, GraphemeError>
grapheme_previous_boundary(TextView text, std::size_t offset) noexcept {
    const auto bytes = text.utf8();
    if (offset > bytes.size())
        return std::unexpected(GraphemeError{GraphemeErrorCode::out_of_range, bytes.size()});
    if (!grapheme_detail::is_boundary(bytes, offset))
        return std::unexpected(GraphemeError{GraphemeErrorCode::invalid_boundary, offset});
    std::size_t at = 0, previous = 0;
    while (at < offset) {
        previous = at;
        at = grapheme_detail::cluster_from(bytes, at).byte_end;
    }
    if (at != offset)
        return std::unexpected(GraphemeError{GraphemeErrorCode::invalid_boundary, offset});
    return previous;
}

// Describe the cluster starting at offset. End-of-text is out of range.
[[nodiscard]] constexpr Result<GraphemeCluster, GraphemeError>
grapheme_at(TextView text, std::size_t offset) noexcept {
    const auto bytes = text.utf8();
    if (offset >= bytes.size())
        return std::unexpected(GraphemeError{GraphemeErrorCode::out_of_range, bytes.size()});
    if (!grapheme_detail::is_boundary(bytes, offset))
        return std::unexpected(GraphemeError{GraphemeErrorCode::invalid_boundary, offset});
    std::size_t at = 0;
    while (at < offset) at = grapheme_detail::cluster_from(bytes, at).byte_end;
    if (at != offset)
        return std::unexpected(GraphemeError{GraphemeErrorCode::invalid_boundary, offset});
    return grapheme_detail::cluster_from(bytes, offset);
}

} // namespace cx
