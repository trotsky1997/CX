// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"

#include <cassert>

using namespace cx;
using namespace cx::cps;

int main() {
    Package package;
    package.name = "sample";
    package.version = "2.4.1";
    package.cps_version = "0.15";
    package.descriptor = "C:/sdk/lib/cps/sample.cps";
    package.prefix = "C:/sdk";
    package.default_components = {"core"};
    package.components = {
        {"core", {{"type", "interface"}, {"includes", Json::array({"${prefix}/include"})}}},
        {"static", {{"type", "archive"}, {"location", "${prefix}/lib/sample.lib"},
                    {"link_libraries", Json::array({"${prefix}/lib/sample.lib"})}}}
    };
    package.raw = {{"name", "sample"}, {"version", "2.4.1"},
                   {"components", package.components}};

    auto interface_package = registry_package(package, "core");
    assert(interface_package);
    assert((*interface_package)["schema"] == "cx-package/1");
    assert((*interface_package)["provider"] == "cps");
    assert((*interface_package)["native"]["name"] == "sample");
    assert((*interface_package)["provenance"]["version"] == "2.4.1");
    assert((*interface_package)["provenance"]["component"] == "core");
    assert((*interface_package)["provenance"]["material"]["available"] == false);
    assert((*interface_package)["usage"].contains("includes"));

    auto archive_package = registry_package(package, "static");
    assert(archive_package);
    assert((*archive_package)["component"]["name"] == "static");
    assert((*archive_package)["provenance"]["installed_paths"].contains("location"));

    auto missing = registry_package(package, "missing");
    assert(!missing);
    assert(missing.error().code == "component-not-found");
}
