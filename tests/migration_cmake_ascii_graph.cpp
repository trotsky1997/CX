// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
#include <iostream>
using namespace cx;
using namespace cx::migration;
int main(){
    const auto root=fs::temp_directory_path()/path("cx-migration-ascii-graph-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));
    struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    for(const auto& name:{"main.cpp","part_1.cpp","part_2.cpp"})write(root/path(name),"// owned static source\n");
    const string source=R"cmake(cmake_minimum_required(VERSION 3.23)
project(ascii_paths VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
string(ASCII 95 UNDER)
string(ASCII 59 SEMI)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  string(ASCII 50 SUFFIX)
else()
  string(ASCII 49 SUFFIX)
endif()
set(FILES "main.cpp${SEMI}part${UNDER}${SUFFIX}.cpp")
add_executable(probe ${FILES})
)cmake";
    write(root/path("CMakeLists.txt"),source);
    Options opt;opt.arg="cmake";Context ctx(root,opt);
    const auto graphs=parse_cmake(ctx);assert(graphs.size()==2);
    Json receipt;
    for(const auto& graph:graphs){
        const auto row=graph.data().at("targets").at(0);
        const Json expected=Json::array({"main.cpp",graph.profile=="Debug"?"part_2.cpp":"part_1.cpp"});
        assert(row.at("config").at("native").at("sources")==expected);
        record_candidate_origin(receipt,row,graph.profile);
        const auto records=receipt.at("profiles").at(graph.profile).at("sources");
        assert(records.size()==2);
        for(size_t i=0;i<records.size();++i){
            assert(records.at(i).at("file")==expected.at(i));
            assert(records.at(i).at("origin").at("line")==12);
        }
        std::cout<<Json{{"profile",graph.profile},{"sources",expected},{"sourceRecords",records}}.dump()<<'\n';
    }
    assert(!fs::exists(root/path("cx-generated")));
    auto reject=[&](const string& value,const string& code){
        string bad=source;const auto pos=bad.find("ASCII 95 UNDER");assert(pos!=string::npos);
        bad.replace(pos,string("ASCII 95 UNDER").size(),"ASCII "+value+" UNDER");
        write(root/path("CMakeLists.txt"),bad);bool rejected=false;
        try{Context invalid(root,opt);(void)parse_cmake(invalid);}
        catch(const internal::Failure& e){
            assert(e.code==code);const auto d=e.evidence.at("diagnostics").at(0);
            assert(d.at("file")=="CMakeLists.txt"&&d.at("line")==4);
            std::cout<<d.dump()<<'\n';rejected=true;
        }
        assert(rejected);
    };
    reject("0","migration-value");reject("128","migration-unsupported");
}
