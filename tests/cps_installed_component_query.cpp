// SPDX-License-Identifier: Apache-2.0
#include "../src/cps_installed_component_query.hpp"

#include <cassert>

using namespace cx;
using namespace cx::cps;

int main() {
    const auto manifest = Json::parse(R"json({
      "package": "Example",
      "version": "1.2.0",
      "configuration": "Release",
      "components": ["Core", "Headers", "Empty"],
      "files": [
        {"destination": "lib/core.lib", "kind": "link", "component": "Core"},
        {"destination": "bin/core.dll", "kind": "runtime", "component": "Core"},
        {"destination": "include/core.h", "kind": "component", "component": "Headers"},
        {"destination": "lib/debug.lib", "kind": "link", "component": "Core", "configuration": "Debug"},
        {"destination": "lib/Example.cps", "kind": "base"}
      ],
      "runtimeReferences": [
        {"path": "external/dependency.dll", "component": "Core"}
      ]
    })json");

    const auto original = manifest;
    auto all = installed_component_query(manifest);
    assert(all && all->at("files").size() == 5);
    assert(all->at("runtimeReferences").size() == 1);
    auto core = installed_component_query(manifest, {"Example", "Release", "Core"});
    assert(core);
    assert(core->at("files").size() == 2);
    assert(core->at("runtimeReferences").size() == 1);
    assert(core->at("runtimeReferences").at(0).at("path") == "external/dependency.dll");
    assert(core->at("files").at(0).at("kind") == "link");

    auto debug = installed_component_query(manifest, {"Example", "Debug", "Core"});
    assert(debug && debug->at("files").size() == 1);
    assert(debug->at("runtimeReferences").empty());
    auto empty = installed_component_query(manifest, {"Example", "Release", "Empty"});
    assert(empty && empty->at("files").empty());
    auto missing = installed_component_query(manifest, {"Example", "Release", "Missing"});
    assert(!missing && missing.error().code == "component-not-found");
    auto wrong_package = installed_component_query(manifest, {"Other", {}, {}});
    assert(!wrong_package && wrong_package.error().code == "package-not-found");
    auto wrong_config = installed_component_query(manifest, {"Example", "Absent", {}});
    assert(!wrong_config && wrong_config.error().code == "configuration-not-found");
    assert(manifest == original);

    const auto malformed = Json::parse(R"({"package":"Example","files":[{"component":"Core"}]})");
    auto invalid = installed_component_query(malformed);
    assert(!invalid && invalid.error().code == "invalid-install-manifest");
    auto traversal = installed_component_query(Path("prefix"), Path("../manifest.json"));
    assert(!traversal && traversal.error().code == "invalid-manifest-path");
}
