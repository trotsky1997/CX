// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"

#include <set>

namespace cx::cps {
namespace {
Error error(string message) { return {"cps-export", std::move(message), {}}; }

bool nonempty(const Json& value) {
    return value.is_string() && !value.get_ref<const string&>().empty();
}

void copy_fields(const Json& from, Json& to, const std::set<string>& names) {
    for (auto it = from.begin(); it != from.end(); ++it)
        if (names.contains(it.key()) || it.key().starts_with("x_")) to[it.key()] = it.value();
}
} // namespace

Result<Json> export_package(const Json& description) {
    if (!description.is_object() || !description.contains("name") || !nonempty(description.at("name")))
        return std::unexpected(error("package export requires a name"));
    const bool has_prefix = description.contains("prefix") && nonempty(description.at("prefix"));
    const bool has_path = description.contains("cps_path") && nonempty(description.at("cps_path"));
    if (has_prefix == has_path)
        return std::unexpected(error("package export requires exactly one of prefix and cps_path"));
    if (has_prefix && !path(description.at("prefix").get<string>()).is_absolute())
        return std::unexpected(error("non-relocatable prefix must be absolute"));
    if (has_path && !description.at("cps_path").get<string>().starts_with("@prefix@"))
        return std::unexpected(error("cps_path must start with @prefix@"));
    if (!description.contains("components") || !description.at("components").is_object())
        return std::unexpected(error("package export requires a component map"));

    Json output = {{"cps_version", "0.15"}, {"name", description.at("name")}};
    copy_fields(description, output, {"name", "cps_version", "version", "compat_version",
        "version_schema", "prefix", "cps_path", "default_components", "configurations",
        "platform", "requires", "description", "license", "default_license", "homepage"});
    const std::set<string> types{"interface", "symbolic", "archive", "dylib", "module", "executable", "jar"};
    const std::set<string> attrs{"type", "location", "link_location", "includes", "embeds", "definitions",
        "compile_flags", "compile_features", "link_libraries", "link_flags", "link_features", "link_languages",
        "requires", "compile_requires", "link_requires", "dyld_requires", "cpp_module_metadata",
        "file_sets", "description", "license"};
    Json components = Json::object();
    for (auto it = description.at("components").begin(); it != description.at("components").end(); ++it) {
        if (!it.value().is_object() || !it.value().contains("type") || !nonempty(it.value().at("type")))
            return std::unexpected(error("component requires a type: " + it.key()));
        const auto kind = it.value().at("type").get<string>();
        if (!types.contains(kind))
            return std::unexpected(error("unsupported CPS component type: " + kind));
        Json component = Json::object();
        copy_fields(it.value(), component, attrs);
        const bool needs_location = kind != "interface" && kind != "symbolic";
        auto location = [](const Json& value) {
            return value.contains("location") && nonempty(value.at("location"));
        };
        bool base_location = location(component);
        if (it.value().contains("configurations") && !it.value().at("configurations").is_null()) {
            const auto& configs = it.value().at("configurations");
            if (!configs.is_object()) return std::unexpected(error("component configurations must be an object"));
            component["configurations"] = Json::object();
            for (auto cfg = configs.begin(); cfg != configs.end(); ++cfg) {
                if (!cfg.value().is_object() || cfg.value().contains("type"))
                    return std::unexpected(error("configuration requires attribute overrides without type"));
                Json attributes = Json::object();
                copy_fields(cfg.value(), attributes, attrs);
                if (needs_location && !location(attributes) && (!base_location || attributes.contains("location")))
                    return std::unexpected(error("configuration requires an installed artifact location"));
                component["configurations"][cfg.key()] = std::move(attributes);
            }
            if (needs_location && configs.empty() && !base_location)
                return std::unexpected(error("component requires an installed artifact location"));
        } else if (needs_location && !base_location) {
            return std::unexpected(error("component requires an installed artifact location"));
        }
        components[it.key()] = std::move(component);
    }
    output["components"] = std::move(components);
    return output;
}
} // namespace cx::cps
