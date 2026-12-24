// SPDX-License-Identifier: Apache-2.0
#include "cps_windows_install_fixture.hpp"
#include "cps_multi_configuration_artifacts.hpp"
#include <cassert>
using namespace cx;
using namespace cx::cps;
int main() {
    test::WindowsInstallFixture fixture;
    const auto vendor=fixture.root/"vendor";
    fs::create_directories(vendor/"lib/cps/Vendor"); fs::create_directories(vendor/"bin"); fs::create_directories(vendor/"lib");
    write(vendor/"bin/Vendor.dll","explicit installed runtime fixture");
    write(vendor/"lib/Vendor.lib","explicit installed link product fixture");
    Json descriptor{{"cps_version","0.15"},{"name","Vendor"},{"version","1.0"},{"cps_path","@prefix@/lib/cps/Vendor"},
        {"configurations",Strings{"Debug"}},{"default_components",Strings{"Vendor"}},
        {"components",{{"Vendor",{{"type","dylib"},{"location","@prefix@/bin/Vendor.dll"},{"link_location","@prefix@/lib/Vendor.lib"},
            {"configurations",{{"Debug",{{"x_cx_native_target","windows-x64-msvc"}}}}}}}}}};
    const auto file=vendor/"lib/cps/Vendor/Vendor.cps"; write(file,descriptor.dump(2));
    auto mapping=fixture.mapping;
    mapping["packages"].erase(mapping["packages"].begin()+1);
    auto& app=mapping["packages"][0];
    app["description"]["requires"]={{"Vendor",{{"version","1.0"}}}};
    app["description"]["components"]["App"]["requires"]=Strings{"Vendor:Vendor@@"};
    app["externalRuntime"]=Json::array({{{"node","cps:Vendor"},{"package","Vendor"},{"version","1.0"},{"component","Vendor"},
        {"descriptor",u8(file)},{"configuration","Debug"},{"sourceConfiguration","dev"},{"target","windows-x64-msvc"}}});
    auto report=fixture.report;
    report["artifacts"].erase(report["artifacts"].begin()+1);
    report["graph"]["nodes"]=Json::array({
        {{"id","app"},{"kind","app"},{"role","target"},{"runtimeDependencies",Strings{"cps:Vendor"}}},
        {{"id","cps:Vendor"},{"kind","installed"},{"role","target"},{"runtimeDependencies",Json::array()}}});
    auto layouts=native_package_layout_input(mapping,fixture.prefix); assert(layouts);
    const auto exports=export_native_report_batch(*layouts,report);
    auto stages=native_install_runtime_plans(*layouts,exports,report); assert(stages && stages->size()==1);
    assert(stages->front().plan.files.size()==1 && stages->front().plan.files[0].source==vendor/"bin/Vendor.dll");
    auto installed=install_observed_native_packages(*layouts,report); assert(installed && installed->at("ok")==true);
    assert(read(fixture.prefix/"bin/Vendor.dll")=="explicit installed runtime fixture");
    assert(!fs::exists(fixture.prefix/"bin/Vendor.lib"));
    auto omitted=*layouts; omitted[0].external_runtime=Json::array();
    assert(!native_install_runtime_plans(omitted,exports,report));
    auto wrong=*layouts; wrong[0].external_runtime[0]["configuration"]="Release";
    assert(!native_install_runtime_plans(wrong,exports,report));
}
