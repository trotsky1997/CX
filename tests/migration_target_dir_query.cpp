// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-target-dir-query-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    Options opt;opt.arg="cmake";Context ctx(root,opt);cx::migration::cmake::Project project(ctx,"Debug");
    auto& top=project.top;Scope child=top;
    child.dir=root/"child";child.binary=top.binary/"custom-output";
    Location at{"child/CMakeLists.txt",3,1},query{"CMakeLists.txt",7,1};
    assert(project.targets(child,"add_library",{"core","STATIC","base.cpp"},at));
    assert(project.targets(top,"add_library",{"core_alias","ALIAS","core"},query));
    for(const string& name:Strings{"core","core_alias"}){
        assert(project.targets(top,"get_target_property",{"found_source",name,"SOURCE_DIR"},query));
        assert(project.targets(top,"get_target_property",{"found_binary",name,"BINARY_DIR"},query));
        assert(top.value("found_source")==u8(child.dir));
        assert(top.value("found_binary")==u8(child.binary));
    }
    assert(project.targets(top,"get_target_property",{"unknown","core","UNDECLARED"},query));
    assert(top.value("unknown")=="unknown-NOTFOUND");
    for(const string& prop:Strings{"SOURCE_DIR","BINARY_DIR"}){
        try{(void)project.targets(top,"set_target_properties",{"core","PROPERTIES",prop,"elsewhere"},query);assert(false);}
        catch(const internal::Failure& e){assert(e.code=="migration-property");}
    }
    try{(void)project.targets(top,"get_target_property",{"missing","absent","SOURCE_DIR"},query);assert(false);}
    catch(const internal::Failure& e){assert(e.code=="migration-target");}
    assert(!fs::exists(top.binary));
}
