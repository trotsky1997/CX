// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-general-test-property-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    assert(fs::create_directory(root/"child"));
    Options opt;opt.arg="cmake";Context ctx(root,opt);cx::migration::cmake::Project project(ctx,"Debug");
    auto& top=project.top;Location at{"CMakeLists.txt",3,1};
    auto query=[&](Scope& sc,const string& name,const string& key,bool set=false){
        Strings a={"out","TEST",name,"PROPERTY",key};if(set)a.push_back("SET");
        assert(project.packages(sc,"get_property",a,at));
    };
    assert(project.targets(top,"add_test",{"NAME","alpha","COMMAND","probe"},at));
    top.put("out","stale");query(top,"alpha","LABELS");assert(!top.vars.contains("out"));
    query(top,"alpha","LABELS",true);assert(top.value("out")=="0");
    assert(project.targets(top,"set_tests_properties",{"alpha","PROPERTIES","LABELS","","TIMEOUT","8","DISABLED","OFF"},at));
    query(top,"alpha","LABELS",true);assert(top.value("out")=="1");
    query(top,"alpha","LABELS");assert(top.vars.contains("out") && top.value("out").empty());
    query(top,"alpha","DISABLED",true);assert(top.value("out")=="1");
    query(top,"alpha","DISABLED");assert(top.value("out")=="OFF");
    assert(project.targets(top,"set_property",{"TEST","alpha","APPEND","PROPERTY","LABELS","a;;b"},at));
    query(top,"alpha","LABELS");assert(top.value("out")=="a;;b");
    query(top,"alpha","TIMEOUT");assert(top.value("out")=="8");
    assert(project.targets(top,"set_property",{"TEST","alpha","PROPERTY","TIMEOUT"},at));
    query(top,"alpha","TIMEOUT",true);assert(top.value("out")=="0");
    query(top,"alpha","TIMEOUT");assert(!top.vars.contains("out"));
    assert(project.targets(top,"get_test_property",{"alpha","TIMEOUT","out"},at) && top.value("out")=="NOTFOUND");
    Scope child=top;child.dir=root/"child";child.binary=top.binary/"child";
    for(auto* scope:{&top,&child}){
        try{query(*scope,scope==&top?"missing":"alpha","LABELS",true);assert(false);}
        catch(const internal::Failure& e){assert(e.code=="migration-test");}
    }
    for(const auto& args:std::vector<Strings>{{"out","TEST","alpha","PROPERTY","TIMEOUT","DEFINED"},
          {"out","TEST","alpha","DIRECTORY","child","PROPERTY","TIMEOUT"}}){
        try{(void)project.packages(top,"get_property",args,at);assert(false);}
        catch(const internal::Failure& e){assert(e.code=="migration-property");}
    }
}
