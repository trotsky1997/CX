// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    Options opt;opt.arg="cmake";Context ctx(fs::current_path(),opt);
    cx::migration::cmake::Project p(ctx,"Debug");auto& sc=p.top;
    Location at{"CMakeLists.txt",1,1};
    auto query=[&](Scope& scope,string cmd,Strings args){assert(p.variables(scope,cmd,args,at));return scope.value("out");};
    assert(query(sc,"get_directory_property",{"out","SOURCE_DIR"})==u8(sc.dir));
    assert(query(sc,"get_property",{"out","DIRECTORY","PROPERTY","BINARY_DIR"})==u8(sc.binary));
    assert(query(sc,"get_property",{"out","DIRECTORY","PROPERTY","SOURCE_DIR","SET"})=="1");
    Scope child=sc;child.dir=sc.dir/"source";child.binary=sc.binary/"different";
    child.put("CMAKE_CURRENT_BINARY_DIR","not-an-identity");
    assert(query(child,"get_property",{"out","DIRECTORY","PROPERTY","BINARY_DIR"})==u8(child.binary));
    assert(query(child,"get_directory_property",{"out","SOURCE_DIR"})==u8(child.dir));
    assert(query(sc,"get_directory_property",{"out","SOURCE_DIR"})==u8(sc.dir));
    try{query(sc,"get_property",{"out","DIRECTORY","PROPERTY","SOURCE_DIR","DEFINED"});assert(false);}
    catch(const internal::Failure& e){assert(e.code=="migration-property");}
}
