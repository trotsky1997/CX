// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"

#include <algorithm>
#include <set>
#include <string>

namespace cx::cps {
namespace {

Error selection_error(const Package& package, const string& code, const string& message) {
    return Error{code, message, package.descriptor};
}

bool contains(const Strings& values, const string& value) {
    return std::find(values.begin(), values.end(), value) != values.end();
}

} // namespace

Result<SelectedComponent> select_component(const Package& package, const string& name,
                                           const Strings& preferences,
                                           const string& explicit_configuration) {
    if (!package.components.is_object() || !package.components.contains(name)) {
        return std::unexpected(selection_error(package, "component-not-found",
                                                "Component '" + name + "' was not found"));
    }

    const Json& component = package.components.at(name);
    if (!component.is_object()) {
        return std::unexpected(selection_error(package, "invalid-component",
                                                "Component '" + name + "' must be an object"));
    }

    Json attributes = component;
    const auto config_it = component.find("configurations");
    const bool has_config_map = config_it != component.end();
    if (has_config_map && !config_it->is_object()) {
        return std::unexpected(selection_error(package, "invalid-configurations",
                                                "Component '" + name + "' configurations must be an object"));
    }

    const Json empty_configs = Json::object();
    const Json& config_map = has_config_map ? *config_it : empty_configs;
    Strings declared = package.configurations;
    for (const auto& [config_name, unused] : config_map.items()) {
        (void)unused;
        if (!contains(declared, config_name)) declared.push_back(config_name);
    }

    string selected;
    if (!explicit_configuration.empty()) {
        if (!contains(declared, explicit_configuration) ||
            (has_config_map && !config_map.contains(explicit_configuration))) {
            return std::unexpected(selection_error(package, "configuration-not-found",
                "Configuration '" + explicit_configuration + "' is not available for component '" + name + "'"));
        }
        selected = explicit_configuration;
    } else {
        for (const auto& preference : preferences) {
            if (contains(declared, preference) &&
                (!has_config_map || config_map.contains(preference))) {
                selected = preference;
                break;
            }
        }
        if (selected.empty()) {
            for (const auto& candidate : package.configurations) {
                if (!has_config_map || config_map.contains(candidate)) {
                    selected = candidate;
                    break;
                }
            }
        }
        if (selected.empty() && has_config_map && config_map.size() == 1) {
            selected = config_map.begin().key();
        } else if (selected.empty() && has_config_map && config_map.size() > 1) {
            return std::unexpected(selection_error(package, "ambiguous-configuration",
                "Component '" + name + "' has multiple configurations and no configuration was selected"));
        }
    }

    attributes.erase("configurations");
    if (!selected.empty() && has_config_map) {
        const Json& overrides = config_map.at(selected);
        if (!overrides.is_object() || overrides.contains("type")) {
            return std::unexpected(selection_error(package, "invalid-configuration",
                "Configuration '" + selected + "' for component '" + name + "' must be an object without type"));
        }
        for (const auto& [key, value] : overrides.items()) attributes[key] = value;
    }

    string type;
    if (attributes.contains("type") && attributes.at("type").is_string()) {
        type = attributes.at("type").get<string>();
    }
    const bool requires_location = type == "archive" || type == "dylib" || type == "module" ||
                                   type == "executable" || type == "jar";
    if (requires_location && (!attributes.contains("location") ||
                              !attributes.at("location").is_string() ||
                              attributes.at("location").get<string>().empty())) {
        return std::unexpected(selection_error(package, "missing-location",
            "Artifact component '" + name + "' of type '" + type + "' requires a location"));
    }
    if (!type.empty() && type != "archive" && type != "dylib" && type != "module" &&
        type != "executable" && type != "jar" && type != "interface" && type != "symbolic") {
        return std::unexpected(selection_error(package, "unsupported-component-type",
            "Component '" + name + "' has unsupported type '" + type + "'"));
    }

    return SelectedComponent{name, selected, std::move(attributes)};
}

} // namespace cx::cps
