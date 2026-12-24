// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"

namespace cx {
// Product metadata from a completed native build. This describes the actual
// linked outputs; it is separate from compiler evidence and input identities.
inline Json native_artifact_report(const Plan &plan, const Compiler &compiler,
                                  const Options &options,
                                  const std::map<string, Path> &products,
                                  const std::map<string, string> &link_status,
                                  const Json &resource_staging = Json::object()) {
    const string configuration = options.release ? "release" : "dev";
    Json artifacts = Json::array(),graph_nodes=Json::array();
    for(const auto& [id,node]:plan.nodes) {
        const auto native=node.cfg.value("native",Json::object());
        graph_nodes.push_back({{"id",id},{"kind",native.value("kind",node.cfg.contains("installedCps")?string("installed"):string("interface"))},
            {"role",node.is_host?"host":"target"},{"dependencies",node.deps},{"runtimeDependencies",node.deps},
            {"tools",node.tools},{"package",node.cfg.value("name",string{})}});
    }
    for (const auto &[id, output] : products) {
        if (output.empty()) continue;
        const auto &node = plan.nodes.at(id);
        const auto &native = node.cfg.at("native");
        string member = u8(node.dir.lexically_relative(plan.root));
        for (char &character : member)
            if (character == '\\') character = '/';
        Json artifact = {{"node", id},
                         {"component", node.alias},
                         {"package", node.cfg.at("name")},
                         {"version", node.cfg.at("version")},
                         {"cpp", node.cfg.at("cpp")},
                         {"kind", native.at("kind")},
                         {"path", u8(fs::absolute(output).lexically_normal())},
                         {"configuration", configuration},
                         {"role", node.is_host ? "host" : "target"},
                         {"target", node.is_host ? host().id : plan.target.id},
                         {"targetTriple", node.is_host ? string{} : compiler.triple},
                         {"sourceKind", node.registry.is_null() ? "workspace" : "registry"},
                         {"sourceDirectory", u8(fs::absolute(node.dir).lexically_normal())},
                         {"workspaceMember", member}};
        const auto state = link_status.find(id);
        if (state != link_status.end()) {
            artifact["linkStatus"] = state->second;
            if(state->second=="linked") artifact["state"]="produced";
            else if(state->second=="cached") artifact["state"]="reused";
        }
        for (const auto &stage : resource_staging.value("applications", Json::array()))
            if (stage.at("application") == id) artifact["resourceStaging"] = stage;
        artifacts.push_back(std::move(artifact));
    }
    Json report{{"format", "cx-build-artifacts/1"},
            {"command", "build"},
            {"status", "produced"},
            {"ok", true},
            {"workspace", u8(fs::absolute(plan.root).lexically_normal())},
            {"target", plan.target.id},
            {"targetTriple", compiler.triple},
            {"configuration", configuration},
            {"artifacts", std::move(artifacts)},
            {"graph",{{"nodes",std::move(graph_nodes)},{"roots",plan.roots},{"edgeModel","native-plan-deps"}}}};
    if (!resource_staging.empty()) report["resourceStaging"] = resource_staging;
    return report;
}
}
