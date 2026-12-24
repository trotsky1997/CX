// SPDX-License-Identifier: Apache-2.0
#include "msvc_project_changed_inputs.hpp"
#include <cassert>

using namespace cx;
#include <algorithm>

using namespace cx::msvc;
namespace {
bool has_reason(const ActionChangedInputs& action, const std::string& kind,
                const std::string& path = {}) {
    return std::any_of(action.reasons.begin(), action.reasons.end(),
        [&](const auto& r) { return r.kind == kind && r.path == path; });
}
MaterialIncrementalDecision fixture(bool rebuild, Json explanation = Json::object()) {
    MaterialIncrementalDecision result{};
    result.decision.rebuild = rebuild;
    result.explanation = std::move(explanation);
    return result;
}
}

int main() {
    ChangedInputGraph graph{{"module", "compile", "link"},
        {{"module", "compile", "build/m.ifc"}, {"compile", "link", "build/a.obj"}}};
    Json evidence{{"files", Json::array({
        Json{{"path", "src/m.cppm"}, {"direction", "input"},
             {"roles", Json::array({"source"})}, {"changes", Json::array({"mtime_changed"})}},
        Json{{"path", "build/m.ifc"}, {"direction", "output"},
             {"changes", Json::array({"missing"})}}})}};
    std::map<std::string, MaterialIncrementalDecision> reports{
        {"module", fixture(true, evidence)}, {"compile", fixture(false)}, {"link", fixture(false)}};
    auto predicted = explain_project_changed_inputs(graph, reports);
    assert(predicted.actions[0].status == ChangedInputStatus::affected);
    assert(has_reason(predicted.actions[0], "input_changed", "src/m.cppm"));
    assert(!has_reason(predicted.actions[0], "input_changed", "build/m.ifc"));
    assert(predicted.actions[1].status == ChangedInputStatus::unknown);
    assert(has_reason(predicted.actions[1], "producer_may_change", "build/m.ifc"));
    assert(predicted.actions[2].status == ChangedInputStatus::unknown);

    auto changed = explain_project_changed_inputs(graph, reports,
        {{"module", ProducerResult::changed, {"build/m.ifc"}},
         {"compile", ProducerResult::unchanged, {}}});
    assert(changed.actions[1].status == ChangedInputStatus::affected);
    assert(has_reason(changed.actions[1], "producer_output_changed", "build/m.ifc"));
    assert(changed.actions[2].status == ChangedInputStatus::unaffected);

    auto failed = explain_project_changed_inputs(graph, reports,
        {{"module", ProducerResult::failed, {}}});
    assert(failed.actions[1].status == ChangedInputStatus::unknown);
    assert(has_reason(failed.actions[1], "producer_failed", "build/m.ifc"));

    reports.erase("compile");
    auto missing = explain_project_changed_inputs(graph, reports,
        {{"module", ProducerResult::unchanged, {}}});
    assert(missing.actions[1].status == ChangedInputStatus::unknown);
    assert(has_reason(missing.actions[1], "missing_material_report"));

    ChangedInputGraph invalid{{"a", "b", "b"}, {{"missing", "b", "x"}}};
    auto issues = explain_project_changed_inputs(invalid, {});
    assert(issues.actions.size() == 2);
    assert(issues.graph_issues.size() == 2);
    assert(has_reason(issues.actions[1], "unresolved_edge", "x"));

    // Returned evidence remains valid after the source report is modified.
    reports.at("module").explanation = nullptr;
    assert(changed.actions[0].material_explanation == evidence);
}
