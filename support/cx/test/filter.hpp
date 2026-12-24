// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/test/unit.hpp>
#include <cx/regex.hpp>

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace cx::test {

enum class FilterAction { include, exclude };
enum class FilterField { name, id, tag };
enum class RegexScope { any, all };

struct FilterRule {
    FilterAction action = FilterAction::include;
    FilterField field = FilterField::name;
    std::string value;
};

struct RegexRule {
    FilterAction action = FilterAction::include;
    RegexScope scope = RegexScope::any;
    std::string pattern;
    bool name = true;
    bool id = true;
};

struct FilterDiagnostic {
    std::size_t rule_index = 0;
    RegexError error{RegexErrorCode::invalid_pattern};
};

// Rules are literal unless explicitly supplied as RegexRule. With no include
// rules, records are included by default; exclusions always take precedence.
class Filter {
public:
    static constexpr std::size_t diagnostic_limit = 32;

    Filter();
    Filter(Filter&&) noexcept;
    Filter& operator=(Filter&&) noexcept;
    ~Filter();
    Filter(const Filter&) = delete;
    Filter& operator=(const Filter&) = delete;

    void add(FilterRule rule);
    void add(RegexRule rule);

    [[nodiscard]] bool matches(const TestInfo& test) const noexcept;
    [[nodiscard]] bool operator()(const TestInfo& test) const noexcept { return matches(test); }
    [[nodiscard]] std::vector<TestInfo> select(const std::vector<TestInfo>& tests) const;
    [[nodiscard]] const std::vector<FilterDiagnostic>& diagnostics() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace cx::test
