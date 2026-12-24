// SPDX-License-Identifier: Apache-2.0
#include "catalog_cps_usage.hpp"

namespace cx {
namespace {

cps::Error invalid_record(const cps::Package &package, const string &message) {
    return {"catalog-cps-record", message, package.descriptor};
}

bool local_reference(const Path &path) {
    if (path.empty()) return false;
    const auto spelling = path.generic_string();
    if (spelling.find("://") != string::npos) return false;
    if (spelling.find('\0') != string::npos) return false;
    return true;
}

} // namespace

cps::Result<Json> catalog_cps_usage(const cps::Package &package,
                                     const Json &registry_record,
                                     const Json &catalog_record,
                                     const CatalogCpsUsageOptions &options) {
    if (!registry_record.is_object() || !catalog_record.is_object())
        return std::unexpected(invalid_record(package, "Registry and catalog records must be objects"));

    const auto name = registry_record.find("name");
    if (name != registry_record.end() &&
        (!name->is_string() || name->get<string>() != package.name))
        return std::unexpected(invalid_record(package, "Registry name does not match the loaded CPS package"));

    Strings names;
    if (!options.component.empty()) {
        names.push_back(options.component);
    } else {
        const auto selected = registry_record.find("selected_component");
        if (selected != registry_record.end() && !selected->is_null()) {
            if (!selected->is_string())
                return std::unexpected(invalid_record(package, "Registry selected_component must be a string"));
            const auto component = selected->get<string>();
            if (!component.empty()) names.push_back(component);
        }
        if (names.empty() && registry_record.contains("component") && registry_record.at("component").is_object()) {
            const auto& component = registry_record.at("component");
            if (component.contains("name") && component.at("name").is_string() && !component.at("name").get_ref<const string&>().empty()) names.push_back(component.at("name").get<string>());
        }
        if (names.empty()) names = package.default_components;
    }
    if (names.empty())
        return std::unexpected(invalid_record(package, "No CPS component was selected or declared as a default"));

    Json result = Json::object();
    result["registry"] = registry_record;
    result["material"] = nullptr;
    const auto material = catalog_record.find("material");
    if (material != catalog_record.end()) result["material"] = *material;
    result["abi"] = nullptr;
    const auto abi = catalog_record.find("abi");
    if (abi != catalog_record.end()) result["abi"] = *abi;
    result["descriptor"] = nullptr;
    if (local_reference(package.descriptor))
        result["descriptor"] = package.descriptor.generic_string();

    result["components"] = Json::array();
    auto configuration = options.configuration;
    if (configuration.empty() && registry_record.contains("component") && registry_record.at("component").is_object() &&
        registry_record.at("component").contains("configuration") && registry_record.at("component").at("configuration").is_string())
        configuration = registry_record.at("component").at("configuration").get<string>();
    for (const auto &component : names) {
        auto selected = cps::select_component(package, component, options.preferences, configuration);
        if (!selected) return std::unexpected(selected.error());
        auto usage = cps::component_usage(package, *selected, options.language, options.windows);
        if (!usage) return std::unexpected(usage.error());
        Json entry = Json::object();
        entry["name"] = selected->name;
        entry["configuration"] = selected->configuration;
        entry["usage"] = cps::usage_json(*usage);
        result["components"].push_back(std::move(entry));
    }
    return result;
}

} // namespace cx
