// SPDX-License-Identifier: Apache-2.0
#include "native_test_component_plan.hpp"
#include "cx/test/runner_main.hpp"

#include <set>
#include <string>
#include <vector>

namespace cx {
namespace {

[[noreturn]] void invalid_component_plan(const string& message) {
    fail("invalid_native_test_component_plan", message);
}

string required_string(const Json& object, const char* key) {
    if (!object.is_object() || !object.contains(key) ||
        !object.at(key).is_string() || object.at(key).get<string>().empty()) {
        invalid_component_plan(string(key) + " must be a nonempty string");
    }
    return object.at(key).get<string>();
}

std::vector<string> string_array(const Json& value, const char* key) {
    if (!value.is_array()) invalid_component_plan(string(key) + " must be an array");
    std::vector<string> result;
    for (const auto& item : value) {
        if (!item.is_string()) invalid_component_plan(string(key) + " must contain strings");
        result.push_back(item.get<string>());
    }
    return result;
}

const char* format_name(test::runner_detail::Format format) {
    using test::runner_detail::Format;
    switch (format) {
    case Format::human: return "human";
    case Format::json: return "json";
    case Format::junit: return "junit";
    case Format::junit_suites: return "junit-suites";
    case Format::tap: return "tap";
    case Format::jsonl: return "jsonl";
    }
    invalid_component_plan("unsupported runner format");
}

} // namespace

Json native_test_component_plan(const Json& project, const Json& manifest) {
    const string configuration = required_string(project, "configuration");
    if (!manifest.is_object() || !manifest.contains("components") ||
        !manifest.at("components").is_array() || manifest.at("components").size() > 256) {
        invalid_component_plan("manifest components must be an array");
    }

    const auto& components = manifest.at("components");
    std::set<string> names;
    Json mapping = Json::array();
    for (const auto& component : components) {
        const string name = required_string(component, "name");
        if (!names.insert(name).second) invalid_component_plan("duplicate component name");
        if (!component.contains("sources") || !component.contains("tests")) {
            invalid_component_plan("component must declare sources and tests");
        }
        const auto sources = string_array(component.at("sources"), "sources");
        const auto tests = string_array(component.at("tests"), "tests");
        std::set<string> seen_sources, seen_tests;
        for (const auto& source : sources) {
            if (source.empty() || !seen_sources.insert(source).second)
                invalid_component_plan("empty or duplicate source path");
        }
        for (const auto& source : tests) {
            if (source.empty() || !seen_tests.insert(source).second)
                invalid_component_plan("empty or duplicate test path");
        }
        mapping.push_back(Json{{"name", name}, {"sources", sources}, {"tests", tests}});
    }

    if (!manifest.contains("testBinaries") || !manifest.at("testBinaries").is_object() ||
        !manifest.at("testBinaries").contains(configuration)) {
        invalid_component_plan("no local test binary for selected configuration");
    }
    const auto& binary_value = manifest.at("testBinaries").at(configuration);
    if (!binary_value.is_string() || binary_value.get<string>().empty())
        invalid_component_plan("test binary must be a nonempty string");
    const string binary = binary_value.get<string>();

    // Parse the actual runner arguments with the runner's own parser. Keep
    // argument boundaries; reject embedded NUL before conversion to C argv.
    std::vector<string> args{binary};
    if (project.contains("runnerArgs")) {
        const auto supplied = string_array(project.at("runnerArgs"), "runnerArgs");
        args.insert(args.end(), supplied.begin(), supplied.end());
    }
    std::vector<char*> argv;
    argv.reserve(args.size() + 1);
    for (auto& arg : args) {
        if (arg.find('\0') != string::npos)
            invalid_component_plan("runner binary and arguments must not contain embedded NUL");
        argv.push_back(arg.data());
    }
    argv.push_back(nullptr);
    test::runner_detail::Options options;
    string error;
    if (!test::runner_detail::parse_options(static_cast<int>(args.size()), argv.data(), options, error)) {
        invalid_component_plan("invalid cx-test runner arguments: " + error);
    }
    std::vector<string> runner_args(args.begin() + 1, args.end());
    return Json{
        {"project", project},
        {"configuration", configuration},
        {"components", mapping},
        {"runner", Json{
            {"binary", binary}, {"args", runner_args},
            {"filter", options.filter}, {"name", options.name},
            {"tag", options.tag}, {"id", options.id},
            {"format", format_name(options.format)}, {"list", options.list}, {"repeat", options.repeat}, {"failFast", options.fail_fast},
            {"captureOutput", options.capture_output},
            {"seed", options.seed ? Json(*options.seed) : Json{}},
            {"maxInvocations", options.max_invocations ? Json(*options.max_invocations) : Json{}}
        }}
    };
}

} // namespace cx
