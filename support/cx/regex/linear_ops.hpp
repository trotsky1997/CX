// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/regex/linear.hpp>

#include <cstddef>
#include <expected>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace cx {

enum class LinearRegexOpsErrorCode { engine_error, match_limit, output_limit, cancelled };

struct LinearRegexOpsError {
    LinearRegexOpsErrorCode code;
    std::size_t offset = 0;
    // Present for engine_error and for cancellation reported by the engine.
    std::optional<LinearRegexError> engine_error;
};

struct LinearRegexOpsOptions {
    std::size_t max_matches = 4096;
    // Maximum number of matches or parts for find_all and split respectively
    // is governed by max_matches. For split and replace this also limits the
    // total number of bytes in the returned strings.
    std::size_t max_output_bytes = 16u * 1024u * 1024u;
};

struct LinearRegexReplacement {
    // All bytes are literal, including '$' and backslashes.
    std::string_view literal;
    // Append the whole matched byte range after literal when enabled.
    bool append_whole_match = false;
};

// Searches the original input using absolute byte offsets. Matches do not
// overlap. After an empty match, the next search starts one byte later; an
// empty match at the end is included once. UTF-8 code points may be split.
// The engine's step limit applies separately to each search. A further match
// beyond max_matches returns an error, including when max_matches is zero.
[[nodiscard]] std::expected<std::vector<LinearRegexMatch>, LinearRegexOpsError>
linear_regex_find_all(const LinearRegex& regex, std::string_view input,
                      LinearRegexOpsOptions options = {}, std::stop_token stop = {});

// Delimiters are discarded. Empty leading, trailing and intermediate parts
// are retained. The output byte limit counts the sum of all part sizes.
[[nodiscard]] std::expected<std::vector<std::string>, LinearRegexOpsError>
linear_regex_split(const LinearRegex& regex, std::string_view input,
                   LinearRegexOpsOptions options = {}, std::stop_token stop = {});

// Replace each match with literal bytes followed by the whole match if enabled.
// The output byte limit includes unchanged input. No capture syntax is supported.
[[nodiscard]] std::expected<std::string, LinearRegexOpsError>
linear_regex_replace(const LinearRegex& regex, std::string_view input,
                     LinearRegexReplacement replacement,
                     LinearRegexOpsOptions options = {}, std::stop_token stop = {});

} // namespace cx
