// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-if-test-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    Options opt;opt.arg="cmake";Context ctx(root,opt);cx::migration::cmake::Project project(ctx,"Debug");
    auto& sc=project.top;Location at{"CMakeLists.txt",3,1};
    auto condition=[&](Scope& scope, Strings args){
        Command command{"if",at,{}};
        for(auto& arg:args)command.args.push_back({arg,Form::raw,at});
        return project.condition(scope,command);
    };
    assert(!condition(sc,{"TEST","alpha"}));
    assert(project.targets(sc,"add_test",{"NAME","alpha","COMMAND","probe"},at));
    assert(condition(sc,{"TEST","alpha"})); // declaration exists even before enable_testing
    assert(condition(sc,{"NOT","TEST","missing"}));
    sc.put("name","alpha");
    assert(condition(sc,{"TEST","${name}"}));
    assert(!condition(sc,{"TEST","name"}));
    Scope child=sc;child.dir=root/"child";
    assert(!condition(child,{"TEST","alpha"}));
    assert(project.targets(child,"add_test",{"NAME","beta","COMMAND","probe"},{"child/CMakeLists.txt",2,1}));
    assert(condition(child,{"TEST","beta"}) && !condition(sc,{"TEST","beta"}));
    Scope function=sc;function.parent=&sc;assert(condition(function,{"TEST","alpha"}));
    try{(void)condition(sc,{"TEST"});assert(false);}
    catch(const internal::Failure& e){assert(e.code=="migration-syntax");}
}
