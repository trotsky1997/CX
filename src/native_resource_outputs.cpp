// SPDX-License-Identifier: Apache-2.0
#include "native_resource_outputs.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace cx {
namespace {

[[noreturn]] void invalid(const string &node, const string &message) {
    fail("native-resource-output", node + ": " + message);
}

string required_string(const Json &object, const char *key, const string &node) {
    if (!object.contains(key) || !object.at(key).is_string())
        invalid(node, string("expected string ") + key);
    const auto value = object.at(key).get<string>();
    if (value.empty() || value.find('\0') != string::npos)
        invalid(node, string("empty or invalid ") + key);
    return value;
}

string resource_name(string value, const string &node) {
    // Resource identifiers use portable package-relative paths.
    if (value.front() == '/' || value.find('\\') != string::npos ||
        value.find(':') != string::npos)
        invalid(node, "resource must be a relative POSIX path");
    size_t start = 0;
    while (start <= value.size()) {
        const auto end = value.find('/', start);
        const auto part = value.substr(start, end == string::npos ? end : end - start);
        if (part.empty() || part == "." || part == "..")
            invalid(node, "resource contains an invalid path segment");
        if (end == string::npos) break;
        start = end + 1;
    }
    return value;
}

} // namespace

Json native_resource_outputs(const Plan &plan) {
    Json outputs = Json::array();
    std::set<std::pair<string, string>> identities;
    for (const auto &[id, node] : plan.nodes) {
        if (!node.cfg.is_object() || !node.cfg.contains("native")) continue;
        const auto &native = node.cfg.at("native");
        if (!native.is_object()) invalid(id, "native must be an object");
        if (!native.contains("resourceOutputs")) continue;
        const auto &declared = native.at("resourceOutputs");
        if (!declared.is_array()) invalid(id, "resourceOutputs must be an array");
        for (const auto &entry : declared) {
            if (!entry.is_object()) invalid(id, "resource output must be an object");
            const auto package = required_string(entry, "package", id);
            const auto resource = resource_name(required_string(entry, "resource", id), id);
            const auto kind = required_string(entry, "kind", id);
            const auto declared_path = required_string(entry, "path", id);
            if (!identities.emplace(package, resource).second)
                invalid(id, "duplicate package resource " + package + "/" + resource);
            const auto output_path = path(declared_path);
            const auto resolved = (output_path.is_absolute() ? output_path : node.dir / output_path)
                                      .lexically_normal();
            Json generator = nullptr;
            if (entry.contains("generator") && !entry.at("generator").is_null()) {
                const auto requested = required_string(entry, "generator", id);
                auto selected = plan.nodes.end();
                for (const auto &tool : node.tools) {
                    auto it = plan.nodes.find(tool);
                    if (it == plan.nodes.end() || (tool != requested && it->second.alias != requested)) continue;
                    if (selected != plan.nodes.end()) invalid(id, "ambiguous generator " + requested);
                    selected = it;
                }
                if (selected == plan.nodes.end()) invalid(id, "generator is not a declared tool of the consumer");
                if (!selected->second.is_host) invalid(id, "generator must be a host node");
                generator = {{"node", selected->first}, {"component", selected->second.alias}, {"role", "host"}};
            }
            outputs.push_back({{"consumer", id}, {"component", node.alias},
                               {"role", node.is_host ? "host" : "target"},
                               {"package", package}, {"resource", resource}, {"kind", kind},
                               {"declaredPath", declared_path}, {"path", u8(resolved)},
                               {"generator", std::move(generator)}});
        }
    }
    return {{"format", "cx-native-resource-outputs/1"}, {"target", plan.target.id},
            {"outputs", std::move(outputs)}};
}

} // namespace cx
