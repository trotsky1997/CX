// SPDX-License-Identifier: Apache-2.0
#include "catalog_dependency_component_projection.hpp"

#include <set>

namespace cx {
namespace {

Json member_or(const Json &value, const char *key, const Json &fallback) {
    if (!value.is_object()) return fallback;
    const auto it = value.find(key);
    return it == value.end() ? fallback : *it;
}

void project_dependency(Json &edges, const std::set<string> &packages,
                        const Json &component, const Json &dependency,
                        const Json &key) {
    Json constraint = dependency;
    if (!constraint.is_object()) {
        constraint = Json::object();
        constraint["version"] = dependency;
    }
    const Json name = member_or(constraint, "name", key);
    const bool present = name.is_string() &&
        packages.count(name.get<string>()) != 0;
    Json optional = member_or(constraint, "optional", false);
    if (!constraint.contains("optional") && constraint.contains("required") &&
        constraint["required"].is_boolean()) {
        optional = !constraint["required"].get<bool>();
    }
    Json edge = Json::object();
    edge["component"] = component;
    edge["name"] = name;
    edge["version"] = member_or(constraint, "version", nullptr);
    edge["platform"] = member_or(constraint, "platform", nullptr);
    edge["optional"] = optional;
    edge["required"] = optional.is_boolean() ? Json(!optional.get<bool>()) : Json(nullptr);
    edge["unresolved"] = !present;
    edge["constraint"] = dependency;
    edges.push_back(edge);
}

} // namespace

Json catalog_dependency_component_projection(const Json &catalog_record,
                                             const Json &loaded_records) {
    std::set<string> packages;
    auto add_package = [&packages](const Json &record) {
        const Json name = member_or(record, "name", nullptr);
        if (name.is_string()) packages.insert(name.get<string>());
    };
    add_package(catalog_record);
    if (loaded_records.is_array() || loaded_records.is_object()) {
        for (const auto &record : loaded_records) add_package(record);
    }

    Json edges = Json::array();
    const auto package_dependencies=member_or(catalog_record,"dependencies",nullptr);
    if(package_dependencies.is_array()) for(const auto& dependency:package_dependencies)
        project_dependency(edges,packages,nullptr,dependency,nullptr);
    else if(package_dependencies.is_object()) for(auto dep=package_dependencies.begin();dep!=package_dependencies.end();++dep)
        project_dependency(edges,packages,nullptr,dep.value(),dep.key());
    const Json components = member_or(catalog_record, "components", nullptr);
    if (!components.is_object()) return edges;
    for (auto it = components.begin(); it != components.end(); ++it) {
        const Json dependencies = member_or(it.value(), "dependencies", nullptr);
        if (dependencies.is_array()) {
            for (const auto &dependency : dependencies) {
                project_dependency(edges, packages, it.key(), dependency, nullptr);
            }
        } else if (dependencies.is_object()) {
            for (auto dep = dependencies.begin(); dep != dependencies.end(); ++dep) {
                project_dependency(edges, packages, it.key(), dep.value(), dep.key());
            }
        }
    }
    return edges;
}

} // namespace cx
