#pragma once
// SPDX-License-Identifier: Apache-2.0
#ifndef CX_CORE_BUILDING_MODULE

#include "text.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace cx {

[[nodiscard]] constexpr bool starts_with(TextView text, TextView prefix) noexcept {
    return text.utf8().starts_with(prefix.utf8());
}

[[nodiscard]] constexpr bool ends_with(TextView text, TextView suffix) noexcept {
    return text.utf8().ends_with(suffix.utf8());
}

// Returns the first matching byte offset. An empty needle matches at byte 0.
[[nodiscard]] constexpr std::optional<std::size_t> find(TextView text, TextView needle) noexcept {
    const auto source = text.utf8();
    const auto sought = needle.utf8();
    if (sought.empty()) return std::size_t{0};
    auto at = source.find(sought);
    while (at != std::string_view::npos) {
        auto piece = text.slice_bytes(at, sought.size());
        if (piece) return at;
        at = source.find(sought, at + 1);
    }
    return std::nullopt;
}

[[nodiscard]] constexpr bool contains(TextView text, TextView needle) noexcept {
    return find(text, needle).has_value();
}

[[nodiscard]] constexpr TextView trim_ascii(TextView text) noexcept {
    const auto s = text.utf8();
    auto white = [](char c) constexpr noexcept {
        return c == ' ' || (c >= '\t' && c <= '\r');
    };
    std::size_t first = 0, last = s.size();
    while (first < last && white(s[first])) ++first;
    while (last > first && white(s[last - 1])) --last;
    auto result = text.slice_bytes(first, last - first);
    return result ? *result : TextView{};
}

struct SplitOptions {
    std::size_t max_parts = static_cast<std::size_t>(-1);
    bool keep_empty = true;
};

enum class TextSplitError { empty_delimiter };

class TextSplit {
    TextView source_;
    TextView delimiter_;
    SplitOptions options_;
    std::size_t cursor_ = 0;
    std::size_t parts_ = 0;
    bool done_ = false;

  public:
    constexpr TextSplit(TextView source, TextView delimiter, SplitOptions options) noexcept
        : source_(source), delimiter_(delimiter), options_(options), done_(options.max_parts == 0) {}

    [[nodiscard]] constexpr std::optional<TextView> next() noexcept {
        const auto bytes = source_.utf8();
        if (done_) return std::nullopt;
        while (true) {
            const std::size_t start = cursor_;
            const bool final_part = parts_ + 1 == options_.max_parts;
            const auto match = final_part ? std::string_view::npos : bytes.find(delimiter_.utf8(), start);
            const std::size_t end = match == std::string_view::npos ? bytes.size() : match;
            cursor_ = match == std::string_view::npos ? bytes.size() : match + delimiter_.byte_size();
            if (match == std::string_view::npos) done_ = true;
            auto result = source_.slice_bytes(start, end - start);
            if (!result) { done_ = true; return std::nullopt; }
            if (options_.keep_empty || !result->empty()) { ++parts_; return *result; }
            if (done_) return std::nullopt;
        }
    }
};

[[nodiscard]] constexpr Result<TextSplit, TextSplitError>
split(TextView input, TextView nonempty_delimiter, SplitOptions options = {}) noexcept {
    if (nonempty_delimiter.empty()) return std::unexpected(TextSplitError::empty_delimiter);
    return TextSplit(input, nonempty_delimiter, options);
}

// Deleted owning-rvalue overloads prevent creation of dangling borrowed results.
void split(std::string&&, TextView, SplitOptions = {}) = delete;
void split(const std::string&&, TextView, SplitOptions = {}) = delete;
void split(std::string_view&&, TextView, SplitOptions = {}) = delete;

} // namespace cx

#endif // CX_CORE_BUILDING_MODULE
