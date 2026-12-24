// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/test/filter.hpp>
#include <cx/test/named_cases.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cx::test {

// Patterns match the entire suite or logical case name. '*' matches zero or
// more bytes and '?' matches one byte. All other bytes are literal.
struct NamedCasePatterns {
    std::string suite = "*";
    std::string name = "*";
};

struct NamedCaseSelection {
    TestInfo info;
    std::string name;
    std::size_t registry_index = 0;
    bool selected = false;
};

struct NamedCaseSelectionResult {
    // One decision per recognized named case, in registry declaration order.
    std::vector<NamedCaseSelection> cases;
    // Copies of the selected metadata in the same order.
    std::vector<TestInfo> selected;
};

// Recognizes the length-prefixed label emitted by add_named_cases.
// Returns an owning logical case name when the label is valid.
std::optional<std::string> named_case_name(std::string_view registered_name);

// Neither constructs fixtures nor invokes test callbacks. An optional Filter
// is applied to the original TestInfo, including its full registered name.
NamedCaseSelectionResult select_named_cases(const Registry& registry,
                                            const NamedCasePatterns& patterns = {},
                                            const Filter* filter = nullptr);

} // namespace cx::test
