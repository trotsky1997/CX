// SPDX-License-Identifier: Apache-2.0
#include "native_test_component_plan.hpp"
#include "cx/test/runner_main.hpp"

#include <cstdlib>
#include <iostream>
#include <string>
#include <sstream>
#include <vector>

namespace {

void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

// A self-contained manifest fixture with distinct binaries per configuration.
cx::Json manifest_fixture() {
    return cx::Json::parse(R"json({
      "components": [
        {"name": "patterns", "sources": ["src/test_patterns.cpp"],
         "tests": ["tests/test_patterns.cpp"]},
        {"name": "components", "sources": ["src/native_components.cpp"],
         "tests": ["tests/native_components.cpp"]}
      ],
      "testBinaries": {
        "Debug": "build/Debug/cx-test.exe",
        "Release": "build/Release/cx-test.exe"
      }
    })json");
}

void check_configuration(const cx::string& configuration, const cx::string& binary) {
    const auto manifest = manifest_fixture();
    const cx::Json project{
        {"configuration", configuration},
        {"graphArgs", cx::Json::array({"--target", "native test project", "--verbose"})},
        {"runnerArgs", cx::Json::array({"--list"})}
    };
    const auto plan = cx::native_test_component_plan(project, manifest);
    require(plan.at("project") == project, "project graph arguments changed");
    require(plan.at("configuration") == configuration, "configuration changed");
    require(plan.at("runner").at("binary") == binary, "wrong local binary");
    require(plan.at("runner").at("args") == project.at("runnerArgs"), "runner arguments changed");
    require(plan.at("components").size() == 2, "component count changed");
    require(plan.at("components").at(0).at("sources") == manifest.at("components").at(0).at("sources"),
            "source mapping changed");
    require(plan.at("components").at(0).at("tests") == manifest.at("components").at(0).at("tests"),
            "test mapping changed");
    require(plan.at("runner").at("list") == true, "runner list option missing");
}

void check_grouped_format_and_argv() {
    using namespace cx;
    const auto manifest = manifest_fixture();
    Json project{{"configuration", "Debug"},
                 {"runnerArgs", Json::array({"--format", "junit-suites", "--capture-output",
                                             "--name", "named case"})}};
    const auto plan = native_test_component_plan(project, manifest);
    const auto& runner = plan.at("runner");
    require(runner.at("format") == "junit-suites", "grouped format projection");
    require(runner.at("captureOutput") == true, "explicit capture option projection");
    require(runner.at("name") == "named case", "literal selector projection");
    require(runner.at("args") == project.at("runnerArgs"), "exact projected argv");
    test::Registry registry;
    int calls = 0;
    require(registry.add_function("Suite", "named case", [&](test::Context&) {
        ++calls; std::cout << "captured local output";
    }), "register selected");
    require(registry.add_function("Suite", "other", [&](test::Context&) { ++calls; }),
            "register excluded");
    Strings args{runner.at("binary").get<string>()};
    for (const auto& item : runner.at("args")) args.push_back(item.get<string>());
    std::vector<char*> argv;
    for (auto& arg : args) argv.push_back(arg.data());
    std::ostringstream out, err;
    require(test::run_main(registry, static_cast<int>(argv.size()), argv.data(), out, err) == 0,
            "actual runner accepts projected argv");
    require(calls == 1 && out.str().find("<testsuites tests=\"1\"") != string::npos &&
            out.str().find("<system-out>captured local output</system-out>") != string::npos,
            "actual grouped test output/capture");

    project["runnerArgs"] = Json::array({"--name", string("named\0ignored", 13)});
    bool rejected = false;
    try { (void)native_test_component_plan(project, manifest); }
    catch (const internal::Failure& error) {
        rejected = error.code == "invalid_native_test_component_plan" &&
                   string(error.what()).contains("embedded NUL");
    }
    require(rejected, "NUL argument must not silently truncate");
    project["runnerArgs"] = Json::array({"--format", "json"});
    auto invalid = manifest;
    invalid["testBinaries"]["Debug"] = string("test\0ignored", 12);
    rejected = false;
    try { (void)native_test_component_plan(project, invalid); }
    catch (const internal::Failure& error) {
        rejected = error.code == "invalid_native_test_component_plan" &&
                   string(error.what()).contains("embedded NUL");
    }
    require(rejected, "NUL binary must not silently truncate");
    require(native_test_component_plan(project, manifest).at("runner").at("captureOutput") == false,
            "captureOutput represents explicit option, not automatic machine-format capture");
}

} // namespace

int main() {
    check_configuration("Debug", "build/Debug/cx-test.exe");
    check_configuration("Release", "build/Release/cx-test.exe");
    check_grouped_format_and_argv();
    return 0;
}
