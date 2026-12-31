// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/json_profile.hpp>
#include <string>
#include <string_view>
#include <vector>
namespace cx {
// Exact string field equality: refuse all other JSON kinds, borrow the
// actual string without conversion/copy, and compare synchronously.
inline bool native_runtime_descriptor_text_is(const nlohmann::json& actual,
                                              const std::string& expected) {
    return actual.is_string() && actual.get_ref<const std::string&>() == expected;
}

inline bool native_runtime_descriptor_view_is(const nlohmann::json& actual,
                                              std::string_view expected) {
    if (!actual.is_string()) return false;
    const auto& value = actual.get_ref<const std::string&>();
    return std::string_view(value.data(), value.size()) == expected;
}

// Require an ordered array of counted strings, with no implicit JSON conversion.
inline bool native_runtime_descriptor_list_is(
    const nlohmann::json& actual,
    const std::vector<std::string>& expected) {
    if (!actual.is_array() || actual.size() != expected.size()) return false;
    for (std::size_t i = 0; i < expected.size(); ++i) {
        if (!native_runtime_descriptor_text_is(actual.at(i), expected[i])) return false;
    }
    return true;
}
} // namespace cx
