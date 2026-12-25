// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-directory-cache-names-trace-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    assert(fs::create_directory(root/"child"));
    for(auto file:{"main.cpp","debug.cpp","release.cpp"})write(root/"child"/file,"int f(){return 0;}\n");
    const string child=R"cmake(add_executable(probe main.cpp)
set(ALPHA shadow)
set(NORMAL 1)
get_property(NAMES DIRECTORY PROPERTY CACHE_VARIABLES)
get_property(PRESENT DIRECTORY PROPERTY CACHE_VARIABLES SET)
if(NOT PRESENT)
  message(FATAL_ERROR "cache list absent")
endif()
if(NAMES STREQUAL "ALPHA;CMAKE_BUILD_TYPE;ZETA")
  target_sources(probe PRIVATE release.cpp)
else()
  target_sources(probe PRIVATE debug.cpp)
endif()
)cmake";
    write(root/"child/CMakeLists.txt",child);
    const string cmake=R"cmake(cmake_minimum_required(VERSION 3.20)
project(directory_general VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(ZETA 1 CACHE STRING "value")
set(ALPHA 2 CACHE STRING "value")
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  unset(ZETA CACHE)
endif()
add_subdirectory(child)
)cmake";
    write(root/"CMakeLists.txt",cmake);
    Options opt;opt.arg="cmake";Context ctx(root,opt);
    const auto graphs=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& profile){
        cx::migration::cmake::Project project(ctx,profile);
        project.run(project.top,root/"CMakeLists.txt",{"CMakeLists.txt",1,1});
        return project.lower_graph();
    });
    Json receipt,tests=Json::object();
    for(const auto& graph:graphs){
        const auto wanted=graph.profile=="Debug"?"child/debug.cpp":"child/release.cpp";
        const auto row=graph.data().at("targets").at(0);
        const auto& native=row.at("config").at("native");
        assert(native.at("sources")==Json::array({"child/main.cpp",wanted}));
        const auto& sources=row.at("sources");
        assert(sources.at(1).at("file")==wanted && sources.at(1).at("origin").at("file")=="child/CMakeLists.txt");
        assert(sources.at(1).at("origin").at("line")== (graph.profile=="Debug"?12:10));
        record_candidate_origin(receipt,row,graph.profile);
        assert(receipt.at("profiles").at(graph.profile).at("sources")==sources);
    }
}
