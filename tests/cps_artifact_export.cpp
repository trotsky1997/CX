// SPDX-License-Identifier: Apache-2.0
#include "../src/cps.hpp"
#include <algorithm>
#include <cassert>
using namespace cx;
int main() {
    Temp arena; const auto prefix = fs::absolute(arena.dir).lexically_normal();
    const Json report{{"format", "cx-build-artifacts/1"}, {"command", "build"}, {"status", "produced"}, {"ok", true},
        {"artifacts", Json::array({{{"node", "core-debug"}, {"configuration", "Debug"}, {"kind", "shared"}},
                                  {{"node", "core-release"}, {"configuration", "Release"}, {"kind", "shared"}}})}};
    Json description{{"name", "Sample"}, {"version", "1.2"}, {"cps_path", "@prefix@/cps"}, {"default_components", Json::array({"core"})}};
    description["components"]["core"] = {{"type", "interface"}, {"includes", Json::array({"@prefix@/include"})},
        {"definitions", {{"cpp", {{"SAMPLE", "1"}}}}}};
    description["components"]["headers"] = {{"type", "interface"}, {"includes", Json::array({"@prefix@/include"})}};
    description["artifactMappings"] = Json::array({
        {{"identity", "core-debug"}, {"component", "core"}, {"type", "dylib"}, {"installedPath", "bin/core-d.dll"}, {"importLibrary", "lib/core-d.lib"}},
        {{"identity", "core-release"}, {"component", "core"}, {"type", "dylib"}, {"installedPath", "bin/core.dll"}, {"importLibrary", "lib/core.lib"}}});
    const auto exported = cps::artifact_export(report, description);
    assert(exported && exported->at("components").is_object() && exported->at("components").contains("headers"));
    assert(exported->at("components").at("core").at("configurations").at("Debug").at("link_location") == "@prefix@/lib/core-d.lib");
    auto package = cps::parse_package(*exported, prefix / "cps/Sample.cps");
    assert(package);
    cps::ResolveOptions select; select.preferences = {"Debug"}; select.target = {{"kernel", "windows"}, {"isa", "x86_64"}};
    const auto resolved = cps::resolve({*package}, {"Sample:core"}, select);
    assert(resolved);
    assert(resolved->usage.link_libraries == Strings{u8(prefix / "lib/core-d.lib")});
    assert(resolved->usage.runtime_files == Strings{u8(prefix / "bin/core-d.dll")});
    assert(resolved->usage.definitions == Strings{"SAMPLE=1"});
    const auto native = cps::native_arguments(resolved->usage, "msvc");
    assert(native && native->at("link")[0] == u8(prefix / "lib/core-d.lib"));
    assert(cps::artifact_export({{"artifactReport", report}}, description));
    auto failed = report; failed["status"] = "failed"; failed["ok"] = false;
    assert(!cps::artifact_export(failed, description));
    auto bad_path = description; bad_path["artifactMappings"][0]["installedPath"] = "../outside.dll";
    assert(!cps::artifact_export(report, bad_path));
    auto unmapped = report; unmapped["artifacts"].push_back({{"node", "unmapped"}});
    assert(!cps::artifact_export(unmapped, description));
    auto duplicate = report; duplicate["artifacts"].push_back(report["artifacts"][0]);
    assert(!cps::artifact_export(duplicate, description));
}
