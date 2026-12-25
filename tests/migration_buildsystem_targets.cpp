// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-buildsystem-targets-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    assert(fs::create_directory(root/"child"));
    Options opt;opt.arg="cmake";Context ctx(root,opt);cx::migration::cmake::Project project(ctx,"Debug");
    auto& top=project.top;Location at{"CMakeLists.txt",3,1};
    auto query=[&](Scope& sc){assert(project.variables(sc,"get_directory_property",{"names","BUILDSYSTEM_TARGETS"},at));return sc.value("names");};
    assert(query(top).empty() && top.vars.contains("names"));
    assert(project.variables(top,"get_property",{"present","DIRECTORY","PROPERTY","BUILDSYSTEM_TARGETS","SET"},at));
    assert(top.value("present")=="1");
    assert(project.targets(top,"add_library",{"zeta","INTERFACE"},at));
    assert(project.custom_command(top,"add_custom_target",{"ready"},at));
    assert(project.targets(top,"add_executable",{"alpha","main.cpp"},at));
    assert(project.targets(top,"add_library",{"alias","ALIAS","zeta"},at));
    assert(project.packages(top,"find_package",{"Threads","REQUIRED"},at));
    assert(project.models.at("Threads::Threads").kind=="interface" && project.knownPackages.contains("Threads::Threads"));
    // Declared output commands, unlike add_custom_target, are not targets; never execute.
    assert(project.custom_command(top,"add_custom_command",{"OUTPUT","file.hpp","COMMAND","cmake","-E","touch","file.hpp","VERBATIM"},at));
    assert(query(top)=="zeta;ready;alpha");
    assert(project.variables(top,"get_property",{"general","DIRECTORY","PROPERTY","BUILDSYSTEM_TARGETS"},at));
    assert(top.value("general")=="zeta;ready;alpha");
    Scope child=top;child.dir=root/"child";child.binary=top.binary/"child";
    assert(query(child).empty());
    assert(project.targets(child,"add_library",{"child_interface","INTERFACE"},at));
    assert(query(child)=="child_interface" && query(top)=="zeta;ready;alpha");
    Scope function=top;function.parent=&top;assert(query(function)=="zeta;ready;alpha");
    for(const auto& args:std::vector<Strings>{{"out","DIRECTORY","PROPERTY","BUILDSYSTEM_TARGETS","DEFINED"},
        {"out","DIRECTORY","child","PROPERTY","BUILDSYSTEM_TARGETS"}}){
        try{(void)(project.variables(top,"get_property",args,at) || project.packages(top,"get_property",args,at));assert(false);}
        catch(const internal::Failure& e){assert(e.code=="migration-property");}
    }
}
