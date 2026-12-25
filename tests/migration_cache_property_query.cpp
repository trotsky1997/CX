// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-cache-property-query-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    Options opt;opt.arg="cmake";Context ctx(root,opt);cx::migration::cmake::Project project(ctx,"Debug");
    auto& sc=project.top;Location at{"CMakeLists.txt",4,1};
    auto call=[&](const string& cmd, Strings args){assert(project.variables(sc,cmd,args,at));};
    auto query=[&](Strings args){call("get_property",args);};
    call("set",{"MODE","cached;value","CACHE","STRING","document"});
    call("set",{"MODE","shadow"});
    assert(sc.value("MODE")=="shadow");
    query({"out","CACHE","MODE","PROPERTY","VALUE"});
    assert(sc.value("out")=="cached;value");
    query({"out","CACHE","MODE","PROPERTY","VALUE","SET"});assert(sc.value("out")=="1");
    call("set",{"MODE","ignored","CACHE","STRING","document"});
    query({"out","CACHE","MODE","PROPERTY","VALUE"});assert(sc.value("out")=="cached;value");
    call("set",{"MODE","updated","CACHE","STRING","document","FORCE"});
    query({"out","CACHE","MODE","PROPERTY","VALUE"});assert(sc.value("out")=="updated");
    call("set",{"EMPTY","","CACHE","STRING","document"});
    query({"out","CACHE","EMPTY","PROPERTY","VALUE","SET"});assert(sc.value("out")=="1");
    query({"out","CACHE","EMPTY","PROPERTY","VALUE"});assert(sc.vars.contains("out") && sc.value("out").empty());
    call("set",{"ONLY_NORMAL","normal"});
    query({"out","CACHE","ONLY_NORMAL","PROPERTY","VALUE","SET"});assert(sc.value("out")=="0");
    query({"out","CACHE","ONLY_NORMAL","PROPERTY","VALUE"});assert(!sc.vars.contains("out"));
    call("unset",{"MODE","CACHE"});
    query({"out","CACHE","MODE","PROPERTY","VALUE","SET"});assert(sc.value("out")=="0");
    for(const Strings invalid : {Strings{"out","CACHE","MODE","PROPERTY","TYPE"},Strings{"out","CACHE","MODE","PROPERTY","VALUE","DEFINED"},Strings{"out","CACHE","MODE","VALUE"},Strings{"out","CACHE","","PROPERTY","VALUE"}}){
        try{query(invalid);assert(false);}catch(const internal::Failure& e){assert(e.code=="migration-property");}
    }
}
