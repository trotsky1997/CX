// SPDX-License-Identifier: Apache-2.0
#include "../src/cx_test_runner.hpp"
#include "../src/manifest.hpp"
#include <algorithm>
#include <iostream>
#include <stdexcept>

namespace {
using namespace cx;
void expect(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
template<class Action> string rejected(Action action) {
    try { action(); }
    catch (const internal::Failure& error) { expect(error.code == "test-runner", "configuration failure retains its category"); return error.what(); }
    throw std::runtime_error("expected an explicit cx-test configuration error");
}
bool has_argument(const Strings& args, const string& flag, const string& value) {
    const auto at = std::find(args.begin(), args.end(), flag);
    return at != args.end() && at + 1 != args.end() && *(at + 1) == value;
}
Json native_config() {
    return {{"kind", "test"}, {"testRunner", {{"kind", "cx-test"}, {"name", "passes"}, {"tag", "fast"}, {"repeat", 2},
        {"seed", 0}, {"maxInvocations", 8}}}};
}
void explicit_configuration_and_real_argv() {
    Options options; options.command = "test";
    auto native = native_config(); auto target = cx_test_target(native);
    auto args = cx_test_arguments(target, options);
    expect(has_argument(args, "--format", "json") && has_argument(args, "--name", "passes") &&
        has_argument(args, "--tag", "fast") && has_argument(args, "--repeat", "2") &&
        has_argument(args, "--seed", "0") && has_argument(args, "--max-invocations", "8"),
        "configured native runner invokes the public JSON CLI with separate argv values");
    options.filter = "a.* name"; options.tag = "literal.*"; options.repeat = 3;
    args = cx_test_arguments(target, options, "suite/name%20with%20space");
    expect(has_argument(args, "--name", "a.* name") && has_argument(args, "--tag", "literal.*") &&
        has_argument(args, "--id", "suite/name%20with%20space") && has_argument(args, "--repeat", "3"),
        "CLI selectors replace manifest defaults and retain literal boundaries");
    options.test_seed="0"; options.test_max_invocations=7;
    args=cx_test_arguments(target,options);
    expect(has_argument(args,"--seed","0") && has_argument(args,"--max-invocations","7"),"CLI seed and budget override configured runner values");
    options.test_seed="invalid"; (void)rejected([&]{ cx_test_arguments(target,options); });
    options = {}; args = cx_test_arguments(target, options, "suite/another");
    expect(!has_argument(args, "--name", "passes") && !has_argument(args, "--tag", "fast") && has_argument(args, "--id", "suite/another"),
        "exact unit selection clears inherited name and tag constraints as one group");
    native["test-runner"] = native.at("testRunner"); native.erase("testRunner"); native["test-runner"]["fail-fast"] = true;
    expect(cx_test_target(native).fail_fast, "raw TOML spelling and normalized spelling share the same explicit contract");
    native["test-runner"].erase("maxInvocations"); native["test-runner"]["max-invocations"] = 5;
    expect(cx_test_target(native).max_invocations == 5, "raw invocation-budget spelling uses the same runner field");
    expect(!cx_test_target(Json{{"kind", "test"}, {"arguments", {"legacy"}}}).enabled,
        "native legacy executables are not inferred to be cx-test registries");
    for (const Json& invalid : std::vector<Json>{
            Json{{"kind", "app"}, {"testRunner", {{"kind", "cx-test"}}}},
            Json{{"kind", "test"}, {"testRunner", {{"kind", 1}}}},
            Json{{"kind", "test"}, {"testRunner", {{"kind", "cx-test"}, {"repeat", "3"}}}},
            Json{{"kind", "test"}, {"testRunner", {{"kind", "cx-test"}, {"repeat", 0}}}},
            Json{{"kind", "test"}, {"testRunner", {{"kind", "cx-test"}, {"failFast", "yes"}}}},
            Json{{"kind", "test"}, {"testRunner", {{"kind", "cx-test"}, {"seed", -1}}}},
            Json{{"kind", "test"}, {"testRunner", {{"kind", "cx-test"}, {"seed", "0"}}}},
            Json{{"kind", "test"}, {"testRunner", {{"kind", "cx-test"}, {"maxInvocations", 0}}}},
            Json{{"kind", "test"}, {"arguments", {"--legacy"}}, {"testRunner", {{"kind", "cx-test"}}}}})
        (void)rejected([&] { cx_test_target(invalid); });
    options.repeat = 1001; (void)rejected([&] { cx_test_arguments(target, options); });
    options = {}; options.filter = string("bad\0name", 8);
    (void)rejected([&] { cx_test_arguments(target, options); });
}
Json test_record(const string& name, const char* status, int repetition = 0) {
    Json events = Json::array();
    if (string(status) == "failed") events.push_back({{"kind", "assertion"}, {"phase", "body"}, {"passed", false},
        {"fatal", true}, {"source", nullptr}, {"expression", "false"}, {"message", "intentional fixture failure"}});
    if (string(status) == "skipped") events.push_back({{"kind", "skip"}, {"phase", "body"}, {"source", nullptr}, {"message", "not available"}});
    return {{"info", {{"id", "suite/" + name}, {"suite", "suite"}, {"name", name}, {"tags", {"fast"}}, {"source", nullptr}}},
        {"repetition", repetition}, {"status", status}, {"events", events}, {"elapsed_ns", 5}};
}
Json result_report(Json tests, int selected, int repeat = 1) {
    int passed = 0, failed = 0, skipped = 0;
    for (const auto& test : tests) {
        if (test.at("status") == "passed") ++passed;
        else if (test.at("status") == "failed") ++failed;
        else ++skipped;
    }
    return {{"selected", selected}, {"repeat", repeat}, {"passed", passed}, {"failed", failed}, {"skipped", skipped},
        {"tests", tests}, {"registration_issues", Json::array()}, {"error", ""}, {"ok", !failed}, {"exit_code", failed ? 1 : 0}, {"elapsed_ns", 30}};
}
void real_outcomes_and_repetitions() {
    auto report = result_report(Json::array({test_record("pass", "passed"), test_record("fail", "failed"), test_record("skip", "skipped"),
        test_record("pass", "passed", 1), test_record("fail", "passed", 1), test_record("skip", "skipped", 1)}), 3, 2);
    const auto observed = cx_test_observation(report.dump(), 1, "demo/unit");
    expect(observed.problem.empty() && observed.passed == 1 && observed.failed == 1 && observed.skipped == 1 && observed.cases.size() == 3,
        "outer counts represent stable logical cases and a failure in any repetition fails that case");
    const auto& failure = observed.cases.at("demo/unit/suite/fail");
    expect(failure.at("repetitions").size() == 2 && failure.at("outcome") == "failed" &&
        failure.at("repetitions")[0].at("events")[0].at("source").is_null(),
        "ordered repeated events preserve actual unknown coordinates without invented source points");
    expect(observed.report == report && failure.at("repetitions")[0].at("elapsed_ns") == 5,
        "full runner report and actual timing fields survive result merging");
    const auto stopped = result_report(Json::array({test_record("first", "failed")}), 4, 3);
    expect(cx_test_observation(stopped.dump(), 1, "demo/unit").cases.size() == 1,
        "fail-fast may leave selected bodies unexecuted without inventing results");
    auto registration = result_report(Json::array(), 0);
    registration["registration_issues"] = {{{"message", "duplicate test id: suite/name"}}};
    registration["exit_code"] = 2; registration["ok"] = false;
    const auto broken = cx_test_observation(registration.dump(), 2, "demo/unit");
    expect(!broken.problem.empty() && broken.cases.empty() && broken.report == registration,
        "registration failures preserve their actual structured report and do not synthesize passed tests");
}
void runner_protocol_errors_are_failures() {
    const auto report = result_report(Json::array({test_record("pass", "passed")}), 1);
    auto problem = [&](const string& output, int exit_code) {
        const auto observed = cx_test_observation(output, exit_code, "demo/unit");
        expect(!observed.problem.empty() && observed.cases.empty() && !observed.passed,
            "invalid or incomplete runner data cannot become a passing case");
    };
    problem("body wrote to stdout\n" + report.dump(), 0);
    problem(report.dump(), 7);
    problem("{}", 0);
    auto changed = report; changed["passed"] = 2; problem(changed.dump(), 0);
    changed = report; changed["tests"].push_back(changed["tests"][0]); changed["selected"] = 2; changed["passed"] = 2; problem(changed.dump(), 0);
    changed = report; changed["selected"] = 2; problem(changed.dump(), 0);
    changed = report; changed["repeat"] = 2; problem(changed.dump(), 0);
    changed = report; changed["tests"][0]["repetition"] = 1; problem(changed.dump(), 0);
    changed = report; changed["exit_code"] = 1; problem(changed.dump(), 1);
    const auto empty = cx_test_observation(result_report(Json::array(), 0).dump(), 0, "demo/unit");
    expect(!empty.problem.empty() && empty.cases.empty(), "empty registry selection is an explicit runner failure");
}
void actual_manifest_and_forward(const Path& fixtures) {
    const auto normalized = check_manifest(read_manifest(fixtures / "project"), fixtures / "project/cx.toml", false);
    const auto& native = normalized.at("native");
    expect(native.contains("testRunner") && native.at("testRunner").contains("failFast"),
        "the actual manifest schema maps runner and fail-fast TOML spellings to native model fields");
    expect(cx_test_target(native).repeat == 2 && cx_test_target(native).enabled, "ordinary normalized project configuration reaches the runner adapter");
    expect(cx_test_target(native).seed == 0 && cx_test_target(native).max_invocations == 8,
        "schema normalization preserves an explicit zero seed and invocation budget");
    Options options; options.command = "test"; options.repeat = 3; options.filter = "passes"; options.tag = "fast";
    options.label = "demo/unit/suite/pass";
    const auto arguments = forward(options, "test");
    expect(has_argument(arguments, "--repeat", "3") && has_argument(arguments, "--filter", "passes") &&
        has_argument(arguments, "--tag", "fast") && has_argument(arguments, "--case", options.label),
        "normal child command forwarding retains runner selection and repeat");
}
}
int main(int argc, char** argv) {
    try {
        const auto fixtures = argc > 1 ? cx::path(argv[1]) : cx::path(__FILE__).parent_path() / "fixtures/cx-test-project";
        explicit_configuration_and_real_argv(); real_outcomes_and_repetitions(); runner_protocol_errors_are_failures(); actual_manifest_and_forward(fixtures);
        std::cout << "cx-test project integration units\n"; return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
