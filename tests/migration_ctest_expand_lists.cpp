// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-test-argv-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    Options opts;opts.arg="cmake";Context ctx(root,opts);cx::migration::cmake::Project project(ctx,"Debug");
    auto& sc=project.top;Location at{"CMakeLists.txt",4,1};
    assert(project.targets(sc,"add_test",{"NAME","expanded","COMMAND","probe","$<IF:$<CONFIG:Debug>,first;second,other>","space value","a;;b","escaped\\;semicolon","", "COMMAND_EXPAND_LISTS"},at));
    assert(project.tests.at("expanded").test.args==Strings({"first","second","space value","a","","b","escaped;semicolon",""}));
    assert(project.targets(sc,"add_test",{"NAME","ordinary","COMMAND","probe","first;second",""},at));
    assert(project.tests.at("ordinary").test.args==Strings({"first;second",""}));
    assert(project.targets(sc,"add_test",{"legacy","probe","COMMAND_EXPAND_LISTS"},at));
    assert(project.tests.at("legacy").test.args==Strings{"COMMAND_EXPAND_LISTS"});
    for(const Strings invalid : {Strings{"NAME","bad","COMMAND","probe","COMMAND_EXPAND_LISTS","COMMAND_EXPAND_LISTS"},Strings{"NAME","bad","COMMAND","probe","WORKING_DIRECTORY","here","COMMAND_EXPAND_LISTS"},Strings{"NAME","bad","COMMAND","probe","CONFIGURATIONS","Debug"},Strings{"NAME","bad","COMMAND","probe","BUILD_DEPENDS","input"}}){
        try{(void)project.targets(sc,"add_test",invalid,at);assert(false);}
        catch(const internal::Failure& e){assert(e.code=="migration-test");}
    }
    string oversized="x";for(int i=0;i<4096;++i)oversized+=";x";
    try{(void)project.targets(sc,"add_test",{"NAME","bad","COMMAND","probe",oversized,"COMMAND_EXPAND_LISTS"},at);assert(false);}
    catch(const internal::Failure& e){assert(e.code=="migration-limit");}
    assert(!project.tests.contains("bad"));
}
