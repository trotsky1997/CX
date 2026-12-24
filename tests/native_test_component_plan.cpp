// SPDX-License-Identifier: Apache-2.0
#include "native_test_component_plan.hpp"
#include "cx/test/runner_main.hpp"

#include <cstdlib>
#include <iostream>
#include <string>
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

} // namespace

int main() {
    check_configuration("Debug", "build/Debug/cx-test.exe");
    check_configuration("Release", "build/Release/cx-test.exe");
    return 0;
}
