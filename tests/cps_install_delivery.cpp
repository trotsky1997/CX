// SPDX-License-Identifier: Apache-2.0
#include "cps_install_delivery.hpp"
#include <cassert>
using namespace cx;
using namespace cx::cps;
int main() {
    Temp arena;
    const auto root=fs::absolute(arena.dir).lexically_normal();
    fs::create_directories(root/"build");
    write(root/"build/tool","owned native product fixture");
    const auto prefix=root/"installed";
    Json mapping=Json::parse(R"({
      "format":"cx-cps-native-package-layout/1",
      "packages":[{
        "package":"Demo","version":"1.0","descriptor":"lib/cps/Demo/Demo.cps",
        "description":{"cps_version":"0.15","name":"Demo","version":"1.0","default_components":["tool"],
                       "components":{"tool":{"type":"interface"}}},
        "configurations":[{"sourceConfiguration":"dev","configuration":"Debug",
                           "artifacts":[{"node":"tool","destination":"bin/Debug/tool"}]}]
      }]
    })");
    Json artifact{{"node","tool"},{"component","tool"},{"package","Demo"},{"version","1.0"},
        {"kind","app"},{"configuration","dev"},{"path",u8(root/"build/tool")},
        {"role","target"},{"target","linux-x64"},{"linkStatus","linked"}};
    Json report{{"format","cx-build-artifacts/1"},{"status","produced"},{"ok",true},{"artifacts",Json::array({artifact})}};
    auto parsed=native_package_layout_input(mapping,prefix); assert(parsed);
    const auto packages=export_native_package_layouts(*parsed,report);
    assert(!fs::exists(prefix) && packages[0].documents.size()==2);
    const auto delivered=install_native_package_layouts(packages); assert(delivered && delivered->at("ok")==true);
    assert(delivered->at("copied").size()==1 && delivered->at("documents").size()==2 && delivered->at("manifests").size()==1);
    assert(read(prefix/"bin/Debug/tool")=="owned native product fixture");
    const auto loaded=load_package(prefix/"lib/cps/Demo/Demo.cps"); assert(loaded);
    ResolveOptions options; options.preferences={"Debug"};
    const auto resolved=resolve({*loaded},{"Demo:tool"},options); assert(resolved);
    assert(resolved->usage.tools==Strings{u8(prefix/"bin/Debug/tool")});
    const auto repeated=install_native_package_layouts(packages);
    assert(!repeated && repeated.error().code=="cps-install-package");
    write(root/"build/tool","explicit replacement fixture");
    const auto replaced=install_native_package_layouts(packages,true);
    assert(replaced && replaced->at("ok")==true && read(prefix/"bin/Debug/tool")=="explicit replacement fixture");
    auto missing=packages; missing[0].install_manifest["files"][0]["source"]=u8(root/"missing");
    assert(!install_native_package_layouts(missing,true));
    auto unsafe=mapping;
    unsafe["packages"][0]["configurations"][0]["artifacts"][0]["destination"]="../escape";
    assert(!native_package_layout_input(unsafe,prefix));
    auto alias=packages; alias[0].prefix=root;
    alias[0].install_manifest["files"][0]["destination"]="build/tool";
    assert(!install_native_package_layouts(alias,true));
    auto conflicting=packages;
    conflicting[0].documents[0].destination="bin/Debug/tool";
    assert(!install_native_package_layouts(conflicting,true));
}
