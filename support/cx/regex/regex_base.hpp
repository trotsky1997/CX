// SPDX-License-Identifier: Apache-2.0
#pragma once
#ifndef CX_REGEX_BUILDING_MODULE
#include <cx/core/text.hpp>
#include <cx/core/result.hpp>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#endif
namespace cx {
enum class RegexErrorCode { invalid_pattern, unsupported_flag, pattern_limit, input_limit,
    capture_limit, match_limit, output_limit, invalid_range, invalid_regex, engine_error, cancelled };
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
struct RegexCapture { std::size_t begin = 0, end = 0; bool matched = false; };
struct RegexMatch { RegexCapture whole; std::vector<RegexCapture> groups; };
class Regex {
public:
    ~Regex();
    Regex(Regex&&) noexcept;
    Regex& operator=(Regex&&) noexcept;
    Regex(const Regex&) = delete;
    Regex& operator=(const Regex&) = delete;
    static Result<Regex, RegexError> compile(TextView pattern, RegexOptions options = {});
    const RegexOptions& options() const noexcept;
    Result<std::optional<RegexMatch>, RegexError> full_match(TextView input) const;
    Result<std::optional<RegexMatch>, RegexError> search(TextView input, std::size_t start = 0) const;
    Result<std::vector<RegexMatch>, RegexError> find_all(TextView input) const;
    Result<std::vector<std::string>, RegexError> split(TextView input, std::size_t max_parts = 0) const;
    Result<std::string, RegexError> replace(TextView input, TextView replacement,
                                           std::size_t max_replacements = 0) const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    explicit Regex(std::unique_ptr<Impl>) noexcept;
};
} // namespace cx

