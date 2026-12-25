// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-general-directory-lists-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    assert(fs::create_directory(root/"child"));
    Options opt;opt.arg="cmake";Context ctx(root,opt);cx::migration::cmake::Project project(ctx,"Debug");
    auto& top=project.top;Location at{"CMakeLists.txt",3,1};
    auto query=[&](Scope& sc,const string& key,bool set=false){
        Strings args={"out","DIRECTORY","PROPERTY",key};if(set)args.push_back("SET");
        assert(project.variables(sc,"get_property",args,at));return sc.value("out");};
    for(auto key:{"TESTS","COMPILE_DEFINITIONS","COMPILE_OPTIONS","LINK_OPTIONS"}){
        assert(query(top,key).empty() && top.vars.contains("out"));assert(query(top,key,true)=="1");
    }
    assert(project.targets(top,"add_compile_definitions",{"-DROOT=1"},at));
    assert(project.targets(top,"add_compile_options",{"-Wall","-Wextra"},at));
    assert(project.targets(top,"add_link_options",{"-Wl,--as-needed"},at));
    assert(project.targets(top,"add_test",{"NAME","zeta","COMMAND","probe"},at));
    assert(project.targets(top,"add_test",{"NAME","alpha","COMMAND","probe"},at));
    assert(query(top,"TESTS")=="alpha;zeta");
    assert(query(top,"COMPILE_DEFINITIONS")=="ROOT=1");
    assert(query(top,"COMPILE_OPTIONS")=="-Wall;-Wextra");
    assert(query(top,"LINK_OPTIONS")=="-Wl,--as-needed");
    Scope child=top;child.dir=root/"child";child.binary=top.binary/"child";
    assert(query(child,"TESTS").empty());
    assert(project.targets(child,"add_compile_definitions",{"CHILD=1"},at));
    assert(project.targets(child,"add_executable",{"probe","main.cpp"},at));
    assert(project.targets(child,"target_compile_definitions",{"probe","PRIVATE","LOCAL=1"},at));
    assert(query(child,"COMPILE_DEFINITIONS")=="ROOT=1;CHILD=1");
    assert(query(top,"COMPILE_DEFINITIONS")=="ROOT=1");
    assert(project.targets(child,"add_test",{"NAME","child","COMMAND","probe"},at));
    assert(query(child,"TESTS")=="child" && query(top,"TESTS")=="alpha;zeta");
    try{(void)project.variables(top,"get_property",{"out","DIRECTORY","PROPERTY","TESTS","DEFINED"},at);assert(false);}
    catch(const internal::Failure& e){assert(e.code=="migration-property");}
}
