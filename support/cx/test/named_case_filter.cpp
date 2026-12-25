// SPDX-License-Identifier: Apache-2.0
#include <cx/test/named_case_filter.hpp>
#include <cx/test/detail/named_case_glob.hpp>

#include <charconv>
#include <system_error>
#include <utility>

namespace cx::test {

std::optional<std::string> named_case_name(std::string_view registered_name) {
    // Both the outer parameterized suffix and inner logical label must be
    // canonical length-prefixed fields, not an incidental "name:" substring.
    auto payload = [](std::string_view label, std::string_view prefix)
        -> std::optional<std::string_view> {
        if (!label.starts_with(prefix)) return std::nullopt;
        const auto digits = label.substr(prefix.size());
        const auto separator = digits.find(':');
        if (separator == std::string_view::npos || !separator) return std::nullopt;
        std::size_t length = 0;
        const char* first = digits.data();
        const char* last = first + separator;
        const auto parsed = std::from_chars(first, last, length);
        const auto value = digits.substr(separator + 1);
        if (parsed.ec != std::errc{} || parsed.ptr != last ||
            length != value.size() || digits.substr(0, separator) != std::to_string(length))
            return std::nullopt;
        return value;
    };
    constexpr std::string_view outer = "/case:";
    for (auto pos = registered_name.find(outer); pos != std::string_view::npos;
         pos = registered_name.find(outer, pos + 1)) {
        const auto label = payload(registered_name.substr(pos), outer);
        if (!label) continue;
        const auto value = payload(*label, "name:");
        if (value && detail::named_case_valid_name(*value))
            return std::string(*value);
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
        const bool selected = detail::named_case_glob_matches(patterns.suite, info.suite) &&
                              detail::named_case_glob_matches(patterns.name, *name) &&
                              (!filter || filter->matches(info));
        if (selected) result.selected.push_back(info);
        result.cases.push_back({info, std::move(*name), i, selected});
    }
    return result;
}

} // namespace cx::test
