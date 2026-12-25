// SPDX-License-Identifier: Apache-2.0
#include "capnp_artifacts.hpp"
#include <limits>
namespace cx {
namespace {
using State=::cx::model::impl::state;
using Value=::cx::model::impl::value;
struct JsonInput {
    State& state;
    std::size_t bytes=0;
    bool budget(std::size_t count) {
        if (count>state.config.max_bytes || bytes>state.config.max_bytes-count) {
            state.error("input_too_large","The artifact report exceeds the configured input byte limit"); return false;
        }
        bytes+=count; return true;
    }
    Value convert(const nlohmann::json& input) {
        if (state.failure.truncated || !state.depth() || !budget(1)) return nullptr;
        if (input.is_null()) return nullptr;
        if (input.is_boolean()) return input.get<bool>();
        if (input.is_number_unsigned()) return input.get<std::uint64_t>();
        if (input.is_number_integer()) return input.get<std::int64_t>();
        if (input.is_number_float()) return input.get<double>();
        if (input.is_string()) {
            const auto& text=input.get_ref<const std::string&>();
            if (!budget(text.size())) return nullptr;
            return text;
        }
        if (input.is_array()) {
            if (!state.items(input.size())) return nullptr;
            ::cx::model::impl::array output; output.reserve(input.size());
            for (std::size_t i=0;i<input.size() && !state.failure.truncated;++i) {
                ::cx::model::impl::scope at(state,i); output.push_back(convert(input[i]));
            }
            return output;
        }
        if (input.is_object()) {
            if (!state.items(input.size())) return nullptr;
            ::cx::model::impl::object output;
            for (auto at=input.begin();at!=input.end() && !state.failure.truncated;++at) {
                ::cx::model::impl::scope field(state,at.key());
                if (!budget(at.key().size())) break;
                output.emplace(at.key(),convert(at.value()));
            }
            return output;
        }
        state.error("json_type","The artifact report contains a non-JSON value"); return nullptr;
    }
};
}
model::result<BuildArtifactReport> parse_artifact_report(const nlohmann::json& input, model::options options) {
    State state{options}; JsonInput source{state}; auto value=source.convert(input);
    if (state.count) return std::unexpected(std::move(state.failure));
    return ::cx::model::validate<BuildArtifactReport>(value,options);
}
nlohmann::json artifact_report_json(const BuildArtifactReport& report) {
    nlohmann::json artifacts=nlohmann::json::array();
    for (const auto& artifact:report.artifacts) {
        nlohmann::json item={{"node",artifact.node},{"component",artifact.component},
            {"package",artifact.package},{"version",artifact.version},{"cpp",artifact.cpp},
            {"kind",artifact.kind},{"path",artifact.path},{"configuration",artifact.configuration},
            {"role",artifact.role},{"target",artifact.target},{"targetTriple",artifact.target_triple},
            {"sourceKind",artifact.source_kind},{"sourceDirectory",artifact.source_directory},
            {"workspaceMember",artifact.workspace_member}};
        if (artifact.link_status) item["linkStatus"]=*artifact.link_status;
        if (artifact.state) item["state"]=*artifact.state;
        artifacts.push_back(std::move(item));
    }
    nlohmann::json result={{"format",report.format},{"command",report.command},{"status",report.status},{"ok",report.ok},
        {"workspace",report.workspace},{"target",report.target},{"targetTriple",report.target_triple},
        {"configuration",report.configuration},{"artifacts",std::move(artifacts)}};
    if (report.graph) {
        nlohmann::json nodes=nlohmann::json::array();
        for (const auto& node:report.graph->nodes)
            nodes.push_back({{"id",node.id},{"kind",node.kind},{"role",node.role},{"package",node.package},
                {"dependencies",node.dependencies},{"runtimeDependencies",node.runtime_dependencies},{"tools",node.tools}});
        result["graph"]={{"edgeModel",report.graph->edge_model},{"roots",report.graph->roots},{"nodes",std::move(nodes)}};
    }
    return result;
}
model::result<Buffer> encode_artifact_report(const nlohmann::json& input, model::capnp::CodecOptions options) {
    auto report=parse_artifact_report(input,options.model);
    if (!report) return std::unexpected(std::move(report.error()));
    return ::cx::model::capnp::encode_model(*report,options);
}
model::result<BuildArtifactReport> decode_artifact_report(Bytes input, model::capnp::CodecOptions options) {
    return ::cx::model::capnp::decode_model<BuildArtifactReport>(input,options);
}
model::result<nlohmann::json> decode_artifact_report_json(Bytes input, model::capnp::CodecOptions options) {
    auto report=decode_artifact_report(input,options);
    if (!report) return std::unexpected(std::move(report.error()));
    return artifact_report_json(*report);
}
} // namespace cx
