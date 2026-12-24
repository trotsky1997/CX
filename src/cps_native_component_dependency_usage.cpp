// SPDX-License-Identifier: Apache-2.0
#include "cps_native_component_dependency_usage.hpp"

#include <utility>

namespace cx::cps {
namespace {

const Json* member(const Json& value, const string& key) {
    if (!value.is_object()) return nullptr;
    const auto it = value.find(key);
    return it == value.end() ? nullptr : &*it;
}

void copy_fields(Json& target, const Json& source,
                 std::initializer_list<const char*> fields) {
    for (const auto* field : fields) {
        if (const auto* value = member(source, field)) target[field] = *value;
    }
}

NativeComponentDependencyUsage project_node(const ComponentTreeNode& node,
                                            const Json& packages,
                                            std::optional<std::size_t> parent) {
    NativeComponentDependencyUsage entry;
    entry.id = node.id;
    entry.package = node.package;
    entry.component = node.component;
    entry.configuration = node.configuration;
    entry.parent = parent;
    entry.optional = node.optional;
    entry.missing = node.missing;
    entry.reason = node.reason;
    entry.repeated = node.repeated;
    entry.cycle = node.cycle;
    entry.depth_limited = node.depth_limited;
    entry.selected = node.selected;

    const auto* package = member(packages, node.package);
    const auto* components = package ? member(*package, "components") : nullptr;
    const auto* component = member(node.selected, "attributes");
    if (!component || !component->is_object())
        component = components ? member(*components, node.component) : nullptr;
    if (component && component->is_object()) {
        entry.public_component = *component;
        copy_fields(entry.compile, *component,
                    {"includes", "embeds", "definitions", "compile_flags", "compile_features"});
        copy_fields(entry.link, *component,
                    {"location", "link_location", "link_libraries", "link_flags", "link_features", "link_languages", "runtime_files"});
    }
    return entry;
}

} // namespace

NativeComponentDependencyReport native_component_dependency_usage(
    const ComponentTree& tree, const Json& public_packages) {
    NativeComponentDependencyReport report;
    struct Pending {
        const ComponentTreeNode* node;
        std::optional<std::size_t> parent;
    };
    std::vector<Pending> pending;
    for (auto it = tree.roots.rbegin(); it != tree.roots.rend(); ++it)
        pending.push_back({&*it, std::nullopt});

    while (!pending.empty()) {
        const auto current = pending.back();
        pending.pop_back();
        const auto index = report.entries.size();
        report.entries.push_back(project_node(*current.node, public_packages, current.parent));
        if (current.parent) report.entries[*current.parent].children.push_back(index);
        else report.roots.push_back(index);
        for (auto it = current.node->children.rbegin(); it != current.node->children.rend(); ++it)
            pending.push_back({&*it, index});
    }
    return report;
}

Json native_component_dependency_usage_json(const NativeComponentDependencyReport& report) {
    Json result = Json::object();
    result["roots"] = report.roots;
    result["entries"] = Json::array();
    for (const auto& entry : report.entries) {
        Json item = Json::object();
        item["id"] = entry.id;
        item["package"] = entry.package;
        item["component"] = entry.component;
        item["configuration"] = entry.configuration;
        item["parent"] = entry.parent ? Json(*entry.parent) : Json(nullptr);
        item["children"] = entry.children;
        item["optional"] = entry.optional;
        item["missing"] = entry.missing;
        item["reason"] = entry.reason;
        item["repeated"] = entry.repeated;
        item["cycle"] = entry.cycle;
        item["depth_limited"] = entry.depth_limited;
        item["selected"] = entry.selected;
        item["public_component"] = entry.public_component ? *entry.public_component : Json(nullptr);
        item["compile"] = entry.compile;
        item["link"] = entry.link;
        result["entries"].push_back(std::move(item));
    }
    return result;
}

} // namespace cx::cps
