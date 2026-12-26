// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>

namespace cx::cps {
namespace {

Error platform_error(string code, string message) {
    return Error{std::move(code), std::move(message), Path{}};
}

std::string lower(std::string_view value) {
    std::string result(value);
    std::transform(result.begin(), result.end(), result.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return result;
}

std::string canonical_isa(std::string_view value) {
    auto result = lower(value);
    if (result == "x86_64" || result == "amd64") return "x86_64";
    if (result == "arm64" || result == "aarch64") return "aarch64";
    return result;
}

bool is_version_field(std::string_view key) {
    return key == "kernel_version" || key == "c_runtime_version" ||
           key == "cpp_runtime_version";
}

bool is_supported_field(std::string_view key) {
    return key == "isa" || key == "kernel" ||
           key == "c_runtime_vendor" || key == "cpp_runtime_vendor" || is_version_field(key);
}

Result<void> validate_fields(const Json& platform, std::string_view side) {
    for (const auto& [key,value] : platform.items()) {
        // Optional CPS attributes explicitly set to null are absent.
        if (value.is_null()) continue;
        if (!is_supported_field(key))
            return std::unexpected(platform_error(
                "platform.unsupported", "unsupported " + string(side) + " platform field '" + key + "'"));
        if (!value.is_string() || value.get_ref<const string&>().empty() ||
            value.get_ref<const string&>().size() > 4096)
            return std::unexpected(platform_error(
                "platform.type", string(side) + " platform field '" + key + "' must be a nonempty bounded string"));
        if (is_version_field(key)) {
            auto valid = compare_version(value.get_ref<const string&>(), value.get_ref<const string&>(), "simple");
            if (!valid) return std::unexpected(valid.error());
        }
    }
    return {};
}

} // namespace

Result<bool> platform_matches(const Json& provided, const Json& target) {
    if (!provided.is_object() || !target.is_object()) {
        return std::unexpected(platform_error(
            "platform.type", "provided and target platforms must be JSON objects"));
    }

    auto pv = validate_fields(provided, "provided");
    if (!pv) return std::unexpected(pv.error());
    auto tv = validate_fields(target, "target");
    if (!tv) return std::unexpected(tv.error());

    // A valid but incompatible platform is different from a malformed
    // descriptor or insufficient target metadata. Do not hide a later
    // declared field error merely because an earlier field did not match.
    bool matches = true;
    for (auto it = provided.begin(); it != provided.end(); ++it) {
        const auto& key = it.key();
        if (it.value().is_null()) continue;
        const auto target_it = target.find(key);
        if (target_it == target.end() || target_it->is_null()) {
            return std::unexpected(platform_error(
                "platform.target_missing", "target platform is missing required field '" + key + "'"));
        }
        if (!target_it->is_string()) {
            return std::unexpected(platform_error(
                "platform.type", "target platform field '" + key + "' must be a string"));
        }

        const std::string required = it.value().get<std::string>();
        const std::string actual = target_it->get<std::string>();
        if (is_version_field(key)) {
            auto comparison = compare_version(actual, required, "simple");
            if (!comparison) return std::unexpected(comparison.error());
            if (*comparison < 0) matches = false;
        } else if (key == "isa") {
            if (canonical_isa(required) != canonical_isa(actual)) matches = false;
        } else if (lower(required) != lower(actual)) {
            matches = false;
        }
    }
    return matches;
}

} // namespace cx::cps
