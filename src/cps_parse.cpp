// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"

#include <functional>
#include <set>
#include <string>
#include <string_view>

namespace cx::cps {
namespace {

Error error(const Path& source, string code, string message) {
    return Error{std::move(code), std::move(message), source};
}

bool recognized_type(std::string_view type) {
    return type == "archive" || type == "dylib" || type == "module" ||
           type == "executable" || type == "interface" || type == "symbolic" ||
           type == "jar";
}

bool valid_string_array(const Json& value) {
    if (!value.is_array()) return false;
    for (const auto& item : value)
        if (!item.is_string()) return false;
    return true;
}

bool within_depth(const Json& value, std::size_t remaining) {
    if (remaining == 0 && (value.is_structured())) return false;
    if (value.is_structured()) {
        for (const auto& item : value) {
            const Json& child = value.is_object() ? item : item;
            if (!within_depth(child, remaining - 1)) return false;
        }
    }
    return true;
}

} // namespace

Result<Package> parse_package(const Json& document, const Path& descriptor, Limits limits) {
    if (!document.is_object())
        return std::unexpected(error(descriptor, "invalid_package", "CPS package document must be an object"));
    if (!within_depth(document, limits.max_depth))
        return std::unexpected(error(descriptor, "limit_exceeded", "CPS package exceeds the maximum JSON depth"));

    std::string serialized;
    try {
        serialized = document.dump();
    } catch (...) {
        return std::unexpected(error(descriptor, "invalid_package", "CPS package cannot be serialized for size checking"));
    }
    if (serialized.size() > limits.max_bytes)
        return std::unexpected(error(descriptor, "limit_exceeded", "CPS package exceeds the maximum byte limit"));

    const auto required_string = [&](const char* key) -> const string* {
        auto it = document.find(key);
        return it != document.end() && it->is_string() ? &it->get_ref<const string&>() : nullptr;
    };
    const string* name = required_string("name");
    const string* cps_version = required_string("cps_version");
    if (!name || name->empty())
        return std::unexpected(error(descriptor, "invalid_package", "CPS package requires a non-empty string name"));
    if (!cps_version || cps_version->empty())
        return std::unexpected(error(descriptor, "invalid_package", "CPS package requires a non-empty string cps_version"));
    if (cps_version->size() < 2 || (*cps_version)[0] != '0' || (*cps_version)[1] != '.')
        return std::unexpected(error(descriptor, "unsupported_schema", "only CPS 0.x schemas are supported"));

    const bool has_prefix = document.contains("prefix") && !document.at("prefix").is_null();
    const bool has_cps_path = document.contains("cps_path") && !document.at("cps_path").is_null();
    if (has_prefix == has_cps_path)
        return std::unexpected(error(descriptor, "invalid_package", "CPS package must specify exactly one of prefix and cps_path"));
    auto prefix = package_prefix(descriptor, document);
    if (!prefix) return std::unexpected(prefix.error());

    auto components_it = document.find("components");
    if (components_it == document.end() || !components_it->is_object())
        return std::unexpected(error(descriptor, "invalid_package", "CPS package requires an object components map"));
    if (components_it->size() > limits.max_components)
        return std::unexpected(error(descriptor, "limit_exceeded", "CPS package exceeds the maximum component count"));

    Package result;
    result.descriptor = descriptor;
    result.prefix = *prefix;
    result.name = *name;
    result.cps_version = *cps_version;
    result.raw = document;

    const auto optional_string = [&](const char* key, string& out) -> bool {
        auto it = document.find(key);
        if (it == document.end() || it->is_null()) return true;
        if (!it->is_string()) return false;
        out = it->get<string>();
        return true;
    };
    if (!optional_string("version", result.version) ||
        !optional_string("compat_version", result.compat_version) ||
        !optional_string("version_schema", result.version_schema))
        return std::unexpected(error(descriptor, "invalid_package", "version fields must be strings"));

    for (const char* key : {"default_components", "configurations"}) {
        auto it = document.find(key);
        if (it == document.end() || it->is_null()) continue;
        if (!valid_string_array(*it))
            return std::unexpected(error(descriptor, "invalid_package", string(key) + " must be an array of strings"));
        std::set<string> names;
        for (const auto& value : *it) {
            const auto& identity = value.get_ref<const string&>();
            if (identity.empty() || !names.insert(identity).second)
                return std::unexpected(error(descriptor, "invalid_package", string(key) + " must contain unique nonempty names"));
        }
    }
    if (document.contains("default_components") && !document.at("default_components").is_null())
        result.default_components = document.at("default_components").get<Strings>();
    if (document.contains("configurations") && !document.at("configurations").is_null())
        result.configurations = document.at("configurations").get<Strings>();

    for (const char* key : {"platform", "requires"}) {
        auto it = document.find(key);
        if (it != document.end() && !it->is_null() && !it->is_object())
            return std::unexpected(error(descriptor, "invalid_package", string(key) + " must be an object"));
    }
    if (document.contains("platform") && !document.at("platform").is_null()) result.platform = document.at("platform");
    if (document.contains("requires") && !document.at("requires").is_null()) {
        const auto& requirements = document.at("requires");
        for (auto it = requirements.begin(); it != requirements.end(); ++it) {
            const string context = "package requirement '" + it.key() + "'";
            if (it.key().empty() || (!it.value().is_null() && !it.value().is_object()))
                return std::unexpected(error(descriptor, "invalid_package", context + " requires a nonempty name and an object or null value"));
            if (it.value().is_null()) continue;
            const auto& declaration = it.value();
            if (declaration.contains("version") && !declaration.at("version").is_null() &&
                !declaration.at("version").is_string())
                return std::unexpected(error(descriptor, "invalid_package", context + " version must be a string or null"));
            if (declaration.contains("components") && !declaration.at("components").is_null()) {
                const auto& names = declaration.at("components");
                if (!valid_string_array(names))
                    return std::unexpected(error(descriptor, "invalid_package", context + " components must be a string array or null"));
                for (const auto& name : names)
                    if (name.get_ref<const string&>().empty())
                        return std::unexpected(error(descriptor, "invalid_package", context + " component names must not be empty"));
            }
        }
        result.requirements = requirements;
    }

    result.components = Json::object();
    for (auto it = components_it->begin(); it != components_it->end(); ++it) {
        if (!it.value().is_object())
            return std::unexpected(error(descriptor, "invalid_component", "component '" + it.key() + "' must be an object"));
        auto type = it.value().find("type");
        if (type == it.value().end() || !type->is_string())
            return std::unexpected(error(descriptor, "invalid_component", "component '" + it.key() + "' requires a string type"));
        if (recognized_type(type->get_ref<const string&>())) {
            const auto configurations = it.value().find("configurations");
            if (configurations != it.value().end()) {
                if (!configurations->is_object())
                    return std::unexpected(error(descriptor, "invalid_component", "component '" + it.key() + "' configurations must be an object"));
                for (auto config = configurations->begin(); config != configurations->end(); ++config) {
                    if (config.key().empty() || !config.value().is_object() || config.value().contains("type"))
                        return std::unexpected(error(descriptor, "invalid_component", "component '" + it.key() +
                            "' configuration '" + config.key() + "' requires a nonempty name and object without type"));
                }
            }
            result.components[it.key()] = it.value();
        }
    }

    for (const auto& component : result.default_components) {
        if (!result.components.contains(component))
            return std::unexpected(error(descriptor, "invalid_package", "default component '" + component + "' is missing or has an unsupported type"));
    }
    return result;
}

} // namespace cx::cps
