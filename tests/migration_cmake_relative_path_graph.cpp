// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
#include <iostream>
using namespace cx;
using namespace cx::migration;
int main(){
    const auto root=fs::temp_directory_path()/path("cx-migration-relative-graph-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));
    struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    assert(fs::create_directory(root/path("src")));
    for(const auto& name:{"main.cpp","src/debug.cpp","src/release.cpp"})write(root/path(name),"// owned static source\n");
    const string source=R"cmake(cmake_minimum_required(VERSION 3.23)
project(relpath VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  set(INPUT "${CMAKE_CURRENT_SOURCE_DIR}/src/debug.cpp")
  cmake_path(RELATIVE_PATH INPUT BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" OUTPUT_VARIABLE SELECTED)
else()
  set(SELECTED "${CMAKE_CURRENT_SOURCE_DIR}/src/release.cpp")
  cmake_path(RELATIVE_PATH SELECTED)
endif()
add_executable(probe main.cpp ${SELECTED})
)cmake";
    write(root/path("CMakeLists.txt"),source);
    Options opt;opt.arg="cmake";Context ctx(root,opt);const auto graphs=parse_cmake(ctx);assert(graphs.size()==2);
    Json receipt;
    for(const auto& graph:graphs){
        const auto row=graph.data().at("targets").at(0);
        const Json expected=Json::array({"main.cpp",graph.profile=="Debug"?"src/debug.cpp":"src/release.cpp"});
        assert(row.at("config").at("native").at("sources")==expected);
        record_candidate_origin(receipt,row,graph.profile);const auto records=receipt.at("profiles").at(graph.profile).at("sources");
        assert(records.size()==2);
        for(size_t i=0;i<records.size();++i){
            assert(records.at(i).at("file")==expected.at(i));assert(records.at(i).at("origin").at("line")==11);
        }
        std::cout<<Json{{"profile",graph.profile},{"sources",expected},{"sourceRecords",records}}.dump()<<'\n';
    }
    assert(!fs::exists(root/path("cx-generated")));
    string bad=source;const auto pos=bad.find("BASE_DIRECTORY \"${CMAKE_CURRENT_SOURCE_DIR}\" OUTPUT_VARIABLE SELECTED");assert(pos!=string::npos);
    bad.replace(pos,string("BASE_DIRECTORY \"${CMAKE_CURRENT_SOURCE_DIR}\" OUTPUT_VARIABLE SELECTED").size(),"BASE_DIRECTORY");
    write(root/path("CMakeLists.txt"),bad);bool rejected=false;
    try{Context invalid(root,opt);(void)parse_cmake(invalid);}
    catch(const internal::Failure& e){
        assert(e.code=="migration-path");const auto d=e.evidence.at("diagnostics").at(0);
        assert(d.at("file")=="CMakeLists.txt"&&d.at("line")==6);
        std::cout<<d.dump()<<'\n';rejected=true;
    }
    assert(rejected);
}
