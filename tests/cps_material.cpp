// SPDX-License-Identifier: Apache-2.0
#include "../src/cps_material.hpp"

#include <cassert>

int main() {
    using namespace cx;
    using namespace cx::cps;

    Resolution resolution;
    resolution.selected = Json::array({Json{{"package", "sample"},
                                        {"component", "core"},
                                        {"configuration", "release"},
                                        {"attributes", Json{{"type", "shared"}}}}});
    resolution.usage.includes = {"/opt/sample/include"};
    resolution.usage.definitions = {"SAMPLE_ABI=7"};
    resolution.usage.compile_flags = {"-fPIC"};
    resolution.usage.link_libraries = {"sample_core", "m"};
    resolution.usage.runtime_files = {"/opt/sample/lib/libsample.so"};
    resolution.usage.tools = {"sample-gen=/opt/sample/bin/sample-gen"};
    resolution.usage.module_metadata = {"/opt/sample/share/sample/modules.json"};

    Package package;
    package.name = "sample";
    package.version = "2.1";
    package.compat_version = "2";
    package.prefix = "/opt/sample";
    package.raw = Json{{"abi", "cxx20"}, {"variant", "release-x64"},
                       {"generated_free", true}};

    auto result = material_record(resolution, {package}, "gnu");
    assert(result);
    const Json& record = *result;
    assert(record["selected"][0]["component"] == "core");
    assert(record["selected"][0]["abi"] == "cxx20");
    assert(record["selected"][0]["variant"] == "release-x64");
    assert(record["interface"]["includes"][0] == "/opt/sample/include");
    assert(record["link"]["libraries"][0] == "sample_core");
    assert(record["link"]["order_preserved"] == true);
    assert(record["artifacts"]["runtime_files"][0] ==
           "/opt/sample/lib/libsample.so");
    assert(record["exports"]["tools"][0] ==
           "sample-gen=/opt/sample/bin/sample-gen");

    auto bad_backend = material_record(resolution, {package}, "other");
    assert(!bad_backend);
    auto missing_package = material_record(resolution, {}, "cxc");
    assert(!missing_package);

    resolution.selected = Json::array({Json{{"package", "header-only"},
                                        {"component", "api"},
                                        {"configuration", "debug"},
                                        {"attributes", Json{{"type", "interface"}}}}});
    Package interface_package;
    interface_package.name = "header-only";
    interface_package.raw = Json{{"variant", "debug"}, {"generated_free", true}};
    resolution.usage.link_libraries.clear();
    auto interface_result = material_record(resolution, {interface_package}, "msvc");
    assert(interface_result);
    assert((*interface_result)["selected"][0]["attributes"]["type"] == "interface");
    assert((*interface_result)["link"]["libraries"].empty());
    assert((*interface_result)["generated_free"] == true);
}
