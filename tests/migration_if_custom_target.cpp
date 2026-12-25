// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-if-custom-target-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    assert(fs::create_directory(root/"child"));
    Options opt;opt.arg="cmake";Context ctx(root,opt);cx::migration::cmake::Project project(ctx,"Debug");
    auto& top=project.top;Location at{"CMakeLists.txt",3,1};
    Scope child=top;child.dir=root/"child";child.binary=top.binary/"child";
    auto cond=[&](Scope& scope,const string& name){
        return project.condition(scope,Command{"if",at,{{"TARGET",Form::raw,at},{name,Form::raw,at}}});
    };
    assert(!cond(top,"ready"));
    assert(project.custom_command(child,"add_custom_target",{"ready"},at));
    assert(cond(top,"ready") && cond(child,"ready"));
    top.put("name","ready");assert(cond(top,"${name}") && !cond(top,"name"));
    assert(project.targets(top,"add_executable",{"probe","main.cpp"},at));
    assert(cond(top,"probe"));
    // A declared output is not itself a logical target. The command is never executed.
    assert(project.custom_command(top,"add_custom_command",{"OUTPUT","output.hpp","COMMAND","cmake","-E","touch","output.hpp","VERBATIM"},at));
    assert(project.custom_outputs.size()==1);const auto owner=project.custom_outputs.begin()->second;
    assert(!cond(top,"output.hpp") && !cond(top,owner));
    assert(!cond(top,"unknown"));
}
