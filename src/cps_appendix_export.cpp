// SPDX-License-Identifier: Apache-2.0
#include "cps_appendix_export.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <set>

namespace cx::cps {
namespace {
Error export_error(string message) { return {"cps-export", std::move(message), {}}; }

bool valid_name(const string& value) {
    return !value.empty() && std::all_of(value.begin(), value.end(), [](unsigned char c) {
        return std::isalnum(c) || c == '_' || c == '-' || c == '+' || c == '.';
    });
}

bool nonempty_string(const Json& value) {
    return value.is_string() && !value.get_ref<const string&>().empty();
}

const std::set<string>& component_fields() {
    static const std::set<string> fields{
        "type", "location", "link_location", "includes", "embeds", "definitions",
        "compile_flags", "compile_features", "link_libraries", "link_flags",
        "link_features", "link_languages", "requires", "compile_requires",
        "link_requires", "dyld_requires", "cpp_module_metadata", "file_sets",
        "description", "license"};
    return fields;
}

Json copy_component_fields(const Json& component) {
    Json result = Json::object();
    for (auto it = component.begin(); it != component.end(); ++it)
        if (component_fields().contains(it.key()) || it.key().starts_with("x_")) result[it.key()] = it.value();
    return result;
}
} // namespace

Result<std::map<string, Json>> export_split_documents(const Json& description) {
    if (!description.is_object() || !description.contains("name") || !nonempty_string(description["name"]))
        return std::unexpected(export_error("package export requires a name"));
    const string name = description["name"].get<string>();
    if (!valid_name(name)) return std::unexpected(export_error("package name is not valid for a CPS filename"));

    auto base_result = export_package(description);
    if (!base_result) return std::unexpected(base_result.error());
    Json base = std::move(*base_result);
    std::map<string, Json> documents;
    std::map<string, Json> overrides;

    for (auto it = description["components"].begin(); it != description["components"].end(); ++it) {
        if (!it.value().is_object() || !it.value().contains("configurations") || it.value()["configurations"].is_null())
            continue;
        const Json& configurations = it.value()["configurations"];
        if (!configurations.is_object())
            return std::unexpected(export_error("component configurations must be an object: " + it.key()));
        for (auto cfg = configurations.begin(); cfg != configurations.end(); ++cfg) {
            if (!valid_name(cfg.key()))
                return std::unexpected(export_error("configuration name is not valid for a CPS filename: " + cfg.key()));
            if (!cfg.value().is_object() || cfg.value().contains("type"))
                return std::unexpected(export_error("configuration requires attribute overrides without type"));
            if (!overrides.contains(cfg.key())) overrides[cfg.key()] = Json::object();
            overrides[cfg.key()][it.key()] = copy_component_fields(cfg.value());
        }
    }

    for (auto cfg = overrides.begin(); cfg != overrides.end(); ++cfg) {
        Json appendix = {{"name", name}, {"configuration", cfg->first}, {"components", cfg->second}};
        documents.emplace(name + "@" + cfg->first + ".cps", std::move(appendix));
    }
    // Configuration attributes are deliberately absent from the base document.
    for (auto component = base["components"].begin(); component != base["components"].end(); ++component)
        component.value().erase("configurations");
    documents.emplace(name + ".cps", std::move(base));
    return documents;
}

} // namespace cx::cps
