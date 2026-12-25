// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-variable-property-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    assert(fs::create_directory(root/"child"));
    Options opt;opt.arg="cmake";Context ctx(root,opt);cx::migration::cmake::Project project(ctx,"Debug");
    auto& top=project.top;Location at{"CMakeLists.txt",3,1};
    auto query=[&](Scope& sc,const string& key,bool set=false){
        Strings a={"out","VARIABLE","PROPERTY",key};if(set)a.push_back("SET");
        assert(project.variables(sc,"get_property",a,at));
    };
    top.put("out","stale");query(top,"absent");assert(!top.vars.contains("out"));
    query(top,"absent",true);assert(top.value("out")=="0");
    assert(project.variables(top,"set",{"empty",""},at));
    query(top,"empty",true);assert(top.value("out")=="1");
    query(top,"empty");assert(top.vars.contains("out") && top.value("out").empty());
    Scope child=top;child.dir=root/"child";child.binary=top.binary/"child";
    assert(project.variables(child,"set",{"mode","cached;value","CACHE","STRING","mode"},at));
    assert(!top.vars.contains("mode"));query(top,"mode");assert(top.value("out")=="cached;value");
    assert(project.variables(top,"set",{"mode","shadow;value"},at));
    query(top,"mode");assert(top.value("out")=="shadow;value");
    assert(project.variables(top,"get_property",{"cache_value","CACHE","mode","PROPERTY","VALUE"},at));
    assert(top.value("cache_value")=="cached;value");
    assert(project.variables(top,"set",{"mode",""},at));
    query(top,"mode",true);assert(top.value("out")=="1");
    query(top,"mode");assert(top.value("out").empty());
    assert(project.variables(top,"unset",{"mode"},at));
    query(top,"mode");assert(top.value("out")=="cached;value");
    assert(project.variables(top,"unset",{"mode","CACHE"},at));
    query(top,"mode");assert(!top.vars.contains("out"));
    top.put("same","literal");assert(project.variables(top,"get_property",{"same","VARIABLE","PROPERTY","same"},at));
    assert(top.value("same")=="literal");
    for(const auto& args:std::vector<Strings>{{"out","VARIABLE","PROPERTY","empty","DEFINED"},{"out","VARIABLE","x","PROPERTY","empty"},{"out","VARIABLE","PROPERTY",""}}){
        try{(void)project.variables(top,"get_property",args,at);assert(false);}
        catch(const internal::Failure& e){assert(e.code=="migration-property");}
    }
}
