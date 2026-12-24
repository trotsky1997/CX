// SPDX-License-Identifier: Apache-2.0
#include <cx/test/named_case_filter.hpp>

#include <charconv>
#include <system_error>
#include <utility>

namespace cx::test {
namespace {

bool matches_pattern(std::string_view pattern, std::string_view value) noexcept {
    std::size_t p = 0, v = 0;
    std::size_t star = std::string_view::npos, retry = 0;
    while (v < value.size()) {
        if (p < pattern.size() && (pattern[p] == '?' || pattern[p] == value[v])) {
            ++p;
            ++v;
        } else if (p < pattern.size() && pattern[p] == '*') {
            star = p++;
            retry = v;
        } else if (star != std::string_view::npos) {
            p = star + 1;
            v = ++retry;
        } else {
            return false;
        }
    }
    while (p < pattern.size() && pattern[p] == '*') ++p;
    return p == pattern.size();
}

} // namespace

std::optional<std::string> named_case_name(std::string_view registered_name) {
    constexpr std::string_view prefix = "name:";
    std::size_t pos = registered_name.find(prefix);
    while (pos != std::string_view::npos) {
        const auto digits = pos + prefix.size();
        const auto separator = registered_name.find(':', digits);
        if (separator != std::string_view::npos && separator > digits) {
            std::size_t length = 0;
            const char* first = registered_name.data() + digits;
            const char* last = registered_name.data() + separator;
            const auto parsed = std::from_chars(first, last, length);
            const auto value = registered_name.substr(separator + 1);
            if (parsed.ec == std::errc{} && parsed.ptr == last &&
                length == value.size() && detail::named_case_valid_name(value) &&
                registered_name.substr(digits, separator - digits) == std::to_string(length)) {
                return std::string(value);
            }
        }
        pos = registered_name.find(prefix, pos + 1);
    }
    return std::nullopt;
}

NamedCaseSelectionResult select_named_cases(const Registry& registry,
                                            const NamedCasePatterns& patterns,
                                            const Filter* filter) {
    NamedCaseSelectionResult result;
    const auto& tests = registry.tests();
    for (std::size_t i = 0; i < tests.size(); ++i) {
        const auto& info = tests[i].info;
        auto name = named_case_name(info.name);
        if (!name) continue;
        const bool selected = matches_pattern(patterns.suite, info.suite) &&
                              matches_pattern(patterns.name, *name) &&
                              (!filter || filter->matches(info));
        if (selected) result.selected.push_back(info);
        result.cases.push_back({info, std::move(*name), i, selected});
    }
    return result;
}

} // namespace cx::test
