// SPDX-License-Identifier: Apache-2.0
#include "cps_tool_runtime_closure.hpp"

#include <cassert>

using namespace cx;

using namespace cx::cps;

namespace {

Json manifest_fixture() {
    return Json{
        {"package", "SDK"}, {"configuration", "Release"},
        {"files", Json::array({
            Json{{"kind", "host-runtime"}, {"destination", "bin/shared.dll"},
                 {"components", Json::array({"compiler", "generator"})}},
            Json{{"kind", "host-runtime"}, {"path", "lib/compiler.dll"}, {"component", "compiler"},
                 {"target", "host-x64"}},
            Json{{"kind", "host-runtime"}, {"path", "bin/debug.dll"}, {"component", "compiler"},
                 {"configuration", "Debug"}},
            Json{{"kind", "runtime"}, {"path", "bin/target.dll"}, {"component", "compiler"}},
            Json{{"kind", "link"}, {"path", "lib/link.lib"}, {"component", "compiler"}}
        })}
    };
}

ResolvedToolIdentity binding(const string& tool, const string& component,
                             const string& config = "Release", const string& target = "host-x64") {
    return {tool, {"SDK", component, config, target}};
}

void shared_ownership_and_target_exclusion() {
    Usage usage;
    usage.tools = {"/sdk/bin/compiler", "/sdk/bin/generator", "/sdk/bin/compiler"};
    auto result = tool_runtime_closure(usage, manifest_fixture(),
        {binding(usage.tools[0], "compiler"), binding(usage.tools[1], "generator")});
    assert(result);
    assert(result->at("tools").size() == 2);
    assert(result->at("tools").at(0).at("identity").at("target") == "host-x64");
    assert(result->at("tools").at(0).at("files") == Json::array({"bin/shared.dll", "lib/compiler.dll"}));
    assert(result->at("tools").at(1).at("files") == Json::array({"bin/shared.dll"}));
    assert(result->at("missing").empty());
    assert(result->at("ambiguous").empty());
}

void identity_evidence() {
    Usage usage;
    usage.tools = {"missing", "ambiguous", "foreign", "valid"};
    auto foreign = binding("foreign", "compiler");
    foreign.identity.package = "Other";
    auto result = tool_runtime_closure(usage, manifest_fixture(), {
        binding("ambiguous", "compiler"), binding("ambiguous", "generator"), foreign,
        binding("valid", "compiler"), binding("valid", "compiler")});
    assert(result);
    assert(result->at("tools").size() == 1);
    assert(result->at("missing").size() == 2);
    assert(result->at("ambiguous").at(0).at("reason") == "multiple-identities");
}

void configuration_and_target_ambiguity() {
    Usage usage;
    usage.tools = {"release", "debug"};
    auto manifest = manifest_fixture();
    manifest["files"] = Json::array({
        Json{{"kind", "host-runtime"}, {"path", "bin/common.dll"}, {"component", "compiler"},
             {"configuration", ""}},
        Json{{"kind", "host-runtime"}, {"path", "bin/debug.dll"}, {"component", "compiler"},
             {"configuration", "Debug"}}
    });
    auto result = tool_runtime_closure(usage, manifest, {
        binding("release", "compiler"), binding("debug", "compiler", "Debug")});
    assert(result);
    assert(result->at("tools").at(0).at("files").empty());
    assert(result->at("tools").at(1).at("files") == Json::array({"bin/debug.dll"}));
    assert(result->at("ambiguous").at(0).at("path") == "bin/common.dll");

    usage.tools = {"x64", "arm"};
    manifest["files"] = Json::array({Json{{"kind", "host-runtime"}, {"path", "bin/shared.dll"},
                                          {"component", "compiler"}}});
    result = tool_runtime_closure(usage, manifest, {
        binding("x64", "compiler"), binding("arm", "compiler", "Release", "host-arm")});
    assert(result && result->at("ambiguous").size() == 1);
    assert(result->at("tools").at(0).at("files").empty());
}

void collisions_and_paths() {
    Usage usage;
    usage.tools = {"compiler"};
    auto manifest = manifest_fixture();
    manifest["files"] = Json::array({
        Json{{"kind", "host-runtime"}, {"path", "bin\\shared.dll"}, {"component", "compiler"}},
        Json{{"kind", "runtime"}, {"path", "bin/shared.dll"}}
    });
    auto result = tool_runtime_closure(usage, manifest, {binding("compiler", "compiler")});
    assert(result);
    assert(result->at("tools").at(0).at("files").empty());
    assert(result->at("ambiguous").at(0).at("reason") == "target-runtime-collision");
    manifest["files"][0]["path"] = "bin/../escape.dll";
    assert(!tool_runtime_closure(usage, manifest, {binding("compiler", "compiler")}));
    manifest["files"][0]["path"] = "C:\\outside.dll";
    assert(!tool_runtime_closure(usage, manifest, {binding("compiler", "compiler")}));
}

void malformed_manifest() {
    Usage usage;
    auto manifest = manifest_fixture();
    manifest["files"][0]["components"] = Json::array({42});
    assert(!tool_runtime_closure(usage, manifest, {}));
    assert(!tool_runtime_closure(usage, Json::object(), {}));
}

} // namespace

int main() {
    shared_ownership_and_target_exclusion();
    identity_evidence();
    configuration_and_target_ambiguity();
    collisions_and_paths();
    malformed_manifest();
}
