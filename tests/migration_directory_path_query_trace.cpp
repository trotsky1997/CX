// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-directory-path-query-trace-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    assert(fs::create_directory(root/"child"));
    for(auto file:{"main.cpp","debug.cpp","release.cpp"})write(root/"child"/file,"int f(){return 0;}\n");
    const string child=R"cmake(get_directory_property(SOURCE SOURCE_DIR)
get_property(BINARY DIRECTORY PROPERTY BINARY_DIR)
get_property(PRESENT DIRECTORY PROPERTY BINARY_DIR SET)
if(NOT PRESENT OR NOT SOURCE STREQUAL "${CMAKE_CURRENT_SOURCE_DIR}")
  message(FATAL_ERROR "wrong directory identity")
endif()
if(BINARY STREQUAL "${CMAKE_BINARY_DIR}/debug-bin")
  add_executable(probe main.cpp debug.cpp)
elseif(BINARY STREQUAL "${CMAKE_BINARY_DIR}/release-bin")
  add_executable(probe main.cpp release.cpp)
else()
  message(FATAL_ERROR "wrong virtual binary identity")
endif()
)cmake";
    write(root/"child/CMakeLists.txt",child);
    const string cmake=R"cmake(cmake_minimum_required(VERSION 3.20)
project(directory_path_query VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  add_subdirectory(child debug-bin)
else()
  add_subdirectory(child release-bin)
endif()
)cmake";
    write(root/"CMakeLists.txt",cmake);
    Options opt;opt.arg="cmake";Context ctx(root,opt);
    const auto graphs=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& profile){
        cx::migration::cmake::Project project(ctx,profile);
        project.run(project.top,root/"CMakeLists.txt",{"CMakeLists.txt",1,1});
        return project.lower_graph();
    });
    assert(!fs::exists(root/"cx-generated"));
    Json receipt;
    for(const auto& graph:graphs){
        const auto wanted=graph.profile=="Debug"?"child/debug.cpp":"child/release.cpp";
        const auto row=graph.data().at("targets").at(0);
        assert(row.at("config").at("native").at("sources")==Json::array({"child/main.cpp",wanted}));
        const auto& sources=row.at("sources");
        assert(sources.at(1).at("file")==wanted && sources.at(1).at("origin").at("file")=="child/CMakeLists.txt" && sources.at(1).at("origin").at("line")==(graph.profile=="Debug"?8:10));
        record_candidate_origin(receipt,row,graph.profile);
        assert(receipt.at("profiles").at(graph.profile).at("sources")==sources);
    }
}
