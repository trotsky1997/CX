// SPDX-License-Identifier: Apache-2.0
#pragma once
#ifndef CX_REGEX_BUILDING_MODULE
#include <cstddef>
#endif

namespace cx {
enum class RegexErrorCode { invalid_pattern, unsupported_flag, pattern_limit, input_limit,
    capture_limit, match_limit, output_limit, invalid_range, invalid_regex, engine_error };
struct RegexError { RegexErrorCode code; std::size_t offset = 0; bool has_offset = false; };
struct RegexOptions {
    bool ignore_case = false;
    bool multiline = false;
    std::size_t max_pattern_bytes = 64u * 1024u;
    std::size_t max_input_bytes = 4u * 1024u * 1024u;
    std::size_t max_matches = 4096;
    std::size_t max_captures = 64;
    std::size_t max_output_bytes = 16u * 1024u * 1024u;
    bool dot_matches_newline = false;
};
} // namespace cx
