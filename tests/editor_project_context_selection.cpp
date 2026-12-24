// SPDX-License-Identifier: Apache-2.0
#include "../src/editor_project_context_selection.hpp"

#include <limits>
#include <stdexcept>

namespace {
using namespace cx::editor;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

Json context(const string& target, const string& configuration, const string& source,
             const string& flag, bool supported = true) {
    return Json{{"target", target}, {"configuration", configuration}, {"source", source},
                {"supported", supported},
                {"compileContext", {{"arguments", Json::array({flag})}, {"directory", "/work"}}}};
}

void expect_fault(ProjectContextSelection& selection, Session& session, const Json& request,
                  int code, std::optional<std::uint64_t> snapshot = std::nullopt) {
    try {
        (void)selection.select(session, request, snapshot);
    } catch (const RpcFault& fault) {
        check(fault.code == code, "Unexpected RPC fault code");
        return;
    }
    throw std::runtime_error("Expected an RPC fault");
}

void selection_and_invalidation() {
    Session session;
    ProjectContextSelection selection;
    session.project_context = Json{{"contexts", Json::array({
        context("app", "debug", "file:///a.cx", "-g"),
        context("app", "release", "file:///a.cx", "-O"),
        context("lib", "debug", "file:///b.cx", "-lib"),
        context("disabled", "debug", "file:///c.cx", "-c", false)
    })}};
    session.documents = Json{{"file:///a.cx", {{"text", "source"}, {"version", 1}}}};
    session.facts = Json{{"old", true}};
    session.provider_facts = Json{{"old", true}};
    session.local_documents = Json{{"old", true}};
    session.workspace_diagnostic_results = Json{{"old", true}};
    const Json debug{{"target", "app"}, {"configuration", "debug"}};
    auto chosen = selection.select(session, debug);
    check(chosen && chosen->source == "file:///a.cx", "Source association missing");
    check(chosen->compile_context.at("arguments").at(0) == "-g", "Wrong compile context");
    check(session.snapshot == 1 && session.facts.empty() && session.provider_facts.empty() &&
          session.local_documents.empty() && session.workspace_diagnostic_results.empty(), "Facts retained");
    check(session.documents.at("file:///a.cx").at("text") == "source", "Open text lost");
    chosen->compile_context["arguments"] = Json::array();
    check(selection.current(session)->compile_context.at("arguments").at(0) == "-g", "Result aliases state");
    session.facts = Json{{"fresh", true}};
    (void)selection.select(session, debug);
    check(session.snapshot == 1 && session.facts.contains("fresh"), "No-op invalidated facts");
    auto release = selection.select(session, Json{{"target", "app"}, {"configuration", "release"}});
    check(release && release->compile_context.at("arguments").at(0) == "-O" &&
          session.snapshot == 2 && session.facts.empty(), "Configuration change not applied");
    auto lib = selection.select(session, Json{{"target", "lib"}, {"configuration", "debug"}});
    check(lib && lib->source == "file:///b.cx", "Wrong target document");
    auto disabled = selection.select(session, Json{{"target", "disabled"}, {"configuration", "debug"}});
    check(!disabled && !selection.current(session) && session.snapshot == 4, "Unsupported target retained");
    (void)selection.select(session, debug);
    const auto before_false = session.snapshot;
    auto cleared = selection.select(session, Json{{"selected", false}, {"target", "app"}});
    check(!cleared && session.snapshot == before_false + 1, "Explicit false did not clear");
    (void)selection.select(session, debug);
    check(!selection.select(session, Json{{"target", "missing"}, {"configuration", "debug"}}),
          "Unknown target selected");
}

void stale_and_ambiguous() {
    Session session;
    ProjectContextSelection selection;
    session.project_context = Json{{"contexts", Json::array({context("app", "debug", "a.cx", "-g")})}};
    const Json request{{"target", "app"}, {"configuration", "debug"}};
    auto owned = selection.select(session, request);
    const auto old_snapshot = session.snapshot;
    session.project_context["contexts"].push_back(context("app", "debug", "b.cx", "-b"));
    check(!selection.current(session), "Stale selection exposed");
    session.facts = Json{{"stale", true}};
    check(selection.synchronize(session) && session.facts.empty(), "Project change did not invalidate");
    check(!selection.synchronize(session), "Repeated synchronization changed state");
    check(owned && owned->compile_context.at("arguments").at(0) == "-g", "Owned result changed");
    expect_fault(selection, session, request, -32802, old_snapshot);
    check(!selection.select(session, request), "Ambiguous source selected");
    auto explicit_source = selection.select(session, Json{{"target", "app"}, {"configuration", "debug"},
                                                          {"source", "b.cx"}});
    check(explicit_source && explicit_source->source == "b.cx", "Explicit source ignored");
    session.project_context["contexts"].at(1)["compileContext"]["arguments"] = Json::array({"-new"});
    check(!selection.current(session), "Changed compile arguments exposed as current");
    auto updated = selection.select(session, Json{{"target", "app"}, {"configuration", "debug"},
                                                 {"source", "b.cx"}});
    check(updated && updated->compile_context.at("arguments").at(0) == "-new", "Current project not used");
    expect_fault(selection, session, Json{{"selected", 0}}, -32602);
    expect_fault(selection, session, Json{{"target", "app"}}, -32602);
    check(selection.current(session).has_value(), "Malformed request cleared selection");
    session.project_context["contexts"].push_back(context("app", "debug", "b.cx", "-duplicate"));
    check(!selection.select(session, Json{{"target", "app"}, {"configuration", "debug"}, {"source", "b.cx"}}),
          "Duplicate identity selected");
}

void exhausted_snapshot() {
    Session session;
    ProjectContextSelection selection;
    session.snapshot = std::numeric_limits<std::uint64_t>::max();
    session.project_context = Json{{"contexts", Json::array({context("app", "debug", "a.cx", "-g")})}};
    expect_fault(selection, session, Json{{"target", "app"}, {"configuration", "debug"}}, -32603);
    check(!selection.current(session), "Failed selection committed");
}
} // namespace

int main() {
    selection_and_invalidation();
    stale_and_ambiguous();
    exhausted_snapshot();
}
