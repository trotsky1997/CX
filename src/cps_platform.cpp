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
    return key == "isa" || key == "kernel" || key == "vendor" ||
           key == "c_runtime" || key == "cpp_runtime" || is_version_field(key);
}

Result<std::string> string_field(const Json& object, const char* key,
                                 std::string_view side) {
    const auto it = object.find(key);
    if (it == object.end()) return std::string{};
    if (!it->is_string()) {
        return std::unexpected(platform_error(
            "platform.type", string(side) + " platform field '" + key + "' must be a string"));
    }
    return it->get<std::string>();
}

} // namespace

Result<bool> platform_matches(const Json& provided, const Json& target) {
    if (!provided.is_object() || !target.is_object()) {
        return std::unexpected(platform_error(
            "platform.type", "provided and target platforms must be JSON objects"));
    }

    // Reject attributes whose semantics this implementation cannot safely infer.
    for (auto it = provided.begin(); it != provided.end(); ++it) {
        if (!is_supported_field(it.key())) {
            return std::unexpected(platform_error(
                "platform.unsupported", "unsupported provided platform field '" + it.key() + "'"));
        }
    }

    // A valid but incompatible platform is different from a malformed
    // descriptor or insufficient target metadata. Do not hide a later
    // declared field error merely because an earlier field did not match.
    bool matches = true;
    for (auto it = provided.begin(); it != provided.end(); ++it) {
        const auto& key = it.key();
        if (!it.value().is_string()) {
            return std::unexpected(platform_error(
                "platform.type", "provided platform field '" + key + "' must be a string"));
        }
        const auto target_it = target.find(key);
        if (target_it == target.end()) {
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
