// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-subdirectories-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    assert(fs::create_directories(root/"zeta/grand"));assert(fs::create_directory(root/"alpha"));
    write(root/"zeta/grand/CMakeLists.txt","");
    write(root/"zeta/CMakeLists.txt",R"cmake(get_directory_property(initial SUBDIRECTORIES)
if(NOT DEFINED initial OR NOT initial STREQUAL "")
  message(FATAL_ERROR "inherited child list")
endif()
add_subdirectory(grand)
get_directory_property(children SUBDIRECTORIES)
if(NOT children STREQUAL "${CMAKE_CURRENT_SOURCE_DIR}/grand")
  message(FATAL_ERROR "nested child missing or wrong source path")
endif()
)cmake");
    write(root/"alpha/CMakeLists.txt","");
    Options opt;opt.arg="cmake";Context ctx(root,opt);cx::migration::cmake::Project project(ctx,"Debug");
    auto& top=project.top;Location at{"CMakeLists.txt",3,1};
    auto query=[&](Scope& sc){assert(project.variables(sc,"get_directory_property",{"names","SUBDIRECTORIES"},at));return sc.value("names");};
    assert(query(top).empty() && top.vars.contains("names"));
    assert(project.variables(top,"get_property",{"present","DIRECTORY","PROPERTY","SUBDIRECTORIES","SET"},at));
    assert(top.value("present")=="1");
    assert(project.packages(top,"add_subdirectory",{"zeta","other-bin"},at));
    assert(query(top)==u8(root/"zeta"));
    assert(project.packages(top,"add_subdirectory",{"alpha"},at));
    assert(query(top)==u8(root/"zeta")+";"+u8(root/"alpha"));
    Scope function=top;function.parent=&top;assert(query(function)==query(top));
    assert(project.variables(top,"get_property",{"general","DIRECTORY","PROPERTY","SUBDIRECTORIES"},at));
    assert(top.value("general")==query(top));
    for(const auto& args:std::vector<Strings>{{"out","DIRECTORY","PROPERTY","SUBDIRECTORIES","DEFINED"},
          {"out","DIRECTORY","zeta","PROPERTY","SUBDIRECTORIES"}}){
        try{(void)(project.variables(top,"get_property",args,at) || project.packages(top,"get_property",args,at));assert(false);}
        catch(const internal::Failure& e){assert(e.code=="migration-property");}
    }
}
