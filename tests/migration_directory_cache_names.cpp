// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    Options opt;opt.arg="cmake";Context ctx(fs::current_path(),opt);
    cx::migration::cmake::Project p(ctx,"Debug"); auto& sc=p.top;
    Location at{"CMakeLists.txt",1,1};
    auto query=[&](Scope& scope,const Strings& args){assert(p.variables(scope,"get_property",args,at));return scope.value("out");};
    const Strings keys={"out","DIRECTORY","PROPERTY","CACHE_VARIABLES"};
    assert(query(sc,keys)=="CMAKE_BUILD_TYPE");
    assert(p.variables(sc,"unset",{"CMAKE_BUILD_TYPE","CACHE"},at));
    assert(query(sc,keys).empty());
    assert(query(sc,{"out","DIRECTORY","PROPERTY","CACHE_VARIABLES","SET"})=="1");
    assert(p.variables(sc,"set",{"ZETA","1","CACHE","STRING","value"},at));
    assert(p.variables(sc,"set",{"ALPHA","2","CACHE","STRING","value"},at));
    assert(p.variables(sc,"set",{"NORMAL","3"},at));
    assert(p.variables(sc,"set",{"ALPHA","shadow"},at));
    assert(query(sc,keys)=="ALPHA;ZETA");
    Scope child=sc;
    assert(p.variables(child,"unset",{"ZETA","CACHE"},at));
    assert(query(sc,keys)=="ALPHA");
    assert(p.variables(child,"get_directory_property",{"out","CACHE_VARIABLES"},at));
    assert(child.value("out")=="ALPHA");
    try{query(sc,{"out","DIRECTORY","PROPERTY","CACHE_VARIABLES","DEFINED"});assert(false);}
    catch(const internal::Failure& e){assert(e.code=="migration-property");}
}
