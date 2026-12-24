// SPDX-License-Identifier: Apache-2.0
#pragma once

#ifndef CX_REGEX_BUILDING_MODULE
#include <cx/core/result.hpp>
#include <cx/core/text.hpp>
#include <cx/regex.hpp>
#include <cstddef>
#include <string>
#include <string_view>
#include <variant>
#include <vector>
#endif

namespace cx {

enum class ReplacementTemplateErrorCode {
    invalid_template,
    invalid_capture_reference,
    capture_out_of_range,
    unmatched_capture,
    invalid_match,
    input_limit,
    output_limit,
    capture_index_overflow,
};

struct ReplacementTemplateError {
    ReplacementTemplateErrorCode code;
    std::size_t offset = 0;
    bool has_offset = false;
    std::size_t capture_index = 0;
    bool has_capture_index = false;
};

enum class MissingCapturePolicy {
    empty,
    error,
};

// Preserve the original native consumer surface. Both frontends compile into
// the same owned parts; the compatibility surface only adapts result/error
// representation and argument ordering.
using UnmatchedCapturePolicy = MissingCapturePolicy;
enum class ReplacementErrorCode {
    invalid_reference, unknown_name, index_overflow, unmatched_capture,
    invalid_range, input_limit, output_limit,
};
struct ReplacementError {
    ReplacementErrorCode code = ReplacementErrorCode::invalid_reference;
    std::size_t offset = 0;
    std::size_t capture_index = 0;
    bool has_capture_index = false;
};
struct ReplacementOptions {
    std::size_t max_output_bytes = 16u * 1024u * 1024u;
    UnmatchedCapturePolicy unmatched = UnmatchedCapturePolicy::empty;
};

// A compiled replacement template for RegexMatch byte ranges. Capture index 0
// refers to the whole match; subsequent indices refer to groups. Supported
// forms are $$ (literal dollar), $& (whole match), $N, and ${N}. Named captures
// are not supported by RegexMatch and are therefore not accepted here.
class ReplacementTemplate {
public:
    ReplacementTemplate() = default;

    using ParseResult = std::variant<ReplacementTemplate, ReplacementError>;
    using ExpandResult = std::variant<std::string, ReplacementError>;
    [[nodiscard]] static ParseResult parse(TextView source);
    [[nodiscard]] static ParseResult parse(std::string_view source);
    [[nodiscard]] ExpandResult expand(TextView input, const RegexMatch& match,
                                      ReplacementOptions options = {}) const;
    [[nodiscard]] ExpandResult expand(std::string_view input, const RegexMatch& match,
                                      ReplacementOptions options = {}) const;

    [[nodiscard]] static Result<ReplacementTemplate, ReplacementTemplateError> compile(
        TextView source);

    [[nodiscard]] Result<std::string, ReplacementTemplateError> expand(
        const RegexMatch& match,
        std::string_view input,
        std::size_t max_output_bytes = 16u * 1024u * 1024u,
        MissingCapturePolicy missing = MissingCapturePolicy::empty) const;

private:
    enum class PartKind { literal, capture };
    struct Part {
        PartKind kind = PartKind::literal;
        std::string literal;
        std::size_t capture_index = 0;
        std::size_t source_offset = 0;
    };
    std::vector<Part> parts_;
};

using ReplacementSearchError = std::variant<RegexError, ReplacementTemplateError>;
// Replaces actual search results in the original input, preserving unmatched
// prefixes/tail and enforcing the Regex input, match, capture and output limits.
[[nodiscard]] Result<std::string, ReplacementSearchError> replace_template(
    const Regex& regex, TextView input, const ReplacementTemplate& replacement,
    std::size_t max_replacements = 0,
    MissingCapturePolicy missing = MissingCapturePolicy::empty);

} // namespace cx
