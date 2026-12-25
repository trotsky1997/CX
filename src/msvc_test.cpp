// SPDX-License-Identifier: Apache-2.0
#include "msvc_test.hpp"
#include "backend_extensions.hpp"
#include "config_patterns.hpp"
#include "pattern_consumers.hpp"
#include "native_test_component_plan.hpp"
#include <algorithm>
#include <cctype>
#include <set>

namespace cx::msvc {
namespace {
string source_key(const Path& value) {
    auto result = u8(value.lexically_normal());
#ifdef _WIN32
    std::transform(result.begin(), result.end(), result.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
#endif
    return result;
}
Json component_binding(const Json& native, const Json& plan, const Json& application) {
    const auto field = native.contains("testComponents") ? "testComponents" : "test-components";
    if (!native.contains(field)) return nullptr;
    if (plan.value("deferredModules", false) || plan.value("deferredCpp2", false))
        fail("test-components", "initial component mapping requires materialized ordinary C/C++ translation units");
    const auto directory = path(application.at("directory").get<string>());
    const auto& components = native.at(field);
    if (!components.is_array() || components.size() > 256) fail("test-components", "native.test-components must be an array of at most 256 component declarations");
    std::set<string> translation_units;
    const auto commands = compilation_database(plan);
    for (const auto& command : commands.at("commands")) translation_units.insert(source_key(path(command.at("file").get<string>())));
    Json bindings = Json::array();
    for (const auto& component : components) {
        if (!component.is_object()) fail("test-components", "each component requires a name, sources and tests");
        for (const auto* group : {"sources", "tests"}) {
            if (!component.contains(group) || !component.at(group).is_array()) fail("test-components", string("component.") + group + " must be an array");
            for (const auto& file : component.at(group)) {
                if (!file.is_string()) fail("test-components", "component source declarations must be path strings");
                const auto selected = path(file.get<string>());
                const auto absolute = (selected.is_absolute() ? selected : directory / selected).lexically_normal();
                if (!translation_units.contains(source_key(absolute))) fail("test-components", "component source is not part of this native test target: " + u8(absolute));
                bindings.push_back({{"component", component.value("name", string{})}, {"role", group}, {"declaration", file}, {"translationUnit", u8(absolute)}});
            }
        }
    }
    const auto configuration = plan.at("target").value("abi", Json::object()).value("configuration", string{});
    if (configuration.empty()) fail("test-components", "component mapping requires the selected native configuration identity");
    Json declaration{{"components", components}, {"testBinaries", {{configuration, application.at("program")}}}};
    Json project{{"configuration", configuration}, {"runnerArgs", application.at("arguments")},
        {"graphArgs", {{"target", plan.at("target").at("output")}, {"identity", plan.value("identity", Json::object())}}}};
    auto result = native_test_component_plan(project, declaration);
    result["sourceBindings"] = std::move(bindings); result["caseAttribution"] = "unavailable-without-runner-source-facts";
    return result;
}
void supported_options(const Options& options) {
    if (options.workspace) fail("test-runner", "MSVC cx-test currently requires one selected native test target; use -p");
    if (!options.modules.empty()) fail("test-runner", "MSVC cx-test has no per-unit module import selection");
    if (options.isolated || options.timeout || options.watch || !options.target_root.empty())
        fail("test-runner", "MSVC cx-test does not yet provide sandbox, execution timeout, cross-execution or watch control");
    if (!options.baseline.empty() || !options.save.empty() || options.record_baseline)
        fail("test-runner", "MSVC cx-test does not provide legacy scenario measurement evidence");
    if (!options.passthrough.empty()) fail("test-runner", "MSVC cx-test owns its runner arguments; use configured test-runner fields and test selectors");
}
}
std::vector<CxTestInvocation> cx_test_invocations(const Json& plan, const Options& options) {
    supported_options(options);
    if (!plan.contains("target") || !plan.at("target").contains("cxTest"))
        fail("test-runner", "MSVC cx test requires native.kind = 'test' and an explicit cx-test runner");
    const auto& target = plan.at("target");
    const auto& binding = target.at("cxTest");
    if (!binding.is_object() || !binding.contains("native") || !binding.at("native").is_object() ||
        !binding.contains("package") || !binding.at("package").is_string() || binding.at("package").get_ref<const string&>().empty())
        fail("test-runner", "MSVC native test target lacks its project runner binding");
    const auto package = binding.at("package").get<string>();
    const auto base = binding.at("native");
    if (base.contains("timeout")) fail("test-runner", "MSVC cx-test native.timeout is not connected; omit it for this initial explicit runner path");
    std::vector<Json> instances;
    if (base.contains("tests")) {
        if (!base.at("tests").is_array() || base.at("tests").empty()) fail("test-runner", "native.tests must contain explicit test invocations");
        for (const auto& override : base.at("tests")) {
            if (!override.is_object()) fail("test-runner", "native.tests invocation must be an object");
            auto selected = base; selected.update(override); selected.erase("tests"); instances.push_back(std::move(selected));
        }
    } else instances.push_back(base);
    std::vector<CxTestInvocation> result;
    std::set<string> labels;
    for (const auto& native : instances) {
        if (native.contains("timeout")) fail("test-runner", "MSVC cx-test invocation timeouts are not connected");
        const auto configured = cx_test_target(native);
        if (!configured.enabled) fail("test-runner", "each MSVC test invocation must explicitly select native.test-runner.kind = 'cx-test'");
        if (!configured.working_directory.empty())
            fail("test-runner", "native.test-runner.working-directory currently supports local Linux execution only");
        if (!configured.platform.empty())
            fail("test-runner", "native.test-runner.platform is not connected to the MSVC runner selection");
        if (!configured.environment.empty() || !configured.environment_from.empty())
            fail("test-runner", "native.test-runner.environment currently supports local Linux execution only");
        const auto label = native.value("label", package);
        const auto id = package + '/' + label;
        if (!labels.insert(id).second) fail("test-runner", "duplicate MSVC test target invocation: " + id);
        string exact;
        if (!options.label.empty() && options.label != id) {
            if (!options.label.starts_with(id + '/')) continue;
            exact = options.label.substr(id.size() + 1);
        }
        if (binding.contains("selection")) {
            const auto& selection = binding.at("selection");
            if (selection.value("field", string("id")) == "file")
                fail("test-runner", "MSVC cx-test target has no per-unit source-file selection facts");
            const Json record{{"id", id}, {"name", label}, {"package", package}, {"tags", Json::array()}};
            if (select_test_patterns(Json::array({record}), selection).at("selected").empty()) continue;
        }
        const auto arguments = cx_test_arguments(configured, options, exact);
        auto action = run_action(plan.at("toolchain"), target, arguments);
        auto components = component_binding(native, plan, action);
        if (!components.is_null()) {
            action["program"] = components.at("runner").at("binary");
            action["arguments"] = components.at("runner").at("args");
            action["metadata"]["componentPlan"] = std::move(components);
        }
        result.push_back({id, std::move(action), native});
    }
    if (result.empty()) fail("test-selection", "no matching MSVC cx-test target invocations");
    return result;
}
Json cx_test_list(const Json& plan, const std::vector<CxTestInvocation>& invocations) {
    Json cases = Json::object();
    for (const auto& invocation : invocations) {
        cases[invocation.id] = {{"runner", "cx-test"}, {"kind", "runner-target"}, {"arguments", invocation.action.at("arguments")},
            {"discovery", "target configuration only; no test executable was run"}};
        if (invocation.action.value("metadata", Json::object()).contains("componentPlan")) cases[invocation.id]["componentPlan"] = invocation.action.at("metadata").at("componentPlan");
    }
    return {{"format", "cx-test-list/1"}, {"backend", "msvc"}, {"command", "test"}, {"selected", cases.size()},
        {"cases", cases}, {"target", plan.at("target")}};
}
Json cx_test_report(const Json& built, const std::vector<CxTestExecution>& executions) {
    Json report{{"format", "cx-msvc-test/1"}, {"schema", 1}, {"command", "test"}, {"backend", "msvc"}, {"build", built},
        {"cases", Json::object()}, {"unitRunners", Json::object()}, {"selection", Json::object()},
        {"passed", 0}, {"failed", 0}, {"skipped", 0}, {"success", false}, {"status", built.at("status")}};
    if (built.contains("target")) report["target"] = built.at("target");
    if (!built.at("success").get<bool>()) { report["execution"] = "build-failed"; return report; }
    int passed = 0, failed = 0, skipped = 0;
    for (const auto& execution : executions) {
        const auto& invocation = execution.invocation;
        auto observed = cx_test_observation(execution.process.out, execution.process.status, invocation.id);
        if (execution.stdout_truncated) {
            observed.problem = "MSVC cx-test stdout exceeded the capture limit or could not be retained";
            observed.cases = Json::object(); observed.invocations = nullptr; observed.passed = observed.failed = observed.skipped = 0;
        }
        report["unitRunners"][invocation.id] = {{"runner", "cx-test"}, {"program", invocation.action.at("program")},
            {"arguments", invocation.action.at("arguments")}, {"directory", invocation.action.at("directory")},
            {"exitCode", execution.process.status}, {"report", observed.report}, {"problem", observed.problem}, {"invocations", observed.invocations},
            {"stdoutTruncated", execution.stdout_truncated}, {"stderr", execution.process.err.substr(0, 65536)},
            {"stderrTruncated", execution.stderr_truncated || execution.process.err.size() > 65536}};
        if (execution.native_exit_code) report["unitRunners"][invocation.id]["nativeExitCode"] = *execution.native_exit_code;
        if (invocation.action.value("metadata", Json::object()).contains("componentPlan"))
            report["unitRunners"][invocation.id]["componentPlan"] = invocation.action.at("metadata").at("componentPlan");
        for (auto& [id, row] : observed.cases.items()) {
            row["arguments"] = invocation.action.at("arguments");
            row["contract"] = {{"runner", "cx-test"}, {"settings", invocation.configuration}};
            report["cases"][id] = std::move(row); report["selection"][id] = "selected by MSVC cx-test runner";
        }
        passed += observed.passed; failed += observed.failed; skipped += observed.skipped;
        if (!observed.problem.empty()) {
            ++failed;
            report["unitRunners"][invocation.id]["stdout"] = execution.process.out.substr(0, 65536);
            report["cases"][invocation.id] = {{"runner", "cx-test"}, {"kind", "runner-error"},
                {"status", execution.process.status ? execution.process.status : 1}, {"problem", observed.problem}};
            report["selection"][invocation.id] = "runner execution failed";
        }
    }
    if (executions.empty()) { report["error"] = "no selected test executable was run"; ++failed; }
    if (!report.at("unitRunners").empty())
        report["registeredInvocations"] = cx_test_invocations_summary(report.at("unitRunners"));
    report["passed"] = passed; report["failed"] = failed; report["skipped"] = skipped;
    report["success"] = failed == 0; report["status"] = failed ? 1 : 0; report["execution"] = failed ? "failed" : "completed";
    return report;
}
} // namespace cx::msvc
