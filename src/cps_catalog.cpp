// SPDX-License-Identifier: Apache-2.0
#include "cps_catalog.hpp"

#include <set>
#include <algorithm>
#include <string>
#include <utility>

namespace cx::cps {
namespace {

string stable_id(const string& registry, const string& /*snapshot*/,
                 const string& package, const string& component,
                 const string& configuration, const string& version) {
    // Length-prefix fields so arbitrary descriptor text cannot create collisions.
    string id = "cps:";
    const auto append = [&id](const string& value) {
        id += std::to_string(value.size());
        id += ':';
        id += value;
        id += '|';
    };
    append(registry);
    append(package);
    append(component);
    append(configuration);
    append(version);
    return id;
}

Json strings_json(const Strings& values) {
    Json result = Json::array();
    for (const auto& value : values) result.push_back(value);
    return result;
}

} // namespace

Result<Json> collect_catalog(const std::vector<Package>& packages,
                             const string& registry,
                             const string& snapshot) {
    Json records = Json::array();
    std::set<string> ids;

    for (const auto& package : packages) {
        if (package.name.empty())
            return std::unexpected(Error{"catalog-package-name", "CPS package name is empty", package.descriptor});

        Strings components = package.default_components;
        for (auto it = package.components.begin(); it != package.components.end(); ++it) {
            const string name = it.key();
            if (std::find(components.begin(), components.end(), name) == components.end())
                components.push_back(name);
        }
        if (components.empty()) components.push_back("");

        Strings configurations = package.configurations;
        if (configurations.empty()) configurations.push_back("");

        for (const auto& component : components) {
            for (const auto& configuration : configurations) {
                auto mapped = registry_package(package, component, configuration);
                if (!mapped) return std::unexpected(mapped.error());

                const string id = stable_id(registry, snapshot, package.name,
                                            component, configuration, package.version);
                if (!ids.insert(id).second)
                    return std::unexpected(Error{"catalog-duplicate-id", "Duplicate CPS catalog identity", package.descriptor});

                Json dependencies = Json::array();
                Json component_data = Json::object();
                // Use the same configured attributes as registry_package.
                // Raw descriptor data remains in variant.cps.
                if (!component.empty())
                    component_data = mapped->at("component").at("attributes");
                if (component_data.is_object()) {
                    for (const char* key : {"requires", "dependencies"}) {
                        if (component_data.contains(key)) {
                            const Json& deps = component_data.at(key);
                            if (deps.is_array()) for (const auto& dep : deps) dependencies.push_back(dep);
                            else dependencies.push_back(deps);
                        }
                    }
                }

                Json variant = Json::object();
                variant["component"] = component;
                variant["configuration"] = configuration;
                variant["descriptor"] = u8(package.descriptor);
                variant["prefix"] = u8(package.prefix);
                variant["native_identity"] = id;
                variant["cps"] = package_json(package);
                variant["material_declaration"] = false;
                variant["declaration_kind"] = "metadata-only";
                if (!component.empty()) variant["component_data"] = component_data;

                Json record = Json::object();
                record["schema"] = "cx-upstream-record/1";
                record["id"] = id;
                record["provider"] = "cps";
                record["registry"] = registry;
                record["snapshot"] = snapshot;
                record["name"] = package.name;
                record["version"] = package.version;
                record["native_id"] = id;
                record["revision"] = Json::object();
                record["variant"] = std::move(variant);
                record["dependencies"] = std::move(dependencies);
                record["metadata"] = Json::object();
                record["metadata"]["package_schema"] = "cx-package/1";
                record["metadata"]["registry_package"] = std::move(*mapped);
                records.push_back(std::move(record));
            }
        }
    }
    return records;
}

} // namespace cx::cps
