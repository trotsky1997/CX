// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-imported-targets-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    assert(fs::create_directory(root/"child"));
    Options opt;opt.arg="cmake";Context ctx(root,opt);
    ctx.imports["zed"]={{"package","Zed"},{"target","Zed::Zed"},{"dependency","fixture:zed@1.0.0"}};
    ctx.imports["alpha"]={{"package","Alpha"},{"target","Alpha::Alpha"},{"dependency","fixture:alpha@1.0.0"}};
    cx::migration::cmake::Project project(ctx,"Debug");
    auto& top=project.top;Location at{"CMakeLists.txt",3,1};
    auto query=[&](Scope& sc){assert(project.variables(sc,"get_directory_property",{"names","IMPORTED_TARGETS"},at));return sc.value("names");};
    assert(query(top).empty() && top.vars.contains("names"));
    assert(project.variables(top,"get_property",{"present","DIRECTORY","PROPERTY","IMPORTED_TARGETS","SET"},at));
    assert(top.value("present")=="1");
    assert(project.packages(top,"find_package",{"Zed","REQUIRED"},at));
    assert(project.packages(top,"find_package",{"Threads","REQUIRED"},at));
    assert(project.packages(top,"find_package",{"Zed","REQUIRED"},at));
    assert(query(top)=="Zed::Zed;Threads::Threads");
    assert(project.targets(top,"add_library",{"normal","INTERFACE"},at));
    assert(project.targets(top,"add_library",{"alias","ALIAS","normal"},at));
    assert(query(top)=="Zed::Zed;Threads::Threads");
    assert(project.variables(top,"get_directory_property",{"normal_names","BUILDSYSTEM_TARGETS"},at));
    assert(top.value("normal_names")=="normal");
    Scope child=top;child.dir=root/"child";child.binary=top.binary/"child";
    assert(query(child).empty());
    assert(project.packages(child,"find_package",{"Alpha","REQUIRED"},at));
    assert(query(child)=="Alpha::Alpha" && query(top)=="Zed::Zed;Threads::Threads");
    Scope function=top;function.parent=&top;assert(query(function)==query(top));
    assert(project.variables(top,"get_property",{"general","DIRECTORY","PROPERTY","IMPORTED_TARGETS"},at));
    assert(top.value("general")==query(top));
    for(const auto& args:std::vector<Strings>{{"out","DIRECTORY","PROPERTY","IMPORTED_TARGETS","DEFINED"},
          {"out","DIRECTORY","child","PROPERTY","IMPORTED_TARGETS"}}){
        try{(void)(project.variables(top,"get_property",args,at) || project.packages(top,"get_property",args,at));assert(false);}
        catch(const internal::Failure& e){assert(e.code=="migration-property");}
    }
}
