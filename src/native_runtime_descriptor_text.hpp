// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/json_profile.hpp>
#include <string>
namespace cx {
// Exact string field equality: refuse all other JSON kinds, borrow the
// actual string without conversion/copy, and compare synchronously.
inline bool native_runtime_descriptor_text_is(const nlohmann::json& actual,
                                              const std::string& expected) {
    return actual.is_string() && actual.get_ref<const std::string&>() == expected;
}
} // namespace cx
