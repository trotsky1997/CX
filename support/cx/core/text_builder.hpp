#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "owned_text.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace cx {

enum class TextBuilderError : std::uint8_t {
    output_limit,
    invalid_scalar,
};

// Bounded owning UTF-8 builder. Every operation that can exceed the byte limit
// checks its complete output size before modifying the stored content.
class TextBuilder {
    std::string utf8_;
    std::size_t max_bytes_;

    [[nodiscard]] bool fits(std::size_t additional) const noexcept {
        return additional <= max_bytes_ - utf8_.size();
    }

    [[nodiscard]] static constexpr std::size_t encoded_size(char32_t scalar) noexcept {
        if (scalar <= 0x7Fu) return 1;
        if (scalar <= 0x7FFu) return 2;
        if (scalar <= 0xFFFFu) return 3;
        return 4;
    }

    static void encode(char32_t scalar, char *out) noexcept {
        if (scalar <= 0x7Fu) {
            out[0] = static_cast<char>(scalar);
        } else if (scalar <= 0x7FFu) {
            out[0] = static_cast<char>(0xC0u | (scalar >> 6));
            out[1] = static_cast<char>(0x80u | (scalar & 0x3Fu));
        } else if (scalar <= 0xFFFFu) {
            out[0] = static_cast<char>(0xE0u | (scalar >> 12));
            out[1] = static_cast<char>(0x80u | ((scalar >> 6) & 0x3Fu));
            out[2] = static_cast<char>(0x80u | (scalar & 0x3Fu));
        } else {
            out[0] = static_cast<char>(0xF0u | (scalar >> 18));
            out[1] = static_cast<char>(0x80u | ((scalar >> 12) & 0x3Fu));
            out[2] = static_cast<char>(0x80u | ((scalar >> 6) & 0x3Fu));
            out[3] = static_cast<char>(0x80u | (scalar & 0x3Fu));
        }
    }

    [[nodiscard]] static constexpr bool valid_scalar(char32_t scalar) noexcept {
        return scalar <= 0x10FFFFu && !(scalar >= 0xD800u && scalar <= 0xDFFFu);
    }

  public:
    explicit TextBuilder(std::size_t max_bytes) : max_bytes_(max_bytes) {
        utf8_.reserve(max_bytes < 64 ? max_bytes : 64);
    }

    [[nodiscard]] std::size_t byte_size() const noexcept { return utf8_.size(); }
    [[nodiscard]] std::size_t max_bytes() const noexcept { return max_bytes_; }
    [[nodiscard]] bool empty() const noexcept { return utf8_.empty(); }

    [[nodiscard]] Result<void, TextBuilderError> append(TextView text) {
        const auto bytes = text.utf8();
        if (!fits(bytes.size()))
            return std::unexpected(TextBuilderError::output_limit);
        utf8_.append(bytes);
        return {};
    }

    [[nodiscard]] Result<void, TextBuilderError> append(char32_t scalar) {
        if (!valid_scalar(scalar))
            return std::unexpected(TextBuilderError::invalid_scalar);
        const std::size_t count = encoded_size(scalar);
        if (!fits(count))
            return std::unexpected(TextBuilderError::output_limit);
        char encoded[4];
        encode(scalar, encoded);
        utf8_.append(encoded, count);
        return {};
    }

    [[nodiscard]] Result<void, TextBuilderError> append_repeat(char32_t scalar,
                                                               std::size_t count) {
        if (!valid_scalar(scalar))
            return std::unexpected(TextBuilderError::invalid_scalar);
        const std::size_t width = encoded_size(scalar);
        if (count > (max_bytes_ - utf8_.size()) / width)
            return std::unexpected(TextBuilderError::output_limit);
        char encoded[4];
        encode(scalar, encoded);
        for (std::size_t i = 0; i < count; ++i)
            utf8_.append(encoded, width);
        return {};
    }

    // Append an entire validated UTF-8 fragment count times. Check the
    // complete byte budget before changing the builder; empty repeats are
    // no-ops even for very large counts.
    [[nodiscard]] Result<void, TextBuilderError> append_repeat(TextView text,
                                                               std::size_t count) {
        const auto bytes = text.utf8();
        if (bytes.empty() || count == 0) return {};
        if (count > (max_bytes_ - utf8_.size()) / bytes.size())
            return std::unexpected(TextBuilderError::output_limit);
        for (std::size_t i = 0; i < count; ++i)
            utf8_.append(bytes);
        return {};
    }

    // Append a separator-joined sequence in one bounded operation. Empty input
    // appends nothing; empty elements and separators are preserved.
    [[nodiscard]] Result<void, TextBuilderError>
    append_join(std::span<const TextView> items, TextView separator) {
        std::size_t required = 0;
        for (const auto item : items) {
            if (item.byte_size() > max_bytes_ - utf8_.size() - required)
                return std::unexpected(TextBuilderError::output_limit);
            required += item.byte_size();
        }
        if (items.size() > 1) {
            const std::size_t separators = items.size() - 1;
            if (separator.byte_size() != 0 &&
                separators > (max_bytes_ - utf8_.size() - required) / separator.byte_size())
                return std::unexpected(TextBuilderError::output_limit);
            required += separators * separator.byte_size();
        }
        if (!fits(required))
            return std::unexpected(TextBuilderError::output_limit);

        for (std::size_t i = 0; i < items.size(); ++i) {
            if (i != 0) utf8_.append(separator.utf8());
            utf8_.append(items[i].utf8());
        }
        return {};
    }

    [[nodiscard]] Result<Text, TextBuilderError> finish() const {
        return Text::from_utf8(std::string_view(utf8_)).transform_error(
            [](const TextError &) { return TextBuilderError::invalid_scalar; });
    }

    // Transfers the completed text and leaves this builder empty and reusable.
    [[nodiscard]] Result<Text, TextBuilderError> take() {
        auto result = finish();
        if (result) utf8_.clear();
        return result;
    }
};

} // namespace cx
