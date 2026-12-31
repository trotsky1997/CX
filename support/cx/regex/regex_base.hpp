// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "regex_types.hpp"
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

