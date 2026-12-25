// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include <cstdint>
namespace cx {
// Validate shape of the fields consumed as native file size, executable
// bit or relative link string. Identity and filesystem checks remain in
// the inspector; this helper deliberately does not inspect digest fields.
inline void sdk_require_file_record_shape(const Json &record, const string &key) {
    const auto invalid = [&](const char *field) {
        fail("sdk", "invalid SDK file record " + key + ": " + field);
    };
    if (!record.is_object()) invalid("expected an object");
    if (record.contains("link")) {
        if (!record.at("link").is_string() || record.at("link").get_ref<const string &>().empty())
            invalid("link must be a nonempty string");
        return;
    }
    if (!record.contains("size") || !record.at("size").is_number_integer() ||
        (!record.at("size").is_number_unsigned() && record.at("size").get<std::int64_t>() < 0))
        invalid("size must be a nonnegative integer");
    if (!record.contains("executable") || !record.at("executable").is_boolean())
        invalid("executable must be a boolean");
}
} // namespace cx
