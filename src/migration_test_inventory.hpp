// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"

namespace cx::migration {
// Candidate reports identify cases by native target alias and test label;
// receipt keys encode either a single alias or alias/label for multi-case targets.
inline std::set<string> verified_test_inventory(const Json &tests, const Json &report) {
    if (!tests.is_object() || !report.is_object() || !report.contains("cases") ||
        !report.at("cases").is_object() || !report.contains("passed") ||
        !report.at("passed").is_number_integer())
        fail("migration", "invalid test inventory report");
    std::set<string> expected, labels;
    for (const auto &[key, test] : tests.items()) {
        if (!test.is_object() || !test.contains("name") || !test.at("name").is_string())
            fail("migration", "invalid test contract");
        const auto name = test.at("name").get<string>();
        const auto alias = key.substr(0, key.find('/'));
        const auto id = alias + "/" + name;
        if (alias.empty() || name.empty() || (key != alias && key != id) ||
            !expected.insert(id).second)
            fail("migration", "invalid or duplicate test contract");
        labels.insert(name);
    }
    const auto &cases = report.at("cases");
    if (cases.size() != expected.size() || report.at("passed") != expected.size())
        fail("migration", "different test inventory");
    for (const auto &[id, event] : cases.items()) {
        if (!expected.contains(id))
            fail("migration", "different test inventory");
        if (!event.is_object() || !event.contains("status") ||
            !event.at("status").is_number_integer() || event.at("status") != 0)
            fail("migration", "failed test " + id);
    }
    return labels;
}
} // namespace cx::migration
