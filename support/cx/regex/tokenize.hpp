// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/regex/regex_base.hpp>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace cx {

struct TokenPattern {
    std::string_view name;
    std::string_view pattern;
    RegexOptions options{};
};

struct TokenizeLimits {
    std::size_t max_patterns = 64;
    std::size_t max_tokens = 4096;
    std::size_t max_input_bytes = 4u * 1024u * 1024u;
    std::size_t max_match_attempts = 1000000;
};

enum class TokenizeErrorCode {
    empty_patterns, pattern_limit, invalid_name, duplicate_name, compile_error,
    input_limit, token_limit, attempt_limit, no_match, zero_length, regex_error
};

struct TokenizeError {
    TokenizeErrorCode code;
    std::size_t offset = 0;
    std::size_t pattern_index = 0;
    bool has_pattern_index = false;
    RegexError regex_error{RegexErrorCode::invalid_pattern};
};

// All ranges are half-open byte offsets into the original input. Groups retain
// the RegexMatch ordering, including unmatched groups. No input is borrowed.
struct RegexToken {
    std::string name;
    std::size_t pattern_index = 0;
    RegexCapture whole;
    std::vector<RegexCapture> groups;
};

using TokenList = std::vector<RegexToken>;
using TokenizeResult = std::variant<TokenList, TokenizeError>;

class RegexTokenizer {
public:
    ~RegexTokenizer() = default;
    RegexTokenizer(RegexTokenizer&&) noexcept = default;
    RegexTokenizer& operator=(RegexTokenizer&&) noexcept = default;
    RegexTokenizer(const RegexTokenizer&) = delete;
    RegexTokenizer& operator=(const RegexTokenizer&) = delete;

    // Names must be nonempty and unique. Patterns and names are copied or
    // compiled during this call; the caller may then release their storage.
    static std::variant<RegexTokenizer, TokenizeError> compile(
        std::span<const TokenPattern> patterns, TokenizeLimits limits = {});

    // At each offset, select the longest nonempty full match of a prefix of
    // the remaining input. Equal lengths favor the earliest pattern. Anchors
    // and boundaries are evaluated against each candidate prefix. If only
    // empty matches exist, report zero_length. Errors return no partial list.
    TokenizeResult tokenize(std::string_view input) const;

private:
    struct Entry {
        std::string name;
        Regex regex;
    };
    explicit RegexTokenizer(std::vector<Entry> entries, TokenizeLimits limits)
        : entries_(std::move(entries)), limits_(limits) {}

    std::vector<Entry> entries_;
    TokenizeLimits limits_;
};

} // namespace cx
