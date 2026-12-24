// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"

namespace cx::cps {
namespace {
Json strings_json(const Strings& values) {
    Json result = Json::array();
    for (const auto& value : values) result.push_back(value);
    return result;
}

Json installed_paths(const Package& package, const SelectedComponent* selected) {
    Json result = Json::object();
    result["prefix"] = package.prefix.string();
    result["descriptor"] = package.descriptor.string();
    if (selected) {
        for (auto key : {"location", "includes", "include", "libraries", "library",
                         "runtime", "runtime_files", "tools", "modules"}) {
            if (selected->attributes.contains(key)) result[key] = selected->attributes[key];
        }
    }
    return result;
}
} // namespace

Result<Json> registry_package(const Package& package, const string& selected_component) {
    return registry_package(package, selected_component, {});
}
Result<Json> registry_package(const Package& package, const string& selected_component, const string& configuration) {
    Json result = Json::object();
    result["schema"] = "cx-package/1";
    result["name"] = package.name;
    result["version"] = package.version;
    result["provider"] = "cps";
    result["native"] = {{"provider", "cps"}, {"name", package.name},
                        {"version", package.version}};

    Json provenance = Json::object();
    provenance["provider"] = "cps";
    provenance["version"] = package.version;
    provenance["cps_version"] = package.cps_version;
    provenance["descriptor"] = package.descriptor.string();
    provenance["prefix"] = package.prefix.string();
    provenance["package"] = package.name;
    provenance["component"] = selected_component;
    provenance["requirements"] = package.requirements;
    provenance["variant"] = package.platform;
    provenance["source"] = {{"type", "cps-descriptor"},
                             {"descriptor", package.descriptor.string()}};
    provenance["material"] = {{"available", false}, {"kind", "metadata-only"}};
    provenance["raw"] = package.raw;
    provenance["installed_paths"] = installed_paths(package, nullptr);
    result["provenance"] = std::move(provenance);

    result["metadata"] = {{"compat_version", package.compat_version},
                          {"version_schema", package.version_schema},
                          {"configurations", strings_json(package.configurations)},
                          {"default_components", strings_json(package.default_components)},
                          {"platform", package.platform},
                          {"requirements", package.requirements},
                          {"components", package.components},
                          {"raw", package.raw}};

    if (!selected_component.empty()) {
        auto selected = select_component(package, selected_component, {}, configuration);
        if (!selected) return std::unexpected(selected.error());
        auto usage = component_usage(package, *selected, "cpp");
        if (!usage) return std::unexpected(usage.error());
        result["component"] = {{"name", selected->name},
                               {"configuration", selected->configuration},
                               {"attributes", selected->attributes}};
        result["usage"] = usage_json(*usage);
        result["provenance"]["installed_paths"] = installed_paths(package, &*selected);
    } else {
        result["usage"] = Json::object();
    }
    return result;
}
} // namespace cx::cps
