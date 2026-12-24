// SPDX-License-Identifier: Apache-2.0
#include "cps_windows_install_fixture.hpp"
#include "cps_workspace_export.hpp"
#include <cassert>
using namespace cx;
using namespace cx::cps;
int main() {
    test::WindowsInstallFixture fixture;
    Json manifests{
        {"App",{{"package",{{"name","App"},{"version","1.0"},{"cpp",20}}},
            {"native",{{"kind","app"}}},{"dependencies",{{"Front","workspace"}}}}},
        {"Front",{{"package",{{"name","Front"},{"version","1.0"},{"cpp",20}}},
            {"native",{{"kind","shared"}}}}}
    };
    Json mapping{{"format","cx-cps-workspace-installation/1"},{"configuration","Debug"},
        {"platform",{{"kernel","windows"},{"isa","x86_64"},{"c_runtime","msvcrt"},{"cpp_runtime","msvc"}}},
        {"packages",{
            {"App",{{"manifest","packages/App/cx.toml"},{"installedPath","bin/App.exe"},
                {"dependencyMappings",{{"Front",{{"visibility","PUBLIC"},{"reference","Front:Front@@"}}}}}}},
            {"Front",{{"manifest","packages/Front/cx.toml"},{"installedPath","lib/Debug/Front.dll"},{"linkPath","lib/Debug/Front.lib"}}}
        }},{"nativeLayout",fixture.mapping}};
    const auto declared=export_workspace_installation(manifests,mapping); assert(declared);
    const auto exported=observe_workspace_installation(*declared,mapping,fixture.report,fixture.prefix);
    assert(exported && !fs::exists(fixture.prefix));
    assert(exported->at("artifactObservation").at("materializedArtifacts")==false);
    const auto& front=exported->at("files").at("lib/cps/Front/Front@Debug.cps").at("components").at("Front");
    assert(front.at("location")=="@prefix@/lib/Debug/Front.dll");
    assert(front.at("link_location")=="@prefix@/lib/Debug/Front.lib");
    assert(front.at("x_cx_debug_artifacts").at("program-pdb")=="@prefix@/symbols/Front.pdb");
    assert(exported->at("runtimePlans").size()==1 && exported->at("runtimePlans")[0].at("files").size()==1);
    auto layouts=native_package_layout_input(*exported,fixture.prefix);
    assert(layouts && layouts->size()==2);
    const auto delivered=install_observed_native_packages(*layouts,fixture.report);
    assert(delivered && delivered->at("ok")==true);
    assert(read(fixture.prefix/"bin/Front.dll")=="owned DLL product fixture");
    auto wrong=mapping;
    wrong["nativeLayout"]["packages"][0]["version"]="2.0";
    assert(!observe_workspace_installation(*declared,wrong,fixture.report,fixture.root/"wrong"));
    assert(!fs::exists(fixture.root/"wrong"));
    auto incomplete=mapping;
    incomplete["nativeLayout"]["packages"].erase(1);
    assert(!observe_workspace_installation(*declared,incomplete,fixture.report,fixture.root/"incomplete"));
}
