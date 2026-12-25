// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/regex.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx {

// ECMAScript regex wrapper that translates (?<name>...) captures to ordinary
// numbered captures. Named captures retain their position in RegexMatch::groups.
class NamedRegex {
public:
    ~NamedRegex() = default;
    NamedRegex(NamedRegex&&) noexcept = default;
    NamedRegex& operator=(NamedRegex&&) noexcept = default;
    NamedRegex(const NamedRegex&) = delete;
    NamedRegex& operator=(const NamedRegex&) = delete;

    static Result<NamedRegex, RegexError> compile(TextView pattern, RegexOptions options = {});

    // Search and callback APIs consume the numbered pattern; this object owns it.
    const Regex& positional() const noexcept { return regex_; }
    const RegexOptions& options() const noexcept { return regex_.options(); }
    Result<std::optional<RegexMatch>, RegexError> full_match(TextView input) const {
        return regex_.full_match(input);
    }
    Result<std::optional<RegexMatch>, RegexError> search(TextView input,
                                                         std::size_t start = 0) const {
        return regex_.search(input, start);
    }
    Result<std::vector<RegexMatch>, RegexError> find_all(TextView input) const {
        return regex_.find_all(input);
    }

    Result<std::vector<std::string>,RegexError> split(TextView input, std::size_t max_parts=0) const {
        return regex_.split(input,max_parts);
    }
    Result<std::string,RegexError> replace(TextView input,TextView replacement,
                                          std::size_t max_replacements=0) const;

    // Returns the participating capture, or nullopt for an unknown name or an
    // optional named group that did not participate.
    std::optional<RegexCapture> capture(const RegexMatch& match,
                                        std::string_view name) const noexcept;
    std::optional<std::size_t> group_index(std::string_view name) const noexcept;

private:
    struct NameIndex { std::string name; std::size_t group; };
    NamedRegex(Regex regex, std::vector<NameIndex> names)
        : regex_(std::move(regex)), names_(std::move(names)) {}

    Regex regex_;
    std::vector<NameIndex> names_;
};

} // namespace cx
