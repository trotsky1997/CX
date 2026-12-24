// SPDX-License-Identifier: Apache-2.0
#include "../src/cps_public_components.hpp"

#include <cassert>

using namespace cx;

// Source-only fixtures. The first manifest mirrors the supplied cx-core package.
int main() {
    const Json core = {
        {"package", {{"name", "cx-core"}, {"version", "0.1.0"}, {"cpp", 29}, {"license", "Apache-2.0"}}},
        {"toolchain", {{"compiler", "cxc"}, {"channel", "preview"}}},
        {"native", {
            {"kind", "static"}, {"output", "libcx-core.a"}, {"modules", true}, {"reproducible", true},
            {"sources", Json::array({"support/cx/core.cppm"})},
            {"module-interfaces", {{"support/cx/core.cppm", "PUBLIC"}}},
            {"common", {{"includes", Json::array({"support"})},
                        {"defines", Json::array({"NOMINMAX", "WIN32_LEAN_AND_MEAN"})}}}
        }}
    };
    const Json install = {
        {"cps_path", "@prefix@/lib/cps/cx-core"},
        {"installedPath", "lib/libcx-core.a"},
        {"includePaths", {{"support", "include"}}}
    };
    const auto result = cps::public_components(core, install);
    assert(result);
    assert(result->at("name") == "cx-core");
    assert(result->at("version") == "0.1.0");
    const auto& component = result->at("components").at("cx-core");
    assert(component.at("type") == "archive");
    assert(component.at("location") == "@prefix@/lib/libcx-core.a");
    assert(component.at("includes") == Json::array({"@prefix@/include"}));
    const Json expected_definitions={{"*",{{"NOMINMAX",nullptr},{"WIN32_LEAN_AND_MEAN",nullptr}}}};
    assert(component.at("definitions") == expected_definitions);
    const auto parsed_core=cps::parse_package(*result,fs::current_path()/"installed/lib/cps/cx-core/cx-core.cps");
    assert(parsed_core);
    const auto selected_core=cps::select_component(*parsed_core,"cx-core",{});
    assert(selected_core);
    const auto usage_core=cps::component_usage(*parsed_core,*selected_core,"cpp");
    assert(usage_core && usage_core->definitions==Strings({"NOMINMAX","WIN32_LEAN_AND_MEAN"}));
    assert(result->at("components").size() == 1);

    Json missing = install;
    missing.erase("installedPath");
    assert(!cps::public_components(core, missing));
    missing = install;
    missing.erase("includePaths");
    assert(!cps::public_components(core, missing));
    missing = install;
    missing["installedPath"] = "../lib/libcx-core.a";
    assert(!cps::public_components(core, missing));

    Json shared = core;
    shared["native"]["kind"] = "shared";
    shared["native"]["common"]["compile-flags"] = Json::array({"-fvisibility=hidden"});
    shared["native"]["common"]["link-flags"] = Json::array({"-pthread"});
    shared["dependencies"] = {
        {"math", {{"visibility", "PUBLIC"}}},
        {"internal", {{"visibility", "PRIVATE"}}}
    };
    Json shared_install = install;
    shared_install["installedPath"] = "bin/cx-core.dll";
    shared_install["linkPath"] = "lib/cx-core.lib";
    shared_install["dependencyReferences"] = {{"math", "math:math"}};
    const auto shared_result = cps::public_components(shared, shared_install);
    assert(shared_result);
    const auto& dylib = shared_result->at("components").at("cx-core");
    assert(dylib.at("type") == "dylib");
    assert(dylib.at("link_location") == "@prefix@/lib/cx-core.lib");
    assert(dylib.at("requires") == Json::array({"math:math"}));
    assert(shared_result->at("requires").at("math").at("components") == Json::array({"math"}));
    assert(dylib.at("compile_flags") == Json::array({"-fvisibility=hidden"}));
    assert(dylib.at("link_flags") == Json::array({"-pthread"}));
    shared_install.erase("dependencyReferences");
    assert(!cps::public_components(shared, shared_install));

    Json executable = core;
    executable["native"]["kind"] = "executable";
    Json executable_install = install;
    executable_install["installedPath"] = "bin/cx-core.exe";
    const auto executable_result = cps::public_components(executable, executable_install);
    assert(executable_result);
    assert(executable_result->at("components").at("cx-core").at("type") == "executable");

    Json interface = core;
    interface["native"]["kind"] = "interface";
    Json interface_install = install;
    interface_install.erase("installedPath");
    const auto interface_result = cps::public_components(interface, interface_install);
    assert(interface_result);
    const auto& iface = interface_result->at("components").at("cx-core");
    assert(iface.at("type") == "interface");
    assert(!iface.contains("location"));
}
