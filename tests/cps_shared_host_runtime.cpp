// SPDX-License-Identifier: Apache-2.0
#include "cps_windows_install_fixture.hpp"
#include "cps_multi_configuration_artifacts.hpp"
#include "cps_offline_package_usage.hpp"
#include "cps_installed_component_query.hpp"
#include <algorithm>
#include <cassert>

using namespace cx;
using namespace cx::cps;
int main() {
    test::WindowsInstallFixture fixture;
    // Authored observed-output fixtures, never executable tools.
    write(fixture.root/"build/ToolA.exe", "first owned tool artifact");
    write(fixture.root/"build/ToolB.exe", "second owned tool artifact");
    write(fixture.root/"build/SharedHost.dll", "one owned shared host runtime");
    auto report = fixture.report;
    auto host = report.at("artifacts")[0];
    host["role"] = "host"; host["state"] = "produced"; host["version"] = "2.0";
    host["node"] = "@host:tool-a"; host["package"] = "tool-a"; host["component"] = "tool-a";
    host["kind"] = "tool"; host["path"] = u8(fixture.root/"build/ToolA.exe");
    report["artifacts"].push_back(host);
    host["node"] = "@host:tool-b"; host["package"] = "tool-b"; host["component"] = "tool-b";
    host["path"] = u8(fixture.root/"build/ToolB.exe"); report["artifacts"].push_back(host);
    host["node"] = "@host:runtime"; host["package"] = "shared-runtime"; host["component"] = "shared-runtime";
    host["kind"] = "shared"; host["path"] = u8(fixture.root/"build/SharedHost.dll"); report["artifacts"].push_back(host);
    for (const auto& tool : {"@host:tool-a", "@host:tool-b"})
        report["graph"]["nodes"].push_back({{"id", tool}, {"kind", "tool"}, {"role", "host"},
            {"runtimeDependencies", Strings{"@host:runtime"}}});
    report["graph"]["nodes"].push_back({{"id", "@host:runtime"}, {"kind", "shared"}, {"role", "host"},
        {"runtimeDependencies", Json::array()}});
    const auto selection = [](string node, string component, string executable) {
        return Json{{"node", node}, {"component", component}, {"configuration", "Debug"},
            {"sourceConfiguration", "dev"}, {"hostTarget", "windows-x64-msvc"},
            {"destination", "tools/bin/" + executable}, {"attachToComponents", Strings{"App"}},
            {"runtime", Json::array({{{"node", "@host:runtime"}, {"destination", "tools/bin/SharedHost.dll"}}})}};
    };
    auto mapping = fixture.mapping;
    mapping["packages"][0]["hostTools"] = Json::array({
        selection("@host:tool-a", "CodegenA", "ToolA.exe"),
        selection("@host:tool-b", "CodegenB", "ToolB.exe")});
    const auto layouts = native_package_layout_input(mapping, fixture.prefix);
    assert(layouts);
    const auto exported = export_native_report_batch(*layouts, report);
    std::size_t runtime_copies = 0;
    for (const auto& file : exported[0].install_manifest.at("files"))
        if (file.at("kind") == "host-runtime") {
            ++runtime_copies;
            assert(file.at("destination") == "tools/bin/SharedHost.dll");
            assert(file.at("components") == Strings({"CodegenA", "CodegenB"}));
        }
    assert(runtime_copies == 1);
    assert(exported[0].install_manifest.at("tools").size() == 2);
    const auto installed = install_observed_native_packages(*layouts, report);
    assert(installed && installed->at("ok") == true);
    assert(read(fixture.prefix/"tools/bin/SharedHost.dll") == "one owned shared host runtime");
    assert(read(fixture.prefix/"tools/bin/ToolA.exe") == "first owned tool artifact");
    assert(read(fixture.prefix/"tools/bin/ToolB.exe") == "second owned tool artifact");
    assert(!fs::exists(fixture.prefix/"bin/SharedHost.dll"));
    for (const auto& component : {"CodegenA", "CodegenB"}) {
        const auto queried = installed_component_query(fixture.prefix, "lib/cps/App/App.install.json",
            {"App", "Debug", component});
        assert(queried && queried->at("files").size() == 2);
        bool shared = false;
        for (const auto& file : queried->at("files")) if (file.at("kind") == "host-runtime") {
            shared = true;
            assert(std::find(file.at("components").begin(), file.at("components").end(), Json(component)) != file.at("components").end());
        }
        assert(shared);
    }
    const auto usage = offline_package_usage(
        {fixture.prefix/"lib/cps/App/App.cps", fixture.prefix/"lib/cps/Front/Front.cps"}, {"App:App@Debug"});
    assert(usage);
    for (const auto& tool : {"ToolA.exe", "ToolB.exe"})
        assert(std::find(usage->usage.tools.begin(), usage->usage.tools.end(), u8(fixture.prefix/"tools/bin"/tool)) != usage->usage.tools.end());
    assert(std::find(usage->usage.runtime_files.begin(), usage->usage.runtime_files.end(),
        u8(fixture.prefix/"tools/bin/SharedHost.dll")) == usage->usage.runtime_files.end());

    // A shared destination is not permission to merge another artifact,
    // producer identity, configuration or CRT.
    write(fixture.root/"build/OtherHost.dll", "different observed host runtime");
    auto conflict = report;
    auto other_runtime = conflict.at("artifacts").back();
    other_runtime["node"] = "@host:other-runtime";
    other_runtime["path"] = u8(fixture.root/"build/OtherHost.dll");
    conflict["artifacts"].push_back(other_runtime);
    conflict["graph"]["nodes"].push_back({{"id", "@host:other-runtime"}, {"kind", "shared"}, {"role", "host"},
        {"runtimeDependencies", Json::array()}});
    for (auto& node : conflict["graph"]["nodes"])
        if (node.at("id") == "@host:tool-b") node["runtimeDependencies"] = Strings{"@host:other-runtime"};
    auto different = mapping;
    different["packages"][0]["hostTools"][1]["runtime"][0]["node"] = "@host:other-runtime";
    const auto different_layouts = native_package_layout_input(different, fixture.root/"rejected");
    assert(different_layouts);
    const auto rejected = install_observed_native_packages(*different_layouts, conflict);
    assert(!rejected && rejected.error().message.find("Shared host runtime destination") != string::npos);
    assert(!fs::exists(fixture.root/"rejected"));
    auto cross_configuration = *layouts;
    cross_configuration[0].prefix = fixture.root/"rejected-configuration";
    cross_configuration[0].host_tools[1]["configuration"] = "Release";
    assert(!install_observed_native_packages(cross_configuration, report));
    auto malformed = exported[0].install_manifest;
    for (auto& file : malformed["files"]) if (file.at("kind") == "host-runtime") file["components"] = "CodegenA";
    assert(!installed_component_query(malformed, {"App", "Debug", "CodegenA"}));
}
