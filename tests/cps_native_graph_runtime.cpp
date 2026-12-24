// SPDX-License-Identifier: Apache-2.0
#include "native_artifacts.hpp"
#include "cps_native_install_runtime.hpp"
#include <cassert>
using namespace cx;
using namespace cx::cps;
int main() {
    Temp arena;
    const auto root=fs::absolute(arena.dir).lexically_normal();
    fs::create_directories(root/"build");
    write(root/"build/app","native application fixture");
    write(root/"build/libfront.so","native shared product fixture");
    write(root/"build/codegen","host tool fixture");
    const auto config=[](string name,string kind) {
        return Json{{"name",name},{"version","1.0"},{"cpp",20},{"native",{{"kind",kind}}}};
    };
    Plan plan; plan.root=root; plan.target=machine("linux-x64"); plan.roots={"app"};
    plan.nodes.emplace("app",Node{"app","App",root,false,config("App","app"),{"front"},{"codegen"}});
    plan.nodes.emplace("front",Node{"front","Front",root,false,config("Front","shared"),{},{}});
    plan.nodes.emplace("codegen",Node{"codegen","Codegen",root,true,config("Codegen","app"),{},{}});
    Compiler compiler; compiler.family="cxc"; compiler.triple="x86_64-unknown-linux-gnu";
    std::map<string,Path> products{{"app",root/"build/app"},{"front",root/"build/libfront.so"},{"codegen",root/"build/codegen"}};
    const auto report=native_artifact_report(plan,compiler,Options{},products,{{"app","linked"},{"front","cached"},{"codegen","linked"}});
    assert(report.at("graph").at("edgeModel")=="native-plan-deps");
    Json mapping=Json::parse(R"({"format":"cx-cps-native-package-layout/1","packages":[
      {"package":"App","version":"1.0","descriptor":"lib/cps/App/App.cps",
       "description":{"cps_version":"0.15","name":"App","version":"1.0","default_components":["App"],
         "requires":{"Front":{"version":"1.0"}},"components":{"App":{"type":"interface","requires":["Front:Front@@"]}}},
       "configurations":[{"sourceConfiguration":"dev","configuration":"Debug","artifacts":[{"node":"app","destination":"bin/app"}]}],
       "runtimeStages":[{"node":"app","configuration":"Debug","destination":"bin"}]},
      {"package":"Front","version":"1.0","descriptor":"lib/cps/Front/Front.cps",
       "description":{"cps_version":"0.15","name":"Front","version":"1.0","default_components":["Front"],"components":{"Front":{"type":"interface"}}},
       "configurations":[{"sourceConfiguration":"dev","configuration":"Debug","artifacts":[{"node":"front","destination":"lib/libfront.so"}]}]}
    ]})");
    const auto prefix=root/"install";
    auto layouts=native_package_layout_input(mapping,prefix); assert(layouts);
    const auto exports=export_native_package_layouts(*layouts,report);
    auto stages=native_install_runtime_plans(*layouts,exports,report); assert(stages && stages->size()==1);
    assert(stages->front().plan.files.size()==1 && stages->front().plan.files[0].source==prefix/"lib/libfront.so");
    const auto installed=install_observed_native_packages(*layouts,report);
    assert(installed && installed->at("ok")==true);
    assert(read(prefix/"bin/libfront.so")=="native shared product fixture");
    assert(!fs::exists(prefix/"bin/codegen"));
}
