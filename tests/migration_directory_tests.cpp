// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-directory-tests-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    assert(fs::create_directory(root/"child"));
    Options opt;opt.arg="cmake";Context ctx(root,opt);cx::migration::cmake::Project project(ctx,"Debug");
    auto& top=project.top;Location at{"CMakeLists.txt",3,1};
    auto query=[&](Scope& scope){assert(project.variables(scope,"get_directory_property",{"names","TESTS"},at));return scope.value("names");};
    assert(query(top).empty() && top.vars.contains("names"));
    assert(project.targets(top,"add_test",{"NAME","zeta","COMMAND","probe"},at));
    assert(query(top)=="zeta");
    assert(project.targets(top,"add_test",{"NAME","alpha","COMMAND","probe"},at));
    assert(query(top)=="alpha;zeta");
    Scope child=top;child.dir=root/"child";child.binary=top.binary/"child";
    assert(query(child).empty());
    assert(project.targets(child,"add_test",{"NAME","child_case","COMMAND","probe"},at));
    assert(query(child)=="child_case" && query(top)=="alpha;zeta");
    Scope function=top;function.parent=&top;assert(query(function)=="alpha;zeta");
    for(const auto& args:std::vector<Strings>{{"names","TESTS","extra"},{"","TESTS"}}){
        try{(void)project.variables(top,"get_directory_property",args,at);assert(false);}
        catch(const internal::Failure& e){assert(e.code=="migration-property");}
    }
}
