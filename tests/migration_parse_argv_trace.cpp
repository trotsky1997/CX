// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-parse-argv-trace-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    for(auto file:{"main.cpp","debug.cpp","release.cpp"})write(root/file,"int f(){return 0;}\n");
    Options opt;opt.arg="cmake";Context ctx(root,opt);
    auto graphs=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& profile){
        cx::migration::cmake::Project project(ctx,profile);auto& sc=project.top;
        sc.put("CMAKE_CXX_STANDARD","23");sc.put("CMAKE_CXX_STANDARD_REQUIRED","ON");
        Location at{"CMakeLists.txt",4,1},selected{"CMakeLists.txt",11,1};
        Strings argv={"ignored","MANY",profile=="Debug"?"debug;tag":"release;tag","common","FLAG"};
        sc.put("ARGC",std::to_string(argv.size()));for(size_t i=0;i<argv.size();++i)sc.put("ARGV"+std::to_string(i),argv[i]);
        assert(project.variables(sc,"cmake_parse_arguments",{"PARSE_ARGV","1","arg","FLAG","","MANY"},at));
        assert(project.variables(sc,"list",{"LENGTH","arg_MANY","count"},at));
        assert(project.variables(sc,"list",{"GET","arg_MANY","0","choice"},at));
        assert(sc.value("count")=="2" && sc.value("arg_FLAG")=="TRUE");
        assert(sc.value("choice")== (profile=="Debug"?"debug;tag":"release;tag"));
        assert(project.targets(sc,"add_executable",{"probe","main.cpp",sc.value("choice")=="debug;tag"?"debug.cpp":"release.cpp"},selected));
        return project.lower_graph();
    });
    Json receipt;
    for(const auto& graph:graphs){
        const auto wanted=graph.profile=="Debug"?"debug.cpp":"release.cpp";
        const auto row=graph.data().at("targets").at(0);
        assert(row.at("config").at("native").at("sources")==Json::array({"main.cpp",wanted}));
        const auto& sources=row.at("sources");assert(sources.at(1).at("file")==wanted && sources.at(1).at("origin").at("line")==11);
        record_candidate_origin(receipt,row,graph.profile);
        assert(receipt.at("profiles").at(graph.profile).at("sources")==sources);
    }
}
