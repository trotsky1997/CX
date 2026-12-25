// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-target-property-query-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    Options opt;opt.arg="cmake";Context ctx(root,opt);cx::migration::cmake::Project project(ctx,"Debug");
    auto& scope=project.top;Location at{"CMakeLists.txt",3,1};
    assert(project.targets(scope,"add_library",{"core","STATIC","base.cpp"},at));
    assert(project.targets(scope,"add_library",{"alias","ALIAS","core"},at));
    assert(project.targets(scope,"set_target_properties",{"core","PROPERTIES","COMPILE_DEFINITIONS","","OUTPUT_NAME","renamed"},at));
    assert(project.targets(scope,"target_compile_definitions",{"core","PUBLIC","FIRST","SECOND"},at));
    assert(project.targets(scope,"set_target_properties",{"core","PROPERTIES","COMPILE_OPTIONS",""},at));
    auto query=[&](Strings args){assert(project.targets(scope,"get_property",args,at));};
    query({"result","TARGET","alias","PROPERTY","COMPILE_DEFINITIONS"});
    assert(scope.value("result")=="FIRST;SECOND");
    query({"result","TARGET","core","PROPERTY","INTERFACE_COMPILE_DEFINITIONS"});
    assert(scope.value("result")=="FIRST;SECOND");
    query({"result","TARGET","alias","PROPERTY","OUTPUT_NAME"});assert(scope.value("result")=="renamed");
    query({"result","TARGET","alias","PROPERTY","TYPE"});assert(scope.value("result")=="STATIC_LIBRARY");
    query({"result","TARGET","core","PROPERTY","COMPILE_OPTIONS","SET"});assert(scope.value("result")=="1");
    query({"result","TARGET","core","PROPERTY","COMPILE_OPTIONS"});assert(scope.vars.contains("result")&&scope.value("result").empty());
    query({"result","TARGET","core","PROPERTY","UNDECLARED","SET"});assert(scope.value("result")=="0");
    query({"result","TARGET","core","PROPERTY","UNDECLARED"});assert(!scope.vars.contains("result"));
    assert(project.targets(scope,"get_target_property",{"result","core","UNDECLARED"},at));assert(scope.value("result")=="result-NOTFOUND");
    for(const Strings args : {Strings{"out","TARGET","core","PROPERTY","TYPE","DEFINED"},Strings{"out","TARGET","core","TYPE"},Strings{"out","TARGET","core","PROPERTY","TYPE","SET","EXTRA"}}){
        try{query(args);assert(false);}catch(const internal::Failure& e){assert(e.code=="migration-property");}
    }
    try{query({"out","TARGET","absent","PROPERTY","TYPE","SET"});assert(false);}
    catch(const internal::Failure& e){assert(e.code=="migration-target");}
}
