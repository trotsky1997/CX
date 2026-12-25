// SPDX-License-Identifier: Apache-2.0
#include "native_generator_preview.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-native-generator-preview-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    write(root/"seed.txt","seed");assert(fs::create_directory(root/"ready"));
    auto action=[](string id,Strings inputs,Strings outputs,Strings deps={},Strings order={}){
        return Json{{"id",id},{"program","unexecuted-tool"},{"inputs",inputs},{"outputs",outputs},{"dependsOn",deps},{"orderOnly",order}};
    };
    const Json dev={{"actions",Json::array({action("prepare",{"seed.txt"},{"future/header.hpp"}, {},{"ready"}),
        action("compile-source",{"future/header.hpp"},{"future/source.cpp"},{"prepare"})})}};
    const Json release={{"actions",Json::array({action("release",{"seed.txt"},{"release.cpp"})})}};
    const Json native={{"generatorsDev",dev},{"generatorsRelease",release}};
    auto result=project_native_generator_preview(root,"probe",*native_generators(native,false));
    assert(result.blockers.empty() && result.prerequisites==Strings({"generate/native/probe/prepare","generate/native/probe/compile-source"}));
    assert(result.tasks.at(1).at("needs")==Json::array({"generate/native/probe/prepare"}));
    assert(result.permissions.at(1).at("flag")=="--allow-tools");
    assert(result.tasks.at(1).at("executed")==false);
    assert(result.inputs.at(2).at("present")==false && result.inputs.at(2).at("pendingGeneration")==true);
    assert(result.inputs.at(2).at("generatedBy")=="generate/native/probe/prepare");
    result.observe(root,"probe","future/source.cpp","source");
    assert(result.inputs.back().at("generatedBy")=="generate/native/probe/compile-source");
    assert(!fs::exists(root/"future"));
    result.observe(root,"probe","missing.cpp","source");
    result.observe(root,"probe","release.cpp","source");
    result.observe(root,"probe","future/source.cpp","generator-input","generate/native/probe/compile-source");
    assert(result.blockers==Strings({"probe needs missing.cpp","probe needs release.cpp","probe needs future/source.cpp"}));
    auto other=project_native_generator_preview(root,"probe",*native_generators(native,true));
    other.observe(root,"probe","release.cpp","source");
    assert(other.blockers.empty() && other.inputs.back().at("pendingGeneration")==true);
    other.observe(root,"probe","future/source.cpp","source");
    assert(other.blockers==Strings{"probe needs future/source.cpp"});
    const Json bad={{"actions",Json::array({action("bad",{"absent.in"},{"later.cpp"})})}};
    assert(project_native_generator_preview(root,"probe",bad).blockers==Strings{"probe needs absent.in"});
}
