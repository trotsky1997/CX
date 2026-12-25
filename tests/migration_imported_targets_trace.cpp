// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-imported-targets-trace-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    assert(fs::create_directory(root/"child"));
    write(root/"child/CMakeLists.txt",R"cmake(if(CMAKE_BUILD_TYPE STREQUAL "Release")
  find_package(Threads REQUIRED)
  get_directory_property(NAMES IMPORTED_TARGETS)
  if(NOT NAMES STREQUAL "Threads::Threads")
    message(FATAL_ERROR "local imported target missing")
  endif()
endif()
)cmake");
    for(auto file:{"main.cpp","debug.cpp","release.cpp"})write(root/file,"int f(){return 0;}\n");
    const string cmake=R"cmake(cmake_minimum_required(VERSION 3.20)
project(imported_targets VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  find_package(Threads REQUIRED)
endif()
add_subdirectory(child)
get_property(NAMES DIRECTORY PROPERTY IMPORTED_TARGETS)
if(NAMES STREQUAL "Threads::Threads")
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
        assert(project.top.value("NAMES")== (profile=="Debug"?"Threads::Threads":""));
        return project.lower_graph();
    });
    Json receipt;
    for(const auto& graph:graphs){
        const auto wanted=graph.profile=="Debug"?"debug.cpp":"release.cpp";
        const auto row=graph.data().at("targets").at(0);
        assert(row.at("config").at("native").at("sources")==Json::array({"main.cpp",wanted}));
        const auto& sources=row.at("sources");
        assert(sources.at(1).at("file")==wanted && sources.at(1).at("origin").at("file")=="CMakeLists.txt" && sources.at(1).at("origin").at("line")==15);
        record_candidate_origin(receipt,row,graph.profile);
        assert(receipt.at("profiles").at(graph.profile).at("sources")==sources);
    }
}
