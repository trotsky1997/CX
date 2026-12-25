// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-directory-property-query-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    Options opt;opt.arg="cmake";Context ctx(root,opt);cx::migration::cmake::Project project(ctx,"Debug");
    auto& sc=project.top;Location at{"CMakeLists.txt",4,1};auto get=[&](Scope& scope,Strings args){assert(project.variables(scope,"get_directory_property",args,at));};
    get(sc,{"out","COMPILE_DEFINITIONS"});assert(sc.vars.contains("out") && sc.value("out").empty());
    assert(project.targets(sc,"add_compile_definitions",{"FIRST=1","-DSECOND=2"},at));
    assert(project.targets(sc,"add_compile_options",{"-Wall","-Wextra"},at));
    assert(project.targets(sc,"add_link_options",{"-Wl,--gc-sections"},at));
    assert(project.targets(sc,"add_executable",{"probe","main.cpp"},at));
    assert(project.targets(sc,"target_compile_definitions",{"probe","PRIVATE","LOCAL=3"},at));
    get(sc,{"out","COMPILE_DEFINITIONS"});assert(sc.value("out")=="FIRST=1;SECOND=2");
    get(sc,{"out","COMPILE_OPTIONS"});assert(sc.value("out")=="-Wall;-Wextra");
    get(sc,{"out","LINK_OPTIONS"});assert(sc.value("out")=="-Wl,--gc-sections");
    Scope child=sc;child.dir=root/"child";
    assert(project.targets(child,"add_compile_definitions",{"CHILD=4"},at));
    get(child,{"out","COMPILE_DEFINITIONS"});assert(child.value("out")=="FIRST=1;SECOND=2;CHILD=4");
    get(sc,{"out","COMPILE_DEFINITIONS"});assert(sc.value("out")=="FIRST=1;SECOND=2");
    sc.put("VALUE","a;b");get(sc,{"out","DEFINITION","VALUE"});assert(sc.value("out")=="a;b");
    get(sc,{"out","DEFINITION","MISSING"});assert(sc.vars.contains("out")&&sc.value("out").empty());
    for(const Strings invalid : {Strings{"out","DEFINITION"},Strings{"out","DEFINITION","VALUE","EXTRA"},Strings{"out","COMPILE_OPTIONS","EXTRA"}}){
        try{get(sc,invalid);assert(false);}catch(const internal::Failure& e){assert(e.code=="migration-property");}
    }
}
