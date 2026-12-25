// SPDX-License-Identifier: Apache-2.0
#include "catalog_cps_usage.hpp"
#include "cps_conditional_usage.hpp"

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

    // Compare exact observed coordinates, not version compatibility. Partial
    // metadata may omit identity fields but may not contradict the descriptor.
    const auto matches = [&](const Json& record) {
        for (const auto& [key, expected] : {std::pair{"name", package.name},
                                           std::pair{"version", package.version}}) {
            const auto value = record.find(key);
            if (value != record.end() && (!value->is_string() || value->get<string>() != expected))
                return false;
        }
        return true;
    };
    if (!matches(registry_record))
        return std::unexpected(invalid_record(package, "Registry name/version does not match the loaded CPS package"));
    if (!matches(catalog_record))
        return std::unexpected(invalid_record(package, "Catalog name/version does not match the loaded CPS package"));
    const auto identity = catalog_record.find("identity");
    if (identity != catalog_record.end() && (!identity->is_object() || !matches(*identity)))
        return std::unexpected(invalid_record(package, "Catalog identity does not match the loaded CPS package"));

    // The same package/version can have more than one installed descriptor.
    // Match each explicitly supplied producer coordinate using its exact path
    // spelling, without opening or resolving paths.
    const auto descriptor_matches = [&](const Json& record, const string& expected) {
        if (!record.is_object()) return true;
        const auto descriptor = record.find("descriptor");
        return descriptor == record.end() ||
            (descriptor->is_string() && descriptor->get<string>() == expected);
    };
    const auto provenance = registry_record.find("provenance");
    if (provenance != registry_record.end() && provenance->is_object()) {
        const auto native = package.descriptor.string();
        if (!descriptor_matches(*provenance, native) ||
            (provenance->contains("source") && !descriptor_matches(provenance->at("source"), native)))
            return std::unexpected(invalid_record(package, "Registry descriptor does not match the loaded CPS package"));
    }
    const auto generic = u8(package.descriptor);
    if ((catalog_record.contains("variant") && !descriptor_matches(catalog_record.at("variant"), generic)) ||
        (identity != catalog_record.end() && identity->contains("variant") &&
         !descriptor_matches(identity->at("variant"), generic)))
        return std::unexpected(invalid_record(package, "Catalog descriptor does not match the loaded CPS package"));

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
        cps::ResolveOptions condition_options;
        condition_options.language = options.language;
        condition_options.target = options.target;
        selected = cps::conditional_usage(package, *selected, condition_options);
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
