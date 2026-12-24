// SPDX-License-Identifier: Apache-2.0
#include <cx/regex/token_offset_projection.hpp>

#include <utility>

namespace cx {
namespace {

bool continuation(unsigned char c) noexcept {
    return (c & 0xc0u) == 0x80u;
}

// Reject overlong encodings, surrogate code points and values above U+10FFFF.
std::optional<std::size_t> invalid_utf8(std::string_view s) noexcept {
    std::size_t i = 0;
    while (i < s.size()) {
        const auto lead = static_cast<unsigned char>(s[i]);
        if (lead < 0x80u) { ++i; continue; }
        std::size_t n = 0;
        if (lead >= 0xc2u && lead <= 0xdfu) n = 2;
        else if (lead >= 0xe0u && lead <= 0xefu) n = 3;
        else if (lead >= 0xf0u && lead <= 0xf4u) n = 4;
        else return i;
        if (s.size() - i < n) return i;
        const auto second = static_cast<unsigned char>(s[i + 1]);
        if ((lead == 0xe0u && second < 0xa0u) ||
            (lead == 0xedu && second >= 0xa0u) ||
            (lead == 0xf0u && second < 0x90u) ||
            (lead == 0xf4u && second >= 0x90u)) return i;
        for (std::size_t j = 1; j < n; ++j)
            if (!continuation(static_cast<unsigned char>(s[i + j]))) return i + j;
        i += n;
    }
    return std::nullopt;
}

bool boundary(std::string_view s, std::size_t pos) noexcept {
    return pos <= s.size() &&
        (pos == s.size() || !continuation(static_cast<unsigned char>(s[pos])));
}

TokenOffsetError error(TokenOffsetErrorCode code,
                       std::optional<std::size_t> token = {},
                       std::optional<std::size_t> capture = {},
                       std::optional<std::size_t> offset = {}) {
    return {code, token, capture, offset, {}};
}

std::optional<TokenOffsetError> validate_capture(std::string_view source,
        RegexCapture capture, std::size_t token, std::size_t slot) {
    if (!capture.matched) return std::nullopt;
    if (capture.begin > capture.end || capture.end > source.size())
        return error(TokenOffsetErrorCode::invalid_range, token, slot, capture.begin);
    if (!boundary(source, capture.begin))
        return error(TokenOffsetErrorCode::invalid_utf8_boundary, token, slot, capture.begin);
    if (!boundary(source, capture.end))
        return error(TokenOffsetErrorCode::invalid_utf8_boundary, token, slot, capture.end);
    return std::nullopt;
}

} // namespace

TokenOffsetProjection::TokenOffsetProjection(std::string source,
    std::vector<OffsetToken> tokens, std::vector<TokenByteRange> gaps)
    : source_(std::move(source)), tokens_(std::move(tokens)), gaps_(std::move(gaps)) {}

std::expected<TokenOffsetProjection, TokenOffsetError> TokenOffsetProjection::project(
    std::string_view source, std::span<const RegexToken> tokens, EmptyTokenPolicy policy) {
    if (auto pos = invalid_utf8(source))
        return std::unexpected(error(TokenOffsetErrorCode::invalid_utf8, {}, {}, pos));

    std::vector<OffsetToken> projected;
    std::vector<TokenByteRange> gaps;
    std::size_t previous_end = 0;
    std::size_t covered_end = 0;
    for (std::size_t i = 0; i < tokens.size(); ++i) {
        const auto& token = tokens[i];
        const auto whole = token.whole;
        if (!whole.matched)
            return std::unexpected(error(TokenOffsetErrorCode::invalid_range, i, 0));
        if (auto e = validate_capture(source, whole, i, 0)) return std::unexpected(*e);
        if (whole.begin < previous_end)
            return std::unexpected(error(TokenOffsetErrorCode::unordered_tokens, i, 0, whole.begin));
        previous_end = whole.end;
        for (std::size_t j = 0; j < token.groups.size(); ++j) {
            if (auto e = validate_capture(source, token.groups[j], i, j + 1))
                return std::unexpected(*e);
            const auto group = token.groups[j];
            if (group.matched && (group.begin < whole.begin || group.end > whole.end))
                return std::unexpected(error(TokenOffsetErrorCode::invalid_range, i, j + 1, group.begin));
        }
        if (whole.begin == whole.end) {
            if (policy == EmptyTokenPolicy::reject)
                return std::unexpected(error(TokenOffsetErrorCode::empty_token, i, 0, whole.begin));
            if (policy == EmptyTokenPolicy::skip) continue;
        }
        if (covered_end < whole.begin) gaps.push_back({covered_end, whole.begin});
        covered_end = whole.end;
        projected.push_back({i, token});
    }
    if (covered_end < source.size()) gaps.push_back({covered_end, source.size()});
    return TokenOffsetProjection(std::string(source), std::move(projected), std::move(gaps));
}

std::expected<TokenOffsetProjection, TokenOffsetError> TokenOffsetProjection::tokenize(
    const RegexTokenizer& tokenizer, std::string_view source, EmptyTokenPolicy policy) {
    if (auto pos = invalid_utf8(source))
        return std::unexpected(error(TokenOffsetErrorCode::invalid_utf8, {}, {}, pos));
    auto result = tokenizer.tokenize(source);
    if (const auto* e = std::get_if<TokenizeError>(&result)) {
        auto failure = error(TokenOffsetErrorCode::tokenize_error, {}, {}, e->offset);
        failure.tokenizer_error = *e;
        return std::unexpected(failure);
    }
    return project(source, std::get<TokenList>(result), policy);
}

std::optional<std::string_view> TokenOffsetProjection::text(TokenByteRange range) const & noexcept {
    if (range.begin > range.end || !boundary(source_, range.begin) || !boundary(source_, range.end))
        return std::nullopt;
    return std::string_view(source_).substr(range.begin, range.size());
}

std::optional<std::string_view> TokenOffsetProjection::token_text(std::size_t index) const & noexcept {
    if (index >= tokens_.size()) return std::nullopt;
    const auto whole = tokens_[index].token.whole;
    return text({whole.begin, whole.end});
}

std::optional<std::string_view> TokenOffsetProjection::capture_text(
    std::size_t token_index, std::size_t capture_index) const & noexcept {
    if (token_index >= tokens_.size()) return std::nullopt;
    const auto& token = tokens_[token_index].token;
    RegexCapture capture;
    if (capture_index == 0) capture = token.whole;
    else {
        if (capture_index > token.groups.size()) return std::nullopt;
        capture = token.groups[capture_index - 1];
    }
    if (!capture.matched) return std::nullopt;
    return text({capture.begin, capture.end});
}

} // namespace cx
