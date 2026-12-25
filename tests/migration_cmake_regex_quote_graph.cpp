// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
#include <iostream>
using namespace cx;
using namespace cx::migration;
int main(){
    const auto root=fs::temp_directory_path()/path("cx-migration-regex-quote-graph-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));
    struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    for(const auto& name:{"main.cpp","part.1.cpp","partX1.cpp","part+2.cpp","partX2.cpp"})write(root/path(name),"// owned static source\n");
    const string source=R"cmake(cmake_minimum_required(VERSION 4.2)
project(regex_quote VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(FILES part.1.cpp partX1.cpp part+2.cpp partX2.cpp)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  string(REGEX QUOTE LITERAL "part." "1.cpp")
else()
  string(REGEX QUOTE LITERAL "part+" "2.cpp")
endif()
list(FILTER FILES INCLUDE REGEX "^${LITERAL}$")
add_executable(probe main.cpp ${FILES})
)cmake";
    write(root/path("CMakeLists.txt"),source);
    Options opt;opt.arg="cmake";Context ctx(root,opt);
    const auto graphs=parse_cmake(ctx);assert(graphs.size()==2);
    Json receipt;
    for(const auto& graph:graphs){
        const auto row=graph.data().at("targets").at(0);
        const Json expected=Json::array({"main.cpp",graph.profile=="Debug"?"part.1.cpp":"part+2.cpp"});
        assert(row.at("config").at("native").at("sources")==expected);
        record_candidate_origin(receipt,row,graph.profile);
        const auto records=receipt.at("profiles").at(graph.profile).at("sources");
        assert(records.size()==2);
        for(size_t i=0;i<records.size();++i){
            assert(records.at(i).at("file")==expected.at(i));
            assert(records.at(i).at("origin").at("line")==11);
        }
        std::cout<<Json{{"profile",graph.profile},{"sources",expected},{"sourceRecords",records}}.dump()<<'\n';
    }
    assert(!fs::exists(root/path("cx-generated")));
    string bad=source;const auto pos=bad.find("LITERAL \"part.\" \"1.cpp\"");assert(pos!=string::npos);
    bad.replace(pos,string("LITERAL \"part.\" \"1.cpp\"").size(),"LITERAL");
    write(root/path("CMakeLists.txt"),bad);bool rejected=false;
    try{Context invalid(root,opt);(void)parse_cmake(invalid);}
    catch(const internal::Failure& e){
        assert(e.code=="migration-syntax");const auto d=e.evidence.at("diagnostics").at(0);
        assert(d.at("file")=="CMakeLists.txt"&&d.at("line")==6);
        std::cout<<d.dump()<<'\n';rejected=true;
    }
    assert(rejected);
}
