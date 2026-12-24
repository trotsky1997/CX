// SPDX-License-Identifier: Apache-2.0
#include "editor_project_context_selection.hpp"

#include <limits>
#include <utility>

namespace cx::editor {
namespace {
Json descriptor(Json project) {
    if (project.is_object()) for (const char* field : {"snapshot", "selected", "projectSelection"}) project.erase(field);
    return project;
}

string required_name(const Json& request, const char* key) {
    if (!request.is_object() || !request.contains(key) ||
        !request.at(key).is_string() || request.at(key).get_ref<const string&>().empty()) {
        throw RpcFault(-32602, string(key) + " must be a nonempty string");
    }
    return request.at(key).get<string>();
}

bool same_selection(const std::optional<SelectedProjectContext>& a,
                    const std::optional<SelectedProjectContext>& b) {
    if (!a || !b) return !a && !b;
    return a->target == b->target && a->configuration == b->configuration &&
           a->source == b->source && a->compile_context == b->compile_context;
}

std::optional<SelectedProjectContext> find_context(
    const Json& project, const string& target, const string& configuration,
    const std::optional<string>& source) {
    if (!project.is_object() || !project.contains("contexts") ||
        !project.at("contexts").is_array()) return std::nullopt;

    std::optional<SelectedProjectContext> match;
    for (const auto& entry : project.at("contexts")) {
        if (!entry.is_object() || !entry.contains("target") ||
            !entry.at("target").is_string() || entry.at("target") != target ||
            !entry.contains("configuration") || !entry.at("configuration").is_string() ||
            entry.at("configuration") != configuration) continue;
        if (!entry.contains("source") || !entry.at("source").is_string()) continue;
        const string document = entry.at("source").get<string>();
        if (document.empty() || (source && document != *source)) continue;
        // Reject duplicate identities, including unsupported duplicates.
        if (match) return std::nullopt;
        if (entry.contains("supported") &&
            (!entry.at("supported").is_boolean() || !entry.at("supported").get<bool>())) {
            // An explicitly unsupported matching entry cannot be selected.
            return std::nullopt;
        }
        if (!entry.contains("compileContext") || !entry.at("compileContext").is_object())
            return std::nullopt;
        match = SelectedProjectContext{target, configuration, document, entry.at("compileContext")};
    }
    return match;
}

} // namespace

void ProjectContextSelection::invalidate(Session& session, bool advance_snapshot) {
    if (advance_snapshot && session.snapshot == std::numeric_limits<std::uint64_t>::max())
        throw RpcFault(-32603, "Workspace snapshot exhausted");
    // These values are derived from the previous compile context. Open editor
    // documents and their text remain intact.
    session.facts = Json::object();
    session.provider_facts = Json::object();
    session.analyzer_materials = Json::array();
    session.local_documents = Json::object();
    session.workspace_diagnostic_results = Json::object();
    session.semantic_tokens.clear();
    if (advance_snapshot) ++session.snapshot;
}

bool ProjectContextSelection::synchronize(Session& session, bool advance_snapshot) {
    if (!project_) return false;
    if (*project_ == descriptor(session.project_context)) return false;
    // Copy before invalidating so allocation failure leaves the old state intact.
    Json next = descriptor(session.project_context);
    invalidate(session, advance_snapshot);
    selected_.reset();
    project_ = std::move(next);
    return true;
}

std::optional<SelectedProjectContext> ProjectContextSelection::current(const Session& session) const {
    if (!project_ || *project_ != descriptor(session.project_context)) return std::nullopt;
    return selected_;
}

std::optional<SelectedProjectContext> ProjectContextSelection::select(
    Session& session, const Json& request, std::optional<std::uint64_t> expected_snapshot) {
    if (!request.is_object()) throw RpcFault(-32602, "Selection params must be an object");
    bool enabled = true;
    if (request.contains("selected")) {
        if (!request.at("selected").is_boolean())
            throw RpcFault(-32602, "selected must be a boolean");
        enabled = request.at("selected").get<bool>();
    }
    string target, configuration;
    std::optional<string> source;
    if (enabled) {
        target = required_name(request, "target");
        configuration = required_name(request, "configuration");
        if (request.contains("source")) source = required_name(request, "source");
    }
    synchronize(session);
    if (expected_snapshot && *expected_snapshot != session.snapshot)
        throw RpcFault(-32802, "Workspace snapshot is stale");

    auto next = enabled ? find_context(session.project_context, target, configuration, source)
                        : std::optional<SelectedProjectContext>{};
    Json project = descriptor(session.project_context);
    if (!same_selection(selected_, next)) invalidate(session);
    project_ = std::move(project);
    selected_ = std::move(next);
    return selected_;
}

} // namespace cx::editor
