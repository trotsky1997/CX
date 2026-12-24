// SPDX-License-Identifier: Apache-2.0
#include "../src/msvc_test.hpp"
#include "../src/msvc_backend.hpp"
#include "../src/manifest.hpp"
#include <cx/test/runner_main.hpp>
#include <cx/test/report.hpp>
#include <algorithm>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace {
using namespace cx;
void expect(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
template<class Action> string rejected(Action action) {
    try { action(); }
    catch (const internal::Failure& error) { return error.what(); }
    throw std::runtime_error("expected an unsupported MSVC test invocation");
}
Json descriptor() {
    // Non-executing declarative input for the actual project/action planners.
    return {{"format", "cx-msvc-toolchain/1"}, {"family", "msvc"}, {"host", "x64"}, {"target", "x64"},
        {"toolsetVersion", "14.40.33807"}, {"sdkVersion", "10.0.22621.0"},
        {"tools", {{"cl", "C:/declared-msvc/bin/cl.exe"}, {"link", "C:/declared-msvc/bin/link.exe"}, {"lib", "C:/declared-msvc/bin/lib.exe"}}},
        {"capabilities", {{"sourceDependencies", true}, {"cxx23Preview", true}}}, {"environment", Json::object()},
        {"includeDirectories", Json::array()}, {"libraryDirectories", Json::array()}};
}
Json project_plan(const Path& root) {
    const auto cfg = check_manifest(read_manifest(root), root / "cx.toml", false);
    const auto tc = descriptor(); Options options; options.command = "test";
    return msvc::make_plan(root, msvc::project_input(root, cfg, options, &tc, "demo"), false);
}
std::pair<int,string> actual_runner(const Strings& arguments, int& bodies) {
    test::Registry registry;
    registry.add_function("local", "passes", [&](test::Context&) { ++bodies; CX_CHECK(true); }, {}, {"fast"});
    registry.add_function("local", "fails", [&](test::Context&) { ++bodies; CX_REQUIRE(false); });
    registry.add_function("local", "skips", [&](test::Context&) { ++bodies; CX_SKIP("local fixture absent"); });
    Strings values{"units.exe"}; values.insert(values.end(), arguments.begin(), arguments.end());
    std::vector<char*> argv; for (auto& value : values) argv.push_back(value.data());
    std::ostringstream output, error;
    const auto code = test::run_main(registry, static_cast<int>(argv.size()), argv.data(), output, error);
    return {code, output.str()};
}
Json built_fixture(const Json& plan) {
    return {{"success", true}, {"status", 0}, {"target", plan.at("target")}};
}
void normal_project_and_actual_runner_protocol(const Json& plan) {
    Options options; options.command = "test";
    const auto invocations = msvc::cx_test_invocations(plan, options);
    expect(invocations.size() == 1 && invocations[0].id == "demo/unit" &&
        invocations[0].action.at("program") == plan.at("target").at("output"),
        "normal MSVC planner binds the explicit registry to its actual executable output");
    const auto args = invocations[0].action.at("arguments").get<Strings>();
    expect(std::find(args.begin(), args.end(), "--seed") != args.end() && std::find(args.begin(), args.end(), "--max-invocations") != args.end(),
        "project replay seed and invocation budget enter the executable action");
    int bodies = 0; const auto [code, output] = actual_runner(args, bodies);
    msvc::CxTestExecution execution{invocations[0], {code, output, "stderr kept separate\n"}};
    execution.native_exit_code = static_cast<std::uint32_t>(code);
    const auto report = msvc::cx_test_report(built_fixture(plan), {execution});
    expect(code == 0 && bodies == 2 && report.at("passed") == 1 && report.at("failed") == 0 &&
        report.at("cases").at("demo/unit/local/passes").at("repetitions").size() == 2,
        "real Registry/Runner results merge into logical unit cases with all completed repetitions");
    const auto& runner = report.at("unitRunners").at("demo/unit");
    expect(runner.at("exitCode") == 0 && runner.at("nativeExitCode") == 0 && runner.at("stderr") == "stderr kept separate\n" &&
        runner.at("report").at("seed") == 0, "actual child outcome and seed remain intact while stderr stays outside JSON");
    const auto listed = msvc::cx_test_list(plan, invocations);
    expect(listed.at("cases").at("demo/unit").at("kind") == "runner-target" && bodies == 2,
        "project listing describes configured targets without executing another body or inventing registry ids");
}
void selection_failures_skips_and_budget(const Json& plan) {
    Options options; options.command = "test"; options.label = "demo/unit/local/skips";
    auto invocation = msvc::cx_test_invocations(plan, options).front();
    int bodies = 0; auto [code, output] = actual_runner(invocation.action.at("arguments").get<Strings>(), bodies);
    auto report = msvc::cx_test_report(built_fixture(plan), {{invocation, {code, output, {}}}});
    expect(report.at("skipped") == 1 && report.at("status") == 0 && bodies == 2,
        "exact normal --case selection clears the manifest default and reports actual skips");
    options.label.clear(); options.filter = "fails";
    invocation = msvc::cx_test_invocations(plan, options).front();
    auto failure = actual_runner(invocation.action.at("arguments").get<Strings>(), bodies);
    report = msvc::cx_test_report(built_fixture(plan), {{invocation, {failure.first, failure.second, {}}}});
    expect(report.at("failed") == 1 && report.at("status") == 1 &&
        report.at("cases").at("demo/unit/local/fails").at("repetitions")[0].at("events")[0].at("fatal") == true,
        "real fatal assertion and failing runner exit cannot become a passing native test");
    auto limited = plan; limited["target"]["cxTest"]["native"]["testRunner"]["maxInvocations"] = 1;
    options.filter.clear(); invocation = msvc::cx_test_invocations(limited, options).front();
    const int before = bodies;
    auto budget = actual_runner(invocation.action.at("arguments").get<Strings>(), bodies);
    report = msvc::cx_test_report(built_fixture(limited), {{invocation, {budget.first, budget.second, {}}}});
    expect(budget.first == 2 && bodies == before && report.at("status") == 1 &&
        report.at("unitRunners").at("demo/unit").at("report").at("error").get<string>().find("configured limit") != string::npos,
        "invocation budget reaches the actual runner before any body executes and its harness error is preserved");
}
void boundaries_and_real_build_failure(const Json& plan) {
    Options options; options.command = "test";
    for (const auto& change : std::vector<std::function<void(Options&)>>{
            [](Options& x) { x.workspace = true; }, [](Options& x) { x.modules = {"demo.module"}; },
            [](Options& x) { x.timeout = 1; }, [](Options& x) { x.isolated = true; }, [](Options& x) { x.watch = true; }}) {
        auto changed = options; change(changed); (void)rejected([&] { msvc::cx_test_invocations(plan, changed); });
    }
    auto app = plan; app["target"].erase("cxTest");
    expect(rejected([&] { msvc::cx_test_invocations(app, options); }).find("native.kind") != string::npos,
        "an ordinary app cannot masquerade as an explicitly configured test runner");
    auto legacy = plan; legacy["target"]["cxTest"]["native"].erase("testRunner");
    expect(rejected([&] { msvc::cx_test_invocations(legacy, options); }).find("explicitly") != string::npos,
        "legacy MSVC test executables require an explicit adapter rather than inferred JSON behavior");
    const Json failed{{"success", false}, {"status", 9}, {"target", plan.at("target")}};
    const auto report = msvc::cx_test_report(failed, {});
    expect(report.at("status") == 9 && report.at("execution") == "build-failed" && report.at("unitRunners").empty(),
        "failed compiler/linker execution cannot start or fabricate a test execution");
    const auto invocation = msvc::cx_test_invocations(plan, options).front();
    msvc::CxTestExecution malformed{invocation, {1, "", "process crashed"}}; malformed.native_exit_code = 0xC0000005u;
    const auto crashed = msvc::cx_test_report(built_fixture(plan), {malformed});
    expect(crashed.at("status") == 1 && crashed.at("unitRunners").at("demo/unit").at("nativeExitCode") == 0xC0000005u,
        "raw Windows child status is retained alongside the existing normalized process code");
    int bodies = 0; auto actual = actual_runner(invocation.action.at("arguments").get<Strings>(), bodies);
    msvc::CxTestExecution truncated{invocation, {actual.first, actual.second, {}}}; truncated.stdout_truncated = true;
    const auto incomplete = msvc::cx_test_report(built_fixture(plan), {truncated});
    expect(incomplete.at("passed") == 0 && incomplete.at("status") == 1 &&
        incomplete.at("unitRunners").at("demo/unit").at("stdoutTruncated") == true,
        "capture truncation cannot turn an incomplete protocol result into a reported pass");
}
void multiple_explicit_invocations(const Json& plan) {
    auto selected = plan;
    selected["target"]["cxTest"]["native"]["tests"] = {
        {{"label", "fast"}, {"testRunner", {{"kind", "cx-test"}, {"name", "passes"}, {"seed", 7}}}},
        {{"label", "optional"}, {"testRunner", {{"kind", "cx-test"}, {"name", "skips"}}}}};
    Options options; options.command = "test";
    const auto invocations = msvc::cx_test_invocations(selected, options);
    expect(invocations.size() == 2 && invocations[0].id == "demo/fast" && invocations[1].id == "demo/optional" &&
        invocations[0].action.at("program") == invocations[1].action.at("program"),
        "explicit native.tests invocations share the actual compiled artifact and keep distinct target namespaces");
    options.label = "demo/optional/local/skips";
    const auto exact = msvc::cx_test_invocations(selected, options);
    expect(exact.size() == 1 && exact[0].id == "demo/optional", "normal exact case selection chooses its declared invocation");
    selected["target"]["cxTest"]["native"]["tests"][1]["label"] = "fast";
    (void)rejected([&] { msvc::cx_test_invocations(selected, Options{}); });
}
}
int main(int argc, char** argv) {
    try {
        const auto fixtures = argc > 1 ? cx::path(argv[1]) : cx::path(__FILE__).parent_path() / "fixtures/cx-test-msvc";
        const auto plan = project_plan(fixtures / "project");
        normal_project_and_actual_runner_protocol(plan); selection_failures_skips_and_budget(plan); boundaries_and_real_build_failure(plan); multiple_explicit_invocations(plan);
        std::cout << "MSVC native cx-test units\n"; return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
