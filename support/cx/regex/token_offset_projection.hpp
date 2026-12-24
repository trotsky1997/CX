// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/regex/tokenize.hpp>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace cx {

enum class EmptyTokenPolicy { keep, skip, reject };

enum class TokenOffsetErrorCode {
    invalid_utf8, invalid_range, invalid_utf8_boundary, unordered_tokens,
    empty_token, tokenize_error
};

struct TokenOffsetError {
    TokenOffsetErrorCode code;
    std::optional<std::size_t> token_index;
    std::optional<std::size_t> capture_index;
    std::optional<std::size_t> byte_offset;
    std::optional<TokenizeError> tokenizer_error;
};

struct TokenByteRange {
    std::size_t begin = 0;
    std::size_t end = 0;
    [[nodiscard]] std::size_t size() const noexcept { return end - begin; }
    [[nodiscard]] bool empty() const noexcept { return begin == end; }
};

// Capture offsets remain relative to the original source. Unmatched groups
// retain their original RegexCapture representation.
struct OffsetToken {
    std::size_t source_index = 0;
    RegexToken token;
};

// Owns the source and token metadata. Views and references remain valid until
// this object is moved, assigned to, or destroyed.
class TokenOffsetProjection {
    std::string source_;
    std::vector<OffsetToken> tokens_;
    std::vector<TokenByteRange> gaps_;

    TokenOffsetProjection(std::string source, std::vector<OffsetToken> tokens,
                          std::vector<TokenByteRange> gaps);
public:
    TokenOffsetProjection() = default;

    // Gaps include nonempty leading, internal and trailing intervals. Skipped
    // empty tokens do not contribute to the gap partition.
    [[nodiscard]] static std::expected<TokenOffsetProjection, TokenOffsetError> project(
        std::string_view source, std::span<const RegexToken> tokens,
        EmptyTokenPolicy policy = EmptyTokenPolicy::keep);

    // Propagates tokenizer failures, including its zero_length policy.
    [[nodiscard]] static std::expected<TokenOffsetProjection, TokenOffsetError> tokenize(
        const RegexTokenizer& tokenizer, std::string_view source,
        EmptyTokenPolicy policy = EmptyTokenPolicy::keep);

    [[nodiscard]] std::string_view source() const & noexcept { return source_; }
    std::string_view source() const && = delete;
    [[nodiscard]] const std::vector<OffsetToken>& tokens() const & noexcept { return tokens_; }
    const std::vector<OffsetToken>& tokens() const && = delete;
    [[nodiscard]] const std::vector<TokenByteRange>& gaps() const & noexcept { return gaps_; }
    const std::vector<TokenByteRange>& gaps() const && = delete;

    // Returns nullopt for an invalid range, an invalid index, or an unmatched
    // capture. Slot zero denotes the whole token and slot 1 is groups[0].
    [[nodiscard]] std::optional<std::string_view> text(TokenByteRange range) const & noexcept;
    std::optional<std::string_view> text(TokenByteRange) const && = delete;
    [[nodiscard]] std::optional<std::string_view> token_text(std::size_t index) const & noexcept;
    std::optional<std::string_view> token_text(std::size_t) const && = delete;
    [[nodiscard]] std::optional<std::string_view> capture_text(
        std::size_t token_index, std::size_t capture_index) const & noexcept;
    std::optional<std::string_view> capture_text(std::size_t, std::size_t) const && = delete;
};

} // namespace cx
