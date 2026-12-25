// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
#include <iostream>
using namespace cx;
using namespace cx::migration;
int main(){
    const auto root=fs::temp_directory_path()/path("cx-migration-natural-graph-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));
    struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    for(const auto& name:{"part10.cpp","part2.cpp","part0.cpp"})write(root/path(name),"// owned static source\n");
    const auto source=R"cmake(cmake_minimum_required(VERSION 3.23)
project(natural_order VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(FILES part10.cpp part2.cpp part0.cpp)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  list(SORT FILES COMPARE NATURAL)
else()
  list(SORT FILES COMPARE NATURAL ORDER DESCENDING)
endif()
add_executable(probe ${FILES})
)cmake";
    write(root/path("CMakeLists.txt"),source);
    Options opt;opt.arg="cmake";
    Context ctx(root,opt);const auto graphs=parse_cmake(ctx);assert(graphs.size()==2);
    Json receipt;
    for(const auto& graph:graphs){
        const auto data=graph.data(),row=data.at("targets").at(0);
        const Json expected=graph.profile=="Debug"?Json::array({"part0.cpp","part2.cpp","part10.cpp"}):Json::array({"part10.cpp","part2.cpp","part0.cpp"});
        assert(row.at("config").at("native").at("sources")==expected);
        record_candidate_origin(receipt,row,graph.profile);
        const auto records=receipt.at("profiles").at(graph.profile).at("sources");
        assert(records.size()==3);
        for(size_t i=0;i<records.size();++i){
            assert(records.at(i).at("file")==expected.at(i));
        }
        std::cout<<Json{{"profile",graph.profile},{"sources",expected},{"sourceRecords",records}}.dump()<<'\n';
    }
    assert(!fs::exists(root/path("cx-generated")));
    // An actually parsed command must reject leading-zero segments at its
    // authored line, before any candidate graph is returned.
    string unsupported(source);
    auto pos=unsupported.find("part10.cpp part2.cpp part0.cpp");
    assert(pos!=string::npos);unsupported.replace(pos,string("part10.cpp part2.cpp part0.cpp").size(),"part01.cpp part2.cpp");
    write(root/path("CMakeLists.txt"),unsupported);
    bool rejected=false;
    try{Context bad(root,opt);(void)parse_cmake(bad);}
    catch(const internal::Failure& e){
        assert(e.code=="migration-unsupported");
        const auto d=e.evidence.at("diagnostics").at(0);assert(d.at("file")=="CMakeLists.txt"&&d.at("line")==6);
        std::cout<<d.dump()<<'\n';rejected=true;
    }
    assert(rejected);
}
