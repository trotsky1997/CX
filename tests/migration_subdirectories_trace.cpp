// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-subdirectories-trace-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    assert(fs::create_directories(root/"zeta/grand"));assert(fs::create_directory(root/"alpha"));
    write(root/"zeta/CMakeLists.txt","add_subdirectory(grand)\n");
    write(root/"zeta/grand/CMakeLists.txt","");write(root/"alpha/CMakeLists.txt","");
    for(auto file:{"main.cpp","debug.cpp","release.cpp"})write(root/file,"int f(){return 0;}\n");
    const string cmake=R"cmake(cmake_minimum_required(VERSION 3.20)
project(subdirectories VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_subdirectory(zeta other-bin)
if(CMAKE_BUILD_TYPE STREQUAL "Release")
  add_subdirectory(alpha)
endif()
get_property(CHILDREN DIRECTORY PROPERTY SUBDIRECTORIES)
list(LENGTH CHILDREN COUNT)
if(COUNT EQUAL 1)
  set(CHOSEN debug.cpp)
else()
  set(CHOSEN release.cpp)
endif()
add_executable(probe main.cpp "${CHOSEN}")
)cmake";
    write(root/"CMakeLists.txt",cmake);
    Options opt;opt.arg="cmake";Context ctx(root,opt);
    const auto graphs=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& profile){
        cx::migration::cmake::Project project(ctx,profile);
        project.run(project.top,root/"CMakeLists.txt",{"CMakeLists.txt",1,1});
        assert(project.top.value("COUNT")==(profile=="Debug"?"1":"2"));
        assert(project.top.value("CHILDREN")== (profile=="Debug"?u8(root/"zeta"):u8(root/"zeta")+";"+u8(root/"alpha")));
        return project.lower_graph();
    });
    Json receipt;
    for(const auto& graph:graphs){
        const auto wanted=graph.profile=="Debug"?"debug.cpp":"release.cpp";
        const auto row=graph.data().at("targets").at(0);
        assert(row.at("config").at("native").at("sources")==Json::array({"main.cpp",wanted}));
        const auto& sources=row.at("sources");
        assert(sources.at(1).at("file")==wanted && sources.at(1).at("origin").at("file")=="CMakeLists.txt" && sources.at(1).at("origin").at("line")==16);
        record_candidate_origin(receipt,row,graph.profile);
        assert(receipt.at("profiles").at(graph.profile).at("sources")==sources);
    }
}
