// SPDX-License-Identifier: Apache-2.0
#include "cps_windows_install_fixture.hpp"
#include "cps_multi_configuration_artifacts.hpp"
#include "cps_offline_package_usage.hpp"
#include "cps_installed_component_query.hpp"
#include <cassert>
using namespace cx;
using namespace cx::cps;
int main() {
    test::WindowsInstallFixture fixture;
    write(fixture.root/"build/Generator.exe","owned observed host tool fixture");
    write(fixture.root/"build/GeneratorRuntime.dll","owned observed host DLL fixture");
    auto report=fixture.report;
    auto executable=report["artifacts"][0];
    executable["node"]="@host:generator"; executable["package"]="generator"; executable["component"]="generator";
    executable["version"]="2.0"; executable["kind"]="tool"; executable["role"]="host";
    executable["state"]="produced"; executable["path"]=u8(fixture.root/"build/Generator.exe");
    auto runtime=executable;
    runtime["node"]="@host:runtime"; runtime["kind"]="shared"; runtime["package"]="generator-runtime";
    runtime["path"]=u8(fixture.root/"build/GeneratorRuntime.dll");
    report["artifacts"].push_back(executable); report["artifacts"].push_back(runtime);
    report["graph"]["nodes"].push_back({{"id","@host:generator"},{"kind","tool"},{"role","host"},{"runtimeDependencies",Strings{"@host:runtime"}}});
    report["graph"]["nodes"].push_back({{"id","@host:runtime"},{"kind","shared"},{"role","host"},{"runtimeDependencies",Json::array()}});
    auto mapping=fixture.mapping;
    mapping["packages"][0]["hostTools"]=Json::array({{{"node","@host:generator"},{"component","Codegen"},
        {"configuration","Debug"},{"sourceConfiguration","dev"},{"hostTarget","windows-x64-msvc"},
        {"observedPackage","generator"},{"observedVersion","2.0"},{"destination","tools/bin/Generator.exe"},
        {"attachToComponents",Strings{"App"}},
        {"runtime",Json::array({{{"node","@host:runtime"},{"destination","tools/bin/GeneratorRuntime.dll"}}})}}});
    auto layouts=native_package_layout_input(mapping,fixture.prefix); assert(layouts);
    auto exported=export_native_report_batch(*layouts,report);
    assert(exported[0].install_manifest.at("tools").size()==1);
    auto stages=native_install_runtime_plans(*layouts,exported,report); assert(stages && stages->size()==1);
    assert(stages->front().plan.files.size()==1); // Front.dll, never host codegen or its DLL.
    auto installed=install_observed_native_packages(*layouts,report); assert(installed && installed->at("ok")==true);
    assert(read(fixture.prefix/"tools/bin/Generator.exe")=="owned observed host tool fixture");
    assert(read(fixture.prefix/"tools/bin/GeneratorRuntime.dll")=="owned observed host DLL fixture");
    assert(!fs::exists(fixture.prefix/"bin/GeneratorRuntime.dll"));
    auto usage=offline_package_usage({fixture.prefix/"lib/cps/App/App.cps",fixture.prefix/"lib/cps/Front/Front.cps"},
        {"App:App@Debug"});
    assert(usage && std::find(usage->usage.tools.begin(),usage->usage.tools.end(),
        u8(fixture.prefix/"tools/bin/Generator.exe"))!=usage->usage.tools.end());
    assert(std::find(usage->usage.tools.begin(),usage->usage.tools.end(),
        u8(fixture.prefix/"tools/bin/GeneratorRuntime.dll"))==usage->usage.tools.end());
    bool compile_tool=false;
    for(const auto& selected:usage->selected) if(selected.at("component")=="Codegen") {
        compile_tool=selected.at("compile")==true && selected.at("link")==false && selected.at("runtime")==false;
        const auto& identity=selected.at("attributes").at("x_cx_host_tool");
        assert(identity.at("target")=="windows-x64-msvc" && identity.at("observedPackage")=="generator");
        const auto& companion=selected.at("attributes").at("x_cx_host_runtime")[0];
        assert(companion.at("location")=="@prefix@/tools/bin/GeneratorRuntime.dll" && !companion.contains("source"));
    }
    assert(compile_tool);
    auto info=installed_component_query(fixture.prefix,"lib/cps/App/App.install.json",{"App","Debug","Codegen"});
    assert(info && info->at("files").size()==2);
    auto wrong=report; wrong["artifacts"][2]["role"]="target";
    assert(!install_observed_native_packages(*layouts,wrong));
    wrong=report; wrong["artifacts"][3]["abi"]["runtime"]="MD";
    assert(!install_observed_native_packages(*layouts,wrong));
    auto missing=*layouts; missing[0].host_tools[0]["hostTarget"]="windows-arm64-msvc";
    assert(!install_observed_native_packages(missing,report));
}
