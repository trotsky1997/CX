// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cps_native_install_runtime.hpp"
namespace cx::cps::test {
struct WindowsInstallFixture {
    Temp arena;
    Path root=fs::absolute(arena.dir).lexically_normal();
    Path prefix=root/"installed";
    Json report,mapping;
    WindowsInstallFixture() {
        fs::create_directories(root/"build");
        write(root/"build/App.exe","owned executable product fixture");
        write(root/"build/Front.dll","owned DLL product fixture");
        write(root/"build/Front.lib","owned import-library product fixture");
        write(root/"build/Front.pdb","explicit program-PDB product fixture");
        Json abi{{"family","msvc"},{"target","x64"},{"toolsetVersion","14.40"},{"sdkVersion","10.0"},
            {"runtime","MDd"},{"configuration","dev"}};
        const auto artifact=[&](string node,string package,string kind,string file) {
            return Json{{"node",node},{"component",package},{"package",package},{"version","1.0"},
                {"kind",kind},{"path",u8(root/"build"/file)},{"configuration","dev"},
                {"role","target"},{"target","windows-x64-msvc"},{"linkStatus","linked"},{"abi",abi}};
        };
        auto app=artifact("app","App","app","App.exe");
        auto front=artifact("front","Front","shared","Front.dll");
        front["importLibrary"]={{"path",u8(root/"build/Front.lib")},{"role","import-library"},{"state","produced"},{"abi",abi}};
        front["debugArtifacts"]=Json::array({{{"kind","program-pdb"},{"path",u8(root/"build/Front.pdb")},{"state","produced"}}});
        report={{"format","cx-build-artifacts/1"},{"command","build"},{"status","produced"},{"ok",true},
            {"configuration","dev"},{"target","windows-x64-msvc"},{"artifacts",Json::array({app,front})},
            {"graph",{{"nodes",Json::array({
                {{"id","app"},{"kind","app"},{"role","target"},{"runtimeDependencies",Strings{"front"}}},
                {{"id","front"},{"kind","shared"},{"role","target"},{"runtimeDependencies",Json::array()}}
            })},{"roots",Strings{"app"}},{"edgeModel","msvc-link-dependencies"}}}};
        mapping=Json::parse(R"({
          "format":"cx-cps-native-package-layout/1","packages":[
            {"package":"App","version":"1.0","descriptor":"lib/cps/App/App.cps",
             "description":{"cps_version":"0.15","name":"App","version":"1.0","default_components":["App"],
               "requires":{"Front":{"version":"1.0"}},"components":{"App":{"type":"interface","requires":["Front:Front@@"]}}},
             "configurations":[{"sourceConfiguration":"dev","configuration":"Debug","artifacts":[
               {"node":"app","destination":"bin/App.exe"}]}],
             "runtimeStages":[{"node":"app","configuration":"Debug","destination":"bin"}]},
            {"package":"Front","version":"1.0","descriptor":"lib/cps/Front/Front.cps",
             "description":{"cps_version":"0.15","name":"Front","version":"1.0","default_components":["Front"],
               "components":{"Front":{"type":"interface"}}},
             "configurations":[{"sourceConfiguration":"dev","configuration":"Debug","artifacts":[
               {"node":"front","destination":"lib/Debug/Front.dll","linkDestination":"lib/Debug/Front.lib",
                "debugDestinations":{"program-pdb":"symbols/Front.pdb"}}]}]}
          ]})");
    }
    std::vector<NativePackageLayout> layouts(const Path& destination={}) const {
        auto parsed=native_package_layout_input(mapping,destination.empty()?prefix:destination);
        if(!parsed) throw std::runtime_error(parsed.error().message);
        return std::move(*parsed);
    }
};
}
