// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "capnp_model.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>
namespace cx::model::build_artifacts {
namespace cp=::cx::model::capnp;
struct Artifact {
    std::string node,component,package,version;
    std::uint32_t cpp=0;
    std::string kind,path,configuration,role,target,target_triple,source_kind,source_directory,workspace_member;
    std::optional<std::string> link_status, state;
    static constexpr auto cx_capnp() {
        return cp::wire_schema({1,15},
            cp::pointer_field(0,0,::cx::model::field<&Artifact::node>("node").length(1,4096)),
            cp::pointer_field(1,1,::cx::model::field<&Artifact::component>("component").length(1,4096)),
            cp::pointer_field(2,2,::cx::model::field<&Artifact::package>("package").length(1,4096)),
            cp::pointer_field(3,3,::cx::model::field<&Artifact::version>("version").length(1,256)),
            cp::scalar_field(4,0,::cx::model::field<&Artifact::cpp>("cpp").range(11,99)),
            cp::pointer_field(5,4,::cx::model::field<&Artifact::kind>("kind").length(1,256)),
            cp::pointer_field(6,5,::cx::model::field<&Artifact::path>("path").length(1,32768)),
            cp::pointer_field(7,6,::cx::model::field<&Artifact::configuration>("configuration").length(1,64)),
            cp::pointer_field(8,7,::cx::model::field<&Artifact::role>("role").length(1,64)),
            cp::pointer_field(9,8,::cx::model::field<&Artifact::target>("target").length(1,256)),
            cp::pointer_field(10,9,::cx::model::field<&Artifact::target_triple>("targetTriple").length(0,2048)),
            cp::pointer_field(11,10,::cx::model::field<&Artifact::source_kind>("sourceKind").length(1,64)),
            cp::pointer_field(12,11,::cx::model::field<&Artifact::source_directory>("sourceDirectory").length(1,32768)),
            cp::pointer_field(13,12,::cx::model::field<&Artifact::workspace_member>("workspaceMember").length(0,32768)),
            cp::pointer_field(14,13,::cx::model::field<&Artifact::link_status>("linkStatus").length(1,256).defaulted()),
            cp::pointer_field(15,14,::cx::model::field<&Artifact::state>("state").length(1,64).defaulted()));
    }
    static constexpr auto cx_fields() { return cx_capnp().model_fields(); }
    static void cx_validate(const Artifact& value, ::cx::model::issues& issues) {
        if (value.configuration!="dev" && value.configuration!="release") issues.add("configuration","artifact_configuration","Expected dev or release configuration");
        if (value.role!="host" && value.role!="target") issues.add("role","artifact_role","Expected host or target role");
        if (value.state && *value.state!="produced" && *value.state!="reused")
            issues.add("state","artifact_state","Expected produced or reused artifact state");
        if (value.source_kind!="workspace" && value.source_kind!="registry") issues.add("sourceKind","artifact_source_kind","Expected workspace or registry source kind");
    }
    bool operator==(const Artifact&) const=default;
};
// The native build report includes an ordinary owning dependency graph.
// Append optional graph metadata so reports from the original wire layout
// retain their previous field ordinals and absence semantics.
struct GraphNode {
    std::string id,kind,role,package;
    std::vector<std::string> dependencies,runtime_dependencies,tools;
    static constexpr auto cx_capnp() {
        return cp::wire_schema({0,7},
            cp::pointer_field(0,0,::cx::model::field<&GraphNode::id>("id").length(1,4096)),
            cp::pointer_field(1,1,::cx::model::field<&GraphNode::kind>("kind").length(1,256)),
            cp::pointer_field(2,2,::cx::model::field<&GraphNode::role>("role").length(1,64)),
            cp::pointer_field(3,3,::cx::model::field<&GraphNode::package>("package").length(0,4096)),
            cp::pointer_field(4,4,::cx::model::field<&GraphNode::dependencies>("dependencies")),
            cp::pointer_field(5,5,::cx::model::field<&GraphNode::runtime_dependencies>("runtimeDependencies")),
            cp::pointer_field(6,6,::cx::model::field<&GraphNode::tools>("tools")));
    }
    static constexpr auto cx_fields() { return cx_capnp().model_fields(); }
    bool operator==(const GraphNode&) const=default;
};
struct Graph {
    std::string edge_model;
    std::vector<GraphNode> nodes;
    std::vector<std::string> roots;
    static constexpr auto cx_capnp() {
        return cp::wire_schema({0,3},
            cp::pointer_field(0,0,::cx::model::field<&Graph::edge_model>("edgeModel").length(1,256)),
            cp::pointer_field(1,1,::cx::model::field<&Graph::nodes>("nodes")),
            cp::pointer_field(2,2,::cx::model::field<&Graph::roots>("roots")));
    }
    static constexpr auto cx_fields() { return cx_capnp().model_fields(); }
    bool operator==(const Graph&) const=default;
};
struct Report {
    std::string format="cx-build-artifacts/1";
    std::string command="build";
    std::string status="produced";
    bool ok=true;
    std::string workspace,target,target_triple,configuration;
    std::vector<Artifact> artifacts;
    std::optional<Graph> graph;
    static constexpr auto cx_capnp() {
        return cp::wire_schema({1,9},
            cp::pointer_field(0,0,::cx::model::field<&Report::format>("format").length(1,64)),
            cp::pointer_field(1,1,::cx::model::field<&Report::command>("command").length(1,64)),
            cp::pointer_field(2,2,::cx::model::field<&Report::status>("status").length(1,64)),
            cp::scalar_field(3,0,::cx::model::field<&Report::ok>("ok"),true),
            cp::pointer_field(4,3,::cx::model::field<&Report::workspace>("workspace").length(1,32768)),
            cp::pointer_field(5,4,::cx::model::field<&Report::target>("target").length(1,256)),
            cp::pointer_field(6,5,::cx::model::field<&Report::target_triple>("targetTriple").length(0,2048)),
            cp::pointer_field(7,6,::cx::model::field<&Report::configuration>("configuration").length(1,64)),
            cp::pointer_field(8,7,::cx::model::field<&Report::artifacts>("artifacts")),
            cp::pointer_field(9,8,::cx::model::field<&Report::graph>("graph").defaulted()));
    }
    static constexpr auto cx_fields() { return cx_capnp().model_fields(); }
    static void cx_validate(const Report& value, ::cx::model::issues& issues) {
        if (value.format!="cx-build-artifacts/1") issues.add("format","artifact_report_format","Expected cx-build-artifacts/1");
        if (value.command!="build") issues.add("command","artifact_report_command","Expected a build artifact report");
        if (value.status!="produced") issues.add("status","artifact_report_status","Expected produced build outputs");
        if (!value.ok) issues.add("ok","artifact_report_status","Expected a successful artifact report");
        if (value.configuration!="dev" && value.configuration!="release") issues.add("configuration","artifact_configuration","Expected dev or release configuration");
    }
    bool operator==(const Report&) const=default;
};
} // namespace cx::model::build_artifacts
