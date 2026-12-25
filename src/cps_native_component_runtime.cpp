// SPDX-License-Identifier: Apache-2.0
#include "cps_native_component_runtime.hpp"
#include <algorithm>
#include <map>
#include <set>
#include <stdexcept>

namespace cx::cps {
namespace {

string role_kind(NativeComponentRole role) {
    switch (role) {
    case NativeComponentRole::interface_: return "interface";
    case NativeComponentRole::static_: return "static";
    case NativeComponentRole::shared: return "shared";
    case NativeComponentRole::tool: return "tool";
    case NativeComponentRole::executable_: return "app";
    }
    throw std::invalid_argument("Unknown native component role");
}

Path normalized(const Path& path) {
    return path.lexically_normal();
}

void require(bool condition, const string& message) {
    if (!condition) throw std::invalid_argument(message);
}

bool same_path(const Path& a, const Path& b, bool windows) {
    auto left = u8(normalized(a));
    auto right = u8(normalized(b));
    if (windows) {
        auto fold = [](char c) {
            return c >= 'A' && c <= 'Z' ? char(c + ('a' - 'A')) : c;
        };
        std::transform(left.begin(), left.end(), left.begin(), fold);
        std::transform(right.begin(), right.end(), right.begin(), fold);
    }
    return left == right;
}

} // namespace

NativeComponentRuntimeResult native_component_runtime_plan(
    const NativeComponentRuntimeGraph& graph, const Json& report,
    const RuntimePlan& candidate, const RuntimePlanOptions& options) {
    try {
        require(!graph.configuration.empty() && !graph.target.empty(),
                "Configuration and target are required");
        require(!options.destination_directory.empty(), "Destination is required");
        require(options.configuration == graph.configuration &&
                candidate.configuration == graph.configuration,
                "Runtime configuration mismatch");
        require(options.target.is_object() && candidate.target == options.target &&
                options.target.value("id", string{}) == graph.target,
                "Runtime target mismatch");
        require(report.is_object() && report.value("format", string{}) == "cx-build-artifacts/1" &&
                report.value("ok", false) && report.value("status", string{}) == "produced",
                "A successful native artifact report is required");
        require(report.value("configuration", string{}) == graph.configuration &&
                report.value("target", string{}) == graph.target,
                "Artifact report configuration or target mismatch");
        require(report.contains("artifacts") && report.at("artifacts").is_array(),
                "Artifact report has no artifacts array");

        std::map<string, const NativeComponentRuntimeNode*> nodes;
        for (const auto& node : graph.nodes) {
            require(!node.id.empty() && nodes.emplace(node.id, &node).second,
                    "Empty or duplicate native component ID: " + node.id);
        }
        std::map<string, const Json*> artifacts;
        for (const auto& artifact : report.at("artifacts")) {
            require(artifact.is_object(), "Invalid artifact record");
            const auto id = artifact.value("node", string{});
            require(!id.empty() && artifacts.emplace(id, &artifact).second,
                    "Empty or duplicate artifact ID: " + id);
        }

        std::set<string> visited;
        std::vector<string> pending(graph.roots.begin(), graph.roots.end());
        require(!pending.empty(), "At least one native component root is required");
        std::set<string> roots(graph.roots.begin(), graph.roots.end());
        std::vector<Path> required;
        while (!pending.empty()) {
            auto id = std::move(pending.back());
            pending.pop_back();
            if (!visited.insert(id).second) continue;
            auto found = nodes.find(id);
            require(found != nodes.end(), "Unknown native component: " + id);
            const auto& node = *found->second;
            // Build tools are host-side dependencies. An explicitly requested
            // tool can still have target runtime dependencies.
            if (node.role == NativeComponentRole::tool && !roots.count(id)) continue;
            for (const auto& dep : node.dependencies) pending.push_back(dep);
            if (node.role == NativeComponentRole::interface_) continue;
            auto artifact = artifacts.find(id);
            require(artifact != artifacts.end(), "Missing native artifact: " + id);
            const auto& a = *artifact->second;
            const auto kind=a.value("kind",string{});
            const bool kind_matches=node.role==NativeComponentRole::executable_
                ? (kind=="app" || kind=="executable" || kind=="test")
                : kind==role_kind(node.role);
            require(kind_matches &&
                    a.value("configuration", string{}) == graph.configuration &&
                    a.value("target", string{}) == graph.target &&
                    a.value("role", string{}) == "target" &&
                    path(a.value("path", string{})).is_absolute() &&
                    !path(a.value("path", string{})).filename().empty(),
                    "Native artifact metadata mismatch: " + id);
            if (a.contains("linkStatus"))
                require(a.at("linkStatus") == "linked" || a.at("linkStatus")=="reused" ||
                        a.at("linkStatus")=="produced" || a.at("linkStatus")=="success" || a.at("linkStatus")=="cached",
                        "Artifact has no successful output observation: " + id);
            if (node.role != NativeComponentRole::shared) continue;
            require(node.installed_runtime.is_absolute() &&
                    !node.installed_runtime.filename().empty(),
                    "Absolute installed runtime path required: " + id);
            if (!node.installed_link.empty()) {
                require(node.installed_link.is_absolute(), "Absolute link path required: " + id);
                if (options.windows && node.installed_link.extension() == Path(".lib"))
                    require(!same_path(node.installed_runtime, node.installed_link, true),
                            "Import library cannot be a runtime image: " + id);
            }
            if (options.windows) {
                auto ext = u8(node.installed_runtime.extension());
                std::transform(ext.begin(), ext.end(), ext.begin(), [](char c) {
                    return c >= 'A' && c <= 'Z' ? char(c + ('a' - 'A')) : c;
                });
                require(ext == ".dll", "Windows shared runtime must be a DLL: " + id);
            }
            required.push_back(normalized(node.installed_runtime));
        }

        RuntimePlan result;
        result.configuration = candidate.configuration;
        result.target = candidate.target;
        for (const auto& source : required) {
            const RuntimeFile* match = nullptr;
            for (const auto& file : candidate.files) {
                if (!same_path(file.source, source, options.windows)) continue;
                require(!match, "Duplicate CPS runtime source: " + u8(source));
                match = &file;
            }
            require(match && match->source.is_absolute(),
                    "Installed runtime missing from resolved CPS usage: " + u8(source));
            const auto destination = normalized(options.destination_directory / match->source.filename());
            require(same_path(match->destination, destination, options.windows),
                    "Unexpected CPS runtime destination: " + u8(match->destination));
            bool duplicate = false;
            for (const auto& existing : result.files) {
                if (same_path(existing.source, match->source, options.windows)) {
                    duplicate = true;
                    break;
                }
                require(!same_path(existing.destination, destination, options.windows),
                        "Runtime destination collision: " + u8(destination));
            }
            if (!duplicate) result.files.push_back({match->source, match->destination});
        }
        std::sort(result.files.begin(), result.files.end(), [](const RuntimeFile& a, const RuntimeFile& b) {
            return u8(a.destination) < u8(b.destination);
        });
        for (const auto& file : result.files) {
            const auto directory = file.source.parent_path();
            bool found = false;
            for (const auto& existing : result.search_directories)
                if (same_path(existing, directory, options.windows)) found = true;
            if (!found) result.search_directories.push_back(directory);
        }
        return {std::move(result), {}};
    } catch (const std::exception& error) {
        return {std::nullopt, error.what()};
    }
}

} // namespace cx::cps
