// SPDX-License-Identifier: Apache-2.0
#include "cps_project.hpp"

#include <algorithm>

namespace cx::cps::project {
namespace {
Error error(const string& code, const string& message, const Path& source) {
    return Error{code, message, source};
}

bool nonempty_string(const Json& value) {
    return value.is_string() && !value.get_ref<const string&>().empty();
}

Result<Strings> string_array(const Json& value, const string& field, const Path& source) {
    if (!value.is_array())
        return std::unexpected(error("cps-dependency-type", field + " must be an array", source));
    Strings result;
    for (const auto& item : value) {
        if (!nonempty_string(item))
            return std::unexpected(error("cps-dependency-type", field + " entries must be nonempty strings", source));
        result.push_back(item.get<string>());
    }
    return result;
}

Path anchored(const Path& root, const string& spelling) {
    Path candidate = path(spelling);
    return candidate.is_absolute() ? candidate.lexically_normal()
                                   : (root / candidate).lexically_normal();
}
} // namespace

bool is_cps_dependency(const Json& value) {
    return value.is_object() && value.contains("cps") && nonempty_string(value["cps"]);
}

Result<Dependency> parse_dependency(const Json& value, const Path& package_root,
                                    std::string_view requested_package,
                                    const Strings& requested_components) {
    if (!value.is_object())
        return std::unexpected(error("cps-dependency-type", "dependency must be an object", package_root));
    if (!is_cps_dependency(value))
        return std::unexpected(error("cps-dependency-missing-cps", "dependency requires an explicit nonempty cps name", package_root));

    Dependency result;
    result.package = value["cps"].get<string>();
    if (!requested_package.empty() && requested_package != result.package)
        return std::unexpected(error("cps-dependency-name", "requested package does not match the cps name", package_root));

    if (value.contains("version")) {
        if (!nonempty_string(value["version"]))
            return std::unexpected(error("cps-dependency-type", "version must be a nonempty string", package_root));
        result.version = value["version"].get<string>();
    }
    if (value.contains("components")) {
        auto parsed = string_array(value["components"], "components", package_root);
        if (!parsed) return std::unexpected(parsed.error());
        result.components = std::move(*parsed);
    }
    if (!requested_components.empty()) result.components = requested_components;

    if (value.contains("configuration")) {
        if (!nonempty_string(value["configuration"]))
            return std::unexpected(error("cps-dependency-type", "configuration must be a nonempty string", package_root));
        result.preferred_configuration = value["configuration"].get<string>();
    }
    if (value.contains("paths")) {
        auto parsed = string_array(value["paths"], "paths", package_root);
        if (!parsed) return std::unexpected(parsed.error());
        for (const auto& spelling : *parsed) result.search.environment_paths.push_back(anchored(package_root, spelling));
    }
    if (value.contains("prefixes")) {
        auto parsed = string_array(value["prefixes"], "prefixes", package_root);
        if (!parsed) return std::unexpected(parsed.error());
        for (const auto& spelling : *parsed) result.search.prefixes.push_back(anchored(package_root, spelling));
    }
    if (value.contains("exact")) {
        if (!value["exact"].is_boolean())
            return std::unexpected(error("cps-dependency-type", "exact must be a boolean", package_root));
        result.exact = value["exact"].get<bool>();
    }
    if (value.contains("descriptor")) {
        if (!nonempty_string(value["descriptor"]))
            return std::unexpected(error("cps-dependency-type", "descriptor must be a nonempty path string", package_root));
        result.descriptor = anchored(package_root, value["descriptor"].get<string>());
    }
    return result;
}

} // namespace cx::cps::project
