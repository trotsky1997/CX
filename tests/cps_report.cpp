// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"

#include <cassert>

int main() {
    using namespace cx;
    using namespace cx::cps;

    Usage usage;
    usage.includes = {"include/z", "include/a"};
    usage.embeds = {"embed/second", "embed/first"};
    usage.definitions = {"Z=2", "A=1"};
    usage.compile_flags = {"-first", "-second"};
    usage.compile_features = {"cxx_std_20", "cxx_std_23"};
    usage.link_libraries = {"alpha", "beta"};
    usage.link_flags = {"-Wl,one", "-Wl,two"};
    usage.link_features = {"feature-one", "feature-two"};
    usage.link_languages = {"C", "CXX"};
    usage.runtime_files = {"bin/one", "bin/two"};
    usage.tools = {"tool-a", "tool-b"};
    usage.module_metadata = {"modules/a", "modules/b"};

    const Json usage_report = usage_json(usage);
    assert(usage_report.at("format") == "cx.cps.usage/1");
    assert(usage_report.at("includes") == Json({"include/z", "include/a"}));
    assert(usage_report.at("embeds") == Json({"embed/second", "embed/first"}));
    assert(usage_report.at("definitions") == Json({"Z=2", "A=1"}));
    assert(usage_report.at("compile_flags") == Json({"-first", "-second"}));
    assert(usage_report.at("compile_features") == Json({"cxx_std_20", "cxx_std_23"}));
    assert(usage_report.at("link_libraries") == Json({"alpha", "beta"}));
    assert(usage_report.at("link_flags") == Json({"-Wl,one", "-Wl,two"}));
    assert(usage_report.at("link_features") == Json({"feature-one", "feature-two"}));
    assert(usage_report.at("link_languages") == Json({"C", "CXX"}));
    assert(usage_report.at("runtime_files") == Json({"bin/one", "bin/two"}));
    assert(usage_report.at("tools") == Json({"tool-a", "tool-b"}));
    assert(usage_report.at("module_metadata") == Json({"modules/a", "modules/b"}));

    Package package;
    package.descriptor = Path("install/share/cps/sample.cps");
    package.prefix = Path("install");
    package.name = "sample";
    package.cps_version = "0.15";
    package.version = "1.2.3";
    package.compat_version = "1.2";
    package.version_schema = "simple";
    package.default_components = {"core", "extras"};
    package.configurations = {"Debug", "Release"};
    package.platform = Json{{"system", "linux"}, {"architecture", "x86_64"}};
    package.requirements = Json{{"packages", Json::array({"base", "codec"})}};
    package.components = Json{{"core", Json{{"type", "interface"}}},
                              {"extras", Json{{"type", "archive"}}}};
    package.raw = Json{{"x-vendor-data", Json{{"ordered", Json::array({"second", "first"})}}},
                       {"x-vendor-note", "preserve me"}};

    const Json package_report = package_json(package);
    assert(package_report.at("format") == "cx.cps.package/1");
    assert(package_report.at("source").at("descriptor") == "install/share/cps/sample.cps");
    assert(package_report.at("prefix") == "install");
    assert(package_report.at("name") == "sample");
    assert(package_report.at("cps_version") == "0.15");
    assert(package_report.at("version") == "1.2.3");
    assert(package_report.at("compat_version") == "1.2");
    assert(package_report.at("version_schema") == "simple");
    assert(package_report.at("default_components") == Json({"core", "extras"}));
    assert(package_report.at("configurations") == Json({"Debug", "Release"}));
    assert(package_report.at("platform") == package.platform);
    assert(package_report.at("requirements") == package.requirements);
    assert(package_report.at("components") == package.components);
    assert(package_report.at("raw") == package.raw);
    assert(package_report.at("raw").at("x-vendor-data").at("ordered") ==
           Json({"second", "first"}));
}
